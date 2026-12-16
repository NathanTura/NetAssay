#include "pages/DashboardPage.h"

#include "app/PageRegistry.h"
#include "core/AppInfo.h"
#include "models/MeasurementRecordModel.h"
#include "pages/MethodPanel.h"
#include "services/EnvironmentService.h"
#include "services/MonitorService.h"
#include "services/NetworkService.h"
#include "services/DiagnosticsService.h"
#include "services/ConnectionsService.h"
#include "services/SpeedTestService.h"
#include "ui/Motion.h"
#include "ui/Theme.h"
#include "services/SessionRecord.h"
#include "widgets/Overview.h"
#include "widgets/PageHeader.h"
#include "widgets/StatusLegend.h"
#include "widgets/StatusStamp.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVariantAnimation>
#include <QTimer>
#include <QScrollArea>
#include <QSplitter>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QVBoxLayout>
#include <algorithm>

namespace {

// A test result as one sentence that needs no network knowledge.
OverviewData::Event plainResult(const ScriptResult &result)
{
    OverviewData::Event t;
    t.time = result.finishedAt;
    t.state = MeasurementState::Failed;
    const bool lookup = result.script.endsWith(QLatin1String("dns_lookup.sh"));
    const QString target = result.args.value(lookup ? 1 : 0);
    if (!result.ok()) {
        t.sentence = result.message.contains(QLatin1String("Name or service not known"))
                         ? QStringLiteral("%1 was not found").arg(target)
                         : QStringLiteral("%1: %2").arg(target, result.message);
        return t;
    }
    if (result.script.endsWith(QLatin1String("ping.sh"))) {
        if (const auto r = PingResult::fromEnvelope(result.envelope, nullptr)) {
            t.state = r->reachable ? MeasurementState::Ok : MeasurementState::Failed;
            if (!r->reachable)
                t.sentence = QStringLiteral("%1 did not answer pings").arg(target);
            else if (r->received < r->transmitted || !r->avgMs)
                t.sentence = QStringLiteral("%1 answered %2 of %3 times").arg(target).arg(r->received).arg(r->transmitted);
            else
                t.sentence = QStringLiteral("%1 answered in %2 ms").arg(target).arg(*r->avgMs, 0, 'f', *r->avgMs < 10 ? 1 : 0);
        }
    } else if (result.script.endsWith(QLatin1String("traceroute.sh"))) {
        if (const auto r = TraceResult::fromEnvelope(result.envelope, nullptr)) {
            t.state = r->reached ? MeasurementState::Ok : MeasurementState::Failed;
            t.sentence = r->reached ? QStringLiteral("%1 is %2 stops away").arg(target).arg(r->hops.size())
                                    : QStringLiteral("The way to %1 was not found to the end").arg(target);
        }
    } else if (result.script.endsWith(QLatin1String("port_check.sh"))) {
        if (const auto r = PortResult::fromEnvelope(result.envelope, nullptr)) {
            t.state = r->connectMs ? MeasurementState::Ok : MeasurementState::Failed;
            t.sentence = (r->connectMs                             ? QStringLiteral("%1 is open on port %2")
                          : r->result == QLatin1String("closed") ? QStringLiteral("%1 is closed on port %2")
                                                                 : QStringLiteral("%1 gave no answer on port %2"))
                             .arg(target, result.args.value(1));
        }
    } else if (result.script.endsWith(QLatin1String("web_check.sh"))) {
        if (const auto r = WebResult::fromEnvelope(result.envelope, nullptr)) {
            t.state = r->status > 0 && r->status < 400 ? MeasurementState::Ok : MeasurementState::Failed;
            t.sentence = (r->status == 0    ? QStringLiteral("%1 has no website that answers")
                          : r->status < 400 ? QStringLiteral("The website %1 opens")
                                            : QStringLiteral("%1 answers with an error page")).arg(target);
        }
    } else if (const auto r = DnsResult::fromEnvelope(result.envelope, nullptr)) {
        const bool reverse = r->mode == QLatin1String("reverse");
        const QStringList found = reverse ? r->names : r->addresses;
        t.state = found.isEmpty() ? MeasurementState::Failed : MeasurementState::Ok;
        if (r->nxdomain)
            t.sentence = QStringLiteral("%1 does not exist").arg(target);
        else if (found.isEmpty())
            t.sentence = QStringLiteral("Nothing was found for %1").arg(target);
        else
            t.sentence = (reverse ? QStringLiteral("%1 is %2") : QStringLiteral("%1 has the address %2")).arg(target, found.first());
    }
    if (t.sentence.isEmpty())
        t.sentence = QStringLiteral("%1: the result could not be read").arg(target);
    return t;
}

// The moments at which a watched host stopped answering or came back. A lost
// ping or two happens on any network: only three in a row count as an outage.
QList<OverviewData::Event> changesOf(const HostStats &host)
{
    constexpr int kOutage = 3;
    QList<OverviewData::Event> list;
    int missed = 0;
    for (int i = 0; i < host.history.size(); ++i) {
        const HostCheck &check = host.history.at(i);
        if (check.online) {
            if (missed >= kOutage && missed < i) // it had answered before
                list << OverviewData::Event{check.time, MeasurementState::Ok, QStringLiteral("%1 answers again").arg(host.host)};
            missed = 0;
        } else if (++missed == kOutage && i >= kOutage) {
            list << OverviewData::Event{host.history.at(i - kOutage + 1).time, MeasurementState::Failed, QStringLiteral("%1 stopped answering").arg(host.host)};
        }
    }
    return list.mid(qMax(0, int(list.size()) - 2)); // a shaky host must not crowd out everything else
}

} // namespace

