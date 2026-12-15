#pragma once
#include <string>
#include "OrderManager.h"
#include "PaymentManager.h"
#include "Permissions.h"

enum class CheckoutResult { OK, NOT_FOUND, NOT_ALLOWED, NOT_READY, ALREADY_PAID, INSUFFICIENT, BAD_TIP };

// The ONE place where a bill is shown, a tip is chosen and an order is settled.
// The cashier menu, the customer's Pay bill menu (and any future GUI) all call this, so the rules
// (who may pay, what must be true, what changes) can never drift apart.
//   cashier: may settle any READY order
//   customer: may settle only their own READY order
class CheckoutService {
private:
    OrderManager& orders;
    PaymentManager& payments;

    // find the order and check that this actor may settle it
    CheckoutResult authorize(const Actor& who, int orderId, Order& order) {
        std::optional<Order> found = orders.findOrder(orderId);
        if (!found) return payments.hasPaid(orderId) ? CheckoutResult::ALREADY_PAID : CheckoutResult::NOT_FOUND;
        bool staff = allowed(who, Permission::TAKE_PAYMENT);
        bool owner = allowed(who, Permission::ORDER_AS_CUSTOMER) && found->getCustomer() == who.username;
        if (!staff && !owner) return CheckoutResult::NOT_ALLOWED;
        if (payments.hasPaid(orderId)) return CheckoutResult::ALREADY_PAID;
        if (found->getStatus() != OrderStatus::READY) return CheckoutResult::NOT_READY;
        order = *found;
        return CheckoutResult::OK;
    }

public:
    CheckoutService(OrderManager& orderManager, PaymentManager& paymentManager)
        : orders(orderManager), payments(paymentManager) {
    }

    // what is owed right now (also returns a copy of the order so the caller can print it)
    CheckoutResult quote(const Actor& who, int orderId, Order& order, Transaction& bill) {
        CheckoutResult r = authorize(who, orderId, order);
        if (r == CheckoutResult::OK) bill = payments.billFor(order);
        return r;
    }

    // choose the tip for an order that this actor may pay
    CheckoutResult setTip(const Actor& who, int orderId, double tip) {
        Order order;
        CheckoutResult r = authorize(who, orderId, order);
        if (r != CheckoutResult::OK) return r;
        return payments.setTip(order, tip) ? CheckoutResult::OK : CheckoutResult::BAD_TIP;
    }

    // take the money and remove the order from the active list, as one step.
    // The caller then persists with Repository::saveSettlement (payments first, then orders).
    CheckoutResult settle(const Actor& who, int orderId, double amountPaid, Transaction& receipt) {
        Order order;
        CheckoutResult r = authorize(who, orderId, order);
        if (r != CheckoutResult::OK) return r;
        if (!payments.pay(order, amountPaid, receipt)) return CheckoutResult::INSUFFICIENT;
        Order finished;
        orders.removeOrder(orderId, finished);
        return CheckoutResult::OK;
    }
};
