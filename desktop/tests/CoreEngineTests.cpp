#include "core/EventBus.h"
#include "engine/ClangdClient.h"
#include "engine/ClusterEngine.h"
#include "engine/GitTracker.h"
#include "engine/ReleaseChecklistEngine.h"
#include "engine/TreeSitterParser.h"
#include "storage/Database.h"
#include "storage/GraphDao.h"
#include "storage/VaultManager.h"

#include <algorithm>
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

TEST_CASE("TreeSitterParser extracts header method declarations, base_class_clause inheritance, and ignores forward decls", "[ast][cpp][inherits]") {
    const std::string header = R"cpp(
        namespace ui {
        class ForwardOnly;

        class BaseWidget {
        public:
            virtual ~BaseWidget() = default;
            virtual void render() const = 0;
        };

        class CanvasView : public BaseWidget, protected core::Mixin<int, double> {
        public:
            void render() const override;
            int zoomLevel() const;
        };

        void freeHelperDecl(int level);
        }
    )cpp";

    codelabe::engine::TreeSitterParser parser;
    const auto out = parser.parseCppSource(1, 2, header);

    REQUIRE(codelabe::engine::TreeSitterParser::stripTemplateArgs("core::Mixin<int, Foo<Bar>>") == "core::Mixin");

    bool foundForwardOnly = false;
    bool foundCanvasView = false;
    bool foundRenderDecl = false;
    bool foundFreeDecl = false;
    for (const auto& sym : out.symbols) {
        if (sym.shortName == "ForwardOnly") foundForwardOnly = true;
        if (sym.qualifiedName == "ui::CanvasView" && sym.kind == "class") foundCanvasView = true;
        if (sym.qualifiedName == "ui::CanvasView::render" && sym.kind == "method_decl") foundRenderDecl = true;
        if (sym.qualifiedName == "ui::freeHelperDecl" && sym.kind == "function_decl") foundFreeDecl = true;
    }

    REQUIRE_FALSE(foundForwardOnly);
    REQUIRE(foundCanvasView);
    REQUIRE(foundRenderDecl);
    REQUIRE(foundFreeDecl);

    REQUIRE(out.rawInheritPairs.size() == 2);
    REQUIRE(out.rawInheritPairs[0].first == "ui::CanvasView");
    REQUIRE(out.rawInheritPairs[0].second == "BaseWidget");
    REQUIRE(out.rawInheritPairs[1].first == "ui::CanvasView");
    REQUIRE(out.rawInheritPairs[1].second == "core::Mixin");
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

