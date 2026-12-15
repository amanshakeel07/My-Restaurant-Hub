# MyRestaurantHub — SQLite-backed C++17 Restaurant Management System

## Overview

MyRestaurantHub is a console-based restaurant management application written in C++17. It separates models, data structures, managers/business rules, persistence, and the console interface.

The current implementation includes:
- Role-aware account and manager operations.
- Salted PBKDF2 password hashes and account lockout.
- Menu, order, kitchen queue, table booking, waitlist, payment, complaint, and review workflows.
- AVL-backed sorted menu and reservation indexes.
- SQLite as the primary persistent store.
- A one-time importer for the earlier `data/*.dat` flat-file format.
- Transactional payment settlement, rotating logs, and startup data backups.
- Regression and data-structure test suites.

## Project layout

```text
MyRestaurantHub/
|-- DataStructures/        Stack, Queue, linked lists, BST, AVLTree, HashMap
|-- Models/                User, MenuItem, Order, Transaction, Reservation, Feedback
|-- Managers/              Authentication, permissions, menu, orders, checkout,
|                          payments, reservations, waitlist, tables, feedback
|-- Utils/                 Database, SqliteRepository, FileHandler compatibility,
|                          PasswordHasher, Logging, BackupManager
|-- ThirdParty/sqlite/     SQLite amalgamation (sqlite3.c / sqlite3.h)
|-- Tests/                 Regression and data-structure tests
|-- Main.cpp               Console menus and application startup
```

## Build

### Visual Studio 2022

1. Open `MyRestaurantHub.sln`.
2. Select **x64** and **Debug** or **Release**.
3. Build and run.

The project uses C++17 and compiles the bundled `ThirdParty/sqlite/sqlite3.c` as a C translation unit.

### Linux / macOS

From the project root:

```bash
gcc -O2 -c ThirdParty/sqlite/sqlite3.c -o sqlite3.o
g++ -std=c++17 -O2 -I. Main.cpp sqlite3.o -o restauranthub -ldl -lpthread
./restauranthub
```

## Persistence and migration

The application now uses `data/restaurant.db` as its primary store. SQLite is configured with:
- Foreign-key enforcement.
- WAL journaling.
- `synchronous=FULL`.
- A five-second busy timeout.
- Prepared statements and bound values.
- `BEGIN IMMEDIATE` transactions for write operations.

The schema contains menu items, users, orders and order lines, payments, waitlist entries, reservations, complaints, reviews, and metadata. Schema versioning is managed with `PRAGMA user_version`; version 1 databases are upgraded to version 2.

On startup, if the SQLite database contains no application records, the application attempts a one-time import from the legacy `data/*.dat` files. Imported state is then written to SQLite. Keep a copy of the old data directory until you have confirmed the migrated records.

The old `FileRepository` remains available as a compatibility/import backend; the running application selects `SqliteRepository`.

## Backups and logs

- A timestamped backup of the `data/` directory is created at application startup under `backups/`.
- Logs are written to `logs/restaurant.log`; the logger rotates the current log to `.1` when it exceeds its configured size.
- `Utils/BackupManager.h` provides non-destructive backup restoration. Stop the application before restoring. The restore helper refuses to overwrite an existing target.

Backups may contain customer and account information. Store the `backups/` and `data/` directories securely and restrict access to them.

## Tests

Run from the project root:

```bash
g++ -std=c++17 -O2 -I. Tests/regression_tests.cpp -o regression_tests
./regression_tests

g++ -std=c++17 -O2 -I. Tests/datastructure_tests.cpp -o datastructure_tests
./datastructure_tests

gcc -O2 -c ThirdParty/sqlite/sqlite3.c -o sqlite3.o
g++ -std=c++17 -O2 -I. Tests/sqlite_repository_tests.cpp sqlite3.o -o sqlite_repository_tests -ldl -lpthread
./sqlite_repository_tests
```

The regression suite exercises manager rules, persistence compatibility, payment idempotency, security checks, and customer workflows. The data-structure suite checks ownership/copy safety, collection operations, AVL balancing, and hash-map behavior. The SQLite repository suite round-trips core records and verifies payment settlement persistence.

## Security notes

- Passwords are stored as salted PBKDF2-HMAC-SHA256 hashes, not plaintext. The current implementation is handwritten for this educational project. For a production deployment, replace it with a vetted password-hashing library (prefer Argon2id; PBKDF2 through a maintained crypto library is a fallback), and review iteration parameters against current platform guidance.
- Starter credentials are demonstration credentials and must be changed before real use.
- The console application does not provide TLS, remote access controls, secret management, or a hardened deployment model.
- Do not share database files, logs, or backups publicly.

## Current limitations / follow-up work

- Pending tips selected before checkout, unsent waiter drafts, undo/redo history, and transient lockout counters are in-memory state; they are not restored after a restart.
- The SQLite repository persists core records, but a complete audit/event history and robust multi-user conflict strategy are not implemented.
- The application remains a single-process console program. WAL and SQLite locking improve storage behavior, but the UI and manager workflows are not designed for simultaneous multi-terminal operation.
- The wait-time estimate is still an approximation, not a live kitchen scheduling model.
- Password hashing should be migrated to a maintained cryptographic library before production use.
- Additional end-to-end tests should cover every SQLite repository table and failure injection during settlement.

## Demonstration accounts

The starter account set is created only when no account records exist:

| Username | Password | Role |
|---|---|---|
| `admin` | `admin123` | Admin |
| `waiter` | `waiter123` | Waiter |
| `chef` | `chef123` | Chef |
| `cashier` | `cashier123` | Cashier |
| `customer` | `customer123` | Customer |

Change these passwords immediately for any non-demo use.
