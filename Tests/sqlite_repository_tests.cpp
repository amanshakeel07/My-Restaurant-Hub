#include <iostream>
#include <filesystem>
#include <cstdio>
#include "../Utils/SqliteRepository.h"

int main() {
    namespace fs = std::filesystem;
    const std::string path = "sqlite_repository_test.db";
    std::error_code ec;
    fs::remove(path, ec); fs::remove(path + "-wal", ec); fs::remove(path + "-shm", ec);

    {
        SqliteRepository repo(path);
        MenuManager menu;
        const int itemId = menu.addItem("Test meal", "Test", 100.0);
        AuthManager auth; auth.addUser("test_customer", "StrongPass1!", Role::CUSTOMER);
        OrderManager orders;
        Order cart(0, 1);
        cart.addItem(MenuItem(itemId, "Test meal", "Test", 100.0), 2);
        const int orderId = orders.placeOrder(1, "test_customer", cart);
        if (orderId < 1) return 1;
        if (!repo.saveMenu(menu) || !repo.saveUsers(auth) || !repo.saveOrders(orders)) return 2;

        WaitlistManager waitlist;
        if (!waitlist.addCustomer("Guest", 3) || !repo.saveWaitlist(waitlist)) return 3;

        ReservationManager reservations;
        Reservation booking(1, "test_customer", 1, 2, 20261220, 18);
        if (!reservations.loadReservation(booking) || !repo.saveReservations(reservations)) return 4;

        FeedbackManager feedback;
        Complaint complaint(1, "test_customer", 0, "Test complaint");
        Review review(1, "test_customer", 5, "Good");
        if (!feedback.loadComplaint(complaint) || !feedback.loadReview(review)) return 5;
        if (!repo.saveComplaints(feedback) || !repo.saveReviews(feedback)) return 6;

        // Simulate the complete checkout path and persist settlement transactionally.
        orders.startNextInKitchen();
        if (!orders.markReady(orderId)) return 7;
        auto ready = orders.findOrder(orderId);
        if (!ready) return 8;
        PaymentManager payments;
        Transaction receipt;
        if (!payments.pay(*ready, 220.0, receipt)) return 9;
        Order removed;
        if (!orders.removeOrder(orderId, removed)) return 10;
        if (!repo.saveSettlement(payments, orders)) return 11;
    }

    {
        SqliteRepository repo(path);
        MenuManager menu; AuthManager auth; OrderManager orders;
        WaitlistManager waitlist; PaymentManager payments;
        ReservationManager reservations; FeedbackManager feedback;
        int skipped=0;
        if (!repo.loadMenu(menu,skipped) || menu.size()!=1) return 12;
        if (!repo.loadUsers(auth,skipped) || auth.userCount()!=1) return 13;
        if (repo.loadOrders(orders,skipped) || orders.activeCount()!=0) return 14;
        if (!repo.loadWaitlist(waitlist,skipped) || waitlist.size()!=1) return 15;
        if (!repo.loadTransactions(payments,skipped) || payments.count()!=1 || payments.totalRevenue()!=220.0) return 16;
        if (!repo.loadReservations(reservations,skipped) || reservations.count()!=1) return 17;
        if (!repo.loadComplaints(feedback,skipped) || feedback.complaintCount()!=1) return 18;
        if (!repo.loadReviews(feedback,skipped) || feedback.reviewCount()!=1) return 19;
    }

    fs::remove(path, ec); fs::remove(path + "-wal", ec); fs::remove(path + "-shm", ec);
    std::cout << "SQLite repository round-trip and settlement checks passed.\n";
    return 0;
}
