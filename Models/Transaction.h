#pragma once
#include <iostream>
#include <cmath>
#include <string>

constexpr double DEFAULT_TAX_RATE = 0.10;

// money is rounded to whole cents so that comparisons such as "paid >= total" are exact
inline double roundToCents(double value) {
    return std::round(value * 100.0) / 100.0;
}

struct Transaction {
    int orderId;
    int tableNumber;
    double subtotal;
    double tax;
    double total;        // the bill: subtotal + tax (the tip is not part of it)
    double amountPaid;
    double change;
    double tip;          // goes to the staff, so it is not counted as revenue
    std::string customer; // who ordered (empty for waiter-taken orders); lets us check a complaint or review against real visits

    Transaction() : orderId(0), tableNumber(0), subtotal(0), tax(0), total(0), amountPaid(0), change(0), tip(0) {}

    Transaction(int order, int table, double orderSubtotal, double paid, double tipAmount = 0.0,
        double taxRate = DEFAULT_TAX_RATE)
        : orderId(order), tableNumber(table), subtotal(roundToCents(orderSubtotal)),
        tax(roundToCents(orderSubtotal * taxRate)), total(0), amountPaid(paid), change(0),
        tip(roundToCents(tipAmount)) {
        total = roundToCents(subtotal + tax);
        change = roundToCents(paid - total - tip);
    }

    // what the customer has to hand over: the bill plus the tip
    double amountDue() const { return roundToCents(total + tip); }

    bool isPaidInFull() const {
        return std::isfinite(amountPaid) && roundToCents(amountPaid) >= amountDue();
    }
};

inline std::ostream& operator<<(std::ostream& os, const Transaction& t) {
    os << "Order #" << t.orderId << " paid: total " << t.total;
    if (t.tip > 0) os << ", tip " << t.tip;
    os << ", paid " << t.amountPaid << ", change " << t.change;
    return os;
}
