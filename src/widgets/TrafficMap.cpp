#include "widgets/TrafficMap.h"

#include "ui/Motion.h"
#include "ui/Theme.h"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QButtonGroup>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSignalBlocker>
#include <QToolTip>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {

constexpr double kFlight = 0.9;     // seconds a dot is on its way, at every speed
constexpr double kArrival = 0.35;   // the ring around the address it reached
constexpr double kTail = kFlight + kArrival;
constexpr double kAppear = 0.25;    // an address grows in
constexpr double kFitLongest = 12;  // seconds, for "Fit"
constexpr double kFitPause = 0.6;   // the longest silence in "Fit", in seconds of playing
constexpr double kFitSlowest = 100; // times
constexpr double kLiveSpread = 0.4; // packets that came as one group keep their distance, up to this
constexpr int kWidestLabel = 148;
constexpr double kLabelLine = 16;
constexpr double kLabelGap = 8;     // between a circle and its text; the arrival ring fits in
constexpr double kPi = 3.14159265358979;

struct GroupText
{
    const char *name;
    const char *tip;
    QColor Theme::Palette::*colour;
};
const GroupText kGroups[TrafficMap::GroupCount] = {
    {"Web", "HTTP, TLS and QUIC", &Theme::Palette::accent},
    {"DNS", "Name lookups", &Theme::Palette::ok},
    {"TCP", "Opening, confirming and closing connections, and data that is not decoded further", &Theme::Palette::upload},
    {"UDP", "Data that is not decoded further", &Theme::Palette::stale},
    {"ICMP", "Ping and messages about the network", &Theme::Palette::failed},
    {"Other", "Everything else, such as ARP", &Theme::Palette::muted},
};

QColor groupColour(int group) { return Theme::colors().*kGroups[group].colour; }

QColor faded(QColor colour, double alpha)
{
    colour.setAlphaF(float(qBound(0.0, alpha, 1.0)));
    return colour;
}

double mix(double a, double b, double t) { return a + (b - a) * t; }

QString sizeText(qint64 bytes)
{
    if (bytes < 1000)
        return QStringLiteral("%1 bytes").arg(bytes);
    if (bytes < 1000000)
        return QStringLiteral("%1 KB").arg(double(bytes) / 1e3, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(double(bytes) / 1e6, 0, 'f', 1);
}

QString secondsText(double s)
{
    if (s < 1)
        return QStringLiteral("%1 ms").arg(s * 1000, 0, 'f', s < 0.01 ? 1 : 0);
    return QStringLiteral("%1 s").arg(s, 0, 'f', 1);
}

QString packetsText(int n) { return n == 1 ? QStringLiteral("1 packet") : QStringLiteral("%1 packets").arg(n); }

QString clockText(double epoch)
{
    return QDateTime::fromMSecsSinceEpoch(qint64(epoch * 1000)).toString(QStringLiteral("HH:mm:ss.zzz"));
}

void add(TrafficMap::Tally &t, int group, int bytes, double time)
{
    if (t.packets == 0)
        t.first = time;
    ++t.packets;
    t.bytes += bytes;
    ++t.groupPackets[size_t(group)];
    t.groupBytes[size_t(group)] += bytes;
    t.last = time;
}

int mainGroup(const TrafficMap::Tally &t)
{
    return int(std::max_element(t.groupBytes.cbegin(), t.groupBytes.cend()) - t.groupBytes.cbegin());
}

QString groupsText(const TrafficMap::Tally &t)
{
    QStringList parts;
    for (int g = 0; g < TrafficMap::GroupCount; ++g) {
        if (t.groupPackets[size_t(g)] > 0)
            parts << QStringLiteral("%1 %2").arg(QLatin1String(kGroups[g].name)).arg(t.groupPackets[size_t(g)]);
    }
    return parts.join(QStringLiteral(", "));
}

// A host name as it may stand in a label; nothing else that a packet may hold.
bool isHostName(const QString &text)
{
    static const QRegularExpression name(QStringLiteral("^(?=.*[A-Za-z])[A-Za-z0-9_](?:[A-Za-z0-9_.-]{0,251}[A-Za-z0-9_])?$"));
    return name.match(text).hasMatch();
}

// The addresses in TShark's line about the DNS answer to this question:
// "Standard query response 0xec7e A example.com CNAME x.example.net A 192.0.2.7 ..."
// Reading stops at the first record of another kind, because what follows may
// be the addresses of name servers.
QStringList answeredAddresses(const QString &info, const QString &question)
{
    if (!info.startsWith(QLatin1String("Standard query response 0x")))
        return {};
    const QStringList words = info.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.size() < 6 || (words.at(4) != QLatin1String("A") && words.at(4) != QLatin1String("AAAA")) || words.at(5) != question)
        return {};
    QStringList found;
    for (int i = 6; i + 1 < words.size(); i += 2) {
        if (words.at(i) == QLatin1String("A") || words.at(i) == QLatin1String("AAAA"))
            found << words.at(i + 1);
        else if (words.at(i) != QLatin1String("CNAME"))
            break;
    }
    return found;
}

} // namespace

// ---- Parts ------------------------------------------------------------------------

class TrafficMap::Stage : public QWidget
{
public:
    explicit Stage(TrafficMap *map)
        : QWidget(map)
        , m_map(map)
    {
        setMouseTracking(true);
        setMinimumSize(300, 170);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setAccessibleName(QStringLiteral("Map of the packets"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        m_map->paintStage(p);
    }
    void resizeEvent(QResizeEvent *) override { m_map->choosePlaces(false); }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int place = m_map->placeAt(event->position());
        setCursor(isAddress(place) ? Qt::PointingHandCursor : Qt::ArrowCursor);
        hover(place);
    }
    void leaveEvent(QEvent *) override { hover(-1); }
    void mousePressEvent(QMouseEvent *event) override { m_pressed = event->button() == Qt::LeftButton ? m_map->placeAt(event->position()) : -1; }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const int place = m_map->placeAt(event->position());
        if (event->button() == Qt::LeftButton && place == m_pressed && isAddress(place))
            emit m_map->addressChosen(m_map->m_addresses.at(m_map->m_places.at(place).addresses.first()));
    }
    bool event(QEvent *event) override
    {
        if (event->type() != QEvent::ToolTip)
            return QWidget::event(event);
        const auto *help = static_cast<QHelpEvent *>(event);
        const int place = m_map->placeAt(help->pos());
        const int edge = place < 0 ? m_map->edgeAt(help->pos()) : -1;
        const QString tip = place >= 0 ? m_map->placeTip(place) : edge >= 0 ? m_map->edgeTip(edge) : QString();
        if (tip.isEmpty())
            QToolTip::hideText();
        else // what comes from packets must never be read as HTML
            QToolTip::showText(help->globalPos(), Qt::convertFromPlainText(tip, Qt::WhiteSpaceNormal), this);
        return true;
    }

private:
    bool isAddress(int place) const { return place >= 0 && !m_map->m_places.at(place).others; }
    void hover(int place)
    {
        if (place == m_map->m_hover)
            return;
        m_map->m_hover = place;
        m_map->m_stillOld = true;
        update();
    }
    TrafficMap *m_map;
    int m_pressed = -1;
};

