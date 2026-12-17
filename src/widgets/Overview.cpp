#include "widgets/Overview.h"

#include "ui/HoverTip.h"
#include "ui/Motion.h"
#include "ui/Theme.h"
#include "widgets/StatusStamp.h"
#include "widgets/TrafficGraph.h"
#include "widgets/WebsiteCheck.h"

#include <QElapsedTimer>
#include <QFrame>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSplitter>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr int kMargin = 38;  // left and right of the page

bool known(const Measurement &m)
{
    return m.state == MeasurementState::Ok || m.state == MeasurementState::Stale;
}

QString valueOr(const Measurement &m)
{
    if (known(m))
        return m.value.toString();
    return m.state == MeasurementState::Failed ? QStringLiteral("Failed") : MeasurementText::valueText(m);
}

void text(QPainter &p, const QRectF &box, const QString &s, const QFont &font, const QColor &colour,
          Qt::Alignment align = Qt::AlignLeft | Qt::AlignVCenter)
{
    p.setFont(font);
    p.setPen(colour);
    p.drawText(box, int(align) | Qt::TextSingleLine, QFontMetricsF(font).elidedText(s, Qt::ElideRight, box.width()));
}

} // namespace

// ---- Section ------------------------------------------------------------------------------------

Section::Section(const QString &title, QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    m_titleRow = new QHBoxLayout;
    m_titleRow->setSpacing(10);
    m_title = new QLabel(title, this);
    m_title->setObjectName(QStringLiteral("panelTitle"));
    m_title->setMinimumHeight(26); // as tall as a link, so all headings stand on one line
    m_titleRow->addWidget(m_title);
    m_titleRow->addStretch(1);
    layout->addLayout(m_titleRow);
    m_body = new QVBoxLayout;
    m_body->setSpacing(6);
    layout->addLayout(m_body, 1);
    setAccessibleName(title);
}

void Section::setTitle(const QString &title)
{
    m_title->setText(title);
    setAccessibleName(title);
}

QPushButton *Section::addLink(const QString &text)
{
    auto *b = new QPushButton(text, this);
    b->setObjectName(QStringLiteral("linkButton"));
    b->setIcon(Theme::icon(QStringLiteral("right"), &Theme::Palette::accent));
    b->setIconSize({14, 14});
    b->setLayoutDirection(Qt::RightToLeft); // the arrow after the words
    b->setCursor(Qt::PointingHandCursor);
    m_titleRow->addWidget(b);
    return b;
}

// ---- The connection -----------------------------------------------------------------------------------

// Timings of the ping on the Dashboard, in milliseconds.
namespace PingMotion {
constexpr double kFlight = 800;     // from this PC to the internet
constexpr double kPause = 200;      // then the next one: ping sends one a second, too
constexpr double kHurry = 2.5;      // the result is known: the packet under way goes this much faster
constexpr double kReturn = 860;     // the answer, from the internet to this PC
constexpr double kCountFrom = 560;  // into the return: the number starts to count
constexpr double kCount = 400;
constexpr double kTail = 130;       // the tail ends where the packet was this long ago
constexpr double kQuiet = 260;      // an older answer steps back when a new ping starts
constexpr double kFadeOut = 420;    // a packet that gets no answer
constexpr double kBreak = 340;      // the line falls apart into dashes
constexpr double kShakeFrom = 200;
constexpr double kLost = 640;       // all of "no answer"
constexpr double kFill = 420;       // a line without a ping: a web request was answered
constexpr double kRing = 620;       // one ring around an icon
constexpr double kHop = 320;        // an icon gives way and comes back
constexpr double kShake = 400;
constexpr double kWords = 100;      // words on the line go or come
constexpr int kAddress = 360;       // an address appears from left to right
constexpr int kFrame = 16;
// While the connection works, packets keep passing: few when Ubuntu is quiet,
// many when much is sent or received.
constexpr double kCruise = 2000;    // from one end to the other
constexpr double kSeldom = 1300;    // between two in one direction, without traffic
constexpr double kOften = 170;      // and with kBusy or more
constexpr double kCalmRate = 2e3, kBusyRate = 2e7; // bit/s
constexpr double kLongestStep = 50; // after a stall it goes on from where it was
} // namespace PingMotion

// An address that can be selected. A new one is uncovered from left to right;
// the text itself is the real one from the first moment.
class AddressLabel : public QLabel
{
public:
    using QLabel::QLabel;
    void setAddress(const QString &address, bool real)
    {
        if (address == text())
            return;
        setText(address);
        if (real && isVisible() && Motion::enabled())
            Motion::run(this, "resolve", PingMotion::kAddress, [this](double t) { uncover(t); });
        else
            settle();
    }
    void settle()
    {
        Motion::cancel(this, "resolve");
        uncover(1);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QLabel::paintEvent(event);
        if (m_part >= 1)
            return;
        constexpr double soft = 28;
        const double edge = m_part * (width() + soft) - soft;
        QColor solid = Theme::colors().sheet, clear = solid;
        clear.setAlpha(0);
        QLinearGradient cover(edge, 0, edge + soft, 0);
        cover.setColorAt(0, clear);
        cover.setColorAt(1, solid);
        QPainter(this).fillRect(rect(), cover);
    }

private:
    void uncover(double part)
    {
        m_part = part;
        update();
    }
    double m_part = 1;
};

