#include "widgets/Overview.h"

#include "ui/Theme.h"
#include "widgets/StatusStamp.h"
#include "widgets/TableStyle.h"
#include "widgets/WebsiteCheck.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStyle>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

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

// "Online" with a coloured dot; the word says the same as the colour.
class StateDelegate : public RowDelegate
{
public:
    using RowDelegate::RowDelegate;
    bool hasSelectableText() const override { return false; }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        paintGround(painter, option, index);
        const Theme::Palette &c = Theme::colors();
        const auto state = HostStats::State(index.data(Qt::UserRole).toInt());
        const QColor colour = state == HostStats::State::Online ? c.ok : state == HostStats::State::Pending ? c.muted : c.failed;
        const QRectF box = QRectF(option.rect).adjusted(TableStyle::kPadding, 0, 0, -1);
        painter->setPen(Qt::NoPen);
        painter->setBrush(colour);
        painter->drawEllipse(QPointF(box.left() + 5, box.center().y()), 4.5, 4.5);
        text(*painter, box.adjusted(17, 0, 0, 0), index.data().toString(), Theme::uiFont(13), colour);
        painter->restore();
    }
};

} // namespace

// ---- Panel ------------------------------------------------------------------------------------

Panel::Panel(const QString &title, QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("panel"));
    setAccessibleName(title);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 12, 18, 16);
    layout->setSpacing(10);
    m_titleRow = new QHBoxLayout;
    m_titleRow->setSpacing(8);
    auto *label = new QLabel(title, this);
    label->setObjectName(QStringLiteral("panelTitle"));
    label->setMinimumHeight(26); // as tall as a link, so all titles stand on one line
    m_titleRow->addWidget(label);
    m_titleRow->addStretch(1);
    layout->addLayout(m_titleRow);
    m_body = new QVBoxLayout;
    m_body->setSpacing(0);
    layout->addLayout(m_body, 1);
}

QPushButton *Panel::addLink(const QString &text)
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

// ---- Speed test -----------------------------------------------------------------------------------

class SpeedView : public QWidget
{
public:
    explicit SpeedView(QWidget *parent)
        : QWidget(parent)
    {
        setMinimumSize(260, 104);
    }
    void setResult(const std::optional<SpeedTestResult> &result, const QString &error)
    {
        m_result = result;
        m_error = error;
        setAccessibleDescription(words());
        setToolTip(words());
        update();
    }
    QString words() const
    {
        if (!m_result)
            return m_error.isEmpty() ? QStringLiteral("Not tested") : m_error;
        const auto speed = [](const std::optional<SpeedTransfer> &t) { return t ? mbps(*t) + QStringLiteral(" Mbps") : QStringLiteral("not measured"); };
        return QStringLiteral("Download %1, upload %2").arg(speed(m_result->download), speed(m_result->upload));
    }

protected:
    static QString mbps(const SpeedTransfer &t) { return QString::number(t.mbps, 'f', t.mbps < 10 ? 2 : 1); }

    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!m_result) {
            Stamp::paintSymbol(&p, {7, 22}, m_error.isEmpty() ? MeasurementState::NotTested : MeasurementState::Failed);
            text(p, {22, 12, width() - 22.0, 20}, m_error.isEmpty() ? QStringLiteral("No speed test was run yet") : m_error, Theme::uiFont(13), c.ink2);
            text(p, {22, 32, width() - 22.0, 18}, QStringLiteral("A test uses internet data, so it only starts when you ask"), Theme::uiFont(12), c.muted);
            return;
        }
        // Both bars on one scale, so their lengths can be compared.
        double most = 0;
        for (const auto &t : {m_result->download, m_result->upload})
            most = qMax(most, t ? t->mbps : 0.0);
        double scale = 10;
        for (const double step : {10.0, 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0}) {
            scale = step;
            if (most <= step)
                break;
        }
        const double each = (width() - 22) / 2.0;
        int i = 0;
        for (const auto &[name, icon, t, colour] : {std::tuple{"Download", "arrow-down", m_result->download, c.accent},
                                                    std::tuple{"Upload", "arrow-up", m_result->upload, c.upload}}) {
            const double x = i++ * (each + 22);
            p.drawPixmap(QPointF(x, 8), Theme::iconPixmap(QString::fromLatin1(icon), colour, 28, devicePixelRatioF()));
            text(p, {x + 36, 0, each - 36, 18}, QString::fromLatin1(name), Theme::uiFont(12), c.ink2);
            text(p, {x + 36, 18, each - 36, 26}, t ? mbps(*t) + QStringLiteral(" Mbps") : QStringLiteral("Not measured"),
                 t ? Theme::uiFont(18, QFont::DemiBold) : Theme::uiFont(13), t ? c.ink : c.muted);
            const QRectF bar(x, 52, each, 7);
            p.setPen(Qt::NoPen);
            p.setBrush(c.neutralTint);
            p.drawRoundedRect(bar, 3.5, 3.5);
            if (t) {
                p.setBrush(colour);
                p.drawRoundedRect(QRectF(bar.left(), bar.top(), qMax(7.0, each * qMin(1.0, t->mbps / scale)), 7), 3.5, 3.5);
            }
        }
        // When and how, in one quiet line.
        QStringList how{m_result->time.toLocalTime().toString(QStringLiteral("dd/MM/yyyy HH:mm"))};
        if (m_result->latencyMs)
            how << QStringLiteral("latency %1 ms").arg(*m_result->latencyMs, 0, 'f', 0);
        text(p, {0, 72, double(width()), 18}, how.join(QStringLiteral(" · ")), Theme::uiFont(12), c.muted);
        if (!m_error.isEmpty())
            text(p, {0, 89, double(width()), 18}, QStringLiteral("A newer test failed: %1").arg(m_error), Theme::uiFont(12), c.failed);
    }

