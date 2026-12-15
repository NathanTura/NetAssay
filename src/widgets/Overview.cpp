#include "widgets/Overview.h"

#include "ui/Theme.h"
#include "widgets/StatusStamp.h"
#include "widgets/TrafficGraph.h"

#include <QGridLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

namespace {

constexpr int kTitleHeight = 26;
constexpr int kPad = 10; // the hover ground reaches this far around a block

bool known(const Measurement &m)
{
    return m.state == MeasurementState::Ok || m.state == MeasurementState::Stale;
}

QString valueOr(const Measurement &m, const QString &unit = {})
{
    if (known(m))
        return m.value.toString() + unit;
    return m.state == MeasurementState::Failed ? QStringLiteral("Failed") : MeasurementText::valueText(m);
}

void text(QPainter &p, const QRectF &box, const QString &s, const QFont &font, const QColor &colour,
          Qt::Alignment align = Qt::AlignLeft | Qt::AlignVCenter)
{
    p.setFont(font);
    p.setPen(colour);
    p.drawText(box, int(align) | Qt::TextSingleLine, QFontMetricsF(font).elidedText(s, Qt::ElideRight, box.width()));
}

// ---- The path --------------------------------------------------------------------

// Ubuntu, gateway and internet as stations on one line, DNS on a branch. The
// line is solid where traffic was seen to pass, dashed where nothing was tested,
// and broken where the ping got no answer.
class PathBlock : public OverviewBlock
{
public:
    using OverviewBlock::OverviewBlock;

    QString description() const override
    {
        QString s = QStringLiteral("Ubuntu %1, gateway %2, DNS %3, internet %4")
                        .arg(valueOr(m_data.address), valueOr(m_data.gateway), valueOr(m_data.dns),
                             known(m_data.reach) ? (m_data.online ? QStringLiteral("reached") : QStringLiteral("not reached"))
                                                 : valueOr(m_data.reach));
        if (m_data.online && known(m_data.latency))
            s += QStringLiteral(", %1 ms, %2% loss").arg(m_data.latency.value.toString(), valueOr(m_data.loss));
        if (m_data.hops > 0)
            s += QStringLiteral(", %1 routers on the way").arg(m_data.hops);
        if (!m_data.traffic.isEmpty())
            s += QStringLiteral(", receiving %1, sending %2").arg(NetFormat::bitRate(m_data.traffic.last().rxBitsPerSecond),
                                                                  NetFormat::bitRate(m_data.traffic.last().txBitsPerSecond));
        return s;
    }

protected:
    int bodyHeight() const override { return 168; }

