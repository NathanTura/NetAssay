#include "pages/NetworkPage.h"

#include "app/PageRegistry.h"
#include "models/InterfaceModel.h"
#include "ui/Motion.h"
#include "widgets/ToggleSwitch.h"
#include "ui/Theme.h"
#include "widgets/MonoLabel.h"
#include "widgets/PageHeader.h"
#include "widgets/ReadingWidth.h"
#include "widgets/TrafficGraph.h"
#include "widgets/TableStyle.h"
#include "widgets/StatePanel.h"
#include "widgets/StatusStamp.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>

namespace {

constexpr int kRowHeight = 38;

QLabel *caption(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QStringLiteral("sectionTitle"));
    return l;
}

QLabel *keyLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QStringLiteral("methodKey"));
    return l;
}

QLabel *valueLabel(QWidget *parent, bool mono = true)
{
    QLabel *l = mono ? new MonoLabel(parent) : new QLabel(parent);
    l->setObjectName(QStringLiteral("methodValue"));
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    l->setWordWrap(true);
    return l;
}

QTableView *makeTable(QAbstractItemModel *model, QWidget *parent, const QString &name)
{
    auto *t = new QTableView(parent);
    t->setModel(model);
    t->setAccessibleName(name);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    TableStyle::apply(t, kRowHeight);
    t->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    t->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); // columns are sized to fit instead
    QHeaderView *h = t->horizontalHeader();
    h->setHighlightSections(false);
    h->setSectionResizeMode(QHeaderView::ResizeToContents);
    h->setStretchLastSection(true);
    return t;
}

} // namespace