// The centre of the page: internet, gateway and this PC, large, with the way
// between them. A line is solid only where an answer came back, and carries the
// time that answer took; otherwise it is dashed.
//
// While a real ping runs, packets go out from this PC. Nothing comes back
// before the result is known; then either the answer travels back and draws the
// line, or the packet is lost beyond the gateway and the line breaks.
class PathView : public QWidget, public TipSource
{
public:
    explicit PathView(QWidget *parent)
        : QWidget(parent)
    {
        setMinimumSize(500, 190);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        m_frames.setTimerType(Qt::PreciseTimer);
        m_frames.setInterval(PingMotion::kFrame);
        connect(&m_frames, &QTimer::timeout, this, [this] { tick(); });
        m_flowFrames.setTimerType(Qt::PreciseTimer);
        m_flowFrames.setInterval(PingMotion::kFrame);
        connect(&m_flowFrames, &QTimer::timeout, this, [this] { flow(); });
        for (AddressLabel *&label : m_values) {
            label = new AddressLabel(this);
            label->setObjectName(QStringLiteral("pathAddress"));
            label->setTextFormat(Qt::PlainText);
            label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        }
    }
    void setPinging(bool on)
    {
        if (on == m_pinging)
            return;
        m_pinging = on;
        m_resultDue = !on; // it is in the next data
        if (!on)
            return;
        m_before = m_data.reach;
        m_outcome = Outcome::Unknown;
        if (canMove())
            sendPacket();
    }
    void setData(const OverviewData &data)
    {
        m_data = data;
        const bool due = std::exchange(m_resultDue, false);
        const Answer old = std::exchange(m_next, answerOf(data));
        if (!canMove()) {
            settle();
        } else if (due && isNewResult()) {
            // An earlier value that is kept after a failed ping is no answer.
            const bool answered = data.online && data.reach.state == MeasurementState::Ok;
            m_outcome = answered ? Outcome::Answered : Outcome::Lost;
            if (answered && m_phase != Phase::Out)
                begin(Phase::Back);
            else if (!answered && (m_phase != Phase::Out || m_time >= PingMotion::kFlight))
                sendPacket(); // the one that gets lost
        } else if (m_phase == Phase::Idle && m_next.reached && !old.reached) {
            begin(Phase::Fill);
        } else if (m_phase == Phase::Idle || (m_phase == Phase::Out && m_outcome == Outcome::Unknown)) {
            m_shown = m_next;
        } else if (!m_next.reached && !m_next.broken) {
            settle(); // forgotten, because another target was chosen
        }

        setAccessibleDescription(words());
        m_values[0]->setAddress(known(m_data.external)                                ? m_data.external.value.toString()
                                : m_data.external.state == MeasurementState::Unavailable ? m_data.external.error
                                : m_data.external.state == MeasurementState::Pending     ? QStringLiteral("Asking…")
                                                                                         : QStringLiteral("Unknown"), known(m_data.external));
        const auto age = [](const Measurement &m) { return known(m) && m.state == MeasurementState::Stale ? QStringLiteral(" (old)") : QString(); };
        m_values[0]->setToolTip(known(m_data.external) ? QStringLiteral("Your address on the internet, as Cloudflare saw it at %1%2")
                                                             .arg(m_data.external.collectedAt.toLocalTime().toString(QStringLiteral("HH:mm")),
                                                                  age(m_data.external).isEmpty() ? QString() : QStringLiteral(". It may have changed; press Refresh."))
                                                       : m_data.external.error);
        m_values[1]->setAddress(valueOr(m_data.gateway) + age(m_data.gateway), known(m_data.gateway));
        m_values[2]->setAddress(valueOr(m_data.address) + age(m_data.address), known(m_data.address));
        place();
        startFlow();
        update();
    }
    // What is under the mouse, with the values it has now.
    Tip tipAt(const QPoint &pos) const override
    {
        const double icon = iconSize(), y = lineY();
        const auto value = [](const Measurement &m) { return known(m) ? m.value.toString() + (m.state == MeasurementState::Stale ? QStringLiteral(" (old)") : QString()) : QString(); };
        for (int i = 0; i < 3; ++i) {
            const QRect area = QRectF(centre(i) - slot() / 2, top(), slot(), icon + 84).toRect();
            if (std::abs(pos.x() - centre(i)) > qMin(slot() / 2, icon) || !area.contains(pos))
                continue;
            const QString ip = value(i == 0 ? m_data.external : i == 1 ? m_data.gateway : m_data.address);
            const QString own = ip.isEmpty() ? QString() : QStringLiteral("%1\n").arg(ip);
            if (i == 0)
                return {QStringLiteral("Internet"), own + (ip.isEmpty() ? QStringLiteral("Everything outside your own network.") : QStringLiteral("This is the address websites see when you visit them. It belongs to your internet connection, not to this PC alone.")), area};
            if (i == 1)
                return {QStringLiteral("Gateway"), own + QStringLiteral("The way out: everything for other networks is handed to it first. With WSL this is usually a virtual switch inside Windows, not your home router."), area};
            return {QStringLiteral("This PC"), own + QStringLiteral("The address of Ubuntu on this PC. It is valid only inside Windows; your Wi-Fi address is another one."), area};
        }
        for (int k = 0; k < 2; ++k) {
            const QRect area = QRectF(lineStart(k), y - 36, lineEnd(k) - lineStart(k), 72).toRect();
            if (!area.contains(pos))
                continue;
            QString body;
            if (m_next.hasTime)
                body = QStringLiteral("%1 answered in %2 on average. %3").arg(m_data.target, milliseconds(m_next.ms),
                       m_next.ms < 50 ? QStringLiteral("Nobody notices such a short delay.") : m_next.ms < 150 ? QStringLiteral("Fine for websites and video; fast games may feel it.") : QStringLiteral("Calls and games can feel slow with this."));
            else if (m_next.broken)
                body = QStringLiteral("%1 did not answer the last ping. The internet may be gone, or only this address is silent.").arg(m_data.target);
            else if (m_next.reached)
                body = QStringLiteral("A website answered, but %1 ignores pings.").arg(m_data.target);
            else
                body = QStringLiteral("Not tested yet. Press Refresh.");
            if (isFlowing())
                body += QStringLiteral("\n\nViolet packets go out, blue ones come in. There are more of them when more data is measured.");
            return {QStringLiteral("The way to the internet"), body, area};
        }
        return {};
    }
    // Packets pass all the time, as long as the connection works.
    bool isFlowing() const { return m_flowFrames.isActive(); }
    QString words() const
    {
        QString s = QStringLiteral("Internet %1").arg(known(m_data.reach) ? (m_data.online ? QStringLiteral("answers") : QStringLiteral("does not answer"))
                                                                          : valueOr(m_data.reach).toLower());
        if (m_data.online && known(m_data.latency))
            s += QStringLiteral(" in %1 ms").arg(m_data.latency.value.toString());
        return s + QStringLiteral(", your address there %1, gateway %2, this PC %3").arg(valueOr(m_data.external), valueOr(m_data.gateway), valueOr(m_data.address));
    }
    // What stands above the line at this moment.
    QString caption() const
    {
        if (m_phase == Phase::Back && m_next.hasTime && m_time >= PingMotion::kCountFrom) {
            const double t = (m_time - PingMotion::kCountFrom) / PingMotion::kCount;
            return t >= 1 ? m_next.above : milliseconds(m_next.ms * eased(QEasingCurve::OutCubic, t));
        }
        return captionNow().above;
    }
    QString movement() const
    {
        switch (m_phase) {
        case Phase::Idle: return m_frames.isActive() ? QStringLiteral("settling") : QStringLiteral("still");
        case Phase::Out:  return QStringLiteral("out");
        case Phase::Back: return QStringLiteral("back");
        case Phase::Lost: return QStringLiteral("lost");
        case Phase::Fill: return QStringLiteral("fill");
        }
        return {};
    }

protected:
    void resizeEvent(QResizeEvent *) override { place(); }
    void showEvent(QShowEvent *) override
    {
        m_onScreen = true;
        if (m_pinging && canMove())
            sendPacket();
        startFlow();
    }
    // Also sent when the window is minimised.
    void hideEvent(QHideEvent *) override
    {
        m_onScreen = false;
        settle();
        stopFlow();
        for (AddressLabel *label : m_values)
            label->settle();
    }

    void paintEvent(QPaintEvent *event) override
    {
        const Theme::Palette &c = Theme::colors();
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const double icon = iconSize();
        const bool names = event->rect().bottom() > top() + icon + 8; // the moving part is above them
        const double y = lineY();

        for (int i = 0; i < 3; ++i) {
            const Node &n = m_nodes[i];
            if (n.ring < 0)
                continue;
            const double t = n.ring / PingMotion::kRing;
            QColor ring = c.*n.colour;
            ring.setAlphaF(float(0.55 * (1 - t) * (1 - t)));
            const double r = icon * 0.5 + kRingWidens * eased(QEasingCurve::OutCubic, t);
            p.setPen(QPen(ring, 2.5 - 1.5 * t));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QPointF(centre(i), y), r, r);
        }

        drawLine(p, 0);
        drawLine(p, 1);
        drawFlow(p);
        drawPacket(p);

