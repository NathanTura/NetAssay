#pragma once

#include <QEasingCurve>
#include <QRect>
#include <functional>
#include <optional>

class QAbstractButton;
class QApplication;
class QDialog;
class QWidget;

// Movement in the interface, in one place so that it feels the same everywhere.
//
// Rules: it explains a change that really happened, it is short, and nothing
// ever waits for it: an action runs at once and the movement accompanies it.
// With "Animation effects" switched off in Windows everything simply jumps to
// its end state, and the same information is shown without moving.
namespace Motion {

constexpr int kQuick = 120;  // menus and other things used all the time
constexpr int kNormal = 180; // indicators, switches, content that arrives
constexpr int kSlow = 420;   // a connection that comes back

bool enabled();
void overrideForTests(std::optional<bool> on);

// Once per application: menus and lists open from where they were asked for,
// and the line under tabs travels to the chosen tab.
void install(QApplication &app);

// Runs step(0..1). A running one with the same name on this owner is replaced.
// Without animations step(1) and done() are called at once.
void run(QObject *owner, const char *name, int ms, const std::function<void(double)> &step,
         const std::function<void()> &done = {}, QEasingCurve::Type curve = QEasingCurve::OutCubic);
void cancel(QObject *owner, const char *name);

// The button shows a turning ring for as long as its work runs. It does not
// enable or disable anything: that stays with the page.
void setBusy(QAbstractButton *button, bool busy);
bool isBusy(const QAbstractButton *button);

// A tick with one short pulse. Only after something succeeded.
void confirm(QAbstractButton *button);

// New content is uncovered from top to bottom, after a loading state.
void reveal(QWidget *content);

// Dims the window behind a dialog for as long as the dialog is open.
void stage(QWidget *window, QDialog *dialog);

// A popup grows out of the thing that opened it (global coordinates).
void growFrom(QWidget *popup, const QRect &origin);

} // namespace Motion
