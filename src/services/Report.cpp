#include "services/Report.h"

#include "core/AppInfo.h"
#include "services/ConnectionsService.h"
#include "services/DiagnosticsService.h"
#include "services/NetworkService.h"
#include "services/SessionRecord.h"
#include "services/UtilitiesService.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QBuffer>
#include <QFont>
#include <QLocale>
#include <QPageSize>
#include <QPdfWriter>
#include <QTextDocument>
#include <QRegularExpression>

#include <functional>

namespace {

using State = MeasurementState;

const QLocale kEnglish(QLocale::English, QLocale::UnitedKingdom);

QString local(const QDateTime &t)
{
    return t.isValid() ? t.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QStringLiteral("unknown");
}
QString orNone(const QString &s) { return s.isEmpty() ? QStringLiteral("none") : s; }
QString count(qint64 n) { return kEnglish.toString(n); }
QString binary(qint64 n) { return kEnglish.formattedDataSize(n, 1, QLocale::DataSizeIecFormat); }
QString ms(const std::optional<double> &v)
{
    // Short times keep their digits: 0.04 ms must not turn into "0.0 ms".
    return v ? QStringLiteral("%1 ms").arg(*v, 0, 'f', *v < 1 ? 3 : 1) : QStringLiteral("no reply");
}

// Fills state, time, sources and message from the newest results of a script.
// Returns the data to show, if there is any.
std::optional<QJsonObject> takeOver(ReportSection &s, const SessionRecord::Entry &e, const QDateTime &now, const QString &where)
{
    if (!e.good && !e.failed) {
        s.message = QStringLiteral("Not tested in this session. %1").arg(where);
        return std::nullopt;
    }
    if (!e.good) {
        const bool unavailable = e.failed->exitCode == 3 || e.failed->exitCode == 4; // tool or permission missing
        s.state = unavailable ? State::Unavailable : State::Failed;
        s.collectedAt = e.failed->finishedAt;
        s.message = e.failed->message;
        return std::nullopt;
    }
    const QJsonObject envelope = e.good->envelope;
    s.collectedAt = QDateTime::fromString(envelope.value(QStringLiteral("collected_at")).toString(), Qt::ISODate);
    s.state = s.collectedAt.secsTo(now) > Report::kFreshSeconds ? State::Stale : State::Ok;
    for (const QJsonValue &v : envelope.value(QStringLiteral("sources")).toArray())
        s.sources << v.toString();
    for (const QJsonValue &v : envelope.value(QStringLiteral("errors")).toArray())
        s.notes << QStringLiteral("Incomplete: %1").arg(v.toObject().value(QStringLiteral("message")).toString());
    if (e.failed) {
        s.state = State::Stale;
        s.message = QStringLiteral("A newer attempt at %1 failed (%2). The values below are from before.")
                        .arg(local(e.failed->finishedAt), e.failed->message);
    }
    return envelope;
}

ReportSection make(const char *id, const char *title)
{
    ReportSection s;
    s.id = QString::fromLatin1(id);
    s.title = QString::fromLatin1(title);
    return s;
}

// A result that was good but could not be understood is an error, not an empty section.
void unreadable(ReportSection &s, const QString &error)
{
    s.state = State::Failed;
    s.message = QStringLiteral("The recorded result could not be read: %1").arg(error);
}

} // namespace

