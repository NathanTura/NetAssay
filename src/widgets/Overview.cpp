#include "widgets/Overview.h"

#include "ui/Motion.h"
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
#include <QVariantAnimation>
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

// ---- The connection -----------------------------------------------------------------------------------

// The centre of the page: internet, gateway and this PC, large, with the way
// between them. A line is solid and green only where an answer came back, and
// carries the time that answer took; otherwise it is dashed.
class PathView : public QWidget
{
public:
    explicit PathView(QWidget *parent)
        : QWidget(parent)
        , m_trip(new QVariantAnimation(this))
    {
        setMinimumSize(500, 190);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        m_trip->setStartValue(0.0);
        m_trip->setEndValue(1.0);
        m_trip->setDuration(1600);
        m_trip->setLoopCount(-1);
        connect(m_trip, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
        for (QLabel *&label : m_values) {
            label = new QLabel(this);
            label->setObjectName(QStringLiteral("pathAddress"));
            label->setTextFormat(Qt::PlainText);
            label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        }
    }
    // A dot goes there and back for as long as a real ping has no answer yet.
    void setPinging(bool on)
    {
        if (on && Motion::enabled())
            m_trip->start();
        else
            m_trip->stop();
        update();
    }
    void setData(const OverviewData &data)
    {
        const bool before = m_data.online || m_data.webOnly;
        m_data = data;
        if (!before && (data.online || data.webOnly)) {
            if (isVisible()) // the connection is there (again): the line is drawn once
                Motion::run(this, "line", Motion::kSlow, [this](double t) {
                    m_drawn = t;
                    update();
                }, {}, QEasingCurve::InOutCubic);
            else
                m_drawn = 1;
        }
        setAccessibleDescription(words());
        m_values[0]->setText(known(m_data.external)                                ? m_data.external.value.toString()
                             : m_data.external.state == MeasurementState::Unavailable ? m_data.external.error
                             : m_data.external.state == MeasurementState::Pending     ? QStringLiteral("Asking…")
                                                                                      : QStringLiteral("Unknown"));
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
        const bool noPing = known(m_data.reach) && !m_data.online;
        const bool reached = m_data.online || m_data.webOnly;
        const double icon = iconSize();
        const double y = top() + icon / 2;

        int i = 0;
        for (const auto &[file, name, meaning, lit] :
             {std::tuple{"network-large", "Internet", "Your public address", reached}, std::tuple{"gateway-large", "Gateway", "The way out of this PC", known(m_data.gateway)},
              std::tuple{"computer-large", "This PC", "Ubuntu, eth0", known(m_data.address)}}) {
            const double x = centre(i++);
            p.drawPixmap(QPointF(x - icon / 2, top()), Theme::iconPixmap(QString::fromLatin1(file), lit ? c.accent : c.muted, int(icon), devicePixelRatioF()));
            text(p, {x - slot() / 2, top() + icon + 8, slot(), 28}, QString::fromLatin1(name), Theme::uiFont(19, QFont::DemiBold), c.ink, Qt::AlignCenter);
            text(p, {x - slot() / 2, top() + icon + 62, slot(), 20}, QString::fromLatin1(meaning), Theme::uiFont(13), c.muted, Qt::AlignCenter);
        }

        // Without an answer only the way to the internet is marked: whether the
        // gateway works was not tested by itself.
        const bool broken = !reached && (noPing || m_data.reach.state == MeasurementState::Failed);
        for (int k = 0; k < 2; ++k) {
            const double from = centre(k) + icon / 2 + 22;
            const double to = centre(k + 1) - icon / 2 - 22;
            // Drawn from this PC outwards: first to the gateway, then to the internet.
            const double part = !reached ? 0 : k == 1 ? qMin(1.0, 2 * m_drawn) : qMax(0.0, 2 * m_drawn - 1);
            if (part < 1) {
                p.setPen(QPen(broken && k == 0 ? c.failed : c.rule, 3, Qt::DashLine, Qt::RoundCap));
                p.drawLine(QPointF(from, y), QPointF(to, y));
            }
            if (part > 0) {
                p.setPen(QPen(c.ok, 3, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(to - (to - from) * part, y), QPointF(to, y));
            }
            if (m_trip->state() == QAbstractAnimation::Running) {
                const double t = m_trip->currentValue().toDouble();
                const double way = t < 0.5 ? QEasingCurve(QEasingCurve::InOutSine).valueForProgress(2 * t) : 1 - QEasingCurve(QEasingCurve::InOutSine).valueForProgress(2 * t - 1);
                const double x = centre(2) + (centre(0) - centre(2)) * way;
                if (x >= from && x <= to) {
                    p.setPen(QPen(c.sheet, 2));
                    p.setBrush(c.accent);
                    p.drawEllipse(QPointF(x, y), 6, 6);
                }
            }
            if (k > 0)
                continue;
            QString above, below;
            if (m_data.online && known(m_data.latency)) {
                const double lost = m_data.loss.value.toDouble();
                above = QStringLiteral("%1 ms").arg(m_data.latency.value.toDouble(), 0, 'f', 0);
                below = QStringLiteral("%1 answers, %2").arg(m_data.target, lost > 0 ? QStringLiteral("%1% lost").arg(m_data.loss.value.toString()) : QStringLiteral("nothing lost"));
            } else if (m_data.webOnly) {
                above = QStringLiteral("Web works");
                below = QStringLiteral("%1 does not answer pings").arg(m_data.target);
            } else if (noPing) {
                above = QStringLiteral("No answer");
                below = QStringLiteral("from %1").arg(m_data.target);
            } else if (m_data.reach.state == MeasurementState::Pending) {
                above = QStringLiteral("Checking…");
            }
            const auto put = [&](const QString &s, double at, const QFont &font, const QColor &colour) {
                const double w = QFontMetricsF(font).horizontalAdvance(s) + 4;
                if (w <= to - from + 24) // no room in a narrow window: the status line says it too
                    text(p, {(from + to - w) / 2, at, w, 26}, s, font, colour, Qt::AlignCenter);
            };
            put(above, y - 34, Theme::uiFont(19, QFont::DemiBold), broken ? c.failed : c.ink);
            put(below, y + 8, Theme::uiFont(13), c.muted);
        }
    }

private:
    // Larger in a larger window, within reason.
    double iconSize() const { return qBound(64.0, height() * 0.34, 104.0); }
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

    OverviewData m_data;
    QLabel *m_values[3];
    QVariantAnimation *m_trip;
    double m_drawn = 1; // how much of the green line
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
    pathRow->setContentsMargins(kMargin, 18, kMargin, 26);
    m_path = new PathView(this);
    pathRow->addWidget(m_path);
    layout->addLayout(pathRow, 4); // the connection is what this page is about
    layout->addWidget(hairline(this));

    m_split = new QSplitter(Qt::Horizontal, this);
    m_split->setObjectName(QStringLiteral("contentSplitter"));
    m_split->setChildrenCollapsible(false);
    m_split->setHandleWidth(1);
    layout->addWidget(m_split, 6);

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

    // ---- Side surface: website check, recent activity ---------------------------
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