private:
    std::optional<SpeedTestResult> m_result;
    QString m_error;
};

// ---- Path to the internet ---------------------------------------------------------------------------

// Internet, gateway and Ubuntu on this PC. A line is solid and green only where
// an answer came back; the rest is dashed. The addresses can be selected.
class PathView : public QWidget
{
public:
    explicit PathView(QWidget *parent)
        : QWidget(parent)
    {
        setFixedHeight(84);
        setMinimumWidth(360);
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
        // On the internet this connection is known by its external address.
        m_values[0]->setText(known(m_data.external) ? m_data.external.value.toString()
                             : m_data.external.state == MeasurementState::Unavailable ? m_data.external.error
                             : m_data.external.state == MeasurementState::Pending ? QStringLiteral("Looking up your address…")
                                                                                  : QStringLiteral("Your address there is unknown"));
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
        const double y = 4 + kIcon / 2;
        const bool noPing = known(m_data.reach) && !m_data.online;
        const bool reached = m_data.online || m_data.webOnly;

        int i = 0;
        for (const auto &[icon, name, lit] : {std::tuple{"network", "Internet", reached}, std::tuple{"gateway", "Gateway", known(m_data.gateway)},
                                              std::tuple{"computer", "This PC", known(m_data.address)}}) {
            const double left = textLeft(i) - kIcon - 14;
            p.drawPixmap(QPointF(left, y - kIcon / 2), Theme::iconPixmap(QString::fromLatin1(icon), lit ? c.accent : c.muted, int(kIcon), devicePixelRatioF()));
            text(p, {textLeft(i), y - 20, kText, 20}, QString::fromLatin1(name), Theme::uiFont(14, QFont::DemiBold), c.ink);
            ++i;
        }

        // Green where an answer came through. Without one, only the way to the
        // internet is marked: whether the gateway works was not tested by itself.
        const bool broken = !reached && (noPing || m_data.reach.state == MeasurementState::Failed);
        for (int k = 0; k < 2; ++k) {
            const double from = textLeft(k) + qMax(kText, double(m_values[k]->width())) + 8; // an IPv6 address is long
            const double to = textLeft(k + 1) - kIcon - 26;
            if (to - from < 16)
                continue;
            p.setPen(QPen(reached ? c.ok : broken && k == 0 ? c.failed : c.rule, 2.5, reached ? Qt::SolidLine : Qt::DashLine, Qt::RoundCap));
            p.drawLine(QPointF(from, y), QPointF(to, y));
        }
        QString sentence;
        if (m_data.online && known(m_data.latency))
            sentence = QStringLiteral("%1 answers in %2 ms").arg(m_data.target, QString::number(m_data.latency.value.toDouble(), 'f', 0));
        else if (noPing)
            sentence = m_data.webOnly ? QStringLiteral("Web requests work, but %1 does not answer pings").arg(m_data.target)
                                      : QStringLiteral("%1 does not answer pings").arg(m_data.target);
        text(p, {0, y + kIcon / 2 + 16, double(width()), 18}, sentence, Theme::uiFont(13), broken ? c.failed : c.ink2);
    }

private:
    static constexpr double kIcon = 42;
    static constexpr double kText = 150;

