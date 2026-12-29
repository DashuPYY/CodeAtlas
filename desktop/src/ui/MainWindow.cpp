#include "ui/MainWindow.h"

#include "engine/ClusterEngine.h"
#include "engine/GitTracker.h"
#include "engine/TreeSitterParser.h"
#include "mcp/UndoCommands.h"
#include "platform/NativeWindow.h"

#include <QAction>
#include <QApplication>
#include <QFile>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QMetaObject>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <spdlog/spdlog.h>
#include <sstream>
#include <unordered_map>

namespace codelabe::ui {

namespace {

int64_t nowEpochSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

bool isCppOrCmakeFile(const std::filesystem::path& path) {
    const auto name = path.filename().string();
    if (name == "CMakeLists.txt") return true;
    const auto ext = path.extension().string();
    return ext == ".h" || ext == ".hpp" || ext == ".hh" ||
           ext == ".c" || ext == ".cc" || ext == ".cpp" || ext == ".cxx";
}

bool shouldSkipDirectory(const std::filesystem::path& dirName) {
    const auto s = dirName.string();
    return s == ".git" || s == "build" || s == "out" || s == "node_modules" ||
           s == "vcpkg_installed" || s == ".vs" || s == ".idea" || s == "dist";
}

std::string readSnippetFromFile(const std::filesystem::path& absPath, int startLine, int endLine) {
    std::ifstream ifs(absPath);
    if (!ifs.is_open()) {
        return {};
    }
    std::ostringstream oss;
    std::string line;
    int current = 0;
    const int begin = std::max(1, startLine - 2);
    const int finish = std::max(begin + 8, endLine + 2);
    while (std::getline(ifs, line)) {
        ++current;
        if (current >= begin && current <= finish) {
            oss << current << " | " << line << "\n";
        }
        if (current > finish) break;
    }
    return oss.str();
}

} // namespace

MainWindow::MainWindow(
    storage::GraphDao& dao,
    storage::VaultManager& vault,
    core::EventBus& eventBus,
    QUndoStack& undoStack,
    mcp::McpServer& mcpServer,
    QWidget* parent
)
    : QMainWindow(parent),
      dao_(dao),
      vault_(vault),
      eventBus_(eventBus),
      undoStack_(undoStack),
      mcpServer_(mcpServer) {
    setWindowTitle(QStringLiteral("CodeLabe（星盘） — 本地优先代码第二大脑"));
    resize(1440, 900);

    setupToolbar();
    setupCentralWorkspace();
    seedDemoProjectIfEmpty();
    applyTheme(false);

    fileEventSub_ = eventBus_.subscribe<core::FileChangedBatchEvent>(
        [this](const core::FileChangedBatchEvent& evt) {
            if (shuttingDown_.load()) return;
            bool relevant = false;
            for (const auto& rel : evt.relPaths) {
                const std::filesystem::path p(rel);
                if (isCppOrCmakeFile(p) || p.extension() == ".md") {
                    relevant = true;
                    break;
                }
            }
            if (!relevant) return;

            QMetaObject::invokeMethod(
                this,
                [this, evt]() {
                    if (shuttingDown_.load()) return;
                    statusBar()->showMessage(
                        QStringLiteral("检测到 %1 个源码/笔记变更，正在校验图谱与文档漂移...")
                            .arg(evt.relPaths.size()),
                        4000
                    );
                    if (evt.projectId == activeProjectId_) {
                        if (auto proj = dao_.findProjectById(activeProjectId_)) {
                            if (!proj->repoRootPath.empty() &&
                                std::filesystem::exists(proj->repoRootPath)) {
                                scanRepositoryAsync(QString::fromStdString(proj->repoRootPath));
                            }
                        }
                    }
                },
                Qt::QueuedConnection
            );
        }
    );

    graphEventSub_ = eventBus_.subscribe<core::GraphUpdatedEvent>(
        [this](const core::GraphUpdatedEvent& evt) {
            if (shuttingDown_.load()) return;
            QMetaObject::invokeMethod(
                this,
                [this, evt]() {
                    if (!shuttingDown_.load() && evt.projectId == activeProjectId_) {
                        refreshCurrentProjectViews();
                    }
                },
                Qt::QueuedConnection
            );
        }
    );

    connect(&mcpServer_, &mcp::McpServer::toolExecuted, this,
            [this](const QString& method, bool ok, const QString& summary) {
                statusBar()->showMessage(
                    QStringLiteral("MCP [%1] %2 — %3")
                        .arg(method, ok ? QStringLiteral("成功") : QStringLiteral("拒绝"), summary),
                    5000
                );
            });

    reloadAllData();
}

MainWindow::~MainWindow() {
    shuttingDown_.store(true);
    eventBus_.unsubscribe<core::FileChangedBatchEvent>(fileEventSub_);
    eventBus_.unsubscribe<core::GraphUpdatedEvent>(graphEventSub_);
    if (fileWatcher_) {
        fileWatcher_->stop();
    }
    if (activeScanFuture_.isRunning()) {
        activeScanFuture_.waitForFinished();
    }
}

void MainWindow::setupToolbar() {
    auto* tb = addToolBar(QStringLiteral("主工具栏"));
    tb->setMovable(false);
    tb->setIconSize(QSize(18, 18));

    auto* mindMapAction = tb->addAction(QStringLiteral("代码导图"));
    connect(mindMapAction, &QAction::triggered, this, [this]() {
        centerStack_->setCurrentIndex(0);
    });

    auto* pmAction = tb->addAction(QStringLiteral("项目管理"));
    connect(pmAction, &QAction::triggered, this, [this]() {
        centerStack_->setCurrentIndex(1);
    });

    tb->addSeparator();

    auto* scanRepoAction = tb->addAction(QStringLiteral("扫描本地仓库"));
    connect(scanRepoAction, &QAction::triggered, this, &MainWindow::onOpenRepositoryDialog);

    auto* inboxAction = tb->addAction(QStringLiteral("案头收集箱"));
    connect(inboxAction, &QAction::triggered, this, &MainWindow::onOpenInboxDialog);

    auto* inspectorAction = tb->addAction(QStringLiteral("检查器 (Space)"));
    connect(inspectorAction, &QAction::triggered, this, &MainWindow::onToggleInspector);

    tb->addSeparator();

    auto* undoAction = undoStack_.createUndoAction(this, QStringLiteral("撤销"));
    undoAction->setShortcut(QKeySequence::Undo);
    tb->addAction(undoAction);

    auto* redoAction = undoStack_.createRedoAction(this, QStringLiteral("重做"));
    redoAction->setShortcut(QKeySequence::Redo);
    tb->addAction(redoAction);

    tb->addSeparator();

    tb->addWidget(new QLabel(QStringLiteral(" 缩放层级: "), this));
    zoomCombo_ = new QComboBox(this);
    zoomCombo_->addItem(QStringLiteral("架构层 (集群)"), static_cast<int>(core::SemanticZoomTier::Architecture));
    zoomCombo_->addItem(QStringLiteral("模块层 (文件)"), static_cast<int>(core::SemanticZoomTier::Module));
    zoomCombo_->addItem(QStringLiteral("符号层 (函数/类)"), static_cast<int>(core::SemanticZoomTier::Symbol));
    zoomCombo_->setCurrentIndex(2);
    tb->addWidget(zoomCombo_);
    connect(zoomCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx < 0 || !mindMapView_) return;
        const auto tier = static_cast<core::SemanticZoomTier>(zoomCombo_->itemData(idx).toInt());
        mindMapView_->setSemanticTier(tier);
    });

    tb->addSeparator();

    tb->addWidget(new QLabel(QStringLiteral(" MCP 权限: "), this));
    mcpPermCombo_ = new QComboBox(this);
    mcpPermCombo_->addItem(QStringLiteral("关闭"), static_cast<int>(core::McpPermission::Off));
    mcpPermCombo_->addItem(QStringLiteral("只读 (默认)"), static_cast<int>(core::McpPermission::ReadOnly));
    mcpPermCombo_->addItem(QStringLiteral("可读写 (带撤销)"), static_cast<int>(core::McpPermission::ReadWrite));
    mcpPermCombo_->setCurrentIndex(1);
    tb->addWidget(mcpPermCombo_);
    connect(mcpPermCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx < 0) return;
        const auto perm = static_cast<core::McpPermission>(mcpPermCombo_->itemData(idx).toInt());
        mcpServer_.setPermission(perm);
        statusBar()->showMessage(
            QStringLiteral("本地 MCP (127.0.0.1:%1) 权限已切换为：%2")
                .arg(mcpServer_.serverPort())
                .arg(mcpPermCombo_->currentText()),
            3500
        );
    });

    tb->addSeparator();
    themeAction_ = tb->addAction(QStringLiteral("切换深色模式"));
    connect(themeAction_, &QAction::triggered, this, &MainWindow::onToggleTheme);
}