    void paintBody(QPainter &p, const QRectF &r) override
    {
        const Theme::Palette &c = Theme::colors();
        const qreal y = r.top() + 34;
        const QPointF ubuntu(r.left() + 8, y);
        const QPointF gateway(r.left() + r.width() * 0.36, y);
        const QPointF internet(r.right() - 8, y);
        const QPointF dns(gateway.x(), y + 84);

        const auto line = [&](const QPainterPath &path, const Measurement &m, bool broken = false) {
            QPen pen(c.accent, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            if (broken)
                pen = QPen(c.failed, 2.5, Qt::DashLine, Qt::RoundCap);
            else if (!known(m))
                pen = QPen(m.state == MeasurementState::Failed ? c.failed : c.rule, 2.5, Qt::DashLine, Qt::RoundCap);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);
        };
        QPainterPath branch(ubuntu + QPointF(30, 0));
        branch.lineTo(ubuntu.x() + 58, y);
        branch.quadTo(ubuntu.x() + 72, y, ubuntu.x() + 80, y + 14);
        branch.lineTo(ubuntu.x() + 112, dns.y() - 14);
        branch.quadTo(ubuntu.x() + 120, dns.y(), ubuntu.x() + 134, dns.y());
        branch.lineTo(dns);
        line(branch, m_data.dns);
        QPainterPath first(ubuntu);
        first.lineTo(gateway);
        line(first, m_data.gateway);
        QPainterPath second(gateway);
        second.lineTo(internet);
        const bool noAnswer = known(m_data.reach) && !m_data.online;
        line(second, m_data.reach, noAnswer);

        // Routers seen by a traceroute to the same target.
        if (m_data.online && m_data.hops > 1) {
            p.setPen(QPen(c.sheet, 1.5));
            p.setBrush(c.accent);
            for (int i = 1; i < m_data.hops; ++i) {
                const qreal x = gateway.x() + (internet.x() - gateway.x()) * i / m_data.hops;
                p.drawEllipse(QPointF(x, y), 4, 4);
            }
        }
        if (noAnswer)
            Stamp::paintSymbol(&p, {(gateway.x() + internet.x()) / 2, y}, MeasurementState::Failed);

        const auto station = [&](const QPointF &at, bool lit) {
            p.setPen(QPen(lit ? c.accent : c.muted, 3));
            p.setBrush(c.sheet);
            p.drawEllipse(at, 7.5, 7.5);
        };
        station(ubuntu, known(m_data.address));
        station(gateway, known(m_data.gateway));
        station(internet, m_data.online);
        station(dns, known(m_data.dns));

        // What was measured between the gateway and the internet.
        const QRectF above(gateway.x() + 16, y - 32, internet.x() - gateway.x() - 32, 20);
        QString between;
        if (m_data.online && known(m_data.latency))
            between = QStringLiteral("%1 ms, %2% loss").arg(m_data.latency.value.toString(), valueOr(m_data.loss));
        else if (noAnswer)
            between = QStringLiteral("No reply");
        else
            between = m_data.reach.state == MeasurementState::Pending ? QStringLiteral("Measuring…") : valueOr(m_data.reach);
        if (m_data.online && m_data.hops > 0)
            between += QStringLiteral(", %1 routers").arg(m_data.hops);
        text(p, above, between, Theme::uiFont(13, QFont::DemiBold),
             noAnswer || m_data.reach.state == MeasurementState::Failed ? c.failed : known(m_data.reach) ? c.ink : c.muted, Qt::AlignCenter);

        const auto name = [&](const QPointF &at, qreal left, qreal width, const QString &title, const QString &value,
                              bool lit, Qt::Alignment align) {
            text(p, QRectF(left, at.y() + 14, width, 18), title, Theme::uiFont(13, QFont::DemiBold), c.ink, align);
            text(p, QRectF(left, at.y() + 32, width, 18), value, lit ? Theme::monoFont(12) : Theme::uiFont(12),
                 lit ? c.ink2 : c.muted, align);
        };
        const Qt::Alignment left = Qt::AlignLeft | Qt::AlignVCenter;
        name(ubuntu, r.left(), 78, QStringLiteral("Ubuntu"), QString(), true, left);
        text(p, QRectF(r.left(), y + 32, 78, 18), QStringLiteral("eth0"), Theme::uiFont(12), c.muted);
        // The address needs more width than the branch leaves: it stands above the line.
        text(p, QRectF(r.left(), y - 32, gateway.x() - r.left() - 16, 20), valueOr(m_data.address),
             known(m_data.address) ? Theme::monoFont(12) : Theme::uiFont(12), known(m_data.address) ? c.ink2 : c.muted);
        const qreal middle = (internet.x() - gateway.x()) * 0.55;
        name(gateway, gateway.x() - 7, middle, QStringLiteral("Gateway"), valueOr(m_data.gateway), known(m_data.gateway), left);
        name(dns, dns.x() - 7, middle, QStringLiteral("DNS resolver"), valueOr(m_data.dns), known(m_data.dns), left);
        // Live traffic of eth0, under the way to the internet.
        const double trafficLeft = dns.x() + 150;
        if (r.right() - trafficLeft > 180) {
            const QRectF graph(trafficLeft, y + 66, r.right() - trafficLeft, 44);
            TrafficGraph::paint(p, graph, m_data.traffic);
            text(p, {graph.left(), graph.bottom() + 6, 120, 18}, QStringLiteral("eth0 now"), Theme::uiFont(12), c.muted);
            TrafficGraph::paintNow(p, {graph.left(), graph.bottom() + 6, graph.width(), 18}, m_data.traffic);
        }
        name(internet, internet.x() - 150, 158, QStringLiteral("Internet"), m_data.target, true, Qt::AlignRight | Qt::AlignVCenter);
    }
};

// ---- Monitored hosts ------------------------------------------------------------------

// One row per host; every mark is one real check, the newest at the right.
class HostsBlock : public OverviewBlock
{
public:
    using OverviewBlock::OverviewBlock;

