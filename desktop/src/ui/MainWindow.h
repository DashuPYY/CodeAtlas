#pragma once

#include "core/EventBus.h"
#include "core/Models.h"
#include "engine/ClangdClient.h"
#include "engine/FileWatcher.h"
#include "mcp/McpServer.h"
#include "storage/GraphDao.h"
#include "storage/VaultManager.h"
#include "ui/canvas/MindMapView.h"
#include "ui/inbox/InboxDialog.h"
#include "ui/inspector/CodePreviewer.h"
#include "ui/inspector/DocDiffView.h"
#include "ui/inspector/MarkdownEditor.h"
#include "ui/pm/ActivityTimelineView.h"
#include "ui/pm/GanttTimelineView.h"
#include "ui/pm/KanbanBoardView.h"
#include "ui/pm/ProjectCardsView.h"
#include "ui/pm/ReleaseChecklistDialog.h"

#include <QComboBox>
#include <QFuture>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QUndoStack>
#include <atomic>
#include <filesystem>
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
    void updateChangedFilesAsync(int64_t projectId, std::vector<std::string> relPaths);

private slots:
    void onProjectComboChanged(int index);
    void onSearchTextChanged(const QString& text);
    void onNodeSelected(int64_t canvasNodeId);
    void onNodePositionCommitted(int64_t canvasNodeId, double x, double y);
    void onRadialAction(const QString& actionId);
    void onSyncCurrentAnchor();
    void onQueryTypeHierarchyRequested();
    void onNoteSelected(const QString& mdRelPath);
    void onCreateNewNote();
    void onSelectVaultDirectory();
    void onRescanVaultRequested();
    void onRefreshActiveDocDiff();
    void onSaveNote(const QString& mdRelPath, const QString& markdownText);
    void onCodeAnchorClicked(const QString& qualifiedName);
    void onTaskStatusChanged(int64_t taskId, const QString& newStatus);
    void onOpenRepositoryDialog();
    void onAutoLayoutRequested();
    void onRunReleaseChecklist();
    void onOpenInboxDialog();
    void onToggleTheme();
    void onToggleInspector();

private:
    void setupToolbar();
    void setupCentralWorkspace();
    void applyTheme(bool dark);
    void refreshToolbarIcons(const ThemePalette& palette);
    void seedDemoProjectIfEmpty();
    void refreshCurrentProjectViews();
    void refreshTimelineAsync(int daysWindow);
    void writeExportedNoteToVault(const QString& relPath, const QString& markdownContent, bool appendMode);
    void syncVaultRootForProject(const core::Project& project);
    void populateDocTree(const QString& filterQuery = {});
    void populateSymbolTree(const QString& filterQuery = {});
    void populateWbsTable(const std::vector<core::TaskItem>& tasks);
    void attachFileWatcherForProject(const core::Project& project);

    storage::GraphDao& dao_;
    storage::VaultManager& vault_;
    core::EventBus& eventBus_;
    QUndoStack& undoStack_;
    mcp::McpServer& mcpServer_;

    QAction* mindMapAction_{nullptr};
    QAction* pmAction_{nullptr};
    QAction* scanRepoAction_{nullptr};
    QAction* autoLayoutAction_{nullptr};
    QAction* checklistAction_{nullptr};
    QAction* inboxAction_{nullptr};
    QAction* inspectorAction_{nullptr};
    QAction* undoAction_{nullptr};
    QAction* redoAction_{nullptr};
    QAction* themeAction_{nullptr};
    QComboBox* projectCombo_{nullptr};
    QComboBox* zoomCombo_{nullptr};
    QComboBox* mcpPermCombo_{nullptr};

    QSplitter* mainSplitter_{nullptr};
    QLineEdit* searchInput_{nullptr};
    QTabWidget* leftTabs_{nullptr};
    QLabel* vaultPathLabel_{nullptr};
    QTreeWidget* docTree_{nullptr};
    QTreeWidget* symbolTree_{nullptr};

    QStackedWidget* centerStack_{nullptr};
    MindMapView* mindMapView_{nullptr};
    QTabWidget* pmTabs_{nullptr};
    ProjectCardsView* projectCardsView_{nullptr};
    KanbanBoardView* kanbanView_{nullptr};
    GanttTimelineView* ganttView_{nullptr};
    ActivityTimelineView* timelineView_{nullptr};
    QTableWidget* wbsTable_{nullptr};

    QTabWidget* inspectorTabs_{nullptr};
    CodePreviewer* codePreviewer_{nullptr};
    QSplitter* noteDiffSplitter_{nullptr};
    MarkdownEditor* markdownEditor_{nullptr};
    DocDiffView* docDiffView_{nullptr};
    InboxDialog* inboxDialog_{nullptr};
    ReleaseChecklistDialog* checklistDialog_{nullptr};

    std::filesystem::path defaultVaultRoot_;
    std::unique_ptr<engine::FileWatcher> fileWatcher_;
    engine::ClangdClient clangdClient_;
    int64_t watchedProjectId_{0};
    std::string watchedRepoRoot_;
    core::EventBus::SubscriptionId fileEventSub_{0};
    core::EventBus::SubscriptionId graphEventSub_{0};

    std::atomic<bool> shuttingDown_{false};
    std::atomic<bool> scanInProgress_{false};
    std::atomic<bool> lspInProgress_{false};
    std::atomic<uint64_t> diffRequestSeq_{0};
    std::atomic<uint64_t> timelineRequestSeq_{0};
    std::atomic<uint64_t> checklistRequestSeq_{0};
    std::mutex pendingScanMutex_;
    QString pendingScanRepoPath_;
    int64_t pendingIncrementalProjectId_{0};
    std::vector<std::string> pendingIncrementalPaths_;
    QFuture<void> activeScanFuture_;
    QFuture<void> activeLspFuture_;
    QFuture<void> activeDiffFuture_;
    QFuture<void> activeTimelineFuture_;
    QFuture<void> activeChecklistFuture_;

    std::vector<core::Project> projects_;
    std::vector<core::SourceFile> currentFiles_;
    std::vector<core::Symbol> currentSymbols_;
    std::vector<core::SymbolEdge> currentEdges_;
    std::vector<core::CanvasNode> currentCanvasNodes_;
    std::vector<core::CanvasLink> currentCanvasLinks_;
    std::vector<core::Note> currentNotes_;
    std::vector<core::NoteAnchor> currentAnchors_;

    int64_t activeProjectId_{0};
    int64_t selectedCanvasNodeId_{0};
    int64_t previousSelectedCanvasNodeId_{0};
    int64_t selectedSymbolId_{0};
    int64_t selectedAnchorId_{0};
    QString selectedNoteRelPath_;
    bool darkMode_{false};
};

} // namespace codelabe::ui
