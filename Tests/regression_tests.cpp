// Regression tests for the bugs fixed in this version.
// No framework needed. Build and run from the project folder (see README "Tests"):
//   g++ -std=c++17 -I. Tests/regression_tests.cpp -o regression_tests && ./regression_tests
// The tests work inside a temporary folder, so your real data/ folder is never touched.
#include <iostream>
#include <filesystem>
#include <fstream>
#include <limits>
#include <type_traits>
#include "../Managers/MenuManager.h"
#include "../Managers/AuthManager.h"
#include "../Managers/OrderManager.h"
#include "../Managers/PaymentManager.h"
#include "../Managers/WaitlistManager.h"
#include "../Managers/ReservationManager.h"
#include "../Managers/FeedbackManager.h"
#include "../Managers/CheckoutService.h"
#include "../Managers/TableService.h"
#include "../Utils/FileHandler.h"
#include "../Utils/Repository.h"
#include "TestFramework.h"

namespace fs = std::filesystem;

// 1. copying a node-based structure would free its nodes twice, so it must not compile
static_assert(!std::is_copy_constructible<Stack<int>>::value, "Stack must not be copyable");
static_assert(!std::is_copy_constructible<Queue<int>>::value, "Queue must not be copyable");
static_assert(!std::is_copy_constructible<DoublyLinkedList<int>>::value, "DoublyLinkedList must not be copyable");
static_assert(!std::is_copy_constructible<CircularLinkedList<int>>::value, "CircularLinkedList must not be copyable");
static_assert(!std::is_copy_assignable<Stack<int>>::value, "Stack must not be assignable");

static void writeFile(const std::string& path, const std::string& text) {
    std::ofstream out(path);
    out << text;
}

static void testAccountsWithSpecialCharacters() {
    std::cout << "accounts: '|' and line breaks are rejected, so no account is lost on restart\n";
    AuthManager a;
    a.addStarterAccounts();
    CHECK(!a.addUser("bob", "pa|ss", Role::CHEF));
    CHECK(!a.addUser("bo|b", "pass", Role::CHEF));
    CHECK(!a.addUser("bob", "pa\nss", Role::CHEF));
    CHECK(a.addUser("bob", "pa ss!", Role::CHEF));
    CHECK(FileHandler::saveUsers(a));
    AuthManager b;
    int skipped = 0;
    CHECK(FileHandler::loadUsers(b, skipped));
    CHECK(skipped == 0);
    CHECK(b.userCount() == 6);   // 5 starter accounts (including the customer) + bob
    User u;
    CHECK(b.login("bob", "pa ss!", u));
}

static void testPriceValidation() {
    std::cout << "menu: NaN, infinity, zero and negative prices are rejected\n";
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    MenuManager m;
    CHECK(m.addItem("A", "x", nan) == -1);
    CHECK(m.addItem("A", "x", inf) == -1);
    CHECK(m.addItem("A", "x", 0) == -1);
    CHECK(m.addItem("A", "x", -5) == -1);
    CHECK(m.addItem("", "x", 10) == -1);
    int id = m.addItem("Soup", "Starter", 120);
    CHECK(id == 1);                       // rejected items did not use up ids
    CHECK(!m.updatePrice(id, nan));
    CHECK(!m.updatePrice(id, inf));
    CHECK(!m.updatePrice(id, -1));
    CHECK(m.getItem(id)->price == 120);
    CHECK(m.updatePrice(id, 130));
    CHECK(m.size() == 1);

    // a damaged menu file with nan / inf prices must not load them
    writeFile("data/menu.dat", "RESTAURANTHUB_MENU 1\n5\n1|Good|Main|100.00\n2|Bad|Main|nan\n3|Worse|Main|inf\n4|Neg|Main|-3\n");
    MenuManager loaded;
    int skipped = 0;
    CHECK(FileHandler::loadMenu(loaded, skipped));
    CHECK(loaded.size() == 1);
    CHECK(skipped == 3);
}

static void testMoneyRounding() {
    std::cout << "money: totals are rounded to cents and exact payment is accepted\n";
    Order order(101, 4);
    order.addItem(MenuItem(1, "Tea", "Drink", 0.10), 1);
    order.addItem(MenuItem(2, "Cake", "Dessert", 0.20), 1);   // 0.1 + 0.2 is 0.30000000000000004 in binary
    order.setStatus(OrderStatus::READY);
    PaymentManager p;
    Transaction bill = p.billFor(order);
    CHECK(bill.subtotal == 0.30);
    CHECK(bill.tax == 0.03);
    CHECK(bill.total == 0.33);

    Transaction receipt;
    CHECK(!p.pay(order, 0.32, receipt));    // one cent short
    CHECK(p.pay(order, 0.33, receipt));     // exact amount works
    CHECK(receipt.change == 0.0);

    Order odd(102, 1);
    odd.addItem(MenuItem(1, "Thing", "x", 33.33), 1);       // 33.33 + 10% = 36.663 -> 36.66
    odd.setStatus(OrderStatus::READY);
    Transaction b2 = p.billFor(odd);
    CHECK(b2.tax == 3.33);
    CHECK(b2.total == 36.66);
    CHECK(!Transaction(1, 1, 10.0, std::numeric_limits<double>::infinity()).isPaidInFull());
    CHECK(!Transaction(1, 1, 10.0, std::numeric_limits<double>::quiet_NaN()).isPaidInFull());
}

static void testNoDoublePayment() {
    std::cout << "payments: an order cannot be paid twice, even after a crash between the two saves\n";
    OrderManager orders;
    PaymentManager payments;
    int id = orders.startOrder(3);
    orders.addToDraft(MenuItem(1, "Tea", "Drink", 100), 1);
    orders.submitOrder();
    orders.startNextInKitchen();
    orders.markReady(id);

    Transaction receipt;
    CHECK(payments.pay(*orders.getOrder(id), 110, receipt));
    CHECK(payments.hasPaid(id));
    CHECK(!payments.pay(*orders.getOrder(id), 110, receipt));   // second attempt refused
    CHECK(payments.count() == 1);

    // simulate the crash: the payment was saved, the order list was not
    CHECK(FileHandler::saveOrders(orders));            // order still in the list
    CHECK(FileHandler::saveTransactions(payments));
    OrderManager orders2;
    PaymentManager payments2;
    int skipped = 0;
    CHECK(FileHandler::loadOrders(orders2, skipped));
    CHECK(FileHandler::loadTransactions(payments2, skipped));
    CHECK(orders2.activeCount() == 1);
    CHECK(payments2.hasPaid(id));
    int dropped = orders2.dropOrdersWhere([&](int oid) { return payments2.hasPaid(oid); });
    CHECK(dropped == 1);
    CHECK(orders2.activeCount() == 0);
    CHECK(payments2.totalRevenue() == 110.0);
}

static void testOrderLimits() {
    std::cout << "orders: table and quantity limits, active-order loading rules\n";
    OrderManager o;
    MenuItem tea(1, "Tea", "Drink", 10);
    CHECK(o.startOrder(0) == -1);
    CHECK(o.startOrder(-2) == -1);
    CHECK(!o.hasDraftOrder());
    CHECK(o.startOrder(5) == 101);
    CHECK(o.startOrder(0) == -1);                // a bad table number keeps the current draft
    CHECK(o.hasDraftOrder());
    CHECK(!o.addToDraft(tea, 0));
    CHECK(!o.addToDraft(tea, 1000));
    CHECK(!o.addToDraft(tea, 2147483647));
    CHECK(o.addToDraft(tea, 999));
    CHECK(!o.addToDraft(tea, 1));                // 1000 in total
    CHECK(o.currentDraft().itemCount() == 999);
    CHECK(o.undo());
    CHECK(o.currentDraft().isEmpty());
    CHECK(o.redo());
    CHECK(o.currentDraft().itemCount() == 999);

    // loading rules
    OrderManager l;
    Order paid(7, 1); paid.addItem(tea, 1); paid.setStatus(OrderStatus::PAID);
    Order noTable(8, 0); noTable.addItem(tea, 1);
    Order good(9, 2); good.addItem(tea, 1);
    CHECK(!l.loadActiveOrder(paid));
    CHECK(!l.loadActiveOrder(noTable));
    CHECK(l.loadActiveOrder(good));
    CHECK(!l.loadActiveOrder(good));             // duplicate id
    CHECK(l.activeCount() == 1);
}