DashboardPage::DashboardPage(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);

    const PageInfo &info = PageRegistry::pages().at(PageRegistry::indexOf(QStringLiteral("dashboard")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_header = new PageHeader(info.title, info.description, this);
    m_distroValue = m_header->addMeta(QStringLiteral("WSL distro"), QStringLiteral("Ubuntu (not checked yet)"),
                                      QStringLiteral("The WSL distribution the app uses, as reported by "
                                                     "backend/system/env_check.sh."));
    m_lastRunValue = m_header->addMeta(QStringLiteral("Last check"), QStringLiteral("Never"));
    auto *back = m_header->addAction(QStringLiteral("Back to overview"));
    back->setProperty("variant", QStringLiteral("secondary"));
    connect(back, &QPushButton::clicked, this, &DashboardPage::showOverview);
    m_details = m_header->addToggle(QStringLiteral("Details"), QStringLiteral("panel"),
                                    QStringLiteral("Show or hide the details of the selected measurement"));
    m_refresh = m_header->addAction(QStringLiteral("Refresh"),
                                    QStringLiteral("Measure again. Speed tests are not repeated: they use internet data"));
    connect(m_refresh, &QPushButton::clicked, this, &DashboardPage::refreshRequested);
    layout->addWidget(m_header);

    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("toolTabs"));
    layout->addWidget(m_tabs, 1);
    m_tabs->tabBar()->hide(); // the overview has a button to the record, the record one back

    // ---- First view: the overview ------------------------------------------
    auto *overviewScroll = new QScrollArea(m_tabs);
    overviewScroll->setWidgetResizable(true);
    overviewScroll->setFrameShape(QFrame::NoFrame);
    auto *overviewSheet = new QWidget;
    overviewSheet->setObjectName(QStringLiteral("pageScrollContents"));
    overviewScroll->setWidget(overviewSheet);
    auto *ol = new QVBoxLayout(overviewSheet);
    ol->setContentsMargins(0, 0, 0, 0); // the overview reaches the edges of the window
    ol->setSpacing(0);
    m_overview = new Overview(overviewSheet);
    ol->addWidget(m_overview, 1);
    m_tabs->addTab(overviewScroll, QStringLiteral("Overview"));

    // ---- Second view: the measurement record, with its inspector --------------
    m_split = new QSplitter(Qt::Horizontal, m_tabs);
    m_split->setObjectName(QStringLiteral("contentSplitter"));
    m_split->setChildrenCollapsible(false);
    m_split->setHandleWidth(1);
    m_tabs->addTab(m_split, QStringLiteral("Technical details"));

    // ---- Left: the measurement record (scrolls as a whole when short) -----
    auto *sheetScroll = new QScrollArea(m_split);
    m_sheetScroll = sheetScroll;
    m_sheetScroll->installEventFilter(this); // its width decides which columns are shown
    sheetScroll->setWidgetResizable(true);
    sheetScroll->setFrameShape(QFrame::NoFrame);
    sheetScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *sheet = new QWidget;
    sheet->setObjectName(QStringLiteral("pageScrollContents"));
    sheetScroll->setWidget(sheet);

    auto *sheetLayout = new QVBoxLayout(sheet);
    sheetLayout->setContentsMargins(32, 12, 32, 20);
    sheetLayout->setSpacing(0);

    m_model = new MeasurementRecordModel(dashboardQuantities(pingTarget()), this);
    m_table = new QTableView(sheet);
    m_table->setModel(m_model);
    m_table->setAccessibleName(QStringLiteral("Measurement record"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    TableStyle::apply(m_table, kRowHeight);
    m_table->setItemDelegateForColumn(MeasurementRecordModel::Status,
                                      new StampDelegate(MeasurementRecordModel::StateRole, m_table));
    m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    // Columns: Quantity is never truncated; Method takes the spare width and
    // shortens long commands (whole in the tooltip and the inspector); the rest
    // are sized for their longest real value.
    QHeaderView *h = m_table->horizontalHeader();
    h->setMinimumSectionSize(40);
    h->setStretchLastSection(false);
    h->setSectionResizeMode(QHeaderView::Fixed);
    h->setSectionResizeMode(MeasurementRecordModel::Quantity, QHeaderView::ResizeToContents);
    h->setSectionResizeMode(MeasurementRecordModel::Method, QHeaderView::Stretch);
    m_table->setColumnWidth(MeasurementRecordModel::Number, 42);
    m_table->setColumnWidth(MeasurementRecordModel::Value, 184);     // "255.255.255.255/32"
    m_table->setColumnWidth(MeasurementRecordModel::Unit, 64);
    m_table->setColumnWidth(MeasurementRecordModel::Collected, 92);  // "HH:mm:ss"
    // Status: as wide as the widest word (Unavailable) plus cell padding.
    int widestStamp = 0;
    for (MeasurementState st : {MeasurementState::NotTested, MeasurementState::Pending,
                                MeasurementState::Ok, MeasurementState::Failed,
                                MeasurementState::Unavailable, MeasurementState::Stale})
        widestStamp = qMax(widestStamp, Stamp::sizeFor(st, false).width());
    m_table->setColumnWidth(MeasurementRecordModel::Status, widestStamp + 2 * TableStyle::kPadding + 8);

    // The table is exactly as tall as its rows: no empty well underneath.
    m_table->setFixedHeight(TableStyle::fullHeight(m_table));
    sheetLayout->addWidget(m_table);

    // Status vocabulary directly under the table.
    sheetLayout->addSpacing(14);
    m_legend = new StatusLegend(sheet);
    sheetLayout->addWidget(m_legend);

    // Where the figures come from.
    sheetLayout->addSpacing(10);
    m_provenance = new QLabel(sheet);
    m_provenance->setObjectName(QStringLiteral("recordFoot"));
    m_provenance->setWordWrap(true);
    sheetLayout->addWidget(m_provenance);
    sheetLayout->addStretch(1);

    // ---- Right: method panel ---------------------------------------------
    m_method = new MethodPanel(m_split);

    m_split->addWidget(sheetScroll);
    m_split->addWidget(m_method);
    m_split->setStretchFactor(0, 1);
    m_split->setStretchFactor(1, 0);
    m_split->setSizes({900, kPanelWidth});

    connect(m_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex &current) {
                if (current.isValid())
                    updateInspector();
            });
    connect(m_table, &QTableView::doubleClicked, this, [this] { setInspectorOpen(true); });
    connect(m_model, &QAbstractItemModel::dataChanged, this, &DashboardPage::updateInspector);
    connect(m_model, &MeasurementRecordModel::summaryChanged, this, &DashboardPage::updateSummary);
    connect(m_model, &MeasurementRecordModel::summaryChanged, this, &DashboardPage::updateErrorSpans);
    connect(m_method, &MethodPanel::closeRequested, this, [this] { setInspectorOpen(false); });
    connect(m_details, &QPushButton::clicked, this, &DashboardPage::setInspectorOpen);
    connect(m_model, &MeasurementRecordModel::summaryChanged, this, &DashboardPage::updateProvenance);

    m_table->selectRow(0);
    updateInspector();
    updateSummary();
    updateProvenance();
    applyInspector(false);

    connect(m_overview, &Overview::pageRequested, this, &DashboardPage::pageRequested);
    connect(m_overview, &Overview::refreshRequested, this, &DashboardPage::refreshRequested);
    connect(m_overview, &Overview::detailsRequested, this, &DashboardPage::showRecord);
    // Several results often arrive together: draw once for all of them.
    m_overviewTimer = new QTimer(this);
    m_overviewTimer->setSingleShot(true);
    m_overviewTimer->setInterval(120);
    connect(m_overviewTimer, &QTimer::timeout, this, &DashboardPage::updateOverview);
    connect(m_model, &MeasurementRecordModel::summaryChanged, m_overviewTimer, qOverload<>(&QTimer::start));
    updateOverview();
    // The details belong to the record.
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        m_header->setVisible(index == 1);
        if (index == 1)
            QTimer::singleShot(0, this, [this] { applyInspector(false); });
    });
    m_header->hide();

    // Freshness: OK values older than their limit become STALE on screen.
    m_staleTimer = new QTimer(this);
    m_staleTimer->setInterval(kStaleCheckMs);
    connect(m_staleTimer, &QTimer::timeout, this,
            [this] { m_model->markStale(QDateTime::currentDateTimeUtc()); });
    m_staleTimer->start();
}

