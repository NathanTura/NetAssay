#include "pages/DashboardPage.h"

#include "app/PageRegistry.h"
#include "core/AppInfo.h"
#include "models/MeasurementRecordModel.h"
#include "pages/MethodPanel.h"
#include "services/EnvironmentService.h"
#include "services/NetworkService.h"
#include "services/DiagnosticsService.h"
#include "services/ConnectionsService.h"
#include "services/SpeedTestService.h"
#include "ui/Theme.h"
#include "services/Report.h"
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
#include <QSet>
#include <QTabWidget>
#include <QTableView>
#include <QVBoxLayout>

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
    m_details = m_header->addToggle(QStringLiteral("Details"), QStringLiteral("panel"),
                                    QStringLiteral("Show or hide the details of the selected measurement"));
    m_refresh = m_header->addAction(QStringLiteral("Refresh"),
                                    QStringLiteral("Measure again. Speed tests are not repeated: they use internet data"));
    connect(m_refresh, &QPushButton::clicked, this, &DashboardPage::refreshRequested);
    layout->addWidget(m_header);

    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("toolTabs"));
    layout->addWidget(m_tabs, 1);

    // ---- First view: the overview ------------------------------------------
    auto *overviewScroll = new QScrollArea(m_tabs);
    overviewScroll->setWidgetResizable(true);
    overviewScroll->setFrameShape(QFrame::NoFrame);
    auto *overviewSheet = new QWidget;
    overviewSheet->setObjectName(QStringLiteral("pageScrollContents"));
    overviewScroll->setWidget(overviewSheet);
    auto *ol = new QVBoxLayout(overviewSheet);
    ol->setContentsMargins(22, 18, 22, 18); // the blocks add 10 for their hover ground
    ol->setSpacing(0);
    // The state of the connection in words, taken from the record.
    auto *summary = new QHBoxLayout;
    summary->setSpacing(10);
    summary->setContentsMargins(10, 0, 10, 0);
    m_summarySymbol = new QLabel(overviewSheet);
    m_summarySymbol->setFixedSize(16, 22);
    m_summaryTitle = new QLabel(overviewSheet);
    m_summaryTitle->setObjectName(QStringLiteral("summaryTitle"));
    m_summaryTitle->setWordWrap(true);
    m_summaryDetail = new QLabel(overviewSheet);
    m_summaryDetail->setObjectName(QStringLiteral("sectionNote"));
    m_summaryDetail->setWordWrap(true);
    auto *words = new QVBoxLayout;
    words->setSpacing(1);
    words->addWidget(m_summaryTitle);
    words->addWidget(m_summaryDetail);
    summary->addWidget(m_summarySymbol, 0, Qt::AlignTop);
    summary->addLayout(words, 1);
    ol->addLayout(summary);
    ol->addSpacing(10);

    m_overview = new Overview(overviewSheet);
    ol->addWidget(m_overview);
    ol->addStretch(1);
    m_tabs->addTab(overviewScroll, QStringLiteral("Overview"));

    // ---- Second view: the measurement record, with its inspector --------------
    m_split = new QSplitter(Qt::Horizontal, m_tabs);
    m_split->setObjectName(QStringLiteral("contentSplitter"));
    m_split->setChildrenCollapsible(false);
    m_split->setHandleWidth(1);
    m_tabs->addTab(m_split, QStringLiteral("Measurements"));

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
    connect(Theme::notifier(), &Theme::Notifier::changed, this, &DashboardPage::updateSummary);
    // Several results often arrive together: draw once for all of them.
    m_overviewTimer = new QTimer(this);
    m_overviewTimer->setSingleShot(true);
    m_overviewTimer->setInterval(120);
    connect(m_overviewTimer, &QTimer::timeout, this, &DashboardPage::updateOverview);
    connect(m_model, &MeasurementRecordModel::summaryChanged, m_overviewTimer, qOverload<>(&QTimer::start));
    updateOverview();
    // The details belong to the record.
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        m_details->setVisible(index == 1);
        if (index == 1)
            QTimer::singleShot(0, this, [this] { applyInspector(false); });
    });
    m_details->hide();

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

