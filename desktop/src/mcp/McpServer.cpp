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

namespace {

qsizetype parseContentLength(const QByteArray& headerBlock) {
    const QList<QByteArray> lines = headerBlock.split('\n');
    for (const QByteArray& rawLine : lines) {
        const QByteArray line = rawLine.trimmed();
        if (line.toLower().startsWith("content-length:")) {
            bool ok = false;
            const qsizetype len = line.mid(15).trimmed().toLongLong(&ok);
            return ok && len >= 0 ? len : 0;
        }
    }
    return 0;
}

nlohmann::json buildMcpToolList() {
    return nlohmann::json::array({
        {
            {"name", "explore_architecture"},
            {"description", "Return CodeLabe architecture summary including symbol counts, God Nodes, and drifted note anchors."},
            {"inputSchema", {
                {"type", "object"},
                {"properties", {
                    {"project_id", {{"type", "integer"}, {"description", "Target project ID (default 1)"}}}
                }}
            }}
        },
        {
            {"name", "get_symbol_impact"},
            {"description", "Inspect upstream callers, downstream callees, and AST body hash for a qualified C++ symbol."},
            {"inputSchema", {
                {"type", "object"},
                {"required", nlohmann::json::array({"qualified_name"})},
                {"properties", {
                    {"project_id", {{"type", "integer"}}},
                    {"qualified_name", {{"type", "string"}, {"description", "Fully qualified C++ symbol name"}}}
                }}
            }}
        },
        {
            {"name", "query_personal_notes"},
            {"description", "Full-text FTS5 search across local Markdown troubleshooting notes and design docs."},
            {"inputSchema", {
                {"type", "object"},
                {"required", nlohmann::json::array({"query"})},
                {"properties", {
                    {"query", {{"type", "string"}}}
                }}
            }}
        },
        {
            {"name", "upsert_review_card"},
            {"description", "Pin an undoable AI review card onto the CodeLabe spatial canvas (requires ReadWrite permission)."},
            {"inputSchema", {
                {"type", "object"},
                {"required", nlohmann::json::array({"title", "summary"})},
                {"properties", {
                    {"project_id", {{"type", "integer"}}},
                    {"title", {{"type", "string"}}},
                    {"summary", {{"type", "string"}}},
                    {"pos_x", {{"type", "number"}}},
                    {"pos_y", {{"type", "number"}}}
                }}
            }}
        }
    });
}

} // namespace

void McpServer::handleNewConnection() {
    while (QTcpSocket* socket = server_.nextPendingConnection()) {
        rxBuffers_.insert(socket, QByteArray{});

        connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
            QByteArray& buf = rxBuffers_[socket];
            buf.append(socket->readAll());

            const qsizetype headerEnd = buf.indexOf("\r\n\r\n");
            if (headerEnd < 0) {
                // Wait for remaining HTTP header packets
                return;
            }

            const QByteArray headers = buf.left(headerEnd);
            const qsizetype bodyStart = headerEnd + 4;

            if (headers.startsWith("OPTIONS ")) {
                const QByteArray preflight =
                    "HTTP/1.1 204 No Content\r\n"
                    "Access-Control-Allow-Origin: http://127.0.0.1\r\n"
                    "Access-Control-Allow-Methods: POST, OPTIONS\r\n"
                    "Access-Control-Allow-Headers: Content-Type\r\n"
                    "Connection: close\r\n\r\n";
                socket->write(preflight);
                socket->disconnectFromHost();
                return;
            }

            const qsizetype contentLength = parseContentLength(headers);
            if (buf.size() < bodyStart + contentLength) {
                // Wait for remaining HTTP body packets
                return;
            }

            const QByteArray body = (contentLength > 0)
                ? buf.mid(bodyStart, contentLength)
                : buf.mid(bodyStart);
            buf.clear();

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

            const std::string payload = response.is_null() ? "" : response.dump();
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

        connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
            rxBuffers_.remove(socket);
            socket->deleteLater();
        });
    }
}

