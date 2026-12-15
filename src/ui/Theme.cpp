#include "ui/Theme.h"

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
    p.accentPale    = QColor(0x8F, 0xB5, 0xAD);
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

Theme::Palette makeDark()
{
    Theme::Palette p;
    p.rail          = QColor(0x18, 0x1B, 0x1A);
    p.railHover     = QColor(0x23, 0x28, 0x27);
    p.railSelected  = QColor(0x2B, 0x32, 0x30);
    p.railText      = QColor(0xD5, 0xDA, 0xD7);
    p.railMuted     = QColor(0x9D, 0xA5, 0xA1);
    p.sheet         = QColor(0x1E, 0x21, 0x20);
    p.surface       = QColor(0x27, 0x2B, 0x29);
    p.hover         = QColor(0x25, 0x29, 0x27);
    p.rule          = QColor(0x42, 0x48, 0x45);
    p.ruleSoft      = QColor(0x2E, 0x33, 0x31);
    p.ink           = QColor(0xED, 0xF0, 0xEE);
    p.ink2          = QColor(0xC6, 0xCC, 0xC9);
    p.muted         = QColor(0xA3, 0xAB, 0xA7);
    p.codeBg        = QColor(0x19, 0x1C, 0x1B);
    p.codeText      = QColor(0xDB, 0xE0, 0xDD);
    p.accent        = QColor(0x4F, 0xB8, 0xA3);
    p.accentHover   = QColor(0x66, 0xC7, 0xB3);
    p.accentPressed = QColor(0x3D, 0x9F, 0x8B);
    p.onAccent      = QColor(0x0B, 0x1C, 0x18);
    p.accentPale    = QColor(0x2F, 0x6A, 0x5E);
    p.selection     = QColor(0x22, 0x40, 0x3A);
    p.ok            = QColor(0x63, 0xC7, 0x8E);
    p.okTint        = QColor(0x1F, 0x35, 0x28);
    p.stale         = QColor(0xE3, 0xB4, 0x55);
    p.staleTint     = QColor(0x3B, 0x31, 0x1A);
    p.failed        = QColor(0xF2, 0x8E, 0x82);
    p.failedTint    = QColor(0x43, 0x26, 0x20);
    p.neutralTint   = QColor(0x2C, 0x31, 0x2F);
    return p;
}

AppSettings::Appearance g_appearance = AppSettings::Appearance::Light; // until apply()
bool g_dark = false;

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
    PaletteIcon(QString name, QColor Palette::*colour)
        : m_name(std::move(name))
        , m_colour(colour)
    {
    }
    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State, qreal scale) override
    {
        QColor colour = colors().*m_colour;
        if (mode == QIcon::Disabled)
            colour = isDark() ? colour.darker(170) : colour.lighter(170);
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
};

} // namespace

QIcon icon(const QString &name, QColor Palette::*colour) { return QIcon(new PaletteIcon(name, colour)); }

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
        {QStringLiteral("onAccent"), c.onAccent},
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

    qss.replace(QStringLiteral("{{icons}}"), isDark() ? QStringLiteral(":/icons/dark") : QStringLiteral(":/icons/qss"));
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
    if (QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion")))
        app.setStyle(fusion);
    app.setFont(uiFont(14));
    app.setWindowIcon(appIcon());
    g_appearance = appearance;
    g_dark = appearance == AppSettings::Appearance::Dark || (appearance == AppSettings::Appearance::System && windowsIsDark());
    paintApplication(app);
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