Report Report::build(const SessionRecord &record, const QDateTime &now)
{
    Report r;
    r.createdAt = now;
    r.sessionStartedAt = record.startedAt();
    r.appVersion = AppInfo::version();
    r.distro = record.distro();
    QString error;

    const auto keepRaw = [&r](const QString &script, const SessionRecord::Entry &e) {
        if (e.good)
            r.raw.insert(script, e.good->envelope);
    };

    // 1. System
    {
        ReportSection s = make("system", "System information");
        const auto entry = record.latest(QStringLiteral("utilities/system_info.sh"));
        keepRaw(QStringLiteral("system_info"), entry);
        if (const auto envelope = takeOver(s, entry, now, QStringLiteral("Open Utilities, System information."))) {
            if (const auto i = SystemInfo::fromEnvelope(*envelope, &error)) {
                const auto text = [](const QString &t) { return t.isEmpty() ? QStringLiteral("Unavailable") : t; };
                s.facts << std::pair{QStringLiteral("Operating system"), text(i->os)}
                        << std::pair{QStringLiteral("Kernel"), text(i->kernel)}
                        << std::pair{QStringLiteral("Hostname"), text(i->hostname)}
                        << std::pair{QStringLiteral("Processor"), text(i->cpuModel)}
                        << std::pair{QStringLiteral("Logical processors"), i->logicalCpus ? QString::number(*i->logicalCpus) : text({})}
                        << std::pair{QStringLiteral("Memory"), i->memoryTotal && i->memoryUsed
                                                                   ? QStringLiteral("%1 used of %2").arg(binary(*i->memoryUsed), binary(*i->memoryTotal))
                                                                   : text({})};
                for (const SystemInfo::Disk &d : i->disks)
                    s.facts << std::pair{QStringLiteral("Disk %1").arg(d.path), QStringLiteral("%1 used of %2").arg(binary(d.used), binary(d.total))};
                s.facts << std::pair{QStringLiteral("Running since"), text(i->upSince)};
                s.notes << QStringLiteral("These values describe Ubuntu in WSL, not Windows.");
            } else {
                unreadable(s, error);
            }
        }
        r.sections << s;
    }

    // 2-5 and 9 come from one script run.
    const auto netEntry = record.latest(QStringLiteral("network/interfaces.sh"));
    keepRaw(QStringLiteral("network"), netEntry);
    const auto network = [&](const char *id, const char *title, const QStringList &commands, const std::function<void(ReportSection &, const NetworkSnapshot &)> &fill) {
        ReportSection s = make(id, title);
        if (const auto envelope = takeOver(s, netEntry, now, QStringLiteral("Open the Network page."))) {
            s.sources.removeIf([&commands](const QString &source) { return !commands.contains(source); });
            if (const auto n = NetworkSnapshot::fromEnvelope(*envelope, &error))
                fill(s, *n);
            else
                unreadable(s, error);
        }
        return s;
    };

    r.sections << network("interfaces", "Network interfaces", {QStringLiteral("ip -j addr"), QStringLiteral("ip -j -s link")}, [](ReportSection &s, const NetworkSnapshot &n) {
        ReportTable t{{}, {QStringLiteral("Name"), QStringLiteral("State"), QStringLiteral("MAC address"), QStringLiteral("MTU")}, {}};
        for (const NetInterface &i : n.interfaces)
            t.rows << QStringList{i.name, i.operstate, orNone(i.mac), QString::number(i.mtu)};
        s.tables << t;
    });
    r.sections << network("ip", "IP configuration", {QStringLiteral("ip -j addr")}, [](ReportSection &s, const NetworkSnapshot &n) {
        ReportTable v4{QStringLiteral("IPv4"), {QStringLiteral("Interface"), QStringLiteral("Address"), QStringLiteral("Subnet mask"),
                                                QStringLiteral("Network"), QStringLiteral("Broadcast")}, {}};
        ReportTable v6{QStringLiteral("IPv6"), {QStringLiteral("Interface"), QStringLiteral("Address"), QStringLiteral("Scope")}, {}};
        for (const NetInterface &i : n.interfaces) {
            for (const Ipv4Address &a : i.ipv4)
                v4.rows << QStringList{i.name, a.cidr, a.netmask, a.network, orNone(a.broadcast)};
            for (const Ipv6Address &a : i.ipv6)
                v6.rows << QStringList{i.name, a.cidr, a.scope};
        }
        s.tables << v4 << v6;
        s.notes << QStringLiteral("With NAT networking these are private addresses inside WSL, not the address of your Wi-Fi.");
    });
    r.sections << network("gateway", "Gateway", {QStringLiteral("ip -j route"), QStringLiteral("ip -j -6 route")}, [](ReportSection &s, const NetworkSnapshot &n) {
        const auto via = [](const QString &gateway, const QString &dev) {
            return gateway.isEmpty() ? QStringLiteral("none") : dev.isEmpty() ? gateway : QStringLiteral("%1 through %2").arg(gateway, dev);
        };
        s.facts << std::pair{QStringLiteral("IPv4 default gateway"), via(n.gateway4, n.gateway4Dev)}
                << std::pair{QStringLiteral("IPv6 default gateway"), via(n.gateway6, n.gateway6Dev)};
        ReportTable t{QStringLiteral("Routes"), {QStringLiteral("Destination"), QStringLiteral("Gateway"), QStringLiteral("Interface")}, {}};
        for (const Route &route : n.routes)
            t.rows << QStringList{route.dst, orNone(route.gateway), route.dev};
        s.tables << t;
    });
    r.sections << network("dns", "DNS configuration", {QStringLiteral("cat /etc/resolv.conf")}, [](ReportSection &s, const NetworkSnapshot &n) {
        if (!n.dnsKnown) {
            s.state = State::Unavailable;
            s.message = QStringLiteral("The DNS settings could not be read.");
            return;
        }
        s.facts << std::pair{QStringLiteral("DNS servers"), orNone(n.nameservers.join(QStringLiteral(", ")))}
                << std::pair{QStringLiteral("Search domains"), orNone(n.searchDomains.join(QStringLiteral(", ")))};
        if (n.dnsGeneratedByWsl)
            s.notes << QStringLiteral("WSL generates this setting and passes the questions on to Windows.");
    });

    // 6. Connectivity tests
    {
        ReportSection s = make("connectivity", "Connectivity tests");
        ReportTable pings{QStringLiteral("Ping"), {QStringLiteral("Time"), QStringLiteral("Target"), QStringLiteral("Replies"),
                                                   QStringLiteral("Loss"), QStringLiteral("Minimum"), QStringLiteral("Average"),
                                                   QStringLiteral("Maximum"), QStringLiteral("Result")}, {}};
        ReportTable traces{QStringLiteral("Traceroute"), {QStringLiteral("Time"), QStringLiteral("Target"), QStringLiteral("Hops answered"),
                                                          QStringLiteral("Hops silent"), QStringLiteral("Result")}, {}};
        ReportTable lookups{QStringLiteral("DNS lookup"), {QStringLiteral("Time"), QStringLiteral("Query"), QStringLiteral("Server"),
                                                           QStringLiteral("Answer")}, {}};
        ReportTable ports{QStringLiteral("Port check"), {QStringLiteral("Time"), QStringLiteral("Host"), QStringLiteral("Port"), QStringLiteral("Result")}, {}};
        ReportTable webs{QStringLiteral("Website check"), {QStringLiteral("Time"), QStringLiteral("Website"), QStringLiteral("HTTP status"), QStringLiteral("Duration"), QStringLiteral("Page")}, {}};
        QJsonArray raw;
        bool anyGood = false;
        const QString dash = QStringLiteral("-");
        for (const ScriptResult &t : record.tests()) {
            const QString time = local(t.finishedAt);
            const QString failure = QStringLiteral("Failed: %1").arg(t.message);
            if (t.ok()) {
                anyGood = true;
                raw << t.envelope;
            }
            if (t.script == QLatin1String("diagnostics/ping.sh")) {
                const auto p = t.ok() ? PingResult::fromEnvelope(t.envelope, &error) : std::nullopt;
                if (p) {
                    pings.rows << QStringList{time, p->target, QStringLiteral("%1 of %2").arg(p->received).arg(p->transmitted),
                                              QStringLiteral("%1 %").arg(p->lossPercent), p->minMs ? ms(p->minMs) : dash,
                                              p->avgMs ? ms(p->avgMs) : dash, p->maxMs ? ms(p->maxMs) : dash,
                                              p->reachable ? QStringLiteral("Reachable") : QStringLiteral("No reply")};
                    if (!s.sources.contains(p->command))
                        s.sources << p->command;
                } else {
                    pings.rows << QStringList{time, t.args.value(0), dash, dash, dash, dash, dash, failure};
                }
            } else if (t.script == QLatin1String("diagnostics/traceroute.sh")) {
                const auto p = t.ok() ? TraceResult::fromEnvelope(t.envelope, &error) : std::nullopt;
                if (p) {
                    traces.rows << QStringList{time, p->target, QString::number(p->answeredHops), QString::number(p->silentHops),
                                               p->reached ? QStringLiteral("Destination reached") : QStringLiteral("Destination did not answer")};
                    if (!s.sources.contains(p->command))
                        s.sources << p->command;
                } else {
                    traces.rows << QStringList{time, t.args.value(0), dash, dash, failure};
                }
            } else if (t.script == QLatin1String("diagnostics/port_check.sh")) {
                const auto p = t.ok() ? PortResult::fromEnvelope(t.envelope, &error) : std::nullopt;
                ports.rows << QStringList{time, t.args.value(0), t.args.value(1),
                                          !p                ? failure
                                          : p->connectMs    ? QStringLiteral("Open, %1").arg(ms(p->connectMs))
                                          : p->result == QLatin1String("closed") ? QStringLiteral("Closed")
                                                                                 : QStringLiteral("No answer")};
                if (p && !s.sources.contains(p->command))
                    s.sources << p->command;
            } else if (t.script == QLatin1String("diagnostics/web_check.sh")) {
                const auto p = t.ok() ? WebResult::fromEnvelope(t.envelope, &error) : std::nullopt;
                webs.rows << QStringList{time, t.args.value(0), p && p->status ? QString::number(p->status) : dash, p && p->timeMs ? ms(p->timeMs) : dash,
                                         !p ? failure : p->status ? (p->title.isEmpty() ? QStringLiteral("Answered") : p->title) : QStringLiteral("No answer: %1").arg(p->reason)};
                for (const QString &source : p ? p->sources : QStringList()) {
                    if (!s.sources.contains(source))
                        s.sources << source;
                }
            } else if (t.script == QLatin1String("diagnostics/dns_lookup.sh")) {
                const auto d = t.ok() ? DnsResult::fromEnvelope(t.envelope, &error) : std::nullopt;
                if (d) {
                    const QStringList found = d->mode == QLatin1String("reverse") ? d->names : d->addresses;
                    lookups.rows << QStringList{time, d->query, d->server,
                                                d->nxdomain ? QStringLiteral("The name does not exist")
                                                            : found.isEmpty() ? QStringLiteral("No answer") : found.join(QStringLiteral(", "))};
                    for (const QString &source : d->sources) {
                        if (!s.sources.contains(source))
                            s.sources << source;
                    }
                } else {
                    lookups.rows << QStringList{time, t.args.value(1), dash, failure};
                }
            }
            s.collectedAt = t.finishedAt;
        }
        for (const ReportTable &t : {pings, traces, lookups, ports, webs}) {
            if (!t.rows.isEmpty())
                s.tables << t;
            else
                s.notes << QStringLiteral("%1: not tested in this session.").arg(t.title);
        }
        if (record.tests().isEmpty()) {
            s.message = QStringLiteral("Not tested in this session. Open the Diagnostics page.");
            s.notes.clear();
        } else {
            s.state = anyGood ? State::Ok : State::Failed;
            if (!anyGood)
                s.message = QStringLiteral("Every test failed; the reasons are in the table.");
            if (!raw.isEmpty())
                r.raw.insert(QStringLiteral("connectivity"), raw);
        }
        r.sections << s;
    }

    // 7. Host monitoring
    {
        ReportSection s = make("monitoring", "Host monitoring");
        ReportTable t{{}, {QStringLiteral("Host"), QStringLiteral("State"), QStringLiteral("Checks"), QStringLiteral("Availability"),
                           QStringLiteral("Average"), QStringLiteral("Minimum"), QStringLiteral("Maximum"), QStringLiteral("Last check")}, {}};
        QJsonArray raw;
        for (const HostStats &h : record.monitoredHosts()) {
            t.rows << QStringList{h.host, HostStats::stateName(h.state), QString::number(h.checks),
                                  h.availabilityPercent() ? QStringLiteral("%1 %").arg(*h.availabilityPercent(), 0, 'f', 1) : QStringLiteral("-"),
                                  ms(h.avgRttMs()), ms(h.minRttMs), ms(h.maxRttMs), local(h.lastCheck)};
            s.collectedAt = qMax(s.collectedAt, h.lastCheck);
            const auto number = [](const std::optional<double> &v) { return v ? QJsonValue(*v) : QJsonValue(); };
            raw << QJsonObject{{QStringLiteral("host"), h.host}, {QStringLiteral("checks"), h.checks},
                               {QStringLiteral("successes"), h.successes}, {QStringLiteral("avg_ms"), number(h.avgRttMs())},
                               {QStringLiteral("min_ms"), number(h.minRttMs)}, {QStringLiteral("max_ms"), number(h.maxRttMs)}};
        }
        if (t.rows.isEmpty()) {
            s.message = QStringLiteral("No host was monitored in this session. Open the Host monitor page.");
        } else {
            s.state = s.collectedAt.secsTo(now) > kFreshSeconds ? State::Stale : State::Ok;
            s.sources << QStringLiteral("ping -n -c 1 (backend/monitoring/monitor.sh)");
            s.tables << t;
            r.raw.insert(QStringLiteral("monitoring"), raw);
        }
        r.sections << s;
    }

    // 8. Listening ports
    {
        ReportSection s = make("ports", "Listening ports");
        const auto entry = record.latest(QStringLiteral("connections/sockets.sh"));
        keepRaw(QStringLiteral("sockets"), entry);
        if (const auto envelope = takeOver(s, entry, now, QStringLiteral("Open the Connections page."))) {
            if (const auto n = SocketSnapshot::fromEnvelope(*envelope, &error)) {
                ReportTable t{{}, {QStringLiteral("Protocol"), QStringLiteral("Address"), QStringLiteral("Port"), QStringLiteral("Program")}, {}};
                for (const SocketEntry &e : n->sockets) {
                    if (!e.listening)
                        continue;
                    QStringList programs;
                    for (const SocketProcess &p : e.processes)
                        programs << QStringLiteral("%1 (%2)").arg(p.name).arg(p.pid);
                    t.rows << QStringList{e.protocol, e.localAddress, e.localPort ? QString::number(*e.localPort) : QStringLiteral("-"),
                                          programs.isEmpty() ? QStringLiteral("hidden (other user)") : programs.join(QStringLiteral(", "))};
                }
                s.facts << std::pair{QStringLiteral("Listening TCP sockets"), QString::number(n->listeningTcp)}
                        << std::pair{QStringLiteral("Listening UDP sockets"), QString::number(n->listeningUdp)}
                        << std::pair{QStringLiteral("Established connections"), QString::number(n->established)};
                s.tables << t;
                s.notes << QStringLiteral("These are the ports of Ubuntu in WSL, not those of Windows.");
            } else {
                unreadable(s, error);
            }
        }
        r.sections << s;
    }

    // 9. Statistics
    r.sections << network("statistics", "Network statistics", {QStringLiteral("ip -j -s link")}, [](ReportSection &s, const NetworkSnapshot &n) {
        ReportTable t{{}, {QStringLiteral("Interface"), QStringLiteral("Received bytes"), QStringLiteral("Received packets"),
                           QStringLiteral("Receive errors"), QStringLiteral("Sent bytes"), QStringLiteral("Sent packets"),
                           QStringLiteral("Send errors")}, {}};
        for (const NetInterface &i : n.interfaces) {
            if (i.stats)
                t.rows << QStringList{i.name, count(i.stats->rxBytes), count(i.stats->rxPackets), count(i.stats->rxErrors),
                                      count(i.stats->txBytes), count(i.stats->txPackets), count(i.stats->txErrors)};
            else
                t.rows << (QStringList{i.name} + QStringList(6, QStringLiteral("Unavailable")));
        }
        s.tables << t;
        s.notes << QStringLiteral("Counted since WSL started.");
    });

    // 10. Speed test
    {
        ReportSection s = make("speed", "Speed test");
        if (const auto t = record.speedTest()) {
            s.collectedAt = t->time;
            s.state = t->time.secsTo(now) > kSpeedFreshSeconds ? State::Stale : State::Ok;
            s.sources = t->sources;
            const auto speed = [&t](const std::optional<SpeedTransfer> &x, const char *phase) {
                if (!x) {
                    const QString why = t->errorFor(QLatin1String(phase));
                    return why.isEmpty() ? QStringLiteral("Not measured") : QStringLiteral("Not measured: %1").arg(why);
                }
                return QStringLiteral("%1 Mbps (%2 bytes in %3 s)").arg(x->mbps, 0, 'f', 1).arg(count(x->bytes)).arg(x->seconds, 0, 'f', 2);
            };
            s.facts << std::pair{QStringLiteral("Download"), speed(t->download, "download")}
                    << std::pair{QStringLiteral("Upload"), speed(t->upload, "upload")}
                    << std::pair{QStringLiteral("Latency"), t->latencyMs ? ms(t->latencyMs) : QStringLiteral("Not measured")}
                    << std::pair{QStringLiteral("Server"), t->serverText()}
                    << std::pair{QStringLiteral("Data used"), QStringLiteral("%1 bytes").arg(count(t->dataUsedBytes))};
            if (t->time < record.startedAt())
                s.notes << QStringLiteral("This is the last saved test. It was run before this session.");
            r.raw.insert(QStringLiteral("speed_test"), t->toJson());
            if (!record.speedTestFailure().isEmpty()) {
                s.state = State::Stale;
                s.message = QStringLiteral("A newer test failed (%1). The values below are from before.").arg(record.speedTestFailure());
            }
        } else if (!record.speedTestFailure().isEmpty()) {
            s.state = State::Failed;
            s.message = record.speedTestFailure();
        } else {
            s.message = QStringLiteral("Not tested. Open the Speed test page; a test uses internet data.");
        }
        r.sections << s;
    }
    return r;
}