void DashboardPage::showOverview() { m_tabs->setCurrentIndex(0); }
void DashboardPage::showRecord() { m_tabs->setCurrentIndex(1); }

void DashboardPage::setRecord(const SessionRecord *record)
{
    m_record = record;
    connect(record, &SessionRecord::changed, m_overviewTimer, qOverload<>(&QTimer::start));
    updateOverview();
}

void DashboardPage::pingTargetChanged()
{
    m_model->setSpecs(dashboardQuantities(pingTarget()));
    for (const int row : {kReachRow, kLatencyRow, kLossRow})
        m_model->setMeasurement(row, {}); // the old figures belong to the old target
    updateInspector();
}

void DashboardPage::setRefreshing(bool on)
{
    Motion::setBusy(m_refresh, on);
    Motion::setBusy(m_overview->refreshButton(), on);
}

void DashboardPage::pingStarted()
{
    ++m_pings;
    m_pingStartedAt = QDateTime::currentDateTimeUtc();
    m_overview->setPinging(true);
}

void DashboardPage::pingEnded()
{
    m_pings = qMax(0, m_pings - 1);
    if (m_pings > 0)
        return;
    m_overview->setPinging(false);
    setRefreshing(false); // the ping is the last and slowest part of a refresh
}

bool DashboardPage::isOverviewVisible() const
{
    return isVisible() && m_tabs->currentIndex() == 0 && !window()->isMinimized();
}