// One protocol group of the legend, with its count. Pressed: the others are dimmed.
class TrafficMap::Chip : public QAbstractButton
{
public:
    Chip(int group, QWidget *parent)
        : QAbstractButton(parent)
        , m_group(group)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setText(QString::fromLatin1(kGroups[group].name));
        setToolTip(QStringLiteral("%1.\nClick to dim the others, click again to show all").arg(QLatin1String(kGroups[group].tip)));
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
    void setCount(int count, int most)
    {
        if (count == m_count && most == m_most)
            return;
        const bool resize = most != m_most;
        m_count = count;
        m_most = most;
        setAccessibleName(QStringLiteral("%1: %2").arg(text(), packetsText(count)));
        if (resize)
            updateGeometry();
        update();
    }
    void setDimmed(bool dimmed)
    {
        m_dimmed = dimmed;
        update();
    }
    QSize sizeHint() const override
    {
        const QFontMetrics name(Theme::uiFont(12)), figure(Theme::uiFont(12, QFont::DemiBold));
        const QString widest(QString::number(m_most).size(), QLatin1Char('0'));
        return {kText + name.horizontalAdvance(text()) + 5 + figure.horizontalAdvance(widest) + 9, 26};
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (isChecked() || underMouse() || hasFocus()) {
            p.setPen(hasFocus() ? QPen(c.accent, 1) : QPen(Qt::NoPen));
            p.setBrush(isChecked() ? c.selection : underMouse() ? c.hover : QColor(Qt::transparent));
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(m_dimmed ? faded(groupColour(m_group), 0.4) : groupColour(m_group));
        p.drawEllipse(QRectF(8, height() / 2.0 - 4, 8, 8));
        const QFont name = Theme::uiFont(12);
        p.setFont(name);
        p.setPen(m_dimmed ? c.muted : c.ink2);
        p.drawText(QRect(kText, 0, width(), height()), Qt::AlignLeft | Qt::AlignVCenter, text());
        p.setFont(Theme::uiFont(12, QFont::DemiBold));
        p.setPen(m_dimmed ? c.muted : c.ink);
        p.drawText(QRect(kText + QFontMetrics(name).horizontalAdvance(text()) + 5, 0, width(), height()), Qt::AlignLeft | Qt::AlignVCenter,
                   QString::number(m_count));
    }
    void enterEvent(QEnterEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }

private:
    static constexpr int kText = 22; // where the name starts
    int m_group;
    int m_count = 0, m_most = 0;
    bool m_dimmed = false;
};

// The time of the capture from left to right, with the packets in it as bars.
class TrafficMap::Scrubber : public QAbstractSlider
{
public:
    explicit Scrubber(QWidget *parent)
        : QAbstractSlider(parent)
    {
        setOrientation(Qt::Horizontal);
        setRange(0, kSteps);
        setSingleStep(kSteps / 100);
        setPageStep(kSteps / 10);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(90, 36);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName(QStringLiteral("Moment of the capture"));
        setToolTip(QStringLiteral("Drag to any moment of the capture.\nThe bars show when its packets came"));
    }
    void setTimes(const QList<double> &shares)
    {
        m_bars.fill(0);
        for (const double s : shares)
            ++m_bars[size_t(qBound(0, int(s * kBars), kBars - 1))];
        update();
    }
    void setShare(double share) // without telling anyone
    {
        const QSignalBlocker quiet(this);
        m_share = share;
        setValue(int(std::lround(share * kSteps)));
        update();
    }
    static constexpr int kSteps = 10000;

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const double base = height() - 8.5, room = width() - 2 * kEdge, step = room / kBars;
        const double head = kEdge + room * m_share;
        const int most = qMax(1, *std::max_element(m_bars.cbegin(), m_bars.cend()));
        for (int i = 0; i < kBars; ++i) {
            if (m_bars[size_t(i)] == 0)
                continue;
            const double x = kEdge + i * step;
            const double h = qMax(2.0, (base - 5) * std::sqrt(double(m_bars[size_t(i)]) / most)); // the root keeps single packets visible
            p.fillRect(QRectF(x, base - 2 - h, qMax(1.5, step - 1.2), h), x <= head ? faded(c.accent, 0.55) : c.rule);
        }
        p.setPen(QPen(c.rule, 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(kEdge, base), QPointF(kEdge + room, base));
        p.setPen(QPen(c.accent, 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(kEdge, base), QPointF(head, base));
        if (!isEnabled())
            return;
        p.setPen(hasFocus() ? QPen(c.ink, 1.5) : QPen(c.sheet, 1.5));
        p.setBrush(c.accent);
        p.drawEllipse(QPointF(head, base), 6, 6);
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        setSliderDown(true);
        go(event->position().x());
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (isSliderDown())
            go(event->position().x());
    }
    void mouseReleaseEvent(QMouseEvent *) override { setSliderDown(false); }

private:
    void go(double x) { setValue(int(std::lround(qBound(0.0, (x - kEdge) / qMax(1.0, width() - 2 * kEdge), 1.0) * kSteps))); }

    static constexpr int kBars = 120;
    static constexpr double kEdge = 7;
    std::array<int, kBars> m_bars{};
    double m_share = 1;
};

// The line under the time line. Not a label: its text changes with every frame,
// and a label would have the whole window arranged again each time.
class TrafficMap::Words : public QWidget
{
public:
    explicit Words(QWidget *parent)
        : QWidget(parent)
    {
        setFixedHeight(18);
    }
    void setTexts(const QString &left, const QString &right)
    {
        if (left == m_left && right == m_right)
            return;
        m_left = left;
        m_right = right;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QFont font = Theme::uiFont(12);
        const QFontMetrics metrics(font);
        p.setFont(font);
        p.setPen(Theme::colors().muted);
        p.drawText(rect(), Qt::AlignRight | Qt::AlignVCenter, m_right);
        const int room = width() - (m_right.isEmpty() ? 0 : metrics.horizontalAdvance(m_right) + 16);
        p.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, metrics.elidedText(m_left, Qt::ElideRight, room));
    }
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) // all of it, where the window is too narrow
            setToolTip(m_left);
        return QWidget::event(event);
    }

private:
    QString m_left, m_right;
};

// ---- Making it --------------------------------------------------------------------

