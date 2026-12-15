#pragma once
#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
#include <climits>
#include <utility>
#include "../DataStructures/AVLTree.h"
#include "../DataStructures/HashMap.h"
#include "../Models/Reservation.h"

// the restaurant's tables: table number 1 has TABLE_CAPACITIES[0] seats, and so on
inline constexpr int TABLE_CAPACITIES[] = { 2, 2, 2, 2, 4, 4, 4, 4, 6, 8 };
inline constexpr int TABLE_COUNT = static_cast<int>(sizeof(TABLE_CAPACITIES) / sizeof(TABLE_CAPACITIES[0]));

enum class BookResult { OK, BAD_PARTY, BAD_DATE, BAD_HOUR, PAST, NO_TABLE };
enum class CancelBookingResult { OK, NOT_FOUND, NOT_YOURS, ALREADY_PASSED };
enum class TableSlotState { AVAILABLE, RESERVED };

struct TableSlotInfo {
    int tableNumber = 0;
    int capacity = 0;
    TableSlotState state = TableSlotState::AVAILABLE;
};

class ReservationManager {
public:
    static constexpr int OPEN_HOUR = 12;         // first booking starts at 12:00
    static constexpr int LAST_START_HOUR = 21;   // last booking starts at 21:00
    static constexpr int DINING_HOURS = 2;       // a booking holds its table for this many hours

private:
    // key = (date * 100 + hour, table), so the tree is sorted by time and range queries find clashes fast
    typedef std::pair<long long, int> Key;
    AVLTree<Key, Reservation> byTime;
    HashMap<int, Key> keyById;          // booking id -> its key in byTime, so lookups by id are O(1)
    int nextId;

    static Key keyOf(const Reservation& r) {
        return Key(static_cast<long long>(r.date) * 100 + r.hour, r.table);
    }