void DashboardPage::setTraffic(const QList<TrafficSample> &samples)
{
    m_traffic = samples;
    m_trafficProblem.clear();
    m_overviewTimer->start();
}

void DashboardPage::updateOverview()
{
    OverviewData d;
    d.external = m_external;
    // It can change with the Wi-Fi, and is asked for only with Refresh.
    if (d.external.state == MeasurementState::Ok && d.external.collectedAt.isValid()
        && d.external.collectedAt.secsTo(QDateTime::currentDateTimeUtc()) > kExternalFreshSeconds)
        d.external.state = MeasurementState::Stale;
    d.address = m_model->measurement(kAddressRow);
    d.gateway = m_model->measurement(kGatewayRow);
    d.dns = m_model->measurement(kDnsRow);
    d.reach = m_model->measurement(kReachRow);
    d.latency = m_model->measurement(kLatencyRow);
    d.loss = m_model->measurement(kLossRow);
    d.online = d.reach.value.toString().startsWith(QLatin1String("Yes"));
    d.target = pingTarget();
    d.webOnly = !d.online && webAnsweredWith(d.reach);
    d.traffic = m_traffic;
    d.counters = m_counters;
    d.trafficProblem = m_trafficProblem;
    if (m_record) {
        for (const ScriptResult &result : m_record->tests()) {
            const bool own = result.script.endsWith(QLatin1String("ping.sh")) && result.args.value(0) == pingTarget();
            if (!own || !result.ok()) // the connection's own ping is drawn at the top
                d.events << plainResult(result);
        }
        for (const HostStats &host : m_record->monitoredHosts())
            d.events << changesOf(host);
        std::stable_sort(d.events.begin(), d.events.end(), [](const OverviewData::Event &a, const OverviewData::Event &b) { return a.time > b.time; });
        d.events = d.events.mid(0, 40);
    }
    m_overview->setData(d);
}

QString DashboardPage::provenanceText() const
{
    return m_provenance->text();
}

void DashboardPage::updateProvenance()
{
    m_provenance->setText(QStringLiteral("%1 of %2 quantities measured \u00b7 no value on this page is estimated")
                              .arg(m_model->measuredCount())
                              .arg(m_model->rowCount()));
}

