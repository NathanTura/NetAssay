#include "widgets/TracePath.h"

#include "ui/Theme.h"

#include <QLabel>
#include <QMouseEvent>
#include <QPainter>

TracePath::TracePath(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMouseTracking(true);
    setAccessibleName(QStringLiteral("Path to the target"));
}

QSize TracePath::sizeHint() const { return {600, (hopCount() + 1) * kRow + 6}; }

void TracePath::setResult(const TraceResult &result)
{
    m_result = result;
    qDeleteAll(m_addresses);
    m_addresses.clear();
    for (int i = 0; i < hopCount(); ++i) {
        const TraceHop &h = m_result.hops.at(i);
        QLabel *label = nullptr;
        if (!h.timeout) {
            const bool last = i == hopCount() - 1 && m_result.reached;
            label = new QLabel(this);
            label->setTextFormat(Qt::PlainText);
            label->setText(h.address);
            label->setFont(last ? Theme::monoFont(13, QFont::DemiBold) : Theme::monoFont(13));
            label->setTextInteractionFlags(Qt::TextSelectableByMouse);
            label->setToolTip(description(i));
            label->show();
        }
        m_addresses << label;
    }
    QStringList words;
    for (int i = 0; i < hopCount(); ++i)
        words << description(i);
    setAccessibleDescription(words.join(QStringLiteral("; ")));
    setFixedHeight(sizeHint().height());
    placeAddresses();
    update();
}

// Wide enough for the longest address, which is longer for IPv6.
double TracePath::addressWidth() const
{
    double widest = width() > 520 ? 190 : 140;
    for (const QLabel *label : m_addresses)
        if (label)
            widest = qMax(widest, label->sizeHint().width() + 12.0);
    return qMax(0.0, qMin(widest, width() - 78 - 84.0));
}

void TracePath::placeAddresses()
{
    for (int i = 0; i < m_addresses.size(); ++i)
        if (QLabel *label = m_addresses.at(i))
            label->setGeometry(70, (i + 1) * kRow, qMin(int(addressWidth()), label->sizeHint().width()), kRow);
}

void TracePath::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    placeAddresses();
}

QString TracePath::description(int hop) const
{
    if (hop < 0 || hop >= hopCount())
        return {};
    const TraceHop &h = m_result.hops.at(hop);
    if (h.timeout)
        return QStringLiteral("Hop %1: no reply").arg(h.hop);
    QString s = QStringLiteral("Hop %1: %2, %3").arg(h.hop).arg(h.address, h.rttMs ? QStringLiteral("%1 ms").arg(*h.rttMs, 0, 'f', 1)
                                                                                  : QStringLiteral("time unavailable"));
    if (!h.note.isEmpty())
        s += QStringLiteral(", ") + h.note;
    return s;
}

void TracePath::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    double most = 1;
    for (const TraceHop &h : m_result.hops)
        most = qMax(most, h.rttMs.value_or(0));

    const double x = 14;
    const auto yOf = [](int row) { return row * kRow + kRow / 2.0; };
    const double barLeft = 78 + addressWidth();
    const double barWidth = qMax(0.0, width() - barLeft - 84);

    // The line first, so that stations lie on it.
    for (int i = 0; i < hopCount(); ++i) {
        const bool gap = m_result.hops.at(i).timeout || (i > 0 && m_result.hops.at(i - 1).timeout);
        p.setPen(gap ? QPen(c.rule, 2.5, Qt::DashLine, Qt::RoundCap) : QPen(c.accent, 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(x, yOf(i) + 9), QPointF(x, yOf(i + 1) - 9));
    }
    const auto station = [&](double y, bool lit) {
        p.setPen(QPen(lit ? c.accent : c.muted, lit ? 3 : 2));
        p.setBrush(c.sheet);
        p.drawEllipse(QPointF(x, y), lit ? 6.5 : 5, lit ? 6.5 : 5);
    };
    const auto text = [&p](const QRectF &box, const QString &s, const QFont &font, const QColor &colour, Qt::Alignment align = Qt::AlignLeft) {
        p.setFont(font);
        p.setPen(colour);
        p.drawText(box, int(align | Qt::AlignVCenter) | Qt::TextSingleLine, QFontMetricsF(font).elidedText(s, Qt::ElideRight, box.width()));
    };
    station(yOf(0), true);
    text({36, 0, 300, kRow}, QStringLiteral("Ubuntu"), Theme::uiFont(13, QFont::DemiBold), c.ink);

    for (int i = 0; i < hopCount(); ++i) {
        const TraceHop &h = m_result.hops.at(i);
        const double top = (i + 1) * kRow;
        const bool last = i == hopCount() - 1 && m_result.reached;
        station(yOf(i + 1), !h.timeout);
        text({36, top, 34, kRow}, QString::number(h.hop), Theme::monoFont(12), c.muted);
        if (h.timeout) {
            text({70, top, 260, kRow}, QStringLiteral("No reply"), Theme::uiFont(13), c.muted);
            continue;
        }
        if (h.rttMs) {
            p.setPen(Qt::NoPen);
            p.setBrush(last ? c.accent : QColor(c.accent.red(), c.accent.green(), c.accent.blue(), 150));
            p.drawRoundedRect(QRectF(barLeft, top + kRow / 2.0 - 4, qMax(2.0, barWidth * *h.rttMs / most), 8), 2, 2);
            text({double(width()) - 78, top, 78, kRow}, QStringLiteral("%1 ms").arg(*h.rttMs, 0, 'f', *h.rttMs < 10 ? 2 : 1), Theme::monoFont(12), c.ink,
                 Qt::AlignRight);
        }
        if (!h.note.isEmpty())
            text({barLeft, top + kRow / 2.0 + 3, barWidth, 14}, h.note, Theme::uiFont(11), c.failed);
    }
}

void TracePath::mouseMoveEvent(QMouseEvent *event)
{
    setToolTip(description(int(event->position().y()) / kRow - 1));
}
