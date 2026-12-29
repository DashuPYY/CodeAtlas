#include "platform/NativeWindow.h"

#ifdef __APPLE__
#import <Cocoa/Cocoa.h>
#include <sys/stat.h>
#include <sstream>

namespace codelabe::platform {

void applyNativeTitleBarTheme(QWidget* window, bool darkMode) {
    if (!window) return;
    NSView* view = reinterpret_cast<NSView*>(window->winId());
    NSWindow* nsWindow = [view window];
    if (!nsWindow) return;
    nsWindow.appearance = [NSAppearance appearanceNamed:(darkMode ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua)];
}

void revealInFileManager(const std::string& absPath) {
    NSString* path = [NSString stringWithUTF8String:absPath.c_str()];
    NSURL* url = [NSURL fileURLWithPath:path];
    [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[url]];
}

std::string queryFileInode(const std::string& absPath) {
    struct stat st{};
    if (stat(absPath.c_str(), &st) != 0) return {};
    std::ostringstream oss;
    oss << std::hex << st.st_dev << ":" << st.st_ino;
    return oss.str();
}

} // namespace codelabe::platform
#endif
