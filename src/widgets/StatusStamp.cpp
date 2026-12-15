#include "widgets/StatusStamp.h"

#include "ui/Theme.h"

#include <QPainter>

namespace {
constexpr int kSymbol = 12;
constexpr int kGap = 6;
constexpr int kPadX = 8;
constexpr int kChipHeight = 22;
} // namespace

namespace Stamp {

QFont font() { return Theme::uiFont(12, QFont::DemiBold); }

QString text(MeasurementState state)
{
    const QString label = MeasurementText::stateLabel(state); // "NOT TESTED"
    return label.size() <= 2 ? label : label.left(1) + label.mid(1).toLower();
}

void paintSymbol(QPainter *p, const QPointF &centre, MeasurementState state)
{
    const QColor ink = Theme::stateColor(state);
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->translate(centre);
    const QRectF disc(-5.25, -5.25, 10.5, 10.5);
    const QPen line(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    const QPen onDisc(Theme::isDark() ? Theme::colors().sheet : QColor(Qt::white), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);

    switch (state) {
    case MeasurementState::Ok:
    case MeasurementState::Failed:
        p->setPen(Qt::NoPen);
        p->setBrush(ink);
        p->drawEllipse(disc.adjusted(-0.5, -0.5, 0.5, 0.5));
        p->setPen(onDisc);
        if (state == MeasurementState::Ok) {
            p->setBrush(Qt::NoBrush);
            p->drawPolyline(QPolygonF({{-2.5, 0.2}, {-0.7, 2.0}, {2.6, -1.7}}));
        } else {
            p->drawLine(QPointF(-1.8, -1.8), QPointF(1.8, 1.8));
            p->drawLine(QPointF(1.8, -1.8), QPointF(-1.8, 1.8));
        }
        break;
    case MeasurementState::Pending:
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(Theme::colors().rule, 1.6));
        p->drawEllipse(disc);
        p->setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap));
        p->drawArc(disc, 90 * 16, -110 * 16);
        break;
    case MeasurementState::Stale:
        p->setBrush(Qt::NoBrush);
        p->setPen(line);
        p->drawEllipse(disc);
        p->drawPolyline(QPolygonF({{0, -2.6}, {0, 0.3}, {2.0, 1.3}}));
        break;
    case MeasurementState::Unavailable:
        p->setBrush(Qt::NoBrush);
        p->setPen(line);
        p->drawEllipse(disc);
        p->drawLine(QPointF(-3.6, 3.6), QPointF(3.6, -3.6));
        break;
    case MeasurementState::NotTested:
        p->setBrush(Qt::NoBrush);
        p->setPen(line);
        p->drawEllipse(disc);
        break;
    }
    p->restore();
}

QSize sizeFor(MeasurementState state, bool chip)
{
    const int w = kSymbol + kGap + QFontMetrics(font()).horizontalAdvance(text(state));
    return {w + (chip ? 2 * kPadX + 2 : 0), kChipHeight};
}

void paint(QPainter *painter, const QRect &box, MeasurementState state, bool chip)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    if (chip) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(Theme::stateTint(state));
        painter->drawRoundedRect(box, 4, 4);
    }
    const qreal left = box.left() + (chip ? kPadX : 0);
    paintSymbol(painter, QPointF(left + kSymbol / 2.0, box.top() + box.height() / 2.0 + 0.5), state);

    // Colour is kept for the states that need attention; the rest is plain text.
    const bool loud = state == MeasurementState::Failed || state == MeasurementState::Stale || chip;
    painter->setPen(loud ? Theme::stateColor(state)
                         : state == MeasurementState::Ok ? Theme::colors().ink2 : Theme::colors().muted);
    painter->setFont(chip ? font() : Theme::uiFont(13, QFont::Medium));
    painter->drawText(QRectF(left + kSymbol + kGap, box.top(), box.width() + 20, box.height()),
                      Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, text(state));
    painter->restore();
}

} // namespace Stamp

// ---------------------------------------------------------------------------

StatusStamp::StatusStamp(MeasurementState state, QWidget *parent)
    : QWidget(parent)
    , m_state(state)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setState(state);
}

void StatusStamp::setState(MeasurementState state)
{
    m_state = state;
    setAccessibleName(MeasurementText::stateLabel(state));
    setToolTip(MeasurementText::stateMeaning(state));
    updateGeometry();
    update();
}

void StatusStamp::setPlain(bool plain)
{
    m_plain = plain;
    updateGeometry();
    update();
}

QSize StatusStamp::sizeHint() const
{
    return Stamp::sizeFor(m_state, !m_plain) + QSize(m_plain ? 6 : 0, 0);
}

void StatusStamp::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    Stamp::paint(&painter, rect(), m_state, !m_plain);
}

// ---------------------------------------------------------------------------

StampDelegate::StampDelegate(int stateRole, QObject *parent)
    : RowDelegate(parent)
    , m_stateRole(stateRole)
{
}

void StampDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const
{
    paintGround(painter, option, index);
    const auto state = static_cast<MeasurementState>(index.data(m_stateRole).toInt());
    const QRect box(option.rect.left() + TableStyle::kPadding, option.rect.center().y() - kChipHeight / 2,
                    option.rect.width() - TableStyle::kPadding, kChipHeight);
    Stamp::paint(painter, box, state, false);
}

QSize StampDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const
{
    const auto state = static_cast<MeasurementState>(index.data(m_stateRole).toInt());
    return {Stamp::sizeFor(state, false).width() + 2 * TableStyle::kPadding + 8, kChipHeight + 12};
}
