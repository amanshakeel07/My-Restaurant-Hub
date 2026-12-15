#pragma once
#include <iostream>
#include <string>

struct MenuItem {
    int id;
    std::string name;
    std::string category;
    double price;

    MenuItem() : id(0), price(0.0) {}
    MenuItem(int itemId, const std::string& itemName, const std::string& itemCategory, double itemPrice)
        : id(itemId), name(itemName), category(itemCategory), price(itemPrice) {
    }
};

inline std::ostream& operator<<(std::ostream& os, const MenuItem& item) {
    os << "#" << item.id << " " << item.name << " (" << item.category << ") - " << item.price;
    return os;
}