#include "ui/Theme.h"

#include "ui/HoverTip.h"
#include "ui/Motion.h"

#include <QApplication>
#include <QGuiApplication>
#include <QIconEngine>
#include <QListWidget>
#include <QStyleHints>
#include <QTableWidget>
#include <QFile>
#include <QFontDatabase>
#include <QPainter>
#include <QPalette>
#include <QProxyStyle>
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

Theme::Palette makeLight()
{
    Theme::Palette p;
    p.rail = QColor(0xEF, 0xF2, 0xF7);
    p.railHover = QColor(0xE4, 0xE9, 0xF1);
    p.railSelected = QColor(0xDA, 0xE5, 0xF7);
    p.railText = QColor(0x36, 0x40, 0x4F);
    p.railMuted = QColor(0x58, 0x63, 0x74);
    p.sheet = QColor(0xF6, 0xF8, 0xFB);
    p.surface = QColor(0xFF, 0xFF, 0xFF);
    p.hover = QColor(0xF0, 0xF4, 0xFA);
    p.rule = QColor(0xCD, 0xD5, 0xE0);
    p.ruleSoft = QColor(0xE1, 0xE6, 0xEE);
    p.ink = QColor(0x14, 0x1B, 0x26);
    p.ink2 = QColor(0x3C, 0x47, 0x57);
    p.muted = QColor(0x5A, 0x65, 0x77);
    p.codeBg = QColor(0xEE, 0xF2, 0xF7);
    p.codeText = QColor(0x22, 0x2C, 0x3A);
    p.accent = QColor(0x17, 0x63, 0xD6);
    p.accentHover = QColor(0x13, 0x56, 0xBC);
    p.accentPressed = QColor(0x0F, 0x48, 0x9F);
    p.onAccent = QColor(0xFF, 0xFF, 0xFF);
    p.accentPale = QColor(0x9D, 0xBD, 0xEE);
    p.selection = QColor(0xE3, 0xED, 0xFC);
    p.fill = QColor(0x17, 0x63, 0xD6);
    p.fillHover = QColor(0x13, 0x56, 0xBC);
    p.fillPressed = QColor(0x0F, 0x48, 0x9F);
    p.onFill = QColor(0xFF, 0xFF, 0xFF);
    p.upload = QColor(0x76, 0x46, 0xD3);
    p.ok = QColor(0x16, 0x74, 0x3F);
    p.okTint = QColor(0xE6, 0xF4, 0xEB);
    p.stale = QColor(0x85, 0x57, 0x00);
    p.staleTint = QColor(0xFB, 0xF2, 0xDF);
    p.failed = QColor(0xB3, 0x26, 0x1E);
    p.failedTint = QColor(0xFC, 0xEB, 0xEA);
    p.neutralTint = QColor(0xEB, 0xEF, 0xF5);
    return p;
}

Theme::Palette makeDark()
{
    Theme::Palette p;
    p.rail = QColor(0x1A, 0x20, 0x2B);
    p.railHover = QColor(0x23, 0x2B, 0x39);
    p.railSelected = QColor(0x1D, 0x3A, 0x61);
    p.railText = QColor(0xD3, 0xDA, 0xE6);
    p.railMuted = QColor(0x99, 0xA4, 0xB6);
    p.sheet = QColor(0x13, 0x18, 0x21);
    p.surface = QColor(0x1C, 0x22, 0x2D);
    p.hover = QColor(0x22, 0x2A, 0x37);
    p.rule = QColor(0x3A, 0x44, 0x56);
    p.ruleSoft = QColor(0x2A, 0x32, 0x41);
    p.ink = QColor(0xF1, 0xF4, 0xF9);
    p.ink2 = QColor(0xC8, 0xD0, 0xDD);
    p.muted = QColor(0x9D, 0xA8, 0xB9);
    p.codeBg = QColor(0x10, 0x14, 0x1C);
    p.codeText = QColor(0xDA, 0xE1, 0xEC);
    p.accent = QColor(0x4A, 0xA0, 0xFF);
    p.accentHover = QColor(0x6B, 0xB2, 0xFF);
    p.accentPressed = QColor(0x36, 0x88, 0xE6);
    p.onAccent = QColor(0x07, 0x16, 0x27);
    p.accentPale = QColor(0x2C, 0x55, 0x87);
    p.selection = QColor(0x1D, 0x35, 0x53);
    p.fill = QColor(0x1F, 0x6F, 0xE5);
    p.fillHover = QColor(0x1C, 0x66, 0xD3);
    p.fillPressed = QColor(0x18, 0x57, 0xB5);
    p.onFill = QColor(0xFF, 0xFF, 0xFF);
    p.upload = QColor(0xA8, 0x82, 0xFF);
    p.ok = QColor(0x3D, 0xD2, 0x73);
    p.okTint = QColor(0x17, 0x34, 0x25);
    p.stale = QColor(0xE8, 0xB8, 0x4F);
    p.staleTint = QColor(0x3A, 0x30, 0x1A);
    p.failed = QColor(0xFF, 0x80, 0x78);
    p.failedTint = QColor(0x45, 0x23, 0x2A);
    p.neutralTint = QColor(0x26, 0x2E, 0x3C);
    return p;
}

