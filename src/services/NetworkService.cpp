#include "services/NetworkService.h"

#include <QJsonArray>
#include <QLocale>

namespace {

QString str(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    return v.isNull() || v.isUndefined() ? QString() : v.toVariant().toString();
}

QStringList strings(const QJsonValue &v)
{
    QStringList list;
    for (const QJsonValue &item : v.toArray())
        list << item.toString();
    return list;
}

} // namespace

std::optional<NetworkSnapshot> NetworkSnapshot::fromEnvelope(const QJsonObject &envelope, QString *error)
{
    auto fail = [error](const QString &why) -> std::optional<NetworkSnapshot> {
        if (error)
            *error = why;
        return std::nullopt;
    };
    if (envelope.value(QStringLiteral("script")).toString() != QLatin1String("network/interfaces"))
        return fail(QStringLiteral("envelope is not from network/interfaces"));
    const QString status = envelope.value(QStringLiteral("status")).toString();
    if (status != QLatin1String("ok") && status != QLatin1String("partial"))
        return fail(QStringLiteral("network/interfaces status is '%1'").arg(status));
    const QJsonObject data = envelope.value(QStringLiteral("data")).toObject();
    if (!data.value(QStringLiteral("interfaces")).isArray())
        return fail(QStringLiteral("network/interfaces data has no interface list"));

    NetworkSnapshot s;
    s.envelopeStatus = status;
    s.collectedAt = QDateTime::fromString(envelope.value(QStringLiteral("collected_at")).toString(), Qt::ISODate);
    s.sampledAtEpoch = data.value(QStringLiteral("sampled_at_epoch")).toDouble();
    s.sources = strings(envelope.value(QStringLiteral("sources")));
    for (const QJsonValue &e : envelope.value(QStringLiteral("errors")).toArray())
        s.errors << e.toObject().value(QStringLiteral("message")).toString();

    for (const QJsonValue &v : data.value(QStringLiteral("interfaces")).toArray()) {
        const QJsonObject o = v.toObject();
        NetInterface i;
        i.name = str(o, "name");
        i.index = o.value(QStringLiteral("index")).toInt();
        i.mac = str(o, "mac");
        i.linkType = str(o, "link_type");
        i.mtu = o.value(QStringLiteral("mtu")).toInt();
        i.operstate = str(o, "operstate");
        i.flags = strings(o.value(QStringLiteral("flags")));
        i.adminUp = o.value(QStringLiteral("admin_up")).toBool();
        i.carrier = o.value(QStringLiteral("carrier")).toBool();
        for (const QJsonValue &a : o.value(QStringLiteral("ipv4")).toArray()) {
            const QJsonObject ao = a.toObject();
            Ipv4Address addr;
            addr.address = str(ao, "address");
            addr.prefix = ao.value(QStringLiteral("prefix")).toInt();
            addr.cidr = str(ao, "cidr");
            addr.netmask = str(ao, "netmask");
            addr.network = str(ao, "network");
            addr.broadcast = str(ao, "broadcast");
            addr.usableHosts = ao.value(QStringLiteral("usable_hosts")).toInteger();
            addr.scope = str(ao, "scope");
            i.ipv4 << addr;
        }
        for (const QJsonValue &a : o.value(QStringLiteral("ipv6")).toArray()) {
            const QJsonObject ao = a.toObject();
            Ipv6Address addr;
            addr.address = str(ao, "address");
            addr.prefix = ao.value(QStringLiteral("prefix")).toInt();
            addr.cidr = str(ao, "cidr");
            addr.scope = str(ao, "scope");
            i.ipv6 << addr;
        }
        const QJsonValue st = o.value(QStringLiteral("stats"));
        if (st.isObject()) {
            const QJsonObject so = st.toObject();
            InterfaceStats stats;
            stats.rxBytes = so.value(QStringLiteral("rx_bytes")).toInteger();
            stats.rxPackets = so.value(QStringLiteral("rx_packets")).toInteger();
            stats.rxErrors = so.value(QStringLiteral("rx_errors")).toInteger();
            stats.rxDropped = so.value(QStringLiteral("rx_dropped")).toInteger();
            stats.txBytes = so.value(QStringLiteral("tx_bytes")).toInteger();
            stats.txPackets = so.value(QStringLiteral("tx_packets")).toInteger();
            stats.txErrors = so.value(QStringLiteral("tx_errors")).toInteger();
            stats.txDropped = so.value(QStringLiteral("tx_dropped")).toInteger();
            i.stats = stats;
        }
        s.interfaces << i;
    }

    for (const QJsonValue &v : data.value(QStringLiteral("routes")).toArray()) {
        const QJsonObject o = v.toObject();
        Route r;
        r.family = str(o, "family");
        r.dst = str(o, "dst");
        r.gateway = str(o, "gateway");
        r.dev = str(o, "dev");
        r.protocol = str(o, "protocol");
        r.scope = str(o, "scope");
        r.prefsrc = str(o, "prefsrc");
        const QJsonValue m = o.value(QStringLiteral("metric"));
        r.metric = m.isDouble() ? m.toInt() : -1;
        s.routes << r;
    }

    const QJsonObject gw = data.value(QStringLiteral("default_gateway")).toObject();
    const QJsonObject gw4 = gw.value(QStringLiteral("ipv4")).toObject();
    const QJsonObject gw6 = gw.value(QStringLiteral("ipv6")).toObject();
    s.gateway4 = str(gw4, "gateway");
    s.gateway4Dev = str(gw4, "dev");
    s.gateway6 = str(gw6, "gateway");
    s.gateway6Dev = str(gw6, "dev");

    const QJsonValue dns = data.value(QStringLiteral("dns"));
    if (dns.isObject()) {
        const QJsonObject d = dns.toObject();
        s.dnsKnown = true;
        s.nameservers = strings(d.value(QStringLiteral("nameservers")));
        s.searchDomains = strings(d.value(QStringLiteral("search")));
        s.dnsOptions = strings(d.value(QStringLiteral("options")));
        s.dnsGeneratedByWsl = d.value(QStringLiteral("generated_by_wsl")).toBool();
    }
    return s;
}

