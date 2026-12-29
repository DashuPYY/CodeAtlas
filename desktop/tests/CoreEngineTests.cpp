#include "core/EventBus.h"
#include "engine/ClangdClient.h"
#include "engine/ClusterEngine.h"
#include "engine/GitTracker.h"
#include "engine/TreeSitterParser.h"
#include "storage/Database.h"
#include "storage/GraphDao.h"
#include "storage/VaultManager.h"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {

std::string loadSchemaSql() {
    std::ifstream ifs(CODELABE_SCHEMA_SQL_PATH);
    REQUIRE(ifs.is_open());
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

struct TempWorkspace {
    std::filesystem::path dir;
    TempWorkspace() {
        dir = std::filesystem::temp_directory_path() / "codelabe_test_ws";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
    }
    ~TempWorkspace() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

} // namespace

TEST_CASE("TreeSitterParser body hash ignores comments and whitespace", "[ast][hash]") {
    const std::string v1 = R"cpp(
        int compute(int x) {
            // original comment
            return x + 1;
        }
    )cpp";

    const std::string v2 = R"cpp(
        int compute(int x){/* reformatted */return x+1;}
    )cpp";

    const std::string v3 = R"cpp(
        int compute(int x) {
            return x + 2;
        }
    )cpp";

    const auto h1 = codelabe::engine::TreeSitterParser::computeBodyHash(v1);
    const auto h2 = codelabe::engine::TreeSitterParser::computeBodyHash(v2);
    const auto h3 = codelabe::engine::TreeSitterParser::computeBodyHash(v3);

    REQUIRE(h1 == h2);
    REQUIRE(h1 != h3);

    const std::string withUrlA = R"cpp(
        std::string url() {
            // real comment
            return "http://127.0.0.1:17320";
        }
    )cpp";
    const std::string withUrlB = R"cpp(
        std::string url() {
            return "http://127.0.0.1:9999";
        }
    )cpp";
    REQUIRE(codelabe::engine::TreeSitterParser::normalizeCodeBody(withUrlA).find("http://127.0.0.1:17320") != std::string::npos);
    REQUIRE(codelabe::engine::TreeSitterParser::computeBodyHash(withUrlA) !=
            codelabe::engine::TreeSitterParser::computeBodyHash(withUrlB));
}

TEST_CASE("TreeSitterParser extracts C++ classes, methods, and calls", "[ast][cpp]") {
    const std::string source = R"cpp(
        namespace demo {
        class Engine {
        public:
            void helper() {}
            void run() {
                helper();
            }
        };
        }
    )cpp";

    codelabe::engine::TreeSitterParser parser;
    const auto out = parser.parseCppSource(1, 1, source);

    REQUIRE(out.symbols.size() >= 2);
    bool foundRun = false;
    for (const auto& sym : out.symbols) {
        if (sym.shortName == "run") {
            foundRun = true;
            REQUIRE_FALSE(sym.bodyHash.empty());
        }
    }
    REQUIRE(foundRun);
}

TEST_CASE("VaultManager extracts code:// anchors without trailing punctuation", "[vault]") {
    const std::string md =
        "# Architecture Note\n"
        "See code://codelabe::engine::GitTracker::checkDocDrift.\n"
        "Also review code://codelabe::storage::GraphDao::searchFts, and retry.\n";

    const auto anchors = codelabe::storage::VaultManager::extractCodeAnchors(md);
    REQUIRE(anchors.size() == 2);
    REQUIRE(anchors[0] == "codelabe::engine::GitTracker::checkDocDrift");
    REQUIRE(anchors[1] == "codelabe::storage::GraphDao::searchFts");
}

TEST_CASE("ClusterEngine assigns clusters and flags God Nodes", "[cluster]") {
    std::vector<codelabe::core::Symbol> symbols;
    for (int i = 1; i <= 6; ++i) {
        codelabe::core::Symbol s;
        s.id = i;
        s.shortName = "fn_" + std::to_string(i);
        s.qualifiedName = "demo::" + s.shortName;
        symbols.push_back(s);
    }

    std::vector<codelabe::core::SymbolEdge> edges = {
        {1, 1, 2, 1, "CALLS", "EXTRACTED", "", 1.0},
        {2, 1, 3, 1, "CALLS", "EXTRACTED", "", 1.0},
        {3, 1, 4, 1, "CALLS", "EXTRACTED", "", 1.0},
        {4, 1, 5, 1, "CALLS", "EXTRACTED", "", 1.0},
        {5, 1, 6, 1, "CALLS", "EXTRACTED", "", 1.0}
    };

    codelabe::engine::ClusterEngine engine;
    const auto summaries = engine.computeClustersAndGodNodes(symbols, edges, 5);

    REQUIRE_FALSE(summaries.empty());
    REQUIRE(symbols[0].inDegree == 5);
    bool hubFlagged = false;
    for (const auto& c : summaries) {
        for (int64_t godId : c.godNodeIds) {
            if (godId == 1) hubFlagged = true;
        }
    }
    REQUIRE(hubFlagged);
}

