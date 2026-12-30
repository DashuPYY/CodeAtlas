#pragma once

#include "ui/theme/ThemePalette.h"

#include <QApplication>
#include <QIcon>
#include <QSize>
#include <QString>
#include <QWidget>

namespace codelabe::ui {

/**
 * Unified desktop theme controller integrating:
 * 1. oclero/qlementine modern C++ QStyle (when compiled with CODELABE_HAS_QLEMENTINE)
 *    with automatic Fusion + QSS fallback;
 * 2. Runtime SVG icon recoloring (inspired by Qt-Advanced-Stylesheets);
 * 3. Native Windows DWM / macOS NSWindow titlebar synchronization.
 */
class ThemeEngine {
public:
    static void initializeApplicationStyle(QApplication& app, bool darkMode = false);
    static ThemePalette applyTheme(QApplication& app, QWidget* window, bool darkMode);
    static QIcon tintedSvgIcon(const QString& resourcePath, const QColor& color, const QSize& size = QSize(18, 18));
    static bool usingQlementine() noexcept;
};

} // namespace codelabe::ui
