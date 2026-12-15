#pragma once
#include <string>
#include "../Utils/PasswordHasher.h"

enum class Role { ADMIN, WAITER, CHEF, CASHIER, CUSTOMER };

inline std::string roleToString(Role r) {
    switch (r) {
    case Role::ADMIN:   return "Admin";
    case Role::WAITER:  return "Waiter";
    case Role::CHEF:    return "Chef";
    case Role::CASHIER: return "Cashier";
    case Role::CUSTOMER: return "Customer";
    }
    return "Unknown";
}

// A user account. Only a salted PBKDF2 hash of the password is kept, never the password itself.
class User {
private:
    std::string username;
    std::string passwordHash;   // "pbkdf2$iterations$salt$hash"
    Role role;

public:
    User() : role(Role::WAITER) {}

    // hashes the plain password with a fresh random salt
    User(const std::string& name, const std::string& plainPassword, Role userRole)
        : username(name), passwordHash(PasswordHasher::hash(plainPassword)), role(userRole) {
    }

    // rebuild an account from a stored hash (used when loading the accounts file)
    static User fromHash(const std::string& name, const std::string& storedHash, Role userRole) {
        User u;
        u.username = name;
        u.passwordHash = storedHash;
        u.role = userRole;
        return u;
    }

    const std::string& getUsername() const { return username; }
    const std::string& getPasswordHash() const { return passwordHash; }
    Role getRole() const { return role; }
    bool checkPassword(const std::string& attempt) const { return PasswordHasher::verify(attempt, passwordHash); }
};

// Who is asking? Managers receive an Actor and decide for themselves whether the role may do it
// and (for customers) whether the thing belongs to them, so a GUI or API cannot skip the checks.
struct Actor {
    std::string username;
    Role role;
    Actor() : role(Role::CUSTOMER) {}
    Actor(const std::string& name, Role r) : username(name), role(r) {}
    explicit Actor(const User& user) : username(user.getUsername()), role(user.getRole()) {}
};
