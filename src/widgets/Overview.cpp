#include "widgets/Overview.h"

#include "ui/Theme.h"
#include "widgets/StatusStamp.h"
#include "widgets/TrafficGraph.h"
#include "widgets/WebsiteCheck.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSplitter>
#include <QStyle>
#include <QToolTip>
#include <QVBoxLayout>
#include <cmath>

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

QFrame *hairline(QWidget *parent)
{
    auto *line = new QFrame(parent);
    line->setObjectName(QStringLiteral("hairline"));
    line->setFixedHeight(1);
    return line;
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

// ---- Path to the internet -------------------------------------------------------------------------

// Internet, gateway and Ubuntu on this PC, in one line. The line between them is
// solid and green only where an answer came back; the rest is dashed.
class PathView : public QWidget
{
public:
    explicit PathView(QWidget *parent)
        : QWidget(parent)
    {
        setFixedHeight(48);
        setMinimumWidth(420);
        for (QLabel *&label : m_values) {
            label = new QLabel(this);
            label->setObjectName(QStringLiteral("sectionNote"));
            label->setTextFormat(Qt::PlainText);
            label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        }
    }
    void setData(const OverviewData &data)
    {
        m_data = data;
        setAccessibleDescription(words());
        setToolTip(words());
        // On the internet this connection is known by its external address.
        m_values[0]->setText(known(m_data.external)                                ? m_data.external.value.toString()
                             : m_data.external.state == MeasurementState::Unavailable ? m_data.external.error
                             : m_data.external.state == MeasurementState::Pending     ? QStringLiteral("Asking for your address…")
                                                                                      : QStringLiteral("Your address is unknown"));
        m_values[0]->setToolTip(known(m_data.external) ? QStringLiteral("Your address on the internet, as Cloudflare sees it") : m_data.external.error);
        m_values[1]->setText(valueOr(m_data.gateway));
        m_values[2]->setText(valueOr(m_data.address));
        place();
        update();
    }
    QString words() const
    {
        QString s = QStringLiteral("Internet %1").arg(known(m_data.reach) ? (m_data.online ? QStringLiteral("answers") : QStringLiteral("does not answer"))
                                                                          : valueOr(m_data.reach).toLower());
        if (m_data.online && known(m_data.latency))
            s += QStringLiteral(" in %1 ms").arg(m_data.latency.value.toString());
        return s + QStringLiteral(", your address there %1, gateway %2, this PC %3").arg(valueOr(m_data.external), valueOr(m_data.gateway), valueOr(m_data.address));
    }

protected:
    void resizeEvent(QResizeEvent *) override { place(); }

    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const double y = height() / 2.0;
        const bool noPing = known(m_data.reach) && !m_data.online;
        const bool reached = m_data.online || m_data.webOnly;

        int i = 0;
        for (const auto &[icon, name, lit] : {std::tuple{"network", "Internet", reached}, std::tuple{"gateway", "Gateway", known(m_data.gateway)},
                                              std::tuple{"computer", "This PC, eth0", known(m_data.address)}}) {
            p.drawPixmap(QPointF(textLeft(i) - kIcon - 12, y - kIcon / 2),
                         Theme::iconPixmap(QString::fromLatin1(icon), lit ? c.accent : c.muted, int(kIcon), devicePixelRatioF()));
            text(p, {textLeft(i), y - 21, kText, 20}, QString::fromLatin1(name), Theme::uiFont(14, QFont::DemiBold), c.ink);
            ++i;
        }

        // Without an answer only the way to the internet is marked: whether the
        // gateway works was not tested by itself.
        const bool broken = !reached && (noPing || m_data.reach.state == MeasurementState::Failed);
        for (int k = 0; k < 2; ++k) {
            const double from = textLeft(k) + qMax(kText, double(m_values[k]->width())) + 6; // an IPv6 address is long
            const double to = textLeft(k + 1) - kIcon - 24;
            if (to - from < 16)
                continue;
            p.setPen(QPen(reached ? c.ok : broken && k == 0 ? c.failed : c.rule, 2, reached ? Qt::SolidLine : Qt::DashLine, Qt::RoundCap));
            p.drawLine(QPointF(from, y), QPointF(to, y));
            if (k > 0)
                continue;
            const QString said = m_data.online && known(m_data.latency)
                                     ? QStringLiteral("%1 in %2 ms").arg(m_data.target, QString::number(m_data.latency.value.toDouble(), 'f', 0))
                                 : m_data.webOnly ? QStringLiteral("Web works, no pings")
                                 : noPing         ? QStringLiteral("No answer from %1").arg(m_data.target)
                                                  : QString();
            if (QFontMetricsF(Theme::uiFont(12)).horizontalAdvance(said) <= to - from + 8) // else it is in the description
                text(p, {from - 4, y - 22, to - from + 8, 18}, said, Theme::uiFont(12), broken ? c.failed : c.ink2, Qt::AlignCenter);
        }
    }

private:
    static constexpr double kIcon = 34;
    static constexpr double kText = 132;

    double textLeft(int i) const
    {
        const double first = kIcon + 8;
        return first + (width() - first - kText) * i / 2.0;
    }
    void place()
    {
        for (int i = 0; i < 3; ++i)
            m_values[i]->setGeometry(int(textLeft(i)), height() / 2, m_values[i]->sizeHint().width() + 2, 20);
    }

    OverviewData m_data;
    QLabel *m_values[3];
};

