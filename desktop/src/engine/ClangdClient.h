#pragma once

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace codelabe::engine {

struct LspTypeHierarchyItem {
    std::string name;
    std::string detail;
    std::string uri;
    int line{0};
    int character{0};
    nlohmann::json rawItem;
};

struct LspTypeHierarchyResult {
    bool ok{false};
    std::optional<LspTypeHierarchyItem> target;
    std::vector<LspTypeHierarchyItem> supertypes;
    std::vector<LspTypeHierarchyItem> subtypes;
    std::string errorMessage;
};

/**
 * On-demand local clangd LSP JSON-RPC client (pure C++20, zero Qt dependency).
 * Spawns a local `clangd` subprocess lazily over OS stdio pipes when a user
 * drills into a C++ class/struct for exact inheritance chains and overrides.
 */
class ClangdClient {
public:
    explicit ClangdClient(std::string clangdExecutable = "clangd");
    ~ClangdClient();

    ClangdClient(const ClangdClient&) = delete;
    ClangdClient& operator=(const ClangdClient&) = delete;

    static std::string frameJsonRpc(const nlohmann::json& message);
    static std::optional<nlohmann::json> parseFramedJsonRpc(const std::string& buffer);
    static std::string pathToFileUri(const std::filesystem::path& absPath);
    static std::string fileUriToPath(const std::string& uri);

    nlohmann::json buildInitializeRequest(int requestId, const std::string& rootUri) const;
    nlohmann::json buildDidOpenNotification(
        const std::string& fileUri,
        const std::string& languageId,
        const std::string& text,
        int version = 1
    ) const;
    nlohmann::json buildTypeHierarchyRequest(
        int requestId,
        const std::string& fileUri,
        int line,
        int character
    ) const;
    nlohmann::json buildSupertypesRequest(int requestId, const nlohmann::json& hierarchyItem) const;
    nlohmann::json buildSubtypesRequest(int requestId, const nlohmann::json& hierarchyItem) const;

    bool start(
        const std::string& repoRootPath,
        const std::string& compileCommandsDir = {},
        int initTimeoutMs = 5000
    );
    void stop();
    bool isRunning() const noexcept;
    std::string lastError() const;

    LspTypeHierarchyResult queryTypeHierarchy(
        const std::string& absFilePath,
        int lineZeroBased,
        int character = 0,
        const std::string& symbolShortName = {},
        int timeoutMs = 4000
    );

    const std::string& executable() const noexcept { return executable_; }

private:
    struct ProcessHandles;

    bool spawnProcessLocked(const std::vector<std::string>& args, const std::string& workingDir);
    void terminateProcessLocked();
    bool writeAllLocked(const std::string& payload);
    int readChunkLocked(char* buf, std::size_t bufSize, int timeoutMs);
    bool sendMessageLocked(const nlohmann::json& message);
    std::optional<nlohmann::json> tryPopMessageLocked();
    std::optional<nlohmann::json> readResponseForIdLocked(int expectedId, int timeoutMs);

    std::string executable_;
    mutable std::mutex ioMutex_;
    std::unique_ptr<ProcessHandles> process_;
    std::atomic<bool> running_{false};
    std::string activeRepoRoot_;
    std::string lastError_;
    std::string readBuffer_;
    int nextRequestId_{1};
    std::unordered_map<std::string, int> openedDocVersions_;
};

} // namespace codelabe::engine