void MainWindow::setupCentralWorkspace() {
    mainSplitter_ = new QSplitter(Qt::Horizontal, this);

    // 1. Left Sidebar (Project switcher + FTS5 Search + Symbol / Drift Tree)
    auto* leftPane = new QWidget(mainSplitter_);
    auto* leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(8, 8, 8, 8);
    leftLayout->setSpacing(6);

    projectCombo_ = new QComboBox(leftPane);
    connect(projectCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onProjectComboChanged);
    leftLayout->addWidget(projectCombo_);

    searchInput_ = new QLineEdit(leftPane);
    searchInput_->setPlaceholderText(QStringLiteral("FTS5 全文检索符号 / 笔记 / 任务..."));
    connect(searchInput_, &QLineEdit::textChanged, this, &MainWindow::onSearchTextChanged);
    leftLayout->addWidget(searchInput_);

    symbolTree_ = new QTreeWidget(leftPane);
    symbolTree_->setHeaderLabel(QStringLiteral("符号与文档锚点目录"));
    symbolTree_->setAlternatingRowColors(true);
    connect(symbolTree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int) {
        if (!item) return;
        const int64_t canvasNodeId = item->data(0, Qt::UserRole).toLongLong();
        if (canvasNodeId > 0) {
            onNodeSelected(canvasNodeId);
        }
    });
    leftLayout->addWidget(symbolTree_, 1);

    // 2. Center Workspace (MindMapView + Project Management 4-Views)
    centerStack_ = new QStackedWidget(mainSplitter_);

    mindMapView_ = new MindMapView(centerStack_);
    connect(mindMapView_, &MindMapView::nodeSelected, this, &MainWindow::onNodeSelected);
    connect(mindMapView_, &MindMapView::nodePositionCommitted, this, &MainWindow::onNodePositionCommitted);
    connect(mindMapView_, &MindMapView::radialActionRequested, this, &MainWindow::onRadialAction);
    connect(mindMapView_, &MindMapView::toggleInspectorRequested, this, &MainWindow::onToggleInspector);
    connect(mindMapView_, &MindMapView::semanticTierChanged, this, [this](core::SemanticZoomTier tier) {
        const int idx = zoomCombo_->findData(static_cast<int>(tier));
        if (idx >= 0 && zoomCombo_->currentIndex() != idx) {
            QSignalBlocker blocker(zoomCombo_);
            zoomCombo_->setCurrentIndex(idx);
        }
    });
    centerStack_->addWidget(mindMapView_);

    pmTabs_ = new QTabWidget(centerStack_);
    projectCardsView_ = new ProjectCardsView(pmTabs_);
    connect(projectCardsView_, &ProjectCardsView::projectOpened, this, [this](int64_t projectId) {
        const int idx = projectCombo_->findData(QVariant::fromValue(projectId));
        if (idx >= 0) {
            projectCombo_->setCurrentIndex(idx);
        }
        centerStack_->setCurrentIndex(0);
    });
    kanbanView_ = new KanbanBoardView(pmTabs_);
    connect(kanbanView_, &KanbanBoardView::taskStatusChanged, this, &MainWindow::onTaskStatusChanged);

    ganttView_ = new GanttTimelineView(pmTabs_);

    wbsTable_ = new QTableWidget(pmTabs_);
    wbsTable_->setColumnCount(6);
    wbsTable_->setHorizontalHeaderLabels({
        QStringLiteral("任务标题"),
        QStringLiteral("状态"),
        QStringLiteral("进度"),
        QStringLiteral("排期"),
        QStringLiteral("Git 分支"),
        QStringLiteral("里程碑 Tag")
    });
    wbsTable_->horizontalHeader()->setStretchLastSection(true);
    wbsTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);

    pmTabs_->addTab(projectCardsView_, QStringLiteral("项目进度卡片"));
    pmTabs_->addTab(wbsTable_, QStringLiteral("WBS 任务表格"));
    pmTabs_->addTab(kanbanView_, QStringLiteral("状态看板"));
    pmTabs_->addTab(ganttView_, QStringLiteral("甘特图 (FS 冲突高亮)"));
    centerStack_->addWidget(pmTabs_);

    // 3. Right Collapsible Inspector (CodePreviewer + MarkdownEditor)
    inspectorTabs_ = new QTabWidget(mainSplitter_);
    codePreviewer_ = new CodePreviewer(inspectorTabs_);
    connect(codePreviewer_, &CodePreviewer::syncAnchorRequested, this, &MainWindow::onSyncCurrentAnchor);

    markdownEditor_ = new MarkdownEditor(inspectorTabs_);
    connect(markdownEditor_, &MarkdownEditor::saveRequested, this, &MainWindow::onSaveNote);
    connect(markdownEditor_, &MarkdownEditor::codeAnchorClicked, this, &MainWindow::onCodeAnchorClicked);

    inspectorTabs_->addTab(codePreviewer_, QStringLiteral("源码预览"));
    inspectorTabs_->addTab(markdownEditor_, QStringLiteral("Markdown 笔记"));

    mainSplitter_->addWidget(leftPane);
    mainSplitter_->addWidget(centerStack_);
    mainSplitter_->addWidget(inspectorTabs_);
    mainSplitter_->setStretchFactor(0, 1);
    mainSplitter_->setStretchFactor(1, 3);
    mainSplitter_->setStretchFactor(2, 2);
    mainSplitter_->setSizes({260, 780, 400});

    setCentralWidget(mainSplitter_);

    inboxDialog_ = new InboxDialog(this);
    connect(inboxDialog_, &InboxDialog::itemCaptured, this,
            [this](const QString& itemType, const QString& title, const QString& content) {
                core::InboxItem item;
                item.itemType = itemType.toStdString();
                item.title = title.toStdString();
                item.content = content.toStdString();
                item.suggestedProjId = activeProjectId_ > 0 ? std::optional<int64_t>(activeProjectId_) : std::nullopt;
                item.createdAt = nowEpochSeconds();
                dao_.insertInboxItem(item);
                inboxDialog_->setItems(dao_.listInboxItems(false));
                statusBar()->showMessage(QStringLiteral("已保存到案头收集箱"), 2500);
            });
    connect(inboxDialog_, &InboxDialog::pinToCanvasRequested, this, [this](int64_t inboxId) {
        if (activeProjectId_ <= 0) return;
        const auto items = dao_.listInboxItems(true);
        for (const auto& item : items) {
            if (item.id == inboxId) {
                core::CanvasNode card;
                card.projectId = activeProjectId_;
                card.boardName = "main";
                card.nodeType = "review_card";
                card.title = "[案头] " + item.title;
                card.stickyNote = item.content;
                card.colorHex = "#D97706";
                card.posX = 120.0 + static_cast<double>(currentCanvasNodes_.size() % 4) * 260.0;
                card.posY = 80.0 + static_cast<double>(currentCanvasNodes_.size() / 4) * 160.0;
                card.isPinned = true;
                undoStack_.push(new mcp::UpsertReviewCardCommand(
                    dao_, card, [this]() { refreshCurrentProjectViews(); }
                ));
                dao_.archiveInboxItem(inboxId, true);
                inboxDialog_->setItems(dao_.listInboxItems(false));
                break;
            }
        }
    });
}

