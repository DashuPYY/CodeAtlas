#include "ui/MainWindow.h"

#include "engine/ClusterEngine.h"
#include "engine/GitTracker.h"
#include "engine/ReleaseChecklistEngine.h"
#include "engine/TreeSitterParser.h"
#include "mcp/UndoCommands.h"
#include "platform/NativeWindow.h"
#include "ui/theme/ThemeEngine.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QShortcut>
#include <QSizePolicy>
#include <QStatusBar>
#include <QStringList>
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
#include <tuple>
#include <unordered_map>
#include <unordered_set>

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
    return ext == ".h" || ext == ".hpp" || ext == ".hh" || ext == ".hxx" ||
           ext == ".c" || ext == ".cc" || ext == ".cpp" || ext == ".cxx" ||
           ext == ".cmake";
}

bool shouldSkipDirectory(const std::filesystem::path& dirName) {
    const auto s = dirName.string();
    return s == ".git" || s == "build" || s == "out" || s == "node_modules" ||
           s == "vcpkg_installed" || s == ".vs" || s == ".idea" || s == "dist";
}

std::string stripScopePrefix(std::string_view name) {
    const auto pos = name.rfind("::");
    if (pos == std::string_view::npos) return std::string(name);
    return std::string(name.substr(pos + 2));
}

std::vector<core::SymbolEdge> resolveSymbolEdges(
    int64_t projectId,
    const std::vector<core::Symbol>& symbols,
    const std::vector<std::pair<std::string, std::string>>& rawCalls,
    const std::vector<std::pair<std::string, std::string>>& rawInherits
) {
    std::unordered_map<std::string, int64_t> idByQname;
    std::unordered_map<std::string, int64_t> idByShortName;
    std::unordered_map<std::string, int64_t> typeIdByQname;
    std::unordered_map<std::string, int64_t> typeIdByShortName;

    for (const auto& sym : symbols) {
        idByQname[sym.qualifiedName] = sym.id;
        idByShortName[sym.shortName] = sym.id;
        if (sym.kind == "class" || sym.kind == "struct") {
            typeIdByQname[sym.qualifiedName] = sym.id;
            typeIdByShortName[sym.shortName] = sym.id;
        }
    }

    std::vector<core::SymbolEdge> resolved;
    resolved.reserve(rawCalls.size() + rawInherits.size());

    for (const auto& [callerQname, calleeName] : rawCalls) {
        auto srcIt = idByQname.find(callerQname);
        if (srcIt == idByQname.end()) continue;

        int64_t dstId = 0;
        if (auto qIt = idByQname.find(calleeName); qIt != idByQname.end()) {
            dstId = qIt->second;
        } else if (auto sIt = idByShortName.find(calleeName); sIt != idByShortName.end()) {
            dstId = sIt->second;
        } else {
            const std::string shortCallee = stripScopePrefix(calleeName);
            if (auto sIt = idByShortName.find(shortCallee); sIt != idByShortName.end()) {
                dstId = sIt->second;
            }
        }

        if (dstId > 0 && srcIt->second != dstId) {
            resolved.push_back({
                0, projectId, srcIt->second, dstId,
                "CALLS", "EXTRACTED", "", 1.0
            });
        }
    }

    for (const auto& [derivedQname, rawBaseName] : rawInherits) {
        auto srcIt = typeIdByQname.find(derivedQname);
        if (srcIt == typeIdByQname.end()) {
            srcIt = idByQname.find(derivedQname);
            if (srcIt == idByQname.end()) continue;
        }

        const std::string baseClean = engine::TreeSitterParser::stripTemplateArgs(rawBaseName);
        int64_t dstId = 0;
        if (auto qIt = typeIdByQname.find(baseClean); qIt != typeIdByQname.end()) {
            dstId = qIt->second;
        } else if (auto sIt = typeIdByShortName.find(baseClean); sIt != typeIdByShortName.end()) {
            dstId = sIt->second;
        } else {
            const std::string baseShort = stripScopePrefix(baseClean);
            if (auto sIt = typeIdByShortName.find(baseShort); sIt != typeIdByShortName.end()) {
                dstId = sIt->second;
            }
        }

        if (dstId > 0 && srcIt->second != dstId) {
            resolved.push_back({
                0, projectId, srcIt->second, dstId,
                "INHERITS", "EXTRACTED", "inherits", 1.2
            });
        }
    }

    return resolved;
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
      mcpServer_(mcpServer),
      defaultVaultRoot_(vault.root()) {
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
                        QStringLiteral("检测到 %1 个源码/笔记变更，正在执行单文件增量解析...")
                            .arg(evt.relPaths.size()),
                        4000
                    );
                    if (evt.projectId == activeProjectId_) {
                        updateChangedFilesAsync(evt.projectId, evt.relPaths);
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
    clangdClient_.stop();
    if (activeScanFuture_.isRunning()) {
        activeScanFuture_.waitForFinished();
    }
    if (activeLspFuture_.isRunning()) {
        activeLspFuture_.waitForFinished();
    }
    if (activeDiffFuture_.isRunning()) {
        activeDiffFuture_.waitForFinished();
    }
    if (activeTimelineFuture_.isRunning()) {
        activeTimelineFuture_.waitForFinished();
    }
    if (activeChecklistFuture_.isRunning()) {
        activeChecklistFuture_.waitForFinished();
    }
}

void MainWindow::setupToolbar() {
    auto* tb = addToolBar(QStringLiteral("主工具栏"));
    tb->setMovable(false);
    tb->setFloatable(false);
    tb->setIconSize(QSize(17, 17));
    tb->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    auto* modeGroup = new QActionGroup(this);
    modeGroup->setExclusive(true);

    mindMapAction_ = tb->addAction(QStringLiteral("代码导图"));
    mindMapAction_->setCheckable(true);
    mindMapAction_->setChecked(true);
    modeGroup->addAction(mindMapAction_);
    connect(mindMapAction_, &QAction::triggered, this, [this]() {
        centerStack_->setCurrentIndex(0);
    });

    pmAction_ = tb->addAction(QStringLiteral("项目管理"));
    pmAction_->setCheckable(true);
    modeGroup->addAction(pmAction_);
    connect(pmAction_, &QAction::triggered, this, [this]() {
        centerStack_->setCurrentIndex(1);
    });

    tb->addSeparator();

    scanRepoAction_ = tb->addAction(QStringLiteral("扫描仓库"));
    connect(scanRepoAction_, &QAction::triggered, this, &MainWindow::onOpenRepositoryDialog);

    autoLayoutAction_ = tb->addAction(QStringLiteral("整理布局"));
    autoLayoutAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L));
    autoLayoutAction_->setToolTip(QStringLiteral("按集群分层拓扑自动整理画布节点位置 (Ctrl+Shift+L)"));
    connect(autoLayoutAction_, &QAction::triggered, this, &MainWindow::onAutoLayoutRequested);

    checklistAction_ = tb->addAction(QStringLiteral("发布巡检"));
    checklistAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    checklistAction_->setToolTip(QStringLiteral("发布/交接前一键巡检：Doc-Drift、高耦合漏改、里程碑卡点与收集箱 (Ctrl+Shift+C)"));
    connect(checklistAction_, &QAction::triggered, this, &MainWindow::onRunReleaseChecklist);

    inboxAction_ = tb->addAction(QStringLiteral("案头收集箱"));
    connect(inboxAction_, &QAction::triggered, this, &MainWindow::onOpenInboxDialog);

    inspectorAction_ = tb->addAction(QStringLiteral("检查器"));
    inspectorAction_->setCheckable(true);
    inspectorAction_->setChecked(true);
    inspectorAction_->setToolTip(QStringLiteral("切换源码与笔记侧栏 (Space)"));
    connect(inspectorAction_, &QAction::triggered, this, &MainWindow::onToggleInspector);

    tb->addSeparator();

    undoAction_ = undoStack_.createUndoAction(this, QStringLiteral("撤销"));
    undoAction_->setShortcut(QKeySequence::Undo);
    tb->addAction(undoAction_);

    redoAction_ = undoStack_.createRedoAction(this, QStringLiteral("重做"));
    redoAction_->setShortcut(QKeySequence::Redo);
    tb->addAction(redoAction_);

    tb->addSeparator();

    auto* zoomLabel = new QLabel(QStringLiteral(" 缩放: "), this);
    zoomLabel->setProperty("muted", true);
    tb->addWidget(zoomLabel);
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

    // Right-align MCP controls and theme toggle
    auto* spacer = new QWidget(this);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(spacer);

    auto* mcpLabel = new QLabel(QStringLiteral("MCP: "), this);
    mcpLabel->setProperty("muted", true);
    tb->addWidget(mcpLabel);
    mcpPermCombo_ = new QComboBox(this);
    mcpPermCombo_->addItem(QStringLiteral("关闭"), static_cast<int>(core::McpPermission::Off));
    mcpPermCombo_->addItem(QStringLiteral("只读"), static_cast<int>(core::McpPermission::ReadOnly));
    mcpPermCombo_->addItem(QStringLiteral("可读写"), static_cast<int>(core::McpPermission::ReadWrite));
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
    themeAction_ = tb->addAction(QStringLiteral("深色"));
    connect(themeAction_, &QAction::triggered, this, &MainWindow::onToggleTheme);
}