        const bool newGlobe = m_phase == Phase::Back || (m_phase == Phase::Lost && m_time >= PingMotion::kShakeFrom);
        int i = 0;
        for (const auto &[file, name, meaning, lit] :
             {std::tuple{"network-large", "Internet", "Your public address", newGlobe ? m_next.reached : m_shown.reached},
              std::tuple{"gateway-large", "Gateway", "The way out of this PC", m_data.gateway.state == MeasurementState::Ok},
              std::tuple{"computer-large", "This PC", "Ubuntu, eth0", m_data.address.state == MeasurementState::Ok}}) {
            const Node &n = m_nodes[i];
            const double x = centre(i);
            const double hop = n.hop < 0 ? 0 : std::sin(n.hop / PingMotion::kHop * kPi);
            p.save();
            p.translate(x, y);
            if (n.kick) // pushed back by what it sends
                p.translate(5 * hop, 0);
            else
                p.scale(1 + 0.07 * hop, 1 + 0.07 * hop);
            if (n.shake >= 0)
                p.translate(6 * std::sin(n.shake / PingMotion::kShake * 6 * kPi) * (1 - n.shake / PingMotion::kShake), 0);
            p.drawPixmap(QPointF(-icon / 2, -icon / 2), pixmap(i, QString::fromLatin1(file), lit ? c.accent : c.muted));
            p.restore();
            ++i;
            if (!names)
                continue;
            text(p, {x - slot() / 2, top() + icon + 8, slot(), 28}, QString::fromLatin1(name), Theme::uiFont(19, QFont::DemiBold), c.ink, Qt::AlignCenter);
            text(p, {x - slot() / 2, top() + icon + 62, slot(), 20}, QString::fromLatin1(meaning), Theme::uiFont(13), c.muted, Qt::AlignCenter);
        }
        drawCaption(p);
    }