void MainWindow::applyTheme(bool dark) {
    darkMode_ = dark;
    const QString path = dark ? QStringLiteral(":/resources/themes/dark.qss")
                              : QStringLiteral(":/resources/themes/light.qss");
    QFile file(path);
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qApp->setStyleSheet(QString::fromUtf8(file.readAll()));
    }
    platform::applyNativeTitleBarTheme(this, dark);
    if (themeAction_) {
        themeAction_->setText(dark ? QStringLiteral("切换浅色模式") : QStringLiteral("切换深色模式"));
    }
}

void MainWindow::seedDemoProjectIfEmpty() {
    if (!dao_.listProjects().empty()) {
        return;
    }

    const int64_t ts = nowEpochSeconds();
    core::Project proj;
    proj.name = "CodeLabe Engine (示例星盘)";
    proj.repoRootPath = std::filesystem::current_path().string();
    proj.vaultSubdir = "docs/codelabe";
    proj.stage = "核心开发";
    proj.progress = 72;
    proj.colorHex = "#2563EB";
    proj.lastIndexedOid = "seed-0000001";
    proj.createdAt = ts;
    proj.updatedAt = ts;
    const int64_t projectId = dao_.upsertProject(proj);

    core::SourceFile file;
    file.projectId = projectId;
    file.relPath = "src/engine/GitTracker.cpp";
    file.language = "cpp";
    file.fileSize = 4096;
    file.commitChurn = 14;
    file.lastModified = ts;

    core::Symbol s1;
    s1.projectId = projectId;
    s1.qualifiedName = "codelabe::engine::TreeSitterParser::parseCppSource";
    s1.shortName = "parseCppSource";
    s1.kind = "method";
    s1.signature = "ParseOutput parseCppSource(int64_t, int64_t, std::string_view)";
    s1.startLine = 42;
    s1.endLine = 115;
    s1.bodyHash = engine::TreeSitterParser::computeBodyHash("void parseCppSource() { /* ast */ }");

    core::Symbol s2;
    s2.projectId = projectId;
    s2.qualifiedName = "codelabe::engine::ClusterEngine::computeClustersAndGodNodes";
    s2.shortName = "computeClustersAndGodNodes";
    s2.kind = "method";
    s2.signature = "std::vector<ClusterSummary> computeClustersAndGodNodes(...)";
    s2.startLine = 18;
    s2.endLine = 112;
    s2.bodyHash = engine::TreeSitterParser::computeBodyHash("void computeClusters() { /* modularity */ }");

    core::Symbol s3;
    s3.projectId = projectId;
    s3.qualifiedName = "codelabe::engine::GitTracker::checkDocDrift";
    s3.shortName = "checkDocDrift";
    s3.kind = "method";
    s3.signature = "std::vector<DriftFinding> checkDocDrift(int64_t, GraphDao&)";
    s3.startLine = 104;
    s3.endLine = 152;
    s3.bodyHash = engine::TreeSitterParser::computeBodyHash("void checkDocDrift() { return compare(hash); }");

    dao_.upsertFileGraph(projectId, file, {s1, s2, s3}, {});

    auto symbols = dao_.listSymbols(projectId);
    if (symbols.size() >= 3) {
        std::vector<core::SymbolEdge> edges;
        edges.push_back({0, projectId, symbols[0].id, symbols[1].id, "CALLS", "EXTRACTED", "feeds AST", 1.0});
        edges.push_back({0, projectId, symbols[1].id, symbols[2].id, "CALLS", "EXTRACTED", "verifies hash", 1.0});
        dao_.replaceProjectEdges(projectId, edges);

        const auto persistedEdges = dao_.listSymbolEdges(projectId);
        engine::ClusterEngine clusterEngine;
        clusterEngine.computeClustersAndGodNodes(symbols, persistedEdges, 2);
        for (const auto& sym : symbols) {
            dao_.updateSymbolClusterAndDegrees(sym.id, sym.clusterId, sym.inDegree, sym.outDegree);
        }

        const double coords[3][2] = {{40.0, 120.0}, {360.0, 120.0}, {680.0, 120.0}};
        for (std::size_t i = 0; i < symbols.size() && i < 3; ++i) {
            core::CanvasNode node;
            node.projectId = projectId;
            node.boardName = "main";
            node.nodeType = "symbol";
            node.title = symbols[i].shortName;
            node.targetFileId = symbols[i].fileId;
            node.targetSymbolId = symbols[i].id;
            node.colorHex = i == 2 ? "#D97706" : "#2563EB";
            node.posX = coords[i][0];
            node.posY = coords[i][1];
            dao_.upsertCanvasNode(node);
        }

        const std::string demoNotePath = "architecture/doc_drift_spec.md";
        const std::string demoMd =
            "# 文档漂移巡检架构笔记\n\n"
            "当源码函数体归一化哈希与锚定值不一致时，星盘将自动标橙提醒。\n\n"
            "- 核心解析入口: code://codelabe::engine::TreeSitterParser::parseCppSource\n"
            "- 漂移巡检核心: code://codelabe::engine::GitTracker::checkDocDrift\n";
        vault_.writeNoteMarkdown(demoNotePath, demoMd);

        core::Note note;
        note.projectId = projectId;
        note.mdRelPath = demoNotePath;
        note.title = "文档漂移巡检架构笔记";
        note.updatedAt = ts;
        const int64_t noteId = dao_.upsertNote(note, demoMd);

        core::NoteAnchor driftedAnchor;
        driftedAnchor.noteId = noteId;
        driftedAnchor.symbolId = symbols[2].id;
        driftedAnchor.fileId = symbols[2].fileId;
        driftedAnchor.anchoredQname = symbols[2].qualifiedName;
        driftedAnchor.anchoredCommit = "seed-0000000";
        driftedAnchor.anchoredBodyHash = "stale-hash-0001";
        driftedAnchor.isDrifted = true;
        driftedAnchor.driftSummary = "函数体 AST 哈希已变更（示例漂移预警）";
        dao_.replaceNoteAnchors(noteId, {driftedAnchor});
    }

    const int64_t t1 = dao_.upsertTask({
        0, projectId, std::nullopt, "Tree-sitter C++20 增量解析管线",
        "DONE", 100, "2026-05-01", "2026-05-10", "feat/ast-pipeline", "v0.1.0", 1
    });
    const int64_t t2 = dao_.upsertTask({
        0, projectId, std::nullopt, "Qt 6 空间画布 + 贝塞尔边捆绑",
        "IN_PROGRESS", 75, "2026-05-08", "2026-05-20", "feat/qt-canvas", "", 2
    });
    dao_.upsertTask({
        0, projectId, std::nullopt, "127.0.0.1 MCP 本地协议权限隔离",
        "REVIEW", 90, "2026-05-21", "2026-05-28", "feat/local-mcp", "v0.2.0-rc1", 3
    });
    dao_.upsertTaskDependency({t1, t2, "FS", 0});

    dao_.insertInboxItem({
        0, "asan", "Heap-use-after-free in MindNodeItem::hoverLeaveEvent",
        "==18244==ERROR: AddressSanitizer: heap-use-after-free on scene clear.\n"
        "建议在 MindMapView::renderGraph 清空前先释放 itemByNodeId_ 映射。",
        "", projectId, false, ts
    });
}