    QString description() const override
    {
        if (m_data.hosts.isEmpty())
            return QStringLiteral("No host is being monitored");
        QStringList s;
        for (const HostStats &h : m_data.hosts)
            s << QStringLiteral("%1 %2, %3 of %4 checks answered")
                     .arg(h.host, HostStats::stateName(h.state).toLower()).arg(h.successes).arg(h.checks);
        return s.join(QStringLiteral("; "));
    }

protected:
    static constexpr int kRows = 4;
    int bodyHeight() const override { return 112; }

    void paintBody(QPainter &p, const QRectF &r) override
    {
        const Theme::Palette &c = Theme::colors();
        if (m_data.hosts.isEmpty()) {
            paintNothing(p, r, QStringLiteral("No host is being monitored"));
            return;
        }
        const bool more = m_data.hosts.size() > kRows;
        const int shown = more ? kRows - 1 : int(m_data.hosts.size());
        for (int i = 0; i < shown; ++i) {
            const HostStats &h = m_data.hosts.at(i);
            const QRectF row(r.left(), r.top() + i * 28, r.width(), 24);
            const qreal nameWidth = qMin(110.0, r.width() * 0.4);
            text(p, {row.left(), row.top(), nameWidth, row.height()}, h.host, Theme::uiFont(13), c.ink);
            const QString last = h.lastRttMs && h.state == HostStats::State::Online
                                     ? QStringLiteral("%1 ms").arg(*h.lastRttMs, 0, 'f', *h.lastRttMs < 1 ? 2 : 0)
                                     : HostStats::stateName(h.state);
            const bool up = h.state == HostStats::State::Online;
            text(p, {row.right() - 70, row.top(), 70, row.height()}, last, up ? Theme::monoFont(12) : Theme::uiFont(12),
                 up ? c.ink2 : c.failed, Qt::AlignRight | Qt::AlignVCenter);
            // Marks: tall and filled = answered, short and hollow = no answer.
            const qreal from = row.left() + nameWidth + 8;
            const qreal to = row.right() - 78;
            const int fit = qMax(0, int((to - from) / 6));
            const int n = qMin(fit, int(h.history.size()));
            for (int k = 0; k < n; ++k) {
                const HostCheck &check = h.history.at(h.history.size() - n + k);
                const qreal x = to - (n - k) * 6;
                if (check.online)
                    p.fillRect(QRectF(x, row.center().y() - 7, 3, 14), c.accent);
                else {
                    p.setPen(QPen(c.failed, 1));
                    p.setBrush(Qt::NoBrush);
                    p.drawRect(QRectF(x + 0.5, row.center().y() + 1.5, 2, 5));
                }
            }
        }
        if (more)
            text(p, {r.left(), r.top() + shown * 28, r.width(), 24},
                 QStringLiteral("and %1 more").arg(m_data.hosts.size() - shown), Theme::uiFont(12), c.muted);
    }
};

// ---- Ports -----------------------------------------------------------------------------

// The listening ports on the scale of all ports (1 to 65535, logarithmic).
// TCP stands above the line, UDP below it.
class PortsBlock : public OverviewBlock
{
public:
    using OverviewBlock::OverviewBlock;

    QString description() const override
    {
        if (!known(m_data.sockets))
            return QStringLiteral("Listening ports: %1").arg(valueOr(m_data.sockets));
        QStringList tcp, udp;
        for (const OverviewData::Port &port : m_data.ports) {
            if (port.tcp)
                tcp << QString::number(port.number);
            if (port.udp)
                udp << QString::number(port.number);
        }
        return QStringLiteral("TCP %1; UDP %2").arg(tcp.isEmpty() ? QStringLiteral("none") : tcp.join(QStringLiteral(", ")),
                                                    udp.isEmpty() ? QStringLiteral("none") : udp.join(QStringLiteral(", ")));
    }

protected:
    int bodyHeight() const override { return 112; }

