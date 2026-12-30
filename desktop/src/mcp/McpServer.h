#pragma once

#include "core/Models.h"
#include "storage/GraphDao.h"
#include "storage/VaultManager.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUndoStack>
#include <functional>
#include <nlohmann/json.hpp>

namespace codelabe::mcp {

/**
 * Local-only MCP JSON-RPC 2.0 server strictly bound to 127.0.0.1.
 * Hardened against DNS Rebinding (fixed loopback Host/Origin allowlist -> HTTP 403)
 * and unauthenticated local callers (runtime high-entropy Bearer token -> HTTP 401).
 * Supports standard MCP handshake (initialize / tools/list / tools/call) with 2026
 * ToolAnnotations and _meta freshness envelope under Off / ReadOnly / ReadWrite modes.
 */
class McpServer : public QObject {
    Q_OBJECT
public:
    McpServer(
        storage::GraphDao& dao,
        storage::VaultManager& vault,
        QUndoStack& undoStack,
        std::function<void()> onCanvasMutated,
        QObject* parent = nullptr
    );

    bool listen(quint16 port = 17320);
    void stop();
    quint16 serverPort() const;

    void setPermission(core::McpPermission permission);
    core::McpPermission permission() const noexcept { return permission_; }

    QString authToken() const;
    void setAuthToken(const QString& token);
    QString rotateAuthToken();

    nlohmann::json dispatchJsonRpc(const nlohmann::json& request);

signals:
    void toolExecuted(const QString& method, bool ok, const QString& summary);

private slots:
    void handleNewConnection();

private:
    int64_t resolveProjectId(const nlohmann::json& args) const;
    nlohmann::json buildFreshnessMeta(int64_t projectId) const;
    nlohmann::json invokeTool(const std::string& toolName, const nlohmann::json& args, bool& ok, int& errCode, std::string& errMsg);

    storage::GraphDao& dao_;
    storage::VaultManager& vault_;
    QUndoStack& undoStack_;
    std::function<void()> onCanvasMutated_;
    QTcpServer server_;
    QHash<QTcpSocket*, QByteArray> rxBuffers_;
    core::McpPermission permission_{core::McpPermission::ReadOnly};
    QString authToken_;
};

} // namespace codelabe::mcp
