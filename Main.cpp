#include <iostream>
#include <iomanip>
#include <string>
#include <vector>
#include <functional>
#include <optional>
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <chrono>
#include <ctime>
#include "Managers/MenuManager.h"
#include "Managers/OrderManager.h"
#include "Managers/WaitlistManager.h"
#include "Managers/PaymentManager.h"
#include "Managers/AuthManager.h"
#include "Managers/ReservationManager.h"
#include "Managers/FeedbackManager.h"
#include "Managers/CheckoutService.h"
#include "Managers/TableService.h"
#include "Utils/FileHandler.h"
#include "Utils/Repository.h"
#include "Utils/SqliteRepository.h"
#include "Utils/Logging.h"
#include "Utils/BackupManager.h"
using namespace std;

// ---------- input helpers (so bad input doesn't crash the program) ----------

string readLine(const string& prompt) {
    cout << prompt;
    string line;
    if (!getline(cin, line)) exit(0);       // input closed
    return line;
}

int readInt(const string& prompt) {
    while (true) {
        string line = readLine(prompt);
        try {
            size_t used = 0;
            int value = stoi(line, &used);
            if (used == line.size()) return value;
        }
        catch (...) {}
        cout << "Please enter a whole number.\n";
    }
}

double readDouble(const string& prompt) {
    while (true) {
        string line = readLine(prompt);
        try {
            size_t used = 0;
            double value = stod(line, &used);
            if (used == line.size() && isfinite(value)) return value;   // "nan" and "inf" are not numbers we accept
        }
        catch (...) {}
        cout << "Please enter a number.\n";
    }
}

bool readYesNo(const string& prompt) {
    while (true) {
        string answer = readLine(prompt);
        if (answer == "y" || answer == "Y" || answer == "yes" || answer == "Yes") return true;
        if (answer == "n" || answer == "N" || answer == "no" || answer == "No") return false;
        cout << "Please answer y or n.\n";
    }
}