private:
    static constexpr double kPi = 3.14159265358979;
    static constexpr double kRingWidens = 20;
    static constexpr double kPacket = 7;                // radius
    static constexpr double kGap = 2, kBrokenGap = 3.4; // between dashes, in line widths

    // The part of the data that the line and the words on it show.
    struct Answer
    {
        QString above, below;
        bool reached = false;
        bool broken = false;
        bool hasTime = false;
        double ms = 0;
        QColor Theme::Palette::*line = &Theme::Palette::ok;
    };
    enum class Phase { Idle, Out, Back, Lost, Fill };
    enum class Outcome { Unknown, Answered, Lost };
    struct Node // times since something began; below zero: nothing
    {
        double ring = -1, hop = -1, shake = -1;
        bool kick = false;
        QColor Theme::Palette::*colour = &Theme::Palette::accent;
        bool moves() const { return ring >= 0 || hop >= 0 || shake >= 0; }
    };

    static double eased(QEasingCurve::Type curve, double t) { return QEasingCurve(curve).valueForProgress(qBound(0.0, t, 1.0)); }
    static QString milliseconds(double ms) { return QStringLiteral("%1 ms").arg(ms, 0, 'f', 0); }
    static QColor between(const QColor &a, const QColor &b, double t)
    {
        const auto mix = [t](int from, int to) { return int(std::lround(from + (to - from) * t)); };
        return {mix(a.red(), b.red()), mix(a.green(), b.green()), mix(a.blue(), b.blue())};
    }
    static Answer answerOf(const OverviewData &d)
    {
        Answer a;
        const bool noPing = known(d.reach) && !d.online;
        a.reached = d.online || d.webOnly;
        a.broken = !a.reached && (noPing || d.reach.state == MeasurementState::Failed);
        if (d.online && known(d.latency)) {
            const double lost = d.loss.value.toDouble();
            a.hasTime = true;
            a.ms = d.latency.value.toDouble();
            a.above = milliseconds(a.ms);
            a.below = QStringLiteral("%1 answers, %2").arg(d.target, lost > 0 ? QStringLiteral("%1% lost").arg(d.loss.value.toString()) : QStringLiteral("nothing lost"));
            if (lost > 0)
                a.line = &Theme::Palette::stale;
            if (d.reach.state == MeasurementState::Stale) { // it was like this then
                a.line = &Theme::Palette::muted;
                a.below = QStringLiteral("old: last answer at %1").arg(d.reach.collectedAt.toLocalTime().toString(QStringLiteral("HH:mm")));
            }
        } else if (d.webOnly) {
            a.above = QStringLiteral("Web works");
            a.below = QStringLiteral("%1 does not answer pings").arg(d.target);
        } else if (noPing) {
            a.above = QStringLiteral("No answer");
            a.below = QStringLiteral("from %1").arg(d.target);
        } else if (d.reach.state == MeasurementState::Pending) {
            a.above = QStringLiteral("Checking…");
        }
        return a;
    }
    bool isNewResult() const
    {
        const Measurement &now = m_data.reach;
        return (known(now) || now.state == MeasurementState::Failed)
               && (now.collectedAt != m_before.collectedAt || now.state != m_before.state || now.error != m_before.error);
    }

    // ---- What happens when ----

    bool canMove() const { return m_onScreen && Motion::enabled() && !window()->isMinimized(); }
    void begin(Phase phase)
    {
        m_phase = phase;
        m_time = 0;
        if (phase == Phase::Back)
            react(0, m_next.line);
        if (!m_frames.isActive()) {
            m_clock.start();
            m_frames.start();
        }
        update();
    }
    void sendPacket()
    {
        if (m_phase != Phase::Out) {
            if (m_phase != Phase::Idle)
                m_shown = m_next; // a new ping before the last answer was drawn to its end
            m_quiet = 0;
        }
        begin(Phase::Out);
        m_nodes[2].hop = 0;
        m_nodes[2].kick = true;
    }
    // An icon gives way, with one ring around it.
    void react(int node, QColor Theme::Palette::*ring)
    {
        Node &n = m_nodes[node];
        n.hop = n.ring = 0;
        n.kick = false;
        n.colour = ring;
    }
    void settle()
    {
        m_frames.stop();
        for (Node &n : m_nodes)
            n = {};
        rest();
    }
    // The end state; a last ring may still fade.
    void rest()
    {
        m_phase = Phase::Idle;
        m_outcome = Outcome::Unknown;
        m_shown = m_next;
        m_quiet = 0;
        update();
    }
    void tick()
    {
        if (!canMove()) {
            settle();
            return;
        }
        using namespace PingMotion;
        const QRegion before = moving();
        const double ms = qMin(double(m_clock.restart()), kLongestStep);
        for (Node &n : m_nodes) {
            for (const auto &[time, length] : {std::pair{&n.ring, kRing}, std::pair{&n.hop, kHop}, std::pair{&n.shake, kShake}}) {
                if (*time >= 0 && (*time += ms) >= length)
                    *time = -1;
            }
        }
        const double was = m_time;
        const auto passed = [this, was](double time) { return was < time && m_time >= time; };
        switch (m_phase) {
        case Phase::Idle:
            break;
        case Phase::Out:
            m_time += m_time < kFlight && m_outcome != Outcome::Unknown ? ms * kHurry : ms;
            m_quiet = qMin(1.0, m_quiet + ms / kQuiet);
            if (passed(kFlight / 2))
                react(1, &Theme::Palette::accent);
            if (m_outcome == Outcome::Lost && wayOut(m_time) >= lossAt()) {
                m_lostAt = qMax(lossAt(), wayOut(was));
                begin(Phase::Lost);
            } else if (m_outcome == Outcome::Answered && m_time >= kFlight) {
                begin(Phase::Back);
            } else {
                if (passed(kFlight))
                    react(0, &Theme::Palette::accent);
                if (m_time >= kFlight + kPause) {
                    if (m_pinging)
                        sendPacket();
                    else
                        rest(); // it ended, and there is nothing new to show
                }
            }
            break;
        case Phase::Back:
            m_time += ms;
            if (passed(kReturn / 2))
                react(1, m_next.line);
            if (passed(kReturn))
                react(2, m_next.line);
            if (m_time >= qMax(kReturn, kCountFrom + kCount))
                rest();
            break;
        case Phase::Lost:
            m_time += ms;
            if (m_next.broken && passed(kShakeFrom))
                m_nodes[0].shake = 0;
            if (!m_next.broken)
                m_quiet = qMax(0.0, m_quiet - ms / kQuiet); // the older answer still counts
            if (m_time >= kLost) {
                if (m_next.reached && !m_shown.reached)
                    begin(Phase::Fill);
                else
                    rest();
            }
            break;
        case Phase::Fill:
            m_time += ms;
            if (m_time >= kFill)
                rest();
            break;
        }
        update(before | moving());
        if (m_phase == Phase::Idle && std::none_of(std::begin(m_nodes), std::end(m_nodes), [](const Node &n) { return n.moves(); }))
            m_frames.stop();
    }

    // ---- The steady flow ----

    bool works() const { return m_next.reached && m_data.reach.state == MeasurementState::Ok; }
    void startFlow()
    {
        if (!works() || !canMove()) {
            stopFlow();
            return;
        }
        if (m_flowFrames.isActive())
            return;
        m_flowClock.start();
        m_flowFrames.start();
    }
    void stopFlow()
    {
        m_flowFrames.stop();
        m_packets.clear();
        m_flowSeen = 0;
        m_sinceOut = m_sinceIn = 0;
        update();
    }
    // How long until the next one, from the rate that was really measured.
    double interval(double TrafficSample::*which) const
    {
        using namespace PingMotion;
        const bool current = !m_data.traffic.isEmpty() && m_data.traffic.last().time.secsTo(QDateTime::currentDateTimeUtc()) <= NetworkService::kMaxGapSeconds;
        const double rate = current ? m_data.traffic.last().*which : 0;
        const double busy = rate <= kCalmRate ? 0 : qMin(1.0, std::log(rate / kCalmRate) / std::log(kBusyRate / kCalmRate));
        return kSeldom + (kOften - kSeldom) * std::sqrt(busy);
    }
    void flow()
    {
        if (!canMove() || !works()) {
            stopFlow();
            return;
        }
        using namespace PingMotion;
        const double ms = qMin(double(m_flowClock.restart()), kLongestStep);
        // The ping has the line for itself.
        m_flowSeen = qBound(0.0, m_flowSeen + (m_phase == Phase::Idle ? ms : -2 * ms) / 400, 1.0);
        for (Flying &f : m_packets)
            f.way += ms / kCruise;
        m_packets.removeIf([](const Flying &f) { return f.way >= 1; });
        if ((m_sinceOut += ms) >= interval(&TrafficSample::txBitsPerSecond)) {
            m_sinceOut = 0;
            m_packets << Flying{0, true};
        }
        if ((m_sinceIn += ms) >= interval(&TrafficSample::rxBitsPerSecond) * 1.07) { // not in step with the others
            m_sinceIn = 0;
            m_packets << Flying{0, false};
        }
        const double y = lineY();
        for (int k = 0; k < 2; ++k)
            update(QRectF(lineStart(k) - 8, y - 8, lineEnd(k) - lineStart(k) + 16, 16).toAlignedRect());
    }
    void drawFlow(QPainter &p) const
    {
        if (m_flowSeen <= 0)
            return;
        const Theme::Palette &c = Theme::colors();
        const double y = lineY();
        constexpr double length = 15, thick = 6;
        for (const Flying &f : m_packets) {
            const double x = at(f.out ? f.way : 1 - f.way);
            for (int k = 0; k < 2; ++k) {
                const double seen = visibleAt(x, lineStart(k), lineEnd(k)) * m_flowSeen;
                if (seen <= 0)
                    continue;
                p.setOpacity(seen);
                p.setPen(QPen(c.sheet, 2)); // stands out from the line
                p.setBrush(f.out ? c.upload : c.accent);
                p.drawRoundedRect(QRectF(x - length / 2, y - thick / 2, length, thick), thick / 2, thick / 2);
            }
        }
        p.setOpacity(1);
    }

    // ---- Where things are. The way is counted from this PC (0) to the internet (1). ----

    static double wayOut(double time) { return eased(QEasingCurve::InOutSine, time / PingMotion::kFlight); }
    static double wayBack(double time) { return 1 - eased(QEasingCurve::InOutSine, time / PingMotion::kReturn); }
    double lineStart(int k) const { return centre(k) + iconSize() / 2 + 22; }
    double lineEnd(int k) const { return centre(k + 1) - iconSize() / 2 - 22; }
    double lineY() const { return top() + iconSize() / 2; }
    double at(double way) const { return lineEnd(1) + (lineStart(0) - lineEnd(1)) * way; }
    // A little beyond the gateway.
    double lossAt() const { return 1 - 0.62 * (lineEnd(0) - lineStart(0)) / (lineEnd(1) - lineStart(0)); }

    // The part of the picture that changes from one frame to the next.
    QRegion moving() const
    {
        QRegion r;
        const double y = lineY();
        if (m_phase != Phase::Idle) {
            const bool words = m_phase != Phase::Out || m_quiet < 1;
            const double half = words ? 36 : 12;
            r += QRectF(lineStart(0) - 14, y - half, lineEnd(0) - lineStart(0) + 28, 2 * half).toAlignedRect();
            r += QRectF(lineStart(1) - 14, y - 12, lineEnd(1) - lineStart(1) + 28, 24).toAlignedRect();
        }
        const double reach = iconSize() / 2 + kRingWidens + 4;
        for (int i = 0; i < 3; ++i) {
            if (m_nodes[i].moves())
                r += QRectF(centre(i) - reach, y - reach, 2 * reach, 2 * reach).toAlignedRect();
        }
        return r;
    }

    // ---- Drawing ----

    static void stroke(QPainter &p, double from, double to, double y, const QColor &colour, double gap)
    {
        QPen pen(colour, 3, Qt::SolidLine, Qt::RoundCap);
        if (gap > 0.02)
            pen.setDashPattern({6 - gap, gap});
        p.setPen(pen);
        p.drawLine(QPointF(from, y), QPointF(to, y));
    }
    // Without an answer only the way to the internet is marked: whether the
    // gateway works was not tested by itself.
    void drawLine(QPainter &p, int k) const
    {
        const Theme::Palette &c = Theme::colors();
        const double from = lineStart(k), to = lineEnd(k), y = lineY();
        const auto gapOf = [k](const Answer &a) { return a.reached ? 0 : a.broken && k == 0 ? kBrokenGap : kGap; };
        const auto colourOf = [k, &c](const Answer &a) { return a.reached ? c.*a.line : a.broken && k == 0 ? c.failed : c.rule; };
        // What was known before steps back while it is being checked.
        double gap = gapOf(m_shown);
        QColor colour = between(colourOf(m_shown), m_shown.reached ? between(c.rule, c.*m_shown.line, 0.25) : c.rule, m_quiet);
        if (m_phase == Phase::Lost && m_next.broken) {
            const double t = eased(QEasingCurve::OutCubic, m_time / PingMotion::kBreak);
            gap += (gapOf(m_next) - gap) * t;
            colour = between(colour, colourOf(m_next), t);
        }
        // Solid from the internet up to here.
        const double filled = m_phase == Phase::Back   ? at(wayBack(m_time))
                              : m_phase == Phase::Fill ? at(1 - eased(QEasingCurve::InOutCubic, m_time / PingMotion::kFill))
                                                       : from;
        if (filled < to)
            stroke(p, from, to, y, colour, gap);
        if (filled > from)
            stroke(p, from, qMin(filled, to), y, c.*m_next.line, 0);
    }
    // What moves goes into an icon softly, over the last few pixels.
    static double visibleAt(double x, double from, double to) { return qBound(0.0, 1 - qMax(from - x, x - to) / 10, 1.0); }
    void drawPacket(QPainter &p) const
    {
        if (m_phase == Phase::Idle || m_phase == Phase::Fill)
            return;
        using namespace PingMotion;
        const Theme::Palette &c = Theme::colors();
        const double y = lineY();
        QColor colour = m_phase == Phase::Back ? c.*m_next.line : c.accent;
        double head = 0, tail = 0, strength = 1, size = 1;
        if (m_phase == Phase::Out) {
            head = wayOut(m_time);
            tail = wayOut(m_time - kTail);
        } else if (m_phase == Phase::Back) {
            head = wayBack(m_time);
            tail = wayBack(m_time - kTail);
        } else {
            // It slows down, and is gone before it gets anywhere.
            const double t = qMin(1.0, m_time / kFadeOut);
            head = qMin(0.97, m_lostAt + 0.07 * eased(QEasingCurve::OutCubic, t));
            tail = head - 0.07 * (1 - t);
            strength = 1 - t * t;
            size = 1 - 0.4 * t;
            colour = between(colour, m_next.broken ? c.failed : c.muted, eased(QEasingCurve::OutCubic, 2 * t));
        }
        const double x = at(head), end = at(tail);
        const bool arrived = m_phase != Phase::Lost && m_time >= (m_phase == Phase::Out ? kFlight : kReturn);
        for (int k = 0; k < 2; ++k) {
            const double from = lineStart(k), to = lineEnd(k);
            p.save();
            p.setClipRect(QRectF(from - 10, y - 12, to - from + 20, 24), Qt::IntersectClip);
            if (std::abs(x - end) > 1) {
                // Weaker towards its end, and where the line meets an icon.
                QLinearGradient fade(x, 0, end, 0);
                constexpr int stops = 12;
                for (int i = 0; i <= stops; ++i) {
                    const double back = double(i) / stops, here = x + (end - x) * back;
                    QColor part = colour;
                    part.setAlphaF(float(0.8 * strength * (1 - back) * visibleAt(here, from, to)));
                    fade.setColorAt(back, part);
                }
                p.setPen(Qt::NoPen);
                p.setBrush(fade);
                const double h = (kPacket - 1) * size;
                QPainterPath comet(QPointF(x, y - h));
                comet.quadTo(QPointF((x + end) / 2, y - h * 0.8), QPointF(end, y));
                comet.quadTo(QPointF((x + end) / 2, y + h * 0.8), QPointF(x, y + h));
                p.drawPath(comet);
            }
            // It goes into an icon and comes out on the other side.
            const double seen = strength * visibleAt(x, from, to);
            if (!arrived && seen > 0) {
                p.setOpacity(seen);
                p.setPen(QPen(c.sheet, 2));
                p.setBrush(colour);
                p.drawEllipse(QPointF(x, y), kPacket * size, kPacket * size);
            }
            p.restore();
        }
    }
    // When the words on the line change over in this phase; below zero: not at all.
    double wordsChangeAt() const
    {
        switch (m_phase) {
        case Phase::Back: return PingMotion::kCountFrom;
        case Phase::Lost: return PingMotion::kShakeFrom;
        case Phase::Fill: return PingMotion::kFill / 2;
        default:          return -1;
        }
    }
    const Answer &captionNow() const { return wordsChangeAt() >= 0 && m_time >= wordsChangeAt() ? m_next : m_shown; }
    void drawCaption(QPainter &p) const
    {
        const Theme::Palette &c = Theme::colors();
        const double from = lineStart(0), to = lineEnd(0), y = lineY();
        const Answer &a = captionNow();
        const double quiet = &a == &m_next ? 0 : m_quiet;
        const auto put = [&](const QString &s, const QString &whole, double top, const QFont &font, const QColor &colour) {
            const double w = QFontMetricsF(font).horizontalAdvance(whole) + 4;
            if (w > to - from + 24) // no room in a narrow window: the status line says it too
                return;
            // A number that counts keeps its unit in place.
            text(p, {(from + to - w) / 2, top, w, 26}, s, font, colour, s == whole ? Qt::AlignCenter : Qt::AlignRight | Qt::AlignVCenter);
        };
        // The old words go, then the new ones come.
        const double change = wordsChangeAt();
        p.setOpacity(change < 0 ? 1 : qMin(1.0, std::abs(m_time - change) / PingMotion::kWords));
        put(caption(), a.above, y - 34, Theme::uiFont(19, QFont::DemiBold), between(a.broken ? c.failed : c.ink, c.muted, quiet));
        put(a.below, a.below, y + 8, Theme::uiFont(13), c.muted);
        p.setOpacity(1);
    }
    // Drawn from SVG only when something about it changed, not in every frame.
    const QPixmap &pixmap(int i, const QString &file, const QColor &colour)
    {
        Drawn &d = m_drawn[i];
        const int size = int(iconSize());
        const double ratio = devicePixelRatioF();
        if (d.colour != colour || d.size != size || !qFuzzyCompare(d.ratio, ratio))
            d = {Theme::iconPixmap(file, colour, size, ratio), colour, size, ratio};
        return d.pixmap;
    }

    // Larger in a larger window, within reason.
    double iconSize() const { return qBound(64.0, qMin(height() * 0.34, width() * 0.13), 150.0); }
    double top() const { return (height() - iconSize() - 82) / 2; }
    double slot() const { return qMin(260.0, width() / 3.0); }
    // Not pushed to the edges of a very wide window.
    double centre(int i) const
    {
        const double span = qMin(double(width()), 1280.0) - slot();
        return width() / 2.0 + (i - 1) * span / 2;
    }
    void place()
    {
        for (int i = 0; i < 3; ++i) {
            const int w = m_values[i]->sizeHint().width() + 2;
            m_values[i]->setGeometry(int(centre(i) - w / 2.0), int(top() + iconSize() + 37), w, 24);
        }
    }

    struct Drawn
    {
        QPixmap pixmap;
        QColor colour;
        int size = 0;
        double ratio = 0;
    };

    OverviewData m_data;
    AddressLabel *m_values[3];
    Drawn m_drawn[3];

    Answer m_shown, m_next; // on screen, and what the movement leads to
    Measurement m_before;   // the result there was when the ping started
    bool m_pinging = false;
    bool m_resultDue = false;
    bool m_onScreen = false;

    struct Flying
    {
        double way = 0; // 0 to 1
        bool out = true;
    };
    QList<Flying> m_packets;
    QTimer m_flowFrames;
    QElapsedTimer m_flowClock;
    double m_flowSeen = 0; // fades in, and out of the way of a ping
    double m_sinceOut = 0, m_sinceIn = 0;

    QTimer m_frames;        // runs only while something moves
    QElapsedTimer m_clock;
    Phase m_phase = Phase::Idle;
    Outcome m_outcome = Outcome::Unknown;
    double m_time = 0;      // in this phase
    double m_quiet = 0;     // how far an older answer has stepped back
    double m_lostAt = 0;
    Node m_nodes[3];
};