TrafficMap::TrafficMap(QWidget *parent)
    : QWidget(parent)
{
    setAccessibleName(QStringLiteral("Traffic map"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(32, 0, 32, 14); // as the rest of the page
    layout->setSpacing(4);

    auto *legend = new QHBoxLayout;
    legend->setSpacing(2);
    for (int g = 0; g < GroupCount; ++g) {
        Chip *chip = new Chip(g, this);
        m_chips[size_t(g)] = chip;
        legend->addWidget(chip);
        connect(chip, &QAbstractButton::clicked, this, [this, g](bool on) { setFocusGroup(on ? g : -1); });
    }
    legend->addStretch(1);
    layout->addLayout(legend);

    m_stage = new Stage(this);
    layout->addWidget(m_stage, 1);

    const auto keepRoom = [](QWidget *w) { // nothing jumps when a live capture ends
        QSizePolicy policy = w->sizePolicy();
        policy.setRetainSizeWhenHidden(true);
        w->setSizePolicy(policy);
    };
    auto *controls = new QHBoxLayout;
    controls->setSpacing(10);
    m_playButton = new QPushButton(QStringLiteral("Play"), this);
    m_playButton->setFixedWidth(QFontMetrics(Theme::uiFont(13, QFont::DemiBold)).horizontalAdvance(QStringLiteral("Pause")) + 36);
    keepRoom(m_playButton);
    connect(m_playButton, &QPushButton::clicked, this, [this] {
        if (m_playing)
            pause();
        else
            play();
    });
    controls->addWidget(m_playButton);
    m_scrubber = new Scrubber(this);
    connect(m_scrubber, &QAbstractSlider::valueChanged, this,
            [this](int value) { setMoment(duration() * value / Scrubber::kSteps); });
    controls->addWidget(m_scrubber, 1);
    m_speeds = new QWidget(this);
    auto *speeds = new QHBoxLayout(m_speeds);
    speeds->setContentsMargins(0, 0, 0, 0);
    speeds->setSpacing(0);
    m_speedGroup = new QButtonGroup(this);
    const QList<QPair<QString, QString>> choices{
        {QStringLiteral("1x"), QStringLiteral("As fast as it really was")},
        {QStringLiteral("4x"), QStringLiteral("Four times as fast")},
        {QStringLiteral("16x"), QStringLiteral("Sixteen times as fast")},
        {QStringLiteral("Fit"), QStringLiteral("The whole capture in 12 seconds or less.\n"
                                               "Long pauses are shortened, and very short captures are slowed down")}};
    for (int i = 0; i < choices.size(); ++i) {
        auto *b = new QPushButton(choices.at(i).first, m_speeds);
        b->setProperty("variant", QStringLiteral("secondary"));
        b->setProperty("density", QStringLiteral("compact"));
        b->setProperty("segment", i == 0 ? QStringLiteral("first") : i == Fit ? QStringLiteral("last") : QStringLiteral("middle"));
        b->setToolTip(choices.at(i).second);
        b->setAccessibleName(QStringLiteral("Speed: %1").arg(choices.at(i).first));
        b->setCheckable(true);
        b->setChecked(i == m_speed);
        m_speedGroup->addButton(b, i);
        speeds->addWidget(b);
    }
    keepRoom(m_speeds);
    connect(m_speedGroup, &QButtonGroup::idClicked, this, [this](int id) { setSpeed(Speed(id)); });
    controls->addWidget(m_speeds);
    layout->addLayout(controls);

    m_words = new Words(this);
    layout->addWidget(m_words);

    m_frames.setTimerType(Qt::PreciseTimer);
    m_frames.setInterval(16);
    connect(&m_frames, &QTimer::timeout, this, &TrafficMap::tick);
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
        m_stillOld = true;
        for (QWidget *w : findChildren<QWidget *>())
            w->update();
    });
    setPackets({});
}

QWidget *TrafficMap::stage() const { return m_stage; }

TrafficMap::Group TrafficMap::groupOf(const QString &protocol)
{
    const auto starts = [&protocol](const char *text) { return protocol.startsWith(QLatin1String(text), Qt::CaseInsensitive); };
    if (starts("HTTP") || starts("TLS") || starts("SSL") || starts("QUIC") || starts("WebSocket"))
        return Web;
    if (protocol == QLatin1String("DNS") || protocol == QLatin1String("MDNS") || protocol == QLatin1String("LLMNR"))
        return Dns;
    if (protocol == QLatin1String("TCP"))
        return Tcp;
    if (protocol == QLatin1String("UDP"))
        return Udp;
    return starts("ICMP") ? Icmp : Other;
}

// ---- The packets ------------------------------------------------------------------

int TrafficMap::addressNumber(const QString &address)
{
    if (address.isEmpty())
        return -1;
    const auto known = m_numbers.constFind(address);
    if (known != m_numbers.constEnd())
        return *known;
    const int number = int(m_addresses.size());
    m_addresses << address;
    m_numbers.insert(address, number);
    m_all << Tally{};
    return number;
}

TrafficMap::Item TrafficMap::makeItem(const PacketSummary &packet)
{
    Item item{packet.timeEpoch, addressNumber(packet.source), addressNumber(packet.destination), groupOf(packet.protocol), packet.length, {}};
    // A name belongs to an address only if this packet says so itself.
    static const QString tls = QStringLiteral("TLS to "), http = QStringLiteral("HTTP "), answer = QStringLiteral("DNS answer: ");
    if (item.to >= 0 && packet.name.startsWith(tls)) {
        if (const QString host = packet.name.mid(tls.size()); isHostName(host))
            item.names << Name{item.to, host, true};
    } else if (item.to >= 0 && packet.name.startsWith(http)) { // "HTTP GET example.com:8080/index.html"
        static const QRegularExpression port(QStringLiteral(":\\d+$"));
        const QString host = packet.name.section(QLatin1Char(' '), 2).section(QLatin1Char('/'), 0, 0).remove(port);
        if (packet.name.contains(QLatin1Char('/')) && isHostName(host))
            item.names << Name{item.to, host, true};
    } else if (packet.name.startsWith(answer)) {
        const QString host = packet.name.mid(answer.size());
        if (isHostName(host)) {
            for (const QString &address : answeredAddresses(packet.info, host))
                item.names << Name{addressNumber(address), host, false};
        }
    }
    if (item.from < 0 && item.to < 0)
        ++m_withoutAddress;
    for (const int address : {item.from, item.to == item.from ? -1 : item.to}) {
        if (address < 0)
            continue;
        add(m_all[address], item.group, item.bytes, item.time);
        m_mostBytes = qMax(m_mostBytes, m_all.at(address).bytes);
    }
    ++m_groupTotals[size_t(item.group)];
    return item;
}

void TrafficMap::beginLive()
{
    setPackets({});
    m_live = true;
    m_liveClock.start();
    updateControls();
}

void TrafficMap::setPackets(const QList<PacketSummary> &packets)
{
    m_frames.stop();
    m_live = false;
    m_playing = false;
    m_liveClock.invalidate();
    // Where the addresses stand now, so that they can glide to their new places.
    QHash<QString, QPointF> before;
    for (const Place &p : std::as_const(m_places))
        before.insert(p.others ? QString() : m_addresses.at(p.addresses.first()), p.at);
    m_items.clear();
    m_addresses.clear();
    m_numbers.clear();
    m_all.clear();
    m_places.clear();
    m_withoutAddress = 0;
    m_mostBytes = 1;
    m_groupTotals.fill(0);
    QList<PacketSummary> sorted = packets;
    std::stable_sort(sorted.begin(), sorted.end(), [](const PacketSummary &a, const PacketSummary &b) { return a.timeEpoch < b.timeEpoch; });
    m_items.reserve(sorted.size());
    for (const PacketSummary &p : std::as_const(sorted))
        m_items << makeItem(p);
    for (auto it = before.cbegin(); it != before.cend(); ++it) {
        const bool others = it.key().isEmpty();
        if (!others && !m_numbers.contains(it.key()))
            continue;
        Place old;
        old.others = others;
        old.addresses = {others ? -1 : m_numbers.value(it.key())};
        old.at = it.value();
        m_places << old;
    }
    schedule();
    m_position = endPosition(); // all of it, nothing in the air
    choosePlaces(true);
    updateControls();
}