static void testManyOrders() {
    std::cout << "orders: a few thousand active orders are looked up in one pass per call\n";
    OrderManager o;
    MenuItem tea(1, "Tea", "Drink", 10);
    for (int i = 0; i < 4000; i++) {
        o.startOrder(1 + i % 20);
        o.addToDraft(tea, 1);
        o.submitOrder();
    }
    CHECK(o.activeCount() == 4000);
    CHECK(o.allActiveOrders().size() == 4000);
    CHECK(o.getOrder(101) != nullptr);
    CHECK(o.getOrder(4100) != nullptr);
    CHECK(o.getOrder(4101) == nullptr);
    Order out;
    CHECK(o.removeOrder(2000, out));
    CHECK(out.getId() == 2000);
    CHECK(o.activeCount() == 3999);
}

static void testSafeSave() {
    std::cout << "files: saving replaces the old file in one step and leaves no temp file\n";
    MenuManager m;
    m.addItem("A", "x", 10);
    CHECK(FileHandler::saveMenu(m));
    m.addItem("B", "x", 20);
    CHECK(FileHandler::saveMenu(m));
    CHECK(!fs::exists("data/menu.dat.tmp"));
    MenuManager again;
    int skipped = 0;
    CHECK(FileHandler::loadMenu(again, skipped));
    CHECK(again.size() == 2 && skipped == 0);

    // damaged order files
    writeFile("data/orders.dat",
        "RESTAURANTHUB_ORDERS 1\n200\n"
        "ORDER|101|0|Pending\nITEM|1|Tea|10.00|1\n"          // table 0: skipped with its item
        "ORDER|102|2|Paid\nITEM|1|Tea|10.00|1\n"             // paid orders do not belong here
        "ORDER|103|3|Pending\nITEM|1|Tea|nan|1\nITEM|2|Cake|5.00|1000\nITEM|3|Pie|8.00|2\n");
    OrderManager o;
    CHECK(FileHandler::loadOrders(o, skipped));
    CHECK(o.activeCount() == 1);
    CHECK(o.getOrder(103) != nullptr);
    CHECK(o.getOrder(103)->itemCount() == 2);                // only the Pie line survived
}


// ============================ customer features ============================

static void testCustomerOrders() {
    std::cout << "customer: place, own, cancel, add dish, remove dish\n";
    OrderManager o;
    MenuItem tea(1, "Tea", "Drink", 100), cake(2, "Cake", "Dessert", 50);
    Order cart(0, 3);
    CHECK(cart.addItemLimited(tea, 2));
    CHECK(!cart.addItemLimited(tea, 998));          // would make 1000
    CHECK(!cart.addItemLimited(cake, 0));

    CHECK(o.placeOrder(0, "alice", cart) == -1);    // bad table
    CHECK(o.placeOrder(3, "", cart) == -1);         // no customer
    CHECK(o.placeOrder(3, "alice", Order(0, 3)) == -1);   // empty order
    CHECK(o.activeCount() == 0);

    CHECK(o.placeOrder(3, "alice", cart) == 101);
    CHECK(o.placeOrder(4, "bob", cart) == 102);
    CHECK(o.placeOrder(3, "alice", cart) == 103);
    CHECK(o.ordersOf("alice").size() == 2);
    CHECK(o.ordersOf("bob").size() == 1);
    CHECK(o.ordersOf("nobody").empty());
    CHECK(o.getOrder(101)->getCustomer() == "alice");
    CHECK(o.kitchenQueueSize() == 3);

    // changing a placed order that the kitchen has not started
    CHECK(o.addDishToOrder(103, "alice", cake, 1) == EditResult::OK);
    CHECK(o.getOrder(103)->itemCount() == 3);
    CHECK(o.addDishToOrder(103, "bob", cake, 1) == EditResult::NOT_YOURS);
    CHECK(o.addDishToOrder(999, "alice", cake, 1) == EditResult::NOT_FOUND);
    CHECK(o.addDishToOrder(103, "alice", cake, 0) == EditResult::BAD_QUANTITY);
    CHECK(o.addDishToOrder(103, "alice", cake, 1000) == EditResult::BAD_QUANTITY);
    CHECK(o.removeDishFromOrder(103, "alice", 2, 0) == EditResult::BAD_QUANTITY);
    CHECK(o.removeDishFromOrder(103, "alice", 2, 1) == EditResult::OK);
    CHECK(o.removeDishFromOrder(103, "alice", 2, 1) == EditResult::NOT_IN_ORDER);
    CHECK(o.removeDishFromOrder(103, "alice", 1, 5) == EditResult::WOULD_EMPTY);   // the last dish: cancel instead
    CHECK(o.removeDishFromOrder(103, "alice", 1, 1) == EditResult::OK);
    CHECK(o.getOrder(103)->itemCount() == 1);

    // cancelling
    CHECK(o.cancelOrder(102, "alice") == CancelResult::NOT_YOURS);
    CHECK(o.cancelOrder(999, "alice") == CancelResult::NOT_FOUND);
    CHECK(o.cancelOrder(102, "") == CancelResult::NOT_YOURS);
    CHECK(o.cancelOrder(102, "bob") == CancelResult::OK);
    CHECK(o.activeCount() == 2);
    CHECK(o.kitchenQueueSize() == 2);               // the cancelled order is not counted as waiting

    // the kitchen skips the cancelled order
    CHECK(o.startNextInKitchen() == 101);
    CHECK(o.startNextInKitchen() == 103);
    CHECK(o.startNextInKitchen() == -1);
    CHECK(o.kitchenQueueSize() == 0);

    // too late once the chef has started
    CHECK(o.cancelOrder(101, "alice") == CancelResult::ALREADY_STARTED);
    CHECK(o.addDishToOrder(101, "alice", cake, 1) == EditResult::ALREADY_STARTED);
    CHECK(o.removeDishFromOrder(101, "alice", 1, 1) == EditResult::ALREADY_STARTED);

    // orders taken by a waiter belong to nobody, so no customer can touch them
    int waiterOrder = o.startOrder(7);
    o.addToDraft(tea, 1);
    o.submitOrder();
    CHECK(o.getOrder(waiterOrder)->getCustomer().empty());
    CHECK(o.cancelOrder(waiterOrder, "alice") == CancelResult::NOT_YOURS);
    CHECK(o.cancelOrder(waiterOrder, "") == CancelResult::NOT_YOURS);
}