TEST_CASE("ClangdClient frames payloads, converts file URIs, and handles missing binary safely", "[lsp]") {
    codelabe::engine::ClangdClient client;
    const auto req = client.buildInitializeRequest(1, "file:///tmp/repo");
    const auto framed = codelabe::engine::ClangdClient::frameJsonRpc(req);

    REQUIRE(framed.find("Content-Length:") == 0);
    const auto parsed = codelabe::engine::ClangdClient::parseFramedJsonRpc(framed);
    REQUIRE(parsed.has_value());
    REQUIRE((*parsed)["method"] == "initialize");
    REQUIRE((*parsed)["id"] == 1);

    const auto didOpen = client.buildDidOpenNotification("file:///tmp/a.hpp", "cpp", "class A {};", 1);
    REQUIRE(didOpen["method"] == "textDocument/didOpen");

    const nlohmann::json dummyItem = {{"name", "Derived"}, {"uri", "file:///tmp/a.hpp"}};
    REQUIRE(client.buildSupertypesRequest(2, dummyItem)["method"] == "typeHierarchy/supertypes");
    REQUIRE(client.buildSubtypesRequest(3, dummyItem)["method"] == "typeHierarchy/subtypes");

    REQUIRE(codelabe::engine::ClangdClient::fileUriToPath("file:///C:/My%20Repo/src/a.cpp") == "C:/My Repo/src/a.cpp");
    REQUIRE(codelabe::engine::ClangdClient::fileUriToPath("file:///tmp/my%20repo/a.cpp") == "/tmp/my repo/a.cpp");

    codelabe::engine::ClangdClient missingClient("codelabe_nonexistent_clangd_binary_xyz");
    REQUIRE_FALSE(missingClient.start(std::filesystem::temp_directory_path().string(), "", 400));
    REQUIRE_FALSE(missingClient.isRunning());
    REQUIRE_FALSE(missingClient.lastError().empty());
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

TEST_CASE("GraphDao single-file incremental update preserves stable IDs, incoming edges, and LSP edges", "[storage][incremental]") {
    TempWorkspace ws;
    codelabe::storage::Database db(ws.dir / "inc.db");
    db.initializeSchema(loadSchemaSql());
    codelabe::storage::GraphDao dao(db);

    codelabe::core::Project proj;
    proj.name = "IncrementalTest";
    proj.repoRootPath = ws.dir.string();
    const int64_t projectId = dao.upsertProject(proj);

    codelabe::core::SourceFile baseFile;
    baseFile.projectId = projectId;
    baseFile.relPath = "include/Base.h";
    baseFile.language = "cpp";

    codelabe::core::Symbol baseSym;
    baseSym.projectId = projectId;
    baseSym.qualifiedName = "demo::Base";
    baseSym.shortName = "Base";
    baseSym.kind = "class";
    baseSym.bodyHash = "base-v1";
    const int64_t baseFileId = dao.upsertFileGraph(projectId, baseFile, {baseSym}, {});

    codelabe::core::SourceFile derivedFile;
    derivedFile.projectId = projectId;
    derivedFile.relPath = "include/Derived.h";
    derivedFile.language = "cpp";

    codelabe::core::Symbol derivedSym;
    derivedSym.projectId = projectId;
    derivedSym.qualifiedName = "demo::Derived";
    derivedSym.shortName = "Derived";
    derivedSym.kind = "class";
    derivedSym.bodyHash = "derived-v1";
    const int64_t derivedFileId = dao.upsertFileGraph(projectId, derivedFile, {derivedSym}, {});

    const auto persistedBase1 = dao.findSymbolByQname(projectId, "demo::Base");
    const auto persistedDerived1 = dao.findSymbolByQname(projectId, "demo::Derived");
    REQUIRE(persistedBase1.has_value());
    REQUIRE(persistedDerived1.has_value());

    dao.upsertSymbolEdges(projectId, {
        {0, projectId, persistedDerived1->id, persistedBase1->id, "INHERITS", "EXTRACTED", "inherits", 1.2}
    });
    REQUIRE(dao.listSymbolEdges(projectId).size() == 1);

    // Edit Base.h incrementally: Base ID must stay stable so incoming Derived -> Base edge survives!
    baseSym.bodyHash = "base-v2";
    dao.upsertFileGraph(projectId, baseFile, {baseSym}, {});
    const auto persistedBase2 = dao.findSymbolByQname(projectId, "demo::Base");
    REQUIRE(persistedBase2.has_value());
    REQUIRE(persistedBase2->id == persistedBase1->id);
    REQUIRE(persistedBase2->bodyHash == "base-v2");
    REQUIRE(dao.listSymbolEdges(projectId).size() == 1);

    // Deleting static outgoing edges for Derived.h clears EXTRACTED edges without removing LSP_CLANGD edges
    dao.upsertSymbolEdges(projectId, {
        {0, projectId, persistedDerived1->id, persistedBase1->id, "CALLS", "LSP_CLANGD", "clangd", 1.5}
    });
    dao.deleteStaticOutgoingEdgesForFile(projectId, derivedFileId);
    const auto remainingEdges = dao.listSymbolEdges(projectId);
    REQUIRE(remainingEdges.size() == 1);
    REQUIRE(remainingEdges.front().confidence == "LSP_CLANGD");

    // Deleting Derived.h removes its file and symbols cleanly
    dao.deleteSourceFile(projectId, "include/Derived.h");
    REQUIRE_FALSE(dao.findSymbolByQname(projectId, "demo::Derived").has_value());
    REQUIRE(dao.findSymbolByQname(projectId, "demo::Base").has_value());
    REQUIRE(baseFileId > 0);

    // Batch canvas position updates persist atomically
    codelabe::core::CanvasNode n1;
    n1.projectId = projectId;
    n1.nodeType = "symbol";
    n1.title = "Base";
    n1.targetSymbolId = persistedBase1->id;
    const int64_t nid1 = dao.upsertCanvasNode(n1);

    codelabe::core::CanvasNode n2;
    n2.projectId = projectId;
    n2.nodeType = "review_card";
    n2.title = "Review";
    const int64_t nid2 = dao.upsertCanvasNode(n2);

    dao.updateCanvasNodePositionsBatch({
        {nid1, 140.0, 220.0},
        {nid2, 520.0, 380.0}
    });
    const auto reloaded = dao.listCanvasNodes(projectId, "main");
    REQUIRE(reloaded.size() == 2);
    REQUIRE(reloaded[0].posX == 140.0);
    REQUIRE(reloaded[0].posY == 220.0);
    REQUIRE(reloaded[1].posX == 520.0);
    REQUIRE(reloaded[1].posY == 380.0);
}

TEST_CASE("ClusterEngine::computeAutoLayout ranks DAG left-to-right with zero node overlap", "[cluster][layout]") {
    std::vector<codelabe::core::Symbol> symbols;
    std::vector<codelabe::core::CanvasNode> nodes;
    for (int i = 1; i <= 5; ++i) {
        codelabe::core::Symbol s;
        s.id = i;
        s.shortName = "S" + std::to_string(i);
        s.qualifiedName = "demo::" + s.shortName;
        s.kind = "class";
        symbols.push_back(s);

        codelabe::core::CanvasNode cn;
        cn.id = 100 + i;
        cn.nodeType = "symbol";
        cn.title = s.shortName;
        cn.targetSymbolId = s.id;
        nodes.push_back(cn);
    }

    // Add a review card (non-symbol node)
    codelabe::core::CanvasNode review;
    review.id = 201;
    review.nodeType = "review_card";
    review.title = "Architecture Review";
    nodes.push_back(review);

    // Chain 1 -> 2 -> 3 (cluster 1) and cycle 4 <-> 5 (cluster 2)
    std::vector<codelabe::core::SymbolEdge> edges = {
        {1, 1, 1, 2, "CALLS", "EXTRACTED", "", 1.0},
        {2, 1, 2, 3, "INHERITS", "EXTRACTED", "inherits", 1.2},
        {3, 1, 4, 5, "CALLS", "EXTRACTED", "", 1.0},
        {4, 1, 5, 4, "CALLS", "EXTRACTED", "", 1.0},
        {5, 1, 1, 3, "TEMPORAL_COUPLE", "INFERRED", "共变 4次", 0.8}
    };

    codelabe::engine::ClusterEngine engine;
    engine.computeClustersAndGodNodes(symbols, edges, 5);
    const codelabe::engine::LayoutOptions opts;
    const auto layout = engine.computeAutoLayout(nodes, symbols, edges, opts);

    REQUIRE(layout.size() == nodes.size());
    REQUIRE(layout.at(101).x < layout.at(102).x);
    REQUIRE(layout.at(102).x < layout.at(103).x);

    // Verify strict non-overlap across all laid-out cards (including cycle & review card)
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const auto a = layout.at(nodes[i].id);
        for (std::size_t j = i + 1; j < nodes.size(); ++j) {
            const auto b = layout.at(nodes[j].id);
            const bool overlapX = (a.x < b.x + opts.nodeWidth) && (b.x < a.x + opts.nodeWidth);
            const bool overlapY = (a.y < b.y + opts.nodeHeight) && (b.y < a.y + opts.nodeHeight);
            REQUIRE_FALSE(overlapX && overlapY);
        }
    }
}

