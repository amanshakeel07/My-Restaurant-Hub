// Unit tests for every hand-written data structure in DataStructures/.
// Build and run from the project folder:
//   g++ -std=c++17 -I. Tests/datastructure_tests.cpp -o datastructure_tests && ./datastructure_tests
#include <string>
#include <vector>
#include <chrono>
#include <cmath>
#include <map>
#include <random>
#include <stdexcept>
#include <type_traits>
#include "../DataStructures/Stack.h"
#include "../DataStructures/Queue.h"
#include "../DataStructures/DoublyLinkedList.h"
#include "../DataStructures/CircularLinkedList.h"
#include "../DataStructures/BST.h"
#include "../DataStructures/AVLTree.h"
#include "../DataStructures/HashMap.h"
#include "TestFramework.h"

// every structure owns raw pointers, so none may be copied
static_assert(!std::is_copy_constructible<Stack<int>>::value, "Stack");
static_assert(!std::is_copy_constructible<Queue<int>>::value, "Queue");
static_assert(!std::is_copy_constructible<DoublyLinkedList<int>>::value, "DoublyLinkedList");
static_assert(!std::is_copy_constructible<CircularLinkedList<int>>::value, "CircularLinkedList");
static_assert(!std::is_copy_constructible<BST<int, int>>::value, "BST");
static_assert(!std::is_copy_constructible<AVLTree<int, int>>::value, "AVLTree");
static_assert(!std::is_copy_constructible<HashMap<int, int>>::value, "HashMap");
static_assert(!std::is_copy_assignable<BST<int, int>>::value, "BST");
static_assert(!std::is_copy_assignable<AVLTree<int, int>>::value, "AVLTree");
static_assert(!std::is_copy_assignable<HashMap<int, int>>::value, "HashMap");

template <typename F>
static bool throws(F f) {
    try { f(); }
    catch (const std::exception&) { return true; }
    return false;
}

static void testStack() {
    std::cout << "Stack\n";
    Stack<int> s;
    CHECK(s.isEmpty() && s.size() == 0);
    CHECK(throws([&] { s.pop(); }) && throws([&] { s.peek(); }));
    s.push(1); s.push(2); s.push(3);
    CHECK(s.size() == 3 && s.peek() == 3);
    s.peek() = 30;                               // peek gives a reference we can change
    CHECK(s.pop() == 30 && s.pop() == 2 && s.size() == 1);
    s.push(9);
    CHECK(s.pop() == 9 && s.pop() == 1 && s.isEmpty());
    for (int i = 0; i < 10000; i++) s.push(i);   // freed by the destructor (checked with a leak checker)
    CHECK(s.size() == 10000 && s.peek() == 9999);
}

static void testQueue() {
    std::cout << "Queue\n";
    Queue<std::string> q;
    CHECK(q.isEmpty() && throws([&] { q.dequeue(); }) && throws([&] { q.peek(); }));
    q.enqueue("a"); q.enqueue("b"); q.enqueue("c");
    CHECK(q.size() == 3 && q.peek() == "a");
    CHECK(q.dequeue() == "a" && q.dequeue() == "b" && q.size() == 1);
    q.enqueue("d");                               // the rear pointer still works after removals
    CHECK(q.dequeue() == "c" && q.dequeue() == "d" && q.isEmpty());
    q.enqueue("e");                               // and after becoming empty
    CHECK(q.peek() == "e" && q.size() == 1);
    for (int i = 0; i < 5000; i++) q.enqueue("x");
    CHECK(q.size() == 5001);
}

static void testDoublyLinkedList() {
    std::cout << "DoublyLinkedList\n";
    DoublyLinkedList<int> l;
    CHECK(l.isEmpty() && l.size() == 0);
    CHECK(throws([&] { l.popFront(); }) && throws([&] { l.popBack(); }) && throws([&] { l.at(0); }) && throws([&] { l.removeAt(0); }));
    l.pushBack(2); l.pushBack(3); l.pushFront(1);
    CHECK(l.size() == 3 && l.at(0) == 1 && l.at(1) == 2 && l.at(2) == 3);
    CHECK(throws([&] { l.at(3); }) && throws([&] { l.at(-1); }));
    l.at(1) = 20;
    CHECK(l.at(1) == 20);

    std::vector<int> seen;
    l.forEach([&](int& v) { seen.push_back(v); });
    CHECK(seen == std::vector<int>({ 1, 20, 3 }));

    CHECK(l.removeAt(1) == 20 && l.size() == 2);                     // middle
    l.pushBack(4); l.pushBack(5);
    CHECK(l.removeAt(0) == 1 && l.removeAt(l.size() - 1) == 5);      // both ends
    CHECK(l.popFront() == 3 && l.popBack() == 4 && l.isEmpty());
    l.pushBack(7);
    CHECK(l.popBack() == 7 && l.isEmpty());                          // head and tail reset together

    // findIf / removeFirstIf: single pass, early exit, all positions
    for (int i = 1; i <= 6; i++) l.pushBack(i);
    int visits = 0;
    int* hit = l.findIf([&](const int& v) { visits++; return v == 3; });
    CHECK(hit != nullptr && *hit == 3 && visits == 3);               // stopped at the match
    *hit = 33;
    CHECK(l.at(2) == 33);
    CHECK(l.findIf([](const int& v) { return v == 99; }) == nullptr);
    int out = 0;
    CHECK(l.removeFirstIf([](const int& v) { return v == 1; }, out) && out == 1 && l.at(0) == 2);   // head
    CHECK(l.removeFirstIf([](const int& v) { return v == 6; }, out) && out == 6 && l.at(l.size() - 1) == 5);   // tail
    CHECK(l.removeFirstIf([](const int& v) { return v == 33; }, out) && out == 33 && l.size() == 3);  // middle
    CHECK(!l.removeFirstIf([](const int& v) { return v == 99; }, out) && l.size() == 3);
    CHECK(l.at(0) == 2 && l.at(1) == 4 && l.at(2) == 5);
    while (!l.isEmpty()) l.removeFirstIf([](const int&) { return true; }, out);
    CHECK(l.size() == 0 && l.isEmpty());
    l.pushBack(1);                                                   // still usable after being emptied
    CHECK(l.at(0) == 1);

    DoublyLinkedList<int> big;                                       // walking from the nearer end
    for (int i = 0; i < 1000; i++) big.pushBack(i);
    CHECK(big.at(1) == 1 && big.at(998) == 998 && big.at(500) == 500);
}