const ReportSection *Report::section(const QString &id) const
{
    for (const ReportSection &s : sections) {
        if (s.id == id)
            return &s;
    }
    return nullptr;
}

Report Report::withoutIdentity() const
{
    QString host;
    if (const ReportSection *system = section(QStringLiteral("system"))) {
        for (const auto &[key, value] : system->facts) {
            if (key == QLatin1String("Hostname") && value != QLatin1String("Unavailable"))
                host = value;
        }
    }
    static const QRegularExpression mac(QStringLiteral("\\b[0-9A-Fa-f]{2}(?::[0-9A-Fa-f]{2}){5}\\b"));
    static const QRegularExpression fromMac(QStringLiteral("\\b[0-9a-f:]*:[0-9a-f]{1,4}:[0-9a-f]{1,2}ff:fe[0-9a-f]{2}:[0-9a-f]{1,4}(?:/\\d+)?"));
    const QString hidden = QStringLiteral("[hidden]");
    const auto clean = [&](QString text) {
        text.replace(mac, hidden);
        text.replace(fromMac, hidden);
        if (!host.isEmpty()) // as a whole word, so that a short name does not eat into others
            text.replace(QRegularExpression(QStringLiteral("(?<![\\w-])%1(?![\\w-])").arg(QRegularExpression::escape(host))), hidden);
        return text;
    };
    Report r = *this;
    for (ReportSection &s : r.sections) {
        for (auto &[key, value] : s.facts)
            value = clean(value);
        for (ReportTable &t : s.tables) {
            for (QStringList &row : t.rows) {
                for (QString &cell : row)
                    cell = clean(cell);
            }
        }
        s.message = clean(s.message);
        for (QString &note : s.notes)
            note = clean(note);
    }
    r.raw = QJsonDocument::fromJson(clean(QString::fromUtf8(QJsonDocument(raw).toJson(QJsonDocument::Compact))).toUtf8()).object();
    return r;
}

