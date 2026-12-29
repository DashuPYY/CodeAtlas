#pragma once

#include <SQLiteCpp/SQLiteCpp.h>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

namespace codelabe::storage {

class Database {
public:
    explicit Database(std::filesystem::path dbPath);
    ~Database() = default;

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    void initializeSchema(const std::string& schemaSql);
    void rotateDailyBackups(const std::filesystem::path& backupDir, std::size_t maxCopies = 7);

    SQLite::Database& raw();
    std::mutex& mutex();
    const std::filesystem::path& path() const noexcept;

private:
    void applyPragmas();

    std::filesystem::path dbPath_;
    std::unique_ptr<SQLite::Database> db_;
    std::mutex mutex_;
};

} // namespace codelabe::storage
