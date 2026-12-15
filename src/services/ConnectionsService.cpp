#include "services/ConnectionsService.h"

#include <QJsonArray>

namespace {

std::optional<int> optInt(const QJsonValue &v)
{
    return v.isDouble() ? std::optional<int>(v.toInt()) : std::nullopt;
}

QString str(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    return v.isString() ? v.toString() : QString();
}

} // namespace

std::optional<SocketSnapshot> SocketSnapshot::fromEnvelope(const QJsonObject &envelope, QString *error)
{
    auto fail = [error](const QString &why) -> std::optional<SocketSnapshot> {
        if (error)
            *error = why;
        return std::nullopt;
    };
    if (envelope.value(QStringLiteral("script")).toString() != QLatin1String("connections/sockets"))
        return fail(QStringLiteral("envelope is not from connections/sockets"));
    const QString status = envelope.value(QStringLiteral("status")).toString();
    if (status != QLatin1String("ok") && status != QLatin1String("partial"))
        return fail(QStringLiteral("connections/sockets status is '%1'").arg(status));
    const QJsonObject d = envelope.value(QStringLiteral("data")).toObject();
    if (!d.value(QStringLiteral("sockets")).isArray())
        return fail(QStringLiteral("connections/sockets returned no socket list"));

    SocketSnapshot s;
    s.envelopeStatus = status;
    s.collectedAt = QDateTime::fromString(envelope.value(QStringLiteral("collected_at")).toString(), Qt::ISODate);
    for (const QJsonValue &v : envelope.value(QStringLiteral("sources")).toArray())
        s.sources << v.toString();
    for (const QJsonValue &e : envelope.value(QStringLiteral("errors")).toArray())
        s.errors << e.toObject().value(QStringLiteral("message")).toString();

    for (const QJsonValue &v : d.value(QStringLiteral("sockets")).toArray()) {
        const QJsonObject o = v.toObject();
        SocketEntry e;
        e.protocol = str(o, "protocol");
        e.state = str(o, "state");
        e.family = str(o, "family");
        e.recvQ = o.value(QStringLiteral("recv_q")).toInt();
        e.sendQ = o.value(QStringLiteral("send_q")).toInt();
        e.localAddress = str(o, "local_address");
        e.localZone = str(o, "local_zone");
        e.localPort = optInt(o.value(QStringLiteral("local_port")));
        e.peerAddress = str(o, "peer_address");
        e.peerPort = optInt(o.value(QStringLiteral("peer_port")));
        e.listening = o.value(QStringLiteral("listening")).toBool();
        e.hasOwner = o.value(QStringLiteral("has_owner")).toBool(true);
        for (const QJsonValue &p : o.value(QStringLiteral("processes")).toArray()) {
            const QJsonObject po = p.toObject();
            e.processes << SocketProcess{str(po, "name"), po.value(QStringLiteral("pid")).toInt()};
        }
        s.sockets << e;
    }
    const QJsonObject c = d.value(QStringLiteral("counts")).toObject();
    s.total = c.value(QStringLiteral("total")).toInt();
    s.listeningTcp = c.value(QStringLiteral("listening_tcp")).toInt();
    s.listeningUdp = c.value(QStringLiteral("listening_udp")).toInt();
    s.established = c.value(QStringLiteral("established")).toInt();
    s.otherStates = c.value(QStringLiteral("other_states")).toInt();
    s.withoutProcess = c.value(QStringLiteral("without_process")).toInt();
    s.runningAsRoot = d.value(QStringLiteral("running_as_root")).toBool();
    for (const QJsonValue &p : d.value(QStringLiteral("listening_tcp_ports")).toArray())
        s.listeningTcpPorts << p.toInt();
    return s;
}

ConnectionsService::ConnectionsService(WslRunner *runner, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
{
}

void ConnectionsService::refresh()
{
    if (m_refreshing)
        return;
    m_refreshing = true;
    emit refreshStarted();
    m_runner->run({QStringLiteral("connections/sockets.sh"), {}, 20000}, [this](const ScriptResult &result) {
        m_refreshing = false;
        if (!result.ok()) {
            emit refreshFailed(result);
            return;
        }
        QString error;
        const auto snapshot = SocketSnapshot::fromEnvelope(result.envelope, &error);
        if (!snapshot) {
            ScriptResult bad = result;
            bad.outcome = ScriptResult::Outcome::InvalidOutput;
            bad.message = error;
            emit refreshFailed(bad);
            return;
        }
        m_last = snapshot;
        emit refreshed(*snapshot, result);
    });
}
