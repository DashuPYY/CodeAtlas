#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

namespace codelabe::engine {

struct LspTypeHierarchyItem {
    std::string name;
    std::string uri;
    int line{0};
};

/**
 * On-demand local clangd LSP JSON-RPC client.
 * Spawned lazily only when a user drills into a C++ class for exact inheritance
 * chains and virtual override resolution.
 */
class ClangdClient {
public:
    explicit ClangdClient(std::string clangdExecutable = "clangd");

    static std::string frameJsonRpc(const nlohmann::json& message);
    static std::optional<nlohmann::json> parseFramedJsonRpc(const std::string& buffer);

    nlohmann::json buildInitializeRequest(int requestId, const std::string& rootUri) const;
    nlohmann::json buildTypeHierarchyRequest(int requestId, const std::string& fileUri, int line, int character) const;

    const std::string& executable() const noexcept { return executable_; }

private:
    std::string executable_;
};

} // namespace codelabe::engine
