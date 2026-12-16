#include "assistant/ContextCollector.h"

#include "app/PageRegistry.h"
#include "models/HostMonitorModel.h"
#include "models/MeasurementRecordModel.h"
#include "models/PacketModel.h"
#include "models/SocketModel.h"
#include "pages/ConnectionsPage.h"
#include "pages/DashboardPage.h"
#include "pages/DiagnosticsPage.h"
#include "pages/MonitorPage.h"
#include "pages/NetworkPage.h"
#include "pages/PacketPage.h"
#include "pages/ReportsPage.h"
#include "pages/SpeedTestPage.h"
#include "pages/TopologyPage.h"
#include "pages/UtilitiesPage.h"
#include "topology/TopologyView.h"
#include "widgets/Overview.h"
#include "widgets/StatePanel.h"
#include "widgets/StatusStamp.h"
#include "widgets/SubnetPanel.h"
#include "widgets/TrafficGraph.h"
#include "widgets/WebsiteCheck.h"

#include <QLineEdit>
#include <QMap>
#include <QTabWidget>
#include <QTableView>
#include <QTimeZone>
#include <QTreeWidget>

#include <algorithm>
#include <limits>

namespace {

using State = MeasurementState;

const QString kOnlyUbuntu = QStringLiteral("Only Ubuntu inside WSL is visible here, not Windows programs or the Wi-Fi card of this PC.");

// Values that were collected together.
struct Reader
{
    QString source;
    QDateTime at;
    QDateTime now;
    int freshSeconds = Report::kFreshSeconds;

    State age() const { return at.isValid() && at.secsTo(now) > freshSeconds ? State::Stale : State::Ok; }

