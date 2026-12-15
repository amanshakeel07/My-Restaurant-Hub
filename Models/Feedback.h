#pragma once
#include <iostream>
#include <string>

struct Complaint {
    int id;
    std::string customer;     // username
    int orderId;              // the order it is about, or 0 for a general complaint
    std::string text;
    bool resolved;
    std::string resolution;   // what the restaurant answered

    Complaint() : id(0), orderId(0), resolved(false) {}
    Complaint(int complaintId, const std::string& who, int order, const std::string& message)
        : id(complaintId), customer(who), orderId(order), text(message), resolved(false) {
    }
};

struct Review {
    int id;
    std::string customer;     // username
    int rating;               // 1 to 5 stars
    std::string comment;

    Review() : id(0), rating(0) {}
    Review(int reviewId, const std::string& who, int stars, const std::string& words)
        : id(reviewId), customer(who), rating(stars), comment(words) {
    }
};

inline std::ostream& operator<<(std::ostream& os, const Complaint& c) {
    os << "Complaint #" << c.id << " from " << c.customer;
    if (c.orderId > 0) os << " (order #" << c.orderId << ")";
    os << " [" << (c.resolved ? "Resolved" : "Open") << "]: " << c.text;
    if (c.resolved && !c.resolution.empty()) os << "\n   Reply: " << c.resolution;
    return os;
}

inline std::ostream& operator<<(std::ostream& os, const Review& r) {
    os << "Review #" << r.id << " by " << r.customer << ": " << r.rating << "/5";
    if (!r.comment.empty()) os << " - " << r.comment;
    return os;
}
