#pragma once
#include <filesystem>
#include <string>
#include <vector>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <system_error>

struct BackupResult {
    bool success = false;
    std::string path;
    std::string message;
};

class BackupManager {
private:
    static std::string makeTimestamp() {
        const std::time_t now = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        std::ostringstream out;
        out << std::put_time(&tm, "%Y%m%d_%H%M%S");
        return out.str();
    }
public:
    // Copies the SQLite database plus WAL/SHM companions, or a legacy data directory.
    // For SQLite, call this after closing the database for a consistent portable snapshot.
    static BackupResult createBackup(const std::string& sourcePath = "data",
                                     const std::string& backupRoot = "backups") {
        namespace fs = std::filesystem;
        BackupResult result;
        std::error_code ec;
        const fs::path source(sourcePath);
        if (!fs::exists(source, ec)) {
            result.message = "Backup source does not exist: " + sourcePath;
            return result;
        }
        fs::create_directories(backupRoot, ec);
        if (ec) { result.message = "Cannot create backup directory: " + ec.message(); return result; }
        fs::path target = fs::path(backupRoot) / ("backup_" + makeTimestamp());
        // Avoid accidental overwrite when two backups are requested in the same second.
        for (int suffix = 1; fs::exists(target, ec); ++suffix)
            target = fs::path(backupRoot) / ("backup_" + makeTimestamp() + "_" + std::to_string(suffix));
        if (fs::is_directory(source, ec)) {
            fs::copy(source, target, fs::copy_options::recursive, ec);
        } else {
            fs::create_directories(target, ec);
            if (!ec) {
                fs::copy_file(source, target / source.filename(), fs::copy_options::overwrite_existing, ec);
                for (const char* companion : { "-wal", "-shm" }) {
                    fs::path sidecar = source.string() + companion;
                    if (fs::exists(sidecar, ec)) {
                        ec.clear();
                        fs::copy_file(sidecar, target / sidecar.filename(), fs::copy_options::overwrite_existing, ec);
                        if (ec) break;
                    }
                }
            }
        }
        if (ec) { result.message = "Backup failed: " + ec.message(); return result; }
        result.success = true;
        result.path = target.string();
        result.message = "Backup created successfully.";
        return result;
    }

    // Restore is intentionally non-destructive: target must not already exist.
    // The caller should stop the application before restoring live data.
    static BackupResult restoreBackup(const std::string& backupPath, const std::string& targetPath) {
        namespace fs = std::filesystem;
        BackupResult result;
        std::error_code ec;
        fs::path source(backupPath), target(targetPath);
        if (!fs::exists(source, ec)) { result.message = "Backup does not exist."; return result; }
        if (fs::exists(target, ec)) { result.message = "Restore target already exists; move it aside first."; return result; }
        if (fs::is_directory(source, ec))
            fs::copy(source, target, fs::copy_options::recursive, ec);
        else {
            fs::create_directories(target.parent_path(), ec);
            if (!ec) fs::copy_file(source, target, fs::copy_options::none, ec);
        }
        if (ec) { result.message = "Restore failed: " + ec.message(); return result; }
        result.success = true;
        result.path = target.string();
        result.message = "Backup restored. Restart the application before using the restored data.";
        return result;
    }
};