void TrafficMap::addPackets(const QList<PacketSummary> &packets)
{
    if (!m_live || packets.isEmpty())
        return;
    const double now = livePosition(), first = packets.first().timeEpoch;
    for (const PacketSummary &p : packets) {
        m_items << makeItem(p);
        const double at = now + qBound(0.0, p.timeEpoch - first, kLiveSpread);
        m_playAt << (m_playAt.isEmpty() ? at : qMax(m_playAt.last(), at));
    }
    m_position = canMove() ? now : endPosition();
    choosePlaces(true);
    updateControls();
    startFrames();
}

double TrafficMap::duration() const { return m_items.isEmpty() ? 0 : qMax(0.0, m_items.last().time - m_items.first().time); }

double TrafficMap::playTime() const { return m_playAt.isEmpty() ? 0 : m_playAt.last() - m_playAt.first(); }

double TrafficMap::endPosition() const { return m_playAt.isEmpty() ? 0 : m_playAt.last() + kTail; }

void TrafficMap::schedule()
{
    m_playAt.clear();
    m_speedNote.clear();
    m_mergeSeconds = 0.04;
    if (m_items.isEmpty())
        return;
    m_playAt.reserve(m_items.size());
    double rate = m_speed == Four ? 0.25 : m_speed == Sixteen ? 1 / 16.0 : 1; // seconds of playing per second of the capture
    double longest = HUGE_VAL;
    const bool fit = m_speed == Fit && duration() > 0;
    if (fit) {
        // The rate that fills the time, when no silence lasts longer than kFitPause.
        const double wanted = qBound(3.0, double(m_items.size()) * 0.25, kFitLongest);
        const auto length = [this](double r) {
            double sum = 0;
            for (int i = 1; i < m_items.size(); ++i)
                sum += qMin((m_items.at(i).time - m_items.at(i - 1).time) * r, kFitPause);
            return sum;
        };
        double low = 1e-9, high = kFitSlowest;
        for (int i = 0; i < 60; ++i) {
            const double middle = std::sqrt(low * high);
            (length(middle) > wanted ? high : low) = middle;
        }
        rate = low;
        longest = kFitPause;
    }
    bool shortened = false;
    double at = 0;
    m_playAt << 0;
    for (int i = 1; i < m_items.size(); ++i) {
        const double gap = (m_items.at(i).time - m_items.at(i - 1).time) * rate;
        shortened |= gap > longest;
        at += qMin(gap, longest);
        m_playAt << at;
    }
    if (fit) {
        const double times = rate > 1 ? rate : 1 / rate;
        m_speedNote = QStringLiteral("Plays in %1: ").arg(secondsText(playTime()));
        m_speedNote += times < 1.05 ? QStringLiteral("as fast as it was")
                                    : QStringLiteral("%1 times %2").arg(times, 0, 'f', times < 10 ? 1 : 0)
                                          .arg(rate > 1 ? QStringLiteral("slower") : QStringLiteral("faster"));
        if (shortened)
            m_speedNote += QStringLiteral(", pauses over %1 shortened").arg(secondsText(kFitPause / rate));
    }
}

// Packets that leave within this time, on the same way and of the same group,
// fly as one. It grows until few enough are in the air at any moment.
void TrafficMap::findMerging()
{
    for (; m_mergeSeconds < kFlight; m_mergeSeconds *= 1.3) {
        QSet<quint64> seen;
        QList<double> starts;
        for (int i = 0; i < m_items.size(); ++i) {
            const Item &item = m_items.at(i);
            if (item.from < 0 || item.to < 0)
                continue;
            const quint64 key = (quint64(m_playAt.at(i) / m_mergeSeconds) << 35) | (quint64(m_placeOf.at(item.from)) << 19)
                                | (quint64(m_placeOf.at(item.to)) << 3) | quint64(item.group);
            if (seen.contains(key))
                continue;
            seen.insert(key);
            starts << m_playAt.at(i);
        }
        int most = 0;
        for (qsizetype i = 0, j = 0; i < starts.size(); ++i) {
            while (starts.at(i) - starts.at(j) >= kFlight)
                ++j;
            most = qMax(most, int(i - j) + 1);
        }
        if (most <= kMostDots)
            return;
    }
}

// ---- Places -----------------------------------------------------------------------

void TrafficMap::choosePlaces(bool glide)
{
    QHash<int, QPointF> before;
    for (const Place &p : std::as_const(m_places))
        before.insert(p.others ? -1 : p.addresses.first(), p.at);

    QList<int> order; // the addresses that sent or received something, the busiest first
    for (int i = 0; i < m_all.size(); ++i) {
        if (m_all.at(i).packets > 0)
            order << i;
    }
    std::stable_sort(order.begin(), order.end(), [this](int a, int b) {
        const Tally &x = m_all.at(a), &y = m_all.at(b);
        return x.packets != y.packets ? x.packets > y.packets : x.bytes > y.bytes;
    });
    const int room = m_stage->width() < 760 ? 9 : kMostNodes;
    QList<int> rest;
    if (order.size() > room) {
        rest = order.mid(room - 1);
        order.resize(room - 1);
    }
    // Around the centre in the order in which they turned up, so that they keep their neighbours.
    if (order.size() > 1)
        std::stable_sort(order.begin() + 1, order.end(), [this](int a, int b) { return m_all.at(a).first < m_all.at(b).first; });

    m_places.clear();
    m_placeOf = QList<int>(m_all.size(), -1);
    for (const int address : std::as_const(order)) {
        m_placeOf[address] = int(m_places.size());
        Place p;
        p.addresses = {address};
        m_places << p;
    }
    if (!rest.isEmpty()) {
        for (const int address : std::as_const(rest))
            m_placeOf[address] = int(m_places.size());
        Place p;
        p.addresses = rest;
        p.others = true;
        m_places << p;
    }

    m_edges.clear();
    m_edgeOf.clear();
    for (const Item &item : std::as_const(m_items)) {
        if (item.from < 0 || item.to < 0)
            continue;
        const int from = m_placeOf.at(item.from), to = m_placeOf.at(item.to);
        const int a = qMin(from, to), b = qMax(from, to);
        auto known = m_edgeOf.find(a * 64 + b);
        if (known == m_edgeOf.end()) {
            known = m_edgeOf.insert(a * 64 + b, int(m_edges.size()));
            m_edges << Edge{a, b, {}, 0};
        }
        m_edges[*known].allBytes += item.bytes;
    }
    noteAppearances();
    findMerging();
    arrange();

    bool moved = false;
    for (Place &p : m_places) {
        const auto old = before.constFind(p.others ? -1 : p.addresses.first());
        p.from = glide && old != before.constEnd() ? *old : p.to;
        p.at = p.from;
        moved |= QLineF(p.from, p.to).length() > 0.5;
    }
    Motion::cancel(this, "glide");
    if (moved && canMove()) {
        Motion::run(this, "glide", Motion::kSlow, [this](double t) {
            for (Place &p : m_places)
                p.at = p.from + (p.to - p.from) * t;
            m_stillOld = true;
            m_stage->update();
        });
    } else {
        for (Place &p : m_places)
            p.at = p.to;
    }
    recount();
    m_hover = m_stage->underMouse() ? placeAt(m_stage->mapFromGlobal(QCursor::pos())) : -1;
}