TEST_CASE("VaultManager::extractBindings parses frontmatter, backticks, links, and ignores fenced code", "[vault][bindings]") {
    const std::string md = R"md(---
bind_files:
  - src/engine/GitTracker.cpp
bind_symbols: [GraphDao, codelabe::ui::MindMapView]
---

# 文档维护记录

本轮修改涉及 `src/storage/VaultManager.cpp` 里的 `scanAndSyncProject`，
详见 [实现代码](src/ui/MainWindow.cpp) 与 code://codelabe::engine::GitTracker::checkDocDrift。

```cpp
// Fenced block tokens like `FakeFencedSymbol` or `src/fake/Ignored.cpp` must be ignored
```
)md";

    const auto bindings = codelabe::storage::VaultManager::extractBindings(md);
    REQUIRE(bindings.codeAnchors.size() == 1);
    REQUIRE(bindings.codeAnchors[0] == "codelabe::engine::GitTracker::checkDocDrift");

    auto contains = [](const std::vector<std::string>& vec, const std::string& val) {
        return std::find(vec.begin(), vec.end(), val) != vec.end();
    };

    REQUIRE(contains(bindings.boundFiles, "src/engine/GitTracker.cpp"));
    REQUIRE(contains(bindings.boundFiles, "src/storage/VaultManager.cpp"));
    REQUIRE(contains(bindings.boundFiles, "src/ui/MainWindow.cpp"));
    REQUIRE_FALSE(contains(bindings.boundFiles, "src/fake/Ignored.cpp"));

    REQUIRE(contains(bindings.boundSymbols, "GraphDao"));
    REQUIRE(contains(bindings.boundSymbols, "codelabe::ui::MindMapView"));
    REQUIRE(contains(bindings.boundSymbols, "scanAndSyncProject"));
    REQUIRE_FALSE(contains(bindings.boundSymbols, "FakeFencedSymbol"));
}

