#include "services/SpeedTestService.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace {

QString str(const QJsonObject &o, const char *key)
{
    return o.value(QLatin1String(key)).toString();
}

QJsonValue orNull(const std::optional<SpeedTransfer> &t)
{
    return t ? QJsonValue(t->toJson()) : QJsonValue(QJsonValue::Null);
}

} // namespace

std::optional<SpeedTransfer> SpeedTransfer::fromJson(const QJsonValue &value)
{
    const QJsonObject o = value.toObject();
    SpeedTransfer t;
    t.bytes = o.value(QStringLiteral("bytes")).toInteger();
    t.seconds = o.value(QStringLiteral("seconds")).toDouble();
    if (t.bytes <= 0 || t.seconds <= 0)
        return std::nullopt; // nothing was really transferred: no figure
    t.mbps = double(t.bytes) * 8.0 / t.seconds / 1e6;
    t.probeBytes = o.value(QStringLiteral("probe_bytes")).toInteger();
    t.note = str(o, "note");
    return t;
}

QJsonObject SpeedTransfer::toJson() const
{
    return {{QStringLiteral("bytes"), bytes},
            {QStringLiteral("seconds"), seconds},
            {QStringLiteral("mbps"), mbps},
            {QStringLiteral("probe_bytes"), probeBytes},
            {QStringLiteral("note"), note}};
}

std::optional<SpeedTestResult> SpeedTestResult::fromJson(const QJsonObject &line, QString *error)
{
    SpeedTestResult r;
    r.time = QDateTime::fromString(str(line, "time"), Qt::ISODate);
    if (str(line, "type") != QLatin1String("finished") || !r.time.isValid()) {
        if (error)
            *error = QStringLiteral("not a finished speed test");
        return std::nullopt;
    }
    r.durationSeconds = line.value(QStringLiteral("duration_s")).toDouble();
    const QJsonObject server = line.value(QStringLiteral("server")).toObject();
    r.serverHost = str(server, "host");
    r.serverIp = str(server, "ip");
    r.serverSite = str(server, "site");
    const QJsonValue median = line.value(QStringLiteral("latency")).toObject().value(QStringLiteral("median_ms"));
    if (median.isDouble())
        r.latencyMs = median.toDouble();
    r.download = SpeedTransfer::fromJson(line.value(QStringLiteral("download")));
    r.upload = SpeedTransfer::fromJson(line.value(QStringLiteral("upload")));
    r.complete = r.download && r.upload;
    r.dataUsedBytes = line.value(QStringLiteral("data_used_bytes")).toInteger();
    for (const QJsonValue &e : line.value(QStringLiteral("errors")).toArray())
        r.errors << str(e.toObject(), "message");
    for (const QJsonValue &v : line.value(QStringLiteral("sources")).toArray())
        r.sources << v.toString();
    return r;
}

QJsonObject SpeedTestResult::toJson() const
{
    QJsonArray errorArray;
    for (const QString &e : errors)
        errorArray << QJsonObject{{QStringLiteral("message"), e}};
    QJsonObject o{{QStringLiteral("type"), QStringLiteral("finished")},
                  {QStringLiteral("time"), time.toUTC().toString(Qt::ISODate)},
                  {QStringLiteral("duration_s"), durationSeconds},
                  {QStringLiteral("server"), QJsonObject{{QStringLiteral("host"), serverHost},
                                                         {QStringLiteral("ip"), serverIp},
                                                         {QStringLiteral("site"), serverSite}}},
                  {QStringLiteral("download"), orNull(download)},
                  {QStringLiteral("upload"), orNull(upload)},
                  {QStringLiteral("data_used_bytes"), dataUsedBytes},
                  {QStringLiteral("errors"), errorArray},
                  {QStringLiteral("sources"), QJsonArray::fromStringList(sources)}};
    if (latencyMs)
        o.insert(QStringLiteral("latency"), QJsonObject{{QStringLiteral("median_ms"), *latencyMs}});
    return o;
}