// The play time of the first packet of each place.
void TrafficMap::noteAppearances()
{
    for (Place &p : m_places)
        p.appeared = -1;
    for (int i = 0; i < m_items.size(); ++i) {
        for (const int address : {m_items.at(i).from, m_items.at(i).to}) {
            if (address >= 0 && m_places.at(m_placeOf.at(address)).appeared < 0)
                m_places[m_placeOf.at(address)].appeared = m_playAt.at(i);
        }
    }
}

// The centre in the middle, the others at equal distances on an ellipse.
void TrafficMap::arrange()
{
    const int n = int(m_places.size()) - 1;
    if (n < 0)
        return;
    const double w = m_stage->width(), h = m_stage->height();
    const QPointF middle(w / 2, h / 2);
    // Above and below there must be room for the largest circle and its two lines of text.
    QList<qint64> bytes(m_places.size(), 0);
    for (int a = 0; a < m_all.size(); ++a) {
        if (m_placeOf.at(a) > 0)
            bytes[m_placeOf.at(a)] += m_all.at(a).bytes;
    }
    const double largest = radiusFor(*std::max_element(bytes.cbegin(), bytes.cend()));
    const double rx = qMin(w / 2 - 78, h * 1.25), ry = qMax(30.0, h / 2 - largest - kLabelGap - 2 * kLabelLine);
    m_labelWidth = kWidestLabel;
    m_places[0].to = middle;
    if (n == 0)
        return;
    if (n == 1) { // two addresses stand side by side
        const double half = qMin(rx * 0.6, 240.0);
        m_places[0].to = middle - QPointF(half, 0);
        m_places[1].to = middle + QPointF(half, 0);
        return;
    }
    // In a low window there is no room above and below the centre. The ring is then
    // open there, and what flies has some way to go on both sides.
    const bool open = ry < radiusFor(m_mostBytes) + kLabelGap + kLabelLine + largest + 40;
    constexpr int kParts = 720;
    const auto at = [&](int part) { // clockwise, from the bottom or from the left
        const double angle = (open ? kPi / 2 : kPi) + 2 * kPi * part / kParts;
        return middle + QPointF(std::cos(angle) * rx, std::sin(angle) * ry);
    };
    QList<double> way{0};
    for (int i = 1; i <= kParts; ++i)
        way << way.last() + QLineF(at(i - 1), at(i)).length();
    double step = way.last() / n;
    QList<double> wanted;
    if (open) {
        const double half = way.last() / 2, gap = 84;
        for (int side = 0; side < 2; ++side) {
            const int k = side == 0 ? (n + 1) / 2 : n / 2;
            step = k > 2 ? (half - 2 * gap) / (k - 1) : (half - 2 * gap) / k;
            for (int i = 0; i < k; ++i)
                wanted << side * half + gap + step * (k > 2 ? i : i + 0.5);
        }
        step = n > 4 ? (half - 2 * gap) / ((n + 1) / 2 - 1) : step;
    } else {
        for (int i = 0; i < n; ++i)
            wanted << step * i;
    }
    int part = 0;
    for (int i = 0; i < n; ++i) {
        while (part < kParts && way.at(part) < wanted.at(i))
            ++part;
        m_places[i + 1].to = at(part);
    }
    m_labelWidth = qBound(106, int(step) - 8, kWidestLabel); // an IPv4 address always fits
}

// ---- This moment ------------------------------------------------------------------

void TrafficMap::count(int index)
{
    const Item &item = m_items.at(index);
    add(m_total, item.group, item.bytes, item.time);
    const int from = item.from < 0 ? -1 : m_placeOf.at(item.from), to = item.to < 0 ? -1 : m_placeOf.at(item.to);
    if (from >= 0)
        add(m_places[from].now, item.group, item.bytes, item.time);
    if (to >= 0 && to != from)
        add(m_places[to].now, item.group, item.bytes, item.time);
    if (from >= 0 && to >= 0)
        add(m_edges[m_edgeOf.value(qMin(from, to) * 64 + qMax(from, to))].now, item.group, item.bytes, item.time);
    for (const Name &name : item.names) {
        QStringList &list = (name.asked ? m_askedNames : m_answeredNames)[name.address];
        if (!list.contains(name.text, Qt::CaseInsensitive))
            list << name.text;
    }
}

void TrafficMap::recount()
{
    m_total = {};
    for (Place &p : m_places)
        p.now = {};
    for (Edge &e : m_edges)
        e.now = {};
    m_askedNames.clear();
    m_answeredNames.clear();
    m_counted = 0;
    m_stillOld = true;
    advance(m_position);
}

void TrafficMap::advance(double position)
{
    for (const Place &p : std::as_const(m_places)) // still growing in
        m_stillOld |= m_position < p.appeared + kAppear && position >= p.appeared;
    m_position = position;
    const int until = int(std::upper_bound(m_playAt.cbegin(), m_playAt.cend(), position) - m_playAt.cbegin());
    if (until < m_counted) {
        recount(); // back in time
        return;
    }
    m_stillOld |= until > m_counted;
    while (m_counted < until)
        count(m_counted++);
    updateTexts();
    m_stage->update();
}

double TrafficMap::moment() const
{
    if (m_counted == 0)
        return 0;
    const double start = m_items.first().time, last = m_items.at(m_counted - 1).time;
    if (m_counted == m_items.size() || m_live)
        return last - start;
    const double from = m_playAt.at(m_counted - 1), to = m_playAt.at(m_counted);
    return mix(last, m_items.at(m_counted).time, (m_position - from) / (to - from)) - start;
}

void TrafficMap::setMoment(double seconds)
{
    if (m_items.isEmpty() || m_live)
        return;
    if (seconds >= duration()) {
        advance(endPosition());
        return;
    }
    const double time = m_items.first().time + qMax(0.0, seconds);
    const auto next = std::upper_bound(m_items.cbegin(), m_items.cend(), time, [](double t, const Item &i) { return t < i.time; }) - m_items.cbegin();
    const double before = m_items.at(next - 1).time, from = m_playAt.at(next - 1), to = m_playAt.at(next);
    // Never as far as the next packet: it has not left yet.
    advance(qMin(mix(from, to, (time - before) / (m_items.at(next).time - before)), std::nextafter(to, from)));
}

void TrafficMap::play()
{
    if (duration() <= 0 || m_live || !Motion::enabled())
        return;
    if (m_position >= endPosition())
        advance(0);
    m_playing = true;
    updateControls();
    startFrames();
}

void TrafficMap::pause()
{
    m_playing = false;
    if (!m_live)
        m_frames.stop();
    updateControls();
}

void TrafficMap::setSpeed(Speed speed)
{
    if (QAbstractButton *b = m_speedGroup->button(speed))
        b->setChecked(true);
    if (speed == m_speed)
        return;
    m_speed = speed;
    if (m_live || m_items.isEmpty())
        return;
    const bool atEnd = m_position >= endPosition();
    const double now = moment();
    schedule();
    noteAppearances();
    findMerging();
    setMoment(atEnd ? duration() : now);
}

