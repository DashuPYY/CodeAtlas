#pragma once

#include "core/EventBus.h"
#include "core/Models.h"
#include "engine/FileWatcher.h"
#include "mcp/McpServer.h"
#include "storage/GraphDao.h"
#include "storage/VaultManager.h"
#include "ui/canvas/MindMapView.h"
#include "ui/inbox/InboxDialog.h"
#include "ui/inspector/CodePreviewer.h"
#include "ui/inspector/MarkdownEditor.h"
#include "ui/pm/GanttTimelineView.h"
#include "ui/pm/KanbanBoardView.h"
#include "ui/pm/ProjectCardsView.h"

#include <QComboBox>
#include <QFuture>
#include <QLineEdit>
#include <QMainWindow>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QUndoStack>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace codelabe::ui {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(
        storage::GraphDao& dao,
        storage::VaultManager& vault,
        core::EventBus& eventBus,
        QUndoStack& undoStack,
        mcp::McpServer& mcpServer,
        QWidget* parent = nullptr
    );
    ~MainWindow() override;

    void reloadAllData();
    void scanRepositoryAsync(const QString& repoPath);

private slots:
    void onProjectComboChanged(int index);
    void onSearchTextChanged(const QString& text);
    void onNodeSelected(int64_t canvasNodeId);
    void onNodePositionCommitted(int64_t canvasNodeId, double x, double y);
    void onRadialAction(const QString& actionId);
    void onSyncCurrentAnchor();
    void onSaveNote(const QString& mdRelPath, const QString& markdownText);
    void onCodeAnchorClicked(const QString& qualifiedName);
    void onTaskStatusChanged(int64_t taskId, const QString& newStatus);
    void onOpenRepositoryDialog();
    void onOpenInboxDialog();
    void onToggleTheme();
    void onToggleInspector();

private:
    void setupToolbar();
    void setupCentralWorkspace();
    void applyTheme(bool dark);
    void seedDemoProjectIfEmpty();
    void refreshCurrentProjectViews();
    void populateSymbolTree(const QString& filterQuery = {});
    void populateWbsTable(const std::vector<core::TaskItem>& tasks);
    void attachFileWatcherForProject(const core::Project& project);

    storage::GraphDao& dao_;
    storage::VaultManager& vault_;
    core::EventBus& eventBus_;
    QUndoStack& undoStack_;
    mcp::McpServer& mcpServer_;

    QComboBox* projectCombo_{nullptr};
    QComboBox* zoomCombo_{nullptr};
    QComboBox* mcpPermCombo_{nullptr};
    QAction* themeAction_{nullptr};

    QSplitter* mainSplitter_{nullptr};
    QLineEdit* searchInput_{nullptr};
    QTreeWidget* symbolTree_{nullptr};

    QStackedWidget* centerStack_{nullptr};
    MindMapView* mindMapView_{nullptr};
    QTabWidget* pmTabs_{nullptr};
    ProjectCardsView* projectCardsView_{nullptr};
    KanbanBoardView* kanbanView_{nullptr};
    GanttTimelineView* ganttView_{nullptr};
    QTableWidget* wbsTable_{nullptr};

    QTabWidget* inspectorTabs_{nullptr};
    CodePreviewer* codePreviewer_{nullptr};
    MarkdownEditor* markdownEditor_{nullptr};
    InboxDialog* inboxDialog_{nullptr};

    std::unique_ptr<engine::FileWatcher> fileWatcher_;
    int64_t watchedProjectId_{0};
    std::string watchedRepoRoot_;
    core::EventBus::SubscriptionId fileEventSub_{0};
    core::EventBus::SubscriptionId graphEventSub_{0};

    std::atomic<bool> shuttingDown_{false};
    std::atomic<bool> scanInProgress_{false};
    std::mutex pendingScanMutex_;
    QString pendingScanRepoPath_;
    QFuture<void> activeScanFuture_;

    std::vector<core::Project> projects_;
    std::vector<core::SourceFile> currentFiles_;
    std::vector<core::Symbol> currentSymbols_;
    std::vector<core::SymbolEdge> currentEdges_;
    std::vector<core::CanvasNode> currentCanvasNodes_;
    std::vector<core::CanvasLink> currentCanvasLinks_;
    std::vector<core::NoteAnchor> currentAnchors_;

    int64_t activeProjectId_{0};
    int64_t selectedCanvasNodeId_{0};
    int64_t previousSelectedCanvasNodeId_{0};
    int64_t selectedAnchorId_{0};
    bool darkMode_{false};
};

} // namespace codelabe::ui
