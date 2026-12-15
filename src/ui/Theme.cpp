#include "ui/Theme.h"

#include <QApplication>
#include <QGuiApplication>
#include <QFile>
#include <QFontDatabase>
#include <QPainter>
#include <QPalette>
#include <QStyleFactory>
#include <QSvgRenderer>
#include <QWidget>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <dwmapi.h>
#endif

namespace {

QString firstInstalled(const QStringList &candidates)
{
    const QStringList installed = QFontDatabase::families();
    for (const QString &family : candidates) {
        if (installed.contains(family, Qt::CaseInsensitive))
            return family;
    }
    return candidates.last();
}

Theme::Palette makePalette()
{
    Theme::Palette p;
    p.rail          = QColor(0xF3, 0xF4, 0xF1);
    p.railHover     = QColor(0xEA, 0xEC, 0xE8);
    p.railSelected  = QColor(0xE2, 0xE7, 0xE3);
    p.railText      = QColor(0x3A, 0x41, 0x3F);
    p.railMuted     = QColor(0x5F, 0x66, 0x63);

    p.sheet         = QColor(0xFD, 0xFD, 0xFC);
    p.surface       = QColor(0xFF, 0xFF, 0xFF);
    p.hover         = QColor(0xF6, 0xF7, 0xF5);
    p.rule          = QColor(0xD5, 0xD9, 0xD5);
    p.ruleSoft      = QColor(0xE8, 0xEA, 0xE7);
    p.ink           = QColor(0x1A, 0x1F, 0x1D);
    p.ink2          = QColor(0x43, 0x4A, 0x47);
    p.muted         = QColor(0x63, 0x6A, 0x67);
    p.codeBg        = QColor(0xF3, 0xF5, 0xF2);
    p.codeText      = QColor(0x26, 0x2D, 0x2A);

    p.accent        = QColor(0x0F, 0x6B, 0x5C);
    p.accentHover   = QColor(0x0C, 0x5C, 0x4F);
    p.accentPressed = QColor(0x0A, 0x4C, 0x42);
    p.onAccent      = QColor(0xFF, 0xFF, 0xFF);
    p.selection     = QColor(0xE6, 0xF0, 0xED);

    p.ok            = QColor(0x1F, 0x7A, 0x46);
    p.okTint        = QColor(0xE9, 0xF4, 0xEC);
    p.stale         = QColor(0x85, 0x57, 0x00);
    p.staleTint     = QColor(0xFB, 0xF2, 0xDF);
    p.failed        = QColor(0xB0, 0x2A, 0x20);
    p.failedTint    = QColor(0xFC, 0xED, 0xEB);
    p.neutralTint   = QColor(0xF0, 0xF1, 0xEE);
    return p;
}

QPixmap renderSvg(const QString &resource, QSize logicalSize, qreal dpr)
{
    QSvgRenderer renderer(resource);
    QPixmap pixmap(logicalSize * dpr);
    pixmap.fill(Qt::transparent);
    if (!renderer.isValid())
        return pixmap;
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter);
    painter.end();
    pixmap.setDevicePixelRatio(dpr);
    return pixmap;
}

} // namespace

namespace Theme {

const Palette &colors()
{
    static const Palette palette = makePalette();
    return palette;
}

QColor stateColor(MeasurementState state)
{
    const Palette &c = colors();
    switch (state) {
    case MeasurementState::Ok:          return c.ok;
    case MeasurementState::Pending:     return c.accent;
    case MeasurementState::Stale:       return c.stale;
    case MeasurementState::Failed:      return c.failed;
    case MeasurementState::Unavailable: return c.muted;
    case MeasurementState::NotTested:   return c.muted;
    }
    return c.muted;
}

QColor stateTint(MeasurementState state)
{
    const Palette &c = colors();
    switch (state) {
    case MeasurementState::Ok:      return c.okTint;
    case MeasurementState::Pending: return c.selection;
    case MeasurementState::Stale:   return c.staleTint;
    case MeasurementState::Failed:  return c.failedTint;
    case MeasurementState::Unavailable:
    case MeasurementState::NotTested: break;
    }
    return c.neutralTint;
}

QPixmap iconPixmap(const QString &name, const QColor &color, int logicalSize, qreal devicePixelRatio)
{
    QFile file(QStringLiteral(":/icons/%1.svg").arg(name));
    QPixmap pixmap(QSize(logicalSize, logicalSize) * devicePixelRatio);
    pixmap.fill(Qt::transparent);
    if (!file.open(QIODevice::ReadOnly))
        return pixmap;
    QSvgRenderer renderer(file.readAll().replace("currentColor", color.name().toLatin1()));
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter);
    painter.end();
    pixmap.setDevicePixelRatio(devicePixelRatio);
    return pixmap;
}

QIcon icon(const QString &name, const QColor &color)
{
    QIcon icon;
    for (const qreal ratio : {1.0, 1.5, 2.0}) {
        icon.addPixmap(iconPixmap(name, color, 18, ratio));
        icon.addPixmap(iconPixmap(name, QColor(0xA3, 0xA9, 0xA6), 18, ratio), QIcon::Disabled);
    }
    return icon;
}

bool animationsEnabled()
{
#ifdef Q_OS_WIN
    BOOL on = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    return on;
#else
    return true;
#endif
}