// ---- Formats -------------------------------------------------------------------------

namespace {

const QString kPromise = QStringLiteral("Every value was measured by the command named with it. Nothing is estimated. "
                                        "The simulated Topology page is not part of this report.");

} // namespace

QString Report::toText() const
{
    QStringList out;
    const QString line(72, QLatin1Char('='));
    QString promise = kPromise;
    promise.replace(QStringLiteral(". "), QStringLiteral(".\n")); // short lines
    out << QStringLiteral("NETWORK REPORT") << line
        << QStringLiteral("Created:          %1 (local time)").arg(local(createdAt))
        << QStringLiteral("Session started:  %1").arg(local(sessionStartedAt))
        << QStringLiteral("Made with:        NetAssay %1, Ubuntu in WSL (%2)").arg(appVersion, distro) << QString() << promise << QString();
    for (int i = 0; i < sections.size(); ++i) {
        const ReportSection &s = sections.at(i);
        const QString title = QStringLiteral("%1. %2").arg(i + 1).arg(s.title.toUpper());
        out << title << QString(title.size(), QLatin1Char('-'))
            << QStringLiteral("Status:    %1").arg(MeasurementText::stateLabel(s.state));
        if (s.collectedAt.isValid())
            out << QStringLiteral("Collected: %1").arg(local(s.collectedAt));
        for (const QString &source : s.sources)
            out << QStringLiteral("Command:   %1").arg(source);
        if (!s.message.isEmpty())
            out << s.message;
        if (!s.facts.isEmpty()) {
            out << QString();
            qsizetype width = 0;
            for (const auto &[key, value] : s.facts)
                width = qMax(width, key.size());
            for (const auto &[key, value] : s.facts)
                out << QStringLiteral("  %1  %2").arg(key.leftJustified(width), value);
        }
        for (const ReportTable &t : s.tables) {
            out << QString();
            if (!t.title.isEmpty())
                out << QStringLiteral("  %1").arg(t.title);
            if (t.rows.isEmpty()) {
                out << QStringLiteral("  (none)");
                continue;
            }
            QList<qsizetype> widths;
            for (const QString &c : t.columns)
                widths << c.size();
            for (const QStringList &row : t.rows) {
                for (int c = 0; c < row.size(); ++c)
                    widths[c] = qMax(widths.at(c), row.at(c).size());
            }
            const auto format = [&widths](const QStringList &cells) {
                QString text = QStringLiteral("  ");
                for (int c = 0; c < cells.size(); ++c)
                    text += cells.at(c).leftJustified(widths.at(c)) + QStringLiteral("  ");
                while (text.endsWith(QLatin1Char(' ')))
                    text.chop(1);
                return text;
            };
            QStringList rule;
            for (const qsizetype w : widths)
                rule << QString(w, QLatin1Char('-'));
            out << format(t.columns) << format(rule);
            for (const QStringList &row : t.rows)
                out << format(row);
        }
        if (!s.notes.isEmpty())
            out << QString();
        for (const QString &note : s.notes)
            out << QStringLiteral("  Note: %1").arg(note);
        out << QString();
    }
    return out.join(QLatin1Char('\n'));
}