// ---- Traffic ----------------------------------------------------------------------------------------

// Received and sent over the last five minutes. Every corner of a line is the
// average between two real counter readings; where none were taken the line is
// interrupted. Nothing is smoothed or filled in.
class TrafficChart : public QWidget
{
public:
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

        const QDateTime now = m_samples.last().time;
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

// ---- Speed test ---------------------------------------------------------------------------------------

class SpeedView : public QWidget
{
public:
    explicit SpeedView(QWidget *parent)
        : QWidget(parent)
    {
        setMinimumWidth(240);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override { return {300, !m_result ? 42 : m_error.isEmpty() ? 66 : 84}; }
    void setResult(const std::optional<SpeedTestResult> &result, const QString &error)
    {
        m_result = result;
        m_error = error;
        setAccessibleDescription(words());
        setToolTip(words());
        updateGeometry();
        update();
    }
    QString words() const
    {
        if (!m_result)
            return m_error.isEmpty() ? QStringLiteral("Not tested") : m_error;
        const auto speed = [](const std::optional<SpeedTransfer> &t) { return t ? mbps(*t) : QStringLiteral("not measured"); };
        return QStringLiteral("Download %1, upload %2").arg(speed(m_result->download), speed(m_result->upload));
    }

protected:
    static QString mbps(const SpeedTransfer &t) { return QStringLiteral("%1 Mbps").arg(t.mbps, 0, 'f', t.mbps < 10 ? 2 : 1); }

    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!m_result) {
            Stamp::paintSymbol(&p, {7, 11}, m_error.isEmpty() ? MeasurementState::NotTested : MeasurementState::Failed);
            text(p, {22, 1, width() - 22.0, 20}, m_error.isEmpty() ? QStringLiteral("No speed test was run yet") : m_error, Theme::uiFont(13), c.ink2);
            text(p, {22, 21, width() - 22.0, 18}, QStringLiteral("It uses internet data, so it only starts when you ask"), Theme::uiFont(12), c.muted);
            return;
        }
        const double half = width() / 2.0;
        int i = 0;
        for (const auto &[name, t, colour] : {std::tuple{"Download", m_result->download, c.accent}, std::tuple{"Upload", m_result->upload, c.upload}}) {
            const double x = i++ * half;
            text(p, {x, 0, half - 10, 17}, QString::fromLatin1(name), Theme::uiFont(12), c.muted);
            text(p, {x, 17, half - 10, 25}, t ? mbps(*t) : QStringLiteral("Not measured"), t ? Theme::uiFont(17, QFont::DemiBold) : Theme::uiFont(13), t ? colour : c.muted);
        }
        QStringList how{m_result->time.toLocalTime().toString(QStringLiteral("d MMM yyyy, HH:mm"))};
        if (m_result->latencyMs)
            how << QStringLiteral("latency %1 ms").arg(*m_result->latencyMs, 0, 'f', 0);
        text(p, {0, 46, double(width()), 18}, how.join(QStringLiteral(" · ")), Theme::uiFont(12), c.muted);
        if (!m_error.isEmpty())
            text(p, {0, 64, double(width()), 18}, QStringLiteral("A newer test failed: %1").arg(m_error), Theme::uiFont(12), c.failed);
    }

private:
    std::optional<SpeedTestResult> m_result;
    QString m_error;
};