void MainWindow::reloadAllData() {
    projects_ = dao_.listProjects();
    QSignalBlocker blocker(projectCombo_);
    projectCombo_->clear();
    for (const auto& proj : projects_) {
        projectCombo_->addItem(QString::fromStdString(proj.name), QVariant::fromValue(proj.id));
    }

    if (!projects_.empty()) {
        if (activeProjectId_ <= 0) {
            activeProjectId_ = projects_.front().id;
        }
        const int idx = projectCombo_->findData(QVariant::fromValue(activeProjectId_));
        if (idx >= 0) {
            projectCombo_->setCurrentIndex(idx);
        }
        refreshCurrentProjectViews();
    }
}

void MainWindow::refreshCurrentProjectViews() {
    if (activeProjectId_ <= 0) return;

    currentFiles_ = dao_.listSourceFiles(activeProjectId_);
    currentSymbols_ = dao_.listSymbols(activeProjectId_);
    currentEdges_ = dao_.listSymbolEdges(activeProjectId_);
    currentCanvasNodes_ = dao_.listCanvasNodes(activeProjectId_, "main");
    currentCanvasLinks_ = dao_.listCanvasLinks(activeProjectId_, "main");
    currentAnchors_ = dao_.listAnchorsForProject(activeProjectId_);

    mindMapView_->renderGraph(
        currentCanvasNodes_,
        currentSymbols_,
        currentEdges_,
        currentAnchors_,
        currentCanvasLinks_
    );
    populateSymbolTree(searchInput_ ? searchInput_->text() : QString{});

    // Update PM 4-views
    std::unordered_map<int64_t, int> driftedByProject;
    for (const auto& proj : projects_) {
        int drifted = 0;
        for (const auto& anchor : dao_.listAnchorsForProject(proj.id)) {
            if (anchor.isDrifted) ++drifted;
        }
        driftedByProject[proj.id] = drifted;
    }
    projectCardsView_->setProjects(projects_, driftedByProject);

    const auto tasks = dao_.listTasks(activeProjectId_);
    const auto deps = dao_.listTaskDependencies(activeProjectId_);
    kanbanView_->setTasks(tasks);
    ganttView_->setSchedule(tasks, deps);
    populateWbsTable(tasks);

    // Load first note into MarkdownEditor if present
    const auto notes = dao_.listNotes(activeProjectId_);
    if (!notes.empty()) {
        const auto md = vault_.readNoteMarkdown(notes.front().mdRelPath);
        markdownEditor_->loadNote(QString::fromStdString(notes.front().mdRelPath),
                                  QString::fromStdString(md));
    }

    if (auto proj = dao_.findProjectById(activeProjectId_)) {
        attachFileWatcherForProject(*proj);
    }

    int driftCount = 0;
    for (const auto& a : currentAnchors_) {
        if (a.isDrifted) ++driftCount;
    }
    statusBar()->showMessage(
        QStringLiteral("符号: %1 | 边: %2 | 漂移锚点: %3 | MCP 端口: 127.0.0.1:%4")
            .arg(currentSymbols_.size())
            .arg(currentEdges_.size())
            .arg(driftCount)
            .arg(mcpServer_.serverPort())
    );
}

