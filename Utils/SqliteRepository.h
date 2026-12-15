#pragma once
#include <string>
#include <vector>
#include <filesystem>
#include <algorithm>
#include "Database.h"
#include "Repository.h"

// SQLite implementation of the existing repository contract. Every save operation is atomic;
// saveSettlement persists the payment and removes the order from the active set in one transaction.
class SqliteRepository : public Repository {
private:
    static std::string preparePath(const std::string& path) {
        std::filesystem::path p(path);
        if (!p.parent_path().empty()) std::filesystem::create_directories(p.parent_path());
        return path;
    }
    Database db_;

    static std::string orderStatus(OrderStatus s) {
        switch (s) {
        case OrderStatus::PENDING: return "Pending";
        case OrderStatus::PREPARING: return "Preparing";
        case OrderStatus::READY: return "Ready";
        case OrderStatus::PAID: return "Paid";
        }
        return "Pending";
    }
    static std::string roleName(Role r) { return roleToString(r); }

    void saveOrdersInternal(OrderManager& orders) {
        Statement upsert(db_.handle(),
            "INSERT INTO orders(id,table_number,status,customer,started_at) VALUES(?,?,?,?,?) "
            "ON CONFLICT(id) DO UPDATE SET table_number=excluded.table_number,status=excluded.status,"
            "customer=excluded.customer,started_at=excluded.started_at");
        Statement clearItems(db_.handle(), "DELETE FROM order_items WHERE order_id=?");
        Statement item(db_.handle(),
            "INSERT INTO order_items(order_id,menu_item_id,name,price,quantity) VALUES(?,?,?,?,?)");
        for (const Order& o : orders.allActiveOrders()) {
            upsert.bindInt(1,o.getId()).bindInt(2,o.getTableNumber()).bindText(3,orderStatus(o.getStatus()))
                .bindText(4,o.getCustomer()).bindInt64(5,o.getStartedAt()).run();
            upsert.reset();
            clearItems.bindInt(1,o.getId()).run(); clearItems.reset();
            for (const OrderItem& line : o.getItems()) {
                item.bindInt(1,o.getId()).bindInt(2,line.menuItemId).bindText(3,line.name)
                    .bindDouble(4,line.price).bindInt(5,line.quantity).run();
                item.reset();
            }
        }
        // Retain historical orders that have payments; remove only abandoned active-order records.
        db_.exec("DELETE FROM orders WHERE id NOT IN (SELECT order_id FROM payments) "
                 "AND id NOT IN (SELECT id FROM orders WHERE status='Paid')");
        Statement next(db_.handle(),
            "INSERT INTO meta(name,value) VALUES('next_order_id',?) "
            "ON CONFLICT(name) DO UPDATE SET value=excluded.value");
        next.bindText(1,std::to_string(orders.nextOrderIdValue())).run();
    }

    void savePaymentsInternal(PaymentManager& payments) {
        db_.exec("DELETE FROM payments");
        Statement ensureOrder(db_.handle(),
            "INSERT OR IGNORE INTO orders(id,table_number,status,customer,started_at) VALUES(?,?,'Paid',?,0)");
        Statement s(db_.handle(),
            "INSERT INTO payments(order_id,table_number,subtotal,tax,total,amount_paid,change_given,tip,customer) "
            "VALUES(?,?,?,?,?,?,?,?,?)");
        for (const Transaction& t : payments.allTransactions()) {
            ensureOrder.bindInt(1,t.orderId).bindInt(2,t.tableNumber).bindText(3,t.customer).run();
            ensureOrder.reset();
            s.bindInt(1,t.orderId).bindInt(2,t.tableNumber).bindDouble(3,t.subtotal)
             .bindDouble(4,t.tax).bindDouble(5,t.total).bindDouble(6,t.amountPaid)
             .bindDouble(7,t.change).bindDouble(8,t.tip).bindText(9,t.customer).run();
            s.reset();
        }
    }

public:
    explicit SqliteRepository(const std::string& path = "data/restaurant.db") : db_(preparePath(path)) {
        initializeSchema(db_);
    }
    SqliteRepository(const SqliteRepository&) = delete;
    SqliteRepository& operator=(const SqliteRepository&) = delete;