    void paintBody(QPainter &p, const QRectF &r) override
    {
        const Theme::Palette &c = Theme::colors();
        if (!known(m_data.sockets)) {
            paintNothing(p, r, valueOr(m_data.sockets));
            return;
        }
        const qreal y = r.top() + 46;
        const qreal left = r.left() + 34;
        const qreal width = r.right() - 6 - left;
        const auto xOf = [&](int port) { return left + width * std::log10(double(qMax(1, port))) / std::log10(65535.0); };

        p.setPen(QPen(c.rule, 1));
        p.drawLine(QPointF(left, y), QPointF(r.right(), y));
        for (const int mark : {1, 1024, 65535}) {
            p.setPen(QPen(c.rule, 1));
            p.drawLine(QPointF(xOf(mark), y - 3), QPointF(xOf(mark), y + 3));
            text(p, {xOf(mark) - 30, r.top() + 90, mark == 65535 ? 36.0 : 60.0, 16}, QString::number(mark), Theme::uiFont(11), c.muted,
                 mark == 65535 ? Qt::AlignRight | Qt::AlignVCenter : Qt::AlignCenter);
        }
        text(p, {r.left(), y - 22, 32, 16}, QStringLiteral("TCP"), Theme::uiFont(11), c.muted);
        text(p, {r.left(), y + 8, 32, 16}, QStringLiteral("UDP"), Theme::uiFont(11), c.muted);

        const QFont font = Theme::monoFont(11);
        const QFontMetricsF fm(font);
        for (const bool tcp : {true, false}) {
            qreal freeFrom = r.left() + 30; // labels never overlap; a mark without one is in the description
            for (const OverviewData::Port &port : m_data.ports) {
                if (tcp ? !port.tcp : !port.udp)
                    continue;
                const qreal x = xOf(port.number);
                const QColor colour = tcp ? c.accent : c.ink2;
                p.setPen(QPen(colour, 2, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(x, y), QPointF(x, tcp ? y - 18 : y + 18));
                p.setBrush(tcp ? colour : c.sheet);
                p.drawEllipse(QPointF(x, tcp ? y - 18 : y + 18), 2.5, 2.5);
                const QString label = QString::number(port.number);
                const qreal w = fm.horizontalAdvance(label);
                if (x - w / 2 < freeFrom)
                    continue;
                text(p, {x - w / 2 - 1, tcp ? y - 40 : y + 23, w + 4, 16}, label, font, c.ink, Qt::AlignCenter);
                freeFrom = x + w / 2 + 5;
            }
        }
    }
};

// ---- Speed -------------------------------------------------------------------------------

// Download and upload on one common scale.
class SpeedBlock : public OverviewBlock
{
public:
    using OverviewBlock::OverviewBlock;

    QString description() const override
    {
        return QStringLiteral("Download %1, upload %2")
            .arg(valueOr(m_data.download, QStringLiteral(" Mbps")), valueOr(m_data.upload, QStringLiteral(" Mbps")));
    }

protected:
    int bodyHeight() const override { return 112; }

    void paintBody(QPainter &p, const QRectF &r) override
    {
        const Theme::Palette &c = Theme::colors();
        if (m_data.download.state == MeasurementState::NotTested && m_data.upload.state == MeasurementState::NotTested) {
            paintNothing(p, r, QStringLiteral("Not tested. A test uses internet data"));
            return;
        }
        double most = 0;
        for (const Measurement *m : {&m_data.download, &m_data.upload}) {
            if (known(*m))
                most = qMax(most, m->value.toDouble());
        }
        double top = 10;
        for (const double step : {10.0, 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0}) {
            top = step;
            if (most <= step)
                break;
        }
        int i = 0;
        for (const auto &[name, m] : {std::pair{QStringLiteral("Download"), &m_data.download}, std::pair{QStringLiteral("Upload"), &m_data.upload}}) {
            const qreal y = r.top() + i++ * 38;
            text(p, {r.left(), y, r.width() / 2, 18}, name, Theme::uiFont(13), c.ink);
            const bool has = known(*m);
            text(p, {r.left() + r.width() / 2, y, r.width() / 2, 18}, valueOr(*m, QStringLiteral(" Mbps")),
                 has ? Theme::monoFont(12) : Theme::uiFont(12), has ? c.ink : m->state == MeasurementState::Failed ? c.failed : c.muted,
                 Qt::AlignRight | Qt::AlignVCenter);
            p.fillRect(QRectF(r.left(), y + 22, r.width(), 5), c.neutralTint);
            if (has) // an earlier result stays visible, but paler
                p.fillRect(QRectF(r.left(), y + 22, r.width() * qMin(1.0, m->value.toDouble() / top), 5),
                           m->state == MeasurementState::Stale ? QColor(0x8F, 0xB5, 0xAD) : c.accent);
        }
        text(p, {r.left(), r.top() + 78, 60, 16}, QStringLiteral("0"), Theme::uiFont(11), c.muted);
        text(p, {r.right() - 90, r.top() + 78, 90, 16}, QStringLiteral("%1 Mbps").arg(top), Theme::uiFont(11), c.muted,
             Qt::AlignRight | Qt::AlignVCenter);
        const QDateTime when = m_data.download.collectedAt.isValid() ? m_data.download.collectedAt : m_data.upload.collectedAt;
        if (when.isValid())
            text(p, {r.left(), r.top() + 95, r.width(), 16},
                 QStringLiteral("Measured %1").arg(when.toLocalTime().toString(QStringLiteral("d MMM, HH:mm"))), Theme::uiFont(12), c.muted);
    }
};

// ---- Recent tests --------------------------------------------------------------------------

class TestsBlock : public OverviewBlock
{
public:
    using OverviewBlock::OverviewBlock;