static void testCircularLinkedList() {
    std::cout << "CircularLinkedList\n";
    CircularLinkedList<int> c;
    CHECK(c.isEmpty() && throws([&] { c.removeFront(); }) && throws([&] { c.front(); }) && throws([&] { c.removeAt(0); }));
    c.rotate();                                                      // harmless on an empty list
    c.addBack(1); c.addBack(2); c.addBack(3);
    CHECK(c.size() == 3 && c.front() == 1);
    c.rotate();
    CHECK(c.front() == 2);
    c.rotate(); c.rotate();
    CHECK(c.front() == 1);                                           // a full turn brings it back
    CHECK(c.removeAt(2) == 3 && c.size() == 2);                      // the last node
    c.addBack(4);                                                    // tail was updated correctly
    CHECK(c.removeAt(1) == 2 && c.removeFront() == 1 && c.removeFront() == 4 && c.isEmpty());
    c.addBack(9);
    c.rotate();
    CHECK(c.front() == 9 && c.size() == 1 && c.removeFront() == 9);  // a single node points to itself
    CHECK(throws([&] { c.removeAt(0); }));
    for (int i = 0; i < 4; i++) c.addBack(i);
    CHECK(throws([&] { c.removeAt(4); }) && throws([&] { c.removeAt(-1); }));
}

// the same checks for the plain and the self-balancing tree
template <typename Tree>
static void commonTreeChecks(const char* name) {
    std::cout << name << " (common behaviour)\n";
    Tree t;
    CHECK(t.isEmpty() && t.size() == 0 && t.height() == 0);
    CHECK(t.find(5) == nullptr && !t.contains(5) && !t.remove(5));
    int keys[] = { 50, 30, 70, 20, 40, 60, 80, 35, 45 };
    for (int k : keys) t.insert(k, k * 10);
    CHECK(t.size() == 9 && t.contains(35) && *t.find(60) == 600);
    t.insert(60, 1);                                                 // same key: value replaced, size unchanged
    CHECK(t.size() == 9 && *t.find(60) == 1);

    std::vector<int> order;
    t.inOrder([&](const int& k, int&) { order.push_back(k); });
    CHECK(order == std::vector<int>({ 20, 30, 35, 40, 45, 50, 60, 70, 80 }));

    std::vector<int> range;
    t.rangeQuery(35, 60, [&](const int& k, int&) { range.push_back(k); });
    CHECK(range == std::vector<int>({ 35, 40, 45, 50, 60 }));
    range.clear();
    t.rangeQuery(81, 100, [&](const int& k, int&) { range.push_back(k); });
    CHECK(range.empty());
    range.clear();
    t.rangeQuery(20, 20, [&](const int& k, int&) { range.push_back(k); });
    CHECK(range == std::vector<int>({ 20 }));                        // both ends are included

    CHECK(t.remove(20));                                             // a leaf
    CHECK(t.remove(30));                                             // one or two children
    CHECK(t.remove(50));                                             // the root, with two children
    CHECK(!t.remove(50) && t.size() == 6);
    order.clear();
    t.inOrder([&](const int& k, int&) { order.push_back(k); });
    CHECK(order == std::vector<int>({ 35, 40, 45, 60, 70, 80 }));
    for (int k : order) CHECK(t.remove(k));
    CHECK(t.isEmpty() && t.height() == 0);
    t.insert(1, 1);                                                  // usable again after being emptied
    CHECK(t.size() == 1 && t.height() == 1);
}

static void testBST() {
    commonTreeChecks<BST<int, int>>("BST");
    std::cout << "BST (documented weakness)\n";
    BST<int, int> t;
    for (int i = 0; i < 1000; i++) t.insert(i, i);                   // sorted keys: the tree is a linked list
    CHECK(t.height() == 1000);
    BST<std::pair<double, int>, int> pairs;                          // keys that are pairs work too
    pairs.insert(std::make_pair(2.5, 1), 1);
    pairs.insert(std::make_pair(2.5, 2), 2);
    CHECK(pairs.size() == 2);
}

