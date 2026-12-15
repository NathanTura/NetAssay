#include "widgets/PacketTimeline.h"

#include "ui/Theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <algorithm>

PacketTimeline::PacketTimeline(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setAccessibleName(QStringLiteral("Packets over time"));
}

void PacketTimeline::setPackets(const QList<PacketSummary> &packets)
{
    m_bars.clear();
    m_firstRow.clear();
    m_barOfRow.clear();
    m_current = -1;
    m_duration = 0;
    if (packets.size() > 1) {
        const auto [first, last] = std::minmax_element(packets.cbegin(), packets.cend(), [](const PacketSummary &a, const PacketSummary &b) {
            return a.timeEpoch < b.timeEpoch;
        });
        m_start = first->timeEpoch;
        m_duration = last->timeEpoch - first->timeEpoch;
    }
    if (m_duration > 0) {
        m_bars.fill(0, kBars);
        m_firstRow.fill(-1, kBars);
        for (int row = 0; row < packets.size(); ++row) {
            const int bar = qBound(0, int((packets.at(row).timeEpoch - m_start) / m_duration * kBars), kBars - 1);
            ++m_bars[bar];
            m_barOfRow << bar;
            if (m_firstRow.at(bar) < 0)
                m_firstRow[bar] = row;
        }
    }
    setVisible(m_duration > 0); // one packet, or all at the same moment: nothing to draw
    setAccessibleDescription(QStringLiteral("%1 packets in %2 seconds").arg(packets.size()).arg(m_duration, 0, 'f', 3));
    update();
}

void PacketTimeline::setCurrent(int row)
{
    m_current = row >= 0 && row < m_barOfRow.size() ? m_barOfRow.at(row) : -1;
    update();
}

int PacketTimeline::barAt(double x) const
{
    return m_bars.isEmpty() ? -1 : qBound(0, int(x / width() * kBars), kBars - 1);
}

void PacketTimeline::paintEvent(QPaintEvent *)
{
    if (m_bars.isEmpty())
        return;
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    const double base = height() - 16;
    const double step = double(width()) / kBars;
    const int most = *std::max_element(m_bars.cbegin(), m_bars.cend());
    p.fillRect(QRectF(0, base, width(), 1), c.rule);
    for (int i = 0; i < kBars; ++i) {
        if (m_bars.at(i) == 0)
            continue;
        const double h = qMax(2.0, (base - 4) * m_bars.at(i) / most);
        p.fillRect(QRectF(i * step, base - h, qMax(1.5, step - 1.5), h), i == m_current ? c.ink : c.accent);
    }
    p.setFont(Theme::uiFont(11));
    p.setPen(c.muted);
    const QRectF below(0, base + 2, width(), 14);
    p.drawText(below, Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("0 s"));
    p.drawText(below, Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("%1 s").arg(m_duration, 0, 'f', m_duration < 1 ? 3 : 1));
    p.drawText(below, Qt::AlignHCenter | Qt::AlignVCenter, QStringLiteral("at most %1 packets per bar").arg(most));
}

void PacketTimeline::mousePressEvent(QMouseEvent *event)
{
    // The nearest bar with packets, so that thin bars are easy to hit.
    const int bar = barAt(event->position().x());
    for (int distance = 0; bar >= 0 && distance < kBars; ++distance) {
        for (const int b : {bar - distance, bar + distance}) {
            if (b >= 0 && b < kBars && m_firstRow.at(b) >= 0) {
                emit packetChosen(m_firstRow.at(b));
                return;
            }
        }
    }
}

void PacketTimeline::mouseMoveEvent(QMouseEvent *event)
{
    const int bar = barAt(event->position().x());
    if (bar >= 0)
        setToolTip(QStringLiteral("%1 packets around %2 s").arg(m_bars.at(bar)).arg(m_duration * (bar + 0.5) / kBars, 0, 'f', 3));
}
