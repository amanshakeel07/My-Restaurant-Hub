#pragma once
#include <iostream>
#include <functional>

// K = key type (must support <), V = value type
template <typename K, typename V>
class BST {
private:
    struct Node {
        K key;
        V value;
        Node* left;
        Node* right;
        Node(const K& k, const V& v) : key(k), value(v), left(nullptr), right(nullptr) {}
    };

    Node* root;
    int count;

    Node* insertNode(Node* node, const K& key, const V& value) {
        if (node == nullptr) {
            count++;
            return new Node(key, value);
        }
        if (key < node->key) {
            node->left = insertNode(node->left, key, value);
        }
        else if (node->key < key) {
            node->right = insertNode(node->right, key, value);
        }
        else {
            node->value = value;            // same key: update the value
        }
        return node;
    }

    Node* findNode(Node* node, const K& key) const {
        while (node != nullptr) {
            if (key < node->key) node = node->left;
            else if (node->key < key) node = node->right;
            else return node;               // keys are equal
        }
        return nullptr;
    }

    Node* minNode(Node* node) const {
        while (node->left != nullptr) node = node->left;
        return node;
    }

    Node* removeNode(Node* node, const K& key, bool& removed) {
        if (node == nullptr) return nullptr;

        if (key < node->key) {
            node->left = removeNode(node->left, key, removed);
        }
        else if (node->key < key) {
            node->right = removeNode(node->right, key, removed);
        }
        else {
            removed = true;
            if (node->left == nullptr) {            // 0 or 1 child (right)
                Node* child = node->right;
                delete node;
                return child;
            }
            if (node->right == nullptr) {           // 1 child (left)
                Node* child = node->left;
                delete node;
                return child;
            }
            // 2 children: replace with the smallest node on the right
            Node* successor = minNode(node->right);
            K successorKey = successor->key;        // copy before the node is deleted
            node->key = successor->key;
            node->value = successor->value;
            bool ignore = false;
            node->right = removeNode(node->right, successorKey, ignore);
        }
        return node;
    }

    void inOrderWalk(Node* node, const std::function<void(const K&, V&)>& visit) {
        if (node == nullptr) return;
        inOrderWalk(node->left, visit);
        visit(node->key, node->value);
        inOrderWalk(node->right, visit);
    }

    void rangeWalk(Node* node, const K& low, const K& high,
        const std::function<void(const K&, V&)>& visit) {
        if (node == nullptr) return;
        if (low < node->key) rangeWalk(node->left, low, high, visit);   // left side may hold matches
        if (!(node->key < low) && !(high < node->key)) {                // low <= key <= high
            visit(node->key, node->value);
        }
        if (node->key < high) rangeWalk(node->right, low, high, visit); // right side may hold matches
    }

    int heightOf(Node* node) const {
        if (node == nullptr) return 0;
        int l = heightOf(node->left);
        int r = heightOf(node->right);
        return 1 + (l > r ? l : r);
    }

    void destroy(Node* node) {
        if (node == nullptr) return;
        destroy(node->left);
        destroy(node->right);
        delete node;
    }

public:
    BST() : root(nullptr), count(0) {}
    ~BST() { destroy(root); }

    // a copy would share the same nodes and delete them twice, so copying is blocked
    BST(const BST&) = delete;
    BST& operator=(const BST&) = delete;

    void insert(const K& key, const V& value) {
        root = insertNode(root, key, value);
    }

    // returns a pointer to the value, or nullptr if the key is not found
    V* find(const K& key) {
        Node* node = findNode(root, key);
        return node ? &node->value : nullptr;
    }

    bool contains(const K& key) const {
        return findNode(root, key) != nullptr;
    }

    // returns true if something was removed
    bool remove(const K& key) {
        bool removed = false;
        root = removeNode(root, key, removed);
        if (removed) count--;
        return removed;
    }

    // visit every item in sorted key order
    void inOrder(const std::function<void(const K&, V&)>& visit) {
        inOrderWalk(root, visit);
    }

    // visit every item with low <= key <= high, in sorted order
    void rangeQuery(const K& low, const K& high,
        const std::function<void(const K&, V&)>& visit) {
        rangeWalk(root, low, high, visit);
    }

    int height() const { return heightOf(root); }
    bool isEmpty() const { return root == nullptr; }
    int size() const { return count; }
};