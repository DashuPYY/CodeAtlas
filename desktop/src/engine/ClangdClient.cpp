#include "engine/ClangdClient.h"

namespace codelabe::engine {

ClangdClient::ClangdClient(std::string clangdExecutable)
    : executable_(std::move(clangdExecutable)) {}

std::string ClangdClient::frameJsonRpc(const nlohmann::json& message) {
    const std::string body = message.dump();
    return "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}

std::optional<nlohmann::json> ClangdClient::parseFramedJsonRpc(const std::string& buffer) {
    const auto headerEnd = buffer.find("\r\n\r\n");
    if (headerEnd == std::string::npos) return std::nullopt;
    const std::string payload = buffer.substr(headerEnd + 4);
    try {
        return nlohmann::json::parse(payload);
    } catch (...) {
        return std::nullopt;
    }
}

nlohmann::json ClangdClient::buildInitializeRequest(int requestId, const std::string& rootUri) const {
    return {
        {"jsonrpc", "2.0"},
        {"id", requestId},
        {"method", "initialize"},
        {"params", {
            {"processId", nullptr},
            {"rootUri", rootUri},
            {"capabilities", {
                {"textDocument", {
                    {"typeHierarchy", {{"dynamicRegistration", false}}}
                }}
            }}
        }}
    };
}

nlohmann::json ClangdClient::buildTypeHierarchyRequest(
    int requestId,
    const std::string& fileUri,
    int line,
    int character
) const {
    return {
        {"jsonrpc", "2.0"},
        {"id", requestId},
        {"method", "textDocument/prepareTypeHierarchy"},
        {"params", {
            {"textDocument", {{"uri", fileUri}}},
            {"position", {{"line", line}, {"character", character}}}
        }}
    };
}

} // namespace codelabe::engine