// today's date as YYYYMMDD and the current hour (0-23)
void localNow(int& date, int& hour) {
    time_t now = time(nullptr);
    tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    date = (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday;
    hour = local.tm_hour;
}

void printOrderDetails(const Order& order) {
    cout << order << "\n";
    for (const OrderItem& line : order.getItems()) {
        cout << "   " << line.quantity << " x " << line.name
            << " @ " << line.price << " = " << line.price * line.quantity << "\n";
    }
}

void printMenu(MenuManager& menu) {
    if (menu.size() == 0) {
        cout << "The menu is empty.\n";
        return;
    }
    cout << "Menu (cheapest first):\n";
    menu.printByPrice();
}

// ---------- saving after a change (always through the Repository) ----------

Repository* repo = nullptr;     // set once in main(); the menus never touch files directly

void persistOrders(OrderManager& orders) {
    if (!repo->saveOrders(orders)) cout << "Warning: could not save orders to disk.\n";
}

void persistWaitlist(WaitlistManager& waitlist) {
    if (!repo->saveWaitlist(waitlist)) cout << "Warning: could not save the waitlist to disk.\n";
}

void persistSettlement(PaymentManager& payments, OrderManager& orders) {
    if (!repo->saveSettlement(payments, orders)) cout << "Warning: could not save the payment to disk.\n";
}

void persistReservations(ReservationManager& reservations) {
    if (!repo->saveReservations(reservations)) cout << "Warning: could not save the bookings to disk.\n";
}

void persistComplaints(FeedbackManager& feedback) {
    if (!repo->saveComplaints(feedback)) cout << "Warning: could not save the complaints to disk.\n";
}

void persistReviews(FeedbackManager& feedback) {
    if (!repo->saveReviews(feedback)) cout << "Warning: could not save the reviews to disk.\n";
}

void persistUsers(AuthManager& auth) {
    if (!repo->saveUsers(auth)) cout << "Warning: could not save accounts to disk.\n";
}

// ---------- shared dish-editing and checkout flows ----------
// The unsent cart, a placed PENDING order and a waiter's draft all go through the same prompts;
// only the "add" and "remove" actions behind them differ.

void printBill(const Transaction& bill) {
    cout << "Subtotal: " << bill.subtotal << "\n"
        << "Tax (" << DEFAULT_TAX_RATE * 100 << "%): " << bill.tax << "\n";
    if (bill.tip > 0) cout << "Tip: " << bill.tip << "\n";
    cout << "Total due: " << bill.amountDue() << "\n";
}

typedef function<EditResult(const MenuItem&, int)> AddDishFn;
typedef function<EditResult(int, int)> RemoveDishFn;

void printEditProblem(EditResult result) {
    switch (result) {
    case EditResult::OK:              break;
    case EditResult::NOT_FOUND:       cout << "That order no longer exists.\n"; break;
    case EditResult::NOT_YOURS:       cout << "That is not your order.\n"; break;
    case EditResult::ALREADY_STARTED: cout << "The kitchen has already started that order, so it can no longer be changed.\n"; break;
    case EditResult::BAD_QUANTITY:    cout << "Quantity must be from 1 to 999 (per dish, in total).\n"; break;
    case EditResult::NOT_IN_ORDER:    cout << "That dish is not in the order.\n"; break;
    case EditResult::WOULD_EMPTY:     cout << "That would leave the order empty. Use Cancel order instead.\n"; break;
    case EditResult::NOT_ALLOWED:     cout << "Your account is not allowed to do that.\n"; break;
    }
}

// ask for dishes until the person enters 0 (or just once when repeat is false)
void addDishesInteractively(MenuManager& menu, const AddDishFn& add, bool repeat) {
    if (menu.size() == 0) { cout << "The menu is empty.\n"; return; }
    printMenu(menu);
    do {
        int id = readInt("Dish id (0 = done): ");
        if (id == 0) break;
        optional<MenuItem> item = menu.findItem(id);     // a copy, so nothing dangles
        if (!item) { cout << "No such dish.\n"; continue; }
        int qty = readInt("Quantity: ");
        EditResult r = add(*item, qty);
        if (r == EditResult::OK) cout << "Added " << qty << " x " << item->name << ".\n";
        else printEditProblem(r);
    } while (repeat);
}

bool removeDishInteractively(const RemoveDishFn& remove) {
    int id = readInt("Dish id to remove: ");
    int qty = readInt("Quantity to remove: ");
    EditResult r = remove(id, qty);
    if (r == EditResult::OK) { cout << "Removed.\n"; return true; }
    printEditProblem(r);
    return false;
}

void printCheckoutProblem(CheckoutResult r) {
    switch (r) {
    case CheckoutResult::OK:           break;
    case CheckoutResult::NOT_FOUND:    cout << "No such active order.\n"; break;
    case CheckoutResult::NOT_ALLOWED:  cout << "That order cannot be paid from this account.\n"; break;
    case CheckoutResult::NOT_READY:    cout << "That order is not ready yet.\n"; break;
    case CheckoutResult::ALREADY_PAID: cout << "That order has already been paid.\n"; break;
    case CheckoutResult::INSUFFICIENT: cout << "That is not enough to cover the bill.\n"; break;
    case CheckoutResult::BAD_TIP:      cout << "That tip is not allowed.\n"; break;
    }
}

// Show the bill, take the money, settle, save. Used by BOTH the cashier and the customer, so the
// rules and the messages are the same. Returns true when the order was paid.
bool collectPayment(const Actor& who, int orderId, CheckoutService& checkout, OrderManager& orders, PaymentManager& payments) {
    Order order;
    Transaction bill;
    CheckoutResult r = checkout.quote(who, orderId, order, bill);
    if (r != CheckoutResult::OK) { printCheckoutProblem(r); return false; }

    printOrderDetails(order);
    printBill(bill);
    double paid = readDouble("Amount paid (0 to go back): ");
    if (paid == 0) return false;

    Transaction receipt;
    r = checkout.settle(who, orderId, paid, receipt);
    if (r == CheckoutResult::INSUFFICIENT) { cout << "That is not enough to cover " << bill.amountDue() << ".\n"; return false; }
    if (r != CheckoutResult::OK) { printCheckoutProblem(r); return false; }

    cout << "Payment accepted. Change: " << receipt.change << "\n";
    if (receipt.tip > 0) cout << "Thank you for the tip of " << receipt.tip << "!\n";
    cout << "Thank you for dining with us.\n";
    persistSettlement(payments, orders);        // money and order list saved together
    return true;
}

// ---------- customer ----------

// what the customer's Add dish / Remove dish should change: the order being built, or else
// the newest placed order that the kitchen has not started yet (-1 if there is none)
int newestPendingOrderId(const vector<Order>& mine) {
    int id = -1;
    for (const Order& o : mine) {
        if (o.getStatus() == OrderStatus::PENDING) id = o.getId();
    }
    return id;
}

// show the order the customer is still building (it has no number until it is sent)
void printCart(const Order& cart) {
    cout << "Your order for table " << cart.getTableNumber() << " (not sent yet): "
        << cart.itemCount() << " item(s), subtotal " << cart.subtotal() << "\n";
    for (const OrderItem& line : cart.getItems()) {
        cout << "   " << line.quantity << " x " << line.name << " @ " << line.price
            << " = " << line.price * line.quantity << "\n";
    }
}

void printWaitingTimes(const string& username, OrderManager& orders) {
    vector<Order> mine = orders.ordersOf(username);
    if (mine.empty()) { cout << "You have no active orders.\n"; return; }
    for (const Order& o : mine) {
        WaitEstimate e = orders.estimateFor(o.getId());
        cout << "Order #" << o.getId() << " (" << statusToString(o.getStatus()) << "): ";
        if (o.getStatus() == OrderStatus::READY) {
            cout << "ready to be served. You can pay your bill now.\n";
        }
        else if (o.getStatus() == OrderStatus::PREPARING) {
            cout << "being prepared, about " << e.minutes << " minute(s) to go.\n";
        }
        else {
            cout << e.ordersAhead << " order(s) ahead of you, about " << e.minutes << " minute(s).\n";
        }
    }
    cout << "(Rough estimates: " << BASE_PREP_MINUTES << " minutes per order plus " << MINUTES_PER_ITEM
        << " per dish, with up to " << orders.getKitchenStations() << " orders cooked at once; time already spent cooking is taken off.)\n";
}

// Which table is the customer sitting at? Uses their current booking if they have one, and refuses
// a table that is reserved for someone else right now or already has another guest's open order.
// Returns 0 if no usable table was chosen.
int chooseCustomerTable(const string& username, TableService& tables, int tableCount) {
    int today = 0, nowHour = 0;
    localNow(today, nowHour);

    int booked = tables.bookedTableNow(username, today, nowHour);
    if (booked != 0 && readYesNo("You have a booking at table " + to_string(booked) + " right now. Sit there? (y/n): ")) {
        return booked;
    }

    int table = readInt("Your table number (1-" + to_string(tableCount) + "): ");
    string detail;
    switch (tables.checkForCustomer(username, table, today, nowHour, detail)) {
    case TableCheck::OK: break;
    case TableCheck::NO_SUCH_TABLE:
        cout << "There is no such table.\n"; return 0;
    case TableCheck::RESERVED_BY_OTHER:
        cout << "Table " << table << " is reserved for another guest right now. Please choose another table"
            << (booked != 0 ? " (or use your own booked table " + to_string(booked) + ")" : "") << ".\n";
        return 0;
    case TableCheck::BUSY_WITH_OTHER_ORDER:
        cout << "Table " << table << " already has an open order from someone else. Please ask the staff or choose another table.\n";
        return 0;
    case TableCheck::TOO_SMALL: return 0;
    }
    int own = tables.ownOpenOrdersAt(username, table);
    if (own > 0) cout << "Note: you already have " << own << " open order(s) at table " << table << "; this one is billed separately.\n";
    return table;
}

// the two sub-menus of "Pay bill": the bill itself, and the tip
void payBillMenu(const Actor& who, int orderId, CheckoutService& checkout, OrderManager& orders, PaymentManager& payments) {
    while (true) {
        cout << "\n--- PAY BILL (order #" << orderId << ") ---\n"
            << "1. Bill\n"
            << "2. Tip\n"
            << "0. Back\n";
        int choice = readInt("Choose: ");
        if (choice == 0) return;

        if (choice == 1) {
            if (collectPayment(who, orderId, checkout, orders, payments)) return;
        }
        else if (choice == 2) {
            Order order;
            Transaction bill;
            CheckoutResult q = checkout.quote(who, orderId, order, bill);
            if (q != CheckoutResult::OK) { printCheckoutProblem(q); return; }
            double subtotal = roundToCents(order.subtotal());
            cout << "Add a tip on the subtotal of " << subtotal << " (the maximum is the subtotal itself):\n"
                << "1. 5%  (" << roundToCents(subtotal * 0.05) << ")\n"
                << "2. 10% (" << roundToCents(subtotal * 0.10) << ")\n"
                << "3. 15% (" << roundToCents(subtotal * 0.15) << ")\n"
                << "4. Another amount\n"
                << "5. No tip\n";
            int pick = readInt("Choose: ");
            double tip = 0;
            if (pick == 1) tip = roundToCents(subtotal * 0.05);
            else if (pick == 2) tip = roundToCents(subtotal * 0.10);
            else if (pick == 3) tip = roundToCents(subtotal * 0.15);
            else if (pick == 4) tip = readDouble("Tip amount: ");
            else if (pick == 5) tip = 0;
            else { cout << "Invalid choice.\n"; continue; }
            CheckoutResult t = checkout.setTip(who, orderId, tip);
            if (t == CheckoutResult::OK) cout << "Tip set to " << tip << ". Choose Bill to see the new total.\n";
            else if (t == CheckoutResult::BAD_TIP) cout << "The tip must be between 0 and " << subtotal << ".\n";
            else printCheckoutProblem(t);
        }
        else {
            cout << "Invalid choice.\n";
        }
    }
}

void cancelCustomerBooking(const string& username, ReservationManager& reservations) {
    int today = 0, nowHour = 0;
    localNow(today, nowHour);
    vector<Reservation> upcoming = reservations.forCustomer(username, today);
    if (upcoming.empty()) {
        cout << "You have no upcoming bookings to cancel.\n";
        return;
    }
    cout << "Your upcoming bookings:\n";
    for (const Reservation& r : upcoming) cout << "  " << r << "\n";
    int id = readInt("Booking id to cancel (0 = back): ");
    if (id == 0) return;
    if (!readYesNo("Cancel booking #" + to_string(id) + "? (y/n): ")) return;

    switch (reservations.cancelBooking(id, username, today, nowHour)) {
    case CancelBookingResult::OK:
        cout << "Booking #" << id << " was cancelled.\n";
        persistReservations(reservations);
        break;
    case CancelBookingResult::NOT_FOUND:
        cout << "No such booking.\n";
        break;
    case CancelBookingResult::NOT_YOURS:
        cout << "That is not your booking.\n";
        break;
    case CancelBookingResult::ALREADY_PASSED:
        cout << "That booking has already started or passed.\n";
        break;
    }
}

void customerMenu(const Actor& me, MenuManager& menu, OrderManager& orders, PaymentManager& payments,
    ReservationManager& reservations, FeedbackManager& feedback, CheckoutService& checkout, TableService& tables) {
    const string& username = me.username;
    Order cart;               // the order being built, not sent to the kitchen yet
    bool hasCart = false;

    while (true) {
        cout << "\n--- CUSTOMER ---\n"
            << "1. Place order\n"
            << "2. Add dish\n"
            << "3. Remove dish\n"
            << "4. Book a table\n"
            << "5. Waiting time for my order\n"
            << "6. Complaint\n"
            << "7. Review\n"
            << "8. Pay bill\n"
            << "9. Cancel order\n"
            << "10. Cancel a booking\n"
            << "0. Back\n";
        int choice = readInt("Choose: ");

        if (choice == 0) {
            if (hasCart && !cart.isEmpty() &&
                !readYesNo("Your order has not been sent to the kitchen and will be lost. Go back anyway? (y/n): ")) {
                continue;
            }
            return;
        }

        if (choice == 1) {                                   // ----- place order -----
            if (!hasCart) {
                int table = chooseCustomerTable(username, tables, reservations.tableCount());
                if (table == 0) continue;
                cart = Order(0, table);
                hasCart = true;
                cout << "Order started for table " << table << ". Choose your dishes.\n";
            }
            if (cart.isEmpty()) {
                addDishesInteractively(menu, [&](const MenuItem& i, int q) { return cart.tryAdd(i, q); }, true);
            }
            if (cart.isEmpty()) {
                cout << "Nothing ordered yet. Choose Place order again when you are ready.\n";
                continue;
            }
            printCart(cart);
            if (!readYesNo("Send this order to the kitchen? (y/n): ")) {
                cout << "Your order is kept. Use Add dish or Remove dish, then choose Place order to send it.\n";
                continue;
            }
            int id = orders.placeOrder(me, cart.getTableNumber(), cart);
            if (id == -1) {
                cout << "Sorry, the order could not be placed.\n";
                continue;
            }
            hasCart = false;
            cart = Order();
            persistOrders(orders);
            WaitEstimate e = orders.estimateFor(id);
            cout << "Order #" << id << " sent to the kitchen. Estimated wait: about " << e.minutes << " minute(s).\n";
        }
        else if (choice == 2 || choice == 3) {               // ----- add / remove dish -----
            bool adding = (choice == 2);
            if (hasCart) {                                   // the order being built
                cout << (adding ? "Adding to" : "Removing from") << " the order you are building.\n";
                if (adding) {
                    addDishesInteractively(menu, [&](const MenuItem& i, int q) { return cart.tryAdd(i, q); }, true);
                }
                else if (cart.isEmpty()) {
                    cout << "Your order is empty.\n";
                }
                else {
                    printCart(cart);
                    removeDishInteractively([&](int id, int q) { return cart.tryRemove(id, q, true); });
                }
                continue;
            }
            vector<Order> mine = orders.ordersOf(username);  // a placed order the kitchen has not started
            int target = newestPendingOrderId(mine);
            if (target == -1) {
                cout << (mine.empty() ? "You have no order yet. Choose Place order first.\n"
                    : "The kitchen has already started your order, so it can no longer be changed. Place a new order instead.\n");
                continue;
            }
            optional<Order> current = orders.findOrder(target);
            if (!current) continue;
            cout << (adding ? "Adding to" : "Removing from") << " your order #" << target << " (the kitchen has not started it yet).\n";
            bool changed = false;
            if (adding) {
                addDishesInteractively(menu, [&](const MenuItem& i, int q) {
                    EditResult r = orders.addDishToOrder(me, target, i, q);
                    if (r == EditResult::OK) changed = true;
                    return r;
                    }, false);
            }
            else {
                printOrderDetails(*current);
                changed = removeDishInteractively([&](int id, int q) { return orders.removeDishFromOrder(me, target, id, q); });
            }
            if (changed) persistOrders(orders);
        }
        else if (choice == 4) {                              // ----- book a table -----
            int today = 0, nowHour = 0;
            localNow(today, nowHour);
            vector<Reservation> mine = reservations.forCustomer(username, today);
            if (!mine.empty()) {
                cout << "Your upcoming bookings:\n";
                for (const Reservation& r : mine) cout << "  " << r << "\n";
            }
            cout << "Booking hours: start times from " << ReservationManager::OPEN_HOUR << ":00 to "
                << ReservationManager::LAST_START_HOUR << ":00. A booking holds the table for "
                << ReservationManager::DINING_HOURS << " hours. Tables seat up to "
                << ReservationManager::largestTable() << ".\n";
            int party = readInt("Party size: ");
            string dateText = readLine("Date (YYYY-MM-DD): ");
            int date = 0;
            if (!parseDate(dateText, date)) { cout << "That is not a valid date. Use the form YYYY-MM-DD.\n"; continue; }
            int hour = readInt("Start hour (" + to_string(ReservationManager::OPEN_HOUR) + "-"
                + to_string(ReservationManager::LAST_START_HOUR) + "): ");
            Reservation made;
            switch (reservations.book(username, party, date, hour, today, nowHour, made)) {
            case BookResult::OK:
                cout << "Booked! " << made << ".\n";
                persistReservations(reservations);
                break;
            case BookResult::BAD_PARTY:
                cout << "Party size must be from 1 to " << ReservationManager::largestTable() << ".\n"; break;
            case BookResult::BAD_DATE:
                cout << "That is not a valid date.\n"; break;
            case BookResult::BAD_HOUR:
                cout << "Bookings start between " << ReservationManager::OPEN_HOUR << " and "
                    << ReservationManager::LAST_START_HOUR << ".\n"; break;
            case BookResult::PAST:
                cout << "That time has already passed.\n"; break;
            case BookResult::NO_TABLE:
                cout << "Sorry, no table for " << party << " is free then. Please try another time.\n"; break;
            }
        }
        else if (choice == 5) {                              // ----- waiting time -----
            printWaitingTimes(username, orders);
        }
        else if (choice == 6) {                              // ----- complaint -----
            vector<Order> mine = orders.ordersOf(username);
            if (!mine.empty()) {
                cout << "Your open orders:";
                for (const Order& o : mine) cout << " #" << o.getId();
                cout << "\n";
            }
            int orderId = readInt("Order number it is about (0 if it is not about one order): ");
            if (orderId < 0) { cout << "That is not a valid order number.\n"; continue; }
            string text = readLine("Please describe the problem: ");
            int id = feedback.addComplaint(username, orderId, text);
            if (id == FEEDBACK_NOT_YOUR_ORDER) {
                cout << "Order #" << orderId << " is not one of your orders. Use 0 for a general complaint.\n";
                continue;
            }
            if (id == FEEDBACK_INVALID) {
                cout << "Please write what went wrong.\n";
            }
            else {
                cout << "Thank you. Complaint #" << id << " has been recorded; the manager will look at it.\n";
                persistComplaints(feedback);
            }
            vector<Complaint> filed = feedback.complaintsOf(username);
            cout << "Your complaints:\n";
            for (const Complaint& c : filed) cout << "  " << c << "\n";
        }
        else if (choice == 7) {                              // ----- review -----
            int rating = readInt("Rating from 1 (poor) to 5 (excellent): ");
            if (rating < 1 || rating > 5) { cout << "The rating must be from 1 to 5.\n"; continue; }
            string comment = readLine("Comment (optional): ");
            int id = feedback.addReview(username, rating, comment);
            if (id == FEEDBACK_NO_VISIT) {
                cout << "Reviews can be written after you have paid for a meal here.\n";
            }
            else if (id == FEEDBACK_INVALID) {
                cout << "Sorry, the review could not be saved.\n";
            }
            else {
                persistReviews(feedback);
                cout << "Thank you for your review! Average rating: " << feedback.averageRating()
                    << " from " << feedback.reviewCount() << " review(s).\n";
            }
        }
        else if (choice == 8) {                              // ----- pay bill -----
            vector<Order> mine = orders.ordersOf(username);
            vector<int> payable;
            for (const Order& o : mine) {
                if (o.getStatus() == OrderStatus::READY) payable.push_back(o.getId());
            }
            if (payable.empty()) {
                cout << (mine.empty() ? "You have no orders to pay.\n"
                    : "Your order is not ready yet. You can pay once it has been served.\n");
                continue;
            }
            int id = payable[0];
            if (payable.size() > 1) {
                cout << "Orders ready to pay:\n";
                for (int pid : payable) cout << "  #" << pid << "\n";
                id = readInt("Order id to pay: ");
                if (find(payable.begin(), payable.end(), id) == payable.end()) {
                    cout << "That is not one of your ready orders.\n";
                    continue;
                }
            }
            payBillMenu(me, id, checkout, orders, payments);
        }
        else if (choice == 9) {                              // ----- cancel order -----
            if (hasCart && !cart.isEmpty()) {
                if (readYesNo("Throw away the order you are building (not sent yet)? (y/n): ")) {
                    hasCart = false;
                    cart = Order();
                    cout << "Your unsent order was cancelled.\n";
                    continue;
                }
            }
            vector<Order> mine = orders.ordersOf(username);
            vector<Order> cancellable;
            for (const Order& o : mine) {
                if (o.getStatus() == OrderStatus::PENDING) cancellable.push_back(o);
            }
            if (cancellable.empty()) {
                cout << (mine.empty() ? "You have no order to cancel.\n"
                    : "The kitchen has already started your order, so it cannot be cancelled now.\n");
                continue;
            }
            cout << "Orders you can still cancel:\n";
            for (const Order& o : cancellable) printOrderDetails(o);
            int id = readInt("Order id to cancel (0 = keep them): ");
            if (id == 0) continue;
            if (!readYesNo("Cancel order #" + to_string(id) + "? (y/n): ")) continue;
            switch (orders.cancelOrder(me, id)) {
            case CancelResult::OK:
                cout << "Order #" << id << " was cancelled.\n";
                persistOrders(orders);
                break;
            case CancelResult::NOT_FOUND:       cout << "No such order.\n"; break;
            case CancelResult::NOT_YOURS:       cout << "That is not your order.\n"; break;
            case CancelResult::ALREADY_STARTED: cout << "The kitchen has already started that order, so it cannot be cancelled.\n"; break;
            case CancelResult::NOT_ALLOWED:     cout << "Your account is not allowed to do that.\n"; break;
            }
        }
        else if (choice == 10) {                             // ----- cancel booking -----
            cancelCustomerBooking(username, reservations);
        }
        else {
            cout << "Invalid choice.\n";
        }
    }
}

// ---------- staff screens for the customer features ----------

void adminComplaints(const Actor& me, FeedbackManager& feedback) {
    vector<Complaint> all = feedback.allComplaints();
    if (all.empty()) { cout << "There are no complaints.\n"; return; }
    for (const Complaint& c : all) cout << c << "\n";
    cout << feedback.openComplaintCount() << " open complaint(s).\n";
    if (feedback.openComplaintCount() == 0) return;
    int id = readInt("Complaint id to resolve (0 = back): ");
    if (id == 0) return;
    string reply = readLine("Reply to the customer (optional): ");
    switch (feedback.resolveComplaint(me, id, reply)) {
    case ResolveResult::OK:
        cout << "Marked as resolved.\n";
        persistComplaints(feedback);
        break;
    case ResolveResult::NOT_FOUND:        cout << "No such complaint.\n"; break;
    case ResolveResult::ALREADY_RESOLVED: cout << "That complaint is already resolved.\n"; break;
    case ResolveResult::NOT_ALLOWED:      cout << "Your account is not allowed to do that.\n"; break;
    }
}

void adminReviews(FeedbackManager& feedback) {
    vector<Review> all = feedback.allReviews();
    if (all.empty()) { cout << "There are no reviews yet.\n"; return; }
    for (const Review& r : all) cout << r << "\n";
    cout << "Average rating: " << feedback.averageRating() << " from " << all.size() << " review(s).\n";
}

void showReservationsForDate(ReservationManager& reservations) {
    int today = 0, nowHour = 0;
    localNow(today, nowHour);
    string text = readLine("Date (YYYY-MM-DD, blank for today): ");
    int date = today;
    if (!text.empty() && !parseDate(text, date)) { cout << "That is not a valid date.\n"; return; }
    vector<Reservation> found = reservations.onDate(date);
    if (found.empty()) { cout << "No bookings on " << formatDate(date) << ".\n"; return; }
    cout << "Bookings on " << formatDate(date) << ":\n";
    for (const Reservation& r : found) cout << "  " << r << " (" << r.customer << ")\n";
}

// ---------- admin ----------

void adminMenu(const Actor& me, MenuManager& menu, AuthManager& auth, FeedbackManager& feedback) {
    auto save = [&]() {
        if (!repo->saveMenu(menu)) cout << "Warning: could not save the menu to disk.\n";
        };

    while (true) {
        cout << "\n--- ADMIN ---\n"
            << "1. Add menu item\n"
            << "2. Show menu\n"
            << "3. Filter by price range\n"
            << "4. Update a price\n"
            << "5. Remove an item\n"
            << "6. Add an account (staff or customer)\n"
            << "7. Complaints\n"
            << "8. Reviews\n"
            << "0. Log out\n";
        int choice = readInt("Choose: ");

        if (choice == 0) return;

        if (choice == 1) {
            string name = readLine("Name: ");
            string category = readLine("Category: ");
            double price = readDouble("Price: ");
            int id = menu.addItem(me, name, category, price);
            if (id == -1) {
                cout << "A name and a positive price are required.\n";
            }
            else {
                cout << "Added with id " << id << ".\n";
                save();
            }
        }
        else if (choice == 2) {
            printMenu(menu);
        }
        else if (choice == 3) {
            double low = readDouble("Lowest price: ");
            double high = readDouble("Highest price: ");
            vector<MenuItem> found = menu.itemsInPriceRange(low, high);
            if (found.empty()) cout << "No items in that range.\n";
            for (const MenuItem& m : found) cout << m << "\n";
        }
        else if (choice == 4) {
            printMenu(menu);
            int id = readInt("Item id: ");
            double price = readDouble("New price: ");
            if (!MenuManager::validPrice(price)) {
                cout << "Price must be positive.\n";
            }
            else if (menu.updatePrice(me, id, price)) {
                cout << "Price updated.\n";
                save();
            }
            else {
                cout << "No such item.\n";
            }
        }
        else if (choice == 5) {
            printMenu(menu);
            int id = readInt("Item id to remove: ");
            if (menu.removeItem(me, id)) {
                cout << "Removed.\n";
                save();
            }
            else {
                cout << "No such item.\n";
            }
        }
        else if (choice == 6) {
            string username = readLine("New username: ");
            string password = readLine("Password: ");
            cout << "Role: 1 = Admin, 2 = Waiter, 3 = Chef, 4 = Cashier, 5 = Customer\n";
            int r = readInt("Role: ");
            if (r < 1 || r > 5) {
                cout << "Invalid role.\n";
            }
            else {
                Role role = (r == 1) ? Role::ADMIN : (r == 2) ? Role::WAITER
                    : (r == 3) ? Role::CHEF : (r == 4) ? Role::CASHIER : Role::CUSTOMER;
                if (auth.addUser(me, username, password, role)) {
                    cout << "Account created.\n";
                    persistUsers(auth);
                }
                else {
                    cout << "Could not create it (empty fields, a '|' or line-break character, or that username already exists).\n";
                }
            }
        }
        else if (choice == 7) {
            adminComplaints(me, feedback);
        }
        else if (choice == 8) {
            adminReviews(feedback);
        }
        else {
            cout << "Invalid choice.\n";
        }
    }
}

// ---------- waitlist (reached from the waiter menu) ----------

// Seat the next party: show who is next and which table fits, make sure the table is really free
// (no booking right now, no open order), then take them off the list.
void seatNextWithTable(WaitlistManager& waitlist, TableService& tables, int tableCount) {
    Customer next;
    if (!waitlist.peekNext(next)) { cout << "The waitlist is empty.\n"; return; }

    int today = 0, nowHour = 0;
    localNow(today, nowHour);
    cout << "Next: " << next << "\n";
    int suggestion = tables.suggestTableForParty(next.partySize, today, nowHour);
    if (suggestion == 0) {
        cout << "No table that fits " << next.partySize << " is free right now (booked or occupied).\n";
        if (!readYesNo("Seat them anyway at a table you choose? (y/n): ")) return;
    }
    else {
        cout << "Suggested table: " << suggestion << " (seats " << ReservationManager::tableCapacity(suggestion) << ").\n";
    }

    int table = readInt("Table to seat them at (1-" + to_string(tableCount) + ", 0 = not now): ");
    if (table == 0) return;
    string holder;
    switch (tables.checkForParty(next.partySize, table, today, nowHour, holder)) {
    case TableCheck::OK: break;
    case TableCheck::NO_SUCH_TABLE:
        cout << "There is no such table.\n"; return;
    case TableCheck::TOO_SMALL:
        cout << "Table " << table << " seats only " << ReservationManager::tableCapacity(table) << ".\n"; return;
    case TableCheck::RESERVED_BY_OTHER:
        cout << "Table " << table << " is booked for " << holder << " right now.\n"; return;
    case TableCheck::BUSY_WITH_OTHER_ORDER:
        cout << "Table " << table << " still has an unpaid order.\n"; return;
    }
    Customer seated;
    if (waitlist.seatNext(seated)) {
        cout << "Seat " << seated << " at table " << table << ".\n";
        persistWaitlist(waitlist);
    }
}

void waitlistMenu(WaitlistManager& waitlist, TableService& tables, int tableCount) {
    while (true) {
        cout << "\n--- WAITLIST ---\n"
            << "1. Add a customer\n"
            << "2. View the waitlist\n"
            << "3. Seat the next customer (choose a table)\n"
            << "4. Skip the next customer (send to the back)\n"
            << "5. Remove a customer by position\n"
            << "0. Back\n";
        int choice = readInt("Choose: ");

        if (choice == 0) return;

        if (choice == 1) {
            string name = readLine("Customer name: ");
            int size = readInt("Party size: ");
            if (waitlist.addCustomer(name, size)) {
                cout << "Added to the waitlist.\n";
                persistWaitlist(waitlist);
            }
            else {
                cout << "A name and a party size of at least 1 are required.\n";
            }
        }
        else if (choice == 2) {
            if (waitlist.size() == 0) cout << "The waitlist is empty.\n";
            else waitlist.print();
        }
        else if (choice == 3) {
            seatNextWithTable(waitlist, tables, tableCount);
        }
        else if (choice == 4) {
            if (waitlist.skipNext()) {
                cout << "Moved to the back.\n";
                persistWaitlist(waitlist);
            }
            else {
                cout << "Need at least 2 customers to skip.\n";
            }
        }
        else if (choice == 5) {
            if (waitlist.size() == 0) { cout << "The waitlist is empty.\n"; continue; }
            waitlist.print();
            int position = readInt("Position to remove: ");
            Customer removed;
            if (waitlist.removeAt(position, removed)) {
                cout << "Removed " << removed << ".\n";
                persistWaitlist(waitlist);
            }
            else {
                cout << "No customer at that position.\n";
            }
        }
        else {
            cout << "Invalid choice.\n";
        }
    }
}

// ---------- waiter ----------

void waiterMenu(const Actor& me, MenuManager& menu, OrderManager& orders, WaitlistManager& waitlist,
    ReservationManager& reservations, TableService& tables) {
    while (true) {
        cout << "\n--- WAITER (" << me.username << ") ---\n"
            << "1. Start a new order\n"
            << "2. Add an item to the order\n"
            << "3. Remove an item from the order\n"
            << "4. Undo\n"
            << "5. Redo\n"
            << "6. View current order\n"
            << "7. Submit order to the kitchen\n"
            << "8. View active orders\n"
            << "9. Waitlist\n"
            << "10. Table bookings\n"
            << "11. Cancel an order the kitchen has not started\n"
            << "0. Log out\n";
        int choice = readInt("Choose: ");

        if (choice == 0) return;

        if (choice == 1) {
            if (orders.hasDraftOrder(me.username) && !orders.currentDraft(me.username).isEmpty() &&
                !readYesNo("You have an unsubmitted order. Discard it and start a new one? (y/n): ")) {
                cout << "Keeping the current order.\n";
                continue;
            }
            int table = readInt("Table number (1-" + to_string(reservations.tableCount()) + "): ");
            if (table < 1 || table > reservations.tableCount()) { cout << "There is no such table.\n"; continue; }
            int today = 0, nowHour = 0;
            localNow(today, nowHour);
            string holder;
            if (reservations.tableHeldNow(table, today, nowHour, holder)) {
                cout << "Note: table " << table << " is booked by " << holder << " right now.\n";
            }
            int id = orders.startOrder(me, table);
            if (id == -1) {
                cout << "The order could not be started.\n";
                continue;
            }
            cout << "Started order #" << id << " for table " << table << ".\n";
        }
        else if (choice == 2) {
            if (!orders.hasDraftOrder(me.username)) { cout << "Start an order first.\n"; continue; }
            addDishesInteractively(menu, [&](const MenuItem& i, int q) {
                return orders.addToDraft(me, i, q) ? EditResult::OK : EditResult::BAD_QUANTITY;
                }, false);
        }
        else if (choice == 3) {
            if (!orders.hasDraftOrder(me.username)) { cout << "Start an order first.\n"; continue; }
            printOrderDetails(orders.currentDraft(me.username));
            removeDishInteractively([&](int id, int q) {
                return orders.removeFromDraft(me, id, q) ? EditResult::OK : EditResult::NOT_IN_ORDER;
                });
        }
        else if (choice == 4) {
            cout << (orders.undo(me) ? "Undone.\n" : "Nothing to undo.\n");
        }
        else if (choice == 5) {
            cout << (orders.redo(me) ? "Redone.\n" : "Nothing to redo.\n");
        }
        else if (choice == 6) {
            if (!orders.hasDraftOrder(me.username)) cout << "No order in progress.\n";
            else printOrderDetails(orders.currentDraft(me.username));
        }
        else if (choice == 7) {
            int id = orders.submitOrder(me);
            if (id == -1) {
                cout << "Nothing to submit (start an order and add items first).\n";
            }
            else {
                cout << "Order #" << id << " sent to the kitchen.\n";
                persistOrders(orders);
            }
        }
        else if (choice == 8) {
            if (orders.activeCount() == 0) cout << "No active orders.\n";
            else orders.printActive();
        }
        else if (choice == 9) {
            waitlistMenu(waitlist, tables, reservations.tableCount());
        }
        else if (choice == 10) {
            showReservationsForDate(reservations);
        }
        else if (choice == 11) {
            vector<Order> pending = orders.ordersByStatus(OrderStatus::PENDING);
            if (pending.empty()) { cout << "No order is waiting for the kitchen.\n"; continue; }
            cout << "Orders the kitchen has not started:\n";
            for (const Order& o : pending) cout << "  " << o << "\n";
            int id = readInt("Order id to cancel (0 = back): ");
            if (id == 0) continue;
            if (!readYesNo("Cancel order #" + to_string(id) + "? (y/n): ")) continue;
            switch (orders.cancelUnstartedOrder(me, id)) {
            case CancelResult::OK:
                cout << "Order #" << id << " was cancelled.\n";
                persistOrders(orders);
                break;
            case CancelResult::NOT_FOUND:       cout << "No such order.\n"; break;
            case CancelResult::ALREADY_STARTED: cout << "The kitchen has already started that order, so it cannot be cancelled.\n"; break;
            case CancelResult::NOT_YOURS:
            case CancelResult::NOT_ALLOWED:     cout << "Your account is not allowed to do that.\n"; break;
            }
        }
        else {
            cout << "Invalid choice.\n";
        }
    }
}

// ---------- chef ----------

void chefMenu(const Actor& me, OrderManager& orders) {
    while (true) {
        cout << "\n--- CHEF ---\n"
            << "1. Start the next order in the queue\n"
            << "2. Mark an order as ready\n"
            << "3. How many orders are waiting?\n"
            << "0. Log out\n";
        int choice = readInt("Choose: ");

        if (choice == 0) return;

        if (choice == 1) {
            int id = orders.startNextInKitchen(me);
            optional<Order> started = (id == -1) ? nullopt : orders.findOrder(id);
            if (!started) {
                cout << "No orders waiting.\n";
            }
            else {
                cout << "Now preparing:\n";
                printOrderDetails(*started);
                persistOrders(orders);
            }
        }
        else if (choice == 2) {
            int id = readInt("Order id: ");
            if (orders.markReady(me, id)) {
                cout << "Marked as ready.\n";
                persistOrders(orders);
            }
            else {
                cout << "That order is not being prepared.\n";
            }
        }
        else if (choice == 3) {
            cout << orders.kitchenQueueSize() << " order(s) waiting.\n";
        }
        else {
            cout << "Invalid choice.\n";
        }
    }
}

// ---------- cashier ----------

void cashierMenu(const Actor& me, OrderManager& orders, PaymentManager& payments, CheckoutService& checkout) {
    while (true) {
        cout << "\n--- CASHIER ---\n"
            << "1. Take a payment\n"
            << "2. Transaction history (newest first)\n"
            << "3. Total revenue\n"
            << "0. Log out\n";
        int choice = readInt("Choose: ");

        if (choice == 0) return;

        if (choice == 1) {
            if (orders.activeCount() == 0) { cout << "No active orders.\n"; continue; }
            orders.printActive();
            int id = readInt("Order id to pay: ");
            collectPayment(me, id, checkout, orders, payments);       // same code the customer uses
        }
        else if (choice == 2) {
            if (payments.count() == 0) cout << "No payments yet.\n";
            else payments.printHistory();
        }
        else if (choice == 3) {
            cout << "Total revenue: " << payments.totalRevenue()
                << " from " << payments.count() << " payment(s).\n";
            if (payments.totalTips() > 0) cout << "Tips received (not included in revenue): " << payments.totalTips() << "\n";
        }
        else {
            cout << "Invalid choice.\n";
        }
    }
}

void customerSignUp(AuthManager& auth) {
    string username = readLine("Choose a username: ");
    string password = readLine("Choose a password: ");
    switch (auth.registerCustomer(username, password)) {
    case RegisterResult::OK:
        cout << "Account created! You can now log in as " << username << ".\n";
        persistUsers(auth);
        break;
    case RegisterResult::EMPTY_FIELDS:
        cout << "Username and password cannot be empty.\n";
        break;
    case RegisterResult::INVALID_CHARS:
        cout << "Username and password cannot contain '|' or line breaks.\n";
        break;
    case RegisterResult::DUPLICATE_USERNAME:
        cout << "That username is already taken.\n";
        break;
    }
}

// ---------- main ----------

int main() {
    cout << fixed << setprecision(2);

    MenuManager menu;
    OrderManager orders;
    WaitlistManager waitlist;
    PaymentManager payments;
    AuthManager auth;
    ReservationManager reservations;
    FeedbackManager feedback;
    feedback.attachVisitRecords(orders, payments);     // complaints and reviews are checked against real visits
    CheckoutService checkout(orders, payments);
    TableService tables(orders, reservations);

    FileHandler::ensureDataDir();
    Logger::configure("logs/restaurant.log");
    const BackupResult backup = BackupManager::createBackup("data", "backups");
    if (backup.success) Logger::info("Startup backup created at " + backup.path);
    else Logger::warning("Startup backup skipped: " + backup.message);
    SqliteRepository sqliteRepository("data/restaurant.db");
    FileRepository legacyRepository;
    repo = &sqliteRepository;
    // Import the old flat-file installation once, only when the SQLite database is empty.
    Repository* startupSource = sqliteRepository.hasStoredData() ? repo : &legacyRepository;
    Logger::info("Restaurant Hub starting; SQLite repository selected.");

    // menu
    int skipped = 0;
    if (startupSource->loadMenu(menu, skipped)) {
        cout << "Loaded " << menu.size() << " menu item(s) from storage.\n";
        if (skipped > 0) cout << "(" << skipped << " damaged line(s) were skipped.)\n";
    }
    else {
        // first run: start with a few items, and save them
        menu.addItem("Biryani", "Main", 500);
        menu.addItem("Karahi", "Main", 300);
        menu.addItem("Naan", "Bread", 50);
        menu.addItem("Lassi", "Drink", 150);
        repo->saveMenu(menu);
        cout << "No saved menu found, so starter items were added.\n";
    }

    // accounts
    int skippedUsers = 0;
    bool wasPlainText = false;
    if (!startupSource->loadUsers(auth, skippedUsers, &wasPlainText) || auth.userCount() == 0) {
        auth.addStarterAccounts();
        persistUsers(auth);
        cout << "No saved accounts found, so starter accounts were created.\n";
    }
    else {
        cout << "Loaded " << auth.userCount() << " account(s) from storage.\n";
        if (skippedUsers > 0) cout << "(" << skippedUsers << " damaged line(s) were skipped.)\n";
        if (wasPlainText) {
            persistUsers(auth);          // store the upgraded salted password hashes
            cout << "Passwords in the accounts file were converted to salted hashes.\n";
        }
    }

    // the service itself: orders, waitlist and payments (nothing to report on a first run)
    int skippedOrders = 0, skippedWaitlist = 0, skippedPayments = 0;
    bool hadOrders = startupSource->loadOrders(orders, skippedOrders);
    bool hadWaitlist = startupSource->loadWaitlist(waitlist, skippedWaitlist);
    bool hadPayments = startupSource->loadTransactions(payments, skippedPayments);

    // table bookings, complaints and reviews
    int skippedBookings = 0, skippedComplaints = 0, skippedReviews = 0;
    bool hadBookings = startupSource->loadReservations(reservations, skippedBookings);
    bool hadComplaints = startupSource->loadComplaints(feedback, skippedComplaints);
    bool hadReviews = startupSource->loadReviews(feedback, skippedReviews);
    if (hadBookings || hadComplaints || hadReviews) {
        cout << "Restored " << reservations.count() << " booking(s), " << feedback.complaintCount()
            << " complaint(s) and " << feedback.reviewCount() << " review(s) from storage.\n";
        int damaged = skippedBookings + skippedComplaints + skippedReviews;
        if (damaged > 0) cout << "(" << damaged << " damaged line(s) were skipped.)\n";
    }

    // a crash between saving a payment and saving the order list could leave a paid order behind
    int alreadyPaid = orders.dropOrdersWhere([&](int id) { return payments.hasPaid(id); });
    if (alreadyPaid > 0) {
        cout << "Removed " << alreadyPaid << " order(s) that were already paid.\n";
        persistOrders(orders);
    }

    if (hadOrders || hadWaitlist || hadPayments) {
        cout << "Restored " << orders.activeCount() << " active order(s), "
            << waitlist.size() << " waiting customer(s) and "
            << payments.count() << " payment(s) from storage.\n";
        int damaged = skippedOrders + skippedWaitlist + skippedPayments;
        if (damaged > 0) cout << "(" << damaged << " damaged line(s) were skipped.)\n";
    }

    // Commit imported legacy data and normalize all loaded state into SQLite before service begins.
    repo->saveMenu(menu);
    repo->saveUsers(auth);
    repo->saveOrders(orders);
    repo->saveWaitlist(waitlist);
    repo->saveReservations(reservations);
    repo->saveComplaints(feedback);
    repo->saveReviews(feedback);
    repo->saveSettlement(payments, orders);

    cout << "\n=== RESTAURANT HUB ===\n";

    while (true) {
        cout << "\n--- LOGIN ---\n"
            << "1. Log in\n"
            << "2. Sign up (new customer)\n"
            << "0. Exit\n";
        int entryChoice = readInt("Choose: ");
        if (entryChoice == 0) break;
        if (entryChoice == 2) {
            customerSignUp(auth);
            continue;
        }
        if (entryChoice != 1) {
            cout << "Invalid choice.\n";
            continue;
        }

        string username = readLine("Username: ");
        if (username.empty()) continue;

        // lockout is decided by AuthManager alone, per account: it never blocks the program
        // and one account's failed attempts never affect anyone else
        int lockSecs = auth.remainingLockoutSeconds(username);
        if (lockSecs > 0) {
            cout << "That account is temporarily locked after too many wrong passwords. Try again in "
                << lockSecs << " second(s).\n";
            continue;
        }

        string password = readLine("Password: ");

        User user;
        LoginResult result = auth.authenticate(username, password, user);
        if (result != LoginResult::OK) {
            if (result == LoginResult::INACTIVE) cout << "That account is inactive.\n";
            else if (result == LoginResult::LOCKED_OUT) cout << "That account is temporarily locked.\n";
            else cout << "Wrong username or password.\n";

            int nowLocked = auth.remainingLockoutSeconds(username);
            if (result == LoginResult::BAD_CREDENTIALS && nowLocked > 0) {
                cout << "Too many failed attempts: that account is locked for " << nowLocked << " second(s).\n";
            }
            continue;
        }

        Actor me(user);
        cout << "\nWelcome, " << user.getUsername() << " (" << roleToString(user.getRole()) << ").\n";

        switch (user.getRole()) {
        case Role::ADMIN:    adminMenu(me, menu, auth, feedback); break;
        case Role::WAITER:   waiterMenu(me, menu, orders, waitlist, reservations, tables); break;
        case Role::CHEF:     chefMenu(me, orders); break;
        case Role::CASHIER:  cashierMenu(me, orders, payments, checkout); break;
        case Role::CUSTOMER: customerMenu(me, menu, orders, payments, reservations, feedback, checkout, tables); break;
        }
        cout << "\nLogged out.\n";
    }

    cout << "Goodbye!\n";
    return 0;
}
