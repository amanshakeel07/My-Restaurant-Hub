#pragma once
#include <fstream>
#include <mutex>
#include <string>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <filesystem>

enum class LogLevel { DEBUG, INFO, WARNING, ERROR };

class Logger {
private:
    inline static std::mutex mutex_;
    inline static std::string path_ = "logs/restaurant.log";
    inline static std::size_t maxBytes_ = 2 * 1024 * 1024;

    static const char* label(LogLevel level) {
        switch (level) {
        case LogLevel::DEBUG: return "DEBUG";
        case LogLevel::INFO: return "INFO";
        case LogLevel::WARNING: return "WARNING";
        case LogLevel::ERROR: return "ERROR";
        }
        return "UNKNOWN";
    }
    static std::string timestamp() {
        const auto now = std::chrono::system_clock::now();
        const std::time_t t = std::chrono::system_clock::to_time_t(now);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        std::ostringstream out;
        out << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
        return out.str();
    }
    static void rotateIfNeeded() {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!fs::exists(path_, ec) || fs::file_size(path_, ec) < maxBytes_) return;
        fs::path old(path_);
        fs::path rotated = old;
        rotated += ".1";
        fs::remove(rotated, ec);
        ec.clear();
        fs::rename(old, rotated, ec);
    }
public:
    static void configure(const std::string& filePath, std::size_t maxBytes = 2 * 1024 * 1024) {
        std::lock_guard<std::mutex> lock(mutex_);
        path_ = filePath.empty() ? "logs/restaurant.log" : filePath;
        maxBytes_ = maxBytes < 1024 ? 1024 : maxBytes;
    }
    static void write(LogLevel level, const std::string& message) {
        std::lock_guard<std::mutex> lock(mutex_);
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::create_directories(fs::path(path_).parent_path(), ec);
        rotateIfNeeded();
        std::ofstream out(path_, std::ios::app);
        if (!out) return; // logging must never crash the business operation
        out << timestamp() << " [" << label(level) << "] " << message << '\n';
    }
    static void debug(const std::string& s) { write(LogLevel::DEBUG, s); }
    static void info(const std::string& s) { write(LogLevel::INFO, s); }
    static void warning(const std::string& s) { write(LogLevel::WARNING, s); }
    static void error(const std::string& s) { write(LogLevel::ERROR, s); }
};
