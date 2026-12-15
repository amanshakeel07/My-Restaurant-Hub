#pragma once
#include "FileHandler.h"

// Repository is the storage boundary used by the console menus and business services.
class Repository {
public:
    virtual ~Repository() {}
    virtual bool loadMenu(MenuManager&, int&) = 0;
    virtual bool loadUsers(AuthManager&, int&, bool* = nullptr) = 0;
    virtual bool loadOrders(OrderManager&, int&) = 0;
    virtual bool loadWaitlist(WaitlistManager&, int&) = 0;
    virtual bool loadTransactions(PaymentManager&, int&) = 0;
    virtual bool loadReservations(ReservationManager&, int&) = 0;
    virtual bool loadComplaints(FeedbackManager&, int&) = 0;
    virtual bool loadReviews(FeedbackManager&, int&) = 0;

    virtual bool saveMenu(MenuManager&) = 0;
    virtual bool saveUsers(AuthManager&) = 0;
    virtual bool saveOrders(OrderManager&) = 0;
    virtual bool saveWaitlist(WaitlistManager&) = 0;
    virtual bool saveReservations(ReservationManager&) = 0;
    virtual bool saveComplaints(FeedbackManager&) = 0;
    virtual bool saveReviews(FeedbackManager&) = 0;
    virtual bool saveSettlement(PaymentManager&, OrderManager&) = 0;
};

// Compatibility backend retained for one-time import and recovery of older installations.
class FileRepository : public Repository {
public:
    bool loadMenu(MenuManager& m, int& n) override { return FileHandler::loadMenu(m,n); }
    bool loadUsers(AuthManager& a, int& n, bool* p=nullptr) override { return FileHandler::loadUsers(a,n,p); }
    bool loadOrders(OrderManager& o, int& n) override { return FileHandler::loadOrders(o,n); }
    bool loadWaitlist(WaitlistManager& w, int& n) override { return FileHandler::loadWaitlist(w,n); }
    bool loadTransactions(PaymentManager& p, int& n) override { return FileHandler::loadTransactions(p,n); }
    bool loadReservations(ReservationManager& r, int& n) override { return FileHandler::loadReservations(r,n); }
    bool loadComplaints(FeedbackManager& f, int& n) override { return FileHandler::loadComplaints(f,n); }
    bool loadReviews(FeedbackManager& f, int& n) override { return FileHandler::loadReviews(f,n); }

    bool saveMenu(MenuManager& m) override { return FileHandler::saveMenu(m); }
    bool saveUsers(AuthManager& a) override { return FileHandler::saveUsers(a); }
    bool saveOrders(OrderManager& o) override { return FileHandler::saveOrders(o); }
    bool saveWaitlist(WaitlistManager& w) override { return FileHandler::saveWaitlist(w); }
    bool saveReservations(ReservationManager& r) override { return FileHandler::saveReservations(r); }
    bool saveComplaints(FeedbackManager& f) override { return FileHandler::saveComplaints(f); }
    bool saveReviews(FeedbackManager& f) override { return FileHandler::saveReviews(f); }
    bool saveSettlement(PaymentManager& p, OrderManager& o) override { return FileHandler::saveSettlement(p,o); }
};
