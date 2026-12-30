#include "ui/theme/ThemeEngine.h"
#include "platform/NativeWindow.h"

#include <QFile>
#include <QPainter>
#include <QPixmap>
#include <QStyleFactory>
#include <QSvgRenderer>

#ifdef CODELABE_HAS_QLEMENTINE
#include <oclero/qlementine/style/QlementineStyle.hpp>
#endif

namespace codelabe::ui {

namespace {

#ifdef CODELABE_HAS_QLEMENTINE
oclero::qlementine::QlementineStyle* gQlementineStyle = nullptr;
#endif

QString loadResourceText(const QString& path) {
    QFile f(path);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString::fromUtf8(f.readAll());
    }
    return {};
}

} // namespace

bool ThemeEngine::usingQlementine() noexcept {
#ifdef CODELABE_HAS_QLEMENTINE
    return gQlementineStyle != nullptr;
#else
    return false;
#endif
}

void ThemeEngine::initializeApplicationStyle(QApplication& app, bool darkMode) {
#ifdef CODELABE_HAS_QLEMENTINE
    gQlementineStyle = new oclero::qlementine::QlementineStyle(&app);
    gQlementineStyle->setAnimationsEnabled(true);
    gQlementineStyle->setThemeJsonPath(
        darkMode ? QStringLiteral(":/resources/themes/qlementine_dark.json")
                 : QStringLiteral(":/resources/themes/qlementine_light.json")
    );
    app.setStyle(gQlementineStyle);
#else
    if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
        app.setStyle(fusion);
    }
#endif

    // Apply crisp modern sans-serif UI font sizing across Windows & macOS
    QFont baseFont = app.font();
    baseFont.setPointSizeF(baseFont.pointSizeF() < 9.5 ? 10.0 : baseFont.pointSizeF());
    app.setFont(baseFont);

    applyTheme(app, nullptr, darkMode);
}

ThemePalette ThemeEngine::applyTheme(QApplication& app, QWidget* window, bool darkMode) {
#ifdef CODELABE_HAS_QLEMENTINE
    if (gQlementineStyle) {
        gQlementineStyle->setThemeJsonPath(
            darkMode ? QStringLiteral(":/resources/themes/qlementine_dark.json")
                     : QStringLiteral(":/resources/themes/qlementine_light.json")
        );
    }
#endif

    // Apply supplemental QSS for custom property selectors ([card], [driftBanner], [sectionTitle])
    // and full widget polish when running in Fusion fallback mode.
    const QString qss = loadResourceText(
        darkMode ? QStringLiteral(":/resources/themes/dark.qss")
                 : QStringLiteral(":/resources/themes/light.qss")
    );
    app.setStyleSheet(qss);

    if (window) {
        platform::applyNativeTitleBarTheme(window, darkMode);
    }

    return darkMode ? ThemePalette::dark() : ThemePalette::light();
}

QIcon ThemeEngine::tintedSvgIcon(const QString& resourcePath, const QColor& color, const QSize& size) {
    QSvgRenderer renderer(resourcePath);
    if (!renderer.isValid()) {
        return QIcon(resourcePath);
    }

    // Render at 2x for crisp HiDPI / Retina display sharpness
    constexpr int dpr = 2;
    QPixmap pixmap(size * dpr);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer.render(&painter, QRectF(0, 0, size.width(), size.height()));
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(QRectF(0, 0, size.width(), size.height()), color);
    painter.end();

    return QIcon(pixmap);
}

} // namespace codelabe::ui