static void testWaitEstimate() {
    std::cout << "customer: waiting-time estimate\n";
    OrderManager o;
    o.setKitchenStations(1);          // one order at a time: the simplest case
    MenuItem tea(1, "Tea", "Drink", 10);
    Order two(0, 1), one(0, 1), three(0, 1);
    two.addItemLimited(tea, 2);      // 5 + 2*2 = 9 minutes
    one.addItemLimited(tea, 1);      // 5 + 2   = 7
    three.addItemLimited(tea, 3);    // 5 + 6   = 11
    int a = o.placeOrder(1, "alice", two);
    int b = o.placeOrder(2, "bob", one);
    int c = o.placeOrder(3, "carol", three);

    WaitEstimate ea = o.estimateFor(a), eb = o.estimateFor(b), ec = o.estimateFor(c);
    CHECK(ea.found && ea.ordersAhead == 0 && ea.minutes == 9);
    CHECK(eb.ordersAhead == 1 && eb.minutes == 16);
    CHECK(ec.ordersAhead == 2 && ec.minutes == 27);

    CHECK(o.startNextInKitchen() == a);
    CHECK(o.estimateFor(b).minutes == 16);          // a is still being cooked
    CHECK(o.markReady(a));
    WaitEstimate ready = o.estimateFor(a);
    CHECK(ready.status == OrderStatus::READY && ready.minutes == 0 && ready.ordersAhead == 0);
    CHECK(o.estimateFor(b).ordersAhead == 0 && o.estimateFor(b).minutes == 7);   // a is done
    CHECK(o.cancelOrder(b, "bob") == CancelResult::OK);
    CHECK(o.estimateFor(c).ordersAhead == 0 && o.estimateFor(c).minutes == 11);
    CHECK(!o.estimateFor(999).found);
}

static void testTips() {
    std::cout << "customer: tips are validated, kept out of revenue, saved and loaded\n";
    Order order(101, 2);
    order.addItem(MenuItem(1, "Thing", "x", 100), 1);
    order.setStatus(OrderStatus::READY);
    PaymentManager p;
    CHECK(!p.setTip(order, -1));
    CHECK(!p.setTip(order, std::numeric_limits<double>::quiet_NaN()));
    CHECK(!p.setTip(order, std::numeric_limits<double>::infinity()));
    CHECK(!p.setTip(order, 100.01));                 // more than the subtotal
    CHECK(p.tipFor(101) == 0.0);
    CHECK(p.setTip(order, 3.333));
    CHECK(p.tipFor(101) == 3.33);                    // rounded to cents
    CHECK(p.setTip(order, 10));                      // choosing again replaces it
    Transaction bill = p.billFor(order);
    CHECK(bill.total == 110.0 && bill.tip == 10.0 && bill.amountDue() == 120.0);

    Transaction receipt;
    CHECK(!p.pay(order, 110, receipt));              // covers the bill but not the tip
    CHECK(p.pay(order, 125, receipt));
    CHECK(receipt.tip == 10.0 && receipt.change == 5.0);
    CHECK(p.totalRevenue() == 110.0);                // the tip is not revenue
    CHECK(p.totalTips() == 10.0);
    CHECK(p.tipFor(101) == 0.0);                     // used up

    CHECK(FileHandler::saveTransactions(p));
    PaymentManager q;
    int skipped = 0;
    CHECK(FileHandler::loadTransactions(q, skipped));
    CHECK(skipped == 0 && q.count() == 1 && q.totalRevenue() == 110.0 && q.totalTips() == 10.0);

    // a file written before tips existed (7 fields) still loads
    writeFile("data/transactions.dat", "RESTAURANTHUB_TRANSACTIONS 1\n7|2|100.00|10.00|110.00|110.00|0.00\n8|1|10.00|1.00|11.00|11.00|0.00|-5.00\n");
    PaymentManager old;
    CHECK(FileHandler::loadTransactions(old, skipped));
    CHECK(old.count() == 1 && old.totalTips() == 0.0 && skipped == 1);   // the negative tip is refused
}

static void testDates() {
    std::cout << "bookings: date handling\n";
    int d = 0;
    CHECK(parseDate("2026-12-05", d) && d == 20261205);
    CHECK(!parseDate("2026-02-29", d));
    CHECK(parseDate("2028-02-29", d) && d == 20280229);
    CHECK(!parseDate("2026-13-01", d));
    CHECK(!parseDate("2026-00-10", d));
    CHECK(!parseDate("2026-04-31", d));
    CHECK(!parseDate("26-12-05", d));
    CHECK(!parseDate("2026-1-05", d));
    CHECK(!parseDate("abcd-ef-gh", d));
    CHECK(!parseDate("", d));
    CHECK(!parseDate("1999-12-31", d));
    CHECK(formatDate(20261205) == "2026-12-05");
    CHECK(formatHour(9) == "09:00");
}

static void testReservations() {
    std::cout << "bookings: best-fit table, clashes, past times, saving\n";
    const int today = 20261203, nowHour = 15;
    ReservationManager r;
    Reservation made;
    CHECK(r.tableCount() == 10 && ReservationManager::largestTable() == 8);

    // the smallest free table that fits is chosen
    CHECK(r.book("alice", 2, 20261205, 19, today, nowHour, made) == BookResult::OK && made.table == 1 && made.id == 1);
    CHECK(r.book("bob", 2, 20261205, 19, today, nowHour, made) == BookResult::OK && made.table == 2);
    CHECK(r.book("carol", 2, 20261205, 19, today, nowHour, made) == BookResult::OK && made.table == 3);
    CHECK(r.book("dave", 2, 20261205, 19, today, nowHour, made) == BookResult::OK && made.table == 4);
    CHECK(r.book("erin", 2, 20261205, 19, today, nowHour, made) == BookResult::OK && made.table == 5);   // 2-seaters are full, so a 4-seater
    CHECK(r.book("frank", 3, 20261205, 19, today, nowHour, made) == BookResult::OK && made.table == 6);

    // validation
    CHECK(r.book("x", 0, 20261205, 19, today, nowHour, made) == BookResult::BAD_PARTY);
    CHECK(r.book("x", 9, 20261205, 19, today, nowHour, made) == BookResult::BAD_PARTY);
    CHECK(r.book("", 2, 20261205, 19, today, nowHour, made) == BookResult::BAD_PARTY);
    CHECK(r.book("x", 2, 20261340, 19, today, nowHour, made) == BookResult::BAD_DATE);
    CHECK(r.book("x", 2, 20261205, 11, today, nowHour, made) == BookResult::BAD_HOUR);
    CHECK(r.book("x", 2, 20261205, 22, today, nowHour, made) == BookResult::BAD_HOUR);
    CHECK(r.book("x", 2, 20261202, 19, today, nowHour, made) == BookResult::PAST);
    CHECK(r.book("x", 2, today, 15, today, nowHour, made) == BookResult::PAST);      // this hour has started
    CHECK(r.book("x", 2, today, 14, today, nowHour, made) == BookResult::PAST);
    CHECK(r.book("x", 2, today, 16, today, nowHour, made) == BookResult::OK);        // later today is fine

    // a booking holds the table for two hours, on both sides
    ReservationManager big;
    CHECK(big.book("a", 8, 20261205, 19, today, nowHour, made) == BookResult::OK && made.table == 10);
    CHECK(big.book("b", 8, 20261205, 20, today, nowHour, made) == BookResult::NO_TABLE);   // overlaps 19-21
    CHECK(big.book("b", 8, 20261205, 18, today, nowHour, made) == BookResult::NO_TABLE);   // 18-20 overlaps
    CHECK(big.book("b", 8, 20261205, 21, today, nowHour, made) == BookResult::OK);         // starts as the first ends
    CHECK(big.book("c", 8, 20261205, 17, today, nowHour, made) == BookResult::OK);         // ends as the first starts
    CHECK(big.book("d", 8, 20261206, 19, today, nowHour, made) == BookResult::OK);         // another day

    // lookups
    CHECK(r.forCustomer("alice", today).size() == 1);
    CHECK(r.forCustomer("alice", 20261206).empty());
    CHECK(r.forCustomer("nobody", today).empty());
    CHECK(r.onDate(20261205).size() == 6);
    CHECK(r.onDate(20261204).empty());
    std::vector<Reservation> day = big.onDate(20261205);
    CHECK(day.size() == 3 && day[0].hour == 17 && day[1].hour == 19 && day[2].hour == 21);   // earliest first

    // saving and loading
    CHECK(FileHandler::saveReservations(r));
    ReservationManager again;
    int skipped = 0;
    CHECK(FileHandler::loadReservations(again, skipped));
    CHECK(skipped == 0 && again.count() == r.count());
    CHECK(again.onDate(20261205).size() == 6);
    CHECK(again.book("zed", 2, 20261207, 13, today, nowHour, made) == BookResult::OK);
    CHECK(made.id == r.nextIdValue());               // ids carry on, none are reused

    writeFile("data/reservations.dat",
        "RESTAURANTHUB_RESERVATIONS 1\n10\n"
        "1|alice|10|8|2026-12-05|19\n"
        "2|bob|10|8|2026-12-05|20\n"            // clashes with booking 1
        "3|carol|10|9|2026-12-06|19\n"          // 9 people do not fit
        "4|dave|11|2|2026-12-06|19\n"           // no table 11
        "5|erin|1|2|2026-02-30|19\n"            // not a date
        "6|frank|1|2|2026-12-06|9\n"            // before opening
        "1|gina|2|2|2026-12-06|19\n"            // id 1 again
        "7|hank|1|2|2026-12-06|19\n");
    ReservationManager damaged;
    CHECK(FileHandler::loadReservations(damaged, skipped));
    CHECK(damaged.count() == 2 && skipped == 6);
}