const NetInterface *NetworkSnapshot::find(const QString &name) const
{
    for (const NetInterface &i : interfaces) {
        if (i.name == name)
            return &i;
    }
    return nullptr;
}

void computeRates(NetworkSnapshot &current, const NetworkSnapshot &previous)
{
    const double dt = current.sampledAtEpoch - previous.sampledAtEpoch;
    if (!(dt > 0.0))
        return;
    current.rateIntervalSeconds = dt;
    for (NetInterface &i : current.interfaces) {
        const NetInterface *before = previous.find(i.name);
        if (!before || !before->stats || !i.stats)
            continue;
        const qint64 drx = i.stats->rxBytes - before->stats->rxBytes;
        const qint64 dtx = i.stats->txBytes - before->stats->txBytes;
        if (drx >= 0)
            i.rxBitsPerSecond = double(drx) * 8.0 / dt;
        if (dtx >= 0)
            i.txBitsPerSecond = double(dtx) * 8.0 / dt;
    }
}

namespace NetFormat {

QString bytes(qint64 bytes)
{
    const double b = double(bytes);
    if (b < 1000.0)
        return QStringLiteral("%1 B").arg(bytes);
    if (b < 1e6)
        return QStringLiteral("%1 KB").arg(b / 1e3, 0, 'f', 1);
    if (b < 1e9)
        return QStringLiteral("%1 MB").arg(b / 1e6, 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(b / 1e9, 0, 'f', 2);
}

QString bitRate(double bps)
{
    if (bps < 1000.0)
        return QStringLiteral("%1 bit/s").arg(bps, 0, 'f', 0);
    if (bps < 1e6)
        return QStringLiteral("%1 kbit/s").arg(bps / 1e3, 0, 'f', 1);
    if (bps < 1e9)
        return QStringLiteral("%1 Mbit/s").arg(bps / 1e6, 0, 'f', 2);
    return QStringLiteral("%1 Gbit/s").arg(bps / 1e9, 0, 'f', 2);
}

} // namespace NetFormat

// ---------------------------------------------------------------------------

NetworkService::NetworkService(WslRunner *runner, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
{
}

void NetworkService::remember(const NetworkSnapshot &snapshot)
{
    // After a pause the average over the whole gap is no live rate: start again.
    if (!snapshot.rateIntervalSeconds || *snapshot.rateIntervalSeconds > kMaxGapSeconds) {
        m_traffic.clear();
        return;
    }
    for (const NetInterface &i : snapshot.interfaces) {
        if (!i.rxBitsPerSecond || !i.txBitsPerSecond)
            continue;
        QList<TrafficSample> &list = m_traffic[i.name];
        list << TrafficSample{snapshot.collectedAt, *i.rxBitsPerSecond, *i.txBitsPerSecond};
        if (list.size() > kHistory)
            list.removeFirst();
    }
}

std::optional<ExternalAddress> ExternalAddress::fromEnvelope(const QJsonObject &envelope)
{
    const QJsonObject d = envelope.value(QStringLiteral("data")).toObject();
    ExternalAddress a;
    a.ip = d.value(QStringLiteral("ip")).toString();
    a.country = d.value(QStringLiteral("country")).toString();
    a.collectedAt = QDateTime::fromString(envelope.value(QStringLiteral("collected_at")).toString(), Qt::ISODate);
    return a.ip.isEmpty() ? std::nullopt : std::optional(a);
}

void NetworkService::checkExternalAddress()
{
    if (m_askingExternal)
        return;
    m_askingExternal = true;
    emit externalAddressStarted();
    m_runner->run({QStringLiteral("network/external_ip.sh"), {}, kTimeoutMs}, [this](const ScriptResult &result) {
        m_askingExternal = false;
        const auto address = result.ok() ? ExternalAddress::fromEnvelope(result.envelope) : std::nullopt;
        if (address)
            emit externalAddressKnown(*address);
        else
            emit externalAddressFailed(result);
    });
}

void NetworkService::refresh()
{
    if (m_refreshing)
        return;
    m_refreshing = true;
    emit refreshStarted();
    m_runner->run({QStringLiteral("network/interfaces.sh"), {}, kTimeoutMs}, [this](const ScriptResult &result) {
        m_refreshing = false;
        if (!result.ok()) {
            emit refreshFailed(result);
            return;
        }
        QString error;
        auto snapshot = NetworkSnapshot::fromEnvelope(result.envelope, &error);
        if (!snapshot) {
            ScriptResult bad = result;
            bad.outcome = ScriptResult::Outcome::InvalidOutput;
            bad.message = error;
            emit refreshFailed(bad);
            return;
        }
        if (m_last)
            computeRates(*snapshot, *m_last);
        remember(*snapshot);
        m_last = snapshot;
        emit refreshed(*snapshot, result);
    });
}