    bool saveMenu(MenuManager& menu) override {
        DbTransaction tx(db_);
        db_.exec("DELETE FROM menu_items");
        Statement s(db_.handle(),"INSERT INTO menu_items(id,name,category,price) VALUES(?,?,?,?)");
        for (const MenuItem& m : menu.allItems()) {
            s.bindInt(1,m.id).bindText(2,m.name).bindText(3,m.category).bindDouble(4,m.price).run(); s.reset();
        }
        Statement meta(db_.handle(),"INSERT INTO meta(name,value) VALUES('next_menu_id',?) "
                                   "ON CONFLICT(name) DO UPDATE SET value=excluded.value");
        meta.bindText(1,std::to_string(menu.nextIdValue())).run();
        tx.commit(); return true;
    }
    bool saveUsers(AuthManager& auth) override {
        DbTransaction tx(db_);
        db_.exec("DELETE FROM users");
        Statement s(db_.handle(),"INSERT INTO users(username,password_hash,role,active) VALUES(?,?,?,?)");
        for (const User& u : auth.allUsers()) {
            s.bindText(1,u.getUsername()).bindText(2,u.getPasswordHash()).bindText(3,roleName(u.getRole()))
             .bindInt(4,auth.isUserActive(u.getUsername()) ? 1 : 0).run(); s.reset();
        }
        tx.commit(); return true;
    }
    bool saveOrders(OrderManager& orders) override {
        DbTransaction tx(db_); saveOrdersInternal(orders); tx.commit(); return true;
    }
    bool saveWaitlist(WaitlistManager& waitlist) override {
        DbTransaction tx(db_); db_.exec("DELETE FROM waitlist");
        Statement s(db_.handle(),"INSERT INTO waitlist(position,name,party_size) VALUES(?,?,?)");
        int pos=1;
        for (const Customer& c : waitlist.allCustomers()) {
            s.bindInt(1,pos++).bindText(2,c.name).bindInt(3,c.partySize).run(); s.reset();
        }
        tx.commit(); return true;
    }
    bool saveReservations(ReservationManager& manager) override {
        DbTransaction tx(db_); db_.exec("DELETE FROM reservations");
        Statement s(db_.handle(),"INSERT INTO reservations(id,customer,table_number,party_size,date,hour) VALUES(?,?,?,?,?,?)");
        for (const Reservation& r : manager.allReservations()) {
            s.bindInt(1,r.id).bindText(2,r.customer).bindInt(3,r.table).bindInt(4,r.partySize)
             .bindInt(5,r.date).bindInt(6,r.hour).run(); s.reset();
        }
        tx.commit(); return true;
    }
    bool saveComplaints(FeedbackManager& feedback) override {
        DbTransaction tx(db_); db_.exec("DELETE FROM complaints");
        Statement s(db_.handle(),"INSERT INTO complaints(id,customer,order_id,message,resolved,resolution) VALUES(?,?,?,?,?,?)");
        for (const Complaint& c : feedback.allComplaints()) {
            s.bindInt(1,c.id).bindText(2,c.customer).bindInt(3,c.orderId).bindText(4,c.text)
             .bindInt(5,c.resolved?1:0).bindText(6,c.resolution).run(); s.reset();
        }
        tx.commit(); return true;
    }
    bool saveReviews(FeedbackManager& feedback) override {
        DbTransaction tx(db_); db_.exec("DELETE FROM reviews");
        Statement s(db_.handle(),"INSERT INTO reviews(id,customer,rating,comment) VALUES(?,?,?,?)");
        for (const Review& r : feedback.allReviews()) {
            s.bindInt(1,r.id).bindText(2,r.customer).bindInt(3,r.rating).bindText(4,r.comment).run(); s.reset();
        }
        tx.commit(); return true;
    }
    bool saveSettlement(PaymentManager& payments, OrderManager& orders) override {
        DbTransaction tx(db_);
        // Existing order rows are present from the submit/start persistence path.
        savePaymentsInternal(payments);
        Statement markPaid(db_.handle(),"UPDATE orders SET status='Paid' WHERE id IN (SELECT order_id FROM payments)");
        markPaid.run();
        saveOrdersInternal(orders);
        tx.commit(); return true;
    }


