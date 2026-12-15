#include "widgets/TrafficGraph.h"

#include "ui/Theme.h"
#include "widgets/StatusStamp.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

namespace {

bool isUp(const NetInterface &i) { return i.adminUp && i.carrier; }

QString kindOf(const NetInterface &i)
{
    if (i.linkType == QLatin1String("loopback"))
        return QStringLiteral("Loopback, inside Ubuntu only");
    if (i.linkType == QLatin1String("ether"))
        return QStringLiteral("Ethernet, virtual network card");
    return i.linkType.isEmpty() ? QStringLiteral("Unknown type") : i.linkType;
}

} // namespace

namespace TrafficGraph {

double scaleFor(const QList<TrafficSample> &samples)
{
    double most = 0;
    for (const TrafficSample &s : samples)
        most = qMax(most, qMax(s.rxBitsPerSecond, s.txBitsPerSecond));
    double top = 1000; // 1 kbit/s: below that a line would only show noise
    while (top < most)
        top *= top * 2 >= most ? 2 : top * 5 >= most ? 5 : 10;
    return top;
}

void paint(QPainter &p, const QRectF &area, const QList<TrafficSample> &samples, bool withScale)
{
    const Theme::Palette &c = Theme::colors();
    const double middle = area.center().y();
    const double half = area.height() / 2 - 1;
    p.setPen(QPen(c.rule, 1));
    p.drawLine(QPointF(area.left(), middle), QPointF(area.right(), middle));
    if (samples.isEmpty())
        return;

    const double top = scaleFor(samples);
    const double step = area.width() / NetworkService::kHistory;
    const auto shape = [&](bool received) {
        QPainterPath path;
        double x = area.right() - samples.size() * step;
        path.moveTo(x, middle);
        for (const TrafficSample &s : samples) {
            const double rate = received ? s.rxBitsPerSecond : s.txBitsPerSecond;
            const double y = middle + (received ? -1 : 1) * half * rate / top;
            path.lineTo(x, y); // a step, not a curve: the rate between two readings is an average
            x += step;
            path.lineTo(x, y);
        }
        path.lineTo(x, middle);
        path.closeSubpath();
        return path;
    };
    p.setPen(Qt::NoPen);
    p.setBrush(c.accent);
    p.drawPath(shape(true));
    QColor sent = c.ink2;
    sent.setAlpha(120);
    p.setBrush(sent);
    p.drawPath(shape(false));

    if (withScale) {
        p.setFont(Theme::uiFont(11));
        p.setPen(c.muted);
        p.drawText(QRectF(area.left(), area.top() - 1, area.width(), 14), Qt::AlignLeft | Qt::AlignTop, NetFormat::bitRate(top));
    }
}

void paintNow(QPainter &p, const QRectF &area, const QList<TrafficSample> &samples)
{
    const Theme::Palette &c = Theme::colors();
    const QFont font = Theme::monoFont(12);
    const QFontMetricsF fm(font);
    p.setFont(font);
    double right = area.right();
    const auto put = [&](const QString &text, bool down, const QColor &colour) {
        const double w = fm.horizontalAdvance(text);
        p.setPen(samples.isEmpty() ? c.muted : c.ink);
        p.drawText(QRectF(right - w, area.top(), w + 2, area.height()), Qt::AlignLeft | Qt::AlignVCenter, text);
        // Arrow, drawn: fonts render the characters very differently.
        const QPointF at(right - w - 10, area.center().y());
        p.setPen(QPen(colour, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const double d = down ? 1 : -1;
        p.drawLine(at + QPointF(0, -4 * d), at + QPointF(0, 4 * d));
        p.drawPolyline(QPolygonF({at + QPointF(-3, 1 * d), at + QPointF(0, 4 * d), at + QPointF(3, 1 * d)}));
        right -= w + 30;
    };
    const QString none = QStringLiteral("measuring");
    put(samples.isEmpty() ? none : NetFormat::bitRate(samples.last().txBitsPerSecond), false, c.ink2);
    put(samples.isEmpty() ? none : NetFormat::bitRate(samples.last().rxBitsPerSecond), true, c.accent);
}

} // namespace TrafficGraph

// ---- Interface list ---------------------------------------------------------------------

InterfaceList::InterfaceList(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(QStringLiteral("Network interfaces"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QSize InterfaceList::sizeHint() const { return {700, qMax(1, count()) * kRow}; }
QSize InterfaceList::minimumSizeHint() const { return {420, sizeHint().height()}; }

void InterfaceList::setInterfaces(const QList<NetInterface> &interfaces, const QHash<QString, QList<TrafficSample>> &traffic)
{
    const bool resized = interfaces.size() != m_interfaces.size();
    m_interfaces = interfaces;
    m_traffic = traffic;
    if (m_current >= count())
        m_current = count() - 1;
    if (m_current < 0 && count() > 0) {
        // The interface with a route to the world is more interesting than loopback.
        m_current = 0;
        for (int i = 0; i < count(); ++i) {
            if (m_interfaces.at(i).linkType != QLatin1String("loopback")) {
                m_current = i;
                break;
            }
        }
        emit currentChanged(m_current);
    }
    if (m_current >= 0)
        setAccessibleDescription(description(m_current));
    if (resized)
        setFixedHeight(sizeHint().height());
    update();
}

void InterfaceList::setCurrent(int row)
{
    if (row < 0 || row >= count() || row == m_current)
        return;
    m_current = row;
    setAccessibleDescription(description(row));
    update();
    emit currentChanged(row);
}

QString InterfaceList::description(int row) const
{
    if (row < 0 || row >= count())
        return {};
    const NetInterface &i = m_interfaces.at(row);
    QStringList addresses;
    for (const Ipv4Address &a : i.ipv4)
        addresses << a.cidr;
    QString s = QStringLiteral("%1, %2, %3").arg(i.name, isUp(i) ? QStringLiteral("up") : QStringLiteral("down"),
                                                 addresses.isEmpty() ? QStringLiteral("no IPv4 address") : addresses.join(QStringLiteral(" and ")));
    const QList<TrafficSample> t = m_traffic.value(i.name);
    if (!t.isEmpty())
        s += QStringLiteral(", receiving %1, sending %2")
                 .arg(NetFormat::bitRate(t.last().rxBitsPerSecond), NetFormat::bitRate(t.last().txBitsPerSecond));
    return s;
}

void InterfaceList::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto text = [&p](const QRectF &box, const QString &s, const QFont &font, const QColor &colour) {
        p.setFont(font);
        p.setPen(colour);
        p.drawText(box, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, QFontMetricsF(font).elidedText(s, Qt::ElideRight, box.width()));
    };
    for (int n = 0; n < count(); ++n) {
        const NetInterface &i = m_interfaces.at(n);
        const QRectF row(0, n * kRow, width(), kRow);
        if (n == m_current || n == m_hover) {
            p.setPen(Qt::NoPen);
            p.setBrush(n == m_current ? c.selection : c.hover);
            p.drawRoundedRect(row.adjusted(0, 2, 0, -2), 6, 6);
        }
        if (n == m_current && hasFocus()) {
            p.setPen(QPen(c.accent, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(row.adjusted(1, 3, -1, -3), 6, 6);
        }
        const bool wide = width() > 640;
        const double left = 14;
        const double graphWidth = wide ? width() * 0.42 : width() * 0.36;
        const double graphLeft = width() - graphWidth - 14;
        const double textWidth = graphLeft - left - 20;

        Stamp::paintSymbol(&p, {left + 6, row.top() + 24}, isUp(i) ? MeasurementState::Ok : MeasurementState::Unavailable);
        text({left + 22, row.top() + 13, 90, 22}, i.name, Theme::uiFont(16, QFont::DemiBold), c.ink);
        const double nameWidth = QFontMetricsF(Theme::uiFont(16, QFont::DemiBold)).horizontalAdvance(i.name);
        text({left + 32 + nameWidth, row.top() + 14, textWidth - nameWidth - 32, 22},
             isUp(i) ? kindOf(i) : QStringLiteral("Down"), Theme::uiFont(12), c.muted);
        QStringList addresses;
        for (const Ipv4Address &a : i.ipv4)
            addresses << a.cidr;
        text({left + 22, row.top() + 38, textWidth - 22, 18},
             addresses.isEmpty() ? QStringLiteral("No IPv4 address") : addresses.join(QStringLiteral("   ")),
             addresses.isEmpty() ? Theme::uiFont(13) : Theme::monoFont(13), addresses.isEmpty() ? c.muted : c.ink);
        if (!i.ipv6.isEmpty())
            text({left + 22, row.top() + 58, textWidth - 22, 18}, i.ipv6.first().cidr, Theme::monoFont(12), c.muted);

        const QList<TrafficSample> traffic = m_traffic.value(i.name);
        TrafficGraph::paint(p, {graphLeft, row.top() + 10, graphWidth, 50}, traffic);
        TrafficGraph::paintNow(p, {graphLeft, row.top() + 64, graphWidth, 18}, traffic);
    }
}

void InterfaceList::mousePressEvent(QMouseEvent *event)
{
    setCurrent(int(event->position().y()) / kRow);
}

void InterfaceList::mouseMoveEvent(QMouseEvent *event)
{
    const int row = int(event->position().y()) / kRow;
    if (row != m_hover) {
        m_hover = row;
        setToolTip(description(row));
        update();
    }
}

void InterfaceList::leaveEvent(QEvent *)
{
    m_hover = -1;
    update();
}

void InterfaceList::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Down)
        setCurrent(m_current + 1);
    else if (event->key() == Qt::Key_Up)
        setCurrent(m_current - 1);
    else
        QWidget::keyPressEvent(event);
}