TEST_CASE("VaultManager auto-binds existing doc/ notes without false drift on file-only anchors", "[vault][diff]") {
    TempWorkspace ws;
    codelabe::storage::Database db(ws.dir / "doc_bind.db");
    db.initializeSchema(loadSchemaSql());
    codelabe::storage::GraphDao dao(db);

    codelabe::core::Project proj;
    proj.name = "DocBindTest";
    proj.repoRootPath = ws.dir.string();
    const int64_t projectId = dao.upsertProject(proj);

    codelabe::core::SourceFile sf1;
    sf1.projectId = projectId;
    sf1.relPath = "src/engine/GitTracker.cpp";
    sf1.language = "cpp";
    codelabe::core::Symbol sym1;
    sym1.projectId = projectId;
    sym1.qualifiedName = "codelabe::engine::GitTracker::checkDocDrift";
    sym1.shortName = "checkDocDrift";
    sym1.kind = "method";
    sym1.bodyHash = "hash-1";
    dao.upsertFileGraph(projectId, sf1, {sym1}, {});

    // Second file with no parsed symbols (e.g. CMakeLists.txt) to verify file-only anchor behavior
    codelabe::core::SourceFile sf2;
    sf2.projectId = projectId;
    sf2.relPath = "CMakeLists.txt";
    sf2.language = "cmake";
    dao.upsertFileGraph(projectId, sf2, {}, {});

    codelabe::storage::VaultManager vault(ws.dir / "doc");
    vault.writeNoteMarkdown(
        "问题记录.md",
        "# 问题记录\n排查 `checkDocDrift` 与 `CMakeLists.txt` 以及无关词 `randomWord123`。\n"
    );
    REQUIRE(vault.scanAndSyncProject(projectId, "abc1234", dao) == 1);

    const auto anchors = dao.listAnchorsForProject(projectId);
    REQUIRE(anchors.size() == 2);

    codelabe::engine::GitTracker tracker;
    // File-only anchor ("file:CMakeLists.txt") must NOT be flagged as deleted symbol drift
    const auto drift = tracker.checkDocDrift(projectId, dao);
    REQUIRE(drift.empty());

    // Non-git temp workspace should return graceful DocDiffReport
    const auto diffReport = tracker.computeDiffForFiles(ws.dir.string(), {"src/engine/GitTracker.cpp"});
    REQUIRE_FALSE(diffReport.isGitRepo);
    REQUIRE_FALSE(diffReport.summary.empty());
}

TEST_CASE("VaultManager strictly normalizes Markdown paths and blocks path traversal", "[vault][security]") {
    using codelabe::storage::VaultManager;

    REQUIRE(VaultManager::normalizeNoteRelPath("主题/新笔记") == std::optional<std::string>("主题/新笔记.md"));
    REQUIRE(VaultManager::normalizeNoteRelPath("./开发记录\\log.MD") == std::optional<std::string>("开发记录/log.MD"));
    REQUIRE_FALSE(VaultManager::normalizeNoteRelPath("").has_value());
    REQUIRE_FALSE(VaultManager::normalizeNoteRelPath("../escape.md").has_value());
    REQUIRE_FALSE(VaultManager::normalizeNoteRelPath("a/../../escape.md").has_value());
    REQUIRE_FALSE(VaultManager::normalizeNoteRelPath("/etc/passwd.md").has_value());
    REQUIRE_FALSE(VaultManager::normalizeNoteRelPath("C:/secret.md").has_value());
    REQUIRE_FALSE(VaultManager::normalizeNoteRelPath("src/main.cpp").has_value());
    REQUIRE_FALSE(VaultManager::normalizeNoteRelPath(".env").has_value());

    TempWorkspace ws;
    VaultManager vault(ws.dir / "vault");
    REQUIRE_FALSE(vault.noteExists("主题/测试.md"));
    REQUIRE_NOTHROW(vault.writeNoteMarkdown("主题/测试", "# Title\nBody\n"));
    REQUIRE(vault.noteExists("主题/测试.md"));
    REQUIRE(vault.readNoteMarkdown("主题/测试.md").find("# Title") != std::string::npos);
    REQUIRE_THROWS(vault.writeNoteMarkdown("../outside.md", "blocked"));
    REQUIRE_THROWS(vault.writeNoteMarkdown("notes/hack.cpp", "blocked"));
}

