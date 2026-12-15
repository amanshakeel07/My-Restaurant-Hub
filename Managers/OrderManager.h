#pragma once
#include <iostream>
#include <string>
#include <vector>
#include <memory>
#include <optional>
#include <functional>
#include <algorithm>
#include <chrono>
#include <cmath>
#include "../DataStructures/DoublyLinkedList.h"
#include "../DataStructures/HashMap.h"
#include "../DataStructures/Queue.h"
#include "../DataStructures/Stack.h"
#include "../Models/Order.h"
#include "../Models/MenuItem.h"
#include "../Models/User.h"
#include "Permissions.h"

// results for order cancellation
enum class CancelResult { OK, NOT_FOUND, NOT_YOURS, ALREADY_STARTED, NOT_ALLOWED };

// estimate of how long until an order is ready/served
struct WaitEstimate {
    bool found = false;
    OrderStatus status = OrderStatus::PENDING;
    int ordersAhead = 0;     // unready orders ahead of this one
    int minutes = 0;         // 0 when the order is already ready
};

// how many orders the kitchen can cook at the same time, unless told otherwise
constexpr int DEFAULT_KITCHEN_STATIONS = 2;

class OrderManager {
public:
    typedef std::function<long long()> Clock;     // seconds since 1970; replaceable so tests can control time

private:
    enum class ActionType { ADD, REMOVE };

    // one undoable step while building a draft order
    struct Action {
        ActionType type;
        MenuItem item;
        int quantity;
    };

    // isolated draft & undo/redo state per waiter key (e.g. waiter username or "default")
    struct DraftSession {
        Order draft;
        bool hasDraft = false;
        Stack<Action> undoStack;     // Stacks cannot be copied, so sessions live on the heap
        Stack<Action> redoStack;
    };

    DoublyLinkedList<Order> activeOrders;                              // submitted orders not yet paid
    Queue<int> kitchenQueue;                                           // order ids waiting for the kitchen
    HashMap<std::string, std::shared_ptr<DraftSession>> draftSessions; // per-waiter workspaces, O(1) lookup
    int nextOrderId;
    int kitchenStations;
    Clock clock;

    static long long systemSeconds() {
        return std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }

    static void clearStack(Stack<Action>& s) {
        while (!s.isEmpty()) s.pop();
    }

    static bool isValidItem(const MenuItem& item) { return Order::isValidDish(item); }

    DraftSession* findSession(const std::string& key) {
        std::shared_ptr<DraftSession>* slot = draftSessions.find(key);
        return slot ? slot->get() : nullptr;
    }

    DraftSession& getOrCreateSession(const std::string& key) {
        DraftSession* existing = findSession(key);
        if (existing != nullptr) return *existing;
        std::shared_ptr<DraftSession> created = std::make_shared<DraftSession>();
        draftSessions.insert(key, created);
        return *created;
    }

    // find a customer's own order that the kitchen has not started yet
    Order* editableOrder(int orderId, const std::string& customer, EditResult& problem) {
        Order* order = getOrder(orderId);
        if (order == nullptr) { problem = EditResult::NOT_FOUND; return nullptr; }
        if (customer.empty() || order->getCustomer() != customer) { problem = EditResult::NOT_YOURS; return nullptr; }
        if (order->getStatus() != OrderStatus::PENDING) { problem = EditResult::ALREADY_STARTED; return nullptr; }
        problem = EditResult::OK;
        return order;
    }

    // minutes of cooking this order still needs, given when it started
    int remainingMinutes(const Order& order) const {
        if (order.getStartedAt() <= 0) return order.prepMinutes();
        long long elapsedSeconds = clock() - order.getStartedAt();
        if (elapsedSeconds < 0) elapsedSeconds = 0;
        int elapsedMinutes = static_cast<int>(elapsedSeconds / 60);
        int left = order.prepMinutes() - elapsedMinutes;
        return left < 1 ? 1 : left;        // an unfinished order always needs at least a minute more
    }

public:
    OrderManager() : nextOrderId(101), kitchenStations(DEFAULT_KITCHEN_STATIONS), clock(systemSeconds) {}

    // copying is disabled to avoid duplicating raw pointers in custom data structures
    OrderManager(const OrderManager&) = delete;
    OrderManager& operator=(const OrderManager&) = delete;

