#pragma once
#include <iostream>
#include <vector>
#include <string>
#include <chrono>
#include "../DataStructures/HashMap.h"
#include "../Models/User.h"
#include "Permissions.h"

enum class RegisterResult { OK, DUPLICATE_USERNAME, EMPTY_FIELDS, INVALID_CHARS };
// what happened to a login attempt (AuthManager is the only place that counts failures and locks accounts)
enum class LoginResult { OK, BAD_CREDENTIALS, INACTIVE, LOCKED_OUT };
enum class PasswordChangeResult { OK, NOT_FOUND, WRONG_CURRENT, INVALID_NEW };

class AuthManager {
public:
    static constexpr int MAX_FAILED_ATTEMPTS = 3;
    static constexpr int LOCKOUT_SECONDS = 5;

private:
    struct AccountState {
        User user;
        bool active = true;
        int failedAttempts = 0;
        std::chrono::steady_clock::time_point lockoutUntil{};
    };

    HashMap<std::string, AccountState> accounts;

    // '|' separates fields in the accounts file; line breaks would split a record
    static bool hasForbiddenChar(const std::string& text) {
        return text.find_first_of("|\n\r") != std::string::npos;
    }

    static bool isValidCredential(const std::string& value) {
        return !value.empty() && !hasForbiddenChar(value);
    }

public:
    AuthManager() {}

    AuthManager(const AuthManager&) = delete;
    AuthManager& operator=(const AuthManager&) = delete;

    // Create default starter accounts
    void addStarterAccounts() {
        addUser("admin", "admin123", Role::ADMIN);
        addUser("waiter", "waiter123", Role::WAITER);
        addUser("chef", "chef123", Role::CHEF);
        addUser("cashier", "cashier123", Role::CASHIER);
        addUser("customer", "customer123", Role::CUSTOMER);
    }

    // Add a new user with any role (typically used by Admin)
    bool addUser(const std::string& username,
        const std::string& password,
        Role role) {
        if (!isValidCredential(username) || !isValidCredential(password))
            return false;

        if (accounts.contains(username))
            return false;

        AccountState entry;
        entry.user = User(username, password, role);
        entry.active = true;
        entry.failedAttempts = 0;
        accounts.insert(username, entry);
        return true;
    }

    // admin-only version: the role check lives here, not in the menu
    bool addUser(const Actor& who, const std::string& username, const std::string& password, Role role) {
        return allowed(who, Permission::MANAGE_ACCOUNTS) && addUser(username, password, role);
    }

    // restore an account whose password is already hashed (loading the accounts file)
    bool addUserWithHash(const std::string& username, const std::string& storedHash, Role role) {
        if (!isValidCredential(username) || !PasswordHasher::looksHashed(storedHash) || hasForbiddenChar(storedHash)) return false;
        if (accounts.contains(username)) return false;
        AccountState entry;
        entry.user = User::fromHash(username, storedHash, role);
        accounts.insert(username, entry);
        return true;
    }

    // Self-registration flow for new customers (enforces Role::CUSTOMER)
    RegisterResult registerCustomer(const std::string& username,
        const std::string& password) {
        if (username.empty() || password.empty())
            return RegisterResult::EMPTY_FIELDS;

        if (hasForbiddenChar(username) || hasForbiddenChar(password))
            return RegisterResult::INVALID_CHARS;

        if (accounts.contains(username))
            return RegisterResult::DUPLICATE_USERNAME;

        AccountState entry;
        entry.user = User(username, password, Role::CUSTOMER);
        entry.active = true;
        entry.failedAttempts = 0;
        accounts.insert(username, entry);
        return RegisterResult::OK;
    }

    // Check remaining lockout seconds for a username (0 if not locked out)
    int remainingLockoutSeconds(const std::string& username) {
        AccountState* entry = accounts.find(username);
        if (entry == nullptr) return 0;

        auto now = std::chrono::steady_clock::now();
        if (entry->lockoutUntil <= now) return 0;

        auto rem = std::chrono::duration_cast<std::chrono::seconds>(entry->lockoutUntil - now).count();
        return static_cast<int>(rem) + 1;
    }

