#include "mcp/McpServer.h"
#include "engine/GitTracker.h"
#include "engine/ReleaseChecklistEngine.h"
#include "mcp/UndoCommands.h"

#include <QHostAddress>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <algorithm>
#include <cstdint>
#include <set>
#include <spdlog/spdlog.h>
#include <unordered_map>

namespace codelabe::mcp {

namespace {

QString generateRuntimeBearerToken() {
    QByteArray raw(32, Qt::Uninitialized);
    auto* rng = QRandomGenerator::system();
    for (qsizetype i = 0; i < raw.size(); i += 4) {
        const quint32 word = rng->generate();
        raw[i] = static_cast<char>((word >> 24) & 0xFF);
        raw[i + 1] = static_cast<char>((word >> 16) & 0xFF);
        raw[i + 2] = static_cast<char>((word >> 8) & 0xFF);
        raw[i + 3] = static_cast<char>(word & 0xFF);
    }
    return QStringLiteral("clb_") + QString::fromLatin1(raw.toHex());
}

bool constantTimeEqual(const QByteArray& a, const QByteArray& b) {
    if (a.size() != b.size()) {
        return false;
    }
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

QHash<QByteArray, QByteArray> parseHttpHeaders(const QByteArray& headerBlock) {
    QHash<QByteArray, QByteArray> map;
    const QList<QByteArray> lines = headerBlock.split('\n');
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines[i].trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0) continue;
        const QByteArray key = line.left(colon).trimmed().toLower();
        const QByteArray val = line.mid(colon + 1).trimmed();
        map.insert(key, val);
    }
    return map;
}

struct HttpSecurityResult {
    bool allowed{false};
    int statusCode{403};
    QByteArray allowedOrigin;
    std::string reason;
};

HttpSecurityResult validateLoopbackSecurity(
    const QHash<QByteArray, QByteArray>& headers,
    quint16 boundPort,
    const QString& expectedToken,
    bool requireAuth
) {
    const QByteArray portStr = QByteArray::number(boundPort);
    const QByteArray host = headers.value("host").toLower();

    const QList<QByteArray> allowedHosts = {
        "127.0.0.1:" + portStr,
        "localhost:" + portStr,
        "[::1]:" + portStr
    };
    if (!allowedHosts.contains(host)) {
        return {
            false,
            403,
            {},
            "Blocked by Anti-DNS-Rebinding guard: Host header must match fixed loopback allowlist."
        };
    }

    QByteArray responseOrigin = "http://127.0.0.1:" + portStr;
    if (headers.contains("origin")) {
        const QByteArray origin = headers.value("origin").toLower();
        const QList<QByteArray> allowedOrigins = {
            "http://127.0.0.1:" + portStr,
            "http://localhost:" + portStr,
            "http://[::1]:" + portStr,
            "http://127.0.0.1",
            "http://localhost",
            "http://[::1]"
        };
        if (!allowedOrigins.contains(origin)) {
            return {
                false,
                403,
                {},
                "Blocked by Origin allowlist: cross-origin browser access to local MCP server is forbidden."
            };
        }
        responseOrigin = origin;
    }

    if (requireAuth) {
        const QByteArray authHeader = headers.value("authorization");
        if (!authHeader.startsWith("Bearer ")) {
            return {
                false,
                401,
                responseOrigin,
                "Missing Authorization: Bearer <token> header."
            };
        }
        const QByteArray supplied = authHeader.mid(7).trimmed();
        const QByteArray expected = expectedToken.toUtf8();
        if (expected.isEmpty() || !constantTimeEqual(supplied, expected)) {
            return {
                false,
                401,
                responseOrigin,
                "Invalid local MCP Bearer token."
            };
        }
    }

    return {true, 200, responseOrigin, ""};
}

} // namespace

McpServer::McpServer(
    storage::GraphDao& dao,
    storage::VaultManager& vault,
    QUndoStack& undoStack,
    std::function<void()> onCanvasMutated,
    QObject* parent
)
    : QObject(parent),
      dao_(dao),
      vault_(vault),
      undoStack_(undoStack),
      onCanvasMutated_(std::move(onCanvasMutated)),
      authToken_(generateRuntimeBearerToken()) {
    connect(&server_, &QTcpServer::newConnection, this, &McpServer::handleNewConnection);
}