// ---- Traffic ----------------------------------------------------------------------------------------

// Received and sent over the last five minutes. Every corner of a line is the
// average between two real counter readings; where none were taken the line is
// interrupted. Nothing is smoothed or filled in.
class TrafficChart : public QWidget, public TipSource
{
public:
    // The reading nearest to the mouse.
    Tip tipAt(const QPoint &pos) const override
    {
        if (m_samples.isEmpty())
            return {};
        const QRectF plot(0, 18, width() - 1, height() - 38);
        const QDateTime now = m_problem.isEmpty() ? m_samples.last().time : QDateTime::currentDateTimeUtc();
        const double back = (plot.right() - 3 - pos.x()) / (plot.width() - 3) * kSeconds; // seconds ago
        const TrafficSample *nearest = nullptr;
        for (const TrafficSample &s : m_samples) {
            if (!nearest || std::abs(s.time.secsTo(now) - back) < std::abs(nearest->time.secsTo(now) - back))
                nearest = &s;
        }
        const QRect area(pos.x() - 5, 0, 10, height());
        const QString then = now.addSecs(-qint64(back)).toLocalTime().toString(QStringLiteral("HH:mm:ss"));
        if (std::abs(nearest->time.secsTo(now) - back) > kGapSeconds)
            return {then, QStringLiteral("Nothing was read at that time."), area};
        return {nearest->time.toLocalTime().toString(QStringLiteral("HH:mm:ss")),
                QStringLiteral("Received %1\nSent %2").arg(NetFormat::bitRate(nearest->rxBitsPerSecond), NetFormat::bitRate(nearest->txBitsPerSecond)), area};
    }
    static constexpr int kSeconds = 300;
    static constexpr int kGapSeconds = 12; // further apart than this: not measured in between