// The light page with a little more contrast between the canvas and the areas around it.
Theme::Palette makeLightEditor()
{
    Theme::Palette p = makeLight();
    p.sheet = QColor(0xF4, 0xF6, 0xFA);    // canvas
    p.surface = QColor(0xFF, 0xFF, 0xFF);  // toolbar, inspector, bottom panel
    p.hover = QColor(0xEC, 0xF1, 0xF8);
    p.ruleSoft = QColor(0xDB, 0xE1, 0xEA);
    p.codeBg = QColor(0xFF, 0xFF, 0xFF);   // fields
    return p;
}

Theme::Palette makeDarkEditor()
{
    Theme::Palette p;
    p.rail = QColor(0x15, 0x1A, 0x22);
    p.railHover = QColor(0x25, 0x2C, 0x37);
    p.railSelected = QColor(0x22, 0x36, 0x55);
    p.railText = QColor(0xD0, 0xD7, 0xE1);
    p.railMuted = QColor(0x96, 0xA1, 0xB1);
    p.sheet = QColor(0x12, 0x16, 0x1D);   // canvas
    p.surface = QColor(0x1A, 0x1F, 0x28); // toolbar, inspector, bottom panel
    p.hover = QColor(0x23, 0x2A, 0x35);
    p.rule = QColor(0x38, 0x41, 0x50);
    p.ruleSoft = QColor(0x28, 0x2F, 0x3B);
    p.ink = QColor(0xE9, 0xED, 0xF3);
    p.ink2 = QColor(0xBC, 0xC5, 0xD2);
    p.muted = QColor(0x93, 0x9E, 0xAE);
    p.codeBg = QColor(0x10, 0x14, 0x1A);
    p.codeText = QColor(0xD6, 0xDD, 0xE7);
    p.accent = QColor(0x5B, 0x9B, 0xF3);
    p.accentHover = QColor(0x78, 0xAE, 0xF6);
    p.accentPressed = QColor(0x46, 0x86, 0xDF);
    p.onAccent = QColor(0x0A, 0x15, 0x24);
    p.accentPale = QColor(0x2F, 0x50, 0x7D);
    p.selection = QColor(0x20, 0x31, 0x4B);
    p.fill = QColor(0x2A, 0x6A, 0xD0);
    p.fillHover = QColor(0x25, 0x60, 0xBE);
    p.fillPressed = QColor(0x20, 0x53, 0xA5);
    p.onFill = QColor(0xFF, 0xFF, 0xFF);
    p.upload = QColor(0xA5, 0x86, 0xEE);
    p.ok = QColor(0x4F, 0xBD, 0x7D);
    p.okTint = QColor(0x1A, 0x31, 0x26);
    p.stale = QColor(0xDD, 0xA9, 0x4B);
    p.staleTint = QColor(0x36, 0x2D, 0x1B);
    p.failed = QColor(0xEC, 0x7B, 0x73);
    p.failedTint = QColor(0x3B, 0x22, 0x26);
    p.neutralTint = QColor(0x25, 0x2C, 0x37);
    return p;
}

AppSettings::Appearance g_appearance = AppSettings::Appearance::Light; // until apply()
bool g_dark = false;
AppSettings::Animations g_animations = AppSettings::Animations::System;