void DashboardPage::updateSummary()
{
    const Measurement reach = m_model->measurement(kReachRow);
    const Measurement loss = m_model->measurement(kLossRow);
    const bool has = reach.state == MeasurementState::Ok || reach.state == MeasurementState::Stale;
    const bool online = has && reach.value.toString().startsWith(QLatin1String("Yes"));

    QString title;
    QStringList detail;
    MeasurementState symbol = reach.state;
    if (has) {
        const double lost = loss.value.toDouble();
        const bool web = !online && webAnsweredWith(reach);
        title = web        ? QStringLiteral("Online, but pings get no answer")
                : !online  ? QStringLiteral("No answer from the internet")
                : lost > 0 ? QStringLiteral("Online, but some answers got lost")
                           : QStringLiteral("Online");
        if (!online && !web && reach.state == MeasurementState::Ok)
            symbol = MeasurementState::Failed; // only the symbol: the row itself stays "OK", it was measured
        detail << QStringLiteral("Checked at %1%2").arg(reach.collectedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss")),
                                                 reach.state == MeasurementState::Stale ? QStringLiteral(", refresh for the current state") : QString());
        if (loss.value.isValid() && (lost > 0 || !online))
            detail << QStringLiteral("%1% lost").arg(loss.value.toString());
    } else if (reach.state == MeasurementState::Pending) {
        title = QStringLiteral("Checking the connection…");
        detail << QStringLiteral("Sending %1 pings to %2").arg(kPingCount).arg(pingTarget());
    } else if (reach.state == MeasurementState::Failed) {
        title = QStringLiteral("The connection could not be checked");
        detail << reach.error;
    } else {
        title = QStringLiteral("Not checked yet");
        detail << QStringLiteral("Press Refresh to measure");
    }
    int failed = 0;
    for (int row = 0; row < m_model->rowCount(); ++row)
        failed += m_model->measurement(row).state == MeasurementState::Failed && row != kReachRow;
    if (failed > 0)
        detail << (failed == 1 ? QStringLiteral("1 other measurement failed, see All values")
                               : QStringLiteral("%1 other measurements failed, see All values").arg(failed));
    m_overview->setStatus(symbol, title, detail.join(QStringLiteral(" · ")));
}

QString DashboardPage::summaryText() const { return m_overview->words(QStringLiteral("status")); }

// Some networks drop pings. A web request that worked within a minute of the
// ping shows that the internet is there all the same.
bool DashboardPage::webAnsweredWith(const Measurement &reach) const
{
    // It has to belong to this ping: one from before says nothing about now.
    const bool sameCheck = !m_resultPingAt.isValid() || m_webAnsweredAt >= m_resultPingAt.addSecs(-2);
    return m_webAnsweredAt.isValid() && reach.collectedAt.isValid() && sameCheck && qAbs(m_webAnsweredAt.secsTo(reach.collectedAt)) <= 60;
}

void DashboardPage::setExternalChecking()
{
    if (m_external.state != MeasurementState::Ok)
        m_external.state = MeasurementState::Pending;
    m_overviewTimer->start();
}

void DashboardPage::applyExternalAddress(const ExternalAddress &address)
{
    m_external = {};
    m_external.state = m_hideExternal ? MeasurementState::Unavailable : MeasurementState::Ok;
    if (m_hideExternal)
        m_external.error = QStringLiteral("Hidden in this picture");
    else
        m_external.value = address.ip;
    m_external.collectedAt = address.collectedAt;
    m_webAnsweredAt = address.collectedAt;
    updateSummary();
    m_overviewTimer->start();
}

void DashboardPage::applyExternalFailure(const ScriptResult &result)
{
    m_external.state = m_external.value.isValid() ? MeasurementState::Stale : MeasurementState::Failed;
    m_external.error = result.message;
    m_webAnsweredAt = {};
    updateSummary();
    m_overviewTimer->start();
}

void DashboardPage::hideExternalAddress()
{
    m_hideExternal = true;
    if (m_external.value.isValid())
        applyExternalAddress({{}, {}, m_webAnsweredAt});
}

void DashboardPage::updateErrorSpans()
{
    // A failed row has no value and needs no unit: its reason gets both cells.
    for (int row = 0; row < m_model->rowCount(); ++row) {
        const bool wide = m_model->measurement(row).state == MeasurementState::Failed
                          && !m_table->isColumnHidden(MeasurementRecordModel::Unit);
        const bool isWide = m_table->columnSpan(row, MeasurementRecordModel::Value) > 1;
        if (wide != isWide)
            m_table->setSpan(row, MeasurementRecordModel::Value, 1, wide ? 2 : 1);
    }
}

