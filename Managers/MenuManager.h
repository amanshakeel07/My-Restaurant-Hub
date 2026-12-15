#pragma once
#include <iostream>
#include <string>
#include <vector>
#include <utility>
#include <climits>
#include <cmath>
#include "../DataStructures/HashMap.h"
#include "../DataStructures/AVLTree.h"
#include <optional>
#include "../Models/User.h"
#include "Permissions.h"
#include "../Models/MenuItem.h"

class MenuManager {
private:
    HashMap<int, MenuItem> items;                 // id -> item (fast lookup)
    AVLTree<std::pair<double, int>, int> byPrice;     // (price, id) -> id (sorted by price)
    int nextId;

public:
    MenuManager() : nextId(1) {}

    // a price must be a real number above zero (NaN and infinity are not allowed)
    static bool validPrice(double price) { return std::isfinite(price) && price > 0; }

    // add a new item and return the id it was given, or -1 if the name or price is not valid
    int addItem(const std::string& name, const std::string& category, double price) {
        if (name.empty() || !validPrice(price)) return -1;
        int id = nextId++;
        items.insert(id, MenuItem(id, name, category, price));
        byPrice.insert(std::pair<double, int>(price, id), id);
        return id;
    }

    // returns nullptr if there is no such item; use the pointer right away, before adding more items
    MenuItem* getItem(int id) {
        return items.find(id);
    }

    // a copy of the item, or nothing; safe to keep while the menu changes
    std::optional<MenuItem> findItem(int id) {
        MenuItem* item = items.find(id);
        if (item == nullptr) return std::nullopt;
        return *item;
    }

    // ---- admin-only versions: the role check lives here ----
    int addItem(const Actor& who, const std::string& name, const std::string& category, double price) {
        return allowed(who, Permission::MANAGE_MENU) ? addItem(name, category, price) : -1;
    }
    bool updatePrice(const Actor& who, int id, double newPrice) {
        return allowed(who, Permission::MANAGE_MENU) && updatePrice(id, newPrice);
    }
    bool removeItem(const Actor& who, int id) {
        return allowed(who, Permission::MANAGE_MENU) && removeItem(id);
    }

    bool updatePrice(int id, double newPrice) {
        if (!validPrice(newPrice)) return false;
        MenuItem* item = items.find(id);
        if (item == nullptr) return false;
        byPrice.remove(std::pair<double, int>(item->price, id));   // take out the old price entry
        item->price = newPrice;
        byPrice.insert(std::pair<double, int>(newPrice, id), id);  // put in the new one
        return true;
    }

    bool removeItem(int id) {
        MenuItem* item = items.find(id);
        if (item == nullptr) return false;
        byPrice.remove(std::pair<double, int>(item->price, id));
        items.remove(id);
        return true;
    }

    // every item with low <= price <= high, cheapest first
    std::vector<MenuItem> itemsInPriceRange(double low, double high) {
        std::vector<MenuItem> result;
        byPrice.rangeQuery(
            std::pair<double, int>(low, INT_MIN),
            std::pair<double, int>(high, INT_MAX),
            [&](const std::pair<double, int>&, int& id) {
                MenuItem* item = items.find(id);
                if (item) result.push_back(*item);
            });
        return result;
    }

    // print the whole menu, cheapest first
    void printByPrice() {
        byPrice.inOrder([&](const std::pair<double, int>&, int& id) {
            MenuItem* item = items.find(id);
            if (item) std::cout << *item << std::endl;
            });
    }

    int size() const { return items.size(); }

    // ---------- for saving and loading ----------

    // every item, cheapest first
    std::vector<MenuItem> allItems() {
        std::vector<MenuItem> result;
        byPrice.inOrder([&](const std::pair<double, int>&, int& id) {
            MenuItem* item = items.find(id);
            if (item) result.push_back(*item);
            });
        return result;
    }

    int nextIdValue() const { return nextId; }

    // insert an item with its saved id (the caller makes sure the id is not already used)
    void loadItem(const MenuItem& item) {
        items.insert(item.id, item);
        byPrice.insert(std::pair<double, int>(item.price, item.id), item.id);
        if (item.id >= nextId) nextId = item.id + 1;
    }

    // make sure new ids continue after the saved ones, even if the last items were deleted
    void reserveIds(int next) {
        if (next > nextId) nextId = next;
    }
};