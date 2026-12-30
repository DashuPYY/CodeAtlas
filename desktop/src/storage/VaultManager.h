#pragma once

#include "storage/GraphDao.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace codelabe::storage {

struct ExtractedDocBindings {
    std::vector<std::string> codeAnchors;  // explicit code://ns::Class::fn
    std::vector<std::string> boundFiles;   // YAML frontmatter files + markdown relative file paths
    std::vector<std::string> boundSymbols; // YAML frontmatter symbols + backtick symbol identifiers
};

class VaultManager {
public:
    explicit VaultManager(std::filesystem::path vaultRoot);

    void setRoot(std::filesystem::path vaultRoot);

    static std::optional<std::string> normalizeNoteRelPath(std::string_view rawPath);
    static std::vector<std::string> extractCodeAnchors(std::string_view markdownBody);
    static ExtractedDocBindings extractBindings(std::string_view markdownBody);
    static std::string extractTitle(std::string_view markdownBody, const std::filesystem::path& fallbackPath);

    std::optional<std::filesystem::path> resolveSafeNotePath(const std::string& mdRelPath) const;
    bool noteExists(const std::string& mdRelPath) const;

    std::size_t scanAndSyncProject(int64_t projectId, const std::string& currentCommitOid, GraphDao& dao);
    std::string readNoteMarkdown(const std::string& mdRelPath) const;
    void writeNoteMarkdown(const std::string& mdRelPath, const std::string& content) const;

    const std::filesystem::path& root() const noexcept { return vaultRoot_; }

private:
    std::filesystem::path vaultRoot_;
};

} // namespace codelabe::storage
