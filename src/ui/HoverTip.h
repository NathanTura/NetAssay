#pragma once

#include <QRect>
#include <QString>

class QApplication;
class QPoint;
class QWidget;

// The card that explains what is under the mouse. It replaces the plain tooltip
// everywhere: a title, and what it means in everyday words.
//
// Where the words come from, in this order: the widget itself (TipSource), the
// cell of a table, setToolTip(), and at last the glossary, which knows the
// technical words of headings, labels and cells.
struct Tip
{
    QString title;
    QString body;
    QRect area; // what it is about, in the widget; empty: the whole widget

    bool isEmpty() const { return title.isEmpty() && body.isEmpty(); }
};

// For painted widgets that show more than one thing.
class TipSource
{
public:
    virtual ~TipSource() = default;
    virtual Tip tipAt(const QPoint &pos) const = 0;
};

namespace HoverTip {

void install(QApplication &app);

// What would be shown there; also for tests.
Tip find(QWidget *widget, const QPoint &pos);
QWidget *shown(); // the card, when it is visible
void hide();

constexpr int kWakeUpMs = 420; // the mouse has to rest this long
constexpr int kWidth = 320;

} // namespace HoverTip

namespace Glossary {

// "TIME-WAIT" -> what it is. Empty when the word is not known.
Tip explain(const QString &word);
QStringList words();

} // namespace Glossary