NetworkPage::NetworkPage(NetworkService *service, QWidget *parent)
    : QWidget(parent)
    , m_service(service)
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);
    const PageInfo &info = PageRegistry::pages().at(PageRegistry::indexOf(QStringLiteral("network")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_header = new PageHeader(info.title, info.description, this);
    m_countValue = m_header->addMeta(QStringLiteral("Interfaces"), QStringLiteral("Not read yet"));
    m_lastValue = m_header->addMeta(QStringLiteral("Last refresh"), QStringLiteral("Never"));
    m_refresh = m_header->addAction(QStringLiteral("Refresh"),
                                    QStringLiteral("Run backend/network/interfaces.sh now"));
    layout->addWidget(m_header);

    // Toolbar: auto-refresh and the state of the data on screen.
    auto *toolbar = new QWidget(this);
    auto *tl = new QHBoxLayout(toolbar);
    tl->setContentsMargins(32, 12, 32, 4);
    tl->setSpacing(14);
    m_auto = new ToggleSwitch(QStringLiteral("Live, every 2 seconds"), toolbar);
    m_auto->setObjectName(QStringLiteral("autoRefresh"));
    m_auto->setChecked(true);
    tl->addWidget(m_auto);
    m_stamp = new StatusStamp(MeasurementState::NotTested, toolbar);
    tl->addWidget(m_stamp);
    m_status = new QLabel(QStringLiteral("Not read yet."), toolbar);
    m_status->setObjectName(QStringLiteral("sectionNote"));
    m_status->setWordWrap(true); // a long error must not force the window wider
    tl->addWidget(m_status, 1);
    layout->addWidget(toolbar);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *contents = new QWidget;
    contents->setObjectName(QStringLiteral("pageScrollContents"));
    scroll->setWidget(contents);
    layout->addWidget(scroll, 1);

    auto *body = new QVBoxLayout(contents);
    body->setContentsMargins(32, 12, 32, 28);
    body->setSpacing(0);

    // Shown until the first successful read, or when reading fails with no data.
    m_state = new StatePanel(StatePanel::Kind::Empty, contents);
    m_state->setLoadsRows(true);
    m_state->setTitle(QStringLiteral("Network configuration not read yet"));
    m_state->setBody(QStringLiteral("Press Refresh to run backend/network/interfaces.sh inside Ubuntu."));
    body->addWidget(m_state);

    m_body = new QWidget(contents);
    auto *b = new QVBoxLayout(m_body);
    b->setContentsMargins(0, 0, 0, 0);
    b->setSpacing(0);

    // Interfaces, drawn with their live traffic.
    m_interfaces = new InterfaceModel(this);
    m_list = new InterfaceList(m_body);
    b->addWidget(m_list);
    b->addSpacing(20);

    // Gateway and DNS.
    b->addWidget(caption(QStringLiteral("Gateway and DNS"), m_body));
    b->addSpacing(8);
    auto *gwGrid = new QGridLayout;
    gwGrid->setHorizontalSpacing(16);
    gwGrid->setVerticalSpacing(5);
    gwGrid->setColumnStretch(1, 1);
    m_gateway4 = valueLabel(m_body);
    m_gateway6 = valueLabel(m_body);
    m_dns = valueLabel(m_body);
    m_search = valueLabel(m_body);
    m_resolver = valueLabel(m_body, false);
    const QList<QPair<QString, QLabel *>> rows{{QStringLiteral("IPv4 default gateway"), m_gateway4},
                                               {QStringLiteral("IPv6 default gateway"), m_gateway6},
                                               {QStringLiteral("DNS servers"), m_dns},
                                               {QStringLiteral("Search domains"), m_search},
                                               {QStringLiteral("Resolver file"), m_resolver}};
    for (int i = 0; i < rows.size(); ++i) {
        gwGrid->addWidget(keyLabel(rows.at(i).first, m_body), i, 0, Qt::AlignTop);
        gwGrid->addWidget(rows.at(i).second, i, 1, Qt::AlignTop);
    }
    b->addLayout(gwGrid);
    b->addSpacing(8);
    m_note = new QLabel(m_body);
    m_note->setObjectName(QStringLiteral("methodText"));
    m_note->setWordWrap(true);
    addWithReadingWidth(b, m_note);
    b->addSpacing(22);

    // Everything else, on request.
    m_more = new QPushButton(QStringLiteral("Show all details"), m_body);
    m_more->setProperty("variant", QStringLiteral("secondary"));
    m_more->setCheckable(true);
    b->addWidget(m_more, 0, Qt::AlignLeft);
    m_details = new QWidget(m_body);
    auto *d = new QVBoxLayout(m_details);
    d->setContentsMargins(0, 20, 0, 0);
    d->setSpacing(0);
    m_detailTitle = caption(QString(), m_details);
    d->addWidget(m_detailTitle);
    d->addSpacing(8);
    auto *detail = new QWidget(m_details);
    m_detailGrid = new QGridLayout(detail);
    m_detailGrid->setContentsMargins(0, 0, 0, 0);
    m_detailGrid->setHorizontalSpacing(16);
    m_detailGrid->setVerticalSpacing(5);
    d->addWidget(detail);
    d->addSpacing(22);
    d->addWidget(caption(QStringLiteral("Routes"), m_details));
    d->addSpacing(8);
    m_routes = new RouteModel(this);
    m_routeTable = makeTable(m_routes, m_details, QStringLiteral("Routing table"));
    m_routeTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_routeTable->setFocusPolicy(Qt::NoFocus);
    d->addWidget(m_routeTable);
    m_details->hide();
    b->addWidget(m_details);
    b->addSpacing(14);

    m_provenance = new QLabel(m_body);
    m_provenance->setObjectName(QStringLiteral("recordFoot"));
    m_provenance->setWordWrap(true);
    b->addWidget(m_provenance);

    body->addWidget(m_body);
    body->addStretch(1);
    m_body->hide();

    connect(m_list, &InterfaceList::currentChanged, this, &NetworkPage::showInterfaceDetails);
    connect(m_more, &QPushButton::toggled, this, [this](bool on) {
        m_details->setVisible(on);
        m_more->setText(on ? QStringLiteral("Hide details") : QStringLiteral("Show all details"));
    });

    m_timer = new QTimer(this);
    m_timer->setInterval(kAutoRefreshMs);
    connect(m_timer, &QTimer::timeout, this, [this] {
        if (m_auto->isChecked() && isVisible())
            requestRefresh();
    });

    if (!m_service) {
        m_refresh->setEnabled(false);
        m_auto->setEnabled(false);
        m_auto->setChecked(false);
        m_state->setKind(StatePanel::Kind::Unavailable);
        m_state->setTitle(QStringLiteral("No backend in this window"));
        m_state->setBody(QStringLiteral("This window was created without a connection to WSL, so nothing can be measured."));
        m_status->setText(QStringLiteral("No backend."));
        return;
    }

    connect(m_refresh, &QPushButton::clicked, this, [this] {
        Motion::setBusy(m_refresh, true); // only when asked for: the live readings do not flicker
        requestRefresh();
    });
    connect(m_service, &NetworkService::refreshStarted, this, &NetworkPage::showRefreshing);
    connect(m_service, &NetworkService::refreshed, this, &NetworkPage::applySnapshot);
    connect(m_service, &NetworkService::refreshFailed, this, &NetworkPage::applyFailure);
}

void NetworkPage::requestRefresh()
{
    if (m_service && !m_service->isRefreshing())
        m_service->refresh();
}

void NetworkPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!m_service)
        return;
    m_timer->start();
    if (!m_snapshot)
        requestRefresh(); // first visit: read immediately
}

void NetworkPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const bool narrow = width() < kNarrowBelowWidth;
    if (narrow == m_narrow)
        return;
    m_narrow = narrow;
    if (m_list->current() >= 0)
        showInterfaceDetails(m_list->current());
}

void NetworkPage::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    m_timer->stop(); // no background polling for a page nobody is looking at
}

void NetworkPage::showRefreshing()
{
    if (!m_snapshot) { // later readings come every two seconds: nothing may flicker
        m_refresh->setEnabled(false);
        Motion::setBusy(m_refresh, true);
        m_state->setKind(StatePanel::Kind::Loading);
        m_state->setTitle(QStringLiteral("Reading network configuration…"));
        m_state->setBody(QStringLiteral("Running backend/network/interfaces.sh inside Ubuntu."));
        m_state->setDetail(QString());
        m_state->show();
        m_stamp->setState(MeasurementState::Pending);
        m_status->setText(QStringLiteral("Reading…"));
    }
}

void NetworkPage::setNetworkingMode(const QString &mode)
{
    m_networkingMode = mode;
    updateNotes();
}

void NetworkPage::applySnapshot(const NetworkSnapshot &snapshot, const ScriptResult &result)
{
    m_snapshot = snapshot;
    m_refresh->setEnabled(m_service != nullptr);
    Motion::setBusy(m_refresh, false);

    m_interfaces->setSnapshot(snapshot);
    m_routes->setRoutes(snapshot.routes);
    fitTable(m_routeTable, m_routes->rowCount());
    m_list->setInterfaces(snapshot.interfaces, m_service ? m_service->traffic() : QHash<QString, QList<TrafficSample>>());
    if (m_list->current() >= 0)
        showInterfaceDetails(m_list->current());

    // Gateway and DNS.
    m_gateway4->setText(snapshot.gateway4.isEmpty()
                            ? QStringLiteral("None (no IPv4 default route)")
                            : QStringLiteral("%1 via %2").arg(snapshot.gateway4, snapshot.gateway4Dev));
    m_gateway6->setText(snapshot.gateway6.isEmpty()
                            ? QStringLiteral("None (no IPv6 default route)")
                            : QStringLiteral("%1 via %2").arg(snapshot.gateway6, snapshot.gateway6Dev));
    if (snapshot.dnsKnown) {
        m_dns->setText(snapshot.nameservers.isEmpty() ? QStringLiteral("None listed")
                                                      : snapshot.nameservers.join(QStringLiteral(", ")));
        m_search->setText(snapshot.searchDomains.isEmpty() ? QStringLiteral("None")
                                                           : snapshot.searchDomains.join(QStringLiteral(" ")));
        m_resolver->setText(snapshot.dnsGeneratedByWsl ? QStringLiteral("/etc/resolv.conf (generated by WSL)")
                                                       : QStringLiteral("/etc/resolv.conf"));
    } else {
        m_dns->setText(QStringLiteral("Unavailable"));
        m_search->setText(QStringLiteral("Unavailable"));
        m_resolver->setText(QStringLiteral("/etc/resolv.conf could not be read"));
    }
    updateNotes();

    // Header, stamp, status and provenance.
    const QString when = snapshot.collectedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss"));
    m_countValue->setText(QString::number(snapshot.interfaces.size()));
    m_lastValue->setText(when);
    const bool partial = snapshot.envelopeStatus == QLatin1String("partial");
    m_stamp->setState(MeasurementState::Ok);
    m_status->setText(QStringLiteral("Read at %1 in %2 s%3")
                          .arg(when)
                          .arg(result.elapsedMs / 1000.0, 0, 'f', 1)
                          .arg(partial ? QStringLiteral(" · notes: ") + snapshot.errors.join(QStringLiteral("; "))
                                       : QString()));
    QString foot = QStringLiteral("Collected %1 from %2").arg(when, snapshot.sources.join(QStringLiteral(" · ")));
    if (snapshot.rateIntervalSeconds)
        foot += QStringLiteral(" · rates from two samples %1 s apart").arg(*snapshot.rateIntervalSeconds, 0, 'f', 1);
    m_provenance->setText(foot);

    if (m_body->isHidden()) {
        // Shown only when it is complete, so it is laid out once with its real heights.
        m_state->hide();
        m_body->layout()->invalidate();
        m_body->show();
        Motion::reveal(m_body);
    }
}