// ---- Recent activity -----------------------------------------------------------------------------------

// What happened in this session, newest first: as many lines as fit.
class ActivityList : public QWidget
{
public:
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
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) { // the whole sentence, when it was shortened
            const auto *help = static_cast<QHelpEvent *>(event);
            const int row = help->pos().y() / kRow;
            if (row >= 0 && row < m_events.size())
                QToolTip::showText(help->globalPos(), m_events.at(row).sentence, this);
            return true;
        }
        return QWidget::event(event);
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

    auto *pathRow = new QHBoxLayout;
    pathRow->setContentsMargins(kMargin, 38, kMargin, 26);
    m_path = new PathView(this);
    pathRow->addWidget(m_path);
    layout->addLayout(pathRow);
    layout->addWidget(hairline(this));

    m_split = new QSplitter(Qt::Horizontal, this);
    m_split->setObjectName(QStringLiteral("contentSplitter"));
    m_split->setChildrenCollapsible(false);
    m_split->setHandleWidth(1);
    layout->addWidget(m_split, 1);

    // ---- Main area: network activity ---------------------------------------------
    auto *main = new QWidget(m_split);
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

    // ---- Side surface: check, speed test, recent activity ---------------------------
    m_side = new QFrame(m_split);
    m_side->setObjectName(QStringLiteral("sideSurface"));
    auto *sl = new QVBoxLayout(m_side);
    sl->setContentsMargins(28, 20, kMargin, 20);
    sl->setSpacing(14);
    auto *check = new Section(QStringLiteral("Check a website"), m_side);
    m_check = new WebsiteCheck(m_side);
    check->body()->addWidget(m_check);
    sl->addWidget(check);
    sl->addWidget(hairline(m_side));
    auto *speed = new Section(QStringLiteral("Last speed test"), m_side);
    connect(speed->addLink(QStringLiteral("Speed test")), &QPushButton::clicked, this, [this] { emit pageRequested(QStringLiteral("speedtest")); });
    m_speed = new SpeedView(m_side);
    speed->body()->addWidget(m_speed);
    sl->addWidget(speed);
    sl->addWidget(hairline(m_side));
    auto *recent = new Section(QStringLiteral("Recent activity"), m_side);
    connect(recent->addLink(QStringLiteral("Diagnostics")), &QPushButton::clicked, this, [this] { emit pageRequested(QStringLiteral("diagnostics")); });
    m_activity = new ActivityList(m_side);
    recent->body()->addWidget(m_activity, 1);
    sl->addWidget(recent, 1);

    m_split->addWidget(main);
    m_split->addWidget(m_side);
    m_split->setStretchFactor(0, 5);
    m_split->setStretchFactor(1, 2);
    m_split->setSizes({640, 340});

    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] { setStatus(m_state, m_title->text(), m_detail->text()); });
    setData({});
    setStatus(MeasurementState::NotTested, QStringLiteral("Not checked yet"), {});
    arrange();
}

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
        return QStringLiteral("%1 %2").arg(QString::fromUtf8(arrow), d.traffic.isEmpty() ? QStringLiteral("—") : NetFormat::bitRate(d.traffic.last().*which));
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
    m_speed->setResult(d.speed, d.speedError);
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
    if (part == QLatin1String("speed"))
        return m_speed->words();
    if (part == QLatin1String("path"))
        return m_path->words();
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
        m_side->layout()->setContentsMargins(stacked ? kMargin : 28, 20, kMargin, 20);
        m_side->style()->unpolish(m_side);
        m_side->style()->polish(m_side);
    }
    // The side surface is for reading short lines: wider does not help it.
    m_side->setMinimumWidth(stacked ? 0 : 340);
    m_side->setMaximumWidth(stacked ? QWIDGETSIZE_MAX : 450);
}