    double textLeft(int i) const
    {
        const double first = kIcon + 14;
        return first + (width() - first - kText) * i / 2.0;
    }
    void place()
    {
        for (int i = 0; i < 3; ++i)
            m_values[i]->setGeometry(int(textLeft(i)), int(4 + kIcon / 2 + 1), m_values[i]->sizeHint().width() + 2, 20);
    }

    OverviewData m_data;
    QLabel *m_values[3];
};

// ---- Overview -----------------------------------------------------------------------------------------

Overview::Overview(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(16);

    auto *top = new QHBoxLayout;
    top->setSpacing(12);
    m_symbol = new QLabel(this);
    m_symbol->setFixedSize(30, 30);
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

    m_pathPanel = new Panel(QStringLiteral("Connection"), this);
    connect(m_pathPanel->addLink(QStringLiteral("Network details")), &QPushButton::clicked, this, [this] { emit pageRequested(QStringLiteral("network")); });
    m_path = new PathView(this);
    m_pathPanel->body()->addWidget(m_path);

    m_checkPanel = new Panel(QStringLiteral("Check a website"), this);
    connect(m_checkPanel->addLink(QStringLiteral("More tests")), &QPushButton::clicked, this, [this] { emit pageRequested(QStringLiteral("diagnostics")); });
    m_check = new WebsiteCheck(this);
    m_checkPanel->body()->addWidget(m_check);

    m_hostPanel = new Panel(QStringLiteral("Watched hosts"), this);
    connect(m_hostPanel->addLink(QStringLiteral("View all")), &QPushButton::clicked, this, [this] { emit pageRequested(QStringLiteral("monitor")); });
    m_hosts = new QTableWidget(0, 3, this);
    m_hosts->horizontalHeader()->hide(); // a name, a state and a time explain themselves
    m_hosts->setAccessibleName(QStringLiteral("Watched hosts"));
    m_hosts->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_hosts->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_hosts->setSelectionMode(QAbstractItemView::SingleSelection);
    TableStyle::apply(m_hosts, 32);
    m_hosts->setItemDelegateForColumn(1, new StateDelegate(m_hosts));
    m_hosts->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_hosts->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_hosts->setColumnWidth(1, 110);
    m_hosts->setColumnWidth(2, 90);
    connect(m_hosts, &QTableWidget::doubleClicked, this, [this] { emit pageRequested(QStringLiteral("monitor")); });
    m_hostPanel->body()->addWidget(m_hosts);
    m_hostPanel->body()->addStretch(1);
    m_noHosts = new QWidget(this);
    auto *empty = new QVBoxLayout(m_noHosts);
    empty->setContentsMargins(0, 0, 0, 0);
    empty->setSpacing(10);
    auto *nothing = new QLabel(QStringLiteral("Add a website or device to see here whether it is online."), m_noHosts);
    nothing->setObjectName(QStringLiteral("sectionNote"));
    nothing->setWordWrap(true);
    auto *add = new QPushButton(QStringLiteral("Add a host"), m_noHosts);
    add->setProperty("variant", QStringLiteral("secondary"));
    connect(add, &QPushButton::clicked, this, [this] { emit pageRequested(QStringLiteral("monitor")); });
    empty->addWidget(nothing);
    empty->addWidget(add, 0, Qt::AlignLeft);
    empty->addStretch(1);
    m_hostPanel->body()->addWidget(m_noHosts, 1);

    m_speedPanel = new Panel(QStringLiteral("Last speed test"), this);
    connect(m_speedPanel->addLink(QStringLiteral("Speed test")), &QPushButton::clicked, this, [this] { emit pageRequested(QStringLiteral("speedtest")); });
    m_speed = new SpeedView(this);
    m_speedPanel->body()->addWidget(m_speed);
    m_speedPanel->body()->addStretch(1);

    m_grid = new QGridLayout;
    m_grid->setSpacing(16);
    layout->addLayout(m_grid, 1);
    arrange(2);
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] { setStatus(m_state, m_title->text(), m_detail->text()); });
    setData({});
    setStatus(MeasurementState::NotTested, QStringLiteral("Not checked yet"), {});
}