static void testFeedback() {
    std::cout << "feedback: complaints and reviews\n";
    FeedbackManager f;
    int c1 = f.addComplaint("alice", 0, "  The soup | was cold\n and late  ");
    CHECK(c1 == 1);
    std::vector<Complaint> all = f.allComplaints();
    CHECK(all.size() == 1);
    CHECK(all[0].text.find('|') == std::string::npos && all[0].text.find('\n') == std::string::npos);
    CHECK(all[0].text.front() != ' ' && all[0].text.back() != ' ');
    CHECK(f.addComplaint("alice", 0, "") == -1);
    CHECK(f.addComplaint("alice", 0, "   \n  ") == -1);
    CHECK(f.addComplaint("alice", -3, "bad order number") == -1);
    CHECK(f.addComplaint("", 0, "who am I") == -1);
    int c2 = f.addComplaint("bob", 102, "Wrong dish");
    CHECK(c2 == 2);

    std::string longText(1000, 'x');
    int c3 = f.addComplaint("alice", 0, longText);
    CHECK(f.allComplaints().back().text.size() == FeedbackManager::MAX_TEXT_LENGTH);
    std::string utf8 = "a";
    for (int i = 0; i < 200; i++) utf8 += "\xE2\x82\xAC";           // the euro sign, 3 bytes each
    int c4 = f.addComplaint("alice", 0, utf8);
    CHECK(c4 > 0);
    CHECK(f.allComplaints().back().text.size() % 3 == 1);           // cut between characters, not inside one

    CHECK(f.openComplaintCount() == 4);
    CHECK(f.complaintsOf("alice").size() == 3 && f.complaintsOf("bob").size() == 1);
    CHECK(f.resolveComplaint(c2, "We are sorry | refunded") == ResolveResult::OK);
    CHECK(f.resolveComplaint(c2, "again") == ResolveResult::ALREADY_RESOLVED);
    CHECK(f.resolveComplaint(99, "x") == ResolveResult::NOT_FOUND);
    CHECK(f.openComplaintCount() == 3);

    CHECK(f.addReview("alice", 0, "x") == -1);
    CHECK(f.addReview("alice", 6, "x") == -1);
    CHECK(f.addReview("", 5, "x") == -1);
    CHECK(f.averageRating() == 0.0);
    CHECK(f.addReview("alice", 5, "Great | food") == 1);
    CHECK(f.addReview("bob", 4, "") == 2);                          // the comment is optional
    CHECK(f.reviewCount() == 2 && f.averageRating() == 4.5);
    (void)c1; (void)c3;

    CHECK(FileHandler::saveComplaints(f));
    CHECK(FileHandler::saveReviews(f));
    FeedbackManager g;
    int skipped = 0;
    CHECK(FileHandler::loadComplaints(g, skipped) && skipped == 0);
    CHECK(FileHandler::loadReviews(g, skipped) && skipped == 0);
    CHECK(g.complaintCount() == 4 && g.reviewCount() == 2 && g.averageRating() == 4.5);
    CHECK(g.openComplaintCount() == 3);
    CHECK(g.allComplaints()[1].resolved && !g.allComplaints()[1].resolution.empty());
    CHECK(g.addComplaint("zed", 0, "new") == 5);                    // ids carry on
    CHECK(g.addReview("zed", 3, "ok") == 3);

    writeFile("data/complaints.dat",
        "RESTAURANTHUB_COMPLAINTS 1\n9\n"
        "1|alice|0|Open|fine|\n"
        "1|bob|0|Open|duplicate id|\n"
        "2|bob|0|Maybe|bad status|\n"
        "3|bob|-1|Open|bad order|\n"
        "4|bob|0|Open||\n"                       // no text
        "5|bob|0|Resolved|ok|thanks\n");
    writeFile("data/reviews.dat",
        "RESTAURANTHUB_REVIEWS 1\n9\n"
        "1|alice|5|fine\n"
        "2|bob|9|bad rating\n"
        "1|carl|3|duplicate id\n"
        "3|dana|4|\n");
    FeedbackManager h;
    CHECK(FileHandler::loadComplaints(h, skipped) && skipped == 4 && h.complaintCount() == 2);
    CHECK(FileHandler::loadReviews(h, skipped) && skipped == 2 && h.reviewCount() == 2);
}

static void testCustomerAccountsAndOrderFiles() {
    std::cout << "customer: role, owner saved with orders, older files still load\n";
    AuthManager a;
    a.addStarterAccounts();
    User u;
    CHECK(a.login("customer", "customer123", u) && u.getRole() == Role::CUSTOMER);
    CHECK(roleToString(Role::CUSTOMER) == "Customer");
    CHECK(a.addUser("alice", "secret", Role::CUSTOMER));
    CHECK(FileHandler::saveUsers(a));
    AuthManager b;
    int skipped = 0;
    CHECK(FileHandler::loadUsers(b, skipped) && skipped == 0 && b.userCount() == 6);
    CHECK(b.login("alice", "secret", u) && u.getRole() == Role::CUSTOMER);

    OrderManager o;
    MenuItem tea(1, "Tea", "Drink", 10);
    Order cart(0, 2);
    cart.addItemLimited(tea, 2);
    int mine = o.placeOrder(2, "alice", cart);
    int waiter = o.startOrder(5);
    o.addToDraft(tea, 1);
    o.submitOrder();
    CHECK(FileHandler::saveOrders(o));
    OrderManager again;
    CHECK(FileHandler::loadOrders(again, skipped) && skipped == 0);
    CHECK(again.activeCount() == 2);
    CHECK(again.getOrder(mine)->getCustomer() == "alice");
    CHECK(again.getOrder(waiter)->getCustomer().empty());
    CHECK(again.kitchenQueueSize() == 2);
    CHECK(again.cancelOrder(mine, "alice") == CancelResult::OK);

    // an orders file from before customers existed (no owner field)
    writeFile("data/orders.dat", "RESTAURANTHUB_ORDERS 1\n200\nORDER|101|5|Ready\nITEM|1|Tea|10.00|1\n");
    OrderManager legacy;
    CHECK(FileHandler::loadOrders(legacy, skipped) && skipped == 0);
    CHECK(legacy.getOrder(101) != nullptr && legacy.getOrder(101)->getCustomer().empty());
}