    explicit TrafficChart(QWidget *parent)
        : QWidget(parent)
    {
        setMinimumSize(260, 180);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding); // takes the height there is
    }
    void setSamples(const QList<TrafficSample> &samples, const QString &problem)
    {
        m_samples = samples;
        m_problem = problem;
        setAccessibleDescription(samples.isEmpty() ? emptyText() : QStringLiteral("%1 readings").arg(samples.size()));
        update();
    }

protected:
    QString emptyText() const
    {
        return m_problem.isEmpty() ? QStringLiteral("The chart starts after the second reading, a few seconds from now")
                                   : QStringLiteral("No readings: %1").arg(m_problem);
    }

    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF plot(0, 18, width() - 1, height() - 38);
        const double top = TrafficGraph::scaleFor(m_samples);
        // More lines when there is more height, always at round parts of the scale.
        const int parts = plot.height() > 150 ? 4 : 2;
        for (int i = 0; i <= (m_samples.isEmpty() ? 0 : parts); ++i) {
            const double y = std::round(plot.bottom() - plot.height() * i / parts) + 0.5;
            p.setPen(QPen(i == 0 ? c.rule : c.ruleSoft, 1));
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            if (i > 0 && !m_samples.isEmpty())
                text(p, {0, y - 17, 90, 16}, NetFormat::bitRate(top * i / parts).replace(QLatin1String(".00 "), QLatin1String(" ")).replace(QLatin1String(".0 "), QLatin1String(" ")), Theme::uiFont(11), c.muted);
        }
        const double below = plot.bottom() + 4;
        text(p, {0, below, 90, 16}, QStringLiteral("5 min ago"), Theme::uiFont(11), c.muted);
        text(p, {plot.right() - 60, below, 60, 16}, QStringLiteral("now"), Theme::uiFont(11), c.muted, Qt::AlignRight | Qt::AlignVCenter);
        if (m_samples.isEmpty()) {
            text(p, plot, emptyText(), Theme::uiFont(13), m_problem.isEmpty() ? c.muted : c.failed, Qt::AlignCenter);
            return;
        }

        const QDateTime now = m_problem.isEmpty() ? m_samples.last().time : QDateTime::currentDateTimeUtc();
        if (!m_problem.isEmpty())
            text(p, {96, below, plot.width() - 170, 16}, QStringLiteral("No new readings: %1").arg(m_problem), Theme::uiFont(11), c.failed, Qt::AlignCenter);
        p.setClipRect(plot.adjusted(-1, -3, 4, 1));
        for (const bool received : {true, false}) {
            const QColor colour = received ? c.accent : c.upload;
            QColor tint = colour;
            tint.setAlpha(received ? 38 : 30);
            QPainterPath line;
            double firstX = 0;
            QPointF last;
            const auto finish = [&] {
                if (line.isEmpty())
                    return;
                QPainterPath ground = line;
                ground.lineTo(last.x(), plot.bottom());
                ground.lineTo(firstX, plot.bottom());
                ground.closeSubpath();
                p.fillPath(ground, tint);
                p.setPen(QPen(colour, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.setBrush(Qt::NoBrush);
                p.drawPath(line);
                line = {};
            };
            for (int i = 0; i < m_samples.size(); ++i) {
                const TrafficSample &s = m_samples.at(i);
                if (s.time.secsTo(now) > kSeconds + 10)
                    continue;
                const double rate = received ? s.rxBitsPerSecond : s.txBitsPerSecond;
                const QPointF at(plot.right() - 3 - (plot.width() - 3) * s.time.secsTo(now) / kSeconds, plot.bottom() - plot.height() * qMin(1.0, rate / top));
                if (line.elementCount() > 0 && m_samples.at(i - 1).time.secsTo(s.time) > kGapSeconds)
                    finish();
                if (line.elementCount() == 0) {
                    line.moveTo(at);
                    firstX = at.x();
                } else {
                    line.lineTo(at);
                }
                last = at;
            }
            finish();
            p.setPen(Qt::NoPen);
            p.setBrush(colour);
            p.drawEllipse(last, 2.5, 2.5);
        }
    }

private:
    QList<TrafficSample> m_samples;
    QString m_problem;
};

// ---- Recent activity -----------------------------------------------------------------------------------

// What happened in this session, newest first: as many lines as fit.
class ActivityList : public QWidget, public TipSource
{
public:
    Tip tipAt(const QPoint &pos) const override // the whole sentence, when it was shortened
    {
        const int row = pos.y() / kRow;
        if (row < 0 || row >= m_events.size() || (row + 1) * kRow > height())
            return {};
        return {m_events.at(row).time.toLocalTime().toString(QStringLiteral("HH:mm:ss")), m_events.at(row).sentence, QRect(0, row * kRow, width(), kRow)};
    }
    static constexpr int kRow = 26;

