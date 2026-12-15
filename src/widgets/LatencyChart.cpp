#include "widgets/LatencyChart.h"

#include "ui/Theme.h"

#include <QPainter>
#include <QPainterPath>
#include <QtMath>

LatencyChart::LatencyChart(QWidget *parent)
    : QWidget(parent)
{
    setAccessibleName(QStringLiteral("Latency chart"));
    setMinimumHeight(140);
}

void LatencyChart::setChecks(const QList<HostCheck> &checks)
{
    m_checks = checks;
    double maxRtt = 0;
    int replies = 0;
    for (const HostCheck &c : checks) {
        if (c.rttMs) {
            maxRtt = qMax(maxRtt, *c.rttMs);
            ++replies;
        }
    }
    setAccessibleDescription(QStringLiteral("%1 checks, %2 replies, highest %3 ms")
                                 .arg(checks.size()).arg(replies).arg(maxRtt, 0, 'f', 1));
    update();
}

void LatencyChart::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), c.sheet);

    const QFont labelFont = Theme::monoFont(11);
    p.setFont(labelFont);
    const QFontMetrics fm(labelFont);
    const QRectF plot = QRectF(rect()).adjusted(fm.horizontalAdvance(QStringLiteral("0000 ms")) + 16, 14, -14, -24);

    if (m_checks.isEmpty()) {
        p.setPen(c.muted);
        p.setFont(Theme::uiFont(13));
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("No checks yet: the chart fills in as real checks arrive."));
        return;
    }

    double maxRtt = 0;
    for (const HostCheck &ch : m_checks) {
        if (ch.rttMs)
            maxRtt = qMax(maxRtt, *ch.rttMs);
    }
    // Round the top of the axis up to a readable value.
    double top = 1;
    for (double step : {1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0}) {
        top = step;
        if (maxRtt <= step)
            break;
    }

    // Grid: 0, top/2, top.
    p.setPen(QPen(c.ruleSoft, 1));
    for (double f : {0.0, 0.5, 1.0}) {
        const double y = plot.bottom() - f * plot.height();
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        p.setPen(c.muted);
        p.drawText(QRectF(0, y - 8, plot.left() - 6, 16), Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("%1 ms").arg(f * top, 0, 'f', top < 10 ? 1 : 0));
        p.setPen(QPen(c.ruleSoft, 1));
    }

    const int n = int(m_checks.size());
    const int slotCount = qMax(n, 30); // keep spacing stable while the history fills up
    auto xAt = [&](int i) { return plot.left() + plot.width() * (slotCount - n + i + 0.5) / slotCount; };

    // Line through consecutive replies; a missing reply breaks the line.
    QPen line(c.accent, 1.8);
    line.setJoinStyle(Qt::RoundJoin);
    p.setPen(line);
    QPainterPath path;
    bool open = false;
    for (int i = 0; i < n; ++i) {
        const HostCheck &ch = m_checks.at(i);
        if (!ch.rttMs) {
            open = false;
            continue;
        }
        const QPointF pt(xAt(i), plot.bottom() - (*ch.rttMs / top) * plot.height());
        if (open)
            path.lineTo(pt);
        else
            path.moveTo(pt);
        open = true;
    }
    p.drawPath(path);

    // Points and lost checks.
    for (int i = 0; i < n; ++i) {
        const HostCheck &ch = m_checks.at(i);
        const double x = xAt(i);
        if (ch.rttMs) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.accent);
            p.drawEllipse(QPointF(x, plot.bottom() - (*ch.rttMs / top) * plot.height()), 2.4, 2.4);
        } else {
            p.setPen(QPen(ch.resolved ? c.failed : c.stale, 2));
            p.drawLine(QPointF(x, plot.bottom() - 6), QPointF(x, plot.bottom() + 6));
        }
    }

    // Time span of what is shown.
    p.setPen(c.muted);
    const QString from = m_checks.first().time.toLocalTime().toString(QStringLiteral("HH:mm:ss"));
    const QString to = m_checks.last().time.toLocalTime().toString(QStringLiteral("HH:mm:ss"));
    p.drawText(QRectF(plot.left(), plot.bottom() + 6, plot.width(), 16), Qt::AlignLeft | Qt::AlignVCenter, from);
    p.drawText(QRectF(plot.left(), plot.bottom() + 6, plot.width(), 16), Qt::AlignRight | Qt::AlignVCenter, to);
}