void MainWindow::populateSymbolTree(const QString& filterQuery) {
    symbolTree_->clear();
    const QString needle = filterQuery.trimmed().toLower();

    auto* symbolsRoot = new QTreeWidgetItem(symbolTree_, {QStringLiteral("核心符号 (%1)").arg(currentSymbols_.size())});
    auto* driftedRoot = new QTreeWidgetItem(symbolTree_, {QStringLiteral("文档漂移预警")});

    std::unordered_map<int64_t, int64_t> canvasIdBySymbol;
    for (const auto& cn : currentCanvasNodes_) {
        if (cn.targetSymbolId.has_value()) {
            canvasIdBySymbol[*cn.targetSymbolId] = cn.id;
        }
    }

    for (const auto& sym : currentSymbols_) {
        const QString label = QString::fromStdString(sym.shortName + " (" + sym.kind + ")");
        if (!needle.isEmpty() &&
            !label.toLower().contains(needle) &&
            !QString::fromStdString(sym.qualifiedName).toLower().contains(needle)) {
            continue;
        }
        auto* item = new QTreeWidgetItem(symbolsRoot, {label});
        item->setToolTip(0, QString::fromStdString(sym.qualifiedName));
        if (auto it = canvasIdBySymbol.find(sym.id); it != canvasIdBySymbol.end()) {
            item->setData(0, Qt::UserRole, QVariant::fromValue(it->second));
        }
    }

    for (const auto& anchor : currentAnchors_) {
        if (!anchor.isDrifted) continue;
        const QString label = QStringLiteral("[漂移] %1").arg(QString::fromStdString(anchor.anchoredQname));
        if (!needle.isEmpty() && !label.toLower().contains(needle)) continue;
        auto* item = new QTreeWidgetItem(driftedRoot, {label});
        if (anchor.symbolId.has_value()) {
            if (auto it = canvasIdBySymbol.find(*anchor.symbolId); it != canvasIdBySymbol.end()) {
                item->setData(0, Qt::UserRole, QVariant::fromValue(it->second));
            }
        }
    }

    symbolTree_->expandAll();
}

void MainWindow::populateWbsTable(const std::vector<core::TaskItem>& tasks) {
    wbsTable_->setRowCount(static_cast<int>(tasks.size()));
    for (int row = 0; row < static_cast<int>(tasks.size()); ++row) {
        const auto& t = tasks[static_cast<std::size_t>(row)];
        wbsTable_->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(t.title)));
        wbsTable_->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(t.status)));
        wbsTable_->setItem(row, 2, new QTableWidgetItem(QStringLiteral("%1%").arg(t.progress)));
        wbsTable_->setItem(row, 3, new QTableWidgetItem(
            QString::fromStdString(t.startDate + " ~ " + t.dueDate)));
        wbsTable_->setItem(row, 4, new QTableWidgetItem(QString::fromStdString(t.gitBranch)));
        wbsTable_->setItem(row, 5, new QTableWidgetItem(QString::fromStdString(t.gitTag)));
    }
}