void DashboardPage::updateInspector()
{
    const int row = qMax(0, m_table->currentIndex().row());
    m_method->showQuantity(m_model->spec(row));
    m_method->showMeasurement(m_model->measurement(row));
}

void DashboardPage::markRunning(const QList<int> &rows)
{
    for (const int row : rows) {
        Measurement m = m_model->measurement(row);
        if (m.state != MeasurementState::NotTested)
            continue; // an earlier result stays readable until the new one is there
        m.state = MeasurementState::Pending;
        m_model->setMeasurement(row, m);
    }
}

bool DashboardPage::isInspectorOpen() const
{
    return m_split->orientation() == Qt::Horizontal ? m_openBeside : m_openBelow;
}

void DashboardPage::setInspectorOpen(bool open)
{
    if (m_split->orientation() == Qt::Horizontal)
        m_openBeside = open;
    else
        m_openBelow = open;
    applyInspector(true);
}

void DashboardPage::applyInspector(bool animate)
{
    const bool open = isInspectorOpen();
    const bool beside = m_split->orientation() == Qt::Horizontal;
    m_details->setChecked(open);
    if (m_slide) {
        m_slide->stop(); // deletes itself
        m_slide = nullptr;
    }
    const auto settle = [this, open, beside] {
        m_method->holdContentWidth(0);
        m_method->setMinimumWidth(beside ? 270 : 0);
        m_method->setMaximumWidth(beside ? 460 : QWIDGETSIZE_MAX);
        m_method->setVisible(open);
        if (!open)
            return;
        if (beside)
            m_split->setSizes({qMax(1, width() - kPanelWidth), kPanelWidth});
        else
            m_split->setSizes({qMax(1, m_split->height() - 230), 230});
    };
    if (!animate || !beside || !isVisible() || !Theme::animationsEnabled() || m_method->isVisible() == open) {
        settle();
        return;
    }
    // A short slide shows where the panel went and where it comes from.
    m_method->holdContentWidth(kPanelWidth - 2);
    m_method->setVisible(true);
    m_slide = new QVariantAnimation(this);
    m_slide->setDuration(160);
    m_slide->setEasingCurve(QEasingCurve::OutCubic);
    m_slide->setStartValue(open ? 1 : m_method->width());
    m_slide->setEndValue(open ? kPanelWidth : 1);
    connect(m_slide, &QVariantAnimation::valueChanged, m_method, [this](const QVariant &v) { m_method->setFixedWidth(v.toInt()); });
    connect(m_slide, &QVariantAnimation::finished, this, [this, settle] {
        m_slide = nullptr;
        settle();
    });
    m_slide->start(QAbstractAnimation::DeleteWhenStopped);
}

void DashboardPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateLayoutForWidth();
}

bool DashboardPage::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_sheetScroll && event->type() == QEvent::Resize && m_method)
        updateColumns();
    return QWidget::eventFilter(object, event);
}

void DashboardPage::updateColumns()
{
    // The width of the record itself decides, so opening the inspector counts too.
    // Narrow: Number, Quantity, Value and Status; units move into the value.
    // Medium: the command is left out (a 60 px "ip -j..." teaches nothing), it is
    // in the inspector. Wide: everything.
    const int room = m_sheetScroll->width();
    const bool compactColumns = room < kCompactColumnsBelowWidth;
    const bool showMethod = room >= kMethodFromWidth;
    QHeaderView *h = m_table->horizontalHeader();
    m_table->setColumnHidden(MeasurementRecordModel::Unit, compactColumns);
    m_table->setColumnHidden(MeasurementRecordModel::Collected, compactColumns);
    m_table->setColumnHidden(MeasurementRecordModel::Method, !showMethod);
    h->setSectionResizeMode(MeasurementRecordModel::Value, showMethod ? QHeaderView::Fixed : QHeaderView::Stretch);
    if (showMethod)
        m_table->setColumnWidth(MeasurementRecordModel::Value, 184);
    m_model->setUnitInValue(compactColumns);
    m_legend->setColumns(compactColumns ? 3 : 6);
    updateErrorSpans();
}

void DashboardPage::updateLayoutForWidth()
{
    // Narrower page: the inspector moves under the table.
    const Qt::Orientation wanted = width() < kStackBelowWidth ? Qt::Vertical : Qt::Horizontal;
    if (m_split->orientation() == wanted)
        return;
    m_split->setOrientation(wanted);
    m_method->setCompact(wanted == Qt::Vertical);
    applyInspector(false);
}