void NetworkPage::applyFailure(const ScriptResult &result)
{
    m_refresh->setEnabled(m_service != nullptr);
    Motion::setBusy(m_refresh, false);
    const QString when = result.finishedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss"));
    if (!m_snapshot) {
        m_body->hide();
        m_state->show();
        m_state->setKind(result.outcome == ScriptResult::Outcome::WslUnavailable
                                 || result.outcome == ScriptResult::Outcome::StartFailed
                             ? StatePanel::Kind::Unavailable
                             : StatePanel::Kind::Error);
        m_state->setTitle(QStringLiteral("Could not read the network configuration"));
        m_state->setBody(QStringLiteral("backend/network/interfaces.sh did not return data (%1).")
                             .arg(ScriptResult::outcomeName(result.outcome)));
        m_state->setDetail(result.message);
        m_stamp->setState(MeasurementState::Failed);
        m_status->setText(QStringLiteral("Failed at %1.").arg(when));
        return;
    }
    // Keep the last good data on screen, clearly marked as old.
    m_stamp->setState(MeasurementState::Stale);
    m_status->setText(QStringLiteral("Refresh failed at %1 (%2). Showing data read at %3.")
                          .arg(when, result.message,
                               m_snapshot->collectedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss"))));
}

void NetworkPage::updateNotes()
{
    if (!m_snapshot) {
        m_note->clear();
        return;
    }
    QStringList notes;
    if (m_networkingMode == QLatin1String("nat") && !m_snapshot->gateway4.isEmpty())
        notes << QStringLiteral("WSL runs in NAT mode: %1 is the Hyper-V virtual switch on this Windows PC, "
                                "not your home router. Traffic from Ubuntu is translated by Windows on its way out.")
                     .arg(m_snapshot->gateway4);
    if (m_snapshot->dnsGeneratedByWsl)
        notes << QStringLiteral("WSL generated /etc/resolv.conf; the nameserver listed is the address WSL provides "
                                "inside the virtual machine, and answers come through Windows' own DNS settings.");
    m_note->setText(notes.join(QStringLiteral("\n\n")));
    m_note->setVisible(!notes.isEmpty());
}

void NetworkPage::showInterfaceDetails(int row)
{
    if (row < 0 || row >= m_interfaces->rowCount())
        return;
    const NetInterface &i = m_interfaces->interfaceAt(row);
    m_detailTitle->setText(QStringLiteral("Interface %1").arg(i.name));

    while (QLayoutItem *item = m_detailGrid->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    QWidget *host = m_detailGrid->parentWidget();
    // Wide page: addresses left, link and counters right. Narrow: one column.
    const bool twoColumns = !m_narrow;
    int r = 0;
    int leftEnd = 0;
    auto add = [&](const QString &key, const QString &value, int column) {
        const int col = twoColumns ? column : 0;
        auto *v = valueLabel(host);
        v->setText(value);
        m_detailGrid->addWidget(keyLabel(key, host), r, col * 2, Qt::AlignTop);
        m_detailGrid->addWidget(v, r, col * 2 + 1, Qt::AlignTop);
        ++r;
    };
    auto gap = [&]() {
        m_detailGrid->setRowMinimumHeight(r, 10);
        ++r;
    };

    // Left column: addresses.
    r = 0;
    for (int k = 0; k < i.ipv4.size(); ++k) {
        const Ipv4Address &a = i.ipv4.at(k);
        if (k > 0)
            gap();
        add(QStringLiteral("IPv4"), a.cidr, 0);
        add(QStringLiteral("Netmask"), a.netmask, 0);
        add(QStringLiteral("Network"), a.network, 0);
        add(QStringLiteral("Broadcast"), a.broadcast, 0);
        add(QStringLiteral("Usable hosts"), QLocale().toString(a.usableHosts), 0);
        add(QStringLiteral("Scope"), a.scope, 0);
    }
    if (i.ipv4.isEmpty())
        add(QStringLiteral("IPv4"), QStringLiteral("None"), 0);
    gap();
    for (const Ipv6Address &a : i.ipv6)
        add(QStringLiteral("IPv6"), QStringLiteral("%1  (%2 scope)").arg(a.cidr, a.scope), 0);
    if (i.ipv6.isEmpty())
        add(QStringLiteral("IPv6"), QStringLiteral("None"), 0);
    leftEnd = r;

    // Right column (or, when narrow, further down): link and counters.
    if (twoColumns)
        r = 0;
    else
        gap();
    add(QStringLiteral("MAC"), i.mac.isEmpty() ? QStringLiteral("None") : i.mac, 1);
    add(QStringLiteral("Link type"), i.linkType.isEmpty() ? QStringLiteral("Unavailable") : i.linkType, 1);
    add(QStringLiteral("MTU"), i.mtu > 0 ? QString::number(i.mtu) : QStringLiteral("Unavailable"), 1);
    add(QStringLiteral("Flags"), i.flags.join(QLatin1Char(' ')), 1);
    if (i.stats) {
        const QLocale loc;
        add(QStringLiteral("Received"), QStringLiteral("%1 bytes · %2 packets")
                                            .arg(loc.toString(i.stats->rxBytes), loc.toString(i.stats->rxPackets)), 1);
        add(QStringLiteral("RX errors / dropped"),
            QStringLiteral("%1 / %2").arg(i.stats->rxErrors).arg(i.stats->rxDropped), 1);
        add(QStringLiteral("Sent"), QStringLiteral("%1 bytes · %2 packets")
                                        .arg(loc.toString(i.stats->txBytes), loc.toString(i.stats->txPackets)), 1);
        add(QStringLiteral("TX errors / dropped"),
            QStringLiteral("%1 / %2").arg(i.stats->txErrors).arg(i.stats->txDropped), 1);
    } else {
        add(QStringLiteral("Counters"), QStringLiteral("Unavailable"), 1);
    }
    Q_UNUSED(leftEnd)
    for (int c = 0; c < 4; ++c) {
        m_detailGrid->setColumnStretch(c, 0);
        m_detailGrid->setColumnMinimumWidth(c, 0);
    }
    if (twoColumns) {
        m_detailGrid->setColumnMinimumWidth(1, 300);
        m_detailGrid->setColumnStretch(1, 1);
        m_detailGrid->setColumnStretch(3, 1);
    } else {
        m_detailGrid->setColumnStretch(1, 1);
    }
}

void NetworkPage::fitTable(QTableView *table, int rows)
{
    table->setFixedHeight(table->horizontalHeader()->sizeHint().height() + qMax(rows, 1) * kRowHeight
                          + 2 * table->frameWidth()
                          + (table->horizontalScrollBar()->isVisible() ? table->horizontalScrollBar()->height() : 0));
}

bool NetworkPage::detailsShown() const
{
    return !m_details->isHidden();
}

QString NetworkPage::statusText() const
{
    return m_status->text();
}

QString NetworkPage::gatewayText() const
{
    return m_gateway4->text();
}

QString NetworkPage::dnsText() const
{
    return m_dns->text();
}

QString NetworkPage::provenanceText() const
{
    return m_provenance->text();
}