void MainWindow::attachFileWatcherForProject(const core::Project& project) {
    if (watchedProjectId_ == project.id && watchedRepoRoot_ == project.repoRootPath && fileWatcher_) {
        return;
    }
    if (fileWatcher_) {
        fileWatcher_->stop();
        fileWatcher_.reset();
    }
    watchedProjectId_ = 0;
    watchedRepoRoot_.clear();

    if (!project.repoRootPath.empty() && std::filesystem::is_directory(project.repoRootPath)) {
        fileWatcher_ = std::make_unique<engine::FileWatcher>(
            project.id, project.repoRootPath, eventBus_
        );
        fileWatcher_->start();
        watchedProjectId_ = project.id;
        watchedRepoRoot_ = project.repoRootPath;
    }
}

void MainWindow::scanRepositoryAsync(const QString& repoPath) {
    if (shuttingDown_.load()) return;

    // Prevent concurrent scan storms; coalesce rapid file saves into one follow-up pass
    if (scanInProgress_.exchange(true)) {
        std::lock_guard<std::mutex> lock(pendingScanMutex_);
        pendingScanRepoPath_ = repoPath;
        return;
    }

    const std::string rootStr = repoPath.toStdString();
    statusBar()->showMessage(QStringLiteral("正在后台解析仓库: %1 ...").arg(repoPath));

    activeScanFuture_ = QtConcurrent::run([this, rootStr]() {
        auto scheduleNextOrClear = [this]() {
            QString nextPath;
            {
                std::lock_guard<std::mutex> lock(pendingScanMutex_);
                nextPath = std::move(pendingScanRepoPath_);
                pendingScanRepoPath_.clear();
            }
            scanInProgress_.store(false);
            if (!nextPath.isEmpty() && !shuttingDown_.load()) {
                QMetaObject::invokeMethod(
                    this,
                    [this, nextPath]() {
                        if (!shuttingDown_.load()) {
                            scanRepositoryAsync(nextPath);
                        }
                    },
                    Qt::QueuedConnection
                );
            }
        };

        try {
            if (shuttingDown_.load()) {
                scheduleNextOrClear();
                return;
            }

            const std::filesystem::path root(rootStr);
            engine::GitTracker git;
            engine::TreeSitterParser parser;
            engine::ClusterEngine clusterEngine;

            const std::string headOid = git.resolveHeadOid(rootStr);
            const auto churnMap = git.computeRecentChurn(rootStr, 90);

            core::Project proj;
            proj.name = root.filename().string().empty() ? "Repository" : root.filename().string();
            proj.repoRootPath = rootStr;
            proj.vaultSubdir = "docs/codelabe";
            proj.stage = "开发中";
            proj.progress = 50;
            proj.colorHex = "#2563EB";
            proj.lastIndexedOid = headOid;
            proj.createdAt = nowEpochSeconds();
            proj.updatedAt = proj.createdAt;
            const int64_t projectId = dao_.upsertProject(proj);

            std::vector<std::pair<std::string, std::string>> allRawCalls;

            for (auto it = std::filesystem::recursive_directory_iterator(
                     root, std::filesystem::directory_options::skip_permission_denied);
                 it != std::filesystem::recursive_directory_iterator();
                 ++it) {
                if (shuttingDown_.load()) {
                    scheduleNextOrClear();
                    return;
                }
                if (it->is_directory() && shouldSkipDirectory(it->path().filename())) {
                    it.disable_recursion_pending();
                    continue;
                }
                if (!it->is_regular_file() || !isCppOrCmakeFile(it->path())) {
                    continue;
                }

                const auto relPath = std::filesystem::relative(it->path(), root).generic_string();
                core::SourceFile sf;
                sf.projectId = projectId;
                sf.relPath = relPath;
                sf.language = it->path().filename() == "CMakeLists.txt" ? "cmake" : "cpp";
                sf.fileSize = static_cast<int64_t>(it->file_size());
                sf.fsInode = platform::queryFileInode(it->path().string());
                sf.commitChurn = churnMap.contains(relPath) ? churnMap.at(relPath) : 0;
                sf.lastModified = nowEpochSeconds();

                const auto parsed = parser.parseFile(projectId, 0, it->path());
                dao_.upsertFileGraph(projectId, sf, parsed.symbols, {});
                allRawCalls.insert(allRawCalls.end(),
                                   parsed.rawCallPairs.begin(),
                                   parsed.rawCallPairs.end());
            }

            // Resolve raw call pairs to persisted symbol edges (no cross-container iterator comparison)
            auto symbols = dao_.listSymbols(projectId);
            std::unordered_map<std::string, int64_t> idByQname;
            std::unordered_map<std::string, int64_t> idByShortName;
            for (const auto& sym : symbols) {
                idByQname[sym.qualifiedName] = sym.id;
                idByShortName[sym.shortName] = sym.id;
            }

            std::vector<core::SymbolEdge> resolvedEdges;
            for (const auto& [callerQname, calleeName] : allRawCalls) {
                auto srcIt = idByQname.find(callerQname);
                if (srcIt == idByQname.end()) continue;

                int64_t dstId = 0;
                if (auto qIt = idByQname.find(calleeName); qIt != idByQname.end()) {
                    dstId = qIt->second;
                } else if (auto sIt = idByShortName.find(calleeName); sIt != idByShortName.end()) {
                    dstId = sIt->second;
                }

                if (dstId > 0 && srcIt->second != dstId) {
                    resolvedEdges.push_back({
                        0, projectId, srcIt->second, dstId,
                        "CALLS", "EXTRACTED", "", 1.0
                    });
                }
            }

            dao_.replaceProjectEdges(projectId, resolvedEdges);

            const auto edges = dao_.listSymbolEdges(projectId);
            clusterEngine.computeClustersAndGodNodes(symbols, edges, 5);
            for (const auto& sym : symbols) {
                dao_.updateSymbolClusterAndDegrees(sym.id, sym.clusterId, sym.inDegree, sym.outDegree);
            }

            // Place top symbols onto the spatial canvas if board is empty
            if (dao_.listCanvasNodes(projectId, "main").empty()) {
                const int cols = 5;
                const std::size_t limit = std::min<std::size_t>(symbols.size(), 60);
                for (std::size_t i = 0; i < limit; ++i) {
                    core::CanvasNode node;
                    node.projectId = projectId;
                    node.boardName = "main";
                    node.nodeType = "symbol";
                    node.title = symbols[i].shortName;
                    node.targetFileId = symbols[i].fileId;
                    node.targetSymbolId = symbols[i].id;
                    node.colorHex = (symbols[i].inDegree + symbols[i].outDegree >= 5)
                                        ? "#D97706"
                                        : "#2563EB";
                    node.posX = static_cast<double>(i % cols) * 280.0;
                    node.posY = static_cast<double>(i / cols) * 165.0;
                    dao_.upsertCanvasNode(node);
                }
            }

            vault_.scanAndSyncProject(projectId, headOid, dao_);
            git.checkDocDrift(projectId, dao_);
            dao_.updateProjectIndexedOid(projectId, headOid);

            if (!shuttingDown_.load()) {
                QMetaObject::invokeMethod(
                    this,
                    [this, projectId]() {
                        if (shuttingDown_.load()) return;
                        activeProjectId_ = projectId;
                        reloadAllData();
                        statusBar()->showMessage(QStringLiteral("仓库索引与漂移巡检已完成"), 4000);
                    },
                    Qt::QueuedConnection
                );
            }
        } catch (const std::exception& ex) {
            spdlog::error("Repository scan failed: {}", ex.what());
            const QString msg = QString::fromUtf8(ex.what());
            if (!shuttingDown_.load()) {
                QMetaObject::invokeMethod(
                    this,
                    [this, msg]() {
                        if (!shuttingDown_.load()) {
                            statusBar()->showMessage(QStringLiteral("仓库扫描失败: %1").arg(msg), 6000);
                        }
                    },
                    Qt::QueuedConnection
                );
            }
        }

        scheduleNextOrClear();
    });
}