TEST_CASE("ReleaseChecklistEngine::evaluate returns 100/100 pass report for a clean project", "[checklist][release]") {
    using namespace codelabe::engine;

    ChecklistInput input;
    input.projectName = "CodeLabe";
    input.checkedAtDate = "2026-04-02";

    codelabe::core::Note note;
    note.id = 1;
    note.mdRelPath = "交接.md";
    note.title = "交接";
    input.notes.push_back(note);

    codelabe::core::NoteAnchor cleanAnchor;
    cleanAnchor.id = 10;
    cleanAnchor.noteId = 1;
    cleanAnchor.anchoredQname = "codelabe::engine::GitTracker::checkDocDrift";
    cleanAnchor.isDrifted = false;
    input.anchors.push_back(cleanAnchor);

    codelabe::core::TaskItem doneTask;
    doneTask.id = 20;
    doneTask.title = "发布 v1.0";
    doneTask.status = "DONE";
    doneTask.progress = 100;
    doneTask.startDate = "2026-04-01";
    doneTask.dueDate = "2026-04-02";
    doneTask.gitTag = "v1.0";
    input.tasks.push_back(doneTask);

    const auto report = ReleaseChecklistEngine::evaluate(input);
    REQUIRE(report.healthScore == 100);
    REQUIRE(report.errorCount == 0);
    REQUIRE(report.warningCount == 0);
    REQUIRE(report.passCount == 4);

    const std::string md = ReleaseChecklistEngine::renderMarkdownReport(report);
    REQUIRE(md.find("100 / 100") != std::string::npos);
    REQUIRE(md.find("CodeLabe") != std::string::npos);
}

TEST_CASE("ReleaseChecklistEngine::evaluate detects drift, missed coupling, milestone blockers, and crash inbox", "[checklist][release]") {
    using namespace codelabe::engine;

    ChecklistInput input;
    input.projectName = "EngineCore";
    input.checkedAtDate = "2026-04-02";

    codelabe::core::Note note;
    note.id = 1;
    note.mdRelPath = "架构设计.md";
    note.title = "架构设计";
    input.notes.push_back(note);

    codelabe::core::NoteAnchor deletedAnchor;
    deletedAnchor.id = 11;
    deletedAnchor.noteId = 1;
    deletedAnchor.anchoredQname = "demo::RemovedFn";
    deletedAnchor.isDrifted = true;
    deletedAnchor.driftSummary = "目标符号已重命名或删除";
    input.anchors.push_back(deletedAnchor);

    codelabe::core::NoteAnchor modifiedAnchor;
    modifiedAnchor.id = 12;
    modifiedAnchor.noteId = 1;
    modifiedAnchor.anchoredQname = "demo::HotFn";
    modifiedAnchor.isDrifted = true;
    modifiedAnchor.driftSummary = "函数实现已修改";
    input.anchors.push_back(modifiedAnchor);

    input.recentChangedFiles = {"src/engine/GitTracker.cpp"};
    input.couplingPairs = {
        {"src/engine/GitTracker.cpp", "src/storage/VaultManager.cpp", 6, 0.78}
    };

    codelabe::core::TaskItem pred;
    pred.id = 1;
    pred.title = "核心重构";
    pred.status = "IN_PROGRESS";
    pred.progress = 60;
    pred.startDate = "2026-04-01";
    pred.dueDate = "2026-04-10";
    pred.gitTag = "v1.1";

    codelabe::core::TaskItem succ;
    succ.id = 2;
    succ.title = "回归验收";
    succ.status = "TODO";
    succ.progress = 0;
    succ.startDate = "2026-04-08"; // Earlier than pred.dueDate -> FS conflict!
    succ.dueDate = "2026-04-12";
    input.tasks = {pred, succ};
    input.dependencies = {{1, 2, "FS", 0}};

    codelabe::core::InboxItem crashItem;
    crashItem.id = 99;
    crashItem.itemType = "asan";
    crashItem.title = "Heap-use-after-free in parser";
    crashItem.isArchived = false;
    input.inboxItems.push_back(crashItem);

    const auto report = ReleaseChecklistEngine::evaluate(input);
    // Expected: 1 Error (deletedAnchor) + 1 Error (FS conflict) = 2 Errors
    // Expected: 1 Warning (modifiedAnchor) + 1 Warning (missed coupling) + 1 Warning (unfinished milestone) + 1 Warning (asan inbox) = 4 Warnings
    REQUIRE(report.errorCount == 2);
    REQUIRE(report.warningCount == 4);
    REQUIRE(report.passCount == 0);
    REQUIRE(report.healthScore < 60);

    const std::string md = ReleaseChecklistEngine::renderMarkdownReport(report);
    REQUIRE(md.find("demo::RemovedFn") != std::string::npos);
    REQUIRE(md.find("src/storage/VaultManager.cpp") != std::string::npos);
    REQUIRE(md.find("v1.1") != std::string::npos);
    REQUIRE(md.find("Heap-use-after-free") != std::string::npos);
}



