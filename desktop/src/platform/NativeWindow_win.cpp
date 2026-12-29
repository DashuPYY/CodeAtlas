#include "platform/NativeWindow.h"

#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <sstream>

namespace codelabe::platform {

namespace {

std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0
    );
    if (needed <= 0) return {};
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed
    );
    return wide;
}

} // namespace

void applyNativeTitleBarTheme(QWidget* window, bool darkMode) {
    if (!window) return;
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    BOOL useDark = darkMode ? TRUE : FALSE;
    // DWMWA_USE_IMMERSIVE_DARK_MODE = 20
    DwmSetWindowAttribute(hwnd, 20, &useDark, sizeof(useDark));
}

void revealInFileManager(const std::string& absPath) {
    const std::wstring args = L"/select,\"" + utf8ToWide(absPath) + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

std::string queryFileInode(const std::string& absPath) {
    const std::wstring widePath = utf8ToWide(absPath);
    HANDLE hFile = CreateFileW(
        widePath.c_str(),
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
