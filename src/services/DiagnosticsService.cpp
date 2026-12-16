#include "services/DiagnosticsService.h"

#include "core/InputValidator.h"

#include <QTextDocumentFragment>
#include <QJsonArray>
#include <QTimer>

namespace {

std::optional<double> optDouble(const QJsonValue &v)
{
    return v.isDouble() ? std::optional<double>(v.toDouble()) : std::nullopt;
}

QString s(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    return v.isString() ? v.toString() : QString();
}

QStringList strings(const QJsonValue &v)
{
    QStringList list;
    for (const QJsonValue &i : v.toArray())
        list << i.toString();
    return list;
}

QStringList errorMessages(const QJsonObject &envelope)
{
    QStringList list;
    for (const QJsonValue &e : envelope.value(QStringLiteral("errors")).toArray())
        list << e.toObject().value(QStringLiteral("message")).toString();
    return list;
}

bool checkEnvelope(const QJsonObject &envelope, const char *script, QString *error)
{
    if (envelope.value(QStringLiteral("script")).toString() != QLatin1String(script)) {
        if (error)
            *error = QStringLiteral("envelope is not from %1").arg(QLatin1String(script));
        return false;
    }
    const QString st = envelope.value(QStringLiteral("status")).toString();
    if (st != QLatin1String("ok") && st != QLatin1String("partial")) {
        if (error)
            *error = QStringLiteral("%1 status is '%2'").arg(QLatin1String(script), st);
        return false;
    }
    if (!envelope.value(QStringLiteral("data")).isObject()) {
        if (error)
            *error = QStringLiteral("%1 returned no data").arg(QLatin1String(script));
        return false;
    }
    return true;
}

QDateTime collected(const QJsonObject &envelope)
{
    return QDateTime::fromString(envelope.value(QStringLiteral("collected_at")).toString(), Qt::ISODate);
}

} // namespace

// ---- Parsing ------------------------------------------------------------------

std::optional<PingResult> PingResult::fromEnvelope(const QJsonObject &envelope, QString *error)
{
    if (!checkEnvelope(envelope, "diagnostics/ping", error))
        return std::nullopt;
    const QJsonObject d = envelope.value(QStringLiteral("data")).toObject();
    PingResult r;
    r.target = s(d, "target");
    r.resolvedAddress = s(d, "resolved_address");
    r.command = s(d, "command");
    r.count = d.value(QStringLiteral("count")).toInt();
    r.transmitted = d.value(QStringLiteral("transmitted")).toInt();
    r.received = d.value(QStringLiteral("received")).toInt();
    r.lossPercent = d.value(QStringLiteral("loss_percent")).toDouble();
    r.reachable = d.value(QStringLiteral("reachable")).toBool();
    const QJsonObject rtt = d.value(QStringLiteral("rtt")).toObject();
    r.minMs = optDouble(rtt.value(QStringLiteral("min_ms")));
    r.avgMs = optDouble(rtt.value(QStringLiteral("avg_ms")));
    r.maxMs = optDouble(rtt.value(QStringLiteral("max_ms")));
    r.mdevMs = optDouble(rtt.value(QStringLiteral("mdev_ms")));
    for (const QJsonValue &v : d.value(QStringLiteral("replies")).toArray()) {
        const QJsonObject o = v.toObject();
        r.replies << PingReply{s(o, "from"), o.value(QStringLiteral("seq")).toInt(),
                               o.value(QStringLiteral("ttl")).toInt(), o.value(QStringLiteral("time_ms")).toDouble()};
    }
    r.icmpMessages = strings(d.value(QStringLiteral("icmp_messages")));
    r.collectedAt = collected(envelope);
    return r;
}