static void testAVLTree() {
    commonTreeChecks<AVLTree<int, int>>("AVLTree");
    std::cout << "AVLTree (balance)\n";
    const int n = 100000;
    AVLTree<int, int> asc, desc;
    for (int i = 0; i < n; i++) { asc.insert(i, i); desc.insert(n - i, i); }
    const int limit = static_cast<int>(1.45 * std::log2(n + 2));      // an AVL tree is at most ~1.44 log2(n) tall
    CHECK(asc.height() <= limit && desc.height() <= limit);
    CHECK(asc.isBalanced() && desc.isBalanced());
    CHECK(asc.size() == n && *asc.find(n - 1) == n - 1);

    // random inserts and removals keep every node balanced, and agree with std::map
    AVLTree<int, int> t;
    std::map<int, int> reference;
    std::mt19937 rng(12345);
    bool agree = true;
    for (int step = 0; step < 20000; step++) {
        int key = static_cast<int>(rng() % 500);
        if (rng() % 3 == 0) {
            bool a = t.remove(key), b = reference.erase(key) > 0;
            if (a != b) agree = false;
        }
        else {
            t.insert(key, step);
            reference[key] = step;
        }
        if (step % 1000 == 0 && !t.isBalanced()) agree = false;
    }
    CHECK(agree && t.isBalanced() && t.size() == static_cast<int>(reference.size()));
    std::vector<int> a, b;
    t.inOrder([&](const int& k, int& v) { a.push_back(k); a.push_back(v); });
    for (const auto& kv : reference) { b.push_back(kv.first); b.push_back(kv.second); }
    CHECK(a == b);

    // removing everything from a big tree in sorted order stays balanced all the way
    for (int i = 0; i < n; i += 2) asc.remove(i);
    CHECK(asc.isBalanced() && asc.size() == n / 2);
}

static void testHashMap() {
    std::cout << "HashMap\n";
    HashMap<int, std::string> m(2);
    CHECK(m.isEmpty() && m.size() == 0 && m.find(1) == nullptr && !m.contains(1) && !m.remove(1));
    m.insert(1, "one");
    m.insert(1, "uno");                                               // replacing does not change the size
    CHECK(m.size() == 1 && *m.find(1) == "uno");
    int startBuckets = m.bucketCount();
    for (int i = 2; i <= 1000; i++) m.insert(i, std::to_string(i));
    CHECK(m.size() == 1000 && m.bucketCount() > startBuckets);        // it grew
    bool allFound = true;
    for (int i = 2; i <= 1000; i++) {
        std::string* v = m.find(i);
        if (v == nullptr || *v != std::to_string(i)) allFound = false;   // nothing lost while re-hashing
    }
    CHECK(allFound && m.contains(500));
    for (int i = 1; i <= 1000; i += 2) CHECK(m.remove(i));
    CHECK(m.size() == 500 && !m.contains(1) && m.contains(2));
    int visited = 0;
    m.forEach([&](const int& k, std::string&) { if (k % 2 == 0) visited++; });
    CHECK(visited == 500);

    HashMap<std::string, int> names;                                  // string keys
    names.insert("admin", 1); names.insert("waiter", 2);
    CHECK(*names.find("waiter") == 2 && !names.contains("chef"));

    HashMap<int, int> tiny(0);                                        // a capacity of 0 is fixed up to 1
    tiny.insert(5, 5);
    CHECK(tiny.bucketCount() >= 1 && *tiny.find(5) == 5);

    // keys that all collide (same bucket) still cost only O(log n), because buckets are balanced trees
    HashMap<int, int> collide(1);
    for (int i = 0; i < 2000; i++) collide.insert(i * 1000003, i);
    CHECK(collide.size() == 2000 && *collide.find(1999 * 1000003) == 1999);
}

static void benchmarkSortedInserts() {
    std::cout << "benchmark: 5000 keys inserted in sorted order\n";
    using clock = std::chrono::steady_clock;
    const int n = 5000;                                               // modest, so the plain BST does not overflow the stack
    BST<int, int> plain;
    AVLTree<int, int> avl;
    auto t0 = clock::now();
    for (int i = 0; i < n; i++) plain.insert(i, i);
    auto t1 = clock::now();
    for (int i = 0; i < n; i++) avl.insert(i, i);
    auto t2 = clock::now();
    long long plainMs = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
    long long avlMs = std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count();
    std::cout << "  plain BST: height " << plain.height() << ", " << plainMs << " ms\n"
        << "  AVL tree:  height " << avl.height() << ", " << avlMs << " ms\n";
    CHECK(avl.height() < 20 && plain.height() == n);                  // the whole point of balancing
}

int main() {
    testStack();
    testQueue();
    testDoublyLinkedList();
    testCircularLinkedList();
    testBST();
    testAVLTree();
    testHashMap();
    benchmarkSortedInserts();
    return testSummary();
}
