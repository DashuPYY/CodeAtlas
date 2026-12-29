#include "mcp/McpServer.h"
#include "mcp/UndoCommands.h"

#include <QHostAddress>
#include <QTcpSocket>
#include <spdlog/spdlog.h>

namespace codelabe::mcp {

McpServer::McpServer(
    storage::GraphDao& dao,
    QUndoStack& undoStack,
    std::function<void()> onCanvasMutated,
    QObject* parent
)
    : QObject(parent),
      dao_(dao),
      undoStack_(undoStack),
      onCanvasMutated_(std::move(onCanvasMutated)) {
    connect(&server_, &QTcpServer::newConnection, this, &McpServer::handleNewConnection);
}

bool McpServer::listen(quint16 port) {
    // Strictly bind to loopback 127.0.0.1 only
    const bool ok = server_.listen(QHostAddress::LocalHost, port);
    if (ok) {
        spdlog::info("CodeLabe MCP Server listening on http://127.0.0.1:{}", server_.serverPort());
    }
    return ok;
}

void McpServer::stop() {
    if (server_.isListening()) {
        server_.close();
    }
}

quint16 McpServer::serverPort() const {
    return server_.serverPort();
}

void McpServer::setPermission(core::McpPermission permission) {
    permission_ = permission;
}

void McpServer::handleNewConnection() {
    while (QTcpSocket* socket = server_.nextPendingConnection()) {
        connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
            const QByteArray raw = socket->readAll();
            const int bodyIdx = raw.indexOf("\r\n\r\n");
            const QByteArray body = (bodyIdx >= 0) ? raw.mid(bodyIdx + 4) : raw;

            nlohmann::json response;
            try {
                const auto req = nlohmann::json::parse(body.constData(), body.constData() + body.size());
                response = dispatchJsonRpc(req);
            } catch (const std::exception& ex) {
                response = {
                    {"jsonrpc", "2.0"},
                    {"error", {{"code", -32700}, {"message", ex.what()}}}
                };
            }

            const std::string payload = response.dump();
            const QByteArray httpResp =
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: application/json; charset=utf-8\r\n"
                "Access-Control-Allow-Origin: http://127.0.0.1\r\n"
                "Content-Length: " + QByteArray::number(static_cast<qsizetype>(payload.size())) + "\r\n"
                "Connection: close\r\n\r\n" +
                QByteArray::fromStdString(payload);

            socket->write(httpResp);
            socket->disconnectFromHost();
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
    }
}

nlohmann::json McpServer::dispatchJsonRpc(const nlohmann::json& request) {
    const auto id = request.value("id", nlohmann::json(1));
    const std::string method = request.value("method", "");
    const auto params = request.value("params", nlohmann::json::object());

    if (permission_ == core::McpPermission::Off) {
        emit toolExecuted(QString::fromStdString(method), false, "MCP Server 已关闭");
        return {
            {"jsonrpc", "2.0"},
            {"id", id},
            {"error", {{"code", 403}, {"message", "MCP Server is disabled (Off)"}}}
        };
    }

    const int64_t projectId = params.value("project_id", int64_t{1});

    if (method == "explore_architecture") {
        const auto symbols = dao_.listSymbols(projectId);
        const auto anchors = dao_.listAnchorsForProject(projectId);
        nlohmann::json godNodes = nlohmann::json::array();
        int driftedCount = 0;

        for (const auto& s : symbols) {
            if (s.inDegree + s.outDegree >= 5) {
                godNodes.push_back({
                    {"qualified_name", s.qualifiedName},
                    {"degree", s.inDegree + s.outDegree},
                    {"body_hash", s.bodyHash}
                });
            }
        }
        for (const auto& a : anchors) {
            if (a.isDrifted) ++driftedCount;
        }

        emit toolExecuted("explore_architecture", true, "返回架构枢纽与过期锚点摘要");
        return {
            {"jsonrpc", "2.0"},
            {"id", id},
            {"result", {
                {"project_id", projectId},
                {"symbol_count", symbols.size()},
                {"god_nodes", godNodes},
                {"drifted_anchors", driftedCount}
            }}
        };
    }

    if (method == "get_symbol_impact") {
        const std::string qname = params.value("qualified_name", "");
        const auto target = dao_.findSymbolByQname(projectId, qname);
        if (!target) {
            return {
                {"jsonrpc", "2.0"},
                {"id", id},
                {"error", {{"code", 404}, {"message", "Symbol not found: " + qname}}}
            };
        }
        const auto edges = dao_.listSymbolEdges(projectId);
        nlohmann::json callers = nlohmann::json::array();
        nlohmann::json callees = nlohmann::json::array();
        for (const auto& e : edges) {
            if (e.dstSymbolId == target->id) callers.push_back(e.srcSymbolId);
            if (e.srcSymbolId == target->id) callees.push_back(e.dstSymbolId);
        }
        emit toolExecuted("get_symbol_impact", true, QString::fromStdString(qname));
        return {
            {"jsonrpc", "2.0"},
            {"id", id},
            {"result", {
                {"qualified_name", target->qualifiedName},
                {"body_hash", target->bodyHash},
                {"upstream_caller_ids", callers},
                {"downstream_callee_ids", callees}
            }}
        };
    }

    if (method == "query_personal_notes") {
        const std::string q = params.value("query", "");
        const auto hits = dao_.searchFts(q, 15);
        nlohmann::json items = nlohmann::json::array();
        for (const auto& h : hits) {
            if (h.entityType == "note") {
                items.push_back({{"id", h.entityId}, {"title", h.title}, {"snippet", h.snippet}});
            }
        }
        emit toolExecuted("query_personal_notes", true, QString("命中 %1 篇笔记").arg(items.size()));
        return {{"jsonrpc", "2.0"}, {"id", id}, {"result", items}};
    }

    if (method == "upsert_review_card") {
        if (permission_ != core::McpPermission::ReadWrite) {
            emit toolExecuted("upsert_review_card", false, "只读模式拦截写操作");
            return {
                {"jsonrpc", "2.0"},
                {"id", id},
                {"error", {{"code", 403}, {"message", "ReadOnly mode forbids upsert_review_card"}}}
            };
        }

        core::CanvasNode card;
        card.projectId = projectId;
        card.boardName = "main";
        card.nodeType = "review_card";
        card.title = params.value("title", "AI 架构复盘卡");
        card.stickyNote = params.value("summary", "");
        card.posX = params.value("pos_x", 480.0);
        card.posY = params.value("pos_y", 220.0);
        card.isPinned = true;

        auto* cmd = new UpsertReviewCardCommand(dao_, card, onCanvasMutated_);
        undoStack_.push(cmd);

        emit toolExecuted("upsert_review_card", true, QString::fromStdString(card.title));
        return {
            {"jsonrpc", "2.0"},
            {"id", id},
            {"result", {
                {"node_id", cmd->createdNodeId()},
                {"undoable", true}
            }}
        };
    }

    return {
        {"jsonrpc", "2.0"},
        {"id", id},
        {"error", {{"code", -32601}, {"message", "Method not found: " + method}}}
    };
}

} // namespace codelabe::mcp