    void setClock(const Clock& newClock) { if (newClock) clock = newClock; }
    void setKitchenStations(int stations) { if (stations >= 1) kitchenStations = stations; }
    int getKitchenStations() const { return kitchenStations; }

    // ---------- building an order (undo / redo, per waiter) ----------

    // returns the new order id, or -1 if the table number or waiter key is invalid
    int startOrder(int tableNumber, const std::string& waiterKey = "default") {
        if (tableNumber < 1 || waiterKey.empty()) return -1;
        DraftSession& session = getOrCreateSession(waiterKey);
        session.draft = Order(nextOrderId++, tableNumber);
        session.hasDraft = true;
        clearStack(session.undoStack);
        clearStack(session.redoStack);
        return session.draft.getId();
    }

    // discard an in-progress draft without submitting it to the kitchen
    bool discardDraft(const std::string& waiterKey = "default") {
        DraftSession* session = findSession(waiterKey);
        if (session == nullptr || !session->hasDraft) return false;
        session->hasDraft = false;
        session->draft = Order();
        clearStack(session->undoStack);
        clearStack(session->redoStack);
        return true;
    }

    // qty must be 1..MAX_ITEM_QUANTITY, and total quantity of that dish may not exceed MAX_ITEM_QUANTITY
    bool addToDraft(const MenuItem& item, int qty = 1, const std::string& waiterKey = "default") {
        DraftSession* session = findSession(waiterKey);
        if (session == nullptr || !session->hasDraft) return false;
        if (session->draft.tryAdd(item, qty) != EditResult::OK) return false;
        session->undoStack.push(Action{ ActionType::ADD, item, qty });
        clearStack(session->redoStack);
        return true;
    }

    bool removeFromDraft(int menuItemId, int qty = 1, const std::string& waiterKey = "default") {
        DraftSession* session = findSession(waiterKey);
        if (session == nullptr || !session->hasDraft || menuItemId <= 0 || qty < 1) return false;

        for (const OrderItem& line : session->draft.getItems()) {
            if (line.menuItemId == menuItemId) {
                int removed = (qty < line.quantity) ? qty : line.quantity;
                MenuItem item(line.menuItemId, line.name, "", line.price);
                session->draft.tryRemove(menuItemId, removed, true);
                session->undoStack.push(Action{ ActionType::REMOVE, item, removed });
                clearStack(session->redoStack);
                return true;
            }
        }
        return false;
    }

    bool undo(const std::string& waiterKey = "default") {
        DraftSession* session = findSession(waiterKey);
        if (session == nullptr || !session->hasDraft || session->undoStack.isEmpty()) return false;
        Action a = session->undoStack.pop();
        if (a.type == ActionType::ADD) session->draft.removeItem(a.item.id, a.quantity);
        else                           session->draft.addItem(a.item, a.quantity);
        session->redoStack.push(a);
        return true;
    }

    bool redo(const std::string& waiterKey = "default") {
        DraftSession* session = findSession(waiterKey);
        if (session == nullptr || !session->hasDraft || session->redoStack.isEmpty()) return false;
        Action a = session->redoStack.pop();
        if (a.type == ActionType::ADD) session->draft.addItem(a.item, a.quantity);
        else                           session->draft.removeItem(a.item.id, a.quantity);
        session->undoStack.push(a);
        return true;
    }

    bool canUndo(const std::string& waiterKey = "default") {
        DraftSession* session = findSession(waiterKey);
        return session != nullptr && session->hasDraft && !session->undoStack.isEmpty();
    }

    bool canRedo(const std::string& waiterKey = "default") {
        DraftSession* session = findSession(waiterKey);
        return session != nullptr && session->hasDraft && !session->redoStack.isEmpty();
    }

    // a copy of the draft (a reference could dangle when sessions change)
    Order currentDraft(const std::string& waiterKey = "default") {
        DraftSession* session = findSession(waiterKey);
        if (session == nullptr || !session->hasDraft) return Order();
        return session->draft;
    }

    bool hasDraftOrder(const std::string& waiterKey = "default") {
        DraftSession* session = findSession(waiterKey);
        return session != nullptr && session->hasDraft;
    }

