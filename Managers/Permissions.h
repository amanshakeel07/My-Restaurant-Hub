#pragma once
#include "../Models/User.h"

// One table of "which role may do what". Every manager asks here, so the rules cannot drift apart.
enum class Permission {
    MANAGE_MENU,          // add / re-price / remove dishes
    MANAGE_ACCOUNTS,      // create accounts
    HANDLE_FEEDBACK,      // read and resolve complaints, read all reviews
    TAKE_ORDERS,          // waiter-style draft orders, undo / redo, submit
    CANCEL_ANY_UNSTARTED, // cancel any order the kitchen has not started
    COOK,                 // start the next order, mark ready
    TAKE_PAYMENT,         // settle any ready order
    ORDER_AS_CUSTOMER,    // place / edit / cancel / pay their own orders, review, complain
    VIEW_BOOKINGS         // see the bookings of a date
};

inline bool hasPermission(Role role, Permission what) {
    switch (what) {
    case Permission::MANAGE_MENU:          return role == Role::ADMIN;
    case Permission::MANAGE_ACCOUNTS:      return role == Role::ADMIN;
    case Permission::HANDLE_FEEDBACK:      return role == Role::ADMIN;
    case Permission::TAKE_ORDERS:          return role == Role::WAITER || role == Role::ADMIN;
    case Permission::CANCEL_ANY_UNSTARTED: return role == Role::WAITER || role == Role::ADMIN;
    case Permission::COOK:                 return role == Role::CHEF;
    case Permission::TAKE_PAYMENT:         return role == Role::CASHIER;
    case Permission::ORDER_AS_CUSTOMER:    return role == Role::CUSTOMER;
    case Permission::VIEW_BOOKINGS:        return role == Role::WAITER || role == Role::ADMIN;
    }
    return false;
}

inline bool allowed(const Actor& who, Permission what) {
    return !who.username.empty() && hasPermission(who.role, what);
}
