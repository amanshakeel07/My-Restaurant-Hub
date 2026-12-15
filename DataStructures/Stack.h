#pragma once
#include <iostream>
#include <stdexcept>

template <typename T>
class Stack {
private:
    struct Node {
        T data;
        Node* next;
        Node(const T& value) : data(value), next(nullptr) {}
    };

    Node* topNode;
    int count;

public:
    Stack() : topNode(nullptr), count(0) {}

    // a copy would share the same nodes and free them twice, so copying is blocked
    Stack(const Stack&) = delete;
    Stack& operator=(const Stack&) = delete;

    ~Stack() {
        // keep removing the top node until the stack is empty
        while (!isEmpty()) {
            pop();
        }
    }

    void push(const T& value) {
        Node* newNode = new Node(value);
        newNode->next = topNode;   // new node points at the old top
        topNode = newNode;         // new node becomes the top
        count++;
    }

    T pop() {
        if (isEmpty()) {
            throw std::runtime_error("Stack is empty");
        }
        T value = topNode->data;   // 1. save the value
        Node* temp = topNode;      // 2. remember the old top
        topNode = topNode->next;   // 3. move top down one node
        delete temp;               // 4. free the old node
        count--;
        return value;
    }

    T& peek() {
        if (isEmpty()) {
            throw std::runtime_error("Stack is empty");
        }
        return topNode->data;
    }

    bool isEmpty() const {
        return topNode == nullptr;
    }

    int size() const {
        return count;
    }
};