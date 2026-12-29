#pragma once

#include <QWidget>
#include <string>

namespace codelabe::platform {

void applyNativeTitleBarTheme(QWidget* window, bool darkMode);
void revealInFileManager(const std::string& absPath);
std::string queryFileInode(const std::string& absPath);

} // namespace codelabe::platform