QByteArray Report::toJson() const
{
    QJsonArray list;
    for (const ReportSection &s : sections) {
        QJsonObject facts;
        for (const auto &[key, value] : s.facts)
            facts.insert(key, value);
        QJsonArray tables;
        for (const ReportTable &t : s.tables) {
            QJsonArray rows;
            for (const QStringList &row : t.rows) {
                QJsonObject o;
                for (int c = 0; c < row.size(); ++c)
                    o.insert(t.columns.at(c), row.at(c));
                rows << o;
            }
            tables << QJsonObject{{QStringLiteral("title"), t.title}, {QStringLiteral("rows"), rows}};
        }
        list << QJsonObject{{QStringLiteral("id"), s.id}, {QStringLiteral("title"), s.title},
                            {QStringLiteral("status"), MeasurementText::stateLabel(s.state)},
                            {QStringLiteral("collected_at"), s.collectedAt.isValid() ? QJsonValue(s.collectedAt.toUTC().toString(Qt::ISODate)) : QJsonValue()},
                            {QStringLiteral("commands"), QJsonArray::fromStringList(s.sources)},
                            {QStringLiteral("message"), s.message}, {QStringLiteral("values"), facts},
                            {QStringLiteral("tables"), tables}, {QStringLiteral("notes"), QJsonArray::fromStringList(s.notes)}};
    }
    return QJsonDocument(QJsonObject{{QStringLiteral("format"), QStringLiteral("assay-report")}, {QStringLiteral("version"), 1},
                                     {QStringLiteral("created_at"), createdAt.toUTC().toString(Qt::ISODate)},
                                     {QStringLiteral("session_started_at"), sessionStartedAt.toUTC().toString(Qt::ISODate)},
                                     {QStringLiteral("app_version"), appVersion}, {QStringLiteral("wsl_distribution"), distro},
                                     {QStringLiteral("note"), kPromise}, {QStringLiteral("sections"), list},
                                     {QStringLiteral("raw_results"), raw}})
        .toJson();
}

