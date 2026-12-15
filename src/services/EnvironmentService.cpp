#include "services/EnvironmentService.h"

#include <QJsonArray>
#include <QRegularExpression>

namespace {

QStringList stringList(const QJsonValue &v)
{
    QStringList list;
    for (const QJsonValue &item : v.toArray())
        list << item.toString();
    return list;
}

} // namespace

std::optional<EnvironmentInfo> EnvironmentInfo::fromEnvelope(const QJsonObject &envelope, QString *error)
{
    auto fail = [error](const QString &why) -> std::optional<EnvironmentInfo> {
        if (error)
            *error = why;
        return std::nullopt;
    };

    if (envelope.value(QStringLiteral("script")).toString() != QLatin1String("system/env_check"))
        return fail(QStringLiteral("envelope is not from system/env_check"));
    const QString status = envelope.value(QStringLiteral("status")).toString();
    if (status != QLatin1String("ok") && status != QLatin1String("partial"))
        return fail(QStringLiteral("env_check status is '%1'").arg(status));
    const QJsonObject data = envelope.value(QStringLiteral("data")).toObject();
    if (data.isEmpty() || !data.value(QStringLiteral("tools")).isArray()
        || !data.value(QStringLiteral("wsl")).isObject())
        return fail(QStringLiteral("env_check data is missing required fields"));

    EnvironmentInfo info;
    info.envelopeStatus = status;
    info.collectedAt = QDateTime::fromString(envelope.value(QStringLiteral("collected_at")).toString(), Qt::ISODate);
    info.sources = stringList(envelope.value(QStringLiteral("sources")));
    for (const QJsonValue &e : envelope.value(QStringLiteral("errors")).toArray())
        info.errors << e.toObject().value(QStringLiteral("message")).toString();

    const QJsonObject distro = data.value(QStringLiteral("distro")).toObject();
    info.distroId = distro.value(QStringLiteral("id")).toString();
    info.distroVersion = distro.value(QStringLiteral("version_id")).toString();
    info.distroPretty = distro.value(QStringLiteral("pretty_name")).toString();
    info.kernel = data.value(QStringLiteral("kernel")).toString();
    info.machine = data.value(QStringLiteral("machine")).toString();
    info.hostname = data.value(QStringLiteral("hostname")).toString();
    info.user = data.value(QStringLiteral("user")).toString();
    info.groups = stringList(data.value(QStringLiteral("groups")));

    const QJsonObject wsl = data.value(QStringLiteral("wsl")).toObject();
    info.isWsl = wsl.value(QStringLiteral("is_wsl")).toBool();
    info.networkingMode = wsl.value(QStringLiteral("networking_mode")).toString(QStringLiteral("unknown"));
    info.init = wsl.value(QStringLiteral("init")).toString();

    for (const QJsonValue &v : data.value(QStringLiteral("tools")).toArray()) {
        const QJsonObject t = v.toObject();
        Tool tool;
        tool.name = t.value(QStringLiteral("name")).toString();
        tool.path = t.value(QStringLiteral("path")).toString();
        tool.present = t.value(QStringLiteral("present")).toBool();
        tool.required = t.value(QStringLiteral("required")).toBool();
        tool.neededFromPhase = t.value(QStringLiteral("needed_from_phase")).toInt();
        info.tools << tool;
    }

    const QJsonObject ping = data.value(QStringLiteral("ping")).toObject();
    info.pingCapabilities = ping.value(QStringLiteral("capabilities")).toString();
    info.pingUnprivileged = ping.value(QStringLiteral("unprivileged")).toBool();

    const QJsonObject tshark = data.value(QStringLiteral("tshark")).toObject();
    info.tsharkPresent = tshark.value(QStringLiteral("present")).toBool();
    info.tsharkVersionLine = tshark.value(QStringLiteral("version")).toString();
    info.canCapture = tshark.value(QStringLiteral("can_capture")).toBool();
    info.captureReason = tshark.value(QStringLiteral("capture_reason")).toString();
    return info;
}

QStringList EnvironmentInfo::missingRequiredTools() const
{
    QStringList missing;
    for (const Tool &t : tools) {
        if (t.required && !t.present)
            missing << t.name;
    }
    return missing;
}

const EnvironmentInfo::Tool *EnvironmentInfo::tool(const QString &name) const
{
    for (const Tool &t : tools) {
        if (t.name == name)
            return &t;
    }
    return nullptr;
}

Measurement EnvironmentInfo::tsharkMeasurement() const
{
    Measurement m;
    m.source = QStringLiteral("tshark --version");
    m.collectedAt = collectedAt;
    if (tsharkPresent) {
        static const QRegularExpression version(QStringLiteral("(\\d+\\.\\d+\\.\\d+)"));
        const auto match = version.match(tsharkVersionLine);
        m.state = MeasurementState::Ok;
        m.value = match.hasMatch() ? match.captured(1) : tsharkVersionLine;
        m.error.clear();
    } else {
        m.state = MeasurementState::Unavailable;
        m.error = QStringLiteral("tshark is not installed in %1. Install it with: sudo apt install tshark")
                      .arg(distroPretty.isEmpty() ? QStringLiteral("WSL") : distroPretty);
    }
    return m;
}

Measurement tsharkMeasurementForFailure(const ScriptResult &result)
{
    Measurement m;
    m.state = MeasurementState::Failed;
    m.source = QStringLiteral("tshark --version");
    m.collectedAt = result.finishedAt;
    m.error = QStringLiteral("environment check failed: %1").arg(result.message);
    return m;
}

// ---------------------------------------------------------------------------

EnvironmentService::EnvironmentService(WslRunner *runner, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
{
}

void EnvironmentService::check()
{
    if (m_checking)
        return;
    m_checking = true;
    emit checkStarted();

    ScriptRequest request;
    request.script = QStringLiteral("system/env_check.sh");
    request.timeoutMs = kTimeoutMs;
    m_runner->run(request, [this](const ScriptResult &result) {
        m_checking = false;
        if (!result.ok()) {
            emit checkFailed(result);
            return;
        }
        QString error;
        const auto info = EnvironmentInfo::fromEnvelope(result.envelope, &error);
        if (!info) {
            ScriptResult bad = result;
            bad.outcome = ScriptResult::Outcome::InvalidOutput;
            bad.message = error;
            emit checkFailed(bad);
            return;
        }
        m_last = info;
        emit checked(*info, result);
    });
}
