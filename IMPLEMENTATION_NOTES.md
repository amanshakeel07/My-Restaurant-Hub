# Implementation notes — Phase 1 to Phase 5

This delivery merges the supplied phase archives into the full improved project and fills the empty placeholders. Duplicate files across the phase archives were byte-identical, so they were merged once rather than treated as competing versions.

## Implemented

1. **SQLite persistence**
   - `Utils/Database.h` now has checked statement binding/stepping, 64-bit integer access, transaction rollback, foreign keys, WAL mode, `synchronous=FULL`, a busy timeout, and schema version 2.
   - Added schema tables for reservations, complaints, reviews, tip values in payment history, active flags, and order ownership/start timestamps.
   - Added v1-to-v2 schema migration.
   - `Utils/SqliteRepository.h` now implements reads and writes for the repository data types.
   - `Main.cpp` selects SQLite as the primary backend and imports the older flat-file records when the SQLite database is empty.
   - Payment history and active-order state are written in one SQLite transaction by `saveSettlement`.

2. **Operational reliability**
   - Added `Utils/Logging.h` with timestamped severity levels, a mutex, and one-generation size-based rotation.
   - Added `Utils/BackupManager.h` for timestamped startup backups and non-destructive restore.
   - Added persistence logging for important save operations.
   - Updated the Visual Studio project and filters to include the new headers.

3. **Tests and documentation**
   - Added `Tests/sqlite_repository_tests.cpp` for repository round-trip and payment settlement checks.
   - Updated `README.md` for SQLite build/runtime behavior, migration, backup, logs, tests, and known limitations.

## Verification performed

- Application compiled with C++17 and the bundled SQLite amalgamation.
- Regression tests: **449/449 passed**.
- Data-structure tests: **602/602 passed**.
- SQLite repository round-trip and settlement test: **passed**.
- Fresh-start and restart smoke tests: **passed**; the second run loaded the 4 starter menu rows and 5 starter accounts from SQLite.
- A synthetic schema-v1 database upgraded to schema version 2 successfully.

## Remaining work / limitations

- Password hashing remains the project's handwritten PBKDF2-HMAC-SHA256 implementation. It has not been replaced by a vetted Argon2id/PBKDF2 library because that requires selecting and configuring an external crypto dependency for the target build environment. Do not treat this educational console project as production-ready authentication.
- Pending tips before payment, waiter drafts, undo/redo stacks, and lockout timers are still transient in-memory state. Paid tips are persisted as part of the payment row.
- The app remains a single-process console workflow. SQLite locking/WAL improve storage reliability but do not make manager state safe for simultaneous multi-terminal use.
- The wait-time estimate remains approximate.
- More failure-injection and end-to-end tests should be added for every repository table and crash boundary.
