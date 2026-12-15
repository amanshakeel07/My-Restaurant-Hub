#pragma once
#include <iostream>
#include <stdexcept>
#include <functional>

template <typename T>
class DoublyLinkedList {
private:
    struct Node {
        T data;
        Node* next;
        Node* prev;
        Node(const T& value) : data(value), next(nullptr), prev(nullptr) {}
    };

    Node* head;
    Node* tail;
    int count;

    // find the node at an index, walking from whichever end is closer
    Node* getNode(int index) const {
        if (index < 0 || index >= count) {
            throw std::out_of_range("Index out of range");
        }
        Node* current;
        if (index < count / 2) {
            current = head;
            for (int i = 0; i < index; i++) current = current->next;
        }
        else {
            current = tail;
            for (int i = count - 1; i > index; i--) current = current->prev;
        }
        return current;
    }

public:
    DoublyLinkedList() : head(nullptr), tail(nullptr), count(0) {}

    // a copy would share the same nodes and free them twice, so copying is blocked
    DoublyLinkedList(const DoublyLinkedList&) = delete;
    DoublyLinkedList& operator=(const DoublyLinkedList&) = delete;

    ~DoublyLinkedList() {
        while (!isEmpty()) {
            popFront();
        }
    }

    void pushFront(const T& value) {
        Node* newNode = new Node(value);
        if (isEmpty()) {
            head = tail = newNode;
        }
        else {
            newNode->next = head;   // new node points forward to old head
            head->prev = newNode;   // old head points back to new node
            head = newNode;
        }
        count++;
    }

    void pushBack(const T& value) {
        Node* newNode = new Node(value);
        if (isEmpty()) {
            head = tail = newNode;
        }
        else {
            newNode->prev = tail;   // new node points back to old tail
            tail->next = newNode;   // old tail points forward to new node
            tail = newNode;
        }
        count++;
    }

    T popFront() {
        if (isEmpty()) {
            throw std::runtime_error("List is empty");
        }
        T value = head->data;
        Node* temp = head;
        head = head->next;
        if (head == nullptr) {
            tail = nullptr;         // list became empty
        }
        else {
            head->prev = nullptr;
        }
        delete temp;
        count--;
        return value;
    }

    T popBack() {
        if (isEmpty()) {
            throw std::runtime_error("List is empty");
        }
        T value = tail->data;
        Node* temp = tail;
        tail = tail->prev;
        if (tail == nullptr) {
            head = nullptr;         // list became empty
        }
        else {
            tail->next = nullptr;
        }
        delete temp;
        count--;
        return value;
    }

    // remove the item at any position and return it
    T removeAt(int index) {
        if (index < 0 || index >= count) {
            throw std::out_of_range("Index out of range");
        }
        if (index == 0) return popFront();
        if (index == count - 1) return popBack();

        Node* target = getNode(index);
        target->prev->next = target->next;   // skip over target going forward
        target->next->prev = target->prev;   // skip over target going backward
        T value = target->data;
        delete target;
        count--;
        return value;
    }

    // visit every item from front to back in one pass (O(n); calling at(i) in a loop is O(n^2))
    void forEach(const std::function<void(T&)>& visit) {
        for (Node* node = head; node != nullptr; node = node->next) {
            visit(node->data);
        }
    }

    // first item for which the test is true, or nullptr; stops at the first match (single pass).
    // The pointer stays valid until that item is removed, so use it right away.
    T* findIf(const std::function<bool(const T&)>& test) {
        for (Node* node = head; node != nullptr; node = node->next) {
            if (test(node->data)) return &node->data;
        }
        return nullptr;
    }

    // unlink and return the first item for which the test is true, in one pass; false if none matched
    bool removeFirstIf(const std::function<bool(const T&)>& test, T& removed) {
        for (Node* node = head; node != nullptr; node = node->next) {
            if (!test(node->data)) continue;
            if (node->prev) node->prev->next = node->next; else head = node->next;
            if (node->next) node->next->prev = node->prev; else tail = node->prev;
            removed = node->data;
            delete node;
            count--;
            return true;
        }
        return false;
    }

    T& at(int index) {
        return getNode(index)->data;
    }

    bool isEmpty() const {
        return head == nullptr;
    }

    int size() const {
        return count;
    }

    void printForward() const {
        Node* current = head;
        while (current != nullptr) {
            std::cout << current->data << " ";
            current = current->next;
        }
        std::cout << std::endl;
    }

    void printBackward() const {
        Node* current = tail;
        while (current != nullptr) {
            std::cout << current->data << " ";
            current = current->prev;
        }
        std::cout << std::endl;
    }
};