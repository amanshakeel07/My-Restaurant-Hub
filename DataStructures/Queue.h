#pragma once
#include <iostream>
#include <stdexcept>

template <typename T>
class Queue {
private:
    struct Node {
        T data;
        Node* next;
        Node(const T& value) : data(value), next(nullptr) {}
    };

    Node* frontNode;   // next item to leave
    Node* rearNode;    // last item that joined
    int count;

public:
    Queue() : frontNode(nullptr), rearNode(nullptr), count(0) {}

    // a copy would share the same nodes and free them twice, so copying is blocked
    Queue(const Queue&) = delete;
    Queue& operator=(const Queue&) = delete;

    ~Queue() {
        while (!isEmpty()) {
            dequeue();
        }
    }

    void enqueue(const T& value) {
        Node* newNode = new Node(value);
        if (isEmpty()) {
            frontNode = newNode;       // first item is both front and rear
            rearNode = newNode;
        }
        else {
            rearNode->next = newNode;  // attach after the current rear
            rearNode = newNode;        // new node becomes the rear
        }
        count++;
    }

    T dequeue() {
        if (isEmpty()) {
            throw std::runtime_error("Queue is empty");
        }
        T value = frontNode->data;     // 1. save the value
        Node* temp = frontNode;        // 2. remember the old front
        frontNode = frontNode->next;   // 3. move front forward
        if (frontNode == nullptr) {
            rearNode = nullptr;        // queue became empty, so reset rear too
        }
        delete temp;                   // 4. free the old node
        count--;
        return value;
    }

    T& peek() {
        if (isEmpty()) {
            throw std::runtime_error("Queue is empty");
        }
        return frontNode->data;
    }

    bool isEmpty() const {
        return frontNode == nullptr;
    }

    int size() const {
        return count;
    }
};