    QString description() const override
    {
        QStringList s;
        for (const OverviewData::Test &t : m_data.tests)
            s << QStringLiteral("%1: %2").arg(t.what, t.result);
        return s.isEmpty() ? QStringLiteral("No test was run in this session") : s.join(QStringLiteral("; "));
    }

protected:
    int bodyHeight() const override { return 112; }

    void paintBody(QPainter &p, const QRectF &r) override
    {
        const Theme::Palette &c = Theme::colors();
        if (m_data.tests.isEmpty()) {
            paintNothing(p, r, QStringLiteral("No test was run in this session"));
            return;
        }
        for (int i = 0; i < qMin<int>(4, int(m_data.tests.size())); ++i) {
            const OverviewData::Test &t = m_data.tests.at(i);
            const QRectF row(r.left(), r.top() + i * 28, r.width(), 24);
            Stamp::paintSymbol(&p, {row.left() + 6, row.center().y()}, t.state);
            const qreal half = row.left() + 22 + (row.width() - 22) * 0.48;
            text(p, {row.left() + 22, row.top(), half - row.left() - 28, row.height()}, t.what, Theme::uiFont(13), c.ink);
            text(p, {half, row.top(), row.right() - half, row.height()}, t.result, Theme::uiFont(13),
                 t.state == MeasurementState::Failed ? c.failed : c.ink2);
        }
    }
};

// ---- Report ------------------------------------------------------------------------------------

// One segment per section of the report, filled when it has a result.
class ReportBlock : public OverviewBlock
{
public:
    using OverviewBlock::OverviewBlock;

    QString description() const override
    {
        int have = 0;
        QStringList missing;
        for (const auto &[title, state] : m_data.report) {
            if (state == MeasurementState::NotTested)
                missing << title.toLower();
            else
                ++have;
        }
        QString s = QStringLiteral("%1 of %2 sections have results").arg(have).arg(m_data.report.size());
        if (!missing.isEmpty())
            s += QStringLiteral(". Missing: %1").arg(missing.join(QStringLiteral(", ")));
        return s;
    }

protected:
    int bodyHeight() const override { return 112; }

    void paintBody(QPainter &p, const QRectF &r) override
    {
        const Theme::Palette &c = Theme::colors();
        const int n = int(m_data.report.size());
        if (n == 0) {
            paintNothing(p, r, QStringLiteral("Nothing to report yet"));
            return;
        }
        const qreal step = r.width() / n;
        for (int i = 0; i < n; ++i) {
            const QRectF box(r.left() + i * step, r.top() + 6, step - 4, 14);
            switch (m_data.report.at(i).second) {
            case MeasurementState::Ok:
                p.fillRect(box, c.accent);
                break;
            case MeasurementState::Stale:
                p.fillRect(box, QColor(0x8F, 0xB5, 0xAD));
                break;
            case MeasurementState::Failed:
            case MeasurementState::Unavailable:
                p.fillRect(box, c.failed);
                break;
            default:
                p.setPen(QPen(c.rule, 1));
                p.setBrush(Qt::NoBrush);
                p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
            }
        }
        p.setFont(Theme::uiFont(13));
        p.setPen(c.ink2);
        p.drawText(QRectF(r.left(), r.top() + 30, r.width(), r.height() - 30), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, description());
    }
};

} // namespace

// ---- Block ----------------------------------------------------------------------------------

OverviewBlock::OverviewBlock(const QString &title, const QString &pageId, QWidget *parent)
    : QWidget(parent)
    , m_title(title)
    , m_pageId(pageId)
{
    setFocusPolicy(Qt::TabFocus);
    setCursor(Qt::PointingHandCursor);
    setAccessibleName(title);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QSize OverviewBlock::sizeHint() const { return {280, kTitleHeight + bodyHeight() + 2 * kPad}; }
QSize OverviewBlock::minimumSizeHint() const { return {180, sizeHint().height()}; }

void OverviewBlock::setData(const OverviewData &data)
{
    m_data = data;
    const QString words = description();
    setAccessibleDescription(words);
    setToolTip(words);
    update();
}

void OverviewBlock::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (m_hover || hasFocus()) {
        p.setPen(hasFocus() ? QPen(c.accent, 1.5) : QPen(Qt::NoPen));
        p.setBrush(m_hover ? c.hover : c.sheet);
        p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 6, 6);
    }
    const QRectF inner = QRectF(rect()).adjusted(kPad, kPad, -kPad, -kPad);
    text(p, {inner.left(), inner.top(), inner.width() - 24, 18}, m_title, Theme::uiFont(14, QFont::DemiBold), c.ink);
    if (m_hover || hasFocus()) // where a click leads
        p.drawPixmap(QPointF(inner.right() - 16, inner.top() + 1),
                     Theme::iconPixmap(QStringLiteral("right"), c.muted, 16, devicePixelRatioF()));
    paintBody(p, inner.adjusted(0, kTitleHeight, 0, 0));
}