void MainWindow::setupCentralWorkspace() {
    mainSplitter_ = new QSplitter(Qt::Horizontal, this);
    mainSplitter_->setHandleWidth(1);

    // 1. Left Sidebar (Project switcher + FTS5 Search + Symbol / Drift Tree)
    auto* leftPane = new QFrame(mainSplitter_);
    leftPane->setProperty("sidebarPane", true);
    auto* leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(12, 12, 12, 12);
    leftLayout->setSpacing(8);

    auto* projHeading = new QLabel(QStringLiteral("当前仓库"), leftPane);
    projHeading->setProperty("sectionTitle", true);
    leftLayout->addWidget(projHeading);

    projectCombo_ = new QComboBox(leftPane);
    connect(projectCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onProjectComboChanged);
    leftLayout->addWidget(projectCombo_);

    searchInput_ = new QLineEdit(leftPane);
    searchInput_->setPlaceholderText(QStringLiteral("FTS5 检索符号 / 笔记 / 任务..."));
    searchInput_->setClearButtonEnabled(true);
    connect(searchInput_, &QLineEdit::textChanged, this, &MainWindow::onSearchTextChanged);
    leftLayout->addWidget(searchInput_);

    leftTabs_ = new QTabWidget(leftPane);

    // Tab 0: Knowledge Base (doc/) nested folder tree
    auto* docTab = new QWidget(leftTabs_);
    auto* docLayout = new QVBoxLayout(docTab);
    docLayout->setContentsMargins(0, 6, 0, 0);
    docLayout->setSpacing(6);

    auto* docBtnRow = new QHBoxLayout();
    docBtnRow->setSpacing(6);
    auto* newDocBtn = new QPushButton(QStringLiteral("新建文档"), docTab);
    newDocBtn->setProperty("primary", true);
    newDocBtn->setToolTip(QStringLiteral("在当前知识库目录中新建 .md 笔记（支持自动绑定当前选中代码符号）"));
    connect(newDocBtn, &QPushButton::clicked, this, &MainWindow::onCreateNewNote);
    docBtnRow->addWidget(newDocBtn);

    auto* pickVaultBtn = new QPushButton(QStringLiteral("关联目录..."), docTab);
    pickVaultBtn->setToolTip(QStringLiteral("选择已有 doc/ 或 Obsidian 知识库文件夹（无需改动现有 .md 文件）"));
    connect(pickVaultBtn, &QPushButton::clicked, this, &MainWindow::onSelectVaultDirectory);
    docBtnRow->addWidget(pickVaultBtn, 1);

    auto* rescanVaultBtn = new QPushButton(QStringLiteral("刷新"), docTab);
    rescanVaultBtn->setToolTip(QStringLiteral("重新扫描知识库并自动匹配源码锚点与文档漂移"));
    connect(rescanVaultBtn, &QPushButton::clicked, this, &MainWindow::onRescanVaultRequested);
    docBtnRow->addWidget(rescanVaultBtn);
    docLayout->addLayout(docBtnRow);

    vaultPathLabel_ = new QLabel(QStringLiteral("知识库: 未关联"), docTab);
    vaultPathLabel_->setProperty("muted", true);
    vaultPathLabel_->setWordWrap(true);
    docLayout->addWidget(vaultPathLabel_);

    docTree_ = new QTreeWidget(docTab);
    docTree_->setHeaderHidden(true);
    docTree_->setAlternatingRowColors(true);
    docTree_->setIndentation(16);
    connect(docTree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int) {
        if (!item) return;
        const QString relPath = item->data(0, Qt::UserRole).toString();
        if (!relPath.isEmpty()) {
            onNoteSelected(relPath);
        }
    });
    docLayout->addWidget(docTree_, 1);

    // Tab 1: Symbol & Drift directory
    symbolTree_ = new QTreeWidget(leftTabs_);
    symbolTree_->setHeaderHidden(true);
    symbolTree_->setAlternatingRowColors(true);
    symbolTree_->setIndentation(16);
    connect(symbolTree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int) {
        if (!item) return;
        const int64_t canvasNodeId = item->data(0, Qt::UserRole).toLongLong();
        if (canvasNodeId > 0) {
            centerStack_->setCurrentIndex(0);
            mindMapView_->focusNode(canvasNodeId);
            onNodeSelected(canvasNodeId);
        }
    });

    leftTabs_->addTab(docTab, QStringLiteral("知识库 (doc)"));
    leftTabs_->addTab(symbolTree_, QStringLiteral("符号目录"));
    leftLayout->addWidget(leftTabs_, 1);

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

    timelineView_ = new ActivityTimelineView(pmTabs_);
    connect(timelineView_, &ActivityTimelineView::windowChanged, this, [this](int daysWindow) {
        refreshTimelineAsync(daysWindow);
    });
    connect(timelineView_, &ActivityTimelineView::refreshRequested, this, [this]() {
        if (timelineView_) {
            refreshTimelineAsync(timelineView_->selectedDaysWindow());
        }
    });
    connect(timelineView_, &ActivityTimelineView::noteActivated, this, &MainWindow::onNoteSelected);
    connect(timelineView_, &ActivityTimelineView::exportSummaryRequested, this,
            [this](const QString& relPath, const QString& markdownContent) {
                writeExportedNoteToVault(relPath, markdownContent, false);
            });

    pmTabs_->addTab(projectCardsView_, QStringLiteral("项目进度卡片"));
    pmTabs_->addTab(wbsTable_, QStringLiteral("WBS 任务表格"));
    pmTabs_->addTab(kanbanView_, QStringLiteral("状态看板"));
    pmTabs_->addTab(ganttView_, QStringLiteral("甘特图 (FS 冲突高亮)"));
    pmTabs_->addTab(timelineView_, QStringLiteral("动态时间线"));
    centerStack_->addWidget(pmTabs_);

    auto* canvasFindShortcut = new QShortcut(QKeySequence::Find, this);
    connect(canvasFindShortcut, &QShortcut::activated, this, [this]() {
        if (centerStack_) centerStack_->setCurrentIndex(0);
        if (mindMapAction_) mindMapAction_->setChecked(true);
        if (mindMapView_) mindMapView_->openCanvasSearch();
    });

    // 3. Right Collapsible Inspector (CodePreviewer + MarkdownEditor/DocDiffView vertical split)
    inspectorTabs_ = new QTabWidget(mainSplitter_);
    codePreviewer_ = new CodePreviewer(inspectorTabs_);
    connect(codePreviewer_, &CodePreviewer::syncAnchorRequested, this, &MainWindow::onSyncCurrentAnchor);
    connect(codePreviewer_, &CodePreviewer::typeHierarchyRequested, this, &MainWindow::onQueryTypeHierarchyRequested);

    noteDiffSplitter_ = new QSplitter(Qt::Vertical, inspectorTabs_);
    noteDiffSplitter_->setHandleWidth(2);

    markdownEditor_ = new MarkdownEditor(noteDiffSplitter_);
    connect(markdownEditor_, &MarkdownEditor::saveRequested, this, &MainWindow::onSaveNote);
    connect(markdownEditor_, &MarkdownEditor::codeAnchorClicked, this, &MainWindow::onCodeAnchorClicked);

    docDiffView_ = new DocDiffView(noteDiffSplitter_);
    connect(docDiffView_, &DocDiffView::refreshRequested, this, &MainWindow::onRefreshActiveDocDiff);

    noteDiffSplitter_->addWidget(markdownEditor_);
    noteDiffSplitter_->addWidget(docDiffView_);
    noteDiffSplitter_->setStretchFactor(0, 3);
    noteDiffSplitter_->setStretchFactor(1, 2);
    noteDiffSplitter_->setSizes({440, 320});

    inspectorTabs_->addTab(codePreviewer_, QStringLiteral("源码预览"));
    inspectorTabs_->addTab(noteDiffSplitter_, QStringLiteral("知识库与 Diff"));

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
    checklistDialog_ = new ReleaseChecklistDialog(this);
    connect(checklistDialog_, &ReleaseChecklistDialog::rerunRequested, this, &MainWindow::onRunReleaseChecklist);
    connect(checklistDialog_, &ReleaseChecklistDialog::openNoteRequested, this, &MainWindow::onNoteSelected);
    connect(checklistDialog_, &ReleaseChecklistDialog::focusSymbolRequested, this, &MainWindow::onCodeAnchorClicked);
    connect(checklistDialog_, &ReleaseChecklistDialog::openGanttRequested, this, [this]() {
        if (centerStack_) centerStack_->setCurrentIndex(1);
        if (pmAction_) pmAction_->setChecked(true);
        if (pmTabs_ && ganttView_) pmTabs_->setCurrentWidget(ganttView_);
    });
    connect(checklistDialog_, &ReleaseChecklistDialog::exportHandoverRequested, this,
            [this](const QString& relPath, const QString& markdownContent, bool appendMode) {
                writeExportedNoteToVault(relPath, markdownContent, appendMode);
            });
}

void MainWindow::applyTheme(bool dark) {
    darkMode_ = dark;
    const ThemePalette palette = ThemeEngine::applyTheme(*qApp, this, dark);
    refreshToolbarIcons(palette);

    if (mindMapView_) mindMapView_->applyTheme(palette);
    if (ganttView_) ganttView_->applyTheme(palette);
    if (timelineView_) timelineView_->applyTheme(palette);
    if (codePreviewer_) codePreviewer_->applyTheme(palette);
    if (docDiffView_) docDiffView_->applyTheme(palette);
    if (checklistDialog_) checklistDialog_->applyTheme(palette);

    if (themeAction_) {
        themeAction_->setText(dark ? QStringLiteral("浅色") : QStringLiteral("深色"));
    }
}