bool windowsIsDark()
{
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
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

static QPixmap svgPixmap(const QString &resource, const QColor &color, int logicalSize, qreal devicePixelRatio);

const Palette &lightPalette()
{
    static const Palette palette = makeLight();
    return palette;
}

const Palette &darkPalette()
{
    static const Palette palette = makeDark();
    return palette;
}

const Palette &editorPalette()
{
    static const Palette light = makeLightEditor(), dark = makeDarkEditor();
    return g_dark ? dark : light;
}

const Palette &colors(const QWidget *widget)
{
    for (const QWidget *w = widget; w; w = w->parentWidget()) {
        if (w->property(kEditorProperty).toBool())
            return editorPalette();
    }
    return colors();
}

const Palette &colors() { return g_dark ? darkPalette() : lightPalette(); }
bool isDark() { return g_dark; }

Notifier *notifier()
{
    static Notifier instance;
    return &instance;
}

namespace {

// Colours that were handed to single table and list entries.
void recolourEntries(const Palette &from, const Palette &to)
{
    static QColor Palette::*const roles[] = {&Palette::ink, &Palette::ink2, &Palette::muted, &Palette::accent,
                                             &Palette::ok, &Palette::stale, &Palette::failed};
    const auto translate = [&](auto *item) {
        if (!item || item->foreground().style() == Qt::NoBrush)
            return;
        for (QColor Palette::*role : roles) {
            if (item->foreground().color() == from.*role) {
                item->setForeground(to.*role);
                return;
            }
        }
    };
    for (QWidget *w : QApplication::allWidgets()) {
        if (auto *table = qobject_cast<QTableWidget *>(w)) {
            for (int r = 0; r < table->rowCount(); ++r) {
                for (int c = 0; c < table->columnCount(); ++c)
                    translate(table->item(r, c));
            }
        } else if (auto *list = qobject_cast<QListWidget *>(w)) {
            for (int r = 0; r < list->count(); ++r)
                translate(list->item(r));
        }
    }
}

void paintApplication(QApplication &app);

} // namespace

void setAppearance(AppSettings::Appearance appearance)
{
    g_appearance = appearance;
    const bool dark = appearance == AppSettings::Appearance::Dark || (appearance == AppSettings::Appearance::System && windowsIsDark());
    if (dark == g_dark)
        return;
    const Palette &from = colors();
    g_dark = dark;
    paintApplication(*qApp);
    recolourEntries(from, colors());
    for (QWidget *w : QApplication::topLevelWidgets()) {
        if (w->isWindow() && w->isVisible())
            tintTitleBar(w);
    }
    for (QWidget *w : QApplication::allWidgets())
        w->update();
    emit notifier()->changed();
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
    return svgPixmap(QStringLiteral(":/icons/%1.svg").arg(name), color, logicalSize, devicePixelRatio);
}

static QPixmap svgPixmap(const QString &resource, const QColor &color, int logicalSize, qreal devicePixelRatio)
{
    QFile file(resource);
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

namespace {

class PaletteIcon : public QIconEngine
{
public:
    PaletteIcon(QString name, QColor Palette::*colour, bool editor = false)
        : m_name(std::move(name))
        , m_colour(colour)
        , m_editor(editor)
    {
    }
    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State, qreal scale) override
    {
        QColor colour = (m_editor ? editorPalette() : colors()).*m_colour;
        if (mode == QIcon::Disabled)
            colour = m_editor ? editorPalette().rule : isDark() ? colour.darker(170) : colour.lighter(170);
        return iconPixmap(m_name, colour, qMin(size.width(), size.height()), scale);
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override { return scaledPixmap(size, mode, state, 1.0); }
    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        painter->drawPixmap(rect, scaledPixmap(rect.size(), mode, state, painter->device()->devicePixelRatioF()));
    }
    QIconEngine *clone() const override { return new PaletteIcon(*this); }

private:
    QString m_name;
    QColor Palette::*m_colour;
    bool m_editor;
};

} // namespace

QIcon editorIcon(const QString &name, QColor Palette::*colour) { return QIcon(new PaletteIcon(name, colour, true)); }
QIcon icon(const QString &name, QColor Palette::*colour) { return QIcon(new PaletteIcon(name, colour)); }

void setAnimations(AppSettings::Animations animations) { g_animations = animations; }

bool animationsEnabled()
{
    if (g_animations != AppSettings::Animations::System)
        return g_animations == AppSettings::Animations::On;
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
    const BOOL dark = isDark();
    DwmSetWindowAttribute(handle, 20, &dark, sizeof dark); // light or dark buttons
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

static QString filledIn(QString qss, const Palette &c, bool dark);

static QString themeFile(const QString &name)
{
    QFile file(QStringLiteral(":/theme/%1.qss").arg(name));
    return file.open(QIODevice::ReadOnly | QIODevice::Text) ? QString::fromUtf8(file.readAll()) : QString();
}

QString styleSheet() { return filledIn(themeFile(QStringLiteral("assay")), colors(), isDark()); }

QString editorStyleSheet()
{
    return filledIn(themeFile(QStringLiteral("assay")) + themeFile(QStringLiteral("topology-toolbar")) + themeFile(QStringLiteral("topology-inspector"))
                        + themeFile(QStringLiteral("topology-panel")) + themeFile(QStringLiteral("topology-page")), editorPalette(), isDark());
}

static QString filledIn(QString qss, const Palette &c, bool dark)
{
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
        {QStringLiteral("onAccent"), c.onAccent},
        {QStringLiteral("selection"), c.selection},
        {QStringLiteral("fill"), c.fill},
        {QStringLiteral("fillHover"), c.fillHover},
        {QStringLiteral("fillPressed"), c.fillPressed},
        {QStringLiteral("onFill"), c.onFill},
        {QStringLiteral("upload"), c.upload},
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

    qss.replace(QStringLiteral("{{icons}}"), dark ? QStringLiteral(":/icons/dark") : QStringLiteral(":/icons/qss"));
    qss.replace(QStringLiteral("{{sans}}"), sansFamily());
    qss.replace(QStringLiteral("{{display}}"), displayFamily());
    qss.replace(QStringLiteral("{{mono}}"), monoFamily());
    return qss;
}

namespace {

void paintApplication(QApplication &app)
{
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
    pal.setColor(QPalette::HighlightedText, c.onAccent);
    pal.setColor(QPalette::ToolTipBase, c.surface);
    pal.setColor(QPalette::ToolTipText, c.ink);
    pal.setColor(QPalette::PlaceholderText, c.muted);
    pal.setColor(QPalette::Link, c.accent);
    pal.setColor(QPalette::Light, c.surface);
    pal.setColor(QPalette::Midlight, c.ruleSoft);
    pal.setColor(QPalette::Mid, c.rule);
    pal.setColor(QPalette::Dark, c.rule);
    pal.setColor(QPalette::Shadow, c.rail);
    pal.setColor(QPalette::Disabled, QPalette::Text, c.muted);
    pal.setColor(QPalette::Disabled, QPalette::WindowText, c.muted);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, c.muted);
    app.setPalette(pal);
    app.setStyleSheet(styleSheet());
}

} // namespace

void apply(QApplication &app, AppSettings::Appearance appearance)
{
    // Fusion draws every widget the same way on all platforms, so QSS applies
    // predictably (the native Windows style ignores parts of a stylesheet).
    class Style : public QProxyStyle
    {
    public:
        using QProxyStyle::QProxyStyle;
        int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget, QStyleHintReturn *data) const override
        {
            return hint == SH_ToolTip_WakeUpDelay ? HoverTip::kWakeUpMs : QProxyStyle::styleHint(hint, option, widget, data);
        }
    };
    if (QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion")))
        app.setStyle(new Style(fusion));
    app.setFont(uiFont(14));
    app.setWindowIcon(appIcon());
    g_appearance = appearance;
    g_dark = appearance == AppSettings::Appearance::Dark || (appearance == AppSettings::Appearance::System && windowsIsDark());
    paintApplication(app);
    Motion::install(app);
    HoverTip::install(app);
    static bool connected = false;
    if (!connected) {
        connected = true;
        QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, notifier(), [] {
            if (g_appearance == AppSettings::Appearance::System)
                Theme::setAppearance(g_appearance);
        });
    }
}

QPixmap brandMark(int logicalSize, qreal devicePixelRatio)
{
    return svgPixmap(QStringLiteral(":/brand/assay-mark.svg"), colors().accent, logicalSize, devicePixelRatio);
}

QIcon appIcon()
{
    QIcon icon;
    for (int size : {16, 20, 24, 32, 40, 48, 64, 128, 256})
        icon.addPixmap(renderSvg(QStringLiteral(":/brand/assay-icon.svg"), QSize(size, size), 1.0));
    return icon;
}

} // namespace Theme