QString SpeedTestResult::serverText() const
{
    return serverSite.isEmpty() ? serverHost : QStringLiteral("%1 (site %2)").arg(serverHost, serverSite);
}

QString SpeedTestResult::errorFor(const QString &phase) const
{
    for (const QString &e : errors) {
        if (!e.startsWith(phase))
            continue;
        QString reason = e.mid(phase.size()); // the caller knows the phase
        while (reason.startsWith(QLatin1Char(':')) || reason.startsWith(QLatin1Char(' ')))
            reason.remove(0, 1);
        return reason.left(1).toUpper() + reason.mid(1);
    }
    return {};
}

// ---------------------------------------------------------------------------

SpeedTestService::SpeedTestService(WslRunner *runner, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
{
    loadHistory();
}

void SpeedTestService::start(int maxMb, int seconds)
{
    if (isRunning())
        return;
    maxMb = qBound(kMinMb, maxMb, kMaxMb);
    seconds = qBound(kMinSeconds, seconds, kMaxSeconds);
    m_gotResult = false;
    // Latency and probes: up to ~130 s on a very bad link; main transfers: 3x the target each.
    const int timeoutMs = (130 + seconds * 6) * 1000;
    m_id = m_runner->runStream(
        {QStringLiteral("speedtest/speedtest.sh"), {QString::number(maxMb), QString::number(seconds)}, timeoutMs},
        [this](const QJsonObject &line) { handleLine(line); },
        [this](const ScriptResult &result) {
            m_id = 0;
            if (m_gotResult)
                return; // finished() was already reported from the stream
            ScriptResult r = result;
            if (r.ok()) {
                r.outcome = ScriptResult::Outcome::InvalidOutput;
                r.message = QStringLiteral("the test ended without a result");
            }
            emit failed(r);
        });
    emit started();
}

void SpeedTestService::stop()
{
    if (m_id)
        m_runner->cancel(m_id);
}

void SpeedTestService::handleLine(const QJsonObject &line)
{
    const QString type = str(line, "type");
    if (type == QLatin1String("latency")) {
        emit latencyMeasured(line.value(QStringLiteral("median_ms")).toDouble());
    } else if (type == QLatin1String("progress")) {
        emit progress({str(line, "phase"), line.value(QStringLiteral("bytes")).toInteger(),
                       line.value(QStringLiteral("planned_bytes")).toInteger(),
                       line.value(QStringLiteral("elapsed_ms")).toInteger()});
    } else if (type == QLatin1String("download") || type == QLatin1String("upload")) {
        if (const auto transfer = SpeedTransfer::fromJson(line))
            emit transferMeasured(type, *transfer);
    } else if (type == QLatin1String("finished")) {
        const auto result = SpeedTestResult::fromJson(line, nullptr);
        if (!result)
            return;
        m_gotResult = true;
        m_history.prepend(*result);
        while (m_history.size() > kMaxHistory)
            m_history.removeLast();
        saveHistory();
        emit historyChanged();
        emit finished(*result);
    }
}

QString SpeedTestService::historyPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
           + QStringLiteral("/speedtest_history.json");
}

void SpeedTestService::loadHistory()
{
    QFile f(historyPath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonArray array = QJsonDocument::fromJson(f.readAll()).array();
    for (const QJsonValue &v : array) {
        if (const auto r = SpeedTestResult::fromJson(v.toObject(), nullptr))
            m_history << *r;
    }
}

void SpeedTestService::saveHistory() const
{
    QJsonArray array;
    for (const SpeedTestResult &r : m_history)
        array << r.toJson();
    QDir().mkpath(QFileInfo(historyPath()).absolutePath());
    QSaveFile f(historyPath()); // atomic: a crash cannot leave half a file
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(array).toJson()) < 0 || !f.commit())
        qWarning("could not save the speed test history: %s", qPrintable(f.errorString()));
}

void SpeedTestService::clearHistory()
{
    m_history.clear();
    saveHistory();
    emit historyChanged();
}