QString Report::toHtml() const
{
    // Everything that came from outside goes through here.
    const auto e = [](const QString &text) { return text.toHtmlEscaped(); };
    QString h = QStringLiteral(
        "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>Network report %1</title>\n<style>\n"
        "body{font:15px/1.5 'Segoe UI',system-ui,sans-serif;color:#1a211f;background:#fff;max-width:960px;margin:40px auto;padding:0 20px}\n"
        "h1{font-size:28px;margin:0 0 4px}h2{font-size:19px;margin:36px 0 6px;padding-top:14px;border-top:1px solid #cfd8d4}h3{font-size:15px;margin:16px 0 4px}\n"
        "p{margin:4px 0}.muted{color:#56625e}.state{font-weight:700}.FAILED{color:#b3261e}.OK{color:#1f7a4d}.STALE{color:#8a5a00}\n"
        ".wrap{overflow-x:auto}table{border-collapse:collapse;margin:8px 0}th,td{text-align:left;padding:5px 16px 5px 0;border-bottom:1px solid #e3e9e6;vertical-align:top}\n"
        "th{font-weight:600}code,td{font-variant-numeric:tabular-nums}code{font-family:'Cascadia Mono',Consolas,monospace;font-size:13px}\n"
        "@media print{body{margin:0}h2{break-after:avoid}tr{break-inside:avoid}}\n</style>\n</head>\n<body>\n")
                    .arg(e(local(createdAt)));
    h += QStringLiteral("<h1>Network report</h1>\n<p>Created %1 (local time) with NetAssay %2, Ubuntu in WSL (%3). Session started %4.</p>\n"
                        "<p class=\"muted\">%5</p>\n")
             .arg(e(local(createdAt)), e(appVersion), e(distro), e(local(sessionStartedAt)), e(kPromise));
    const auto table = [&](const QStringList &columns, const QList<QStringList> &rows) {
        QString t = QStringLiteral("<div class=\"wrap\"><table>\n");
        if (!columns.isEmpty()) {
            t += QStringLiteral("<tr>");
            for (const QString &c : columns)
                t += QStringLiteral("<th scope=\"col\">") + e(c) + QStringLiteral("</th>");
            t += QStringLiteral("</tr>\n");
        }
        for (const QStringList &row : rows) {
            t += QStringLiteral("<tr>");
            for (int c = 0; c < row.size(); ++c) {
                const QString tag = columns.isEmpty() && c == 0 ? QStringLiteral("th scope=\"row\"") : QStringLiteral("td");
                t += QLatin1Char('<') + tag + QLatin1Char('>') + e(row.at(c)) + QStringLiteral("</") + tag.left(2) + QLatin1Char('>');
            }
            t += QStringLiteral("</tr>\n");
        }
        return t + QStringLiteral("</table></div>\n");
    };
    for (int i = 0; i < sections.size(); ++i) {
        const ReportSection &s = sections.at(i);
        const QString label = MeasurementText::stateLabel(s.state);
        h += QStringLiteral("<h2>") + QString::number(i + 1) + QStringLiteral(". ") + e(s.title) + QStringLiteral("</h2>\n<p><span class=\"state ")
             + QString(label).replace(QLatin1Char(' '), QLatin1Char('-')) + QStringLiteral("\">") + e(label) + QStringLiteral("</span>");
        if (s.collectedAt.isValid())
            h += QStringLiteral(" <span class=\"muted\">collected ") + e(local(s.collectedAt)) + QStringLiteral("</span>");
        h += QStringLiteral("</p>\n");
        if (!s.sources.isEmpty()) {
            h += QStringLiteral("<p>");
            for (const QString &source : s.sources)
                h += QStringLiteral("<code>") + e(source) + QStringLiteral("</code><br>");
            h += QStringLiteral("</p>\n");
        }
        if (!s.message.isEmpty())
            h += QStringLiteral("<p>") + e(s.message) + QStringLiteral("</p>\n");
        if (!s.facts.isEmpty()) {
            QList<QStringList> rows;
            for (const auto &[key, value] : s.facts)
                rows << QStringList{key, value};
            h += table({}, rows);
        }
        for (const ReportTable &t : s.tables) {
            if (!t.title.isEmpty())
                h += QStringLiteral("<h3>") + e(t.title) + QStringLiteral("</h3>\n");
            h += t.rows.isEmpty() ? QStringLiteral("<p>None</p>\n") : table(t.columns, t.rows);
        }
        for (const QString &note : s.notes)
            h += QStringLiteral("<p class=\"muted\">") + e(note) + QStringLiteral("</p>\n");
    }
    return h + QStringLiteral("</body>\n</html>\n");
}