std::optional<TraceResult> TraceResult::fromEnvelope(const QJsonObject &envelope, QString *error)
{
    if (!checkEnvelope(envelope, "diagnostics/traceroute", error))
        return std::nullopt;
    const QJsonObject d = envelope.value(QStringLiteral("data")).toObject();
    TraceResult r;
    r.target = s(d, "target");
    r.destination = s(d, "destination");
    r.tool = s(d, "tool");
    r.command = s(d, "command");
    r.maxHops = d.value(QStringLiteral("max_hops")).toInt();
    r.answeredHops = d.value(QStringLiteral("answered_hops")).toInt();
    r.silentHops = d.value(QStringLiteral("silent_hops")).toInt();
    r.reached = d.value(QStringLiteral("reached")).toBool();
    for (const QJsonValue &v : d.value(QStringLiteral("hops")).toArray()) {
        const QJsonObject o = v.toObject();
        TraceHop h;
        h.hop = o.value(QStringLiteral("hop")).toInt();
        h.address = s(o, "address");
        h.rttMs = optDouble(o.value(QStringLiteral("rtt_ms")));
        h.timeout = o.value(QStringLiteral("timeout")).toBool();
        h.note = s(o, "note");
        r.hops << h;
    }
    r.errors = errorMessages(envelope);
    r.collectedAt = collected(envelope);
    return r;
}

std::optional<DnsResult> DnsResult::fromEnvelope(const QJsonObject &envelope, QString *error)
{
    if (!checkEnvelope(envelope, "diagnostics/dns_lookup", error))
        return std::nullopt;
    const QJsonObject d = envelope.value(QStringLiteral("data")).toObject();
    DnsResult r;
    r.mode = s(d, "mode");
    r.query = s(d, "query");
    r.server = s(d, "server");
    for (const QJsonValue &v : d.value(QStringLiteral("queries")).toArray()) {
        const QJsonObject o = v.toObject();
        DnsQuery q;
        q.type = s(o, "type");
        q.status = s(o, "status");
        q.server = s(o, "server");
        const QJsonValue t = o.value(QStringLiteral("query_time_ms"));
        if (t.isDouble())
            q.queryTimeMs = t.toInt();
        for (const QJsonValue &a : o.value(QStringLiteral("answers")).toArray()) {
            const QJsonObject ao = a.toObject();
            q.answers << DnsRecord{s(ao, "name"), ao.value(QStringLiteral("ttl")).toInt(), s(ao, "type"),
                                   s(ao, "value")};
        }
        r.queries << q;
    }
    r.systemResolver = strings(d.value(QStringLiteral("system_resolver")));
    r.addresses = strings(d.value(QStringLiteral("addresses")));
    r.names = strings(d.value(QStringLiteral("names")));
    r.found = d.value(QStringLiteral("found")).toBool();
    r.nxdomain = d.value(QStringLiteral("nxdomain")).toBool();
    r.sources = strings(envelope.value(QStringLiteral("sources")));
    r.errors = errorMessages(envelope);
    r.collectedAt = collected(envelope);
    return r;
}

// ---- Service --------------------------------------------------------------------

