#pragma once

#include <QColor>

namespace codelabe::ui {

/**
 * Unified design-system token palette shared by custom QPainter views
 * (MindMapView, MindNodeItem, BundledEdgeItem, RadialMenu, GanttTimelineView)
 * so Light/Dark switching stays 100% cohesive alongside Qlementine / QSS.
 */
struct ThemePalette {
    bool isDark{false};

    // Canvas & Surfaces
    QColor canvasBg;
    QColor canvasDot;
    QColor surface;
    QColor surfaceElevated;
    QColor surfaceHover;
    QColor border;
    QColor borderHover;
    QColor shadow;

    // Typography & Icons
    QColor textPrimary;
    QColor textSecondary;
    QColor textMuted;
    QColor iconDefault;
    QColor iconAccent;

    // Semantic Accents
    QColor accentPrimary;
    QColor accentViolet;
    QColor godNodeBg;
    QColor godNodeFg;
    QColor driftBorder;
    QColor driftBadgeBg;
    QColor driftBadgeFg;

    // Edges & Gantt
    QColor edgeStatic;
    QColor edgeInherits;
    QColor edgeInferred;
    QColor edgeTemporal;
    QColor edgeLabelBg;
    QColor ganttRowAlt;
    QColor ganttConflictRow;
    QColor ganttConflictBar;
    QColor ganttDoneBar;
    QColor ganttGridLine;

    // Radial Menu
    QColor radialSurface;
    QColor radialHubBg;
    QColor radialHubFg;

    static ThemePalette light() {
        return {
            .isDark = false,
            .canvasBg = QColor("#F8FAFC"),
            .canvasDot = QColor("#CBD5E1"),
            .surface = QColor("#FFFFFF"),
            .surfaceElevated = QColor("#FFFFFF"),
            .surfaceHover = QColor("#F8FAFC"),
            .border = QColor("#E2E8F0"),
            .borderHover = QColor("#94A3B8"),
            .shadow = QColor(15, 23, 42, 22),
            .textPrimary = QColor("#0F172A"),
            .textSecondary = QColor("#475569"),
            .textMuted = QColor("#64748B"),
            .iconDefault = QColor("#475569"),
            .iconAccent = QColor("#2563EB"),
            .accentPrimary = QColor("#2563EB"),
            .accentViolet = QColor("#7C3AED"),
            .godNodeBg = QColor("#EFF6FF"),
            .godNodeFg = QColor("#1D4ED8"),
            .driftBorder = QColor("#D97706"),
            .driftBadgeBg = QColor("#FEF3C7"),
            .driftBadgeFg = QColor("#B45309"),
            .edgeStatic = QColor("#3B82F6"),
            .edgeInherits = QColor("#0D9488"),
            .edgeInferred = QColor("#7C3AED"),
            .edgeTemporal = QColor("#DC2626"),
            .edgeLabelBg = QColor(255, 255, 255, 235),
            .ganttRowAlt = QColor("#F8FAFC"),
            .ganttConflictRow = QColor("#FEF2F2"),
            .ganttConflictBar = QColor("#DC2626"),
            .ganttDoneBar = QColor("#16A34A"),
            .ganttGridLine = QColor("#E2E8F0"),
            .radialSurface = QColor(255, 255, 255, 245),
            .radialHubBg = QColor("#0F172A"),
            .radialHubFg = QColor("#FFFFFF"),
        };
    }

    static ThemePalette dark() {
        return {
            .isDark = true,
            .canvasBg = QColor("#0B0F17"),
            .canvasDot = QColor("#232E42"),
            .surface = QColor("#161B22"),
            .surfaceElevated = QColor("#1C2330"),
            .surfaceHover = QColor("#212836"),
            .border = QColor("#283244"),
            .borderHover = QColor("#4B5B78"),
            .shadow = QColor(0, 0, 0, 110),
            .textPrimary = QColor("#E6EDF3"),
            .textSecondary = QColor("#B1BAC4"),
            .textMuted = QColor("#8B949E"),
            .iconDefault = QColor("#9DA7B3"),
            .iconAccent = QColor("#60A5FA"),
            .accentPrimary = QColor("#3B82F6"),
            .accentViolet = QColor("#A78BFA"),
            .godNodeBg = QColor("#172554"),
            .godNodeFg = QColor("#93C5FD"),
            .driftBorder = QColor("#F59E0B"),
            .driftBadgeBg = QColor("#3B2507"),
            .driftBadgeFg = QColor("#FCD34D"),
            .edgeStatic = QColor("#60A5FA"),
            .edgeInherits = QColor("#2DD4BF"),
            .edgeInferred = QColor("#A78BFA"),
            .edgeTemporal = QColor("#F87171"),
            .edgeLabelBg = QColor(22, 27, 34, 235),
            .ganttRowAlt = QColor("#11161F"),
            .ganttConflictRow = QColor("#2A1215"),
            .ganttConflictBar = QColor("#EF4444"),
            .ganttDoneBar = QColor("#22C55E"),
            .ganttGridLine = QColor("#222B3A"),
            .radialSurface = QColor(22, 27, 34, 245),
            .radialHubBg = QColor("#2563EB"),
            .radialHubFg = QColor("#FFFFFF"),
        };
    }
};

} // namespace codelabe::ui
