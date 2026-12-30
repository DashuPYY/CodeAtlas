#include "core/EventBus.h"
#include "mcp/McpServer.h"
#include "storage/Database.h"
#include "storage/GraphDao.h"
#include "storage/VaultManager.h"
#include "ui/MainWindow.h"
#include "ui/theme/ThemeEngine.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QUndoStack>
#include <filesystem>
#include <spdlog/spdlog.h>

namespace {

std::string loadEmbeddedSchemaSql() {
    QFile schemaFile(QStringLiteral(":/resources/sql/schema_v1.sql"));
    if (!schemaFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        throw std::runtime_error("Failed to open embedded :/resources/sql/schema_v1.sql");
    }
    return schemaFile.readAll().toStdString();
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("CodeLabe"));
    app.setOrganizationName(QStringLiteral("CodeLabe"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));
    app.setWindowIcon(QIcon(QStringLiteral(":/resources/icons/codelabe.svg")));
    codelabe::ui::ThemeEngine::initializeApplicationStyle(app, false);

    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);

    // Prevent concurrent SQLite writes from duplicate desktop instances
    QLockFile instanceLock(dataDir + QStringLiteral("/codelabe.lock"));
    instanceLock.setStaleLockTime(0);
    if (!instanceLock.tryLock(100)) {
        QMessageBox::information(
            nullptr,
            QStringLiteral("CodeLabe 已在运行"),
            QStringLiteral("检测到本地已有 CodeLabe 实例正在运行，请直接切换到已打开窗口。")
        );
        return 0;
    }

    try {
        const std::filesystem::path dataRoot(dataDir.toStdString());
        const std::filesystem::path dbPath = dataRoot / "codelabe.db";
        const std::filesystem::path backupDir = dataRoot / "backups";
        const std::filesystem::path vaultDir = dataRoot / "vault";

        codelabe::storage::Database db(dbPath);
        db.initializeSchema(loadEmbeddedSchemaSql());
        db.rotateDailyBackups(backupDir, 7);

        codelabe::storage::GraphDao dao(db);
        codelabe::storage::VaultManager vault(vaultDir);
        codelabe::core::EventBus eventBus;
        QUndoStack undoStack;

        codelabe::ui::MainWindow* mainWindowPtr = nullptr;
        codelabe::mcp::McpServer mcpServer(
            dao,
            vault,
            undoStack,
            [&mainWindowPtr]() {
                if (mainWindowPtr) {
                    mainWindowPtr->reloadAllData();
                }
            }
        );

        if (!mcpServer.listen(17320)) {
            spdlog::warn("MCP server could not bind port 17320; falling back to ephemeral localhost port.");
            mcpServer.listen(0);
        }

        codelabe::ui::MainWindow mainWindow(dao, vault, eventBus, undoStack, mcpServer);
        mainWindowPtr = &mainWindow;
        mainWindow.show();

        return app.exec();
    } catch (const std::exception& ex) {
        spdlog::critical("CodeLabe startup failure: {}", ex.what());
        QMessageBox::critical(
            nullptr,
            QStringLiteral("CodeLabe 启动失败"),
            QString::fromUtf8(ex.what())
        );
        return 1;
    }
}