nlohmann::json McpServer::invokeTool(
    const std::string& toolName,
    const nlohmann::json& args,
    bool& ok,
    int& errCode,
    std::string& errMsg
) {
    ok = false;
    errCode = -32601;
    const int64_t projectId = args.value("project_id", int64_t{1});

    if (toolName == "explore_architecture") {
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

        ok = true;
        emit toolExecuted("explore_architecture", true, QStringLiteral("返回架构枢纽与过期锚点摘要"));
        return {
            {"project_id", projectId},
            {"symbol_count", symbols.size()},
            {"god_nodes", godNodes},
            {"drifted_anchors", driftedCount}
        };
    }

    if (toolName == "get_symbol_impact") {
        const std::string qname = args.value("qualified_name", "");
        const auto target = dao_.findSymbolByQname(projectId, qname);
        if (!target) {
            errCode = 404;
            errMsg = "Symbol not found: " + qname;
            return {};
        }
        const auto edges = dao_.listSymbolEdges(projectId);
        nlohmann::json callers = nlohmann::json::array();
        nlohmann::json callees = nlohmann::json::array();
        for (const auto& e : edges) {
            if (e.dstSymbolId == target->id) callers.push_back(e.srcSymbolId);
            if (e.srcSymbolId == target->id) callees.push_back(e.dstSymbolId);
        }
        ok = true;
        emit toolExecuted("get_symbol_impact", true, QString::fromStdString(qname));
        return {
            {"qualified_name", target->qualifiedName},
            {"body_hash", target->bodyHash},
            {"upstream_caller_ids", callers},
            {"downstream_callee_ids", callees}
        };
    }

    if (toolName == "query_personal_notes") {
        const std::string q = args.value("query", "");
        const auto hits = dao_.searchFts(q, 15);
        nlohmann::json items = nlohmann::json::array();
        for (const auto& h : hits) {
            if (h.entityType == "note") {
                items.push_back({{"id", h.entityId}, {"title", h.title}, {"snippet", h.snippet}});
            }
        }
        ok = true;
        emit toolExecuted("query_personal_notes", true, QStringLiteral("命中 %1 篇笔记").arg(items.size()));
        return items;
    }

    if (toolName == "upsert_review_card") {
        if (permission_ != core::McpPermission::ReadWrite) {
            errCode = 403;
            errMsg = "ReadOnly mode forbids upsert_review_card";
            emit toolExecuted("upsert_review_card", false, QStringLiteral("只读模式拦截写操作"));
            return {};
        }

        core::CanvasNode card;
        card.projectId = projectId;
        card.boardName = "main";
        card.nodeType = "review_card";
        card.title = args.value("title", "AI 架构复盘卡");
        card.stickyNote = args.value("summary", "");
        card.posX = args.value("pos_x", 480.0);
        card.posY = args.value("pos_y", 220.0);
        card.isPinned = true;

        auto* cmd = new UpsertReviewCardCommand(dao_, card, onCanvasMutated_);
        undoStack_.push(cmd);

        ok = true;
        emit toolExecuted("upsert_review_card", true, QString::fromStdString(card.title));
        return {
            {"node_id", cmd->createdNodeId()},
            {"undoable", true}
        };
    }

    errCode = -32601;
    errMsg = "Tool not found: " + toolName;
    return {};
}

nlohmann::json McpServer::dispatchJsonRpc(const nlohmann::json& request) {
    const auto id = request.contains("id") ? request["id"] : nlohmann::json(nullptr);
    const std::string method = request.value("method", "");
    const auto params = request.value("params", nlohmann::json::object());

    if (permission_ == core::McpPermission::Off) {
        emit toolExecuted(QString::fromStdString(method), false, QStringLiteral("MCP Server 已关闭"));
        return {
            {"jsonrpc", "2.0"},
            {"id", id},
            {"error", {{"code", 403}, {"message", "MCP Server is disabled (Off)"}}}
        };
    }

    // Standard MCP lifecycle handshake
    if (method == "initialize") {
        emit toolExecuted("initialize", true, QStringLiteral("MCP 客户端握手成功"));
        return {
            {"jsonrpc", "2.0"},
            {"id", id},
            {"result", {
                {"protocolVersion", "2024-11-05"},
                {"capabilities", {
                    {"tools", {{"listChanged", false}}}
                }},
                {"serverInfo", {
                    {"name", "CodeLabe"},
                    {"version", "0.1.0"}
                }}
            }}
        };
    }

    if (method == "notifications/initialized" || method == "ping") {
        return method == "ping"
            ? nlohmann::json{{"jsonrpc", "2.0"}, {"id", id}, {"result", nlohmann::json::object()}}
            : nlohmann::json(nullptr);
    }

    if (method == "tools/list") {
        return {
            {"jsonrpc", "2.0"},
            {"id", id},
            {"result", {{"tools", buildMcpToolList()}}}
        };
    }

    if (method == "tools/call") {
        const std::string toolName = params.value("name", "");
        const auto args = params.value("arguments", nlohmann::json::object());
        bool ok = false;
        int errCode = 0;
        std::string errMsg;
        const auto data = invokeTool(toolName, args, ok, errCode, errMsg);
        if (!ok) {
            return {
                {"jsonrpc", "2.0"},
                {"id", id},
                {"result", {
                    {"isError", true},
                    {"content", nlohmann::json::array({
                        {{"type", "text"}, {"text", errMsg}}
                    })}
                }}
            };
        }
        return {
            {"jsonrpc", "2.0"},
            {"id", id},
            {"result", {
                {"isError", false},
                {"content", nlohmann::json::array({
                    {{"type", "text"}, {"text", data.dump(2)}}
                })}
            }}
        };
    }

    // Direct JSON-RPC tool invocation compatibility
    bool ok = false;
    int errCode = 0;
    std::string errMsg;
    const auto data = invokeTool(method, params, ok, errCode, errMsg);
    if (!ok) {
        return {
            {"jsonrpc", "2.0"},
            {"id", id},
            {"error", {{"code", errCode}, {"message", errMsg}}}
        };
    }
    return {
        {"jsonrpc", "2.0"},
        {"id", id},
        {"result", data}
    };
}

} // namespace codelabe::mcp