// ============================ improvements ============================

static void testDraftSessionsAreIndependent() {
    std::cout << "waiters: each waiter has their own draft, undo and redo\n";
    OrderManager o;
    MenuItem tea(1, "Tea", "Drink", 10), cake(2, "Cake", "Dessert", 20);
    CHECK(o.startOrder(1, "ann") == 101);
    CHECK(o.startOrder(2, "ben") == 102);
    CHECK(o.addToDraft(tea, 2, "ann"));
    CHECK(o.addToDraft(cake, 1, "ben"));
    CHECK(o.currentDraft("ann").itemCount() == 2 && o.currentDraft("ben").itemCount() == 1);
    CHECK(o.undo("ann") && o.currentDraft("ann").isEmpty() && o.currentDraft("ben").itemCount() == 1);
    CHECK(o.redo("ann") && o.currentDraft("ann").itemCount() == 2);
    CHECK(o.submitOrder("ben") == 102 && o.activeCount() == 1);
    CHECK(o.hasDraftOrder("ann") && !o.hasDraftOrder("ben"));
}

static void testPermissions() {
    std::cout << "service layer: managers enforce roles themselves\n";
    Actor admin("a", Role::ADMIN), waiter("w", Role::WAITER), chef("c", Role::CHEF);
    Actor cashier("k", Role::CASHIER), alice("alice", Role::CUSTOMER), nobody("", Role::ADMIN);
    MenuItem tea(1, "Tea", "Drink", 10);

    MenuManager menu;
    CHECK(menu.addItem(waiter, "X", "y", 5) == -1 && menu.addItem(alice, "X", "y", 5) == -1);
    CHECK(menu.addItem(nobody, "X", "y", 5) == -1);                     // no name, no rights
    int id = menu.addItem(admin, "Tea", "Drink", 10);
    CHECK(id == 1);
    CHECK(!menu.updatePrice(chef, id, 20) && menu.getItem(id)->price == 10);
    CHECK(menu.updatePrice(admin, id, 20));
    CHECK(!menu.removeItem(cashier, id) && menu.size() == 1);
    CHECK(menu.removeItem(admin, id));

    AuthManager auth;
    CHECK(!auth.addUser(waiter, "evil", "pw", Role::ADMIN) && !auth.userExists("evil"));
    CHECK(auth.addUser(admin, "good", "pw", Role::CHEF));

    OrderManager o;
    CHECK(o.startOrder(chef, 3) == -1 && o.startOrder(alice, 3) == -1);  // only waiters/admin take orders
    CHECK(o.startOrder(waiter, 3) == 101);
    CHECK(!o.addToDraft(chef, tea, 1) && o.addToDraft(waiter, tea, 1));
    CHECK(o.submitOrder(cashier) == -1 && o.submitOrder(waiter) == 101);

    CHECK(o.startNextInKitchen(waiter) == -1 && o.startNextInKitchen(alice) == -1);
    CHECK(o.cancelUnstartedOrder(chef, 101) == CancelResult::NOT_ALLOWED);
    CHECK(o.cancelUnstartedOrder(alice, 101) == CancelResult::NOT_ALLOWED);
    CHECK(o.cancelUnstartedOrder(waiter, 999) == CancelResult::NOT_FOUND);
    CHECK(o.startNextInKitchen(chef) == 101);
    CHECK(o.cancelUnstartedOrder(waiter, 101) == CancelResult::ALREADY_STARTED);
    CHECK(!o.markReady(waiter, 101) && o.markReady(chef, 101));

    // a waiter can cancel an unstarted order (the old menu had no way to do it)
    int second = o.startOrder(waiter, 4);
    o.addToDraft(waiter, tea, 1);
    o.submitOrder(waiter);
    CHECK(o.cancelUnstartedOrder(waiter, second) == CancelResult::OK && o.getOrder(second) == nullptr);
    CHECK(o.startNextInKitchen(chef) == -1);                              // the cancelled id is skipped

    // customers: role and ownership
    Order cart(0, 2);
    cart.addItemLimited(tea, 1);
    CHECK(o.placeOrder(waiter, 2, cart) == -1);                           // a waiter cannot order "as a customer"
    int mine = o.placeOrder(alice, 2, cart);
    CHECK(mine > 0 && o.getOrder(mine)->getCustomer() == "alice");        // always in the actor's own name
    Actor bob("bob", Role::CUSTOMER);
    CHECK(o.cancelOrder(bob, mine) == CancelResult::NOT_YOURS);
    CHECK(o.cancelOrder(waiter, mine) == CancelResult::NOT_ALLOWED);
    CHECK(o.addDishToOrder(bob, mine, tea, 1) == EditResult::NOT_YOURS);
    CHECK(o.addDishToOrder(chef, mine, tea, 1) == EditResult::NOT_ALLOWED);
    CHECK(o.addDishToOrder(alice, mine, tea, 1) == EditResult::OK);

    FeedbackManager f;
    int cid = f.addComplaint("alice", 0, "cold soup");
    CHECK(f.resolveComplaint(alice, cid, "x") == ResolveResult::NOT_ALLOWED);
    CHECK(f.resolveComplaint(waiter, cid, "x") == ResolveResult::NOT_ALLOWED);
    CHECK(f.resolveComplaint(admin, cid, "sorry") == ResolveResult::OK);
}

static void testSharedEditRules() {
    std::cout << "unsent cart and placed order follow the same dish rules\n";
    OrderManager o;
    MenuItem tea(1, "Tea", "Drink", 10), bad(0, "Bad", "x", 10);
    MenuItem nanPrice(5, "Nan", "x", std::numeric_limits<double>::quiet_NaN());
    Order cart(0, 1);
    CHECK(cart.tryAdd(tea, 2) == EditResult::OK);
    CHECK(cart.tryAdd(tea, 998) == EditResult::BAD_QUANTITY);
    CHECK(cart.tryAdd(bad, 1) == EditResult::BAD_QUANTITY && cart.tryAdd(nanPrice, 1) == EditResult::BAD_QUANTITY);
    CHECK(cart.tryRemove(1, 0, true) == EditResult::BAD_QUANTITY);
    CHECK(cart.tryRemove(9, 1, true) == EditResult::NOT_IN_ORDER);
    CHECK(cart.tryRemove(1, 5, false) == EditResult::WOULD_EMPTY);       // a placed order must keep a dish
    CHECK(cart.tryRemove(1, 5, true) == EditResult::OK && cart.isEmpty()); // the unsent cart may be emptied

    Order again(0, 1);
    again.tryAdd(tea, 2);
    int id = o.placeOrder(1, "alice", again);
    CHECK(o.addDishToOrder(id, "alice", tea, 998) == EditResult::BAD_QUANTITY);   // same answer as the cart
    CHECK(o.addDishToOrder(id, "alice", nanPrice, 1) == EditResult::BAD_QUANTITY);
    CHECK(o.removeDishFromOrder(id, "alice", 1, 5) == EditResult::WOULD_EMPTY);
}

