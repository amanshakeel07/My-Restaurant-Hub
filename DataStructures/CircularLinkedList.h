#pragma once
#include <iostream>
#include <stdexcept>

template <typename T>
class CircularLinkedList {
private:
    struct Node {
        T data;
        Node* next;
        Node(const T& value) : data(value), next(nullptr) {}
    };

    Node* tail;   // the last node; tail->next is the front (head)
    int count;

public:
    CircularLinkedList() : tail(nullptr), count(0) {}

    // a copy would share the same nodes and free them twice, so copying is blocked
    CircularLinkedList(const CircularLinkedList&) = delete;
    CircularLinkedList& operator=(const CircularLinkedList&) = delete;

    ~CircularLinkedList() {
        while (!isEmpty()) {
            removeFront();
        }
    }

    // add a new item at the back of the circle
    void addBack(const T& value) {
        Node* newNode = new Node(value);
        if (isEmpty()) {
            tail = newNode;
            tail->next = tail;          // a single node points to itself
        }
        else {
            newNode->next = tail->next; // new node points at the front
            tail->next = newNode;       // old tail points at new node
            tail = newNode;             // new node becomes the tail
        }
        count++;
    }

    // remove and return the front item
    T removeFront() {
        if (isEmpty()) {
            throw std::runtime_error("List is empty");
        }
        Node* head = tail->next;
        T value = head->data;
        if (head == tail) {
            tail = nullptr;             // it was the only node
        }
        else {
            tail->next = head->next;    // tail now points at the new front
        }
        delete head;
        count--;
        return value;
    }

    // remove and return the item at any position (0 = front)
    T removeAt(int index) {
        if (index < 0 || index >= count) {
            throw std::out_of_range("Index out of range");
        }
        if (index == 0) {
            return removeFront();
        }
        Node* prev = tail->next;                 // start at the front
        for (int i = 0; i < index - 1; i++) {
            prev = prev->next;                   // stop one node before the target
        }
        Node* target = prev->next;
        T value = target->data;
        prev->next = target->next;               // skip over the target
        if (target == tail) {
            tail = prev;                         // removed the last node
        }
        delete target;
        count--;
        return value;
    }

    // move the front item to the back
    void rotate() {
        if (count > 1) {
            tail = tail->next;   // the old front becomes the new tail
        }
    }

    T& front() {
        if (isEmpty()) {
            throw std::runtime_error("List is empty");
        }
        return tail->next->data;
    }

    bool isEmpty() const {
        return tail == nullptr;
    }

    int size() const {
        return count;
    }

    void print() const {
        if (isEmpty()) {
            std::cout << std::endl;
            return;
        }
        Node* current = tail->next;
        for (int i = 0; i < count; i++) {   // count the steps, because the list never ends
            std::cout << current->data << " ";
            current = current->next;
        }
        std::cout << std::endl;
    }
};