bool McpServer::listen(quint16 port) {
    // Strictly bind to loopback 127.0.0.1 only
    const bool ok = server_.listen(QHostAddress::LocalHost, port);
    if (ok) {
        spdlog::info("CodeLabe MCP Server listening on http://127.0.0.1:{} (Bearer auth enabled)", server_.serverPort());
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

QString McpServer::authToken() const {
    return authToken_;
}

void McpServer::setAuthToken(const QString& token) {
    if (!token.trimmed().isEmpty()) {
        authToken_ = token.trimmed();
    }
}

QString McpServer::rotateAuthToken() {
    authToken_ = generateRuntimeBearerToken();
    return authToken_;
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

std::string prependFrontmatterBindings(
    const std::string& rawContent,
    const std::vector<std::string>& bindFiles,
    const std::vector<std::string>& bindSymbols
) {
    if (bindFiles.empty() && bindSymbols.empty()) {
        return rawContent;
    }
    // If content already has YAML frontmatter, leave caller's frontmatter untouched
    if (rawContent.starts_with("---\n") || rawContent.starts_with("---\r\n")) {
        return rawContent;
    }

    std::string header = "---\n";
    if (!bindFiles.empty()) {
        header += "bind_files:\n";
        for (const auto& f : bindFiles) {
            if (!f.empty()) {
                header += "  - " + f + "\n";
            }
        }
    }
    if (!bindSymbols.empty()) {
        header += "bind_symbols:\n";
        for (const auto& s : bindSymbols) {
            if (!s.empty()) {
                header += "  - " + s + "\n";
            }
        }
    }
    header += "---\n\n";
    return header + rawContent;
}

std::vector<std::string> extractStringArray(const nlohmann::json& args, const char* key) {
    std::vector<std::string> out;
    if (!args.contains(key) || !args[key].is_array()) return out;
    for (const auto& item : args[key]) {
        if (item.is_string()) {
            const std::string v = item.get<std::string>();
            if (!v.empty()) out.push_back(v);
        }
    }
    return out;
}

nlohmann::json makeToolAnnotations(bool readOnly, bool destructive, bool idempotent) {
    return {
        {"readOnlyHint", readOnly},
        {"destructiveHint", destructive},
        {"idempotentHint", idempotent},
        {"openWorldHint", false}
    };
}

nlohmann::json buildMcpToolList(core::McpPermission permission) {
    nlohmann::json tools = nlohmann::json::array({
        {
            {"name", "inspect_symbol_context"},
            {"description", "Return unified live context for a C++ symbol: signature, callers/callees, anchored docs, and drift status."},
            {"annotations", makeToolAnnotations(true, false, true)},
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
            {"name", "explore_architecture"},
            {"description", "Return CodeLabe architecture summary including symbol counts, God Nodes, and drifted note anchors."},
            {"annotations", makeToolAnnotations(true, false, true)},
            {"inputSchema", {
                {"type", "object"},
                {"properties", {
                    {"project_id", {{"type", "integer"}, {"description", "Target project ID (optional; defaults to first project)"}}}
                }}
            }}
        },
        {
            {"name", "get_symbol_impact"},
            {"description", "Inspect upstream callers, downstream callees, and AST body hash for a qualified C++ symbol."},
            {"annotations", makeToolAnnotations(true, false, true)},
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
            {"description", "CJK overlapping-bigram + exact symbol FTS5 search across local Markdown notes and design docs."},
            {"annotations", makeToolAnnotations(true, false, true)},
            {"inputSchema", {
                {"type", "object"},
                {"required", nlohmann::json::array({"query"})},
                {"properties", {
                    {"query", {{"type", "string"}}}
                }}
            }}
        },
        {
            {"name", "list_notes"},
            {"description", "List Markdown notes in the active knowledge-base vault with folder paths, bound code anchor counts, and drift counts."},
            {"annotations", makeToolAnnotations(true, false, true)},
            {"inputSchema", {
                {"type", "object"},
                {"properties", {
                    {"project_id", {{"type", "integer"}}},
                    {"folder_prefix", {{"type", "string"}, {"description", "Optional relative folder prefix filter, e.g. '主题/' or '开发记录/'"}}}
                }}
            }}
        },
        {
            {"name", "read_note"},
            {"description", "Read the full Markdown content, bound files, and bound C++ code anchors of a single knowledge-base note."},
            {"annotations", makeToolAnnotations(true, false, true)},
            {"inputSchema", {
                {"type", "object"},
                {"required", nlohmann::json::array({"md_rel_path"})},
                {"properties", {
                    {"project_id", {{"type", "integer"}}},
                    {"md_rel_path", {{"type", "string"}, {"description", "Relative Markdown path inside the vault, e.g. '主题/文档漂移巡检.md'"}}}
                }}
            }}
        },
        {
            {"name", "get_doc_context"},
            {"description", "Retrieve a note's bound source files, C++ symbol signatures/drift status, and recent Git unified diff for AI review."},
            {"annotations", makeToolAnnotations(true, false, true)},
            {"inputSchema", {
                {"type", "object"},
                {"required", nlohmann::json::array({"md_rel_path"})},
                {"properties", {
                    {"project_id", {{"type", "integer"}}},
                    {"md_rel_path", {{"type", "string"}, {"description", "Relative Markdown path inside the vault"}}},
                    {"include_diff", {{"type", "boolean"}, {"description", "Include libgit2 unified diff & recent commits (default true)"}}}
                }}
            }}
        },
        {
            {"name", "run_release_checklist"},
            {"description", "Run pre-release & handover audit checking Doc-Drift, missed high-coupling co-changes, milestone/FS blockers, and unarchived crash inbox items."},
            {"annotations", makeToolAnnotations(true, false, true)},
            {"inputSchema", {
                {"type", "object"},
                {"properties", {
                    {"project_id", {{"type", "integer"}}}
                }}
            }}
        }
    });

    // Only expose mutating tools when ReadWrite mode is explicitly enabled
    if (permission == core::McpPermission::ReadWrite) {
        tools.push_back({
            {"name", "write_note"},
            {"description", "Create, overwrite, or append a Markdown note inside the local knowledge-base vault and automatically re-bind code anchors (requires ReadWrite permission)."},
            {"annotations", makeToolAnnotations(false, false, true)},
            {"inputSchema", {
                {"type", "object"},
                {"required", nlohmann::json::array({"md_rel_path", "content"})},
                {"properties", {
                    {"project_id", {{"type", "integer"}}},
                    {"md_rel_path", {{"type", "string"}, {"description", "Relative .md path inside the vault (path traversal forbidden)"}}},
                    {"content", {{"type", "string"}, {"description", "Markdown content to write or append"}}},
                    {"mode", {{"type", "string"}, {"enum", nlohmann::json::array({"overwrite", "append"})}, {"description", "Write mode: overwrite (default) or append"}}},
                    {"bind_files", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Optional repo-relative source file paths to inject into YAML frontmatter"}}},
                    {"bind_symbols", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Optional C++ symbols to inject into YAML frontmatter"}}}
                }}
            }}
        });
        tools.push_back({
            {"name", "upsert_review_card"},
            {"description", "Pin an undoable AI review card onto the CodeLabe spatial canvas (requires ReadWrite permission)."},
            {"annotations", makeToolAnnotations(false, false, false)},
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
        });
    }

    return tools;
}

} // namespace

int64_t McpServer::resolveProjectId(const nlohmann::json& args) const {
    if (args.contains("project_id") && args["project_id"].is_number_integer()) {
        const int64_t id = args["project_id"].get<int64_t>();
        if (id > 0) return id;
    }
    const auto projects = dao_.listProjects();
    if (!projects.empty()) {
        return projects.front().id;
    }
    return 1;
}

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
            const auto headerMap = parseHttpHeaders(headers);
            const bool isOptions = headers.startsWith("OPTIONS ");

            const auto sec = validateLoopbackSecurity(headerMap, serverPort(), authToken_, !isOptions);
            if (!sec.allowed) {
                const nlohmann::json errJson = {
                    {"jsonrpc", "2.0"},
                    {"error", {{"code", sec.statusCode}, {"message", sec.reason}}}
                };
                const std::string payload = errJson.dump();
                const QByteArray statusLine = (sec.statusCode == 401)
                    ? "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Bearer realm=\"CodeLabe-Local-MCP\"\r\n"
                    : "HTTP/1.1 403 Forbidden\r\n";
                const QByteArray httpResp =
                    statusLine +
                    "Content-Type: application/json; charset=utf-8\r\n"
                    "Content-Length: " + QByteArray::number(static_cast<qsizetype>(payload.size())) + "\r\n"
                    "Connection: close\r\n\r\n" +
                    QByteArray::fromStdString(payload);
                emit toolExecuted(
                    "http_security_guard",
                    false,
                    QStringLiteral("HTTP %1 拦截: %2").arg(sec.statusCode).arg(QString::fromStdString(sec.reason))
                );
                socket->write(httpResp);
                socket->disconnectFromHost();
                buf.clear();
                return;
            }

            if (isOptions) {
                const QByteArray preflight =
                    "HTTP/1.1 204 No Content\r\n"
                    "Access-Control-Allow-Origin: " + sec.allowedOrigin + "\r\n"
                    "Access-Control-Allow-Methods: POST, OPTIONS\r\n"
                    "Access-Control-Allow-Headers: Content-Type, Authorization\r\n"
                    "Connection: close\r\n\r\n";
                socket->write(preflight);
                socket->disconnectFromHost();
                buf.clear();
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
                "Access-Control-Allow-Origin: " + sec.allowedOrigin + "\r\n"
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

nlohmann::json McpServer::buildFreshnessMeta(int64_t projectId) const {
    const auto proj = dao_.findProjectById(projectId);
    const auto anchors = dao_.listAnchorsForProject(projectId);
    int driftedCount = 0;
    for (const auto& a : anchors) {
        if (a.isDrifted) ++driftedCount;
    }
    const char* permStr = (permission_ == core::McpPermission::ReadWrite)
        ? "read_write"
        : (permission_ == core::McpPermission::ReadOnly ? "read_only" : "off");
    return {
        {"indexed_commit", proj ? proj->lastIndexedOid : ""},
        {"drifted_anchors", driftedCount},
        {"permission_mode", permStr}
    };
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
    const int64_t projectId = resolveProjectId(args);

    if (toolName == "inspect_symbol_context") {
        const std::string qname = args.value("qualified_name", "");
        const auto target = dao_.findSymbolByQname(projectId, qname);
        if (!target) {
            errCode = 404;
            errMsg = "Symbol not found: " + qname;
            return {};
        }

        const auto symbols = dao_.listSymbols(projectId);
        const auto edges = dao_.listSymbolEdges(projectId);
        const auto notes = dao_.listNotes(projectId);
        const auto anchors = dao_.listAnchorsForProject(projectId);

        std::unordered_map<int64_t, std::string> qnameById;
        for (const auto& s : symbols) qnameById[s.id] = s.qualifiedName;
        std::unordered_map<int64_t, const core::Note*> noteById;
        for (const auto& n : notes) noteById[n.id] = &n;

        nlohmann::json callers = nlohmann::json::array();
        nlohmann::json callees = nlohmann::json::array();
        for (const auto& e : edges) {
            if (e.dstSymbolId == target->id && qnameById.contains(e.srcSymbolId)) {
                callers.push_back(qnameById[e.srcSymbolId]);
            }
            if (e.srcSymbolId == target->id && qnameById.contains(e.dstSymbolId)) {
                callees.push_back(qnameById[e.dstSymbolId]);
            }
        }

        nlohmann::json anchoredDocs = nlohmann::json::array();
        for (const auto& a : anchors) {
            if (a.symbolId.has_value() && *a.symbolId == target->id) {
                const auto* note = noteById.contains(a.noteId) ? noteById[a.noteId] : nullptr;
                anchoredDocs.push_back({
                    {"md_rel_path", note ? note->mdRelPath : ""},
                    {"title", note ? note->title : ""},
                    {"is_drifted", a.isDrifted},
                    {"drift_summary", a.driftSummary}
                });
            }
        }

        ok = true;
        emit toolExecuted("inspect_symbol_context", true, QString::fromStdString(qname));
        return {
            {"qualified_name", target->qualifiedName},
            {"kind", target->kind},
            {"signature", target->signature},
            {"body_hash", target->bodyHash},
            {"upstream_callers", callers},
            {"downstream_callees", callees},
            {"anchored_docs", anchoredDocs}
        };
    }

    if (toolName == "explore_architecture") {
        const auto symbols = dao_.listSymbols(projectId);
        const auto anchors = dao_.listAnchorsForProject(projectId);
        const auto notes = dao_.listNotes(projectId);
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
            {"note_count", notes.size()},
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
        const auto notes = dao_.listNotes(projectId);
        std::unordered_map<int64_t, std::string> relPathById;
        for (const auto& n : notes) {
            relPathById[n.id] = n.mdRelPath;
        }

        nlohmann::json items = nlohmann::json::array();
        for (const auto& h : hits) {
            if (h.entityType == "note") {
                items.push_back({
                    {"id", h.entityId},
                    {"md_rel_path", relPathById.contains(h.entityId) ? relPathById[h.entityId] : ""},
                    {"title", h.title},
                    {"snippet", h.snippet}
                });
            }
        }
        ok = true;
        emit toolExecuted("query_personal_notes", true, QStringLiteral("命中 %1 篇笔记").arg(items.size()));
        return items;
    }

    if (toolName == "list_notes") {
        const std::string prefix = args.value("folder_prefix", "");
        const auto notes = dao_.listNotes(projectId);
        const auto anchors = dao_.listAnchorsForProject(projectId);

        std::unordered_map<int64_t, int> anchorCount;
        std::unordered_map<int64_t, int> driftCount;
        for (const auto& a : anchors) {
            anchorCount[a.noteId] += 1;
            if (a.isDrifted) driftCount[a.noteId] += 1;
        }

        nlohmann::json list = nlohmann::json::array();
        for (const auto& n : notes) {
            if (!prefix.empty() && !n.mdRelPath.starts_with(prefix)) {
                continue;
            }
            list.push_back({
                {"id", n.id},
                {"md_rel_path", n.mdRelPath},
                {"title", n.title},
                {"anchor_count", anchorCount[n.id]},
                {"drifted_count", driftCount[n.id]}
            });
        }

        ok = true;
        emit toolExecuted("list_notes", true, QStringLiteral("列出 %1 篇知识库文档").arg(list.size()));
        return {
            {"project_id", projectId},
            {"vault_root", vault_.root().generic_string()},
            {"notes", list}
        };
    }

    if (toolName == "read_note") {
        const std::string rawPath = args.value("md_rel_path", "");
        const auto normPath = storage::VaultManager::normalizeNoteRelPath(rawPath);
        if (!normPath.has_value()) {
            errCode = 400;
            errMsg = "Invalid or unsafe Markdown path: " + rawPath;
            emit toolExecuted("read_note", false, QStringLiteral("拦截非法路径"));
            return {};
        }
        if (!vault_.noteExists(*normPath)) {
            errCode = 404;
            errMsg = "Note not found in vault: " + *normPath;
            emit toolExecuted("read_note", false, QString::fromStdString(*normPath));
            return {};
        }

        const std::string content = vault_.readNoteMarkdown(*normPath);
        const auto notes = dao_.listNotes(projectId);
        int64_t noteId = 0;
        std::string title = storage::VaultManager::extractTitle(content, *normPath);
        for (const auto& n : notes) {
            if (n.mdRelPath == *normPath) {
                noteId = n.id;
                if (!n.title.empty()) title = n.title;
                break;
            }
        }

        nlohmann::json anchorsJson = nlohmann::json::array();
        if (noteId > 0) {
            for (const auto& a : dao_.listAnchorsForNote(noteId)) {
                anchorsJson.push_back({
                    {"anchored_qname", a.anchoredQname},
                    {"anchored_commit", a.anchoredCommit},
                    {"is_drifted", a.isDrifted},
                    {"drift_summary", a.driftSummary}
                });
            }
        }

        ok = true;
        emit toolExecuted("read_note", true, QString::fromStdString(*normPath));
        return {
            {"project_id", projectId},
            {"md_rel_path", *normPath},
            {"title", title},
            {"content", content},
            {"anchors", anchorsJson}
        };
    }

    if (toolName == "get_doc_context") {
        const std::string rawPath = args.value("md_rel_path", "");
        const bool includeDiff = args.value("include_diff", true);
        const auto normPath = storage::VaultManager::normalizeNoteRelPath(rawPath);
        if (!normPath.has_value()) {
            errCode = 400;
            errMsg = "Invalid or unsafe Markdown path: " + rawPath;
            return {};
        }
        if (!vault_.noteExists(*normPath)) {
            errCode = 404;
            errMsg = "Note not found in vault: " + *normPath;
            return {};
        }

        const std::string content = vault_.readNoteMarkdown(*normPath);
        const auto notes = dao_.listNotes(projectId);
        int64_t noteId = 0;
        std::string title = storage::VaultManager::extractTitle(content, *normPath);
        for (const auto& n : notes) {
            if (n.mdRelPath == *normPath) {
                noteId = n.id;
                if (!n.title.empty()) title = n.title;
                break;
            }
        }

        const auto files = dao_.listSourceFiles(projectId);
        const auto symbols = dao_.listSymbols(projectId);
        std::unordered_map<int64_t, std::string> relPathByFileId;
        for (const auto& sf : files) relPathByFileId[sf.id] = sf.relPath;
        std::unordered_map<int64_t, const core::Symbol*> symById;
        for (const auto& s : symbols) symById[s.id] = &s;

        std::set<std::string> boundFilesSet;
        nlohmann::json boundSymbolsJson = nlohmann::json::array();
        std::string sinceCommitOid;

        if (noteId > 0) {
            for (const auto& a : dao_.listAnchorsForNote(noteId)) {
                if (a.fileId.has_value() && relPathByFileId.contains(*a.fileId)) {
                    boundFilesSet.insert(relPathByFileId[*a.fileId]);
                }
                if (sinceCommitOid.empty() &&
                    !a.anchoredCommit.empty() &&
                    !a.anchoredCommit.starts_with("seed-")) {
                    sinceCommitOid = a.anchoredCommit;
                }
                if (a.symbolId.has_value() && symById.contains(*a.symbolId)) {
                    const auto* sym = symById[*a.symbolId];
                    if (relPathByFileId.contains(sym->fileId)) {
                        boundFilesSet.insert(relPathByFileId[sym->fileId]);
                    }
                    boundSymbolsJson.push_back({
                        {"qualified_name", sym->qualifiedName},
                        {"kind", sym->kind},
                        {"signature", sym->signature},
                        {"file", relPathByFileId.contains(sym->fileId) ? relPathByFileId[sym->fileId] : ""},
                        {"start_line", sym->startLine},
                        {"end_line", sym->endLine},
                        {"body_hash", sym->bodyHash},
                        {"is_drifted", a.isDrifted},
                        {"drift_summary", a.driftSummary}
                    });
                }
            }
        }

        std::vector<std::string> boundFiles(boundFilesSet.begin(), boundFilesSet.end());
        nlohmann::json result = {
            {"project_id", projectId},
            {"md_rel_path", *normPath},
            {"title", title},
            {"bound_files", boundFiles},
            {"bound_symbols", boundSymbolsJson}
        };

        if (includeDiff) {
            const auto proj = dao_.findProjectById(projectId);
            if (proj.has_value() && !proj->repoRootPath.empty()) {
                engine::GitTracker git;
                const auto report = git.computeDiffForFiles(proj->repoRootPath, boundFiles, sinceCommitOid, 5);
                nlohmann::json diffsJson = nlohmann::json::array();
                for (const auto& fd : report.fileDiffs) {
                    diffsJson.push_back({
                        {"rel_path", fd.relPath},
                        {"status", fd.status},
                        {"additions", fd.additions},
                        {"deletions", fd.deletions},
                        {"unified_patch", fd.unifiedPatch}
                    });
                }
                result["git_diff"] = {
                    {"is_git_repo", report.isGitRepo},
                    {"base_label", report.baseLabel},
                    {"head_oid", report.headOid},
                    {"summary", report.summary},
                    {"recent_commits", report.recentCommits},
                    {"file_diffs", diffsJson}
                };
            }
        }

        ok = true;
        emit toolExecuted("get_doc_context", true, QString::fromStdString(*normPath));
        return result;
    }

    if (toolName == "write_note") {
        if (permission_ != core::McpPermission::ReadWrite) {
            errCode = 403;
            errMsg = "ReadOnly mode forbids write_note";
            emit toolExecuted("write_note", false, QStringLiteral("只读模式拦截知识库写入"));
            return {};
        }

        const std::string rawPath = args.value("md_rel_path", "");
        const std::string mode = args.value("mode", "overwrite");
        const std::string incomingContent = args.value("content", "");
        const auto normPath = storage::VaultManager::normalizeNoteRelPath(rawPath);
        if (!normPath.has_value()) {
            errCode = 400;
            errMsg = "Invalid or unsafe Markdown path: " + rawPath;
            emit toolExecuted("write_note", false, QStringLiteral("拦截非法路径"));
            return {};
        }
        if (mode != "overwrite" && mode != "append") {
            errCode = 400;
            errMsg = "Unsupported mode (use 'overwrite' or 'append'): " + mode;
            return {};
        }

        const auto bindFiles = extractStringArray(args, "bind_files");
        const auto bindSymbols = extractStringArray(args, "bind_symbols");

        std::string finalContent;
        if (mode == "append" && vault_.noteExists(*normPath)) {
            finalContent = vault_.readNoteMarkdown(*normPath);
            if (!finalContent.empty() && finalContent.back() != '\n') {
                finalContent.push_back('\n');
            }
            finalContent += incomingContent;
        } else {
            finalContent = prependFrontmatterBindings(incomingContent, bindFiles, bindSymbols);
        }

        try {
            vault_.writeNoteMarkdown(*normPath, finalContent);
        } catch (const std::exception& ex) {
            errCode = 500;
            errMsg = ex.what();
            emit toolExecuted("write_note", false, QString::fromUtf8(ex.what()));
            return {};
        }

        const auto proj = dao_.findProjectById(projectId);
        const std::string headOid = proj ? proj->lastIndexedOid : "";
        vault_.scanAndSyncProject(projectId, headOid, dao_);
        engine::GitTracker git;
        git.checkDocDrift(projectId, dao_);

        int anchorCount = 0;
        int driftedCount = 0;
        std::string title = storage::VaultManager::extractTitle(finalContent, *normPath);
        for (const auto& n : dao_.listNotes(projectId)) {
            if (n.mdRelPath == *normPath) {
                title = n.title;
                const auto anchors = dao_.listAnchorsForNote(n.id);
                anchorCount = static_cast<int>(anchors.size());
                for (const auto& a : anchors) {
                    if (a.isDrifted) ++driftedCount;
                }
                break;
            }
        }

        if (onCanvasMutated_) {
            onCanvasMutated_();
        }

        ok = true;
        emit toolExecuted("write_note", true, QString::fromStdString(*normPath));
        return {
            {"project_id", projectId},
            {"md_rel_path", *normPath},
            {"title", title},
            {"mode", mode},
            {"bound_anchor_count", anchorCount},
            {"drifted_count", driftedCount}
        };
    }

    if (toolName == "run_release_checklist") {
        engine::GitTracker git;
        const auto report = engine::ReleaseChecklistEngine::runForProject(projectId, dao_, git);
        nlohmann::json findingsJson = nlohmann::json::array();
        for (const auto& f : report.findings) {
            findingsJson.push_back({
                {"severity", engine::ReleaseChecklistEngine::severityToString(f.severity)},
                {"category", f.category},
                {"title", f.title},
                {"detail", f.detail},
                {"target_note_path", f.targetNotePath},
                {"target_file_path", f.targetFilePath},
                {"target_symbol_qname", f.targetSymbolQname}
            });
        }
        ok = true;
        emit toolExecuted(
            "run_release_checklist",
            true,
            QStringLiteral("健康度 %1/100 (阻断 %2 / 警告 %3)")
                .arg(report.healthScore)
                .arg(report.errorCount)
                .arg(report.warningCount)
        );
        return {
            {"project_id", projectId},
            {"project_name", report.projectName},
            {"checked_at", report.checkedAtDate},
            {"health_score", report.healthScore},
            {"pass_count", report.passCount},
            {"warning_count", report.warningCount},
            {"error_count", report.errorCount},
            {"findings", findingsJson},
            {"markdown_report", engine::ReleaseChecklistEngine::renderMarkdownReport(report)}
        };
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
                {"protocolVersion", "2025-03-26"},
                {"capabilities", {
                    {"tools", {{"listChanged", false}}}
                }},
                {"serverInfo", {
                    {"name", "CodeLabe"},
                    {"version", "2.0.0-alpha"}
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
            {"result", {{"tools", buildMcpToolList(permission_)}}}
        };
    }

    if (method == "tools/call") {
        const std::string toolName = params.value("name", "");
        const auto args = params.value("arguments", nlohmann::json::object());
        const int64_t projectId = resolveProjectId(args);
        bool ok = false;
        int errCode = 0;
        std::string errMsg;
        const auto data = invokeTool(toolName, args, ok, errCode, errMsg);
        const auto meta = buildFreshnessMeta(projectId);
        if (!ok) {
            return {
                {"jsonrpc", "2.0"},
                {"id", id},
                {"result", {
                    {"isError", true},
                    {"_meta", meta},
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
                {"_meta", meta},
                {"content", nlohmann::json::array({
                    {{"type", "text"}, {"text", data.dump(2)}}
                })}
            }}
        };
    }

    // Direct JSON-RPC tool invocation compatibility
    const int64_t projectId = resolveProjectId(params);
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
        {"_meta", buildFreshnessMeta(projectId)},
        {"result", data}
    };
}

} // namespace codelabe::mcp