static void testCheckoutService() {
    std::cout << "payment: one settlement path for cashier and customer\n";
    OrderManager o;
    PaymentManager p;
    CheckoutService checkout(o, p);
    MenuItem tea(1, "Tea", "Drink", 100);
    Order cart(0, 2);
    cart.addItemLimited(tea, 1);
    Actor alice("alice", Role::CUSTOMER), bob("bob", Role::CUSTOMER), cashier("k", Role::CASHIER);
    Actor chef("c", Role::CHEF), waiter("w", Role::WAITER);
    int id = o.placeOrder(alice, 2, cart);
    Order shown; Transaction bill, receipt;

    CHECK(checkout.quote(alice, id, shown, bill) == CheckoutResult::NOT_READY);
    CHECK(checkout.settle(cashier, id, 500, receipt) == CheckoutResult::NOT_READY);
    o.startNextInKitchen(chef);
    o.markReady(chef, id);

    CHECK(checkout.quote(bob, id, shown, bill) == CheckoutResult::NOT_ALLOWED);     // not bob's order
    CHECK(checkout.quote(waiter, id, shown, bill) == CheckoutResult::NOT_ALLOWED);
    CHECK(checkout.settle(bob, id, 500, receipt) == CheckoutResult::NOT_ALLOWED);
    CHECK(checkout.setTip(bob, id, 5) == CheckoutResult::NOT_ALLOWED);
    CHECK(checkout.setTip(alice, id, 500) == CheckoutResult::BAD_TIP);
    CHECK(checkout.setTip(alice, id, 10) == CheckoutResult::OK);
    CHECK(checkout.quote(cashier, id, shown, bill) == CheckoutResult::OK && bill.amountDue() == 120.0);   // the cashier sees the same bill
    CHECK(checkout.settle(alice, id, 100, receipt) == CheckoutResult::INSUFFICIENT);
    CHECK(o.getOrder(id) != nullptr && p.count() == 0);                              // nothing changed
    CHECK(checkout.settle(alice, id, 130, receipt) == CheckoutResult::OK);
    CHECK(receipt.change == 10.0 && receipt.customer == "alice");
    CHECK(o.getOrder(id) == nullptr && p.count() == 1 && p.hasPaid(id));
    CHECK(checkout.settle(cashier, id, 500, receipt) == CheckoutResult::ALREADY_PAID);
    CHECK(checkout.settle(cashier, 999, 500, receipt) == CheckoutResult::NOT_FOUND);

    // the cashier can settle a customer's or a waiter's order
    int id2 = o.placeOrder(bob, 3, cart);
    o.startNextInKitchen(chef); o.markReady(chef, id2);
    CHECK(checkout.settle(cashier, id2, 110, receipt) == CheckoutResult::OK && receipt.customer == "bob");
    int w = o.startOrder(waiter, 4);
    o.addToDraft(waiter, tea, 1);
    o.submitOrder(waiter);
    o.startNextInKitchen(chef); o.markReady(chef, w);
    CHECK(checkout.settle(alice, w, 500, receipt) == CheckoutResult::NOT_ALLOWED);   // a customer cannot pay a waiter's order
    CHECK(checkout.settle(cashier, w, 110, receipt) == CheckoutResult::OK);
}

static void testSettlementIsSavedTogether() {
    std::cout << "persistence: payment and order list are saved as one unit\n";
    FileRepository repo;
    OrderManager o;
    PaymentManager p;
    CheckoutService checkout(o, p);
    MenuItem tea(1, "Tea", "Drink", 100);
    Order cart(0, 2);
    cart.addItemLimited(tea, 1);
    Actor alice("alice", Role::CUSTOMER), chef("c", Role::CHEF), cashier("k", Role::CASHIER);
    int a = o.placeOrder(alice, 2, cart), b = o.placeOrder(alice, 3, cart);
    CHECK(repo.saveOrders(o));
    o.startNextInKitchen(chef); o.markReady(chef, a);
    Transaction receipt;
    CHECK(checkout.settle(cashier, a, 110, receipt) == CheckoutResult::OK);
    CHECK(repo.saveSettlement(p, o));

    PaymentManager p2; OrderManager o2;
    int skipped = 0;
    CHECK(FileHandler::loadTransactions(p2, skipped) && FileHandler::loadOrders(o2, skipped) && skipped == 0);
    CHECK(p2.hasPaid(a) && o2.getOrder(a) == nullptr && o2.getOrder(b) != nullptr);
    CHECK(p2.paidOrderBelongsTo("alice", a) && p2.paidOrderCount("alice") == 1);   // the customer survives a restart

    // if the new order file cannot be written, NEITHER file changes
    std::string txBefore, ordersBefore;
    { std::ifstream t("data/transactions.dat"); std::getline(t, txBefore, '\0'); }
    { std::ifstream t("data/orders.dat"); std::getline(t, ordersBefore, '\0'); }
    fs::create_directory("data/orders.dat.tmp");                      // a directory is in the way of the staged file
    int c = o.placeOrder(alice, 5, cart);
    o.startNextInKitchen(chef); o.markReady(chef, b);
    CHECK(checkout.settle(cashier, b, 110, receipt) == CheckoutResult::OK);
    CHECK(!repo.saveSettlement(p, o));
    std::string txAfter, ordersAfter;
    { std::ifstream t("data/transactions.dat"); std::getline(t, txAfter, '\0'); }
    { std::ifstream t("data/orders.dat"); std::getline(t, ordersAfter, '\0'); }
    CHECK(txBefore == txAfter && ordersBefore == ordersAfter);
    CHECK(!fs::exists("data/transactions.dat.tmp"));                  // nothing half-written is left behind
    fs::remove_all("data/orders.dat.tmp");
    CHECK(c > 0);
    CHECK(repo.saveSettlement(p, o));                                 // works again once the problem is gone
}

static void testLockoutIsPerAccount() {
    std::cout << "login: one authoritative per-account lockout, nothing blocks\n";
    AuthManager a;
    a.addStarterAccounts();
    User u;
    CHECK(a.authenticate("nobody", "x", u) == LoginResult::BAD_CREDENTIALS);   // unknown accounts look the same as wrong passwords
    for (int i = 0; i < AuthManager::MAX_FAILED_ATTEMPTS; i++) {
        CHECK(a.authenticate("waiter", "wrong", u) == LoginResult::BAD_CREDENTIALS);
    }
    CHECK(a.remainingLockoutSeconds("waiter") > 0);
    CHECK(a.authenticate("waiter", "waiter123", u) == LoginResult::LOCKED_OUT);   // even the right password waits
    CHECK(a.remainingLockoutSeconds("chef") == 0);
    CHECK(a.authenticate("chef", "chef123", u) == LoginResult::OK && u.getRole() == Role::CHEF);   // another account is unaffected
    a.setUserActive("cashier", false);
    CHECK(a.authenticate("cashier", "cashier123", u) == LoginResult::INACTIVE);
    // failures on one account never count toward another
    CHECK(a.authenticate("admin", "bad", u) == LoginResult::BAD_CREDENTIALS);
    CHECK(a.authenticate("customer", "bad", u) == LoginResult::BAD_CREDENTIALS);
    CHECK(a.authenticate("admin", "admin123", u) == LoginResult::OK);
}