    explicit ActivityList(QWidget *parent)
        : QWidget(parent)
    {
        setMinimumSize(240, 3 * kRow);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    void setEvents(const QList<OverviewData::Event> &events)
    {
        m_events = events;
        setAccessibleDescription(words());
        update();
    }
    QString words() const
    {
        QStringList s;
        for (const OverviewData::Event &e : m_events)
            s << e.sentence;
        return s.isEmpty() ? QStringLiteral("Nothing yet") : s.join(QStringLiteral("; "));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (m_events.isEmpty()) {
            text(p, {0, 0, double(width()), 22}, QStringLiteral("Test results and hosts that go offline"), Theme::uiFont(13), c.muted);
            text(p, {0, 20, double(width()), 22}, QStringLiteral("or come back are listed here."), Theme::uiFont(13), c.muted);
            return;
        }
        const int fit = qMin(int(m_events.size()), height() / kRow);
        for (int i = 0; i < fit; ++i) {
            const OverviewData::Event &e = m_events.at(i);
            const double y = i * kRow;
            Stamp::paintSymbol(&p, {7, y + kRow / 2.0}, e.state);
            text(p, {22, y, width() - 22 - 48.0, double(kRow)}, e.sentence, Theme::uiFont(13), c.ink2);
            text(p, {width() - 44.0, y, 44, double(kRow)}, e.time.toLocalTime().toString(QStringLiteral("HH:mm")), Theme::uiFont(12), c.muted,
                 Qt::AlignRight | Qt::AlignVCenter);
        }
    }

private:
    QList<OverviewData::Event> m_events;
};

// ---- Overview --------------------------------------------------------------------------------------------

Overview::Overview(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The state in words, and what can be done.
    auto *top = new QHBoxLayout;
    top->setContentsMargins(kMargin, 32, kMargin, 0);
    top->setSpacing(12);
    m_symbol = new QLabel(this);
    m_symbol->setFixedSize(28, 28);
    top->addWidget(m_symbol);
    auto *words = new QVBoxLayout;
    words->setSpacing(0);
    m_title = new QLabel(this);
    m_title->setObjectName(QStringLiteral("summaryTitle"));
    m_detail = new QLabel(this);
    m_detail->setObjectName(QStringLiteral("summaryDetail"));
    m_detail->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_detail->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    words->addWidget(m_title);
    words->addWidget(m_detail);
    top->addLayout(words, 1);
    m_details = new QPushButton(QStringLiteral("All values"), this);
    m_details->setProperty("variant", QStringLiteral("secondary"));
    m_details->setToolTip(QStringLiteral("Every measurement with the command it comes from"));
    m_refresh = new QPushButton(QStringLiteral("Refresh"), this);
    m_refresh->setToolTip(QStringLiteral("Measure again. Speed tests are not repeated: they use internet data"));
    top->addWidget(m_details);
    top->addWidget(m_refresh);
    layout->addLayout(top);
    connect(m_details, &QPushButton::clicked, this, &Overview::detailsRequested);
    connect(m_refresh, &QPushButton::clicked, this, &Overview::refreshRequested);

    // The parts are separated by lines that can be dragged.
    m_rows = new QSplitter(Qt::Vertical, this);
    m_rows->setObjectName(QStringLiteral("dashboardRows"));
    m_rows->setChildrenCollapsible(false);
    m_rows->setHandleWidth(1);
    layout->addWidget(m_rows, 1);
    auto *connection = new QWidget(m_rows);
    connection->setMinimumHeight(196);
    auto *pathRow = new QHBoxLayout(connection);
    pathRow->setContentsMargins(kMargin, 18, kMargin, 26);
    m_path = new PathView(connection);
    pathRow->addWidget(m_path);
    m_rows->addWidget(connection); // the connection is what this page is about

    m_split = new QSplitter(Qt::Horizontal, m_rows);
    m_split->setObjectName(QStringLiteral("contentSplitter"));
    m_split->setChildrenCollapsible(false);
    m_split->setHandleWidth(1);
    m_rows->addWidget(m_split);
    m_rows->setStretchFactor(0, 4);
    m_rows->setStretchFactor(1, 6);

    // ---- Main area: network activity ---------------------------------------------
    auto *main = new QWidget(m_split);
    main->setMinimumSize(320, 190);
    auto *ml = new QVBoxLayout(main);
    ml->setContentsMargins(kMargin, 20, 30, 20);
    ml->setSpacing(14);

    auto *activity = new Section(QStringLiteral("Network activity"), main);
    for (const auto &[label, object, tip] : {std::tuple{&m_received, "rateDown", "Received by Ubuntu right now"}, std::tuple{&m_sent, "rateUp", "Sent by Ubuntu right now"}}) {
        *label = new QLabel(main);
        (*label)->setObjectName(QString::fromLatin1(object));
        (*label)->setToolTip(QString::fromLatin1(tip));
        activity->titleRow()->addWidget(*label);
    }
    activity->titleRow()->addSpacing(8);
    connect(activity->addLink(QStringLiteral("Network")), &QPushButton::clicked, this, [this] { emit pageRequested(QStringLiteral("network")); });
    m_traffic = new TrafficChart(main);
    activity->body()->addWidget(m_traffic, 1);
    m_counters = new QLabel(main);
    m_counters->setObjectName(QStringLiteral("summaryDetail"));
    m_counters->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_counters->setToolTip(QStringLiteral("Counters of eth0 in Ubuntu. Windows programs such as a browser do not appear here."));
    activity->body()->addWidget(m_counters);
    ml->addWidget(activity, 1);

    // ---- Side surface: website check, recent activity ---------------------------
    m_side = new QFrame(m_split);
    m_side->setObjectName(QStringLiteral("sideSurface"));
    auto *sl = new QVBoxLayout(m_side);
    sl->setContentsMargins(0, 0, 0, 0);
    m_sideRows = new QSplitter(Qt::Vertical, m_side);
    m_sideRows->setObjectName(QStringLiteral("dashboardRows"));
    m_sideRows->setChildrenCollapsible(false);
    m_sideRows->setHandleWidth(1);
    sl->addWidget(m_sideRows);
    const auto part = [this](Section *section) {
        auto *host = new QWidget(m_sideRows);
        auto *l = new QVBoxLayout(host);
        section->setParent(host);
        l->addWidget(section);
        m_sideRows->addWidget(host);
        return host;
    };
    auto *check = new Section(QStringLiteral("Check a website"), m_side);
    m_check = new WebsiteCheck(m_side);
    check->body()->addWidget(m_check);
    check->body()->addStretch(1);
    part(check);
    auto *recent = new Section(QStringLiteral("Recent activity"), m_side);
    connect(recent->addLink(QStringLiteral("Diagnostics")), &QPushButton::clicked, this, [this] { emit pageRequested(QStringLiteral("diagnostics")); });
    m_activity = new ActivityList(m_side);
    recent->body()->addWidget(m_activity, 1);
    part(recent)->setMinimumHeight(96);
    m_sideRows->setStretchFactor(0, 0);
    m_sideRows->setStretchFactor(1, 1);

    m_split->addWidget(main);
    m_split->addWidget(m_side);
    m_split->setStretchFactor(0, 5);
    m_split->setStretchFactor(1, 2);
    for (QSplitter *s : {m_rows, m_split, m_sideRows}) {
        s->handle(1)->setToolTip(QStringLiteral("Drag to resize, double-click for the normal size"));
        s->handle(1)->installEventFilter(this);
        connect(s, &QSplitter::splitterMoved, this, [this, s] {
            const QList<int> sizes = s->sizes();
            if (const int all = sizes.value(0) + sizes.value(1); all > 0)
                m_shares[shareOf(s)] = double(sizes.value(0)) / all;
            if (s == m_sideRows)
                s->setStretchFactor(0, 1); // from now on it keeps its share, not its height
            m_moved->start();
        });
    }
    m_moved = new QTimer(this); // once, after the mouse came to rest
    m_moved->setSingleShot(true);
    m_moved->setInterval(400);
    connect(m_moved, &QTimer::timeout, this, &Overview::sharesChanged);

    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] { setStatus(m_state, m_title->text(), m_detail->text()); });
    setData({});
    setStatus(MeasurementState::NotTested, QStringLiteral("Not checked yet"), {});
    arrange();
    for (QSplitter *s : {m_rows, m_split, m_sideRows})
        applyShare(s);
}