void OverviewBlock::paintNothing(QPainter &p, const QRectF &area, const QString &words)
{
    Stamp::paintSymbol(&p, {area.left() + 6, area.top() + 12}, MeasurementState::NotTested);
    text(p, {area.left() + 20, area.top(), area.width() - 20, 24}, words, Theme::uiFont(13), Theme::colors().muted);
}

void OverviewBlock::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        emit pageRequested(m_pageId);
}

void OverviewBlock::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space)
        emit pageRequested(m_pageId);
    else
        QWidget::keyPressEvent(event);
}

void OverviewBlock::enterEvent(QEnterEvent *)
{
    m_hover = true;
    update();
}

void OverviewBlock::leaveEvent(QEvent *)
{
    m_hover = false;
    update();
}

// ---- Overview ---------------------------------------------------------------------------------

Overview::Overview(QWidget *parent)
    : QWidget(parent)
{
    m_grid = new QGridLayout(this);
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setHorizontalSpacing(16);
    m_grid->setVerticalSpacing(10);
    m_blocks = {new PathBlock(QStringLiteral("Network path"), QStringLiteral("network"), this),
                new HostsBlock(QStringLiteral("Monitored hosts"), QStringLiteral("monitor"), this),
                new PortsBlock(QStringLiteral("Listening ports"), QStringLiteral("connections"), this),
                new SpeedBlock(QStringLiteral("Speed"), QStringLiteral("speedtest"), this),
                new TestsBlock(QStringLiteral("Recent tests"), QStringLiteral("diagnostics"), this),
                new ReportBlock(QStringLiteral("Report"), QStringLiteral("reports"), this)};
    for (OverviewBlock *b : std::as_const(m_blocks))
        connect(b, &OverviewBlock::pageRequested, this, &Overview::pageRequested);
    arrange(3);
    setData({});
}

void Overview::setData(const OverviewData &data)
{
    for (OverviewBlock *b : std::as_const(m_blocks))
        b->setData(data);
}

OverviewBlock *Overview::block(const QString &pageId) const
{
    for (OverviewBlock *b : m_blocks) {
        if (b->pageId() == pageId)
            return b;
    }
    return nullptr;
}

void Overview::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    arrange(width() < 760 ? 2 : 3);
}

void Overview::arrange(int columns)
{
    if (columns == m_columns)
        return;
    m_columns = columns;
    for (OverviewBlock *b : std::as_const(m_blocks))
        m_grid->removeWidget(b);
    m_grid->addWidget(m_blocks.at(0), 0, 0, 1, columns);
    if (columns == 3) {
        m_grid->addWidget(m_blocks.at(1), 1, 0);
        m_grid->addWidget(m_blocks.at(2), 1, 1);
        m_grid->addWidget(m_blocks.at(3), 1, 2);
        m_grid->addWidget(m_blocks.at(4), 2, 0, 1, 2);
        m_grid->addWidget(m_blocks.at(5), 2, 2);
    } else {
        for (int i = 1; i < m_blocks.size() - 1; ++i)
            m_grid->addWidget(m_blocks.at(i), 1 + (i - 1) / 2, (i - 1) % 2);
        m_grid->addWidget(m_blocks.last(), 3, 0, 1, 2);
    }
    for (int i = 0; i < 3; ++i)
        m_grid->setColumnStretch(i, i < columns ? 1 : 0);
}