    // basic YYYYMMDD calendar check (e.g., 20261214)
    static bool isValidDate(int date) {
        if (date < 10000101 || date > 99991231) return false;
        int year = date / 10000;
        int month = (date / 100) % 100;
        int day = date % 100;
        if (year < 1900 || month < 1 || month > 12 || day < 1) return false;

        static const int daysInMonth[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        int maxDay = daysInMonth[month - 1];
        bool leap = (year % 400 == 0) || ((year % 4 == 0) && (year % 100 != 0));
        if (month == 2 && leap) maxDay = 29;
        return day <= maxDay;
    }

    // is this table free for the whole dining window starting at this hour?
    bool tableFree(int table, int date, int hour) {
        if (table < 1 || table > TABLE_COUNT) return false;
        long long base = static_cast<long long>(date) * 100;
        int lowHour = std::max(0, hour - (DINING_HOURS - 1));
        int highHour = std::min(23, hour + (DINING_HOURS - 1));
        bool busy = false;
        byTime.rangeQuery(Key(base + lowHour, INT_MIN), Key(base + highHour, INT_MAX),
            [&](const Key&, Reservation& r) {
                if (r.table == table) busy = true;
            });
        return !busy;
    }

    bool idInUse(int id) const { return keyById.contains(id); }
public:
    ReservationManager() : nextId(1) {}

    ReservationManager(const ReservationManager&) = delete;
    ReservationManager& operator=(const ReservationManager&) = delete;

    int tableCount() const { return TABLE_COUNT; }

    // is this table free for a whole dining window starting at this date and hour?
    bool tableAvailable(int table, int date, int hour) { return tableFree(table, date, hour); }

    // Is this table needed by a booking at this moment (nowHour falls inside some booking's window)?
    // Returns the booking's customer in "holder", so staff and customers can be told who has it.
    bool tableHeldNow(int table, int today, int nowHour, std::string& holder) {
        bool held = false;
        long long base = static_cast<long long>(today) * 100;
        int lowHour = std::max(0, nowHour - (DINING_HOURS - 1));
        byTime.rangeQuery(Key(base + lowHour, INT_MIN), Key(base + nowHour, INT_MAX),
            [&](const Key&, Reservation& r) {
                if (r.table == table) { held = true; holder = r.customer; }
            });
        return held;
    }

    // the table of this customer's booking that covers the current hour (0 if there is none)
    int currentBookingTable(const std::string& customer, int today, int nowHour) {
        int table = 0;
        if (customer.empty()) return 0;
        long long base = static_cast<long long>(today) * 100;
        int lowHour = std::max(0, nowHour - (DINING_HOURS - 1));
        byTime.rangeQuery(Key(base + lowHour, INT_MIN), Key(base + nowHour, INT_MAX),
            [&](const Key&, Reservation& r) {
                if (r.customer == customer) table = r.table;
            });
        return table;
    }

    static int tableCapacity(int tableNumber) {
        if (tableNumber < 1 || tableNumber > TABLE_COUNT) return 0;
        return TABLE_CAPACITIES[tableNumber - 1];
    }

    static int largestTable() {
        int best = 0;
        for (int capacity : TABLE_CAPACITIES) best = std::max(best, capacity);
        return best;
    }

    // inspect table availability/capacity for a given date and start hour
    std::vector<TableSlotInfo> tableStatusesAt(int date, int hour) {
        std::vector<TableSlotInfo> slots;
        slots.reserve(TABLE_COUNT);
        for (int t = 1; t <= TABLE_COUNT; t++) {
            bool freeNow = isValidDate(date) && hour >= OPEN_HOUR && hour <= LAST_START_HOUR && tableFree(t, date, hour);
            slots.push_back(TableSlotInfo{
                t,
                TABLE_CAPACITIES[t - 1],
                freeNow ? TableSlotState::AVAILABLE : TableSlotState::RESERVED
                });
        }
        return slots;
    }

    // Book the smallest free table that fits the party. today / nowHour come from the clock
    // (passed in so the rules can be tested). On success the booking is returned in "made".
    BookResult book(const std::string& customer, int partySize, int date, int hour,
        int today, int nowHour, Reservation& made) {
        if (customer.empty() || partySize < 1 || partySize > largestTable()) return BookResult::BAD_PARTY;
        if (!isValidDate(date)) return BookResult::BAD_DATE;
        if (hour < OPEN_HOUR || hour > LAST_START_HOUR) return BookResult::BAD_HOUR;
        if (date < today || (date == today && hour <= nowHour)) return BookResult::PAST;

        int best = 0;
        for (int table = 1; table <= TABLE_COUNT; table++) {
            int seats = TABLE_CAPACITIES[table - 1];
            if (seats < partySize) continue;
            if (!tableFree(table, date, hour)) continue;
            if (best == 0 || seats < TABLE_CAPACITIES[best - 1]) best = table;
        }
        if (best == 0) return BookResult::NO_TABLE;

        made = Reservation(nextId++, customer, best, partySize, date, hour);
        byTime.insert(keyOf(made), made);
        keyById.insert(made.id, keyOf(made));
        return BookResult::OK;
    }

    // cancel a customer's own booking if it has not already started/passed
    CancelBookingResult cancelBooking(int reservationId, const std::string& customer, int today, int nowHour) {
        if (customer.empty()) return CancelBookingResult::NOT_YOURS;

        Key* keyPtr = keyById.find(reservationId);
        if (keyPtr == nullptr) return CancelBookingResult::NOT_FOUND;
        Key targetKey = *keyPtr;
        Reservation* stored = byTime.find(targetKey);
        if (stored == nullptr) return CancelBookingResult::NOT_FOUND;
        Reservation target = *stored;

        if (target.customer != customer) return CancelBookingResult::NOT_YOURS;
        if (target.date < today || (target.date == today && target.hour <= nowHour)) {
            return CancelBookingResult::ALREADY_PASSED;
        }

        if (!byTime.remove(targetKey)) return CancelBookingResult::NOT_FOUND;
        keyById.remove(reservationId);
        return CancelBookingResult::OK;
    }

    // cancel any reservation by id (e.g., for staff/admin management)
    bool cancelById(int reservationId) {
        Key* keyPtr = keyById.find(reservationId);
        if (keyPtr == nullptr) return false;
        Key targetKey = *keyPtr;
        if (!byTime.remove(targetKey)) return false;
        keyById.remove(reservationId);
        return true;
    }

    // remove reservations strictly before cutoffDate (YYYYMMDD); returns number removed
    int pruneBefore(int cutoffDate) {
        if (!isValidDate(cutoffDate)) return 0;
        std::vector<std::pair<Key, int>> toRemove;
        byTime.inOrder([&](const Key& k, Reservation& r) {
            if (r.date < cutoffDate) toRemove.push_back(std::make_pair(k, r.id));
            });
        int removed = 0;
        for (const std::pair<Key, int>& entry : toRemove) {
            if (byTime.remove(entry.first)) { keyById.remove(entry.second); removed++; }
        }
        return removed;
    }

    // one customer's bookings from a date onwards, soonest first
    std::vector<Reservation> forCustomer(const std::string& customer, int fromDate) {
        std::vector<Reservation> result;
        if (customer.empty()) return result;
        byTime.inOrder([&](const Key&, Reservation& r) {
            if (r.customer == customer && r.date >= fromDate) result.push_back(r);
            });
        return result;
    }

    // every booking on one date, earliest first
    std::vector<Reservation> onDate(int date) {
        std::vector<Reservation> result;
        if (!isValidDate(date)) return result;
        long long base = static_cast<long long>(date) * 100;
        byTime.rangeQuery(Key(base, INT_MIN), Key(base + 23, INT_MAX),
            [&](const Key&, Reservation& r) { result.push_back(r); });
        return result;
    }

    int count() const { return byTime.size(); }

    // ---------- for saving and loading ----------

    std::vector<Reservation> allReservations() {
        std::vector<Reservation> result;
        byTime.inOrder([&](const Key&, Reservation& r) { result.push_back(r); });
        return result;
    }

    int nextIdValue() const { return nextId; }

    // put a saved booking back; returns false if it is damaged, a duplicate or clashes with another
    bool loadReservation(const Reservation& r) {
        if (r.id < 1 || r.customer.empty()) return false;
        if (r.table < 1 || r.table > TABLE_COUNT) return false;
        if (r.partySize < 1 || r.partySize > TABLE_CAPACITIES[r.table - 1]) return false;
        if (!isValidDate(r.date) || r.hour < OPEN_HOUR || r.hour > LAST_START_HOUR) return false;
        if (idInUse(r.id) || !tableFree(r.table, r.date, r.hour)) return false;
        byTime.insert(keyOf(r), r);
        keyById.insert(r.id, keyOf(r));
        if (r.id >= nextId) nextId = r.id + 1;
        return true;
    }

    void reserveIds(int next) {
        if (next > nextId) nextId = next;
    }
};