#include "platform/NativeWindow.h"

#include <QDesktopServices>
#include <QUrl>
#include <filesystem>
#include <sstream>
#include <sys/stat.h>

namespace codelabe::platform {

void applyNativeTitleBarTheme(QWidget* /*window*/, bool /*darkMode*/) {}

void revealInFileManager(const std::string& absPath) {
    const auto parent = std::filesystem::path(absPath).parent_path();
    QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(parent.string())));
}

std::string queryFileInode(const std::string& absPath) {
    struct stat st{};
    if (stat(absPath.c_str(), &st) != 0) return {};
    std::ostringstream oss;
    oss << std::hex << st.st_dev << ":" << st.st_ino;
    return oss.str();
}

} // namespace codelabe::platform