// Beside and below each other the same divider has two different places.
QString Overview::shareOf(const QSplitter *s) const
{
    return s == m_rows ? QStringLiteral("connection") : s == m_sideRows ? QStringLiteral("website")
           : isStacked() ? QStringLiteral("activityHeight") : QStringLiteral("activityWidth");
}

void Overview::applyShare(QSplitter *s)
{
    const double share = m_shares.value(shareOf(s), -1);
    if (s == m_sideRows) // without a stretch factor a size would count as pixels
        s->setStretchFactor(0, share > 0 && share < 1 ? 1 : 0);
    if (share > 0 && share < 1)
        s->setSizes({qRound(share * 10000), qRound((1 - share) * 10000)});
    else if (s == m_rows)
        s->setSizes({4000, 6000});
    else if (s == m_split)
        s->setSizes(isStacked() ? QList<int>{4500, 5500} : QList<int>{6500, 3500});
    else
        s->setSizes({s->widget(0)->sizeHint().height(), qMax(96, s->height() - s->widget(0)->sizeHint().height())});
}

void Overview::setShares(const QHash<QString, double> &shares)
{
    m_shares = shares;
    arrange();
    for (QSplitter *s : {m_rows, m_split, m_sideRows})
        applyShare(s);
}

bool Overview::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress)
        m_justReset = false;
    // The hand may still move a little before it lets go: that is no drag.
    if (m_justReset && (event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonRelease)) {
        m_justReset = event->type() == QEvent::MouseMove;
        return true;
    }
    if (event->type() == QEvent::MouseButtonPress && object == m_split->handle(1) && !isStacked())
        m_side->setMaximumWidth(QWIDGETSIZE_MAX); // the limit is for the normal place only
    if (event->type() == QEvent::MouseButtonRelease && object == m_split->handle(1))
        QTimer::singleShot(0, this, [this] { arrange(); });
    if (event->type() == QEvent::MouseButtonDblClick) {
        for (QSplitter *s : {m_rows, m_split, m_sideRows}) {
            if (object == s->handle(1)) {
                m_shares.remove(shareOf(s));
                m_justReset = true;
                arrange();
                applyShare(s);
                m_moved->start();
                return true;
            }
        }
    }
    return QWidget::eventFilter(object, event);
}

void Overview::setPinging(bool on) { m_path->setPinging(on); }

void Overview::setStatus(MeasurementState state, const QString &title, const QString &detail)
{
    m_state = state;
    const qreal ratio = devicePixelRatioF();
    QPixmap mark(QSize(28, 28) * ratio);
    mark.setDevicePixelRatio(ratio);
    mark.fill(Qt::transparent);
    {
        QPainter p(&mark);
        p.translate(14, 14);
        p.scale(2.1, 2.1);
        Stamp::paintSymbol(&p, {0, 0}, state);
    }
    m_symbol->setPixmap(mark);
    m_title->setText(title);
    const QString mood = state == MeasurementState::Failed ? QStringLiteral("failed") : QString();
    if (m_title->property("mood").toString() != mood) {
        m_title->setProperty("mood", mood);
        m_title->style()->unpolish(m_title);
        m_title->style()->polish(m_title);
    }
    m_detail->setText(detail);
    m_detail->setToolTip(detail);
}

void Overview::setData(const OverviewData &d)
{
    m_path->setData(d);
    m_traffic->setSamples(d.traffic, d.trafficProblem);
    const auto rate = [&d](const char *arrow, double TrafficSample::*which) {
        // "Right now" needs a reading from now.
        const bool current = !d.traffic.isEmpty() && d.trafficProblem.isEmpty();
        return QStringLiteral("%1 %2").arg(QString::fromUtf8(arrow), current ? NetFormat::bitRate(d.traffic.last().*which) : QStringLiteral("—"));
    };
    m_received->setText(rate("↓", &TrafficSample::rxBitsPerSecond));
    m_sent->setText(rate("↑", &TrafficSample::txBitsPerSecond));
    if (d.counters) {
        const InterfaceStats &s = *d.counters;
        const qint64 lost = s.rxErrors + s.txErrors + s.rxDropped + s.txDropped;
        m_counters->setText(QStringLiteral("Ubuntu, eth0, since it started: %1 received in %L2 packets, %3 sent in %L4 packets, %5")
                                .arg(NetFormat::bytes(s.rxBytes)).arg(s.rxPackets).arg(NetFormat::bytes(s.txBytes)).arg(s.txPackets)
                                .arg(lost == 0 ? QStringLiteral("no errors") : QStringLiteral("%L1 errors or dropped").arg(lost)));
    } else {
        m_counters->setText(QStringLiteral("Ubuntu, eth0: the counters were not read yet"));
    }
    m_activity->setEvents(d.events);
}

QString Overview::words(const QString &part) const
{
    if (part == QLatin1String("status"))
        return m_title->text() + QStringLiteral(". ") + m_detail->text();
    if (part == QLatin1String("traffic"))
        return m_received->text() + QStringLiteral(", ") + m_sent->text();
    if (part == QLatin1String("counters"))
        return m_counters->text();
    if (part == QLatin1String("path"))
        return m_path->words();
    if (part == QLatin1String("caption"))
        return m_path->caption();
    if (part == QLatin1String("flow"))
        return m_path->isFlowing() ? QStringLiteral("flowing") : QStringLiteral("none");
    if (part == QLatin1String("movement"))
        return m_path->movement();
    if (part == QLatin1String("activity"))
        return m_activity->words();
    return {};
}

bool Overview::isStacked() const { return m_split->orientation() == Qt::Vertical; }

void Overview::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    arrange();
}

void Overview::arrange()
{
    const bool stacked = width() < kStackBelowWidth;
    if (stacked != isStacked()) {
        m_split->setOrientation(stacked ? Qt::Vertical : Qt::Horizontal);
        m_side->setProperty("stacked", stacked);
        applyShare(m_split);
        m_side->style()->unpolish(m_side);
        m_side->style()->polish(m_side);
    }
    for (int i = 0; i < m_sideRows->count(); ++i)
        m_sideRows->widget(i)->layout()->setContentsMargins(stacked ? kMargin : 28, i ? 16 : 20, kMargin, i ? 20 : 14);
    m_side->setMinimumWidth(stacked ? 0 : 290);
    // Until it is dragged: short lines do not get better by being wide.
    m_side->setMaximumWidth(stacked || m_shares.contains(QStringLiteral("activityWidth")) ? QWIDGETSIZE_MAX : 450);
}
