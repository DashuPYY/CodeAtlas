#include "storage/Database.h"

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <spdlog/spdlog.h>
#include <sstream>
#include <vector>

namespace codelabe::storage {

Database::Database(std::filesystem::path dbPath)
    : dbPath_(std::move(dbPath)) {
    if (dbPath_.has_parent_path()) {
        std::filesystem::create_directories(dbPath_.parent_path());
    }
    db_ = std::make_unique<SQLite::Database>(
        dbPath_.string(),
        SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE
    );
    applyPragmas();
}

void Database::applyPragmas() {
    db_->exec("PRAGMA journal_mode = WAL;");
    db_->exec("PRAGMA synchronous  = NORMAL;");
    db_->exec("PRAGMA foreign_keys = ON;");
    db_->exec("PRAGMA temp_store   = MEMORY;");
    db_->exec("PRAGMA busy_timeout = 5000;");
}

void Database::initializeSchema(const std::string& schemaSql) {
    std::lock_guard<std::mutex> lock(mutex_);
    db_->exec(schemaSql);
    spdlog::info("SQLite schema initialized at {}", dbPath_.string());
}

void Database::rotateDailyBackups(const std::filesystem::path& backupDir, std::size_t maxCopies) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!std::filesystem::exists(dbPath_)) return;

    std::filesystem::create_directories(backupDir);

    const auto now = std::chrono::system_clock::now();
    const std::time_t nowTime = std::chrono::system_clock::to_time_t(now);
    std::tm tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &nowTime);
#else
    localtime_r(&nowTime, &tmBuf);
#endif
    std::ostringstream dateStream;
    dateStream << std::put_time(&tmBuf, "%Y-%m-%d");

    const auto targetBackup = backupDir / ("codelabe_" + dateStream.str() + ".sqlite3");
    if (!std::filesystem::exists(targetBackup)) {
        try {
            SQLite::Database dest(targetBackup.string(), SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
            SQLite::Backup backup(dest, *db_);
            backup.executeStep();
            spdlog::info("Created daily SQLite backup: {}", targetBackup.string());
        } catch (const std::exception& ex) {
            spdlog::warn("Failed to create daily backup: {}", ex.what());
        }
    }

    std::vector<std::filesystem::path> backups;
    for (const auto& entry : std::filesystem::directory_iterator(backupDir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".sqlite3") {
            backups.push_back(entry.path());
        }
    }
    std::sort(backups.begin(), backups.end());
    while (backups.size() > maxCopies) {
        std::error_code ec;
        std::filesystem::remove(backups.front(), ec);
        backups.erase(backups.begin());
    }
}

SQLite::Database& Database::raw() { return *db_; }
std::mutex& Database::mutex() { return mutex_; }
const std::filesystem::path& Database::path() const noexcept { return dbPath_; }

} // namespace codelabe::storage