void MainWindow::onProjectComboChanged(int index) {
    if (index < 0) return;
    activeProjectId_ = projectCombo_->itemData(index).toLongLong();
    refreshCurrentProjectViews();
}

void MainWindow::onSearchTextChanged(const QString& text) {
    populateSymbolTree(text);
    const auto trimmed = text.trimmed().toStdString();
    if (trimmed.size() >= 2) {
        const auto hits = dao_.searchFts(trimmed, 8);
        if (!hits.empty()) {
            statusBar()->showMessage(
                QStringLiteral("FTS5 命中 %1 条记录，首条: %2")
                    .arg(hits.size())
                    .arg(QString::fromStdString(hits.front().title)),
                3000
            );
        }
    }
}

void MainWindow::onNodeSelected(int64_t canvasNodeId) {
    if (canvasNodeId != selectedCanvasNodeId_ && selectedCanvasNodeId_ > 0) {
        previousSelectedCanvasNodeId_ = selectedCanvasNodeId_;
    }
    selectedCanvasNodeId_ = canvasNodeId;
    selectedAnchorId_ = 0;

    const core::CanvasNode* node = nullptr;
    for (const auto& cn : currentCanvasNodes_) {
        if (cn.id == canvasNodeId) {
            node = &cn;
            break;
        }
    }
    if (!node) return;

    if (node->targetSymbolId.has_value()) {
        for (const auto& sym : currentSymbols_) {
            if (sym.id == *node->targetSymbolId) {
                std::string filePath;
                if (auto proj = dao_.findProjectById(activeProjectId_)) {
                    for (const auto& sf : currentFiles_) {
                        if (sf.id == sym.fileId) {
                            filePath = (std::filesystem::path(proj->repoRootPath) / sf.relPath).string();
                            break;
                        }
                    }
                }

                bool drifted = false;
                for (const auto& anchor : currentAnchors_) {
                    if (anchor.symbolId.has_value() && *anchor.symbolId == sym.id) {
                        selectedAnchorId_ = anchor.id;
                        drifted = anchor.isDrifted;
                        break;
                    }
                }

                std::string snippet = readSnippetFromFile(filePath, sym.startLine, sym.endLine);
                if (snippet.empty()) {
                    snippet = sym.signature + "\n// Body Hash: " + sym.bodyHash +
                              "\n// In-Degree: " + std::to_string(sym.inDegree) +
                              " | Out-Degree: " + std::to_string(sym.outDegree);
                }

                codePreviewer_->showSourceSnippet(
                    QString::fromStdString(filePath),
                    QString::fromStdString(sym.qualifiedName),
                    QString::fromStdString(snippet),
                    sym.startLine,
                    sym.endLine,
                    QString::fromStdString(sym.bodyHash),
                    drifted
                );
                if (!inspectorTabs_->isVisible()) {
                    inspectorTabs_->setVisible(true);
                }
                inspectorTabs_->setCurrentWidget(codePreviewer_);
                return;
            }
        }
    } else if (!node->stickyNote.empty()) {
        codePreviewer_->showSourceSnippet(
            QStringLiteral("(画布卡片)"),
            QString::fromStdString(node->title),
            QString::fromStdString(node->stickyNote),
            1, 1, QStringLiteral("review-card"), false
        );
    }
}