    bool loadMenu(MenuManager& menu, int& skipped) override {
        skipped = 0;
        Statement s(db_.handle(),"SELECT id,name,category,price FROM menu_items ORDER BY id");
        bool any=false;
        while(s.step()) {
            MenuItem m(s.columnInt(0),s.columnText(1),s.columnText(2),s.columnDouble(3));
            if (m.id<1 || m.name.empty() || !MenuManager::validPrice(m.price)) { ++skipped; continue; }
            menu.loadItem(m); any=true;
        }
        Statement n(db_.handle(),"SELECT value FROM meta WHERE name='next_menu_id'");
        if(n.step()) { try { menu.reserveIds(std::stoi(n.columnText(0))); } catch(...) {} }
        return any;
    }
    bool loadUsers(AuthManager& auth, int& skipped, bool* wasPlainText = nullptr) override {
        skipped=0; if(wasPlainText) *wasPlainText=false;
        Statement s(db_.handle(),"SELECT username,password_hash,role,active FROM users ORDER BY username");
        bool any=false;
        while(s.step()) {
            const std::string role=s.columnText(2);
            Role r=Role::CUSTOMER;
            if(role=="Admin") r=Role::ADMIN; else if(role=="Waiter") r=Role::WAITER;
            else if(role=="Chef") r=Role::CHEF; else if(role=="Cashier") r=Role::CASHIER;
            if(!auth.addUserWithHash(s.columnText(0),s.columnText(1),r)) { ++skipped; continue; }
            auth.setUserActive(s.columnText(0),s.columnBool(3)); any=true;
        }
        return any;
    }
    bool loadOrders(OrderManager& orders, int& skipped) override {
        skipped=0; bool any=false;
        Statement s(db_.handle(),"SELECT id,table_number,status,customer,started_at FROM orders WHERE status<>'Paid' ORDER BY id");
        while(s.step()) {
            const int id=s.columnInt(0), table=s.columnInt(1);
            const std::string status=s.columnText(2);
            Order o(id,table); o.setCustomer(s.columnText(3)); o.setStartedAt(s.columnInt64(4));
            if(status=="Preparing") o.setStatus(OrderStatus::PREPARING);
            else if(status=="Ready") o.setStatus(OrderStatus::READY);
            else o.setStatus(OrderStatus::PENDING);
            Statement items(db_.handle(),"SELECT menu_item_id,name,price,quantity FROM order_items WHERE order_id=? ORDER BY menu_item_id");
            items.bindInt(1,id);
            while(items.step()) {
                MenuItem m(items.columnInt(0),items.columnText(1),"",items.columnDouble(2));
                const int q=items.columnInt(3);
                if(q<1 || q>MAX_ITEM_QUANTITY) { ++skipped; continue; }
                o.addItem(m,q);
            }
            if(!orders.loadActiveOrder(o)) ++skipped; else any=true;
        }
        Statement n(db_.handle(),"SELECT value FROM meta WHERE name='next_order_id'");
        if(n.step()) { try { orders.reserveOrderIds(std::stoi(n.columnText(0))); } catch(...) {} }
        return any;
    }
    bool loadWaitlist(WaitlistManager& waitlist, int& skipped) override {
        skipped=0; Statement s(db_.handle(),"SELECT name,party_size FROM waitlist ORDER BY position");
        bool any=false; while(s.step()) {
            if(!waitlist.addCustomer(s.columnText(0),s.columnInt(1))) ++skipped; else any=true;
        } return any;
    }
    bool loadTransactions(PaymentManager& payments, int& skipped) override {
        skipped=0; Statement s(db_.handle(),"SELECT order_id,table_number,subtotal,tax,total,amount_paid,change_given,tip,customer FROM payments ORDER BY id");
        bool any=false; while(s.step()) {
            Transaction t; t.orderId=s.columnInt(0); t.tableNumber=s.columnInt(1);
            t.subtotal=s.columnDouble(2); t.tax=s.columnDouble(3); t.total=s.columnDouble(4);
            t.amountPaid=s.columnDouble(5); t.change=s.columnDouble(6); t.tip=s.columnDouble(7);
            t.customer=s.columnText(8);
            if(t.orderId<1 || !t.isPaidInFull()) { ++skipped; continue; }
            payments.loadTransaction(t); any=true;
        } return any;
    }
    bool loadReservations(ReservationManager& manager, int& skipped) override {
        skipped=0; Statement s(db_.handle(),"SELECT id,customer,table_number,party_size,date,hour FROM reservations ORDER BY date,hour,table_number");
        bool any=false; while(s.step()) {
            Reservation r(s.columnInt(0),s.columnText(1),s.columnInt(2),s.columnInt(3),s.columnInt(4),s.columnInt(5));
            if(!manager.loadReservation(r)) ++skipped; else any=true;
        } return any;
    }
    bool loadComplaints(FeedbackManager& feedback, int& skipped) override {
        skipped=0; Statement s(db_.handle(),"SELECT id,customer,order_id,message,resolved,resolution FROM complaints ORDER BY id");
        bool any=false; while(s.step()) {
            Complaint c; c.id=s.columnInt(0); c.customer=s.columnText(1); c.orderId=s.columnInt(2);
            c.text=s.columnText(3); c.resolved=s.columnBool(4); c.resolution=s.columnText(5);
            if(!feedback.loadComplaint(c)) ++skipped; else any=true;
        } return any;
    }
    bool loadReviews(FeedbackManager& feedback, int& skipped) override {
        skipped=0; Statement s(db_.handle(),"SELECT id,customer,rating,comment FROM reviews ORDER BY id");
        bool any=false; while(s.step()) {
            Review r; r.id=s.columnInt(0); r.customer=s.columnText(1); r.rating=s.columnInt(2); r.comment=s.columnText(3);
            if(!feedback.loadReview(r)) ++skipped; else any=true;
        } return any;
    }

    // Introspection helpers used by diagnostics and migration tooling.
    bool hasStoredData() {
        Statement s(db_.handle(),
            "SELECT (SELECT COUNT(*) FROM menu_items)+(SELECT COUNT(*) FROM users)+"
            "(SELECT COUNT(*) FROM orders)+(SELECT COUNT(*) FROM payments)+"
            "(SELECT COUNT(*) FROM waitlist)+(SELECT COUNT(*) FROM reservations)+"
            "(SELECT COUNT(*) FROM complaints)+(SELECT COUNT(*) FROM reviews)");
        return s.step() && s.columnInt(0) > 0;
    }
    int schemaVersion() { return db_.userVersion(); }
    void checkpoint() { db_.exec("PRAGMA wal_checkpoint(TRUNCATE)"); }
};
