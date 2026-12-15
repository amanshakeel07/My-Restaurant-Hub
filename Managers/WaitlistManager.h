#pragma once
#include <iostream>
#include <string>
#include <vector>
#include "../DataStructures/CircularLinkedList.h"
#include "../Models/Customer.h"

class WaitlistManager {
private:
    CircularLinkedList<Customer> waitlist;

public:
    WaitlistManager() {}

    // copying would share raw pointers inside the list, so it is blocked
    WaitlistManager(const WaitlistManager&) = delete;
    WaitlistManager& operator=(const WaitlistManager&) = delete;

    bool addCustomer(const std::string& name, int partySize) {
        if (name.empty() || partySize < 1) return false;
        waitlist.addBack(Customer(name, partySize));
        return true;
    }

    // look at the customer at the front of the line without removing them
    bool peekNext(Customer& next) {
        if (waitlist.isEmpty()) return false;
        next = waitlist.front();
        return true;
    }

    // seat the customer at the front of the line
    bool seatNext(Customer& seated) {
        if (waitlist.isEmpty()) return false;
        seated = waitlist.removeFront();
        return true;
    }

    // move the front customer to the back (for example, they stepped away)
    bool skipNext() {
        if (waitlist.size() < 2) return false;
        waitlist.rotate();
        return true;
    }

    // remove a customer by position (1 = front), for example if they leave
    bool removeAt(int position, Customer& removed) {
        if (position < 1 || position > waitlist.size()) return false;
        removed = waitlist.removeAt(position - 1);
        return true;
    }

    // rotating once per customer brings the list back to where it started
    void print() {
        int n = waitlist.size();
        for (int i = 0; i < n; i++) {
            std::cout << (i + 1) << ". " << waitlist.front() << std::endl;
            waitlist.rotate();
        }
    }

    // every customer, front of the line first (for saving)
    std::vector<Customer> allCustomers() {
        std::vector<Customer> result;
        int n = waitlist.size();
        for (int i = 0; i < n; i++) {
            result.push_back(waitlist.front());
            waitlist.rotate();
        }
        return result;
    }

    int size() const { return waitlist.size(); }
};