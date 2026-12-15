#pragma once
#include <iostream>
#include <string>
#include <sstream>
#include <iomanip>

// dates are kept as whole numbers in the form YYYYMMDD (for example 20261205), so they sort correctly

struct Reservation {
    int id;
    std::string customer;   // username
    int table;
    int partySize;
    int date;               // YYYYMMDD
    int hour;               // start hour, 24-hour clock

    Reservation() : id(0), table(0), partySize(0), date(0), hour(0) {}
    Reservation(int reservationId, const std::string& who, int tableNumber, int party, int day, int startHour)
        : id(reservationId), customer(who), table(tableNumber), partySize(party), date(day), hour(startHour) {
    }
};

inline bool isLeapYear(int year) {
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

inline int daysInMonth(int year, int month) {
    static const int days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month == 2 && isLeapYear(year)) return 29;
    return days[month - 1];
}

// is this YYYYMMDD number a real calendar date (years 2000 to 2100)?
inline bool isValidDate(int date) {
    int year = date / 10000, month = (date / 100) % 100, day = date % 100;
    if (year < 2000 || year > 2100 || month < 1 || month > 12) return false;
    return day >= 1 && day <= daysInMonth(year, month);
}

// reads "YYYY-MM-DD"; returns false if the text is not a real date
inline bool parseDate(const std::string& text, int& date) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') return false;
    for (std::size_t i = 0; i < text.size(); i++) {
        if (i == 4 || i == 7) continue;
        if (text[i] < '0' || text[i] > '9') return false;
    }
    int year = (text[0] - '0') * 1000 + (text[1] - '0') * 100 + (text[2] - '0') * 10 + (text[3] - '0');
    int month = (text[5] - '0') * 10 + (text[6] - '0');
    int day = (text[8] - '0') * 10 + (text[9] - '0');
    int value = year * 10000 + month * 100 + day;
    if (!isValidDate(value)) return false;
    date = value;
    return true;
}

inline std::string formatDate(int date) {
    std::ostringstream out;
    out << std::setfill('0') << std::setw(4) << date / 10000 << '-'
        << std::setw(2) << (date / 100) % 100 << '-' << std::setw(2) << date % 100;
    return out.str();
}

inline std::string formatHour(int hour) {
    std::ostringstream out;
    out << std::setfill('0') << std::setw(2) << hour << ":00";
    return out.str();
}

inline std::ostream& operator<<(std::ostream& os, const Reservation& r) {
    os << "Booking #" << r.id << ": table " << r.table << " for " << r.partySize
        << " on " << formatDate(r.date) << " at " << formatHour(r.hour);
    return os;
}