void MainWindow::onNodePositionCommitted(int64_t canvasNodeId, double x, double y) {
    dao_.updateCanvasNodePosition(canvasNodeId, x, y);
}

void MainWindow::onRadialAction(const QString& actionId) {
    if (actionId == QLatin1String(RadialMenu::kActionAddSticky)) {
        core::CanvasNode card;
        card.projectId = activeProjectId_;
        card.boardName = "main";
        card.nodeType = "review_card";
        card.title = "人工审阅批注";
        card.stickyNote = "通过轮盘菜单快速创建的架构审阅卡片（支持 Ctrl+Z 撤销）。";
        card.colorHex = "#7C3AED";
        card.posX = 240.0 + static_cast<double>(currentCanvasNodes_.size() % 5) * 180.0;
        card.posY = 260.0;
        undoStack_.push(new mcp::UpsertReviewCardCommand(
            dao_, card, [this]() { refreshCurrentProjectViews(); }
        ));
    } else if (actionId == QLatin1String(RadialMenu::kActionConnectLink)) {
        int64_t srcId = previousSelectedCanvasNodeId_;
        int64_t dstId = selectedCanvasNodeId_;
        if ((srcId <= 0 || dstId <= 0 || srcId == dstId) && currentCanvasNodes_.size() >= 2) {
            srcId = currentCanvasNodes_[0].id;
            dstId = currentCanvasNodes_[1].id;
        }
        if (srcId > 0 && dstId > 0 && srcId != dstId) {
            core::CanvasLink link;
            link.projectId = activeProjectId_;
            link.boardName = "main";
            link.srcNodeId = srcId;
            link.dstNodeId = dstId;
            link.label = "人工业务连线";
            link.colorHex = "#7C3AED";
            link.isDashed = true;
            dao_.insertCanvasLink(link);
            refreshCurrentProjectViews();
            statusBar()->showMessage(QStringLiteral("已创建自定义虚线关联连线"), 3000);
        } else {
            statusBar()->showMessage(QStringLiteral("请先在画布上依次选中两个节点再关联连线"), 3500);
        }
    } else if (actionId == QLatin1String(RadialMenu::kActionToggleInspector)) {
        onToggleInspector();
    } else if (actionId == QLatin1String(RadialMenu::kActionCheckDrift)) {
        engine::GitTracker git;
        const auto findings = git.checkDocDrift(activeProjectId_, dao_);
        refreshCurrentProjectViews();
        statusBar()->showMessage(
            QStringLiteral("漂移巡检完成：发现 %1 处文档与源码哈希偏差").arg(findings.size()),
            4000
        );
    }
}

void MainWindow::onSyncCurrentAnchor() {
    if (selectedAnchorId_ <= 0) return;
    for (const auto& anchor : currentAnchors_) {
        if (anchor.id == selectedAnchorId_ && anchor.symbolId.has_value()) {
            for (const auto& sym : currentSymbols_) {
                if (sym.id == *anchor.symbolId) {
                    const auto proj = dao_.findProjectById(activeProjectId_);
                    const std::string oid = proj ? proj->lastIndexedOid : "";
                    dao_.syncAnchorHash(anchor.id, oid, sym.bodyHash);
                    refreshCurrentProjectViews();
                    onNodeSelected(selectedCanvasNodeId_);
                    statusBar()->showMessage(QStringLiteral("已确认文档与当前函数 AST 哈希同步"), 3500);
                    return;
                }
            }
        }
    }
}

void MainWindow::onSaveNote(const QString& mdRelPath, const QString& markdownText) {
    if (activeProjectId_ <= 0 || mdRelPath.isEmpty()) return;
    vault_.writeNoteMarkdown(mdRelPath.toStdString(), markdownText.toStdString());
    const auto proj = dao_.findProjectById(activeProjectId_);
    vault_.scanAndSyncProject(activeProjectId_, proj ? proj->lastIndexedOid : "", dao_);
    refreshCurrentProjectViews();
    statusBar()->showMessage(QStringLiteral("已保存笔记并更新 code:// 符号双向锚点"), 3000);
}

void MainWindow::onCodeAnchorClicked(const QString& qualifiedName) {
    const std::string target = qualifiedName.toStdString();
    for (const auto& sym : currentSymbols_) {
        if (sym.qualifiedName == target || sym.shortName == target) {
            for (const auto& cn : currentCanvasNodes_) {
                if (cn.targetSymbolId.has_value() && *cn.targetSymbolId == sym.id) {
                    centerStack_->setCurrentIndex(0);
                    onNodeSelected(cn.id);
                    return;
                }
            }
        }
    }
    statusBar()->showMessage(QStringLiteral("未在当前画布找到符号: %1").arg(qualifiedName), 3000);
}

void MainWindow::onTaskStatusChanged(int64_t taskId, const QString& newStatus) {
    const auto tasks = dao_.listTasks(activeProjectId_);
    for (auto task : tasks) {
        if (task.id == taskId) {
            task.status = newStatus.toStdString();
            if (task.status == "DONE") task.progress = 100;
            dao_.upsertTask(task);
            refreshCurrentProjectViews();
            return;
        }
    }
}

void MainWindow::onOpenRepositoryDialog() {
    const QString dir = QFileDialog::getExistingDirectory(
        this, QStringLiteral("选择本地 C++/CMake 代码仓库")
    );
    if (!dir.isEmpty()) {
        scanRepositoryAsync(dir);
    }
}

void MainWindow::onOpenInboxDialog() {
    inboxDialog_->setItems(dao_.listInboxItems(false));
    inboxDialog_->show();
    inboxDialog_->raise();
}

void MainWindow::onToggleTheme() {
    applyTheme(!darkMode_);
}

void MainWindow::onToggleInspector() {
    inspectorTabs_->setVisible(!inspectorTabs_->isVisible());
}

} // namespace codelabe::ui
