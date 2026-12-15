#pragma once
#include <iostream>
#include <functional>
#include <cstddef>
#include "AVLTree.h"

// K = key type (needs < and std::hash, so int and string both work), V = value type
// Each bucket is a self-balancing tree, so a bad hash still costs only O(log n) per lookup.
template <typename K, typename V>
class HashMap {
private:
    AVLTree<K, V>** buckets;   // an array of pointers, each pointing to one BST
    int capacity;          // number of buckets
    int count;             // number of items stored in total

    int indexFor(const K& key, int cap) const {
        return static_cast<int>(std::hash<K>{}(key) % static_cast<std::size_t>(cap));
    }

    AVLTree<K, V>** createBuckets(int cap) {
        AVLTree<K, V>** arr = new AVLTree<K, V>* [cap];
        for (int i = 0; i < cap; i++) {
            arr[i] = new AVLTree<K, V>();
        }
        return arr;
    }

    // double the number of buckets and move every item to its new bucket
    void grow() {
        int newCap = capacity * 2;
        AVLTree<K, V>** newBuckets = createBuckets(newCap);

        for (int i = 0; i < capacity; i++) {
            buckets[i]->inOrder([&](const K& key, V& value) {
                newBuckets[indexFor(key, newCap)]->insert(key, value);
                });
            delete buckets[i];
        }
        delete[] buckets;

        buckets = newBuckets;
        capacity = newCap;
    }

public:
    HashMap(int initialCapacity = 8) : capacity(initialCapacity < 1 ? 1 : initialCapacity), count(0) {
        buckets = createBuckets(capacity);
    }

    ~HashMap() {
        for (int i = 0; i < capacity; i++) {
            delete buckets[i];
        }
        delete[] buckets;
    }

    // copying would make two maps share the same trees, so it is blocked
    HashMap(const HashMap&) = delete;
    HashMap& operator=(const HashMap&) = delete;

    void insert(const K& key, const V& value) {
        AVLTree<K, V>* bucket = buckets[indexFor(key, capacity)];
        int before = bucket->size();
        bucket->insert(key, value);
        if (bucket->size() > before) {          // a new key was added, not just updated
            count++;
            if (count * 4 > capacity * 3) {     // more than 75% full
                grow();
            }
        }
    }

    // returns a pointer to the value, or nullptr if the key is not found
    V* find(const K& key) {
        return buckets[indexFor(key, capacity)]->find(key);
    }

    bool contains(const K& key) const {
        return buckets[indexFor(key, capacity)]->contains(key);
    }

    // returns true if something was removed
    bool remove(const K& key) {
        bool removed = buckets[indexFor(key, capacity)]->remove(key);
        if (removed) count--;
        return removed;
    }

    // visit every item (the order is not sorted)
    void forEach(const std::function<void(const K&, V&)>& visit) {
        for (int i = 0; i < capacity; i++) {
            buckets[i]->inOrder(visit);
        }
    }

    bool isEmpty() const { return count == 0; }
    int size() const { return count; }
    int bucketCount() const { return capacity; }
};