void Overview::setStatus(MeasurementState state, const QString &title, const QString &detail)
{
    m_state = state;
    const qreal ratio = devicePixelRatioF();
    QPixmap mark(QSize(30, 30) * ratio);
    mark.setDevicePixelRatio(ratio);
    mark.fill(Qt::transparent);
    {
        QPainter p(&mark);
        p.translate(15, 15);
        p.scale(2.3, 2.3);
        Stamp::paintSymbol(&p, {0, 0}, state);
    }
    m_symbol->setPixmap(mark);
    m_title->setText(title);
    const QString mood = state == MeasurementState::Ok ? QStringLiteral("ok") : state == MeasurementState::Failed ? QStringLiteral("failed") : QString();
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
    showHosts(d.hosts);
    m_speed->setResult(d.speed, d.speedError);
    m_path->setData(d);
}

void Overview::showHosts(const QList<HostStats> &hosts)
{
    m_hosts->setVisible(!hosts.isEmpty());
    m_noHosts->setVisible(hosts.isEmpty());
    if (m_hosts->rowCount() != hosts.size())
        m_hosts->setRowCount(int(hosts.size()));
    m_hosts->setFixedHeight(qBound(1, int(hosts.size()), 4) * 32 + 2); // more than four scroll
    // Cells are changed in place, so a selection survives the next check.
    const auto put = [this](int row, int column, const QString &text) {
        QTableWidgetItem *item = m_hosts->item(row, column);
        if (!item) {
            item = new QTableWidgetItem;
            item->setFont(Theme::uiFont(13));
            m_hosts->setItem(row, column, item);
        }
        if (item->text() != text)
            item->setText(text);
        return item;
    };
    for (int row = 0; row < hosts.size(); ++row) {
        const HostStats &h = hosts.at(row);
        const bool up = h.state == HostStats::State::Online;
        put(row, 0, h.host);
        put(row, 1, HostStats::stateName(h.state))->setData(Qt::UserRole, int(h.state));
        put(row, 2, up && h.lastRttMs ? QStringLiteral("%1 ms").arg(*h.lastRttMs, 0, 'f', *h.lastRttMs < 1 ? 2 : 0) : QStringLiteral("—"));
    }
}

QString Overview::words(const QString &part) const
{
    if (part == QLatin1String("status"))
        return m_title->text() + QStringLiteral(". ") + m_detail->text();
    if (part == QLatin1String("speed"))
        return m_speed->words();
    if (part == QLatin1String("path"))
        return m_path->words();
    return {};
}

void Overview::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    arrange(width() < 760 ? 1 : 2);
}

void Overview::arrange(int columns)
{
    if (columns == m_columns)
        return;
    m_columns = columns;
    for (QWidget *w : {m_pathPanel, m_checkPanel, m_hostPanel, m_speedPanel})
        m_grid->removeWidget(w);
    m_grid->addWidget(m_pathPanel, 0, 0, 1, 2);
    m_grid->addWidget(m_checkPanel, 1, 0, 1, 2);
    if (columns == 2) {
        m_grid->addWidget(m_hostPanel, 2, 0);
        m_grid->addWidget(m_speedPanel, 2, 1);
    } else {
        m_grid->addWidget(m_hostPanel, 2, 0, 1, 2);
        m_grid->addWidget(m_speedPanel, 3, 0, 1, 2);
    }
    m_grid->setColumnStretch(0, 1);
    m_grid->setColumnStretch(1, 1);
    m_grid->setRowStretch(4, 1); // the height that is left stays empty
}
