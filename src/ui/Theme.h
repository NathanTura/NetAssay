#pragma once

#include "core/AppSettings.h"
#include "core/Measurement.h"

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QObject>
#include <QPixmap>
#include <QString>

class QApplication;
class QWidget;

// The Assay design system: one set of tokens used by both the QSS stylesheet
// (resources/theme/assay.qss, where {{token}} placeholders are replaced) and the
// C++ code that paints custom widgets (stamps, navigation, rail line-work).
namespace Theme {

struct Palette
{
    // Sidebar.
    QColor rail;         // ground, slightly darker than the content
    QColor railHover;
    QColor railSelected;
    QColor railText;
    QColor railMuted;

    // Content.
    QColor sheet;    // page ground
    QColor surface;  // inputs, menus, inspector
    QColor hover;    // table row under the mouse
    QColor rule;     // borders of controls
    QColor ruleSoft; // separators
    QColor ink;      // primary text
    QColor ink2;     // secondary text
    QColor muted;    // tertiary text, still >= 4.5:1
    QColor codeBg;   // command blocks
    QColor codeText;

    // The one accent: primary action, selection, focus, work in progress.
    QColor accent;
    QColor accentHover;
    QColor accentPressed;
    QColor onAccent; // text and symbols on the accent
    QColor accentPale; // an older value on the same scale
    QColor selection;

    // Filled buttons: deep enough for white text in both appearances.
    QColor fill, fillHover, fillPressed, onFill;

    // Data sent, next to data received in the accent colour.
    QColor upload;

    // Status, used only for status; each has a quiet background.
    QColor ok, okTint;
    QColor stale, staleTint;
    QColor failed, failedTint;
    QColor neutralTint;
};

// The palette in use. Painted parts read it every time they draw; everything
// else listens to notifier().
const Palette &colors();
const Palette &lightPalette();
const Palette &darkPalette();
// The network editor (Topology page): its own shades of the appearance in use, because
// a drawing area needs other contrasts than a page. Its root widget carries kEditorProperty.
const Palette &editorPalette();
inline constexpr char kEditorProperty[] = "networkEditor";
// The palette of the place where this widget stands.
const Palette &colors(const QWidget *widget);
bool isDark();

// Light, dark, or whatever Windows uses; takes effect at once.
void setAppearance(AppSettings::Appearance appearance);

class Notifier : public QObject
{
    Q_OBJECT
signals:
    void changed();
};
Notifier *notifier();

// Text and symbol colour of a status, and its quiet background.
QColor stateColor(MeasurementState state);
QColor stateTint(MeasurementState state);

// An icon of the app's own set (resources/icons). It is drawn in a colour of the
// palette, so it follows when the appearance changes.
QIcon icon(const QString &name, QColor Palette::*colour);
QIcon editorIcon(const QString &name, QColor Palette::*colour); // in the editor's palette
QPixmap iconPixmap(const QString &name, const QColor &color, int logicalSize, qreal devicePixelRatio);

// The choice in the settings; by default what Windows is set to.
bool animationsEnabled();
void setAnimations(AppSettings::Animations animations); // takes effect at once

// Gives a window's native title bar the colour of the sidebar (Windows 11).
void tintTitleBar(QWidget *window);

// Font families actually used (first installed candidate).
QString sansFamily();
QString displayFamily(); // Segoe UI Variable's Display optical size, for 20 px and up
QString monoFamily();

QFont uiFont(int pixelSize, int weight = QFont::Normal);
QFont monoFont(int pixelSize, int weight = QFont::Normal);

// The stylesheet with every {{token}} replaced. Empty if the resource is missing.
QString styleSheet();
// The same rules in the editor's palette, followed by resources/theme/topology-*.qss.
QString editorStyleSheet();

// Fusion style + palette + font + stylesheet + window icon.
void apply(QApplication &app, AppSettings::Appearance appearance = AppSettings::Appearance::Light);

// Brand assets rendered from SVG.
QPixmap brandMark(int logicalSize, qreal devicePixelRatio);
QIcon appIcon();

} // namespace Theme