QByteArray Report::toPdf() const
{
    // The HTML report, set by Qt's own text engine, which knows only simple styles.
    QString html = toHtml();
    const qsizetype from = html.indexOf(QLatin1String("<style>")), to = html.indexOf(QLatin1String("</style>"));
    html.remove(from, to + 8 - from);
    html.replace(QLatin1String("<table>"), QLatin1String("<table cellspacing=\"0\" cellpadding=\"5\">"));
    QTextDocument document;
    document.setDefaultFont(QFont(QStringLiteral("Segoe UI"), 9));
    document.setDefaultStyleSheet(QStringLiteral(
        "body{color:#1a211f}h1{font-size:18pt}h2{font-size:13pt;margin-top:16px}h3{font-size:10pt;margin-top:8px}.muted{color:#56625e}"
        ".state{font-weight:700}.OK{color:#1f7a4d}.STALE{color:#8a5a00}.FAILED{color:#b3261e}th{font-weight:600;text-align:left}"
        "code{font-family:'Cascadia Mono',Consolas,monospace;font-size:8pt}"));
    document.setHtml(html);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    {
        QPdfWriter pdf(&buffer);
        pdf.setTitle(QStringLiteral("Network report %1").arg(local(createdAt)));
        pdf.setCreator(QStringLiteral("NetAssay %1").arg(appVersion));
        pdf.setPageSize(QPageSize(QPageSize::A4));
        pdf.setResolution(300);
        document.print(&pdf); // margins and page numbers come from Qt
    }
    return bytes;
}