static void testPasswordHashing() {
    std::cout << "accounts: passwords are salted hashes, old plain-text files are converted\n";
    using namespace PasswordHasher;
    CHECK(toHex(sha256("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    std::vector<std::uint8_t> salt = { 's', 'a', 'l', 't' };
    CHECK(toHex(pbkdf2("password", salt, 1)) == "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
    CHECK(toHex(pbkdf2("password", salt, 2)) == "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");

    std::string h1 = hash("secret"), h2 = hash("secret");
    CHECK(h1 != h2);                                       // a fresh random salt each time
    CHECK(verify("secret", h1) && verify("secret", h2));
    CHECK(!verify("Secret", h1) && !verify("", h1) && !verify("secret", "secret") && !verify("secret", "pbkdf2$x$y$z"));
    CHECK(h1.find('|') == std::string::npos);

    AuthManager a;
    a.addStarterAccounts();
    CHECK(FileHandler::saveUsers(a));
    std::ifstream in("data/users.dat");
    std::string all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(all.find("admin123") == std::string::npos && all.find("waiter123") == std::string::npos);
    CHECK(all.rfind("RESTAURANTHUB_USERS 2", 0) == 0);
    AuthManager b;
    int skipped = 0;
    bool plain = true;
    CHECK(FileHandler::loadUsers(b, skipped, &plain) && !plain && skipped == 0 && b.userCount() == 5);
    User u;
    CHECK(b.login("admin", "admin123", u) && !b.login("admin", "nope", u));

    // an old version-1 file with plain-text passwords still loads, and is hashed in memory
    writeFile("data/users.dat", "RESTAURANTHUB_USERS 1\nold|oldpass|Waiter\nbroken\n");
    AuthManager c;
    CHECK(FileHandler::loadUsers(c, skipped, &plain) && plain && skipped == 1 && c.userCount() == 1);
    CHECK(c.login("old", "oldpass", u) && PasswordHasher::looksHashed(u.getPasswordHash()));
    CHECK(FileHandler::saveUsers(c));
    std::ifstream in2("data/users.dat");
    std::string migrated((std::istreambuf_iterator<char>(in2)), std::istreambuf_iterator<char>());
    CHECK(migrated.find("oldpass") == std::string::npos);
    // a hand-edited hash that is not a real hash is refused
    writeFile("data/users.dat", "RESTAURANTHUB_USERS 2\nx|plaintext|Admin\n");
    AuthManager d;
    CHECK(FileHandler::loadUsers(d, skipped) && d.userCount() == 0 && skipped == 1);
}

static void testCustomerTableContext() {
    std::cout << "customer: tables are checked against bookings and open orders\n";
    OrderManager o;
    ReservationManager r;
    TableService t(o, r);
    MenuItem tea(1, "Tea", "Drink", 10);
    Order cart(0, 1);
    cart.addItemLimited(tea, 1);
    const int today = 20270105, hour = 13;
    std::string detail;

    CHECK(t.checkForCustomer("alice", 0, today, hour, detail) == TableCheck::NO_SUCH_TABLE);
    CHECK(t.checkForCustomer("alice", r.tableCount() + 1, today, hour, detail) == TableCheck::NO_SUCH_TABLE);
    CHECK(t.checkForCustomer("alice", 1, today, hour, detail) == TableCheck::OK);

    Reservation made;
    CHECK(r.book("bob", 2, today, 12, 20270101, 9, made) == BookResult::OK);           // bob: 12:00-13:59 at table 1
    CHECK(made.table == 1);
    CHECK(t.checkForCustomer("alice", 1, today, hour, detail) == TableCheck::RESERVED_BY_OTHER && detail == "bob");
    CHECK(t.checkForCustomer("bob", 1, today, hour, detail) == TableCheck::OK);
    CHECK(t.bookedTableNow("bob", today, hour) == 1 && t.bookedTableNow("alice", today, hour) == 0);
    CHECK(t.checkForCustomer("alice", 1, today, 14, detail) == TableCheck::OK);          // the booking is over at 14:00
    CHECK(t.bookedTableNow("bob", today, 14) == 0);

    o.placeOrder(2, "carol", cart);
    CHECK(t.checkForCustomer("alice", 2, today, hour, detail) == TableCheck::BUSY_WITH_OTHER_ORDER);
    CHECK(t.checkForCustomer("carol", 2, today, hour, detail) == TableCheck::OK);
    CHECK(t.ownOpenOrdersAt("carol", 2) == 1 && t.ownOpenOrdersAt("alice", 2) == 0);
    o.startOrder(3, "w"); o.addToDraft(tea, 1, "w"); o.submitOrder("w");                // a waiter's order
    CHECK(t.checkForCustomer("alice", 3, today, hour, detail) == TableCheck::BUSY_WITH_OTHER_ORDER);
}

static void testWaitlistSeating() {
    std::cout << "waiter: seating a waitlist party checks capacity, bookings and open orders\n";
    OrderManager o;
    ReservationManager r;
    TableService t(o, r);
    MenuItem tea(1, "Tea", "Drink", 10);
    const int today = 20270105, hour = 13;
    std::string detail;

    CHECK(t.checkForParty(3, 1, today, hour, detail) == TableCheck::TOO_SMALL);          // table 1 seats 2
    CHECK(t.checkForParty(3, 99, today, hour, detail) == TableCheck::NO_SUCH_TABLE);
    CHECK(t.suggestTableForParty(3, today, hour) == 5);                                  // smallest table of 4
    CHECK(t.suggestTableForParty(2, today, hour) == 1);
    CHECK(t.suggestTableForParty(9, today, hour) == 0);                                  // nothing seats 9

    Reservation made;
    r.book("bob", 4, today, 13, 20270101, 9, made);                                      // takes table 5
    CHECK(made.table == 5);
    CHECK(t.checkForParty(3, 5, today, hour, detail) == TableCheck::RESERVED_BY_OTHER && detail == "bob");
    CHECK(t.suggestTableForParty(3, today, hour) == 6);
    o.startOrder(6, "w"); o.addToDraft(tea, 1, "w"); o.submitOrder("w");
    CHECK(t.checkForParty(3, 6, today, hour, detail) == TableCheck::BUSY_WITH_OTHER_ORDER);
    CHECK(t.suggestTableForParty(3, today, hour) == 7);

    WaitlistManager w;
    Customer next;
    CHECK(!w.peekNext(next));
    w.addCustomer("Dana", 3);
    w.addCustomer("Eli", 2);
    CHECK(w.peekNext(next) && next.name == "Dana" && w.size() == 2);                     // peeking removes nobody
}

static void testFeedbackIsLinkedToVisits() {
    std::cout << "feedback: complaints and reviews are checked against real orders\n";
    OrderManager o;
    PaymentManager p;
    FeedbackManager f;
    CheckoutService checkout(o, p);
    MenuItem tea(1, "Tea", "Drink", 100);
    Order cart(0, 2);
    cart.addItemLimited(tea, 1);
    Actor alice("alice", Role::CUSTOMER), chef("c", Role::CHEF), cashier("k", Role::CASHIER);

    // before the records are attached, nothing is checked (the old behaviour)
    CHECK(f.addComplaint("zed", 555, "anything") > 0);
    f.attachVisitRecords(o, p);

    int mine = o.placeOrder(alice, 2, cart);
    int other = o.placeOrder(Actor("bob", Role::CUSTOMER), 3, cart);
    CHECK(f.addComplaint("alice", 0, "general") > 0);                                    // 0 = not about an order
    CHECK(f.addComplaint("alice", mine, "slow") > 0);
    CHECK(f.addComplaint("alice", other, "not mine") == FEEDBACK_NOT_YOUR_ORDER);
    CHECK(f.addComplaint("alice", 9999, "no such order") == FEEDBACK_NOT_YOUR_ORDER);
    CHECK(f.addComplaint("alice", -1, "x") == FEEDBACK_INVALID && f.addComplaint("alice", 0, "  ") == FEEDBACK_INVALID);
    CHECK(f.addReview("alice", 5, "great") == FEEDBACK_NO_VISIT);                        // has not paid yet
    CHECK(f.addReview("alice", 9, "x") == FEEDBACK_INVALID);

    o.startNextInKitchen(chef); o.markReady(chef, mine);
    Transaction receipt;
    CHECK(checkout.settle(alice, mine, 110, receipt) == CheckoutResult::OK);
    CHECK(f.addComplaint("alice", mine, "after paying") > 0);                            // a paid order is still hers
    CHECK(f.addComplaint("bob", mine, "stealing") == FEEDBACK_NOT_YOUR_ORDER);
    CHECK(f.addReview("alice", 4, "good") > 0);
    CHECK(f.addReview("bob", 4, "never paid") == FEEDBACK_NO_VISIT);
}

static void testEstimatesUseElapsedTime() {
    std::cout << "customer: estimates use elapsed cooking time and parallel stations\n";
    long long now = 1000000;
    OrderManager o;
    o.setClock([&]() { return now; });
    MenuItem tea(1, "Tea", "Drink", 10);
    Order big(0, 1), small(0, 1);
    big.addItemLimited(tea, 5);       // 5 + 10 = 15 minutes
    small.addItemLimited(tea, 1);     // 5 + 2  = 7 minutes
    int a = o.placeOrder(1, "alice", big);
    int b = o.placeOrder(2, "bob", small);
    int c = o.placeOrder(3, "carol", small);
    int d = o.placeOrder(4, "dave", small);

    CHECK(o.getKitchenStations() == 2);
    // nothing started: a and b cook at once, c waits for the first free station (b, at 7), d for the next (a or c)
    CHECK(o.estimateFor(a).minutes == 15 && o.estimateFor(b).minutes == 7);
    CHECK(o.estimateFor(c).minutes == 14 && o.estimateFor(c).ordersAhead == 2);
    CHECK(o.estimateFor(d).minutes == 21 && o.estimateFor(d).ordersAhead == 3);   // 15 or 14+7: the earlier station

    CHECK(o.startNextInKitchen() == a);
    CHECK(o.getOrder(a)->getStartedAt() == now);
    now += 10 * 60;                                                  // ten minutes of cooking go by
    CHECK(o.estimateFor(a).minutes == 5);                            // 15 - 10 still to go
    CHECK(o.estimateFor(b).minutes == 7);                            // b is cooked on the free station
    CHECK(o.startNextInKitchen() == b);
    now += 20 * 60;                                                  // far longer than expected
    CHECK(o.estimateFor(a).minutes == 1 && o.estimateFor(b).minutes == 1);   // never "0" for an unfinished order
    CHECK(o.estimateFor(c).minutes == 1 + 7 && o.estimateFor(c).ordersAhead == 2);
    CHECK(o.markReady(a) && o.estimateFor(a).minutes == 0);
    CHECK(o.estimateFor(c).minutes == 7);                            // a free station right now

    // the start time survives a restart
    CHECK(FileHandler::saveOrders(o));
    OrderManager reloaded;
    int skipped = 0;
    CHECK(FileHandler::loadOrders(reloaded, skipped) && skipped == 0);
    CHECK(reloaded.getOrder(b)->getStartedAt() == o.getOrder(b)->getStartedAt() && reloaded.getOrder(c)->getStartedAt() == 0);
    // files from before this field existed still load
    writeFile("data/orders.dat", "RESTAURANTHUB_ORDERS 1\n300\nORDER|101|5|Preparing|alice\nITEM|1|Tea|10.00|1\nORDER|102|6|Pending|\nITEM|1|Tea|10.00|1\n");
    OrderManager legacy;
    CHECK(FileHandler::loadOrders(legacy, skipped) && skipped == 0 && legacy.getOrder(101)->getStartedAt() == 0);
    CHECK(legacy.estimateFor(101).minutes == 7);                     // unknown start: the full time

    OrderManager one;
    one.setKitchenStations(0);                                       // nonsense is ignored
    CHECK(one.getKitchenStations() == 2);
}

static void testLookupsAndIndexes() {
    std::cout << "lookups: single-pass finds, id index for bookings, copies instead of pointers\n";
    ReservationManager r;
    Reservation made;
    CHECK(r.book("a", 2, 20270110, 12, 20270101, 9, made) == BookResult::OK);
    int first = made.id;
    CHECK(r.book("b", 2, 20270110, 12, 20270101, 9, made) == BookResult::OK);
    int second = made.id;
    CHECK(r.cancelBooking(first, "b", 20270101, 9) == CancelBookingResult::NOT_YOURS);
    CHECK(r.cancelBooking(first, "a", 20270101, 9) == CancelBookingResult::OK);
    CHECK(r.cancelBooking(first, "a", 20270101, 9) == CancelBookingResult::NOT_FOUND);   // the index forgot it
    CHECK(!r.cancelById(first) && r.cancelById(second) && r.count() == 0);
    CHECK(r.book("c", 2, 20270110, 12, 20270101, 9, made) == BookResult::OK && made.id == 3);   // ids are never reused
    CHECK(r.pruneBefore(20270111) == 1 && r.count() == 0 && !r.cancelById(3));
    Reservation saved(7, "z", 1, 2, 20270110, 12);
    CHECK(r.loadReservation(saved) && !r.loadReservation(saved));                        // a duplicate id is refused via the index
    CHECK(r.cancelById(7));

    OrderManager o;
    MenuItem tea(1, "Tea", "Drink", 10);
    Order cart(0, 1);
    cart.addItemLimited(tea, 1);
    for (int i = 0; i < 50; i++) o.placeOrder(1 + i % 5, "u", cart);
    CHECK(o.findOrder(120).has_value() && o.findOrder(120)->getId() == 120 && !o.findOrder(5).has_value());
    Order gone;
    CHECK(o.removeOrder(101, gone) && gone.getId() == 101 && !o.removeOrder(101, gone));   // head
    CHECK(o.removeOrder(150, gone) && o.removeOrder(130, gone));                           // tail and middle
    CHECK(o.activeCount() == 47 && o.getOrder(130) == nullptr && o.getOrder(149) != nullptr);
    std::optional<Order> copy = o.findOrder(149);
    o.removeOrder(149, gone);
    CHECK(copy.has_value() && copy->getId() == 149);                                       // the copy outlives the order

    MenuManager m;
    int id = m.addItem("Soup", "Starter", 5);
    std::optional<MenuItem> item = m.findItem(id);
    m.removeItem(id);
    CHECK(item.has_value() && item->name == "Soup" && !m.findItem(id).has_value());
}

static void testMenuStaysBalancedWithSortedPrices() {
    std::cout << "menu: sorted price inserts stay fast (self-balancing tree)\n";
    MenuManager m;
    for (int i = 1; i <= 5000; i++) m.addItem("Dish" + std::to_string(i), "x", i);      // prices arrive in sorted order
    CHECK(m.size() == 5000);
    CHECK(m.itemsInPriceRange(100, 104).size() == 5);
    CHECK(m.allItems().front().price == 1 && m.allItems().back().price == 5000);
    for (int i = 1; i <= 5000; i += 2) m.removeItem(i);
    CHECK(m.size() == 2500 && m.itemsInPriceRange(1, 10).size() == 5);
}

int main() {
    // work in a fresh temporary folder
    fs::path dir = fs::temp_directory_path() / "restauranthub_tests";
    fs::remove_all(dir);
    fs::create_directories(dir);
    fs::current_path(dir);
    FileHandler::ensureDataDir();

    testAccountsWithSpecialCharacters();
    testPriceValidation();
    testMoneyRounding();
    testNoDoublePayment();
    testOrderLimits();
    testManyOrders();
    testSafeSave();
    testCustomerOrders();
    testWaitEstimate();
    testTips();
    testDates();
    testReservations();
    testFeedback();
    testCustomerAccountsAndOrderFiles();
    testDraftSessionsAreIndependent();
    testPermissions();
    testSharedEditRules();
    testCheckoutService();
    testSettlementIsSavedTogether();
    testLockoutIsPerAccount();
    testPasswordHashing();
    testCustomerTableContext();
    testWaitlistSeating();
    testFeedbackIsLinkedToVisits();
    testEstimatesUseElapsedTime();
    testLookupsAndIndexes();
    testMenuStaysBalancedWithSortedPrices();

    int result = testSummary();
    fs::current_path(fs::temp_directory_path());
    fs::remove_all(dir);
    return result;
}