TEST_CASE("ClangdClient frames and parses Content-Length JSON-RPC payloads", "[lsp]") {
    codelabe::engine::ClangdClient client;
    const auto req = client.buildInitializeRequest(1, "file:///tmp/repo");
    const auto framed = codelabe::engine::ClangdClient::frameJsonRpc(req);

    REQUIRE(framed.find("Content-Length:") == 0);
    const auto parsed = codelabe::engine::ClangdClient::parseFramedJsonRpc(framed);
    REQUIRE(parsed.has_value());
    REQUIRE((*parsed)["method"] == "initialize");
    REQUIRE((*parsed)["id"] == 1);
}

TEST_CASE("Database WAL + GraphDao + VaultManager + GitTracker detect doc drift and FK edges safely", "[storage][drift]") {
    TempWorkspace ws;
    codelabe::storage::Database db(ws.dir / "test.db");
    db.initializeSchema(loadSchemaSql());
    codelabe::storage::GraphDao dao(db);

    codelabe::core::Project proj;
    proj.name = "DriftTest";
    proj.repoRootPath = ws.dir.string();
    const int64_t projectId = dao.upsertProject(proj);

    codelabe::core::SourceFile sf;
    sf.projectId = projectId;
    sf.relPath = "src/a.cpp";
    sf.language = "cpp";

    codelabe::core::Symbol symA;
    symA.projectId = projectId;
    symA.qualifiedName = "demo::caller";
    symA.shortName = "caller";
    symA.kind = "function";
    symA.bodyHash = "hash-caller-1";

    codelabe::core::Symbol symB;
    symB.projectId = projectId;
    symB.qualifiedName = "demo::check";
    symB.shortName = "check";
    symB.kind = "function";
    symB.bodyHash = "hash-check-v1";

    dao.upsertFileGraph(projectId, sf, {symA, symB}, {});
    const auto persistedA = dao.findSymbolByQname(projectId, "demo::caller");
    const auto persistedB = dao.findSymbolByQname(projectId, "demo::check");
    REQUIRE(persistedA.has_value());
    REQUIRE(persistedB.has_value());

    // P0-1 regression: replaceProjectEdges must succeed under PRAGMA foreign_keys = ON
    REQUIRE_NOTHROW(dao.replaceProjectEdges(projectId, {
        {0, projectId, persistedA->id, persistedB->id, "CALLS", "EXTRACTED", "calls", 1.0}
    }));
    REQUIRE(dao.listSymbolEdges(projectId).size() == 1);

    // P0-3 regression: VaultManager creates initial anchor hash, then preserves it when code changes
    codelabe::storage::VaultManager vault(ws.dir / "vault");
    vault.writeNoteMarkdown(
        "notes/check.md",
        "# Check Design\nUniqueBodyKeywordXYZ anchored to code://demo::check and code://demo::deleted_fn.\n"
    );
    REQUIRE(vault.scanAndSyncProject(projectId, "commit-1", dao) == 1);

    // Mutate demo::check body hash in source file, then rescan vault BEFORE checkDocDrift
    symB.bodyHash = "hash-check-v2";
    dao.upsertFileGraph(projectId, sf, {symA, symB}, {});
    REQUIRE(vault.scanAndSyncProject(projectId, "commit-2", dao) == 1);

    codelabe::engine::GitTracker tracker;
    const auto findings = tracker.checkDocDrift(projectId, dao);
    // Both demo::check (hash changed) and demo::deleted_fn (missing symbol) must be flagged
    REQUIRE(findings.size() == 2);

    // P0-5 regression: FTS5 special characters (::, -, ", parens) must never throw, and note body must match
    REQUIRE_NOTHROW(dao.searchFts("demo::check", 10));
    REQUIRE_NOTHROW(dao.searchFts("foo-bar (baz) \"qux\"", 10));
    const auto bodyHits = dao.searchFts("UniqueBodyKeywordXYZ", 10);
    REQUIRE_FALSE(bodyHits.empty());
    REQUIRE(bodyHits.front().entityType == "note");
}