    bool isLockedOut(const std::string& username) {
        return remainingLockoutSeconds(username) > 0;
    }

    // Same as login but says why it failed. Failed attempts are counted per account; after
    // MAX_FAILED_ATTEMPTS the account is locked for LOCKOUT_SECONDS. Nothing here sleeps or blocks:
    // the caller shows remainingLockoutSeconds(username) and lets the person do something else.
    LoginResult authenticate(const std::string& username, const std::string& password, User& loggedIn) {
        AccountState* entry = accounts.find(username);
        if (entry == nullptr) return LoginResult::BAD_CREDENTIALS;
        if (!entry->active) return LoginResult::INACTIVE;
        if (isLockedOut(username)) return LoginResult::LOCKED_OUT;
        return login(username, password, loggedIn) ? LoginResult::OK : LoginResult::BAD_CREDENTIALS;
    }

    // Authenticate user; returns false if unknown, inactive, locked out, or wrong password
    bool login(const std::string& username,
        const std::string& password,
        User& loggedIn) {
        AccountState* entry = accounts.find(username);
        if (entry == nullptr || !entry->active)
            return false;

        if (isLockedOut(username))
            return false;

        if (!entry->user.checkPassword(password)) {
            entry->failedAttempts++;
            if (entry->failedAttempts >= MAX_FAILED_ATTEMPTS) {
                entry->lockoutUntil = std::chrono::steady_clock::now() + std::chrono::seconds(LOCKOUT_SECONDS);
                entry->failedAttempts = 0;
            }
            return false;
        }

        entry->failedAttempts = 0;
        entry->lockoutUntil = std::chrono::steady_clock::time_point{};
        loggedIn = entry->user;
        return true;
    }

    // Admin/staff password reset
    bool resetPassword(const std::string& username, const std::string& newPassword) {
        if (!isValidCredential(newPassword)) return false;
        AccountState* entry = accounts.find(username);
        if (entry == nullptr) return false;
        Role existingRole = entry->user.getRole();
        entry->user = User(username, newPassword, existingRole);
        entry->failedAttempts = 0;
        entry->lockoutUntil = std::chrono::steady_clock::time_point{};
        return true;
    }

    // User-initiated password change requiring current password verification
    PasswordChangeResult changePassword(const std::string& username,
        const std::string& currentPassword,
        const std::string& newPassword) {
        AccountState* entry = accounts.find(username);
        if (entry == nullptr) return PasswordChangeResult::NOT_FOUND;
        if (!entry->user.checkPassword(currentPassword)) return PasswordChangeResult::WRONG_CURRENT;
        if (!isValidCredential(newPassword)) return PasswordChangeResult::INVALID_NEW;

        Role existingRole = entry->user.getRole();
        entry->user = User(username, newPassword, existingRole);
        return PasswordChangeResult::OK;
    }

    // Enable or disable an account without deleting its record
    bool setUserActive(const std::string& username, bool active) {
        AccountState* entry = accounts.find(username);
        if (entry == nullptr) return false;
        entry->active = active;
        if (!active) {
            entry->failedAttempts = 0;
            entry->lockoutUntil = std::chrono::steady_clock::time_point{};
        }
        return true;
    }

    bool isUserActive(const std::string& username) {
        AccountState* entry = accounts.find(username);
        return entry != nullptr && entry->active;
    }

    bool removeUser(const std::string& username) {
        if (username.empty() || !accounts.contains(username)) return false;
        return accounts.remove(username);
    }

    bool userExists(const std::string& username) {
        return !username.empty() && accounts.contains(username);
    }

    // Return total registered users
    int userCount() const {
        return accounts.size();
    }

    // Return all registered users
    std::vector<User> allUsers() {
        std::vector<User> result;
        accounts.forEach([&](const std::string&, AccountState& entry) {
            result.push_back(entry.user);
            });
        return result;
    }
};