    // send the draft to the kitchen; returns the order id, or -1 if empty or no draft exists
    int submitOrder(const std::string& waiterKey = "default") {
        DraftSession* session = findSession(waiterKey);
        if (session == nullptr || !session->hasDraft || session->draft.isEmpty()) return -1;

        session->draft.setStatus(OrderStatus::PENDING);
        activeOrders.pushBack(session->draft);
        kitchenQueue.enqueue(session->draft.getId());

        int id = session->draft.getId();
        session->hasDraft = false;
        session->draft = Order();
        clearStack(session->undoStack);
        clearStack(session->redoStack);
        return id;
    }

    // ---- the same draft operations, with the role check done here (key = the actor's username) ----
    int startOrder(const Actor& who, int tableNumber) {
        return allowed(who, Permission::TAKE_ORDERS) ? startOrder(tableNumber, who.username) : -1;
    }
    bool addToDraft(const Actor& who, const MenuItem& item, int qty) {
        return allowed(who, Permission::TAKE_ORDERS) && addToDraft(item, qty, who.username);
    }
    bool removeFromDraft(const Actor& who, int menuItemId, int qty) {
        return allowed(who, Permission::TAKE_ORDERS) && removeFromDraft(menuItemId, qty, who.username);
    }
    bool undo(const Actor& who) { return allowed(who, Permission::TAKE_ORDERS) && undo(who.username); }
    bool redo(const Actor& who) { return allowed(who, Permission::TAKE_ORDERS) && redo(who.username); }
    bool discardDraft(const Actor& who) { return allowed(who, Permission::TAKE_ORDERS) && discardDraft(who.username); }
    int submitOrder(const Actor& who) {
        return allowed(who, Permission::TAKE_ORDERS) ? submitOrder(who.username) : -1;
    }

    // ---------- customer orders ----------

    // submit a customer cart directly to the kitchen queue; returns new order id or -1 on invalid input
    int placeOrder(int table, const std::string& customer, const Order& cart) {
        if (table < 1 || customer.empty() || cart.isEmpty()) return -1;
        for (const OrderItem& line : cart.getItems()) {
            if (line.menuItemId <= 0 || line.quantity < 1 || line.quantity > MAX_ITEM_QUANTITY) return -1;
            if (!std::isfinite(line.price) || line.price < 0.0) return -1;
        }
        Order order(nextOrderId++, table);
        order.setCustomer(customer);
        order.setStatus(OrderStatus::PENDING);
        for (const OrderItem& line : cart.getItems()) {
            order.addItem(MenuItem(line.menuItemId, line.name, "", line.price), line.quantity);
        }
        activeOrders.pushBack(order);
        kitchenQueue.enqueue(order.getId());
        return order.getId();
    }

    // customers only; the order is always placed in the actor's own name
    int placeOrder(const Actor& who, int table, const Order& cart) {
        if (!allowed(who, Permission::ORDER_AS_CUSTOMER)) return -1;
        return placeOrder(table, who.username, cart);
    }

    // active orders belonging to one customer, in submission order
    std::vector<Order> ordersOf(const std::string& customer) {
        std::vector<Order> result;
        if (customer.empty()) return result;
        activeOrders.forEach([&](Order& order) {
            if (order.getCustomer() == customer) result.push_back(order);
            });
        return result;
    }

    // active orders sitting at one table (any status)
    std::vector<Order> ordersAtTable(int table) {
        std::vector<Order> result;
        activeOrders.forEach([&](Order& order) {
            if (order.getTableNumber() == table) result.push_back(order);
            });
        return result;
    }

    bool hasActiveOrderAtTable(int table) {
        return activeOrders.findIf([&](const Order& o) { return o.getTableNumber() == table; }) != nullptr;
    }

    // a customer may cancel their own order only while it is still PENDING
    CancelResult cancelOrder(int orderId, const std::string& customer) {
        Order* order = getOrder(orderId);
        if (order == nullptr) return CancelResult::NOT_FOUND;
        if (customer.empty() || order->getCustomer() != customer) return CancelResult::NOT_YOURS;
        if (order->getStatus() != OrderStatus::PENDING) return CancelResult::ALREADY_STARTED;
        Order removed;
        removeOrder(orderId, removed); // cancelled id stays in kitchenQueue and is skipped when dequeued
        return CancelResult::OK;
    }