DiagnosticsService::DiagnosticsService(WslRunner *runner, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
{
}

quint64 DiagnosticsService::reject(const QString &script, const QStringList &args, const QString &why,
                                   Callback done)
{
    ScriptResult r;
    r.outcome = ScriptResult::Outcome::Rejected;
    r.script = script;
    r.args = args;
    r.message = why;
    r.startedAt = r.finishedAt = QDateTime::currentDateTimeUtc();
    QTimer::singleShot(0, this, [done = std::move(done), r] {
        if (done)
            done(r);
    });
    return 0;
}

quint64 DiagnosticsService::ping(const QString &target, int count, Callback done)
{
    const QString script = QStringLiteral("diagnostics/ping.sh");
    const QStringList args{target, QString::number(count)};
    if (const QString why = InputValidator::targetProblem(target); !why.isEmpty())
        return reject(script, args, why, std::move(done));
    if (count < 1 || count > 20)
        return reject(script, args, QStringLiteral("Packet count must be from 1 to 20."), std::move(done));
    // Up to 2 s per reply plus 1 s spacing, plus WSL start-up: (count * 3 + 15) seconds.
    return m_runner->run({script, args, (count * 3 + 15) * 1000}, std::move(done));
}

quint64 DiagnosticsService::traceroute(const QString &target, int maxHops, Callback done)
{
    const QString script = QStringLiteral("diagnostics/traceroute.sh");
    const QStringList args{target, QString::number(maxHops)};
    if (const QString why = InputValidator::targetProblem(target); !why.isEmpty())
        return reject(script, args, why, std::move(done));
    if (maxHops < 1 || maxHops > 30)
        return reject(script, args, QStringLiteral("Maximum hops must be from 1 to 30."), std::move(done));
    return m_runner->run({script, args, (maxHops * 4 + 25) * 1000}, std::move(done));
}

quint64 DiagnosticsService::dnsLookup(bool reverse, const QString &query, Callback done)
{
    const QString script = QStringLiteral("diagnostics/dns_lookup.sh");
    const QStringList args{reverse ? QStringLiteral("reverse") : QStringLiteral("forward"), query};
    const QString why = reverse ? InputValidator::addressProblem(query) : InputValidator::hostnameProblem(query);
    if (!why.isEmpty())
        return reject(script, args, why, std::move(done));
    return m_runner->run({script, args, 45000}, std::move(done));
}

std::optional<PortResult> PortResult::fromEnvelope(const QJsonObject &envelope, QString *error)
{
    if (!checkEnvelope(envelope, "diagnostics/port_check", error))
        return std::nullopt;
    const QJsonObject d = envelope.value(QStringLiteral("data")).toObject();
    PortResult r;
    r.target = s(d, "target");
    r.port = d.value(QStringLiteral("port")).toInt();
    r.result = s(d, "result");
    r.command = s(d, "command");
    r.connectMs = optDouble(d.value(QStringLiteral("connect_ms")));
    r.collectedAt = collected(envelope);
    return r;
}

std::optional<WebResult> WebResult::fromEnvelope(const QJsonObject &envelope, QString *error)
{
    if (!checkEnvelope(envelope, "diagnostics/web_check", error))
        return std::nullopt;
    const QJsonObject d = envelope.value(QStringLiteral("data")).toObject();
    WebResult r;
    r.target = s(d, "target");
    r.status = d.value(QStringLiteral("status")).toInt();
    // The title comes from a stranger's page: entities are decoded, markup is not kept.
    r.title = QTextDocumentFragment::fromHtml(s(d, "title").toHtmlEscaped().replace(QLatin1String("&amp;"), QLatin1String("&"))).toPlainText().simplified();
    r.url = s(d, "url");
    r.address = s(d, "address");
    r.reason = s(d, "reason");
    r.timeMs = optDouble(d.value(QStringLiteral("time_ms")));
    for (const QJsonValue &v : envelope.value(QStringLiteral("sources")).toArray())
        r.sources << v.toString();
    return r;
}

quint64 DiagnosticsService::checkWebsite(const QString &host, Callback done)
{
    const QString script = QStringLiteral("diagnostics/web_check.sh");
    if (const QString why = InputValidator::targetProblem(host); !why.isEmpty())
        return reject(script, {host}, why, std::move(done));
    return m_runner->run({script, {host}, 40000}, std::move(done));
}

quint64 DiagnosticsService::checkPort(const QString &target, int port, Callback done)
{
    const QString script = QStringLiteral("diagnostics/port_check.sh");
    const QStringList args{target, QString::number(port)};
    if (const QString why = InputValidator::targetProblem(target); !why.isEmpty())
        return reject(script, args, why, std::move(done));
    if (port < 1 || port > 65535)
        return reject(script, args, QStringLiteral("The port must be from 1 to 65535."), std::move(done));
    return m_runner->run({script, args, 20000}, std::move(done));
}

void DiagnosticsService::cancel(quint64 id)
{
    if (id)
        m_runner->cancel(id);
}

QString DiagnosticsService::pingCommand(const QString &target, int count)
{
    return QStringLiteral("ping -c %1 -W 2 -n %2").arg(count).arg(target.isEmpty() ? QStringLiteral("<target>") : target);
}

QString DiagnosticsService::tracerouteCommand(const QString &target, int maxHops)
{
    return QStringLiteral("traceroute -n -w 2 -q 1 -m %1 %2")
        .arg(maxHops)
        .arg(target.isEmpty() ? QStringLiteral("<target>") : target);
}

QString DiagnosticsService::dnsCommand(bool reverse, const QString &query)
{
    const QString q = query.isEmpty() ? (reverse ? QStringLiteral("<address>") : QStringLiteral("<name>")) : query;
    return reverse ? QStringLiteral("dig +noall +comments +answer +stats -x %1").arg(q)
                   : QStringLiteral("dig ... A %1;  dig ... AAAA %1;  getent ahosts %1").arg(q);
}
