#pragma once
#include <string>
#include "OrderManager.h"
#include "ReservationManager.h"

enum class TableCheck { OK, NO_SUCH_TABLE, RESERVED_BY_OTHER, BUSY_WITH_OTHER_ORDER, TOO_SMALL };

// What is happening at the tables right now: combines the bookings and the open orders so that
// customers and waiters are told the truth about a table before they use it.
class TableService {
private:
    OrderManager& orders;
    ReservationManager& reservations;

public:
    TableService(OrderManager& orderManager, ReservationManager& reservationManager)
        : orders(orderManager), reservations(reservationManager) {
    }

    // The table a customer should use: the one from a booking that covers right now, or 0.
    int bookedTableNow(const std::string& customer, int today, int nowHour) {
        return reservations.currentBookingTable(customer, today, nowHour);
    }

    // Can this customer sit at this table and order? "detail" names who or what is in the way.
    TableCheck checkForCustomer(const std::string& customer, int table, int today, int nowHour, std::string& detail) {
        detail.clear();
        if (table < 1 || table > reservations.tableCount()) return TableCheck::NO_SUCH_TABLE;

        std::string holder;
        if (reservations.tableHeldNow(table, today, nowHour, holder) && holder != customer) {
            detail = holder;
            return TableCheck::RESERVED_BY_OTHER;
        }
        for (const Order& o : orders.ordersAtTable(table)) {
            if (o.getCustomer() != customer) {      // another guest's order, or one taken by a waiter
                detail = o.getCustomer().empty() ? "the staff" : o.getCustomer();
                return TableCheck::BUSY_WITH_OTHER_ORDER;
            }
        }
        return TableCheck::OK;
    }

    // how many unpaid orders this customer already has open at the table
    int ownOpenOrdersAt(const std::string& customer, int table) {
        int n = 0;
        for (const Order& o : orders.ordersAtTable(table)) if (o.getCustomer() == customer) n++;
        return n;
    }

    // Can a waiter seat a party of this size at this table now?
    TableCheck checkForParty(int partySize, int table, int today, int nowHour, std::string& detail) {
        detail.clear();
        if (table < 1 || table > reservations.tableCount()) return TableCheck::NO_SUCH_TABLE;
        if (ReservationManager::tableCapacity(table) < partySize) return TableCheck::TOO_SMALL;
        std::string holder;
        if (reservations.tableHeldNow(table, today, nowHour, holder)) {
            detail = holder;
            return TableCheck::RESERVED_BY_OTHER;
        }
        if (orders.hasActiveOrderAtTable(table)) return TableCheck::BUSY_WITH_OTHER_ORDER;
        return TableCheck::OK;
    }

    // the smallest table that fits the party and is free right now (0 if none)
    int suggestTableForParty(int partySize, int today, int nowHour) {
        std::string ignore;
        int best = 0;
        for (int t = 1; t <= reservations.tableCount(); t++) {
            if (checkForParty(partySize, t, today, nowHour, ignore) != TableCheck::OK) continue;
            if (best == 0 || ReservationManager::tableCapacity(t) < ReservationManager::tableCapacity(best)) best = t;
        }
        return best;
    }
};
