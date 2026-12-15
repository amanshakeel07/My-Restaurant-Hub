#pragma once
#include <string>
#include <stdexcept>
#include <cstdint>
#include "../ThirdParty/sqlite/sqlite3.h"

class DatabaseError : public std::runtime_error {
public:
    explicit DatabaseError(const std::string& message) : std::runtime_error(message) {}
};

class Statement {
private:
    sqlite3* db_;
    sqlite3_stmt* stmt_;
    void check(int rc) {
        if (rc != SQLITE_OK)
            throw DatabaseError(std::string("SQLite error: ") + sqlite3_errmsg(db_));
    }
public:
    Statement(sqlite3* db, const std::string& sql) : db_(db), stmt_(nullptr) {
        if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &stmt_, nullptr) != SQLITE_OK)
            throw DatabaseError(std::string("Could not prepare SQL: ") + sqlite3_errmsg(db_));
    }
    ~Statement() { if (stmt_) sqlite3_finalize(stmt_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    Statement(Statement&& other) noexcept : db_(other.db_), stmt_(other.stmt_) { other.stmt_ = nullptr; }
    Statement& operator=(Statement&&) = delete;

    Statement& bindInt(int i, int v) { check(sqlite3_bind_int(stmt_, i, v)); return *this; }
    Statement& bindInt64(int i, std::int64_t v) { check(sqlite3_bind_int64(stmt_, i, v)); return *this; }
    Statement& bindDouble(int i, double v) { check(sqlite3_bind_double(stmt_, i, v)); return *this; }
    Statement& bindText(int i, const std::string& v) {
        check(sqlite3_bind_text(stmt_, i, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT)); return *this;
    }
    Statement& bindNull(int i) { check(sqlite3_bind_null(stmt_, i)); return *this; }
    bool step() {
        const int rc = sqlite3_step(stmt_);
        if (rc == SQLITE_ROW) return true;
        if (rc == SQLITE_DONE) return false;
        throw DatabaseError(std::string("SQLite step failed: ") + sqlite3_errmsg(db_));
    }
    void run() { if (step()) throw DatabaseError("Statement unexpectedly returned rows."); }
    void reset() {
        const int rc = sqlite3_reset(stmt_);
        if (rc != SQLITE_OK) throw DatabaseError(std::string("SQLite reset failed: ") + sqlite3_errmsg(db_));
        check(sqlite3_clear_bindings(stmt_));
    }
    int columnInt(int c) const { return sqlite3_column_int(stmt_, c); }
    std::int64_t columnInt64(int c) const { return sqlite3_column_int64(stmt_, c); }
    double columnDouble(int c) const { return sqlite3_column_double(stmt_, c); }
    std::string columnText(int c) const {
        const auto* p = sqlite3_column_text(stmt_, c);
        const int n = sqlite3_column_bytes(stmt_, c);
        return p ? std::string(reinterpret_cast<const char*>(p), static_cast<std::size_t>(n)) : std::string();
    }
    bool columnBool(int c) const { return columnInt(c) != 0; }
};

class Database {
private:
    sqlite3* db_;
public:
    explicit Database(const std::string& path) : db_(nullptr) {
        const int rc = sqlite3_open_v2(path.c_str(), &db_,
            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr);
        if (rc != SQLITE_OK) {
            std::string message = db_ ? sqlite3_errmsg(db_) : "out of memory";
            if (db_) sqlite3_close_v2(db_);
            db_ = nullptr;
            throw DatabaseError("Could not open database '" + path + "': " + message);
        }
        try {
            sqlite3_busy_timeout(db_, 5000);
            exec("PRAGMA foreign_keys = ON");
            exec("PRAGMA journal_mode = WAL");
            exec("PRAGMA synchronous = FULL");
        } catch (...) { sqlite3_close_v2(db_); db_ = nullptr; throw; }
    }
    ~Database() { if (db_) sqlite3_close_v2(db_); }
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    sqlite3* handle() { return db_; }
    void exec(const std::string& sql) {
        char* error = nullptr;
        if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &error) != SQLITE_OK) {
            std::string message = error ? error : sqlite3_errmsg(db_);
            sqlite3_free(error);
            throw DatabaseError("SQLite exec failed: " + message);
        }
    }
    int userVersion() {
        Statement s(db_, "PRAGMA user_version");
        if (!s.step()) throw DatabaseError("Could not read SQLite schema version.");
        return s.columnInt(0);
    }
    void setUserVersion(int v) { exec("PRAGMA user_version = " + std::to_string(v)); }
};

class DbTransaction {
private:
    Database& db_;
    bool finished_;
public:
    explicit DbTransaction(Database& db) : db_(db), finished_(false) { db_.exec("BEGIN IMMEDIATE"); }
    ~DbTransaction() {
        if (!finished_) { try { db_.exec("ROLLBACK"); } catch (...) {} }
    }
    DbTransaction(const DbTransaction&) = delete;
    DbTransaction& operator=(const DbTransaction&) = delete;
    void commit() { db_.exec("COMMIT"); finished_ = true; }
};