void TrafficMap::setFocusGroup(int group)
{
    m_focus = group;
    for (int g = 0; g < GroupCount; ++g) {
        m_chips[size_t(g)]->setChecked(g == group);
        m_chips[size_t(g)]->setDimmed(group >= 0 && g != group);
    }
    m_stillOld = true;
    m_stage->update();
}

QList<TrafficMap::Node> TrafficMap::nodes() const
{
    QList<Node> list;
    for (int i = 0; i < m_places.size(); ++i) {
        const Place &p = m_places.at(i);
        if (p.now.packets == 0)
            continue;
        Node n;
        for (const int a : p.addresses)
            n.addresses << m_addresses.at(a);
        n.others = p.others;
        n.centre = i == 0;
        n.name = p.others ? QString() : nameOf(p.addresses.first());
        n.tally = p.now;
        n.position = p.at;
        n.radius = radiusOf(i);
        list << n;
    }
    return list;
}

QList<TrafficMap::Flight> TrafficMap::flights() const
{
    QList<Flight> list;
    if (!Motion::enabled() || m_position >= endPosition())
        return list;
    // From a little earlier: what flies together must also leave the list together.
    const auto first = std::lower_bound(m_playAt.cbegin(), m_playAt.cend(), m_position - kTail - m_mergeSeconds) - m_playAt.cbegin();
    QHash<quint64, int> known;
    for (int i = int(first); i < m_counted; ++i) {
        const Item &item = m_items.at(i);
        if (item.from < 0 || item.to < 0)
            continue;
        const int from = m_placeOf.at(item.from), to = m_placeOf.at(item.to);
        const int edge = m_edgeOf.value(qMin(from, to) * 64 + qMax(from, to));
        const quint64 key = (quint64(m_playAt.at(i) / m_mergeSeconds) << 16) | quint64(edge << 4) | quint64(item.group << 1) | quint64(from <= to);
        if (const auto it = known.constFind(key); it != known.constEnd()) {
            list[*it].packets += 1;
            list[*it].bytes += item.bytes;
            continue;
        }
        known.insert(key, int(list.size()));
        list << Flight{edge, from <= to, item.group, m_position - m_playAt.at(i), 1, item.bytes};
    }
    list.removeIf([](const Flight &f) { return f.age >= kTail; });
    return list;
}

int TrafficMap::flying() const
{
    int n = 0;
    for (const Flight &f : flights())
        n += f.age < kFlight ? f.packets : 0;
    return n;
}

int TrafficMap::flyingDots() const
{
    int n = 0;
    for (const Flight &f : flights())
        n += f.age < kFlight;
    return n;
}

// ---- Moving -----------------------------------------------------------------------

bool TrafficMap::canMove() const { return isVisible() && Motion::enabled() && !window()->isMinimized(); }

bool TrafficMap::wantsFrames() const { return m_live ? m_position < endPosition() : m_playing; }

void TrafficMap::startFrames()
{
    if (m_frames.isActive() || !canMove() || !wantsFrames())
        return;
    m_frameClock.start();
    m_frames.start();
}

void TrafficMap::tick()
{
    if (!canMove()) {
        m_frames.stop();
        if (!Motion::enabled()) { // switched off in the meantime
            m_playing = false;
            advance(endPosition());
            updateControls();
        }
        return;
    }
    const double passed = qMin(0.1, double(m_frameClock.restart()) / 1000);
    if (m_live)
        advance(qMin(livePosition(), endPosition()));
    else if (m_playing && !m_scrubber->isSliderDown())
        advance(qMin(m_position + passed, endPosition()));
    if (m_playing && m_position >= endPosition() && !m_scrubber->isSliderDown()) {
        m_playing = false;
        updateControls();
    }
    if (!wantsFrames())
        m_frames.stop();
}

void TrafficMap::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_window != window()) {
        if (m_window)
            m_window->removeEventFilter(this);
        m_window = window();
        m_window->installEventFilter(this);
    }
    if (m_live)
        advance(canMove() ? qMin(livePosition(), endPosition()) : endPosition());
    updateControls();
    startFrames();
}

void TrafficMap::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    m_frames.stop(); // playing goes on where it was when the map is shown again
    Motion::cancel(this, "glide");
    for (Place &p : m_places)
        p.at = p.to;
    m_stillOld = true;
}

bool TrafficMap::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_window && event->type() == QEvent::WindowStateChange) {
        if (canMove())
            startFrames();
        else
            m_frames.stop();
    }
    return QWidget::eventFilter(object, event);
}

// ---- Words ------------------------------------------------------------------------

void TrafficMap::updateControls()
{
    const bool some = duration() > 0;
    m_playButton->setText(m_playing ? QStringLiteral("Pause") : QStringLiteral("Play"));
    m_playButton->setAccessibleName(m_playing ? QStringLiteral("Pause the replay") : QStringLiteral("Play the capture"));
    m_playButton->setVisible(!m_live);
    m_playButton->setEnabled(some && Motion::enabled());
    m_playButton->setToolTip(Motion::enabled() ? QStringLiteral("Show the packets again in the order in which they were captured")
                                               : QStringLiteral("Animation effects are switched off. Drag the time line to look at any moment"));
    m_speeds->setVisible(!m_live);
    m_speeds->setEnabled(some && Motion::enabled());
    m_scrubber->setEnabled(some && !m_live);
    QList<double> shares;
    if (some) {
        shares.reserve(m_items.size());
        for (const Item &i : std::as_const(m_items))
            shares << qBound(0.0, (i.time - m_items.first().time) / duration(), 1.0);
    }
    m_scrubber->setTimes(shares);
    for (int g = 0; g < GroupCount; ++g)
        m_chips[size_t(g)]->setVisible(m_groupTotals[size_t(g)] > 0 || m_focus == g);
    updateTexts();
}

void TrafficMap::updateTexts()
{
    QStringList parts;
    if (m_live) {
        parts << QStringLiteral("Live") << packetsText(m_total.packets);
    } else {
        const int digits = duration() < 1 ? 3 : 1;
        parts << QStringLiteral("%1 of %2 s").arg(moment(), 0, 'f', digits).arg(duration(), 0, 'f', digits)
              << QStringLiteral("%1 of %2").arg(m_total.packets).arg(packetsText(int(m_items.size())));
    }
    parts << sizeText(m_total.bytes);
    if (m_withoutAddress > 0)
        parts << QStringLiteral("%1 without an address not drawn").arg(m_withoutAddress);
    m_words->setTexts(parts.join(QStringLiteral(" · ")), m_live || !Motion::enabled() ? QString() : m_speedNote);
    m_scrubber->setShare(m_live || duration() <= 0 ? 1 : qBound(0.0, moment() / duration(), 1.0));
    for (int g = 0; g < GroupCount; ++g)
        m_chips[size_t(g)]->setCount(m_total.groupPackets[size_t(g)], m_groupTotals[size_t(g)]);
}

// One name, or none: with several it would not be certain which one is meant.
QString TrafficMap::nameOf(int address) const
{
    const QStringList asked = m_askedNames.value(address);
    if (!asked.isEmpty())
        return asked.size() == 1 ? asked.first() : QString();
    const QStringList answered = m_answeredNames.value(address);
    return answered.size() == 1 ? answered.first() : QString();
}