    CancelResult cancelOrder(const Actor& who, int orderId) {
        if (!allowed(who, Permission::ORDER_AS_CUSTOMER)) return CancelResult::NOT_ALLOWED;
        return cancelOrder(orderId, who.username);
    }

    // cancel an unstarted (PENDING) order as staff/waiter/admin (e.g., waiter-created order)
    bool cancelUnstartedOrder(int orderId) {
        Order* order = getOrder(orderId);
        if (order == nullptr || order->getStatus() != OrderStatus::PENDING) return false;
        Order removed;
        return removeOrder(orderId, removed);
    }

    CancelResult cancelUnstartedOrder(const Actor& who, int orderId) {
        if (!allowed(who, Permission::CANCEL_ANY_UNSTARTED)) return CancelResult::NOT_ALLOWED;
        Order* order = getOrder(orderId);
        if (order == nullptr) return CancelResult::NOT_FOUND;
        if (order->getStatus() != OrderStatus::PENDING) return CancelResult::ALREADY_STARTED;
        Order removed;
        removeOrder(orderId, removed);
        return CancelResult::OK;
    }

    // add a dish to a customer's PENDING order (same validation as the unsent cart: Order::tryAdd)
    EditResult addDishToOrder(int orderId, const std::string& customer, const MenuItem& item, int qty) {
        EditResult problem;
        Order* order = editableOrder(orderId, customer, problem);
        if (order == nullptr) return problem;
        return order->tryAdd(item, qty);
    }

    // remove part or all of a dish from a PENDING order without leaving it empty (Order::tryRemove)
    EditResult removeDishFromOrder(int orderId, const std::string& customer, int menuItemId, int qty) {
        EditResult problem;
        Order* order = editableOrder(orderId, customer, problem);
        if (order == nullptr) return problem;
        return order->tryRemove(menuItemId, qty, false);
    }

    EditResult addDishToOrder(const Actor& who, int orderId, const MenuItem& item, int qty) {
        if (!allowed(who, Permission::ORDER_AS_CUSTOMER)) return EditResult::NOT_ALLOWED;
        return addDishToOrder(orderId, who.username, item, qty);
    }

    EditResult removeDishFromOrder(const Actor& who, int orderId, int menuItemId, int qty) {
        if (!allowed(who, Permission::ORDER_AS_CUSTOMER)) return EditResult::NOT_ALLOWED;
        return removeDishFromOrder(orderId, who.username, menuItemId, qty);
    }

    // Estimate for an order. The kitchen cooks up to `kitchenStations` orders at once (or as many as are
    // already on the stove). Orders being cooked count only the time they have left; waiting orders are
    // handed, in arrival order, to whichever station frees up first.
    WaitEstimate estimateFor(int orderId) {
        WaitEstimate estimate;
        Order* target = getOrder(orderId);
        if (target == nullptr) return estimate;
        estimate.found = true;
        estimate.status = target->getStatus();
        if (target->getStatus() == OrderStatus::READY || target->getStatus() == OrderStatus::PAID) return estimate;

        std::vector<int> stations;               // minutes until each busy station is free
        activeOrders.forEach([&](Order& o) {
            if (o.getStatus() == OrderStatus::PREPARING) stations.push_back(remainingMinutes(o));
            });
        if (target->getStatus() == OrderStatus::PREPARING) {
            estimate.minutes = remainingMinutes(*target);
            return estimate;
        }
        while (static_cast<int>(stations.size()) < kitchenStations) stations.push_back(0);

        int ahead = 0, finish = 0;
        bool done = false;
        activeOrders.forEach([&](Order& o) {
            if (done) return;
            if (o.getStatus() == OrderStatus::PREPARING) { ahead++; return; }
            if (o.getStatus() != OrderStatus::PENDING) return;
            std::vector<int>::iterator soonest = std::min_element(stations.begin(), stations.end());
            *soonest += o.prepMinutes();
            if (o.getId() == orderId) { finish = *soonest; done = true; }
            else ahead++;
            });
        estimate.ordersAhead = ahead;
        estimate.minutes = finish;
        return estimate;
    }

    // ---------- kitchen (queue) ----------