bool DashboardPage::wantsLiveTraffic() const
{
    return isVisible() && m_tabs->currentIndex() == 0 && !window()->isMinimized();
}

void DashboardPage::setTraffic(const QList<TrafficSample> &samples)
{
    m_traffic = samples;
    m_overviewTimer->start();
}

void DashboardPage::updateOverview()
{
    OverviewData d;
    d.traffic = m_traffic;
    d.address = m_model->measurement(kAddressRow);
    d.gateway = m_model->measurement(kGatewayRow);
    d.dns = m_model->measurement(kDnsRow);
    d.reach = m_model->measurement(kReachRow);
    d.latency = m_model->measurement(kLatencyRow);
    d.loss = m_model->measurement(kLossRow);
    d.sockets = m_model->measurement(kListeningRow);
    d.download = m_model->measurement(kDownloadRow);
    d.upload = m_model->measurement(kUploadRow);
    d.online = d.reach.value.toString().startsWith(QLatin1String("Yes"));
    d.target = pingTarget();
    if (m_record) {
        d.hosts = m_record->monitoredHosts();
        if (const auto good = m_record->latest(QStringLiteral("connections/sockets.sh")).good) {
            if (const auto snapshot = SocketSnapshot::fromEnvelope(good->envelope, nullptr)) {
                QMap<int, OverviewData::Port> ports;
                for (const SocketEntry &e : snapshot->sockets) {
                    if (!e.listening || !e.localPort)
                        continue;
                    OverviewData::Port &port = ports[*e.localPort];
                    port.number = *e.localPort;
                    (e.protocol == QLatin1String("tcp") ? port.tcp : port.udp) = true;
                }
                d.ports = ports.values();
            }
        }

        // The newest result of each test.
        QSet<QString> seen;
        const QList<ScriptResult> &tests = m_record->tests();
        for (auto it = tests.crbegin(); it != tests.crend(); ++it) {
            const bool ping = it->script.endsWith(QLatin1String("ping.sh"));
            const bool trace = it->script.endsWith(QLatin1String("traceroute.sh"));
            const bool port = it->script.endsWith(QLatin1String("port_check.sh"));
            const QString target = it->args.value(ping || trace || port ? 0 : 1);
            OverviewData::Test t;
            t.what = (ping ? QStringLiteral("Ping %1") : trace ? QStringLiteral("Traceroute %1") : QStringLiteral("DNS %1")).arg(target);
            if (port)
                t.what = QStringLiteral("Port %1 of %2").arg(it->args.value(1), target);
            if (seen.contains(t.what))
                continue;
            seen.insert(t.what);
            t.state = MeasurementState::Failed;
            t.result = it->message;
            if (it->ok() && ping) {
                if (const auto r = PingResult::fromEnvelope(it->envelope, nullptr)) {
                    t.state = r->reachable ? MeasurementState::Ok : MeasurementState::Failed;
                    t.result = QStringLiteral("%1 of %2 replies").arg(r->received).arg(r->transmitted);
                    if (r->avgMs)
                        t.result += QStringLiteral(", %1 ms").arg(*r->avgMs, 0, 'f', *r->avgMs < 1 ? 2 : 1);
                }
            } else if (it->ok() && trace) {
                if (const auto r = TraceResult::fromEnvelope(it->envelope, nullptr)) {
                    t.state = r->reached ? MeasurementState::Ok : MeasurementState::Failed;
                    t.result = QStringLiteral("%1 hops, %2").arg(r->hops.size()).arg(r->reached ? QStringLiteral("reached") : QStringLiteral("not reached"));
                    if (r->reached && target == pingTarget())
                        d.hops = int(r->hops.size()) - 1; // the last hop is the target itself
                }
            } else if (it->ok() && port) {
                if (const auto r = PortResult::fromEnvelope(it->envelope, nullptr)) {
                    t.state = r->connectMs ? MeasurementState::Ok : MeasurementState::Failed;
                    t.result = r->connectMs ? QStringLiteral("Open, %1 ms").arg(*r->connectMs, 0, 'f', 1)
                                            : r->result == QLatin1String("closed") ? QStringLiteral("Closed") : QStringLiteral("No answer");
                }
            } else if (it->ok()) {
                if (const auto r = DnsResult::fromEnvelope(it->envelope, nullptr)) {
                    const QStringList found = r->mode == QLatin1String("reverse") ? r->names : r->addresses;
                    t.state = found.isEmpty() ? MeasurementState::Failed : MeasurementState::Ok;
                    t.result = r->nxdomain ? QStringLiteral("The name does not exist")
                                           : found.isEmpty() ? QStringLiteral("No answer") : found.join(QStringLiteral(", "));
                }
            }
            d.tests << t;
        }
        for (const ReportSection &section : Report::build(*m_record, QDateTime::currentDateTimeUtc()).sections)
            d.report << std::pair{section.title, section.state};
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
    const Measurement latency = m_model->measurement(kLatencyRow);
    const Measurement loss = m_model->measurement(kLossRow);
    const bool has = reach.state == MeasurementState::Ok || reach.state == MeasurementState::Stale;
    const bool online = has && reach.value.toString().startsWith(QLatin1String("Yes"));

    QString title;
    QStringList detail;
    MeasurementState symbol = reach.state;
    if (has) {
        title = online ? QStringLiteral("Ubuntu reaches the internet") : QStringLiteral("Ubuntu does not reach the internet");
        if (!online && reach.state == MeasurementState::Ok)
            symbol = MeasurementState::Failed; // only the symbol: the row itself stays "OK", it was measured
        if (latency.value.isValid() && online)
            detail << QStringLiteral("%1 ms average to %2").arg(latency.value.toString(), pingTarget());
        if (loss.value.isValid())
            detail << QStringLiteral("%1% packet loss").arg(loss.value.toString());
        if (reach.state == MeasurementState::Stale)
            detail << QStringLiteral("measured %1").arg(MeasurementText::collectedText(reach));
    } else if (reach.state == MeasurementState::Pending) {
        title = QStringLiteral("Checking the internet connection\u2026");
        detail << QStringLiteral("Sending %1 pings to %2").arg(kPingCount).arg(pingTarget());
    } else if (reach.state == MeasurementState::Failed) {
        title = QStringLiteral("The internet check did not work");
        detail << reach.error;
    } else {
        title = QStringLiteral("Internet connection not tested yet");
        detail << QStringLiteral("Press Refresh to measure");
    }
    int failed = 0;
    for (int row = 0; row < m_model->rowCount(); ++row)
        failed += m_model->measurement(row).state == MeasurementState::Failed && row != kReachRow;
    if (failed > 0)
        detail << (failed == 1 ? QStringLiteral("1 other measurement failed") : QStringLiteral("%1 other measurements failed").arg(failed));

    m_summaryTitle->setText(title);
    m_summaryDetail->setText(detail.join(QStringLiteral(" \u00b7 ")));
    const qreal ratio = devicePixelRatioF();
    QPixmap mark(QSize(16, 22) * ratio);
    mark.setDevicePixelRatio(ratio);
    mark.fill(Qt::transparent);
    {
        QPainter p(&mark);
        Stamp::paintSymbol(&p, {8, 11}, symbol);
    }
    m_summarySymbol->setPixmap(mark);
}

QString DashboardPage::summaryText() const
{
    return m_summaryTitle->text() + QStringLiteral(". ") + m_summaryDetail->text();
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
    if (const NetInterface *eth0 = snapshot.find(QStringLiteral("eth0"))) {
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