QString TrafficMap::placeName(const Place &place) const
{
    if (!place.others)
        return m_addresses.at(place.addresses.first());
    int seen = 0;
    for (const int a : place.addresses)
        seen += m_all.at(a).first <= m_total.last;
    return seen == 1 ? QStringLiteral("1 other") : QStringLiteral("%1 others").arg(seen);
}

QString TrafficMap::placeTip(int index) const
{
    const Place &p = m_places.at(index);
    QStringList lines{placeName(p)};
    if (p.others) {
        QStringList some;
        for (const int a : p.addresses) {
            if (m_all.at(a).first <= m_total.last)
                some << m_addresses.at(a);
        }
        const int more = int(some.size()) - 6;
        lines << some.mid(0, 6).join(QStringLiteral(", ")) + (more > 0 ? QStringLiteral(" and %1 more").arg(more) : QString());
    } else {
        const int a = p.addresses.first();
        if (const QStringList names = m_askedNames.value(a); !names.isEmpty())
            lines << QStringLiteral("Asked for as %1").arg(names.mid(0, 4).join(QStringLiteral(", ")));
        if (const QStringList names = m_answeredNames.value(a); !names.isEmpty())
            lines << QStringLiteral("DNS answer for %1").arg(names.mid(0, 4).join(QStringLiteral(", ")));
    }
    lines << QStringLiteral("%1, %2").arg(packetsText(p.now.packets), sizeText(p.now.bytes)) << groupsText(p.now)
          << (p.now.packets == 1 ? QStringLiteral("At %1").arg(clockText(p.now.first))
                                 : QStringLiteral("From %1 to %2").arg(clockText(p.now.first), clockText(p.now.last)));
    if (!p.others)
        lines << QStringLiteral("Click to see its packets in the list");
    return lines.join(QLatin1Char('\n'));
}

QString TrafficMap::edgeTip(int index) const
{
    const Edge &e = m_edges.at(index);
    const QString a = placeName(m_places.at(e.a)), b = placeName(m_places.at(e.b));
    return QStringList{e.a == e.b ? QStringLiteral("%1 to itself").arg(a) : QStringLiteral("Between %1 and %2").arg(a, b),
                       QStringLiteral("%1, %2").arg(packetsText(e.now.packets), sizeText(e.now.bytes)), groupsText(e.now),
                       QStringLiteral("A dot leaves when its packet was captured. How long it flies is not measured")}
        .join(QLatin1Char('\n'));
}

// ---- Drawing ----------------------------------------------------------------------

double TrafficMap::radiusFor(qint64 bytes) const
{
    const double room = qBound(0.85, m_stage->height() / 380.0, 1.15);
    return (12 + 24 * std::sqrt(qMin(1.0, double(bytes) / double(m_mostBytes)))) * room;
}

double TrafficMap::radiusOf(int index) const
{
    const Place &p = m_places.at(index);
    const double full = radiusFor(p.now.bytes);
    const double grown = Motion::enabled() ? qBound(0.0, (m_position - p.appeared) / kAppear, 1.0) : 1;
    return full * (1 - std::pow(1 - grown, 3));
}

// side 0: the line itself. 1 and -1: the way of the packets, one lane for each direction.
QPainterPath TrafficMap::edgePath(const Edge &edge, int side) const
{
    const QPointF a = m_places.at(edge.a).at, b = m_places.at(edge.b).at;
    const double height = m_stage->height();
    QPainterPath path(a);
    if (edge.a == edge.b) { // to itself: a loop, towards the side with more room
        const bool alone = m_places.size() == 1;
        const double up = !alone && a.y() < height * 0.4 ? 1 : -1;
        const double size = alone ? height * 0.6 : qBound(80.0, height * 0.32, 130.0);
        path.cubicTo(a + QPointF(-size * 0.8, up * size), a + QPointF(size * 0.8, up * size), a);
        return path;
    }
    const QPointF way = b - a, middle = (a + b) / 2;
    const double length = qMax(1.0, std::hypot(way.x(), way.y()));
    const QPointF across(-way.y() / length, way.x() / length);
    double bend = length * 0.13;
    if (edge.a != 0) { // not through the centre
        const double outward = QPointF::dotProduct(middle - m_places.at(0).at, across);
        bend = (outward < 0 ? -1 : 1) * qMax(length * 0.22, 90 - std::abs(outward));
    }
    path.quadTo(middle + across * (bend + side * 9), b);
    return path;
}

int TrafficMap::placeAt(const QPointF &point) const
{
    for (int i = 0; i < m_places.size(); ++i) {
        if (m_places.at(i).now.packets > 0 && QLineF(m_places.at(i).at, point).length() <= qMax(14.0, radiusOf(i) + 3))
            return i;
    }
    return -1;
}

int TrafficMap::edgeAt(const QPointF &point) const
{
    QPainterPathStroker stroker;
    stroker.setWidth(12);
    for (int i = 0; i < m_edges.size(); ++i) {
        if (m_edges.at(i).now.packets > 0 && stroker.createStroke(edgePath(m_edges.at(i), 0)).contains(point))
            return i;
    }
    return -1;
}

void TrafficMap::paintStage(QPainter &p) const
{
    const Theme::Palette &c = Theme::colors();
    if (m_places.isEmpty()) {
        p.setFont(Theme::uiFont(13));
        p.setPen(c.muted);
        p.drawText(m_stage->rect(), Qt::AlignCenter,
                   m_items.isEmpty() ? QStringLiteral("No packets to draw") : QStringLiteral("These packets carry no addresses"));
        return;
    }
    // Lines, circles and texts change only with a packet; in between, only the dots move.
    const double ratio = p.device()->devicePixelRatio();
    const QSize pixels(int(std::ceil(m_stage->width() * ratio)), int(std::ceil(m_stage->height() * ratio)));
    if (m_stillOld || m_still.size() != pixels || m_still.devicePixelRatio() != ratio) {
        m_still = QPixmap(pixels);
        m_still.setDevicePixelRatio(ratio);
        m_still.fill(c.sheet);
        QPainter still(&m_still);
        still.setRenderHint(QPainter::Antialiasing);
        paintEdges(still);
        for (int i = int(m_places.size()) - 1; i >= 0; --i)
            paintPlace(still, i);
        m_stillOld = false;
    }
    p.drawPixmap(0, 0, m_still);
    for (const Flight &f : flights())
        paintFlight(p, f, groupStrength(f.group) * edgeStrength(m_edges.at(f.edge)));
}

double TrafficMap::groupStrength(int group) const { return m_focus < 0 || m_focus == group ? 1.0 : 0.12; }

double TrafficMap::edgeStrength(const Edge &e) const { return m_hover < 0 || e.a == m_hover || e.b == m_hover ? 1.0 : 0.25; }

void TrafficMap::paintEdges(QPainter &p) const
{
    qint64 most = 1;
    for (const Edge &e : m_edges)
        most = qMax(most, e.allBytes);
    p.setBrush(Qt::NoBrush);
    for (const Edge &e : m_edges) {
        if (e.now.packets == 0)
            continue;
        const int group = m_focus >= 0 && e.now.groupPackets[size_t(m_focus)] > 0 ? m_focus : mainGroup(e.now);
        const double width = 1 + 4 * std::sqrt(double(e.now.bytes) / double(most));
        p.setPen(QPen(faded(groupColour(group), (Theme::isDark() ? 0.40 : 0.28) * groupStrength(group) * edgeStrength(e)), width, Qt::SolidLine, Qt::FlatCap));
        p.drawPath(edgePath(e, 0));
    }
}