    Measurement ok(const QVariant &value, const QString &unit = {}) const
    {
        Measurement m;
        m.state = age();
        m.value = value;
        m.unit = unit;
        m.source = source;
        m.collectedAt = at;
        return m;
    }
    Measurement missing(const QString &why) const
    {
        Measurement m;
        m.state = State::Unavailable;
        m.source = source;
        m.collectedAt = at;
        m.error = why;
        return m;
    }
    Measurement text(const QString &value, const QString &why) const { return value.isEmpty() ? missing(why) : ok(value); }
    Measurement ms(const std::optional<double> &value, const QString &why) const
    {
        return value ? ok(QString::number(*value, 'f', *value < 10 ? 2 : 1), QStringLiteral("ms")) : missing(why);
    }
};

Measurement notTested()
{
    return {};
}

Measurement failed(const ScriptResult &r)
{
    Measurement m;
    const bool noUbuntu = r.outcome == ScriptResult::Outcome::WslUnavailable || r.outcome == ScriptResult::Outcome::StartFailed;
    m.state = noUbuntu ? State::Unavailable : State::Failed;
    m.error = r.message;
    m.collectedAt = r.finishedAt;
    m.source = r.script;
    return m;
}

void pick(PageContext &c, const QString &id, const QString &label, const Measurement &m, bool personal = false)
{
    c.selection << ContextFact{id, label, m, {}, personal};
}

// The state a page says it is in while it has no data, in its own words.
void noteStatePanel(PageContext &c, const StatePanel *panel, const QWidget *page)
{
    if (!panel || !panel->isVisibleTo(page))
        return;
    if (panel->kind() == StatePanel::Kind::Loading)
        c.busy = true;
    if (panel->kind() == StatePanel::Kind::Error || panel->kind() == StatePanel::Kind::Unavailable)
        c.errors << (panel->detail().isEmpty() ? panel->title() : panel->detail());
}

QString portText(const std::optional<int> &port)
{
    return port ? QString::number(*port) : QString();
}

// ---- Dashboard ---------------------------------------------------------------------------

void dashboard(PageContext &c, const DashboardPage *page)
{
    static const char *const ids[] = {"address", "gateway", "dns", "reach", "latency", "loss", "download", "upload", "listening", "tshark"};
    const MeasurementRecordModel *model = page->model();
    const int rows = qMin(model->rowCount(), int(std::size(ids)));
    for (int row = 0; row < rows; ++row) {
        const QuantitySpec &spec = model->spec(row);
        Measurement m = model->measurement(row);
        m.unit = spec.unit;
        if (m.source.isEmpty())
            m.source = spec.command;
        if (m.state == State::Ok && m.collectedAt.isValid() && m.collectedAt.secsTo(c.takenAt) > spec.staleAfterSeconds)
            m.state = State::Stale;
        if (m.state == State::Failed)
            c.errors << m.error;
        c.busy |= m.state == State::Pending;
        // The age of the connection test counts; addresses are read again all the time.
        if (m.collectedAt.isValid() && (row == DashboardPage::kReachRow || (row < DashboardPage::kReachRow && !c.readAt.isValid())))
            c.readAt = m.collectedAt;
        c.add(QString::fromLatin1(ids[row]), spec.quantity, m, spec.explanation);
    }
    const Reader self{QStringLiteral("settings"), c.takenAt, c.takenAt};
    c.add(QStringLiteral("target"), QStringLiteral("Address that is tested"), self.ok(DashboardPage::pingTarget()));

    if (const WebsiteCheck *check = page->overview()->websiteCheck(); !check->verdict().isEmpty())
        c.add(QStringLiteral("website"), QStringLiteral("Website check"), self.ok(check->verdict())).value.source = QStringLiteral("website check");

    const QModelIndex current = page->table()->currentIndex();
    if (!page->isOverviewVisible() && current.isValid() && current.row() < rows) {
        c.selectionKind = QStringLiteral("measurement");
        c.selectionName = model->spec(current.row()).quantity;
        c.selection = {c.facts.at(current.row())};
    }
    c.limits << QStringLiteral("Everything is measured from Ubuntu inside WSL, so the way starts at the virtual switch in Windows.");
}

// ---- Network -----------------------------------------------------------------------------

void network(PageContext &c, const NetworkPage *page)
{
    noteStatePanel(c, page->statePanel(), page);
    if (const State s = page->snapshotStamp()->state(); page->hasData() && (s == State::Stale || s == State::Failed))
        c.errors << page->statusText();
    if (!page->networkingMode().isEmpty())
        c.add(QStringLiteral("mode"), QStringLiteral("WSL networking mode"),
              Reader{QStringLiteral("environment check"), {}, c.takenAt}.ok(page->networkingMode()));
    c.limits << kOnlyUbuntu;
    if (!page->snapshot()) {
        c.add(QStringLiteral("interfaces"), QStringLiteral("Network interfaces"), notTested());
        return;
    }
    const NetworkSnapshot &n = *page->snapshot();
    c.readAt = n.collectedAt;
    c.errors << n.errors;
    const Reader r{n.sources.join(QStringLiteral(", ")), n.collectedAt, c.takenAt};
    c.add(QStringLiteral("interfaces"), QStringLiteral("Network interfaces"), r.ok(n.interfaces.size()));
    const NetInterface *eth0 = n.find(QStringLiteral("eth0"));
    if (eth0 && !eth0->ipv4.isEmpty()) {
        const Ipv4Address &a = eth0->ipv4.first();
        c.add(QStringLiteral("address"), QStringLiteral("eth0 IPv4 address"), r.ok(a.cidr));
        c.add(QStringLiteral("subnet"), QStringLiteral("Network of eth0"), r.text(a.network, QStringLiteral("not reported")));
        c.add(QStringLiteral("hosts"), QStringLiteral("Usable addresses in it"), r.ok(a.usableHosts));
    } else {
        c.add(QStringLiteral("address"), QStringLiteral("eth0 IPv4 address"),
              r.missing(eth0 ? QStringLiteral("eth0 has no IPv4 address") : QStringLiteral("there is no interface named eth0")));
    }
    c.add(QStringLiteral("gateway"), QStringLiteral("Default gateway"), r.text(n.gateway4, QStringLiteral("there is no IPv4 default route")));
    if (!n.gateway4Dev.isEmpty())
        c.add(QStringLiteral("gatewaydev"), QStringLiteral("Reached through"), r.ok(n.gateway4Dev));
    c.add(QStringLiteral("gateway6"), QStringLiteral("IPv6 default gateway"), r.text(n.gateway6, QStringLiteral("there is no IPv6 default route")));
    c.add(QStringLiteral("dns"), QStringLiteral("DNS server"),
          r.text(n.nameservers.join(QStringLiteral(", ")), n.dnsKnown ? QStringLiteral("/etc/resolv.conf lists no nameserver")
                                                                      : QStringLiteral("/etc/resolv.conf could not be read")));
    if (n.dnsKnown)
        c.add(QStringLiteral("dnsbywsl"), QStringLiteral("DNS settings written by WSL"), r.ok(n.dnsGeneratedByWsl ? QStringLiteral("yes") : QStringLiteral("no")));

    ContextTable list{QStringLiteral("interfaces"), QStringLiteral("Interfaces"),
                      {QStringLiteral("Name"), QStringLiteral("State"), QStringLiteral("IPv4"), QStringLiteral("MTU")}, {}, int(n.interfaces.size()), false};
    for (const NetInterface &i : n.interfaces.mid(0, ContextCollector::kMostRows)) {
        QStringList addresses;
        for (const Ipv4Address &a : i.ipv4)
            addresses << a.cidr;
        list.rows << QStringList{i.name, i.operstate, addresses.join(QStringLiteral(", ")), QString::number(i.mtu)};
    }
    c.tables << list;

    const int row = page->interfaceList()->current();
    if (row < 0 || row >= n.interfaces.size())
        return;
    const NetInterface &i = n.interfaces.at(row);
    c.selectionKind = QStringLiteral("interface");
    c.selectionName = i.name;
    QStringList four, six;
    for (const Ipv4Address &a : i.ipv4)
        four << a.cidr;
    for (const Ipv6Address &a : i.ipv6)
        six << a.cidr;
    pick(c, QStringLiteral("state"), QStringLiteral("State"), r.ok(i.operstate));
    pick(c, QStringLiteral("loopback"), QStringLiteral("Loopback"), r.ok(i.flags.contains(QStringLiteral("LOOPBACK")) ? QStringLiteral("yes") : QStringLiteral("no")));
    pick(c, QStringLiteral("ipv4"), QStringLiteral("IPv4"), r.text(four.join(QStringLiteral(", ")), QStringLiteral("no IPv4 address")));
    if (!i.ipv4.isEmpty())
        pick(c, QStringLiteral("subnet"), QStringLiteral("Network"), r.text(i.ipv4.first().network, QStringLiteral("not reported")));
    pick(c, QStringLiteral("ipv6"), QStringLiteral("IPv6"), r.text(six.join(QStringLiteral(", ")), QStringLiteral("no IPv6 address")), true);
    pick(c, QStringLiteral("mac"), QStringLiteral("MAC address"), r.text(i.mac, QStringLiteral("none")), true);
    pick(c, QStringLiteral("mtu"), QStringLiteral("MTU"), r.ok(i.mtu, QStringLiteral("bytes")));
    if (i.stats) {
        pick(c, QStringLiteral("received"), QStringLiteral("Received since it started"), r.ok(NetFormat::bytes(i.stats->rxBytes)));
        pick(c, QStringLiteral("sent"), QStringLiteral("Sent since it started"), r.ok(NetFormat::bytes(i.stats->txBytes)));
        pick(c, QStringLiteral("errors"), QStringLiteral("Errors"), r.ok(i.stats->rxErrors + i.stats->txErrors));
        pick(c, QStringLiteral("dropped"), QStringLiteral("Dropped packets"), r.ok(i.stats->rxDropped + i.stats->txDropped));
    }
}

// ---- Connections -------------------------------------------------------------------------

bool isLocalOnly(const QString &address)
{
    return address.startsWith(QLatin1String("127.")) || address == QLatin1String("::1") || address.startsWith(QLatin1String("::ffff:127."));
}

bool isAnyAddress(const QString &address)
{
    return address == QLatin1String("0.0.0.0") || address == QLatin1String("*") || address == QLatin1String("::");
}

void connections(PageContext &c, const ConnectionsPage *page)
{
    noteStatePanel(c, page->statePanel(), page);
    if (page->stamp()->state() == State::Stale)
        c.errors << page->statusText();
    c.limits << kOnlyUbuntu << QStringLiteral("Linux shows the program behind a socket only to its owner or root, and NetAssay never uses sudo.");
    if (!page->snapshot()) {
        c.add(QStringLiteral("total"), QStringLiteral("Sockets"), notTested());
        return;
    }
    const SocketSnapshot &s = *page->snapshot();
    c.readAt = s.collectedAt;
    const Reader r{s.sources.join(QStringLiteral(", ")), s.collectedAt, c.takenAt};
    int localOnly = 0, open = 0;
    for (const SocketEntry &e : s.sockets) {
        if (e.listening && e.protocol == QLatin1String("tcp"))
            ++(isLocalOnly(e.localAddress) ? localOnly : open);
    }
    const int shown = page->filter()->rowCount();
    c.add(QStringLiteral("total"), QStringLiteral("Sockets"), r.ok(s.total));
    c.add(QStringLiteral("listentcp"), QStringLiteral("Listening TCP"), r.ok(s.listeningTcp));
    c.add(QStringLiteral("listenlocal"), QStringLiteral("Listening TCP for Ubuntu itself only"), r.ok(localOnly));
    c.add(QStringLiteral("listenopen"), QStringLiteral("Listening TCP on other addresses"), r.ok(open));
    c.add(QStringLiteral("listenudp"), QStringLiteral("Open UDP"), r.ok(s.listeningUdp));
    c.add(QStringLiteral("established"), QStringLiteral("Established connections"), r.ok(s.established));
    c.add(QStringLiteral("other"), QStringLiteral("Other states"), r.ok(s.otherStates));
    c.add(QStringLiteral("hidden"), QStringLiteral("Sockets whose program is hidden"), r.ok(s.withoutProcess));
    c.add(QStringLiteral("shown"), QStringLiteral("Shown with the current filter"), r.ok(shown));

    ContextTable list{QStringLiteral("sockets"), QStringLiteral("Sockets in the list"),
                      {QStringLiteral("Protocol"), QStringLiteral("State"), QStringLiteral("Local address"), QStringLiteral("Local port"),
                       QStringLiteral("Peer address"), QStringLiteral("Peer port"), QStringLiteral("Program")}, {}, shown, false};
    for (int row = 0; row < qMin(shown, ContextCollector::kMostRows); ++row) {
        const SocketEntry &e = page->model()->entryAt(page->filter()->mapToSource(page->filter()->index(row, 0)).row());
        list.rows << QStringList{e.protocol, e.state, e.localAddress, portText(e.localPort), e.peerAddress, portText(e.peerPort),
                                 e.processes.isEmpty() ? (e.hasOwner ? QStringLiteral("hidden") : QStringLiteral("none")) : e.processes.first().name};
    }
    c.tables << list;

    const QModelIndex current = page->table()->currentIndex();
    if (!current.isValid())
        return;
    const SocketEntry &e = page->model()->entryAt(page->filter()->mapToSource(current).row());
    const QString protocol = e.protocol.toUpper();
    c.selectionKind = QStringLiteral("socket");
    c.selectionName = e.localPort ? QStringLiteral("%1 port %2").arg(protocol).arg(*e.localPort) : protocol;
    pick(c, QStringLiteral("protocol"), QStringLiteral("Protocol"), r.ok(protocol));
    pick(c, QStringLiteral("state"), QStringLiteral("State"), r.ok(e.state));
    pick(c, QStringLiteral("listening"), QStringLiteral("Waiting for others"), r.ok(e.listening ? QStringLiteral("yes") : QStringLiteral("no")));
    pick(c, QStringLiteral("local"), QStringLiteral("Local address"), r.ok(e.localAddress));
    pick(c, QStringLiteral("reach"), QStringLiteral("Accepts from"),
         r.ok(isLocalOnly(e.localAddress) ? QStringLiteral("Ubuntu itself") : isAnyAddress(e.localAddress) ? QStringLiteral("every interface") : QStringLiteral("one address")));
    pick(c, QStringLiteral("port"), QStringLiteral("Local port"), e.localPort ? r.ok(*e.localPort) : r.missing(QStringLiteral("no port")));
    if (e.peerPort) {
        pick(c, QStringLiteral("peer"), QStringLiteral("Other side"), r.ok(e.peerAddress));
        pick(c, QStringLiteral("peerport"), QStringLiteral("Port of the other side"), r.ok(*e.peerPort));
    }
    QStringList programs;
    for (const SocketProcess &p : e.processes)
        programs << QStringLiteral("%1 (process %2)").arg(p.name).arg(p.pid);
    pick(c, QStringLiteral("program"), QStringLiteral("Program"),
         r.text(programs.join(QStringLiteral(", ")), e.hasOwner ? QStringLiteral("Its program is hidden, because it belongs to another user or the system.")
                                                                : QStringLiteral("No program is behind it any more, because the connection is already closed.")));
    pick(c, QStringLiteral("waiting"), QStringLiteral("Data waiting (received / to send)"), r.ok(QStringLiteral("%1 / %2 bytes").arg(e.recvQ).arg(e.sendQ)));
}

// ---- Host monitor --------------------------------------------------------------------------

void monitor(PageContext &c, const MonitorPage *page)
{
    c.limits << QStringLiteral("The monitor uses ping. A host that ignores ping shows as offline although it may work.");
    const MonitorService *service = page->service();
    const QStringList hosts = service ? service->hosts() : QStringList();
    const Reader self{QStringLiteral("the list of this page"), c.takenAt, c.takenAt};
    c.add(QStringLiteral("hosts"), QStringLiteral("Hosts in the list"), self.ok(hosts.size()));
    c.add(QStringLiteral("running"), QStringLiteral("Monitoring"), self.ok(service && service->isRunning() ? QStringLiteral("running") : QStringLiteral("stopped")));
    ContextTable list{QStringLiteral("hosts"), QStringLiteral("Hosts"),
                      {QStringLiteral("Host"), QStringLiteral("Status"), QStringLiteral("Checks"), QStringLiteral("Answered"),
                       QStringLiteral("Average"), QStringLiteral("Last message")}, {}, int(hosts.size()), false};
    for (const QString &host : hosts) {
        const HostStats *s = service->stats(host);
        if (!s)
            continue;
        if (s->lastCheck.isValid() && (!c.readAt.isValid() || s->lastCheck > c.readAt))
            c.readAt = s->lastCheck;
        const bool trouble = s->state == HostStats::State::Offline || s->state == HostStats::State::Unresolved;
        list.rows << QStringList{host, HostStats::stateName(s->state), QString::number(s->checks), QString::number(s->successes),
                                 s->avgRttMs() ? QStringLiteral("%1 ms").arg(*s->avgRttMs(), 0, 'f', 1) : QStringLiteral("Unavailable"),
                                 trouble ? s->lastError : QString()};
        if (trouble && !s->lastError.isEmpty())
            c.errors << s->lastError;
    }
    c.tables << list;

    const QModelIndex current = page->table()->currentIndex();
    const QString host = current.isValid() ? page->model()->hostAt(current.row()) : QString();
    const HostStats *s = host.isEmpty() || !service ? nullptr : service->stats(host);
    if (!s)
        return;
    const Reader r{QStringLiteral("ping -c 1"), s->lastCheck, c.takenAt};
    const QString none = QStringLiteral("no answer, so there is no time");
    c.selectionKind = QStringLiteral("host");
    c.selectionName = host;
    pick(c, QStringLiteral("status"), QStringLiteral("Status"), s->checks ? r.ok(HostStats::stateName(s->state)) : notTested());
    if (!s->checks)
        return;
    pick(c, QStringLiteral("checks"), QStringLiteral("Checks"), r.ok(s->checks));
    pick(c, QStringLiteral("answered"), QStringLiteral("Answered"), r.ok(s->successes));
    pick(c, QStringLiteral("availability"), QStringLiteral("Availability"), r.ok(QString::number(*s->availabilityPercent(), 'f', 1), QStringLiteral("%")));
    pick(c, QStringLiteral("last"), QStringLiteral("Latest answer"), r.ms(s->lastRttMs, none));
    pick(c, QStringLiteral("average"), QStringLiteral("Average"), r.ms(s->avgRttMs(), none));
    pick(c, QStringLiteral("slowest"), QStringLiteral("Slowest"), r.ms(s->maxRttMs, none));
    if (!s->lastError.isEmpty() && s->state != HostStats::State::Online)
        pick(c, QStringLiteral("message"), QStringLiteral("Message of ping"), r.ok(s->lastError));
}

// ---- Diagnostics ---------------------------------------------------------------------------

void diagnostics(PageContext &c, const DiagnosticsPage *page)
{
    static const char *const tools[] = {"ping", "trace", "dns", "port"};
    const DiagnosticTab *const tabs[] = {page->pingTab(), page->tracerouteTab(), page->dnsTab(), page->portTab()};
    const int index = qBound(0, page->tabs()->currentIndex(), 3);
    const DiagnosticTab *tab = tabs[index];
    c.part = page->tabs()->tabText(index);
    c.busy = tab->isRunning();
    c.limits << QStringLiteral("The tests start in Ubuntu inside WSL and leave through Windows.");
    c.add(QStringLiteral("tool"), QStringLiteral("Test"), Reader{QStringLiteral("this page"), c.takenAt, c.takenAt}.ok(QString::fromLatin1(tools[index])));

    const auto &shown = tab->shown();
    if (!shown) {
        c.add(QStringLiteral("result"), c.part, notTested());
        return;
    }
    QString error;
    const auto broken = [&] {
        Measurement m = failed(*shown);
        if (shown->ok()) { // it ran, but its output could not be understood
            m.state = State::Failed;
            m.error = error;
        }
        m.source = tab->commandPreview();
        c.add(QStringLiteral("result"), c.part, m);
        c.errors << m.error;
    };
    if (!shown->ok()) {
        broken();
        return;
    }
    switch (index) {
    case 0: {
        const auto p = PingResult::fromEnvelope(shown->envelope, &error);
        if (!p)
            return broken();
        const Reader r{p->command, p->collectedAt, c.takenAt};
        const QString none = QStringLiteral("no reply came back, so there is nothing to time");
        c.readAt = p->collectedAt;
        c.add(QStringLiteral("result"), QStringLiteral("Answered"), r.ok(p->reachable ? QStringLiteral("yes") : QStringLiteral("no")));
        c.add(QStringLiteral("target"), QStringLiteral("Target"), r.ok(p->target));
        c.add(QStringLiteral("address"), QStringLiteral("Address used"), r.text(p->resolvedAddress, QStringLiteral("not reported")));
        c.add(QStringLiteral("sent"), QStringLiteral("Packets sent"), r.ok(p->transmitted));
        c.add(QStringLiteral("received"), QStringLiteral("Answers"), r.ok(p->received));
        c.add(QStringLiteral("loss"), QStringLiteral("Packet loss"), r.ok(QString::number(p->lossPercent, 'g', 4), QStringLiteral("%")));
        c.add(QStringLiteral("latency"), QStringLiteral("Average time"), r.ms(p->avgMs, none));
        c.add(QStringLiteral("min"), QStringLiteral("Fastest"), r.ms(p->minMs, none));
        c.add(QStringLiteral("max"), QStringLiteral("Slowest"), r.ms(p->maxMs, none));
        c.add(QStringLiteral("jitter"), QStringLiteral("Deviation (mdev)"), r.ms(p->mdevMs, none));
        c.errors << p->icmpMessages;
        return;
    }
    case 1: {
        const auto t = TraceResult::fromEnvelope(shown->envelope, &error);
        if (!t)
            return broken();
        const Reader r{t->command, t->collectedAt, c.takenAt};
        c.readAt = t->collectedAt;
        c.add(QStringLiteral("result"), QStringLiteral("Reached"), r.ok(t->reached ? QStringLiteral("yes") : QStringLiteral("no")));
        c.add(QStringLiteral("target"), QStringLiteral("Target"), r.ok(t->target));
        c.add(QStringLiteral("hops"), QStringLiteral("Hops listed"), r.ok(t->hops.size()));
        c.add(QStringLiteral("silent"), QStringLiteral("Hops without an answer"), r.ok(t->silentHops));
        ContextTable list{QStringLiteral("hops"), QStringLiteral("Hops"), {QStringLiteral("Hop"), QStringLiteral("Address"), QStringLiteral("Time")}, {}, int(t->hops.size()), false};
        std::optional<double> last;
        for (const TraceHop &h : t->hops) {
            list.rows << QStringList{QString::number(h.hop), h.address.isEmpty() ? QStringLiteral("no answer") : h.address,
                                     h.rttMs ? QStringLiteral("%1 ms").arg(*h.rttMs, 0, 'f', 1) : QString()};
            if (h.rttMs)
                last = h.rttMs;
        }
        c.tables << list;
        if (t->reached)
            c.add(QStringLiteral("latency"), QStringLiteral("Time to the last hop"), r.ms(last, QStringLiteral("not reported")));
        c.errors << t->errors;
        return;
    }
    case 2: {
        const auto d = DnsResult::fromEnvelope(shown->envelope, &error);
        if (!d)
            return broken();
        const Reader r{d->sources.join(QStringLiteral(", ")), d->collectedAt, c.takenAt};
        const bool reverse = d->mode == QLatin1String("reverse");
        bool silent = false; // the server did not answer, or could not find out
        for (const DnsQuery &q : d->queries)
            silent |= q.status == QLatin1String("NO_ANSWER") || q.status == QLatin1String("SERVFAIL");
        c.readAt = d->collectedAt;
        c.add(QStringLiteral("result"), QStringLiteral("Found"), r.ok(d->found ? QStringLiteral("yes") : d->nxdomain ? QStringLiteral("no such name") : silent ? QStringLiteral("no answer") : QStringLiteral("no records")));
        c.add(QStringLiteral("target"), QStringLiteral("Asked for"), r.ok(d->query));
        c.add(QStringLiteral("direction"), QStringLiteral("Direction"), r.ok(reverse ? QStringLiteral("address to name") : QStringLiteral("name to address")));
        c.add(QStringLiteral("answers"), QStringLiteral("Answer"), r.text((reverse ? d->names : d->addresses).join(QStringLiteral(", ")), QStringLiteral("the answer was empty")));
        c.add(QStringLiteral("server"), QStringLiteral("DNS server asked"), r.text(d->server, QStringLiteral("not reported")));
        for (const DnsQuery &q : d->queries) {
            if (q.status == QLatin1String("SERVFAIL"))
                c.errors << QStringLiteral("SERVFAIL for the %1 question").arg(q.type);
        }
        c.errors << d->errors;
        return;
    }
    default: {
        const auto p = PortResult::fromEnvelope(shown->envelope, &error);
        if (!p)
            return broken();
        const Reader r{p->command, p->collectedAt, c.takenAt};
        c.readAt = p->collectedAt;
        c.add(QStringLiteral("result"), QStringLiteral("Port"), r.ok(p->result));
        c.add(QStringLiteral("target"), QStringLiteral("Target"), r.ok(p->target));
        c.add(QStringLiteral("port"), QStringLiteral("Port number"), r.ok(p->port));
        if (p->connectMs)
            c.add(QStringLiteral("latency"), QStringLiteral("Time to connect"), r.ms(p->connectMs, {}));
        return;
    }
    }
}

// ---- Speed test ------------------------------------------------------------------------------

void speedTest(PageContext &c, const SpeedTestPage *page)
{
    noteStatePanel(c, page->statePanel(), page);
    c.busy |= page->isRunning();
    c.limits << QStringLiteral("Measured from Ubuntu over one connection. A browser test with several connections can show more.");
    const auto &s = page->shown();
    if (!s) {
        c.add(QStringLiteral("download"), QStringLiteral("Download"), notTested());
        c.add(QStringLiteral("upload"), QStringLiteral("Upload"), notTested());
        c.add(QStringLiteral("latency"), QStringLiteral("Latency"), notTested());
        return;
    }
    const Reader r{QStringLiteral("curl, server %1").arg(s->serverText()), s->time, c.takenAt, Report::kSpeedFreshSeconds};
    c.readAt = s->time;
    const auto transfer = [&](const std::optional<SpeedTransfer> &t, const QString &phase, const QString &label) {
        if (!t) {
            Measurement m = r.missing(s->errorFor(phase).isEmpty() ? QStringLiteral("no figure was measured") : s->errorFor(phase));
            m.state = State::Failed;
            c.add(phase, label, m);
            c.errors << m.error;
            return;
        }
        c.add(phase, label, r.ok(QString::number(t->mbps, 'f', 1), QStringLiteral("Mbps")));
        c.add(phase + QStringLiteral("amount"), label + QStringLiteral(" data"), r.ok(NetFormat::bytes(t->bytes)));
        c.add(phase + QStringLiteral("seconds"), label + QStringLiteral(" duration"), r.ok(QString::number(t->seconds, 'f', 2), QStringLiteral("s")));
    };
    transfer(s->download, QStringLiteral("download"), QStringLiteral("Download"));
    transfer(s->upload, QStringLiteral("upload"), QStringLiteral("Upload"));
    c.add(QStringLiteral("latency"), QStringLiteral("Latency"), r.ms(s->latencyMs, QStringLiteral("not measured in this test")));
}

// ---- Packets -----------------------------------------------------------------------------------

QList<QStringList> ranked(const QMap<QString, int> &counts)
{
    QList<std::pair<QString, int>> list;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        list << std::pair{it.key(), it.value()};
    std::stable_sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    QList<QStringList> rows;
    for (const auto &[name, n] : std::as_const(list))
        rows << QStringList{name, QString::number(n)};
    return rows;
}

void packets(PageContext &c, const PacketPage *page)
{
    if (!page->isLive())
        noteStatePanel(c, page->statePanel(), page);
    c.errors << page->problemText();
    c.busy = page->isLive();
    c.limits << QStringLiteral("A capture sees only the traffic of Ubuntu in WSL, not that of Windows programs or other devices.");
    const QList<PacketSummary> &list = page->model()->packets();
    const Reader self{QStringLiteral("this page"), c.takenAt, c.takenAt};
    const QString applied = page->appliedFilter(), typed = page->displayFilter()->text().trimmed();
    c.add(QStringLiteral("filter"), QStringLiteral("Display filter in use"), self.text(applied, QStringLiteral("no filter")));
    if (typed != applied)
        c.add(QStringLiteral("typedfilter"), QStringLiteral("Typed but not applied"), self.text(typed, QStringLiteral("empty")));
    if (list.isEmpty()) {
        c.add(QStringLiteral("count"), QStringLiteral("Packets in the list"), applied.isEmpty() ? notTested() : self.ok(0));
        return;
    }
    const auto timeOf = [](const PacketSummary &p) { return QDateTime::fromMSecsSinceEpoch(qint64(p.timeEpoch * 1000), QTimeZone::UTC); };
    Reader r{QStringLiteral("tshark"), timeOf(list.last()), c.takenAt, std::numeric_limits<int>::max()}; // a recording does not go stale
    c.readAt = r.at;
    QMap<QString, int> kinds, names;
    int resets = 0;
    for (const PacketSummary &p : list) {
        ++kinds[p.protocol];
        if (!p.name.isEmpty())
            ++names[p.name];
        resets += p.tcpFlags.contains(QLatin1String("RST"));
    }
    c.add(QStringLiteral("count"), QStringLiteral("Packets in the list"), r.ok(list.size()));
    c.add(QStringLiteral("status"), QStringLiteral("List"), r.ok(page->statusText()));
    c.add(QStringLiteral("span"), QStringLiteral("Time from first to last"), r.ok(QString::number(list.last().timeEpoch - list.first().timeEpoch, 'f', 1), QStringLiteral("s")));
    c.add(QStringLiteral("resets"), QStringLiteral("TCP resets"), r.ok(resets));
    const QList<QStringList> byKind = ranked(kinds), byName = ranked(names);
    c.tables << ContextTable{QStringLiteral("protocols"), QStringLiteral("Protocols"), {QStringLiteral("Protocol"), QStringLiteral("Packets")}, byKind.mid(0, 12), int(byKind.size()), false};
    if (!byName.isEmpty())
        c.tables << ContextTable{QStringLiteral("names"), QStringLiteral("Names in the packets"), {QStringLiteral("Name"), QStringLiteral("Packets")}, byName.mid(0, 12), int(byName.size()), true};

    const QModelIndex current = page->table()->currentIndex();
    if (!current.isValid() || current.row() >= list.size())
        return;
    const PacketSummary &p = page->model()->packetAt(current.row());
    r.at = timeOf(p);
    c.selectionKind = QStringLiteral("packet");
    c.selectionName = QStringLiteral("packet %1").arg(p.number);
    pick(c, QStringLiteral("protocol"), QStringLiteral("Protocol"), r.ok(p.protocol));
    pick(c, QStringLiteral("from"), QStringLiteral("From"), r.text(p.source, QStringLiteral("not in this packet")), true);
    pick(c, QStringLiteral("to"), QStringLiteral("To"), r.text(p.destination, QStringLiteral("not in this packet")), true);
    if (p.sourcePort)
        pick(c, QStringLiteral("fromport"), QStringLiteral("Source port"), r.ok(*p.sourcePort));
    if (p.destinationPort)
        pick(c, QStringLiteral("toport"), QStringLiteral("Destination port"), r.ok(*p.destinationPort));
    pick(c, QStringLiteral("length"), QStringLiteral("Size"), r.ok(p.length, QStringLiteral("bytes")));
    if (!p.tcpFlags.isEmpty())
        pick(c, QStringLiteral("flags"), QStringLiteral("TCP flags"), r.ok(p.tcpFlags));
    if (!p.name.isEmpty())
        pick(c, QStringLiteral("name"), QStringLiteral("Name in it"), r.ok(p.name), true);
    pick(c, QStringLiteral("info"), QStringLiteral("TShark's summary"), r.text(p.info, QStringLiteral("none")), true);
    QStringList layers;
    for (int i = 0; i < page->tree()->topLevelItemCount(); ++i)
        layers << page->tree()->topLevelItem(i)->text(0);
    if (!layers.isEmpty())
        pick(c, QStringLiteral("layers"), QStringLiteral("Decoded layers"), r.ok(layers.join(QStringLiteral("\n"))), true);
}

// ---- Topology -----------------------------------------------------------------------------------

void topology(PageContext &c, const TopologyPage *page)
{
    using namespace Topo;
    c.origin = PageContext::Origin::Simulation;
    c.readAt = c.takenAt;
    c.limits << QStringLiteral("This network exists only in the drawing. It says nothing about the real network of this PC and has no real times.");
    const Network &n = page->network();
    const Reader r{QStringLiteral("simulation"), c.takenAt, c.takenAt};
    int off = 0;
    for (const Link &l : n.links())
        off += !l.up;
    c.add(QStringLiteral("devices"), QStringLiteral("Devices"), r.ok(n.devices().size()));
    c.add(QStringLiteral("cables"), QStringLiteral("Cables"), r.ok(n.links().size()));
    c.add(QStringLiteral("cablesoff"), QStringLiteral("Cables switched off"), r.ok(off));
    const auto addressOf = [](const Interface &i) { return i.ip ? QStringLiteral("%1/%2").arg(ipText(*i.ip)).arg(i.prefix) : QString(); };
    ContextTable list{QStringLiteral("devices"), QStringLiteral("Devices"),
                      {QStringLiteral("Name"), QStringLiteral("Type"), QStringLiteral("Addresses"), QStringLiteral("Default gateway")}, {}, int(n.devices().size()), false};
    for (const Device &d : n.devices().mid(0, ContextCollector::kMostRows)) {
        QStringList addresses;
        for (const Interface &i : d.ports) {
            if (i.ip)
                addresses << addressOf(i);
        }
        list.rows << QStringList{d.name, typeName(d.type), addresses.join(QStringLiteral(", ")), d.gateway ? ipText(*d.gateway) : QString()};
    }
    c.tables << list;
    const QList<Problem> problems = Simulator::check(n);
    ContextTable found{QStringLiteral("problems"), QStringLiteral("Found in the settings"), {QStringLiteral("Severity"), QStringLiteral("Problem")}, {}, int(problems.size()), false};
    for (const Problem &p : problems) {
        found.rows << QStringList{p.severity == Problem::Severity::Error ? QStringLiteral("error")
                                  : p.severity == Problem::Severity::Warning ? QStringLiteral("warning") : QStringLiteral("note"), p.text};
    }
    c.tables << found;
    if (!page->resultText().isEmpty())
        c.add(QStringLiteral("ping"), page->resultIsFailure() ? QStringLiteral("Last message (a problem)") : QStringLiteral("Last message"), r.ok(page->resultText()));

    if (const Device *d = n.device(page->view()->selectedDevice())) {
        QStringList ports, neighbours, own;
        for (int i = 0; i < d->ports.size(); ++i) {
            if (d->ports.at(i).ip)
                ports << QStringLiteral("%1 %2").arg(d->ports.at(i).name, addressOf(d->ports.at(i)));
            const Link *l = n.linkAt(d->id, i);
            if (const Device *o = l ? n.device(l->other(d->id)) : nullptr)
                neighbours << o->name + (l->up ? QString() : QStringLiteral(" (cable off)"));
        }
        for (const Problem &p : problems) {
            if (p.device == d->id || p.other == d->id)
                own << p.text;
        }
        c.selectionKind = QStringLiteral("device");
        c.selectionName = d->name;
        pick(c, QStringLiteral("type"), QStringLiteral("Type"), r.ok(typeName(d->type)));
        pick(c, QStringLiteral("ports"), QStringLiteral("Addresses"),
             r.text(ports.join(QStringLiteral(", ")), d->type == DeviceType::Switch ? QStringLiteral("a switch needs none") : QStringLiteral("none set")));
        pick(c, QStringLiteral("neighbours"), QStringLiteral("Connected to"), r.text(neighbours.join(QStringLiteral(", ")), QStringLiteral("nothing")));
        if (d->isHost())
            pick(c, QStringLiteral("gateway"), QStringLiteral("Default gateway"), r.text(d->gateway ? ipText(*d->gateway) : QString(), QStringLiteral("none set")));
        if (d->type == DeviceType::Router)
            pick(c, QStringLiteral("routes"), QStringLiteral("Routes"), r.text(routesText(d->routes), QStringLiteral("only the networks at its own ports")));
        if (!own.isEmpty())
            pick(c, QStringLiteral("problems"), QStringLiteral("Problems"), r.ok(own.join(QStringLiteral("\n"))));
        return;
    }
    const Link *l = n.link(page->view()->selectedLink());
    const Device *a = l ? n.device(l->a) : nullptr, *b = l ? n.device(l->b) : nullptr;
    if (a && b) {
        c.selectionKind = QStringLiteral("cable");
        c.selectionName = QStringLiteral("the cable %1 – %2").arg(a->name, b->name);
        pick(c, QStringLiteral("ends"), QStringLiteral("Connects"),
             r.ok(QStringLiteral("%1 %2 and %3 %4").arg(a->name, a->ports.at(l->portA).name, b->name, b->ports.at(l->portB).name)));
        pick(c, QStringLiteral("up"), QStringLiteral("Switched on"), r.ok(l->up ? QStringLiteral("yes") : QStringLiteral("no")));
    }
}

// ---- Reports -------------------------------------------------------------------------------------

void reports(PageContext &c, const ReportsPage *page)
{
    const Report &report = page->report();
    c.readAt = report.createdAt;
    c.limits << QStringLiteral("The report contains only what was measured since NetAssay was started, and the last speed test.");
    ContextTable values{QStringLiteral("values"), QStringLiteral("Values"), {QStringLiteral("Section"), QStringLiteral("Name"), QStringLiteral("Value")}, {}, 0, true};
    for (const ReportSection &s : report.sections) {
        Measurement m;
        m.state = s.state;
        m.collectedAt = s.collectedAt;
        m.source = s.sources.join(QStringLiteral(", "));
        m.error = s.message;
        if (s.state == State::Ok || s.state == State::Stale)
            m.value = s.facts.isEmpty() ? QStringLiteral("has results") : QStringLiteral("%1: %2").arg(s.facts.first().first, s.facts.first().second);
        c.add(s.id, s.title, m).personal = s.id == QLatin1String("system");
        if (s.state == State::Failed)
            c.errors << s.message;
        for (const auto &[key, value] : s.facts)
            values.rows << QStringList{s.title, key, value};
        for (const ReportTable &t : s.tables)
            c.tables << ContextTable{s.id, QStringLiteral("%1: %2").arg(s.title, t.title), t.columns, t.rows.mid(0, ContextCollector::kMostRows), int(t.rows.size()), true};
    }
    values.total = int(values.rows.size());
    c.tables << values;
}

// ---- Utilities -----------------------------------------------------------------------------------

using Names = std::initializer_list<std::pair<const char *, const char *>>;

void utilities(PageContext &c, const UtilitiesPage *page)
{
    const int index = page->tabs()->currentIndex();
    const Reader self{QStringLiteral("this PC"), c.takenAt, c.takenAt};
    c.part = page->tabs()->tabText(index);
    c.origin = PageContext::Origin::ThisPc;
    c.readAt = c.takenAt;
    if (index == 0) {
        c.add(QStringLiteral("time"), QStringLiteral("Time"), self.ok(page->timeText()));
    } else if (index == 1) {
        c.origin = PageContext::Origin::Ubuntu;
        c.limits << QStringLiteral("These are the values of Ubuntu in WSL. Memory and disk are what WSL was given, not everything this PC has.");
        if (page->systemStatus().startsWith(QLatin1String("Reading failed")))
            c.errors << page->systemStatus();
        const auto &s = page->systemInfo();
        c.readAt = s ? s->collectedAt : QDateTime();
        if (!s) {
            c.add(QStringLiteral("os"), QStringLiteral("Operating system"), notTested());
            return;
        }
        const Reader r{s->sources.join(QStringLiteral(", ")), s->collectedAt, c.takenAt};
        for (const auto &[id, label] : Names{{"os", "Operating system"}, {"kernel", "Kernel"}, {"host", "Hostname"}, {"cpu", "Processor"},
                                             {"memory", "Memory"}, {"uptime", "Uptime"}}) {
            const QString value = page->systemValue(QString::fromLatin1(label));
            c.add(QString::fromLatin1(id), QString::fromLatin1(label), value == QLatin1String("Unavailable") ? r.missing(QStringLiteral("could not be read")) : r.text(value, QStringLiteral("could not be read")))
                .personal = qstrcmp(id, "host") == 0;
        }
        if (s->memoryTotal && s->memoryUsed && *s->memoryTotal > 0)
            c.add(QStringLiteral("memoryshare"), QStringLiteral("Memory in use"), r.ok(QString::number(100.0 * *s->memoryUsed / *s->memoryTotal, 'f', 0), QStringLiteral("%")));
        c.errors << s->notes;
    } else if (index == 2) {
        c.origin = PageContext::Origin::Ubuntu;
        // Without a result the line under the fields only says what to do.
        const QString status = page->compareStatus();
        c.add(QStringLiteral("comparison"), QStringLiteral("Comparison"),
              status.isEmpty() || status.startsWith(QLatin1String("Choose two files")) ? notTested() : self.ok(status));
        if (!c.knows(QStringLiteral("comparison")))
            c.readAt = {};
    } else {
        c.origin = PageContext::Origin::Calculation;
        const SubnetPanel *s = page->subnet();
        if (s->value(QStringLiteral("Network")).isEmpty()) {
            c.errors << s->problemText();
            c.add(QStringLiteral("network"), QStringLiteral("Network"), self.missing(s->problemText()));
            return;
        }
        c.add(QStringLiteral("input"), QStringLiteral("Address"), self.ok(s->input()->text().trimmed()));
        for (const auto &[id, key] : Names{{"network", "Network"}, {"mask", "Subnet mask"}, {"first", "First device"}, {"last", "Last device"},
                                           {"broadcast", "Broadcast"}, {"usable", "Usable addresses"}, {"kind", "Kind"}})
            c.add(QString::fromLatin1(id), QString::fromLatin1(key), self.ok(s->value(QString::fromLatin1(key))));
    }
}

} // namespace

