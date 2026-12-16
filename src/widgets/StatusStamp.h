#pragma once

#include "core/Measurement.h"
#include "widgets/TableStyle.h"

#include <QWidget>

// The status mark: a small symbol and a word. Every state has its own shape, so
// the status never depends on colour alone.
//   OK           filled disc with a tick     Failed       filled disc with a cross
//   Pending      ring with a moving part     Unavailable  ring with a bar through it
//   Stale        clock                       Not tested   empty ring
namespace Stamp {

QFont font();
QString text(MeasurementState state); // "Not tested"
// Draws only the symbol, 12 x 12.
void paintSymbol(QPainter *painter, const QPointF &centre, MeasurementState state);

// As a chip with a quiet background, or plain (in table cells).
QSize sizeFor(MeasurementState state, bool chip = true);
void paint(QPainter *painter, const QRect &box, MeasurementState state, bool chip = true);

} // namespace Stamp

// The mark as a standalone widget (legend, headers, state panels).
class StatusStamp : public QWidget
{
    Q_OBJECT

public:
    explicit StatusStamp(MeasurementState state = MeasurementState::NotTested,
                         QWidget *parent = nullptr);

    void setState(MeasurementState state);
    MeasurementState state() const { return m_state; }
    // Without the background, for use in running text.
    void setPlain(bool plain);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    MeasurementState m_state;
    bool m_plain = false;
};

// Draws the mark inside a table cell. The cell's model must return the state
// (as int) for the role given to the constructor.
class StampDelegate : public RowDelegate
{
    Q_OBJECT

public:
    StampDelegate(int stateRole, QObject *parent = nullptr);

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool hasSelectableText() const override { return false; }

private:
    int m_stateRole;
};
