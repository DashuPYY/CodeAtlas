#pragma once

#include "storage/GraphDao.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace codelabe::storage {

class VaultManager {
public:
    explicit VaultManager(std::filesystem::path vaultRoot);

    static std::vector<std::string> extractCodeAnchors(std::string_view markdownBody);
    static std::string extractTitle(std::string_view markdownBody, const std::filesystem::path& fallbackPath);

    std::size_t scanAndSyncProject(int64_t projectId, const std::string& currentCommitOid, GraphDao& dao);
    std::string readNoteMarkdown(const std::string& mdRelPath) const;
    void writeNoteMarkdown(const std::string& mdRelPath, const std::string& content) const;

    const std::filesystem::path& root() const noexcept { return vaultRoot_; }

private:
    std::filesystem::path vaultRoot_;
};

} // namespace codelabe::storage