void tintTitleBar(QWidget *window)
{
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName() != QLatin1String("windows"))
        return;
    const auto ref = [](const QColor &c) { return RGB(c.red(), c.green(), c.blue()); };
    const COLORREF ground = ref(colors().rail);
    const COLORREF text = ref(colors().railText);
    const auto handle = reinterpret_cast<HWND>(window->winId());
    // Attributes 35 and 36: caption and text colour. Windows 10 ignores them.
    DwmSetWindowAttribute(handle, 35, &ground, sizeof ground);
    DwmSetWindowAttribute(handle, 36, &text, sizeof text);
#else
    Q_UNUSED(window)
#endif
}

QString sansFamily()
{
    static const QString family = firstInstalled(
        {QStringLiteral("Segoe UI Variable Text"), QStringLiteral("Segoe UI Variable"),
         QStringLiteral("Segoe UI")});
    return family;
}

QString displayFamily()
{
    static const QString family = firstInstalled(
        {QStringLiteral("Segoe UI Variable Display"), sansFamily()});
    return family;
}

QString monoFamily()
{
    static const QString family = firstInstalled(
        {QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas")});
    return family;
}

QFont uiFont(int pixelSize, int weight)
{
    QFont font;
    font.setFamilies({sansFamily(), QStringLiteral("Segoe UI")});
    font.setPixelSize(pixelSize);
    font.setWeight(static_cast<QFont::Weight>(weight));
    return font;
}

QFont monoFont(int pixelSize, int weight)
{
    QFont font;
    font.setFamilies({monoFamily(), QStringLiteral("Consolas")});
    font.setStyleHint(QFont::Monospace);
    font.setPixelSize(pixelSize);
    font.setWeight(static_cast<QFont::Weight>(weight));
    return font;
}

QString styleSheet()
{
    QFile file(QStringLiteral(":/theme/assay.qss"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    QString qss = QString::fromUtf8(file.readAll());

    const Palette &c = colors();
    const QList<QPair<QString, QColor>> tokens{
        {QStringLiteral("rail"), c.rail},
        {QStringLiteral("railHover"), c.railHover},
        {QStringLiteral("railSelected"), c.railSelected},
        {QStringLiteral("railText"), c.railText},
        {QStringLiteral("railMuted"), c.railMuted},
        {QStringLiteral("sheet"), c.sheet},
        {QStringLiteral("surface"), c.surface},
        {QStringLiteral("hover"), c.hover},
        {QStringLiteral("rule"), c.rule},
        {QStringLiteral("ruleSoft"), c.ruleSoft},
        {QStringLiteral("ink"), c.ink},
        {QStringLiteral("ink2"), c.ink2},
        {QStringLiteral("muted"), c.muted},
        {QStringLiteral("codeBg"), c.codeBg},
        {QStringLiteral("codeText"), c.codeText},
        {QStringLiteral("accent"), c.accent},
        {QStringLiteral("accentHover"), c.accentHover},
        {QStringLiteral("accentPressed"), c.accentPressed},
        {QStringLiteral("selection"), c.selection},
        {QStringLiteral("ok"), c.ok},
        {QStringLiteral("okTint"), c.okTint},
        {QStringLiteral("stale"), c.stale},
        {QStringLiteral("staleTint"), c.staleTint},
        {QStringLiteral("failed"), c.failed},
        {QStringLiteral("failedTint"), c.failedTint},
        {QStringLiteral("neutralTint"), c.neutralTint},
    };
    for (const auto &[name, color] : tokens)
        qss.replace(QStringLiteral("{{%1}}").arg(name), color.name());

    qss.replace(QStringLiteral("{{sans}}"), sansFamily());
    qss.replace(QStringLiteral("{{display}}"), displayFamily());
    qss.replace(QStringLiteral("{{mono}}"), monoFamily());
    return qss;
}

void apply(QApplication &app)
{
    // Fusion draws every widget the same way on all platforms, so QSS applies
    // predictably (the native Windows style ignores parts of a stylesheet).
    if (QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion")))
        app.setStyle(fusion);

    const Palette &c = colors();
    QPalette pal;
    pal.setColor(QPalette::Window, c.sheet);
    pal.setColor(QPalette::WindowText, c.ink);
    pal.setColor(QPalette::Base, c.surface);
    pal.setColor(QPalette::AlternateBase, c.sheet);
    pal.setColor(QPalette::Text, c.ink);
    pal.setColor(QPalette::Button, c.surface);
    pal.setColor(QPalette::ButtonText, c.ink);
    pal.setColor(QPalette::Highlight, c.accent);
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::ToolTipBase, c.ink);
    pal.setColor(QPalette::ToolTipText, Qt::white);
    pal.setColor(QPalette::PlaceholderText, c.muted);
    pal.setColor(QPalette::Link, c.accent);
    pal.setColor(QPalette::Mid, c.rule);
    pal.setColor(QPalette::Disabled, QPalette::Text, c.muted);
    pal.setColor(QPalette::Disabled, QPalette::WindowText, c.muted);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, c.muted);
    app.setPalette(pal);

    app.setFont(uiFont(14));
    app.setStyleSheet(styleSheet());
    app.setWindowIcon(appIcon());
}

QPixmap brandMark(int logicalSize, qreal devicePixelRatio)
{
    return renderSvg(QStringLiteral(":/brand/assay-mark.svg"),
                     QSize(logicalSize, logicalSize), devicePixelRatio);
}

QIcon appIcon()
{
    QIcon icon;
    for (int size : {16, 20, 24, 32, 40, 48, 64, 128, 256})
        icon.addPixmap(renderSvg(QStringLiteral(":/brand/assay-icon.svg"), QSize(size, size), 1.0));
    return icon;
}

} // namespace Theme
