#pragma once

#include "core/Models.h"
#include "storage/GraphDao.h"

#include <QObject>
#include <QTcpServer>
#include <QUndoStack>
#include <functional>
#include <nlohmann/json.hpp>

namespace codelabe::mcp {

/**
 * Local-only MCP JSON-RPC 2.0 server strictly bound to 127.0.0.1.
 * Enforces three permission modes: Off / ReadOnly / ReadWrite.
 */
class McpServer : public QObject {
    Q_OBJECT
public:
    McpServer(
        storage::GraphDao& dao,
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
    storage::GraphDao& dao_;
    QUndoStack& undoStack_;
    std::function<void()> onCanvasMutated_;
    QTcpServer server_;
    core::McpPermission permission_{core::McpPermission::ReadOnly};
};

} // namespace codelabe::mcp
