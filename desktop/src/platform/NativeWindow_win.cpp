#include "platform/NativeWindow.h"

#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <sstream>

namespace codelabe::platform {

void applyNativeTitleBarTheme(QWidget* window, bool darkMode) {
    if (!window) return;
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    BOOL useDark = darkMode ? TRUE : FALSE;
    // DWMWA_USE_IMMERSIVE_DARK_MODE = 20
    DwmSetWindowAttribute(hwnd, 20, &useDark, sizeof(useDark));
}

void revealInFileManager(const std::string& absPath) {
    std::string args = "/select,\"" + absPath + "\"";
    ShellExecuteA(nullptr, "open", "explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

std::string queryFileInode(const std::string& absPath) {
    HANDLE hFile = CreateFileA(
        absPath.c_str(),
        0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (hFile == INVALID_HANDLE_VALUE) return {};

    BY_HANDLE_FILE_INFORMATION info{};
    std::ostringstream oss;
    if (GetFileInformationByHandle(hFile, &info)) {
        oss << std::hex << info.dwVolumeSerialNumber << ":" << info.nFileIndexHigh << ":" << info.nFileIndexLow;
    }
    CloseHandle(hFile);
    return oss.str();
}

} // namespace codelabe::platform
#endif