inline void initializeSchema(Database& db) {
    const int version = db.userVersion();
    if (version > 2) throw DatabaseError("Database schema is newer than this application supports.");
    DbTransaction tx(db);
    db.exec(R"sql(
      CREATE TABLE IF NOT EXISTS meta(name TEXT PRIMARY KEY, value TEXT NOT NULL);
      CREATE TABLE IF NOT EXISTS menu_items(
        id INTEGER PRIMARY KEY, name TEXT NOT NULL, category TEXT NOT NULL,
        price REAL NOT NULL CHECK(price > 0));
      CREATE TABLE IF NOT EXISTS users(
        username TEXT PRIMARY KEY, password_hash TEXT NOT NULL,
        role TEXT NOT NULL CHECK(role IN ('Admin','Waiter','Chef','Cashier','Customer')),
        active INTEGER NOT NULL DEFAULT 1 CHECK(active IN (0,1)));
      CREATE TABLE IF NOT EXISTS orders(
        id INTEGER PRIMARY KEY, table_number INTEGER NOT NULL CHECK(table_number > 0),
        status TEXT NOT NULL CHECK(status IN ('Pending','Preparing','Ready','Paid')),
        customer TEXT NOT NULL DEFAULT '', started_at INTEGER NOT NULL DEFAULT 0,
        created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP);
      CREATE TABLE IF NOT EXISTS order_items(
        order_id INTEGER NOT NULL REFERENCES orders(id) ON DELETE CASCADE,
        menu_item_id INTEGER NOT NULL, name TEXT NOT NULL, price REAL NOT NULL CHECK(price >= 0),
        quantity INTEGER NOT NULL CHECK(quantity BETWEEN 1 AND 999),
        PRIMARY KEY(order_id, menu_item_id));
      CREATE TABLE IF NOT EXISTS payments(
        id INTEGER PRIMARY KEY AUTOINCREMENT, order_id INTEGER NOT NULL UNIQUE,
        table_number INTEGER NOT NULL, subtotal REAL NOT NULL, tax REAL NOT NULL,
        total REAL NOT NULL, amount_paid REAL NOT NULL, change_given REAL NOT NULL,
        tip REAL NOT NULL DEFAULT 0, customer TEXT NOT NULL DEFAULT '',
        paid_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP);
      CREATE TABLE IF NOT EXISTS waitlist(
        position INTEGER PRIMARY KEY, name TEXT NOT NULL, party_size INTEGER NOT NULL CHECK(party_size > 0));
      CREATE TABLE IF NOT EXISTS reservations(
        id INTEGER PRIMARY KEY, customer TEXT NOT NULL, table_number INTEGER NOT NULL,
        party_size INTEGER NOT NULL, date INTEGER NOT NULL, hour INTEGER NOT NULL);
      CREATE TABLE IF NOT EXISTS complaints(
        id INTEGER PRIMARY KEY, customer TEXT NOT NULL, order_id INTEGER NOT NULL DEFAULT 0,
        message TEXT NOT NULL, resolved INTEGER NOT NULL DEFAULT 0, resolution TEXT NOT NULL DEFAULT '');
      CREATE TABLE IF NOT EXISTS reviews(
        id INTEGER PRIMARY KEY, customer TEXT NOT NULL, rating INTEGER NOT NULL CHECK(rating BETWEEN 1 AND 5),
        comment TEXT NOT NULL DEFAULT '');
      CREATE INDEX IF NOT EXISTS idx_orders_status ON orders(status);
    )sql");
    // Upgrade databases created by the original prototype schema.
    if (version == 1) {
        // v1 had plaintext-named password column and no customer/tip metadata.
        db.exec("ALTER TABLE users RENAME COLUMN password TO password_hash");
        db.exec("ALTER TABLE users ADD COLUMN active INTEGER NOT NULL DEFAULT 1 CHECK(active IN (0,1))");
        db.exec("ALTER TABLE orders ADD COLUMN customer TEXT NOT NULL DEFAULT ''");
        db.exec("ALTER TABLE orders ADD COLUMN started_at INTEGER NOT NULL DEFAULT 0");
        db.exec("ALTER TABLE payments ADD COLUMN tip REAL NOT NULL DEFAULT 0");
        db.exec("ALTER TABLE payments ADD COLUMN customer TEXT NOT NULL DEFAULT ''");
        db.exec("CREATE TABLE IF NOT EXISTS reservations(id INTEGER PRIMARY KEY, customer TEXT NOT NULL, table_number INTEGER NOT NULL, party_size INTEGER NOT NULL, date INTEGER NOT NULL, hour INTEGER NOT NULL)");
        db.exec("CREATE TABLE IF NOT EXISTS complaints(id INTEGER PRIMARY KEY, customer TEXT NOT NULL, order_id INTEGER NOT NULL DEFAULT 0, message TEXT NOT NULL, resolved INTEGER NOT NULL DEFAULT 0, resolution TEXT NOT NULL DEFAULT '')");
        db.exec("CREATE TABLE IF NOT EXISTS reviews(id INTEGER PRIMARY KEY, customer TEXT NOT NULL, rating INTEGER NOT NULL CHECK(rating BETWEEN 1 AND 5), comment TEXT NOT NULL DEFAULT '')");
    }
    // Indexes are created after ALTER TABLE so upgrades from schema v1 succeed.
    db.exec("CREATE INDEX IF NOT EXISTS idx_orders_customer ON orders(customer)");
    db.exec("CREATE INDEX IF NOT EXISTS idx_payments_customer ON payments(customer)");
    db.exec("CREATE INDEX IF NOT EXISTS idx_reservations_date_table ON reservations(date, table_number, hour)");
    db.exec("CREATE INDEX IF NOT EXISTS idx_complaints_customer ON complaints(customer)");
    db.exec("CREATE INDEX IF NOT EXISTS idx_reviews_customer ON reviews(customer)");
    db.setUserVersion(2);
    tx.commit();
}
