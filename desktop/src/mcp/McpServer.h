#pragma once

#include "core/Models.h"
#include "storage/GraphDao.h"
#include "storage/VaultManager.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUndoStack>
#include <functional>
#include <nlohmann/json.hpp>

namespace codelabe::mcp {

/**
 * Local-only MCP JSON-RPC 2.0 server strictly bound to 127.0.0.1.
 * Supports standard MCP handshake (initialize / tools/list / tools/call)
 * as well as direct JSON-RPC tool calls under Off / ReadOnly / ReadWrite modes.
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

    nlohmann::json dispatchJsonRpc(const nlohmann::json& request);

signals:
    void toolExecuted(const QString& method, bool ok, const QString& summary);

private slots:
    void handleNewConnection();

private:
    int64_t resolveProjectId(const nlohmann::json& args) const;
    nlohmann::json invokeTool(const std::string& toolName, const nlohmann::json& args, bool& ok, int& errCode, std::string& errMsg);

    storage::GraphDao& dao_;
    storage::VaultManager& vault_;
    QUndoStack& undoStack_;
    std::function<void()> onCanvasMutated_;
    QTcpServer server_;
    QHash<QTcpSocket*, QByteArray> rxBuffers_;
    core::McpPermission permission_{core::McpPermission::ReadOnly};
};

} // namespace codelabe::mcp