void MainWindow::refreshToolbarIcons(const ThemePalette& palette) {
    const QColor iconColor = palette.iconDefault;
    if (mindMapAction_) mindMapAction_->setIcon(ThemeEngine::tintedSvgIcon(":/resources/icons/mindmap.svg", iconColor));
    if (pmAction_) pmAction_->setIcon(ThemeEngine::tintedSvgIcon(":/resources/icons/projects.svg", iconColor));
    if (scanRepoAction_) scanRepoAction_->setIcon(ThemeEngine::tintedSvgIcon(":/resources/icons/folder_scan.svg", iconColor));
    if (autoLayoutAction_) autoLayoutAction_->setIcon(ThemeEngine::tintedSvgIcon(":/resources/icons/layout.svg", iconColor));
    if (checklistAction_) checklistAction_->setIcon(ThemeEngine::tintedSvgIcon(":/resources/icons/checklist.svg", iconColor));
    if (inboxAction_) inboxAction_->setIcon(ThemeEngine::tintedSvgIcon(":/resources/icons/inbox.svg", iconColor));
    if (inspectorAction_) inspectorAction_->setIcon(ThemeEngine::tintedSvgIcon(":/resources/icons/sidebar_right.svg", iconColor));
    if (undoAction_) undoAction_->setIcon(ThemeEngine::tintedSvgIcon(":/resources/icons/undo.svg", iconColor));
    if (redoAction_) redoAction_->setIcon(ThemeEngine::tintedSvgIcon(":/resources/icons/redo.svg", iconColor));
    if (themeAction_) {
        themeAction_->setIcon(ThemeEngine::tintedSvgIcon(
            palette.isDark ? ":/resources/icons/sun.svg" : ":/resources/icons/moon.svg",
            palette.iconAccent
        ));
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
        edges.push_back({0, projectId, symbols[0].id, symbols[2].id, "TEMPORAL_COUPLE", "INFERRED", "共变 6次 (75%)", 0.75});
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

        const std::string demoNotePath = "主题/文档漂移巡检.md";
        const std::string demoMd =
            "---\n"
            "bind_files:\n"
            "  - src/engine/GitTracker.cpp\n"
            "---\n\n"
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

        core::NoteAnchor parseAnchor;
        parseAnchor.noteId = noteId;
        parseAnchor.symbolId = symbols[0].id;
        parseAnchor.fileId = symbols[0].fileId;
        parseAnchor.anchoredQname = symbols[0].qualifiedName;
        parseAnchor.anchoredCommit = "seed-0000001";
        parseAnchor.anchoredBodyHash = symbols[0].bodyHash;
        parseAnchor.isDrifted = false;

        core::NoteAnchor driftedAnchor;
        driftedAnchor.noteId = noteId;
        driftedAnchor.symbolId = symbols[2].id;
        driftedAnchor.fileId = symbols[2].fileId;
        driftedAnchor.anchoredQname = symbols[2].qualifiedName;
        driftedAnchor.anchoredCommit = "seed-0000000";
        driftedAnchor.anchoredBodyHash = "stale-hash-0001";
        driftedAnchor.isDrifted = true;
        driftedAnchor.driftSummary = "函数体 AST 哈希已变更（示例漂移预警）";
        dao_.replaceNoteAnchors(noteId, {parseAnchor, driftedAnchor});

        const std::string devLogPath = "开发记录/AST解析与集群布局.md";
        const std::string devLogMd =
            "# AST 解析与集群布局演进\n\n"
            "无需手写 `code://` 链接，直接引用代码文件名或符号名即可自动圈出范围：\n\n"
            "- 入口解析：`parseCppSource`（位于 `src/engine/GitTracker.cpp` 示例模块）\n"
            "- 集群与热点计算：`computeClustersAndGodNodes`\n";
        vault_.writeNoteMarkdown(devLogPath, devLogMd);

        core::Note devNote;
        devNote.projectId = projectId;
        devNote.mdRelPath = devLogPath;
        devNote.title = "AST 解析与集群布局演进";
        devNote.updatedAt = ts;
        const int64_t devNoteId = dao_.upsertNote(devNote, devLogMd);

        core::NoteAnchor a0;
        a0.noteId = devNoteId;
        a0.symbolId = symbols[0].id;
        a0.fileId = symbols[0].fileId;
        a0.anchoredQname = symbols[0].qualifiedName;
        a0.anchoredCommit = "seed-0000001";
        a0.anchoredBodyHash = symbols[0].bodyHash;

        core::NoteAnchor a1;
        a1.noteId = devNoteId;
        a1.symbolId = symbols[1].id;
        a1.fileId = symbols[1].fileId;
        a1.anchoredQname = symbols[1].qualifiedName;
        a1.anchoredCommit = "seed-0000001";
        a1.anchoredBodyHash = symbols[1].bodyHash;
        dao_.replaceNoteAnchors(devNoteId, {a0, a1});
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

    if (auto proj = dao_.findProjectById(activeProjectId_)) {
        syncVaultRootForProject(*proj);
        attachFileWatcherForProject(*proj);
    }

    currentFiles_ = dao_.listSourceFiles(activeProjectId_);
    currentSymbols_ = dao_.listSymbols(activeProjectId_);
    currentEdges_ = dao_.listSymbolEdges(activeProjectId_);
    currentCanvasNodes_ = dao_.listCanvasNodes(activeProjectId_, "main");
    currentCanvasLinks_ = dao_.listCanvasLinks(activeProjectId_, "main");
    currentNotes_ = dao_.listNotes(activeProjectId_);
    currentAnchors_ = dao_.listAnchorsForProject(activeProjectId_);

    mindMapView_->renderGraph(
        currentCanvasNodes_,
        currentSymbols_,
        currentEdges_,
        currentAnchors_,
        currentCanvasLinks_,
        currentFiles_
    );
    const QString filterText = searchInput_ ? searchInput_->text() : QString{};
    populateDocTree(filterText);
    populateSymbolTree(filterText);

    // Update PM 5-views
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
    if (timelineView_) {
        refreshTimelineAsync(timelineView_->selectedDaysWindow());
    }

    // Keep currently active note loaded if still present, otherwise preview first note
    if (!currentNotes_.empty()) {
        QString targetRel = selectedNoteRelPath_;
        bool foundSelected = false;
        for (const auto& n : currentNotes_) {
            if (QString::fromStdString(n.mdRelPath) == targetRel) {
                foundSelected = true;
                break;
            }
        }
        if (!foundSelected) {
            targetRel = QString::fromStdString(currentNotes_.front().mdRelPath);
            selectedNoteRelPath_ = targetRel;
        }
        const auto md = vault_.readNoteMarkdown(targetRel.toStdString());
        markdownEditor_->loadNote(targetRel, QString::fromStdString(md));
    } else if (docDiffView_) {
        selectedNoteRelPath_.clear();
        docDiffView_->clearView();
    }

    int driftCount = 0;
    for (const auto& a : currentAnchors_) {
        if (a.isDrifted) ++driftCount;
    }
    statusBar()->showMessage(
        QStringLiteral("符号: %1 | 边: %2 | 文档: %3 | 漂移锚点: %4 | MCP: 127.0.0.1:%5")
            .arg(currentSymbols_.size())
            .arg(currentEdges_.size())
            .arg(currentNotes_.size())
            .arg(driftCount)
            .arg(mcpServer_.serverPort())
    );
}

void MainWindow::syncVaultRootForProject(const core::Project& project) {
    std::error_code ec;
    std::filesystem::path chosen = defaultVaultRoot_;

    if (!project.vaultSubdir.empty()) {
        std::filesystem::path configured(project.vaultSubdir);
        if (configured.is_absolute() && std::filesystem::is_directory(configured, ec)) {
            chosen = configured;
        } else if (!project.repoRootPath.empty()) {
            const std::filesystem::path repo(project.repoRootPath);
            if (std::filesystem::is_directory(repo / configured, ec)) {
                chosen = repo / configured;
            } else if (std::filesystem::is_directory(repo / "doc", ec)) {
                chosen = repo / "doc";
            } else if (std::filesystem::is_directory(repo / "docs", ec)) {
                chosen = repo / "docs";
            }
        }
    } else if (!project.repoRootPath.empty()) {
        const std::filesystem::path repo(project.repoRootPath);
        if (std::filesystem::is_directory(repo / "doc", ec)) {
            chosen = repo / "doc";
        } else if (std::filesystem::is_directory(repo / "docs", ec)) {
            chosen = repo / "docs";
        }
    }

    vault_.setRoot(chosen);
    if (vaultPathLabel_) {
        vaultPathLabel_->setText(
            QStringLiteral("目录: %1").arg(QString::fromStdString(chosen.generic_string()))
        );
        vaultPathLabel_->setToolTip(QString::fromStdString(chosen.string()));
    }
}

void MainWindow::populateDocTree(const QString& filterQuery) {
    if (!docTree_) return;
    docTree_->clear();

    const QString needle = filterQuery.trimmed().toLower();

    std::unordered_map<int64_t, int> anchorCountByNote;
    std::unordered_map<int64_t, int> driftCountByNote;
    for (const auto& a : currentAnchors_) {
        anchorCountByNote[a.noteId] += 1;
        if (a.isDrifted) {
            driftCountByNote[a.noteId] += 1;
        }
    }

    // Sort notes so nested folders appear cleanly before root files (like VS Code / Obsidian)
    std::vector<const core::Note*> sorted;
    sorted.reserve(currentNotes_.size());
    for (const auto& n : currentNotes_) {
        sorted.push_back(&n);
    }
    std::sort(sorted.begin(), sorted.end(), [](const core::Note* a, const core::Note* b) {
        const bool aHasDir = a->mdRelPath.find('/') != std::string::npos;
        const bool bHasDir = b->mdRelPath.find('/') != std::string::npos;
        if (aHasDir != bHasDir) return aHasDir > bHasDir;
        return a->mdRelPath < b->mdRelPath;
    });

    std::unordered_map<std::string, QTreeWidgetItem*> folderItems;
    auto ensureFolder = [&](const QStringList& dirParts) -> QTreeWidgetItem* {
        QTreeWidgetItem* parent = nullptr;
        std::string key;
        for (const QString& part : dirParts) {
            if (!key.empty()) key.push_back('/');
            key += part.toStdString();
            auto it = folderItems.find(key);
            if (it != folderItems.end()) {
                parent = it->second;
                continue;
            }
            auto* folderItem = parent
                ? new QTreeWidgetItem(parent, {part})
                : new QTreeWidgetItem(docTree_, {part});
            QFont f = folderItem->font(0);
            f.setBold(true);
            folderItem->setFont(0, f);
            folderItem->setData(0, Qt::UserRole + 1, QString::fromStdString(key));
            folderItems[key] = folderItem;
            parent = folderItem;
        }
        return parent;
    };

    int visibleCount = 0;
    for (const core::Note* note : sorted) {
        const QString relPath = QString::fromStdString(note->mdRelPath);
        const QString title = QString::fromStdString(note->title);
        if (!needle.isEmpty() &&
            !relPath.toLower().contains(needle) &&
            !title.toLower().contains(needle)) {
            continue;
        }

        const QStringList segments = relPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (segments.isEmpty()) continue;

        QTreeWidgetItem* parentFolder = nullptr;
        if (segments.size() > 1) {
            parentFolder = ensureFolder(segments.mid(0, segments.size() - 1));
        }

        const int boundCount = anchorCountByNote[note->id];
        const int driftedCount = driftCountByNote[note->id];
        QString label = segments.last();
        if (boundCount > 0) {
            label += QStringLiteral("  (%1)").arg(boundCount);
        }
        if (driftedCount > 0) {
            label += QStringLiteral(" [漂移]");
        }

        auto* noteItem = parentFolder
            ? new QTreeWidgetItem(parentFolder, {label})
            : new QTreeWidgetItem(docTree_, {label});
        noteItem->setData(0, Qt::UserRole, relPath);
        noteItem->setToolTip(
            0,
            QStringLiteral("%1\n标题: %2\n已关联代码锚点: %3%4")
                .arg(relPath, title)
                .arg(boundCount)
                .arg(driftedCount > 0 ? QStringLiteral("\n含 %1 处漂移预警").arg(driftedCount) : QString{})
        );
        if (driftedCount > 0) {
            noteItem->setForeground(0, QColor("#D97706"));
        }
        if (relPath == selectedNoteRelPath_) {
            noteItem->setSelected(true);
        }
        ++visibleCount;
    }

    if (visibleCount == 0) {
        auto* emptyItem = new QTreeWidgetItem(
            docTree_,
            {QStringLiteral("未发现 .md 文档 — 点击上方“关联目录...”选择 doc/ 文件夹")}
        );
        emptyItem->setFlags(Qt::NoItemFlags);
    } else {
        docTree_->expandAll();
    }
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

    // Prevent concurrent scan storms; coalesce rapid requests into one follow-up pass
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
            int64_t nextIncProjectId = 0;
            std::vector<std::string> nextIncPaths;
            {
                std::lock_guard<std::mutex> lock(pendingScanMutex_);
                nextPath = std::move(pendingScanRepoPath_);
                pendingScanRepoPath_.clear();
                if (nextPath.isEmpty() && !pendingIncrementalPaths_.empty()) {
                    nextIncProjectId = pendingIncrementalProjectId_;
                    nextIncPaths = std::move(pendingIncrementalPaths_);
                    pendingIncrementalPaths_.clear();
                    pendingIncrementalProjectId_ = 0;
                }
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
            } else if (nextIncProjectId > 0 && !nextIncPaths.empty() && !shuttingDown_.load()) {
                QMetaObject::invokeMethod(
                    this,
                    [this, nextIncProjectId, nextIncPaths = std::move(nextIncPaths)]() mutable {
                        if (!shuttingDown_.load()) {
                            updateChangedFilesAsync(nextIncProjectId, std::move(nextIncPaths));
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
            std::error_code vaultEc;
            if (std::filesystem::is_directory(root / "doc", vaultEc)) {
                proj.vaultSubdir = "doc";
            } else if (std::filesystem::is_directory(root / "docs", vaultEc)) {
                proj.vaultSubdir = "docs";
            } else {
                proj.vaultSubdir = "docs/codelabe";
            }
            proj.stage = "开发中";
            proj.progress = 50;
            proj.colorHex = "#2563EB";
            proj.lastIndexedOid = headOid;
            proj.createdAt = nowEpochSeconds();
            proj.updatedAt = proj.createdAt;
            const int64_t projectId = dao_.upsertProject(proj);

            if (std::filesystem::is_directory(root / proj.vaultSubdir, vaultEc)) {
                vault_.setRoot(root / proj.vaultSubdir);
            }

            std::vector<std::pair<std::string, std::string>> allRawCalls;
            std::vector<std::pair<std::string, std::string>> allRawInherits;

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
                sf.language = (it->path().filename() == "CMakeLists.txt" || it->path().extension() == ".cmake")
                    ? "cmake"
                    : "cpp";
                sf.fileSize = static_cast<int64_t>(it->file_size());
                sf.fsInode = platform::queryFileInode(it->path().string());
                sf.commitChurn = churnMap.contains(relPath) ? churnMap.at(relPath) : 0;
                sf.lastModified = nowEpochSeconds();

                const auto parsed = parser.parseFile(projectId, 0, it->path());
                const int64_t fileId = dao_.upsertFileGraph(projectId, sf, parsed.symbols, {});
                dao_.relinkReferencesForFile(projectId, fileId);
                allRawCalls.insert(allRawCalls.end(),
                                   parsed.rawCallPairs.begin(),
                                   parsed.rawCallPairs.end());
                allRawInherits.insert(allRawInherits.end(),
                                      parsed.rawInheritPairs.begin(),
                                      parsed.rawInheritPairs.end());
            }

            // Resolve CALLS + INHERITS pairs, plus Git temporal co-change coupling edges
            auto symbols = dao_.listSymbols(projectId);
            auto resolvedEdges = resolveSymbolEdges(projectId, symbols, allRawCalls, allRawInherits);

            const auto sourceFiles = dao_.listSourceFiles(projectId);
            std::unordered_map<std::string, int64_t> fileIdByRelPath;
            for (const auto& sf : sourceFiles) {
                fileIdByRelPath[sf.relPath] = sf.id;
            }
            std::unordered_map<int64_t, int64_t> repSymbolByFileId;
            for (const auto& sym : symbols) {
                auto it = repSymbolByFileId.find(sym.fileId);
                if (it == repSymbolByFileId.end() || sym.kind == "class" || sym.kind == "struct") {
                    repSymbolByFileId[sym.fileId] = sym.id;
                }
            }

            const auto temporalPairs = git.computeTemporalCoupling(rootStr, 90, 0.55);
            int temporalEdgeCount = 0;
            for (const auto& tp : temporalPairs) {
                auto fA = fileIdByRelPath.find(tp.fileA);
                auto fB = fileIdByRelPath.find(tp.fileB);
                if (fA == fileIdByRelPath.end() || fB == fileIdByRelPath.end()) continue;
                auto sA = repSymbolByFileId.find(fA->second);
                auto sB = repSymbolByFileId.find(fB->second);
                if (sA == repSymbolByFileId.end() || sB == repSymbolByFileId.end()) continue;
                if (sA->second == sB->second) continue;

                const int pct = static_cast<int>(std::round(tp.couplingWeight * 100.0));
                resolvedEdges.push_back({
                    0,
                    projectId,
                    sA->second,
                    sB->second,
                    "TEMPORAL_COUPLE",
                    "INFERRED",
                    "共变 " + std::to_string(tp.coChangeCount) + "次 (" + std::to_string(pct) + "%)",
                    tp.couplingWeight
                });
                ++temporalEdgeCount;
            }

            dao_.replaceProjectEdges(projectId, resolvedEdges);

            const auto edges = dao_.listSymbolEdges(projectId);
            clusterEngine.computeClustersAndGodNodes(symbols, edges, 5);
            for (const auto& sym : symbols) {
                dao_.updateSymbolClusterAndDegrees(sym.id, sym.clusterId, sym.inDegree, sym.outDegree);
            }

            // Place top architectural symbols onto the spatial canvas with cluster-layered auto-layout
            if (dao_.listCanvasNodes(projectId, "main").empty() && !symbols.empty()) {
                std::vector<const core::Symbol*> ranked;
                ranked.reserve(symbols.size());
                for (const auto& s : symbols) ranked.push_back(&s);
                std::stable_sort(ranked.begin(), ranked.end(), [](const core::Symbol* a, const core::Symbol* b) {
                    const int scoreA = (a->inDegree + a->outDegree) * 10 + ((a->kind == "class" || a->kind == "struct") ? 5 : 0);
                    const int scoreB = (b->inDegree + b->outDegree) * 10 + ((b->kind == "class" || b->kind == "struct") ? 5 : 0);
                    return scoreA > scoreB;
                });

                const std::size_t limit = std::min<std::size_t>(ranked.size(), 60);
                for (std::size_t i = 0; i < limit; ++i) {
                    const auto* sym = ranked[i];
                    core::CanvasNode node;
                    node.projectId = projectId;
                    node.boardName = "main";
                    node.nodeType = "symbol";
                    node.title = sym->shortName;
                    node.targetFileId = sym->fileId;
                    node.targetSymbolId = sym->id;
                    node.colorHex = (sym->inDegree + sym->outDegree >= 5)
                                        ? "#D97706"
                                        : ((sym->kind == "class" || sym->kind == "struct") ? "#0D9488" : "#2563EB");
                    dao_.upsertCanvasNode(node);
                }

                const auto createdNodes = dao_.listCanvasNodes(projectId, "main");
                const auto layout = clusterEngine.computeAutoLayout(createdNodes, symbols, edges);
                std::vector<std::tuple<int64_t, double, double>> batch;
                batch.reserve(layout.size());
                for (const auto& [nodeId, pt] : layout) {
                    batch.emplace_back(nodeId, pt.x, pt.y);
                }
                dao_.updateCanvasNodePositionsBatch(batch);
            }

            vault_.scanAndSyncProject(projectId, headOid, dao_);
            git.checkDocDrift(projectId, dao_);
            dao_.updateProjectIndexedOid(projectId, headOid);

            if (!shuttingDown_.load()) {
                QMetaObject::invokeMethod(
                    this,
                    [this, projectId, temporalEdgeCount]() {
                        if (shuttingDown_.load()) return;
                        activeProjectId_ = projectId;
                        reloadAllData();
                        if (mindMapView_) {
                            mindMapView_->fitGraphInView();
                        }
                        statusBar()->showMessage(
                            QStringLiteral("仓库索引已完成（含继承链与 %1 条 Git 时间耦合边），已自动整理画布布局")
                                .arg(temporalEdgeCount),
                            5000
                        );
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

void MainWindow::updateChangedFilesAsync(int64_t projectId, std::vector<std::string> relPaths) {
    if (shuttingDown_.load() || projectId <= 0 || relPaths.empty()) return;

    if (scanInProgress_.exchange(true)) {
        std::lock_guard<std::mutex> lock(pendingScanMutex_);
        pendingIncrementalProjectId_ = projectId;
        pendingIncrementalPaths_.insert(
            pendingIncrementalPaths_.end(), relPaths.begin(), relPaths.end()
        );
        return;
    }

    activeScanFuture_ = QtConcurrent::run([this, projectId, relPaths = std::move(relPaths)]() {
        auto scheduleNextOrClear = [this]() {
            QString nextPath;
            int64_t nextIncProjectId = 0;
            std::vector<std::string> nextIncPaths;
            {
                std::lock_guard<std::mutex> lock(pendingScanMutex_);
                nextPath = std::move(pendingScanRepoPath_);
                pendingScanRepoPath_.clear();
                if (nextPath.isEmpty() && !pendingIncrementalPaths_.empty()) {
                    nextIncProjectId = pendingIncrementalProjectId_;
                    nextIncPaths = std::move(pendingIncrementalPaths_);
                    pendingIncrementalPaths_.clear();
                    pendingIncrementalProjectId_ = 0;
                }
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
            } else if (nextIncProjectId > 0 && !nextIncPaths.empty() && !shuttingDown_.load()) {
                QMetaObject::invokeMethod(
                    this,
                    [this, nextIncProjectId, nextIncPaths = std::move(nextIncPaths)]() mutable {
                        if (!shuttingDown_.load()) {
                            updateChangedFilesAsync(nextIncProjectId, std::move(nextIncPaths));
                        }
                    },
                    Qt::QueuedConnection
                );
            }
        };

        try {
            const auto t0 = std::chrono::steady_clock::now();
            const auto proj = dao_.findProjectById(projectId);
            if (!proj.has_value() || proj->repoRootPath.empty() ||
                !std::filesystem::exists(proj->repoRootPath)) {
                scheduleNextOrClear();
                return;
            }

            const std::filesystem::path root(proj->repoRootPath);
            engine::GitTracker git;
            engine::TreeSitterParser parser;
            engine::ClusterEngine clusterEngine;

            std::unordered_set<std::string> uniquePaths(relPaths.begin(), relPaths.end());
            std::vector<std::pair<std::string, std::string>> deltaCalls;
            std::vector<std::pair<std::string, std::string>> deltaInherits;
            int updatedCodeFiles = 0;
            bool markdownChanged = false;

            for (const auto& rawRel : uniquePaths) {
                if (shuttingDown_.load()) {
                    scheduleNextOrClear();
                    return;
                }
                std::filesystem::path rel(rawRel);
                const std::string genericRel = rel.generic_string();
                if (rel.extension() == ".md") {
                    markdownChanged = true;
                    continue;
                }
                if (!isCppOrCmakeFile(rel)) {
                    continue;
                }

                const std::filesystem::path absPath = root / rel;
                std::error_code ec;
                if (!std::filesystem::is_regular_file(absPath, ec)) {
                    dao_.deleteSourceFile(projectId, genericRel);
                    ++updatedCodeFiles;
                    continue;
                }

                core::SourceFile sf;
                sf.projectId = projectId;
                sf.relPath = genericRel;
                sf.language = (absPath.filename() == "CMakeLists.txt" || absPath.extension() == ".cmake")
                    ? "cmake"
                    : "cpp";
                sf.fileSize = static_cast<int64_t>(std::filesystem::file_size(absPath, ec));
                sf.fsInode = platform::queryFileInode(absPath.string());
                sf.lastModified = nowEpochSeconds();

                const auto parsed = parser.parseFile(projectId, 0, absPath);
                const int64_t fileId = dao_.upsertFileGraph(projectId, sf, parsed.symbols, {});
                dao_.relinkReferencesForFile(projectId, fileId);
                dao_.deleteStaticOutgoingEdgesForFile(projectId, fileId);
                deltaCalls.insert(deltaCalls.end(),
                                  parsed.rawCallPairs.begin(),
                                  parsed.rawCallPairs.end());
                deltaInherits.insert(deltaInherits.end(),
                                     parsed.rawInheritPairs.begin(),
                                     parsed.rawInheritPairs.end());
                ++updatedCodeFiles;
            }

            const std::string headOid = git.resolveHeadOid(proj->repoRootPath);
            if (updatedCodeFiles > 0) {
                auto symbols = dao_.listSymbols(projectId);
                const auto deltaEdges = resolveSymbolEdges(projectId, symbols, deltaCalls, deltaInherits);
                dao_.upsertSymbolEdges(projectId, deltaEdges);

                const auto allEdges = dao_.listSymbolEdges(projectId);
                clusterEngine.computeClustersAndGodNodes(symbols, allEdges, 5);
                for (const auto& sym : symbols) {
                    dao_.updateSymbolClusterAndDegrees(sym.id, sym.clusterId, sym.inDegree, sym.outDegree);
                }
            }

            if (markdownChanged) {
                vault_.scanAndSyncProject(projectId, headOid, dao_);
            }
            const auto driftFindings = git.checkDocDrift(projectId, dao_);
            dao_.updateProjectIndexedOid(projectId, headOid);

            const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0
            ).count();

            if (!shuttingDown_.load()) {
                QMetaObject::invokeMethod(
                    this,
                    [this, projectId, updatedCodeFiles, markdownChanged, elapsedMs, driftCount = driftFindings.size()]() {
                        if (shuttingDown_.load()) return;
                        if (projectId == activeProjectId_) {
                            refreshCurrentProjectViews();
                            if (selectedCanvasNodeId_ > 0) {
                                onNodeSelected(selectedCanvasNodeId_);
                            }
                        }
                        statusBar()->showMessage(
                            QStringLiteral("增量更新完成：%1 个源码文件%2，漂移 %3 处（%4 ms）")
                                .arg(updatedCodeFiles)
                                .arg(markdownChanged ? QStringLiteral(" + 笔记") : QString{})
                                .arg(driftCount)
                                .arg(elapsedMs),
                            4500
                        );
                    },
                    Qt::QueuedConnection
                );
            }
        } catch (const std::exception& ex) {
            spdlog::error("Incremental update failed: {}", ex.what());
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
    populateDocTree(text);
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
    selectedSymbolId_ = 0;
    selectedAnchorId_ = 0;

    const core::CanvasNode* node = nullptr;
    for (const auto& cn : currentCanvasNodes_) {
        if (cn.id == canvasNodeId) {
            node = &cn;
            break;
        }
    }
    if (!node) return;

    if (mindMapView_) {
        const auto impact = mindMapView_->highlightImpactChain(canvasNodeId, 2);
        statusBar()->showMessage(
            QStringLiteral("影响链 [%1]：上游 %2 · 下游 %3 · 隐形共变 %4（点击画布空白或按 Esc 清除高亮）")
                .arg(QString::fromStdString(node->title))
                .arg(impact.upstreamCount)
                .arg(impact.downstreamCount)
                .arg(impact.temporalCount),
            5000
        );
    }

    if (node->targetSymbolId.has_value()) {
        for (const auto& sym : currentSymbols_) {
            if (sym.id == *node->targetSymbolId) {
                selectedSymbolId_ = sym.id;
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

void MainWindow::onQueryTypeHierarchyRequested() {
    if (shuttingDown_.load() || activeProjectId_ <= 0 || selectedSymbolId_ <= 0) {
        codePreviewer_->setTypeHierarchySummary(
            QStringLiteral("请先在画布或目录中选中一个 C++ 类 / 结构体符号"), true
        );
        return;
    }
    if (lspInProgress_.exchange(true)) {
        statusBar()->showMessage(QStringLiteral("clangd 正在解析上一条继承链请求，请稍候..."), 2500);
        return;
    }

    const int64_t projectId = activeProjectId_;
    const int64_t targetSymId = selectedSymbolId_;
    const auto proj = dao_.findProjectById(projectId);
    if (!proj.has_value() || proj->repoRootPath.empty()) {
        lspInProgress_.store(false);
        return;
    }

    core::Symbol targetSym;
    bool foundSym = false;
    for (const auto& s : currentSymbols_) {
        if (s.id == targetSymId) {
            targetSym = s;
            foundSym = true;
            break;
        }
    }
    if (!foundSym) {
        lspInProgress_.store(false);
        return;
    }

    std::string absFilePath;
    for (const auto& sf : currentFiles_) {
        if (sf.id == targetSym.fileId) {
            absFilePath = (std::filesystem::path(proj->repoRootPath) / sf.relPath).string();
            break;
        }
    }
    if (absFilePath.empty() || !std::filesystem::exists(absFilePath)) {
        lspInProgress_.store(false);
        codePreviewer_->setTypeHierarchySummary(
            QStringLiteral("当前符号对应的源文件不在本地磁盘（示例符号需先扫描真实仓库）"), true
        );
        return;
    }

    codePreviewer_->setTypeHierarchySummary(
        QStringLiteral("正在按需拉起本地 clangd LSP 解析 %1 的继承链...")
            .arg(QString::fromStdString(targetSym.shortName)),
        false
    );

    const std::string repoRoot = proj->repoRootPath;
    activeLspFuture_ = QtConcurrent::run([this, projectId, repoRoot, absFilePath, targetSym]() {
        auto resetGuard = [this]() { lspInProgress_.store(false); };

        if (shuttingDown_.load()) {
            resetGuard();
            return;
        }

        if (!clangdClient_.start(repoRoot)) {
            const QString err = QString::fromStdString(clangdClient_.lastError());
            if (!shuttingDown_.load()) {
                QMetaObject::invokeMethod(
                    this,
                    [this, err]() {
                        if (!shuttingDown_.load()) {
                            codePreviewer_->setTypeHierarchySummary(
                                QStringLiteral("clangd 启动失败：%1").arg(err), true
                            );
                        }
                    },
                    Qt::QueuedConnection
                );
            }
            resetGuard();
            return;
        }

        const auto res = clangdClient_.queryTypeHierarchy(
            absFilePath,
            std::max(0, targetSym.startLine - 1),
            0,
            targetSym.shortName
        );

        int syncedEdges = 0;
        if (res.ok && (!res.supertypes.empty() || !res.subtypes.empty())) {
            const auto symbols = dao_.listSymbols(projectId);
            std::unordered_map<std::string, int64_t> idByQname;
            std::unordered_map<std::string, int64_t> idByShortName;
            for (const auto& s : symbols) {
                idByQname[s.qualifiedName] = s.id;
                if (s.kind == "class" || s.kind == "struct") {
                    idByShortName[s.shortName] = s.id;
                }
            }

            auto matchSymbolId = [&](const engine::LspTypeHierarchyItem& item) -> int64_t {
                const std::string cleanName = engine::TreeSitterParser::stripTemplateArgs(item.name);
                if (!item.detail.empty()) {
                    const std::string combined = item.detail + "::" + cleanName;
                    if (auto it = idByQname.find(combined); it != idByQname.end()) return it->second;
                }
                if (auto it = idByQname.find(cleanName); it != idByQname.end()) return it->second;
                if (auto it = idByShortName.find(cleanName); it != idByShortName.end()) return it->second;
                return 0;
            };

            std::vector<core::SymbolEdge> lspEdges;
            for (const auto& superItem : res.supertypes) {
                if (const int64_t baseId = matchSymbolId(superItem); baseId > 0 && baseId != targetSym.id) {
                    lspEdges.push_back({
                        0, projectId, targetSym.id, baseId,
                        "INHERITS", "LSP_CLANGD", "clangd inherits", 1.5
                    });
                }
            }
            for (const auto& subItem : res.subtypes) {
                if (const int64_t subId = matchSymbolId(subItem); subId > 0 && subId != targetSym.id) {
                    lspEdges.push_back({
                        0, projectId, subId, targetSym.id,
                        "INHERITS", "LSP_CLANGD", "clangd inherits", 1.5
                    });
                }
            }
            if (!lspEdges.empty()) {
                dao_.upsertSymbolEdges(projectId, lspEdges);
                syncedEdges = static_cast<int>(lspEdges.size());
            }
        }

        QString summary;
        bool isErr = !res.ok;
        if (!res.ok) {
            summary = QStringLiteral("clangd 查询失败：%1").arg(QString::fromStdString(res.errorMessage));
        } else if (res.supertypes.empty() && res.subtypes.empty()) {
            summary = res.errorMessage.empty()
                ? QStringLiteral("clangd 继承链：未发现基类或派生类")
                : QString::fromStdString(res.errorMessage);
        } else {
            QStringList superNames;
            for (const auto& item : res.supertypes) {
                superNames << QString::fromStdString(item.name);
            }
            QStringList subNames;
            for (const auto& item : res.subtypes) {
                subNames << QString::fromStdString(item.name);
            }
            summary = QStringLiteral("clangd 继承链 | 基类: %1 | 派生类: %2 | 已同步 %3 条 INHERITS 边")
                .arg(superNames.isEmpty() ? QStringLiteral("无") : superNames.join(", "))
                .arg(subNames.isEmpty() ? QStringLiteral("无") : subNames.join(", "))
                .arg(syncedEdges);
        }

        if (!shuttingDown_.load()) {
            QMetaObject::invokeMethod(
                this,
                [this, summary, isErr, syncedEdges]() {
                    if (shuttingDown_.load()) return;
                    if (syncedEdges > 0) {
                        refreshCurrentProjectViews();
                    }
                    codePreviewer_->setTypeHierarchySummary(summary, isErr);
                    statusBar()->showMessage(summary, 5000);
                },
                Qt::QueuedConnection
            );
        }

        resetGuard();
    });
}

void MainWindow::onNoteSelected(const QString& mdRelPath) {
    if (activeProjectId_ <= 0 || mdRelPath.isEmpty()) return;
    selectedNoteRelPath_ = mdRelPath;

    const std::string relStr = mdRelPath.toStdString();
    const std::string mdText = vault_.readNoteMarkdown(relStr);
    markdownEditor_->loadNote(mdRelPath, QString::fromStdString(mdText));

    if (!inspectorTabs_->isVisible()) {
        inspectorTabs_->setVisible(true);
        if (inspectorAction_) {
            QSignalBlocker blocker(inspectorAction_);
            inspectorAction_->setChecked(true);
        }
    }
    inspectorTabs_->setCurrentWidget(noteDiffSplitter_);

    const core::Note* targetNote = nullptr;
    for (const auto& n : currentNotes_) {
        if (n.mdRelPath == relStr) {
            targetNote = &n;
            break;
        }
    }

    std::unordered_map<int64_t, std::string> relPathByFileId;
    for (const auto& sf : currentFiles_) {
        relPathByFileId[sf.id] = sf.relPath;
    }
    std::unordered_map<int64_t, int64_t> fileIdBySymbolId;
    for (const auto& sym : currentSymbols_) {
        fileIdBySymbolId[sym.id] = sym.fileId;
    }

    std::unordered_set<int64_t> boundSymbolIds;
    std::unordered_set<int64_t> explicitFileScopeIds;
    std::unordered_set<int64_t> boundFileIds;
    std::unordered_set<int64_t> driftedSymbolIds;
    std::string sinceCommitOid;

    if (targetNote) {
        for (const auto& anchor : currentAnchors_) {
            if (anchor.noteId != targetNote->id) continue;
            if (anchor.symbolId.has_value()) {
                boundSymbolIds.insert(*anchor.symbolId);
                if (anchor.isDrifted) {
                    driftedSymbolIds.insert(*anchor.symbolId);
                }
                if (auto it = fileIdBySymbolId.find(*anchor.symbolId); it != fileIdBySymbolId.end()) {
                    boundFileIds.insert(it->second);
                }
            } else if (anchor.fileId.has_value()) {
                explicitFileScopeIds.insert(*anchor.fileId);
            }
            if (anchor.fileId.has_value()) {
                boundFileIds.insert(*anchor.fileId);
            }
            if (sinceCommitOid.empty() &&
                !anchor.anchoredCommit.empty() &&
                !anchor.anchoredCommit.starts_with("seed-")) {
                sinceCommitOid = anchor.anchoredCommit;
            }
        }
    }

    std::vector<int64_t> scopedCanvasIds;
    std::vector<int64_t> driftedCanvasIds;
    for (const auto& cn : currentCanvasNodes_) {
        const bool matchSym = cn.targetSymbolId.has_value() && boundSymbolIds.contains(*cn.targetSymbolId);
        const bool matchFile = cn.targetFileId.has_value() && explicitFileScopeIds.contains(*cn.targetFileId);
        if (matchSym || matchFile) {
            scopedCanvasIds.push_back(cn.id);
            if (cn.targetSymbolId.has_value() && driftedSymbolIds.contains(*cn.targetSymbolId)) {
                driftedCanvasIds.push_back(cn.id);
            }
        }
    }

    std::vector<std::string> boundRelPaths;
    for (int64_t fid : boundFileIds) {
        if (auto it = relPathByFileId.find(fid); it != relPathByFileId.end()) {
            boundRelPaths.push_back(it->second);
        }
    }
    std::sort(boundRelPaths.begin(), boundRelPaths.end());

    const QString docTitle = targetNote && !targetNote->title.empty()
        ? QString::fromStdString(targetNote->title)
        : mdRelPath;

    if (mindMapView_) {
        centerStack_->setCurrentIndex(0);
        if (!scopedCanvasIds.empty()) {
            mindMapView_->highlightDocScope(docTitle, scopedCanvasIds, driftedCanvasIds);
            statusBar()->showMessage(
                QStringLiteral("已圈出文档 [%1] 涉及的 %2 个画布节点 · %3 个源码文件（按 Esc 或点空白处恢复）")
                    .arg(docTitle)
                    .arg(scopedCanvasIds.size())
                    .arg(boundRelPaths.size()),
                5000
            );
        } else {
            mindMapView_->clearImpactHighlight();
            statusBar()->showMessage(
                QStringLiteral("文档 [%1] 暂未匹配到当前画布中的代码节点（可在文档中引用反引号文件名/符号名或 Frontmatter bind_files）")
                    .arg(docTitle),
                4500
            );
        }
    }

    const auto proj = dao_.findProjectById(activeProjectId_);
    if (!docDiffView_) return;
    if (!proj.has_value() || proj->repoRootPath.empty()) {
        docDiffView_->clearView();
        return;
    }

    const uint64_t reqSeq = ++diffRequestSeq_;
    docDiffView_->setLoading(mdRelPath);

    const std::string repoRoot = proj->repoRootPath;
    activeDiffFuture_ = QtConcurrent::run(
        [this, reqSeq, mdRelPath, repoRoot, boundRelPaths, sinceCommitOid]() {
            if (shuttingDown_.load()) return;
            engine::GitTracker git;
            const auto report = git.computeDiffForFiles(repoRoot, boundRelPaths, sinceCommitOid, 5);
            if (shuttingDown_.load() || diffRequestSeq_.load() != reqSeq) return;
            QMetaObject::invokeMethod(
                this,
                [this, reqSeq, mdRelPath, boundRelPaths, report]() {
                    if (shuttingDown_.load() || diffRequestSeq_.load() != reqSeq || !docDiffView_) return;
                    docDiffView_->setDiffReport(mdRelPath, boundRelPaths, report);
                },
                Qt::QueuedConnection
            );
        }
    );
}

void MainWindow::onCreateNewNote() {
    if (activeProjectId_ <= 0) return;

    // Infer default folder prefix from currently selected folder or note in docTree_
    QString defaultPrefix = QStringLiteral("主题/");
    if (docTree_ && docTree_->currentItem()) {
        const QString folderKey = docTree_->currentItem()->data(0, Qt::UserRole + 1).toString();
        const QString notePath = docTree_->currentItem()->data(0, Qt::UserRole).toString();
        if (!folderKey.isEmpty()) {
            defaultPrefix = folderKey + QLatin1Char('/');
        } else if (!notePath.isEmpty()) {
            const qsizetype slash = notePath.lastIndexOf(QLatin1Char('/'));
            defaultPrefix = slash >= 0 ? notePath.left(slash + 1) : QString{};
        }
    }

    // Locate currently selected symbol (if any) for one-click binding
    const core::Symbol* activeSym = nullptr;
    std::string activeFileRel;
    if (selectedSymbolId_ > 0) {
        for (const auto& s : currentSymbols_) {
            if (s.id == selectedSymbolId_) {
                activeSym = &s;
                for (const auto& sf : currentFiles_) {
                    if (sf.id == s.fileId) {
                        activeFileRel = sf.relPath;
                        break;
                    }
                }
                break;
            }
        }
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("新建知识库文档"));
    dlg.resize(460, 220);

    auto* layout = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* pathEdit = new QLineEdit(defaultPrefix + QStringLiteral("新笔记.md"), &dlg);
    pathEdit->setPlaceholderText(QStringLiteral("如: 主题/架构设计.md 或 问题记录.md（支持自动创建子目录）"));
    form->addRow(QStringLiteral("文档路径:"), pathEdit);

    auto* templateCombo = new QComboBox(&dlg);
    templateCombo->addItem(QStringLiteral("架构 / 主题设计文档（含 bind_files 头部模板）"), 0);
    templateCombo->addItem(QStringLiteral("开发记录 / 问题排查（含符号引用模板）"), 1);
    templateCombo->addItem(QStringLiteral("空白 Markdown 笔记"), 2);
    form->addRow(QStringLiteral("初始模板:"), templateCombo);

    auto* bindActiveCheck = new QCheckBox(
        activeSym
            ? QStringLiteral("自动绑定当前选中符号: %1").arg(QString::fromStdString(activeSym->shortName))
            : QStringLiteral("自动绑定当前画布选中符号（当前未选中符号）"),
        &dlg
    );
    bindActiveCheck->setEnabled(activeSym != nullptr);
    bindActiveCheck->setChecked(activeSym != nullptr);
    form->addRow(QString(), bindActiveCheck);

    layout->addLayout(form);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("创建并编辑"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) return;

    const auto normPath = storage::VaultManager::normalizeNoteRelPath(pathEdit->text().trimmed().toStdString());
    if (!normPath.has_value()) {
        QMessageBox::warning(
            this,
            QStringLiteral("路径无效"),
            QStringLiteral("请输入合法的知识库相对 .md 路径（不能包含 .. 或绝对路径）。")
        );
        return;
    }

    const QString relQStr = QString::fromStdString(*normPath);
    if (vault_.noteExists(*normPath)) {
        const auto reply = QMessageBox::question(
            this,
            QStringLiteral("文档已存在"),
            QStringLiteral("知识库中已存在 %1，是否直接打开编辑？").arg(relQStr)
        );
        if (reply == QMessageBox::Yes) {
            onNoteSelected(relQStr);
            markdownEditor_->setEditMode(true);
        }
        return;
    }

    const std::string titleStem = std::filesystem::path(*normPath).stem().string();
    const bool bindSelected = activeSym != nullptr && bindActiveCheck->isChecked();
    const int tplIdx = templateCombo->currentData().toInt();

    std::string body;
    if (tplIdx == 0) {
        body += "---\n";
        body += "bind_files:\n";
        if (bindSelected && !activeFileRel.empty()) {
            body += "  - " + activeFileRel + "\n";
        } else {
            body += "  # - src/example/Module.cpp\n";
        }
        if (bindSelected) {
            body += "bind_symbols:\n";
            body += "  - " + activeSym->qualifiedName + "\n";
        }
        body += "---\n\n";
        body += "# " + titleStem + "\n\n";
        body += "## 背景与边界\n\n";
        body += "## 关联代码与锚点\n";
        if (bindSelected) {
            body += "- 核心符号: code://" + activeSym->qualifiedName + "\n";
            if (!activeFileRel.empty()) {
                body += "- 源码位置: `" + activeFileRel + "`\n";
            }
        } else {
            body += "- 在正文中使用反引号引用文件路径（如 `src/...`）或 `code://命名空间::类::函数` 即可自动绑定。\n";
        }
    } else if (tplIdx == 1) {
        body += "# " + titleStem + "\n\n";
        body += "## 现象与根因\n\n";
        if (bindSelected) {
            body += "- 涉及符号：`" + activeSym->qualifiedName + "`";
            if (!activeFileRel.empty()) {
                body += "（位于 `" + activeFileRel + "`）";
            }
            body += "\n- 漂移锚点：code://" + activeSym->qualifiedName + "\n\n";
        }
        body += "## 修改方案与验证\n\n";
    } else {
        body += "# " + titleStem + "\n\n";
        if (bindSelected) {
            body += "- 关联代码: code://" + activeSym->qualifiedName + "\n\n";
        }
    }

    try {
        vault_.writeNoteMarkdown(*normPath, body);
    } catch (const std::exception& ex) {
        QMessageBox::critical(this, QStringLiteral("创建失败"), QString::fromUtf8(ex.what()));
        return;
    }

    const auto proj = dao_.findProjectById(activeProjectId_);
    engine::GitTracker git;
    const std::string headOid = proj ? proj->lastIndexedOid : "";
    vault_.scanAndSyncProject(activeProjectId_, headOid, dao_);
    git.checkDocDrift(activeProjectId_, dao_);

    selectedNoteRelPath_ = relQStr;
    refreshCurrentProjectViews();
    onNoteSelected(relQStr);
    markdownEditor_->setEditMode(true);
    statusBar()->showMessage(QStringLiteral("已新建知识库文档: %1").arg(relQStr), 4000);
}

void MainWindow::onSelectVaultDirectory() {
    if (activeProjectId_ <= 0) return;
    auto proj = dao_.findProjectById(activeProjectId_);
    if (!proj.has_value()) return;

    const QString startDir = QString::fromStdString(
        !proj->repoRootPath.empty() ? proj->repoRootPath : vault_.root().string()
    );
    const QString chosenDir = QFileDialog::getExistingDirectory(
        this,
        QStringLiteral("选择已有知识库目录（如 doc/ 或 Obsidian 笔记库）"),
        startDir
    );
    if (chosenDir.isEmpty()) return;

    std::filesystem::path chosenPath(chosenDir.toStdString());
    std::string storedVault = chosenPath.generic_string();
    if (!proj->repoRootPath.empty()) {
        std::error_code ec;
        const auto rel = std::filesystem::relative(chosenPath, std::filesystem::path(proj->repoRootPath), ec);
        if (!ec && !rel.empty() && !rel.generic_string().starts_with("..")) {
            storedVault = rel.generic_string();
        }
    }

    proj->vaultSubdir = storedVault;
    proj->updatedAt = nowEpochSeconds();
    dao_.upsertProject(*proj);
    vault_.setRoot(chosenPath);

    engine::GitTracker git;
    const std::string headOid = git.resolveHeadOid(proj->repoRootPath);
    const int syncedNotes = vault_.scanAndSyncProject(activeProjectId_, headOid, dao_);
    const auto driftFindings = git.checkDocDrift(activeProjectId_, dao_);

    projects_ = dao_.listProjects();
    refreshCurrentProjectViews();
    statusBar()->showMessage(
        QStringLiteral("已关联知识库目录并自动绑定 %1 篇文档（发现 %2 处漂移）")
            .arg(syncedNotes)
            .arg(driftFindings.size()),
        5000
    );
}

void MainWindow::onRescanVaultRequested() {
    if (activeProjectId_ <= 0) return;
    const auto proj = dao_.findProjectById(activeProjectId_);
    if (!proj.has_value()) return;

    syncVaultRootForProject(*proj);
    engine::GitTracker git;
    const std::string headOid = git.resolveHeadOid(proj->repoRootPath);
    const int syncedNotes = vault_.scanAndSyncProject(activeProjectId_, headOid, dao_);
    const auto driftFindings = git.checkDocDrift(activeProjectId_, dao_);

    refreshCurrentProjectViews();
    if (!selectedNoteRelPath_.isEmpty()) {
        onNoteSelected(selectedNoteRelPath_);
    }
    statusBar()->showMessage(
        QStringLiteral("知识库索引已刷新：共 %1 篇文档，漂移 %2 处")
            .arg(syncedNotes)
            .arg(driftFindings.size()),
        4000
    );
}

void MainWindow::onRefreshActiveDocDiff() {
    if (!selectedNoteRelPath_.isEmpty()) {
        onNoteSelected(selectedNoteRelPath_);
    }
}

void MainWindow::onSaveNote(const QString& mdRelPath, const QString& markdownText) {
    if (activeProjectId_ <= 0 || mdRelPath.isEmpty()) return;
    vault_.writeNoteMarkdown(mdRelPath.toStdString(), markdownText.toStdString());
    const auto proj = dao_.findProjectById(activeProjectId_);
    engine::GitTracker git;
    vault_.scanAndSyncProject(activeProjectId_, proj ? proj->lastIndexedOid : "", dao_);
    git.checkDocDrift(activeProjectId_, dao_);
    refreshCurrentProjectViews();
    onNoteSelected(mdRelPath);
    statusBar()->showMessage(QStringLiteral("已保存笔记并更新知识库双向代码锚点与 Diff"), 3500);
}

void MainWindow::onCodeAnchorClicked(const QString& qualifiedName) {
    const std::string target = qualifiedName.toStdString();
    for (const auto& sym : currentSymbols_) {
        if (sym.qualifiedName == target || sym.shortName == target) {
            for (const auto& cn : currentCanvasNodes_) {
                if (cn.targetSymbolId.has_value() && *cn.targetSymbolId == sym.id) {
                    centerStack_->setCurrentIndex(0);
                    mindMapView_->focusNode(cn.id);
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

void MainWindow::onAutoLayoutRequested() {
    if (activeProjectId_ <= 0 || currentCanvasNodes_.empty()) {
        statusBar()->showMessage(QStringLiteral("当前画布暂无可整理的节点"), 2500);
        return;
    }

    engine::ClusterEngine clusterEngine;
    const auto layout = clusterEngine.computeAutoLayout(
        currentCanvasNodes_, currentSymbols_, currentEdges_
    );

    std::vector<std::tuple<int64_t, double, double>> batch;
    batch.reserve(layout.size());
    for (auto& cn : currentCanvasNodes_) {
        if (auto it = layout.find(cn.id); it != layout.end()) {
            cn.posX = it->second.x;
            cn.posY = it->second.y;
            batch.emplace_back(cn.id, cn.posX, cn.posY);
        }
    }
    dao_.updateCanvasNodePositionsBatch(batch);

    if (mindMapView_) {
        centerStack_->setCurrentIndex(0);
        mindMapView_->applyLayoutPositions(layout);
    }
    statusBar()->showMessage(
        QStringLiteral("已按集群分层拓扑自动整理 %1 个画布节点").arg(batch.size()),
        3500
    );
}

void MainWindow::refreshTimelineAsync(int daysWindow) {
    if (activeProjectId_ <= 0 || !timelineView_) return;
    const auto projOpt = dao_.findProjectById(activeProjectId_);
    if (!projOpt.has_value()) return;

    const std::string repoRoot = projOpt->repoRootPath;
    const QString projectName = QString::fromStdString(projOpt->name);
    const int64_t targetProjectId = activeProjectId_;
    const auto notesSnapshot = currentNotes_;
    const auto anchorsSnapshot = currentAnchors_;
    const auto filesSnapshot = currentFiles_;
    const uint64_t reqSeq = ++timelineRequestSeq_;

    activeTimelineFuture_ = QtConcurrent::run(
        [this, reqSeq, targetProjectId, repoRoot, daysWindow, projectName, notesSnapshot, anchorsSnapshot, filesSnapshot]() {
            engine::GitTracker git;
            const auto commits = git.listRecentActivityCommits(repoRoot, daysWindow, 60);
            if (shuttingDown_.load()) return;

            QMetaObject::invokeMethod(
                this,
                [this, reqSeq, targetProjectId, projectName, commits, notesSnapshot, anchorsSnapshot, filesSnapshot]() {
                    if (shuttingDown_.load()) return;
                    if (reqSeq != timelineRequestSeq_.load() || targetProjectId != activeProjectId_) return;
                    if (timelineView_) {
                        timelineView_->setTimelineData(
                            projectName, commits, notesSnapshot, anchorsSnapshot, filesSnapshot
                        );
                    }
                },
                Qt::QueuedConnection
            );
        }
    );
}

void MainWindow::writeExportedNoteToVault(
    const QString& relPath,
    const QString& markdownContent,
    bool appendMode
) {
    if (activeProjectId_ <= 0) return;

    const auto normalizedOpt = storage::VaultManager::normalizeNoteRelPath(relPath.toStdString());
    if (!normalizedOpt.has_value()) {
        QMessageBox::warning(
            this,
            QStringLiteral("路径非法"),
            QStringLiteral("目标文档路径必须位于知识库目录内且为 .md 文件。")
        );
        return;
    }

    const std::string normalizedPath = *normalizedOpt;
    std::string finalBody = markdownContent.toStdString();
    try {
        if (appendMode && vault_.noteExists(normalizedPath)) {
            std::string existing = vault_.readNoteMarkdown(normalizedPath);
            if (!existing.empty() && existing.back() != '\n') {
                existing.push_back('\n');
            }
            finalBody = existing + "\n---\n\n" + finalBody;
        }
        vault_.writeNoteMarkdown(normalizedPath, finalBody);
    } catch (const std::exception& ex) {
        QMessageBox::warning(
            this,
            QStringLiteral("写入失败"),
            QStringLiteral("无法写入文档 %1：%2")
                .arg(QString::fromStdString(normalizedPath))
                .arg(QString::fromUtf8(ex.what()))
        );
        return;
    }

    engine::GitTracker git;
    std::string headOid;
    if (const auto proj = dao_.findProjectById(activeProjectId_)) {
        headOid = git.resolveHeadOid(proj->repoRootPath);
    }
    vault_.scanAndSyncProject(activeProjectId_, headOid, dao_);
    git.checkDocDrift(activeProjectId_, dao_);

    const QString qRelPath = QString::fromStdString(normalizedPath);
    selectedNoteRelPath_ = qRelPath;
    refreshCurrentProjectViews();
    onNoteSelected(qRelPath);

    statusBar()->showMessage(
        QStringLiteral("已%1到知识库: %2")
            .arg(appendMode ? QStringLiteral("追加") : QStringLiteral("导出"))
            .arg(qRelPath),
        4500
    );
}

void MainWindow::onRunReleaseChecklist() {
    if (activeProjectId_ <= 0 || !checklistDialog_) {
        statusBar()->showMessage(QStringLiteral("请先选择或扫描一个项目后再执行发布巡检"), 3000);
        return;
    }
    const auto projOpt = dao_.findProjectById(activeProjectId_);
    if (!projOpt.has_value()) return;

    engine::ChecklistInput snapshot;
    snapshot.projectName = projOpt->name;
    snapshot.notes = dao_.listNotes(activeProjectId_);
    snapshot.anchors = dao_.listAnchorsForProject(activeProjectId_);
    snapshot.tasks = dao_.listTasks(activeProjectId_);
    snapshot.dependencies = dao_.listTaskDependencies(activeProjectId_);
    for (const auto& item : dao_.listInboxItems(false)) {
        if (!item.suggestedProjId.has_value() || *item.suggestedProjId == activeProjectId_) {
            snapshot.inboxItems.push_back(item);
        }
    }

    const std::string repoRoot = projOpt->repoRootPath;
    const int64_t targetProjectId = activeProjectId_;
    const uint64_t reqSeq = ++checklistRequestSeq_;

    statusBar()->showMessage(QStringLiteral("正在执行发布 / 交接前巡检..."), 2500);

    activeChecklistFuture_ = QtConcurrent::run(
        [this, reqSeq, targetProjectId, repoRoot, input = std::move(snapshot)]() mutable {
            engine::GitTracker git;
            if (!repoRoot.empty()) {
                input.recentChangedFiles = git.listWorkingTreeChangedFiles(repoRoot);
                if (input.recentChangedFiles.empty()) {
                    const auto commits = git.listRecentActivityCommits(repoRoot, 14, 1);
                    if (!commits.empty()) {
                        input.recentChangedFiles = commits.front().changedFiles;
                    }
                }
                input.couplingPairs = git.computeTemporalCoupling(repoRoot, 90, 0.5);
            }

            const auto report = engine::ReleaseChecklistEngine::evaluate(input);
            if (shuttingDown_.load()) return;

            QMetaObject::invokeMethod(
                this,
                [this, reqSeq, targetProjectId, report]() {
                    if (shuttingDown_.load()) return;
                    if (reqSeq != checklistRequestSeq_.load() || targetProjectId != activeProjectId_) return;
                    if (checklistDialog_) {
                        checklistDialog_->setReport(report);
                        checklistDialog_->show();
                        checklistDialog_->raise();
                        checklistDialog_->activateWindow();
                    }
                    statusBar()->showMessage(
                        QStringLiteral("巡检完成：健康度 %1/100（阻塞 %2 · 警告 %3 · 通过 %4）")
                            .arg(report.healthScore)
                            .arg(report.errorCount)
                            .arg(report.warningCount)
                            .arg(report.passCount),
                        5000
                    );
                },
                Qt::QueuedConnection
            );
        }
    );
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
    const bool nextVisible = !inspectorTabs_->isVisible();
    inspectorTabs_->setVisible(nextVisible);
    if (inspectorAction_) {
        QSignalBlocker blocker(inspectorAction_);
        inspectorAction_->setChecked(nextVisible);
    }
}

} // namespace codelabe::ui
