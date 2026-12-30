#pragma once

#include "ui/theme/ThemePalette.h"

#include <QPoint>
#include <QString>
#include <QWidget>
#include <vector>

namespace codelabe::ui {

/**
 * Frameless polar radial pie menu triggered by pressing 'A' on the canvas.
 */
class RadialMenu : public QWidget {
    Q_OBJECT
public:
    static inline constexpr const char* kActionAddSticky = "add_sticky";
    static inline constexpr const char* kActionConnectLink = "connect_link";
    static inline constexpr const char* kActionCheckDrift = "check_drift";
    static inline constexpr const char* kActionToggleInspector = "toggle_inspector";

    explicit RadialMenu(QWidget* parent = nullptr);

    void popupAt(const QPoint& globalCenter);
    void applyTheme(const ThemePalette& palette);

signals:
    void actionTriggered(const QString& actionId);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    struct Sector {
        QString id;
        QString label;
    };

    int sectorIndexAt(const QPoint& localPos) const;

    std::vector<Sector> sectors_;
    int hoveredIndex_{-1};
    ThemePalette palette_{ThemePalette::light()};
};

} // namespace codelabe::ui