    // peek next valid pending order id without mutating the queue (-1 if none)
    int peekNextKitchenOrderId() {
        if (kitchenQueue.isEmpty()) return -1;
        int frontId = kitchenQueue.peek();
        Order* order = getOrder(frontId);
        if (order != nullptr && order->getStatus() == OrderStatus::PENDING) return frontId;
        return -1;
    }

    // dequeue next valid order, set status to PREPARING, and return its id (-1 if none)
    int startNextInKitchen() {
        while (!kitchenQueue.isEmpty()) {
            int id = kitchenQueue.dequeue();
            Order* order = getOrder(id);
            if (order != nullptr && order->getStatus() == OrderStatus::PENDING) {
                order->setStatus(OrderStatus::PREPARING);
                order->setStartedAt(clock());
                return id;
            }
        }
        return -1;
    }

    bool markReady(int orderId) {
        Order* order = getOrder(orderId);
        if (order == nullptr || order->getStatus() != OrderStatus::PREPARING) return false;
        order->setStatus(OrderStatus::READY);
        return true;
    }

    int startNextInKitchen(const Actor& who) {
        return allowed(who, Permission::COOK) ? startNextInKitchen() : -1;
    }
    bool markReady(const Actor& who, int orderId) {
        return allowed(who, Permission::COOK) && markReady(orderId);
    }

    // count of active orders currently waiting in PENDING state (excludes cancelled/already-started orders)
    int kitchenQueueSize() {
        int waiting = 0;
        activeOrders.forEach([&](Order& order) {
            if (order.getStatus() == OrderStatus::PENDING) waiting++;
            });
        return waiting;
    }

    std::vector<Order> ordersByStatus(OrderStatus target) {
        std::vector<Order> result;
        activeOrders.forEach([&](Order& order) {
            if (order.getStatus() == target) result.push_back(order);
            });
        return result;
    }

    // ---------- active orders (doubly linked list) ----------

    // returns nullptr if not found. The pointer is only good until the next change to the order list:
    // inside this class it is fine; callers outside should prefer findOrder (a copy) and then use the id.
    Order* getOrder(int orderId) {
        return activeOrders.findIf([&](const Order& o) { return o.getId() == orderId; });
    }

    // a copy of the order, or nothing: safe to keep while other changes happen
    std::optional<Order> findOrder(int orderId) {
        Order* order = getOrder(orderId);
        if (order == nullptr) return std::nullopt;
        return *order;
    }

    // remove an order from activeOrders (on cancellation or payment settlement), in a single pass
    bool removeOrder(int orderId, Order& removedOrder) {
        return activeOrders.removeFirstIf([&](const Order& o) { return o.getId() == orderId; }, removedOrder);
    }

    int activeCount() const { return activeOrders.size(); }

    void printActive() {
        activeOrders.forEach([](Order& order) { std::cout << order << std::endl; });
    }

    // ---------- persistence helpers ----------

    std::vector<Order> allActiveOrders() {
        std::vector<Order> result;
        activeOrders.forEach([&](Order& order) { result.push_back(order); });
        return result;
    }

    int nextOrderIdValue() const { return nextOrderId; }

    // restore a saved order; PENDING orders are re-enqueued in saved order
    bool loadActiveOrder(const Order& order) {
        if (order.getId() < 1 || order.isEmpty() || order.getTableNumber() < 1) return false;
        if (order.getStatus() == OrderStatus::PAID) return false;
        if (getOrder(order.getId()) != nullptr) return false;

        activeOrders.pushBack(order);
        if (order.getStatus() == OrderStatus::PENDING) {
            kitchenQueue.enqueue(order.getId());
        }
        if (order.getId() >= nextOrderId) nextOrderId = order.getId() + 1;
        return true;
    }

    // remove active orders matched by isPaid (crash-recovery deduplication)
    int dropOrdersWhere(const std::function<bool(int)>& isPaid) {
        int removed = 0;
        for (const Order& order : allActiveOrders()) {
            if (isPaid(order.getId())) {
                Order ignored;
                if (removeOrder(order.getId(), ignored)) removed++;
            }
        }
        return removed;
    }

    void reserveOrderIds(int next) {
        if (next > nextOrderId) nextOrderId = next;
    }
};
