#pragma once
#include <functional>

// Self-balancing binary search tree (AVL). Same interface as BST, but the height is
// guaranteed to stay O(log n) (at most about 1.44 * log2(n)), even for keys that arrive in sorted order.
// K = key type (must support <), V = value type
template <typename K, typename V>
class AVLTree {
private:
    struct Node {
        K key;
        V value;
        Node* left;
        Node* right;
        int height;     // height of the subtree rooted here (a leaf is 1)
        Node(const K& k, const V& v) : key(k), value(v), left(nullptr), right(nullptr), height(1) {}
    };

    Node* root;
    int count;

    static int h(const Node* n) { return n ? n->height : 0; }
    static void refresh(Node* n) { n->height = 1 + (h(n->left) > h(n->right) ? h(n->left) : h(n->right)); }
    static int balanceOf(const Node* n) { return n ? h(n->left) - h(n->right) : 0; }

    static Node* rotateRight(Node* y) {
        Node* x = y->left;
        y->left = x->right;
        x->right = y;
        refresh(y);
        refresh(x);
        return x;
    }

    static Node* rotateLeft(Node* x) {
        Node* y = x->right;
        x->right = y->left;
        y->left = x;
        refresh(x);
        refresh(y);
        return y;
    }

    // restore the AVL rule (child heights differ by at most 1) on the way back up
    static Node* rebalance(Node* n) {
        refresh(n);
        int b = balanceOf(n);
        if (b > 1) {
            if (balanceOf(n->left) < 0) n->left = rotateLeft(n->left);
            return rotateRight(n);
        }
        if (b < -1) {
            if (balanceOf(n->right) > 0) n->right = rotateRight(n->right);
            return rotateLeft(n);
        }
        return n;
    }

    Node* insertNode(Node* node, const K& key, const V& value) {
        if (node == nullptr) {
            count++;
            return new Node(key, value);
        }
        if (key < node->key) node->left = insertNode(node->left, key, value);
        else if (node->key < key) node->right = insertNode(node->right, key, value);
        else { node->value = value; return node; }      // same key: update the value
        return rebalance(node);
    }

    Node* findNode(Node* node, const K& key) const {
        while (node != nullptr) {
            if (key < node->key) node = node->left;
            else if (node->key < key) node = node->right;
            else return node;
        }
        return nullptr;
    }

    static Node* minNode(Node* node) {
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
            if (node->left == nullptr || node->right == nullptr) {
                Node* child = node->left ? node->left : node->right;
                delete node;
                return child;                            // may be nullptr; child is already balanced
            }
            Node* successor = minNode(node->right);
            K successorKey = successor->key;             // copy before the node is deleted
            node->key = successor->key;
            node->value = successor->value;
            bool ignore = false;
            node->right = removeNode(node->right, successorKey, ignore);
        }
        return rebalance(node);
    }

    void inOrderWalk(Node* node, const std::function<void(const K&, V&)>& visit) {
        if (node == nullptr) return;
        inOrderWalk(node->left, visit);
        visit(node->key, node->value);
        inOrderWalk(node->right, visit);
    }

    void rangeWalk(Node* node, const K& low, const K& high, const std::function<void(const K&, V&)>& visit) {
        if (node == nullptr) return;
        if (low < node->key) rangeWalk(node->left, low, high, visit);
        if (!(node->key < low) && !(high < node->key)) visit(node->key, node->value);
        if (node->key < high) rangeWalk(node->right, low, high, visit);
    }

    void destroy(Node* node) {
        if (node == nullptr) return;
        destroy(node->left);
        destroy(node->right);
        delete node;
    }

    // used by the self-check: is every node balanced and is every stored height correct?
    bool checkNode(const Node* node, int& height) const {
        if (node == nullptr) { height = 0; return true; }
        int lh = 0, rh = 0;
        if (!checkNode(node->left, lh) || !checkNode(node->right, rh)) return false;
        height = 1 + (lh > rh ? lh : rh);
        int diff = lh - rh;
        return height == node->height && diff >= -1 && diff <= 1;
    }

public:
    AVLTree() : root(nullptr), count(0) {}
    ~AVLTree() { destroy(root); }

    AVLTree(const AVLTree&) = delete;
    AVLTree& operator=(const AVLTree&) = delete;

    void insert(const K& key, const V& value) { root = insertNode(root, key, value); }

    // pointer to the value, or nullptr; valid only until the next insert/remove (nodes are stable, but do not keep it)
    V* find(const K& key) {
        Node* node = findNode(root, key);
        return node ? &node->value : nullptr;
    }

    bool contains(const K& key) const { return findNode(root, key) != nullptr; }

    bool remove(const K& key) {
        bool removed = false;
        root = removeNode(root, key, removed);
        if (removed) count--;
        return removed;
    }

    void inOrder(const std::function<void(const K&, V&)>& visit) { inOrderWalk(root, visit); }

    void rangeQuery(const K& low, const K& high, const std::function<void(const K&, V&)>& visit) {
        rangeWalk(root, low, high, visit);
    }

    int height() const { return h(root); }
    bool isEmpty() const { return root == nullptr; }
    int size() const { return count; }

    // true if the AVL rule holds everywhere (for tests)
    bool isBalanced() const { int ignore = 0; return checkNode(root, ignore); }
};