QString DashboardPage::distroText() const
{
    return m_distroValue->text();
}

QString DashboardPage::lastRunText() const
{
    return m_lastRunValue->text();
}

void DashboardPage::setEnvironmentChecking()
{
    m_distroValue->setText(QStringLiteral("Checking\u2026"));
    Measurement m = m_model->measurement(kTsharkRow);
    m.state = MeasurementState::Pending;
    m_model->setMeasurement(kTsharkRow, m);
}

void DashboardPage::applyEnvironment(const EnvironmentInfo &info)
{
    const QString when = info.collectedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss"));
    m_distroValue->setText(QStringLiteral("%1 \u00b7 verified").arg(
        info.distroPretty.isEmpty() ? QStringLiteral("unknown distribution") : info.distroPretty));
    m_distroValue->setToolTip(QStringLiteral("Kernel %1, %2 networking, user %3. Collected %4.")
                                  .arg(info.kernel, info.networkingMode, info.user, when));
    m_lastRunValue->setText(when);
    m_model->setMeasurement(kTsharkRow, info.tsharkMeasurement());
}

void DashboardPage::applyEnvironmentFailure(const ScriptResult &result)
{
    m_distroValue->setText(QStringLiteral("Not reachable"));
    m_distroValue->setToolTip(result.message);
    m_lastRunValue->setText(result.finishedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss")));
    m_model->setMeasurement(kTsharkRow, tsharkMeasurementForFailure(result));
}

void DashboardPage::setRowFromResult(int row, Measurement measurement)
{
    m_model->setMeasurement(row, measurement);
}

void DashboardPage::applyNetwork(const NetworkSnapshot &snapshot)
{
    auto base = [&snapshot](const QString &source) {
        Measurement m;
        m.source = source;
        m.collectedAt = snapshot.collectedAt;
        return m;
    };

    Measurement addr = base(QStringLiteral("ip -j addr"));
    m_counters.reset();
    if (const NetInterface *eth0 = snapshot.find(QStringLiteral("eth0"))) {
        m_counters = eth0->stats;
        if (!eth0->ipv4.isEmpty()) {
            addr.state = MeasurementState::Ok;
            addr.value = eth0->ipv4.first().cidr;
        } else {
            addr.state = MeasurementState::Unavailable;
            addr.error = QStringLiteral("eth0 has no IPv4 address");
        }
    } else {
        addr.state = MeasurementState::Unavailable;
        addr.error = QStringLiteral("there is no interface named eth0");
    }
    setRowFromResult(kAddressRow, addr);

    Measurement gw = base(QStringLiteral("ip -j route"));
    if (!snapshot.gateway4.isEmpty()) {
        gw.state = MeasurementState::Ok;
        gw.value = snapshot.gateway4;
    } else {
        gw.state = MeasurementState::Unavailable;
        gw.error = QStringLiteral("there is no IPv4 default route");
    }
    setRowFromResult(kGatewayRow, gw);

    Measurement dns = base(QStringLiteral("cat /etc/resolv.conf"));
    if (snapshot.dnsKnown && !snapshot.nameservers.isEmpty()) {
        dns.state = MeasurementState::Ok;
        dns.value = snapshot.nameservers.join(QStringLiteral(", "));
    } else {
        dns.state = MeasurementState::Unavailable;
        dns.error = snapshot.dnsKnown ? QStringLiteral("/etc/resolv.conf lists no nameserver")
                                      : QStringLiteral("/etc/resolv.conf could not be read");
    }
    setRowFromResult(kDnsRow, dns);
    m_lastRunValue->setText(snapshot.collectedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss")));
}

void DashboardPage::applyNetworkFailure(const ScriptResult &result)
{
    m_trafficProblem = result.message;
    m_overviewTimer->start();
    // A previous OK value stays visible but becomes STALE (with the error in
    // its tooltip); a row that never had a value becomes FAILED.
    for (int row : {kAddressRow, kGatewayRow, kDnsRow}) {
        Measurement m = m_model->measurement(row);
        if (m.state == MeasurementState::Ok || m.state == MeasurementState::Stale) {
            m.state = MeasurementState::Stale;
            m.error = QStringLiteral("latest refresh failed: %1").arg(result.message);
        } else {
            m.state = MeasurementState::Failed;
            m.collectedAt = result.finishedAt;
            m.error = QStringLiteral("network/interfaces.sh failed: %1").arg(result.message);
        }
        setRowFromResult(row, m);
    }
}

void DashboardPage::applyPing(const PingResult &ping)
{
    m_resultPingAt = m_pingStartedAt;
    auto base = [&ping] {
        Measurement m;
        m.source = ping.command;
        m.collectedAt = ping.collectedAt;
        return m;
    };
    Measurement reach = base();
    reach.state = MeasurementState::Ok; // "not reachable" is a measured fact too
    reach.value = ping.reachable ? QStringLiteral("Yes (%1/%2 replies)").arg(ping.received).arg(ping.transmitted)
                                 : QStringLiteral("No (0/%1 replies)").arg(ping.transmitted);
    setRowFromResult(kReachRow, reach);

    Measurement latency = base();
    if (ping.avgMs) {
        latency.state = MeasurementState::Ok;
        latency.value = QString::number(*ping.avgMs, 'f', 1);
    } else {
        latency.state = MeasurementState::Unavailable;
        latency.error = QStringLiteral("no reply came back, so there is no round-trip time to average");
    }
    setRowFromResult(kLatencyRow, latency);

    Measurement loss = base();
    loss.state = MeasurementState::Ok;
    loss.value = QString::number(ping.lossPercent, 'g', 4);
    setRowFromResult(kLossRow, loss);
    m_lastRunValue->setText(ping.collectedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss")));
}

void DashboardPage::applyPingFailure(const ScriptResult &result)
{
    for (int row : {kReachRow, kLatencyRow, kLossRow}) {
        Measurement m = m_model->measurement(row);
        if (m.state == MeasurementState::Ok || m.state == MeasurementState::Stale) {
            m.state = MeasurementState::Stale;
            m.error = QStringLiteral("latest ping failed: %1").arg(result.message);
        } else {
            m.state = MeasurementState::Failed;
            m.collectedAt = result.finishedAt;
            m.error = QStringLiteral("ping.sh failed: %1").arg(result.message);
        }
        setRowFromResult(row, m);
    }
}

void DashboardPage::applySockets(const SocketSnapshot &snapshot)
{
    Measurement m;
    m.source = QStringLiteral("ss -H -tunap");
    m.collectedAt = snapshot.collectedAt;
    m.state = MeasurementState::Ok;
    m.value = QString::number(snapshot.listeningTcp);
    setRowFromResult(kListeningRow, m);
}

void DashboardPage::applySocketsFailure(const ScriptResult &result)
{
    Measurement m = m_model->measurement(kListeningRow);
    if (m.state == MeasurementState::Ok || m.state == MeasurementState::Stale) {
        m.state = MeasurementState::Stale;
        m.error = QStringLiteral("latest read failed: %1").arg(result.message);
    } else {
        m.state = MeasurementState::Failed;
        m.collectedAt = result.finishedAt;
        m.error = QStringLiteral("sockets.sh failed: %1").arg(result.message);
    }
    setRowFromResult(kListeningRow, m);
}

void DashboardPage::applySpeedTest(const SpeedTestResult &result)
{
    auto apply = [&](int row, const std::optional<SpeedTransfer> &transfer, const QString &phase) {
        Measurement m;
        m.source = m_model->spec(row).command;
        m.collectedAt = result.time;
        if (transfer) {
            m.state = MeasurementState::Ok;
            m.value = QString::number(transfer->mbps, 'f', transfer->mbps < 10 ? 2 : 1);
        } else {
            m.state = MeasurementState::Failed;
            m.error = result.errorFor(phase);
        }
        setRowFromResult(row, m);
    };
    apply(kDownloadRow, result.download, QStringLiteral("download"));
    apply(kUploadRow, result.upload, QStringLiteral("upload"));
    m_model->markStale(QDateTime::currentDateTimeUtc()); // a saved result may be old
}

void DashboardPage::applySpeedTestFailure(const ScriptResult &result)
{
    if (result.outcome == ScriptResult::Outcome::Cancelled)
        return; // the user stopped it: the previous values are still what was last measured
    for (int row : {kDownloadRow, kUploadRow}) {
        Measurement m = m_model->measurement(row);
        if (m.state == MeasurementState::Ok || m.state == MeasurementState::Stale) {
            m.state = MeasurementState::Stale;
            m.error = QStringLiteral("latest test failed: %1").arg(result.message);
        } else {
            m.state = MeasurementState::Failed;
            m.collectedAt = result.finishedAt;
            m.error = result.message;
        }
        setRowFromResult(row, m);
    }
}
