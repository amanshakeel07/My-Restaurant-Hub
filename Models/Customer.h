#pragma once
#include <iostream>
#include <string>

struct Customer {
    std::string name;
    int partySize;

    Customer() : partySize(1) {}
    Customer(const std::string& customerName, int size) : name(customerName), partySize(size) {}
};

inline std::ostream& operator<<(std::ostream& os, const Customer& c) {
    os << c.name << " (party of " << c.partySize << ")";
    return os;
}