PageContext ContextCollector::collect(const QString &pageId, QWidget *page, const QDateTime &now)
{
    PageContext c;
    c.page = pageId;
    c.takenAt = now;
    const int index = PageRegistry::indexOf(pageId);
    c.title = index >= 0 ? PageRegistry::pages().at(index).title : pageId;

    if (const auto *dashboardPage = qobject_cast<DashboardPage *>(page))
        dashboard(c, dashboardPage);
    else if (const auto *networkPage = qobject_cast<NetworkPage *>(page))
        network(c, networkPage);
    else if (const auto *connectionsPage = qobject_cast<ConnectionsPage *>(page))
        connections(c, connectionsPage);
    else if (const auto *monitorPage = qobject_cast<MonitorPage *>(page))
        monitor(c, monitorPage);
    else if (const auto *diagnosticsPage = qobject_cast<DiagnosticsPage *>(page))
        diagnostics(c, diagnosticsPage);
    else if (const auto *speedPage = qobject_cast<SpeedTestPage *>(page))
        speedTest(c, speedPage);
    else if (const auto *packetPage = qobject_cast<PacketPage *>(page))
        packets(c, packetPage);
    else if (const auto *topologyPage = qobject_cast<TopologyPage *>(page))
        topology(c, topologyPage);
    else if (const auto *reportsPage = qobject_cast<ReportsPage *>(page))
        reports(c, reportsPage);
    else if (const auto *utilitiesPage = qobject_cast<UtilitiesPage *>(page))
        utilities(c, utilitiesPage);
    c.errors.removeAll(QString());
    c.errors.removeDuplicates();
    return c;
}
