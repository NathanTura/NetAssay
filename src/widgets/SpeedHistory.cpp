#include "widgets/SpeedHistory.h"

#include "ui/Theme.h"
#include "widgets/StatusStamp.h"

#include <QMouseEvent>
#include <QPainter>

SpeedHistory::SpeedHistory(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMouseTracking(true);
    setAccessibleName(QStringLiteral("Past speed tests"));
}

void SpeedHistory::setResults(const QList<SpeedTestResult> &newestFirst)
{
    m_results.clear();
    for (int i = qMin<int>(kMost, int(newestFirst.size())) - 1; i >= 0; --i)
        m_results << newestFirst.at(i);
    setVisible(m_results.size() > 1); // one result needs no comparison
    setAccessibleDescription(QStringLiteral("%1 tests, oldest first").arg(m_results.size()));
    update();
}

QRectF SpeedHistory::plot() const { return QRectF(rect()).adjusted(64, 24, 0, -20); }

void SpeedHistory::paintEvent(QPaintEvent *)
{
    if (m_results.isEmpty())
        return;
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF area = plot();

    double most = 0;
    for (const SpeedTestResult &r : m_results)
        most = qMax(most, qMax(r.download ? r.download->mbps : 0, r.upload ? r.upload->mbps : 0));
    double top = 10;
    for (const double step : {10.0, 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0}) {
        top = step;
        if (most <= step)
            break;
    }
    p.setFont(Theme::uiFont(11));
    for (const double part : {0.0, 0.5, 1.0}) {
        const double y = area.bottom() - part * area.height();
        p.setPen(QPen(part == 0 ? c.rule : c.ruleSoft, 1));
        p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        p.setPen(c.muted);
        p.drawText(QRectF(0, y - 8, 56, 16), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1 Mbps").arg(part * top));
    }

    const QColor upColour(c.ink2.red(), c.ink2.green(), c.ink2.blue(), 130);
    const double slot = qMin(64.0, area.width() / m_results.size());
    const double bar = qMin(16.0, slot * 0.34);
    for (int i = 0; i < m_results.size(); ++i) {
        const SpeedTestResult &r = m_results.at(i);
        const double x = area.left() + 8 + i * slot;
        int n = 0;
        for (const auto &[transfer, colour] : {std::pair{&r.download, c.accent}, std::pair{&r.upload, upColour}}) {
            const double left = x + n++ * (bar + 2);
            if (*transfer) {
                const double h = qMax(1.0, area.height() * (*transfer)->mbps / top);
                p.fillRect(QRectF(left, area.bottom() - h, bar, h), colour);
            } else {
                p.setPen(QPen(c.failed, 1.5));
                const QPointF at(left + bar / 2, area.bottom() - 7);
                p.drawLine(at + QPointF(-3, -3), at + QPointF(3, 3));
                p.drawLine(at + QPointF(3, -3), at + QPointF(-3, 3));
            }
        }
        // A date under the first bar of each day, where there is room.
        const QDate day = r.time.toLocalTime().date();
        if (i == 0 || m_results.at(i - 1).time.toLocalTime().date() != day) {
            p.setPen(c.muted);
            p.setFont(Theme::uiFont(11));
            if (slot >= 34 || i == 0)
                p.drawText(QRectF(x, area.bottom() + 4, 60, 14), Qt::AlignLeft | Qt::AlignVCenter, day.toString(QStringLiteral("d MMM")));
        }
    }

    // Which bar is which.
    double x = area.left();
    for (const auto &[name, colour] : {std::pair{QStringLiteral("Download"), c.accent}, std::pair{QStringLiteral("Upload"), upColour}}) {
        p.fillRect(QRectF(x, 5, 9, 9), colour);
        p.setFont(Theme::uiFont(12));
        p.setPen(c.ink2);
        p.drawText(QRectF(x + 14, 0, 80, 18), Qt::AlignLeft | Qt::AlignVCenter, name);
        x += 92;
    }
}

void SpeedHistory::mouseMoveEvent(QMouseEvent *event)
{
    const QRectF area = plot();
    const double slot = m_results.isEmpty() ? 1 : qMin(64.0, area.width() / m_results.size());
    const int i = int((event->position().x() - area.left() - 8) / slot);
    if (i < 0 || i >= m_results.size() || event->position().x() < area.left()) {
        setToolTip({});
        return;
    }
    const SpeedTestResult &r = m_results.at(i);
    const auto speed = [](const std::optional<SpeedTransfer> &t) {
        return t ? QStringLiteral("%1 Mbps").arg(t->mbps, 0, 'f', 1) : QStringLiteral("not measured");
    };
    setToolTip(QStringLiteral("%1\nDownload %2\nUpload %3")
                   .arg(r.time.toLocalTime().toString(QStringLiteral("d MMM yyyy, HH:mm")), speed(r.download), speed(r.upload)));
}