// A round head and a short tail that shows where it comes from.
void TrafficMap::paintFlight(QPainter &p, const Flight &f, double alpha) const
{
    const Edge &e = m_edges.at(f.edge);
    const QColor colour = groupColour(f.group);
    const int target = f.forward ? e.b : e.a, source = f.forward ? e.a : e.b;
    if (f.age >= kFlight) { // it has arrived
        const double t = (f.age - kFlight) / kArrival;
        const double r = radiusOf(target) + 2 + 5 * (1 - (1 - t) * (1 - t));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(faded(colour, 0.7 * (1 - t) * alpha), 1.5));
        p.drawEllipse(m_places.at(target).at, r, r);
        return;
    }
    // Qt keeps every curve as a cubic one.
    const QPainterPath path = edgePath(e, f.forward ? 1 : -1);
    const QPointF a = path.elementAt(0), c1 = path.elementAt(1), c2 = path.elementAt(2), b = path.elementAt(3);
    const auto at = [&](double t) {
        t = f.forward ? t : 1 - t;
        const double s = 1 - t;
        return a * (s * s * s) + c1 * (3 * s * s * t) + c2 * (3 * s * t * t) + b * (t * t * t);
    };
    const double length = qMax(1.0, e.a == e.b ? path.length() : QLineF(a, b).length());
    const double size = qBound(2.6, 1.0 + std::log10(double(qMax<qint64>(40, f.bytes))), 7.0);
    const double begin = qMin(0.4, (radiusOf(source) + size) / length), end = 1 - qMin(0.4, (radiusOf(target) + size) / length);
    const double t = f.age / kFlight;
    const double head = mix(begin, end, mix(t, t * t * (3 - 2 * t), 0.6)); // leaves and arrives gently
    const double tail = qMin(0.3, (16 + size * 5) / length) * qMin(1.0, t * 5);
    // The tail follows the curve and runs to a point.
    constexpr int kPieces = 6;
    std::array<QPointF, kPieces + 1> way;
    for (int i = 0; i <= kPieces; ++i)
        way[size_t(i)] = at(qMax(begin, head - tail * (1 - double(i) / kPieces)));
    std::array<QPointF, 2 * kPieces + 1> shape;
    shape[0] = way[0];
    for (int i = 1; i <= kPieces; ++i) {
        const QPointF step = way[size_t(i)] - way[size_t(i - 1)];
        const QPointF side = QPointF(-step.y(), step.x()) * (size * 0.92 * i / kPieces / qMax(0.01, std::hypot(step.x(), step.y())));
        shape[size_t(i)] = way[size_t(i)] + side;
        shape[shape.size() - size_t(i)] = way[size_t(i)] - side;
    }
    p.setPen(Qt::NoPen);
    p.setBrush(faded(colour, 0.38 * alpha));
    p.drawPolygon(shape.data(), int(shape.size()));
    p.setBrush(faded(colour, alpha));
    p.drawEllipse(at(head), size, size);
}

void TrafficMap::paintPlace(QPainter &p, int index) const
{
    const Place &place = m_places.at(index);
    if (place.now.packets == 0)
        return;
    const Theme::Palette &c = Theme::colors();
    const double r = radiusOf(index);
    const bool dimmed = m_focus >= 0 && place.now.groupPackets[size_t(m_focus)] == 0;

    // The ring says which protocols its data was.
    p.setPen(Qt::NoPen);
    p.setBrush(c.sheet); // keeps the lines out
    p.drawEllipse(place.at, r + 2.5, r + 2.5);
    p.setBrush(index == m_hover ? c.selection : c.surface);
    p.drawEllipse(place.at, r, r);
    const double thick = index == 0 ? 5 : 3.5;
    const double middle = qMax(0.5, r - thick / 2);
    const QRectF ring(place.at.x() - middle, place.at.y() - middle, 2 * middle, 2 * middle);
    double from = 90;
    p.setBrush(Qt::NoBrush);
    for (int g = 0; g < GroupCount; ++g) {
        if (place.now.groupPackets[size_t(g)] == 0)
            continue;
        const double part = place.now.bytes > 0 ? double(place.now.groupBytes[size_t(g)]) / double(place.now.bytes) : 1;
        p.setPen(QPen(faded(groupColour(g), m_focus < 0 || m_focus == g ? 1 : 0.18), thick, Qt::SolidLine, Qt::FlatCap));
        p.drawArc(ring, int(std::lround(from * 16)), -int(std::lround(part * 360 * 16)));
        from -= part * 360;
    }

    const QString count = QString::number(m_focus < 0 ? place.now.packets : place.now.groupPackets[size_t(m_focus)]);
    const QFont figure = Theme::uiFont(index == 0 ? 14 : 11, QFont::DemiBold);
    if (QFontMetricsF(figure).horizontalAdvance(count) < 2 * (r - thick) + 1) {
        p.setFont(figure);
        p.setPen(dimmed ? c.muted : c.ink);
        p.drawText(QRectF(place.at.x() - r, place.at.y() - r, 2 * r, 2 * r), Qt::AlignCenter, count);
    }

    // The label is on the outer side, where no line runs.
    const QFont first = place.others ? Theme::uiFont(12) : Theme::monoFont(12), second = Theme::uiFont(12);
    const QString title = QFontMetrics(first).elidedText(placeName(place), Qt::ElideMiddle, m_labelWidth);
    const QString name = place.others ? QString() : QFontMetrics(second).elidedText(nameOf(place.addresses.first()), Qt::ElideMiddle, m_labelWidth);
    const double tall = name.isEmpty() ? kLabelLine : 2 * kLabelLine;
    const bool above = index > 0 && place.at.y() < m_stage->height() / 2.0 - 8;
    const double wide = qMax(QFontMetricsF(first).horizontalAdvance(title), QFontMetricsF(second).horizontalAdvance(name)) + 10;
    const double left = qBound(0.0, place.at.x() - wide / 2, qMax(0.0, m_stage->width() - wide));
    const QRectF box(left, above ? place.at.y() - r - kLabelGap - tall : place.at.y() + r + kLabelGap, wide, tall);
    p.setOpacity(qBound(0.0, Motion::enabled() ? (m_position - place.appeared) / kAppear : 1.0, 1.0) * (dimmed ? 0.5 : 1));
    if (index == 0) {
        p.setPen(Qt::NoPen);
        p.setBrush(faded(c.sheet, 0.85));
        p.drawRoundedRect(box, 4, 4);
    }
    p.setFont(first);
    p.setPen(index == 0 ? c.ink : c.ink2);
    p.drawText(QRectF(box.left(), box.top(), wide, kLabelLine), Qt::AlignCenter, title);
    if (!name.isEmpty()) {
        p.setFont(second);
        p.setPen(c.muted);
        p.drawText(QRectF(box.left(), box.top() + kLabelLine, wide, kLabelLine), Qt::AlignCenter, name);
    }
    p.setOpacity(1);
}
