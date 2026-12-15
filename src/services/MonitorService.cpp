#include "services/MonitorService.h"

#include "core/InputValidator.h"

#include <QTimer>

// ---- HostCheck / HostStats --------------------------------------------------

std::optional<HostCheck> HostCheck::fromLine(const QJsonObject &line, QString *host)
{
    if (line.value(QStringLiteral("type")).toString() != QLatin1String("check"))
        return std::nullopt;
    HostCheck c;
    if (host)
        *host = line.value(QStringLiteral("host")).toString();
    c.time = QDateTime::fromString(line.value(QStringLiteral("time")).toString(), Qt::ISODateWithMs);
    c.online = line.value(QStringLiteral("online")).toBool();
    c.resolved = line.value(QStringLiteral("resolved")).toBool();
    const QJsonValue rtt = line.value(QStringLiteral("rtt_ms"));
    if (rtt.isDouble())
        c.rttMs = rtt.toDouble();
    c.address = line.value(QStringLiteral("address")).toString();
    c.error = line.value(QStringLiteral("error")).toString();
    return c;
}

void HostStats::add(const HostCheck &check)
{
    ++checks;
    lastCheck = check.time;
    if (!check.address.isEmpty())
        address = check.address;
    if (check.online && check.rttMs) {
        ++successes;
        state = State::Online;
        lastSuccess = check.time;
        lastRttMs = check.rttMs;
        rttSum += *check.rttMs;
        minRttMs = minRttMs ? qMin(*minRttMs, *check.rttMs) : *check.rttMs;
        maxRttMs = maxRttMs ? qMax(*maxRttMs, *check.rttMs) : *check.rttMs;
        lastError.clear();
    } else {
        state = check.resolved ? State::Offline : State::Unresolved;
        lastRttMs.reset(); // the latest check had no reply: no current latency
        lastError = check.error;
    }
    history.append(check);
    while (history.size() > kHistory)
        history.removeFirst();
}

std::optional<double> HostStats::availabilityPercent() const
{
    if (checks == 0)
        return std::nullopt;
    return 100.0 * successes / checks;
}

std::optional<double> HostStats::avgRttMs() const
{
    if (successes == 0)
        return std::nullopt;
    return rttSum / successes;
}

static QString hostCount(const QStringList &hosts)
{
    return hosts.size() == 1 ? QStringLiteral("1 host") : QStringLiteral("%1 hosts").arg(hosts.size());
}

QString HostStats::stateName(State state)
{
    switch (state) {
    case State::Pending:    return QStringLiteral("Pending");
    case State::Online:     return QStringLiteral("Online");
    case State::Offline:    return QStringLiteral("Offline");
    case State::Unresolved: return QStringLiteral("Unresolved");
    }
    return {};
}

// ---- MonitorService ---------------------------------------------------------------

MonitorService::MonitorService(WslRunner *runner, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
{
}

MonitorService::~MonitorService()
{
    m_wanted = false;
    if (m_streamId && m_runner)
        m_runner->cancel(m_streamId);
}

QString MonitorService::addHost(const QString &host)
{
    const QString h = host.trimmed();
    if (const QString why = InputValidator::targetProblem(h); !why.isEmpty())
        return why;
    if (m_hosts.contains(h, Qt::CaseInsensitive))
        return QStringLiteral("%1 is already monitored.").arg(h);
    if (m_hosts.size() >= kMaxHosts)
        return QStringLiteral("At most %1 hosts can be monitored at once.").arg(kMaxHosts);
    m_hosts << h;
    m_stats.insert(h, HostStats(h));
    emit hostsChanged();
    restartIfRunning();
    return {};
}

void MonitorService::removeHost(const QString &host)
{
    if (!m_hosts.removeOne(host))
        return;
    m_stats.remove(host);
    emit hostsChanged();
    if (m_hosts.isEmpty())
        stop();
    else
        restartIfRunning();
}

void MonitorService::setHosts(const QStringList &hosts)
{
    m_hosts.clear();
    m_stats.clear();
    for (const QString &h : hosts) {
        const QString t = h.trimmed();
        if (InputValidator::isTarget(t) && !m_hosts.contains(t, Qt::CaseInsensitive) && m_hosts.size() < kMaxHosts) {
            m_hosts << t;
            m_stats.insert(t, HostStats(t));
        }
    }
    emit hostsChanged();
    restartIfRunning();
}

void MonitorService::setIntervalSeconds(int seconds)
{
    seconds = qBound(2, seconds, 300);
    if (seconds == m_interval)
        return;
    m_interval = seconds;
    restartIfRunning();
}

int MonitorService::timeoutSeconds() const
{
    return qBound(1, m_interval - 1, 2); // at most 2 s per reply, always below the interval
}

QString MonitorService::checkCommand() const
{
    return QStringLiteral("ping -c 1 -W %1 -n <host>   every %2 s").arg(timeoutSeconds()).arg(m_interval);
}

const HostStats *MonitorService::stats(const QString &host) const
{
    const auto it = m_stats.constFind(host);
    return it == m_stats.constEnd() ? nullptr : &it.value();
}

void MonitorService::start()
{
    if (m_hosts.isEmpty()) {
        setStatus(QStringLiteral("Add a host to start monitoring."));
        return;
    }
    if (m_wanted)
        return;
    m_wanted = true;
    emit runningChanged(true);
    launch();
}

void MonitorService::stop()
{
    const bool was = m_wanted;
    m_wanted = false;
    ++m_generation; // ignore anything the old stream still reports
    if (m_streamId)
        m_runner->cancel(m_streamId);
    m_streamId = 0;
    setStatus(QStringLiteral("Stopped"));
    if (was)
        emit runningChanged(false);
}

void MonitorService::restartIfRunning()
{
    if (!m_wanted)
        return;
    ++m_generation;
    if (m_streamId)
        m_runner->cancel(m_streamId);
    m_streamId = 0;
    launch();
}

void MonitorService::launch()
{
    if (!m_wanted || m_hosts.isEmpty())
        return;
    QStringList args{QString::number(m_interval), QString::number(timeoutSeconds()),
                     QString::number(kSessionSeconds)};
    args += m_hosts;
    const quint64 generation = ++m_generation;
    setStatus(QStringLiteral("Starting…"));
    m_streamId = m_runner->runStream(
        {QStringLiteral("monitoring/monitor.sh"), args, (kSessionSeconds + 60) * 1000},
        [this, generation](const QJsonObject &line) {
            if (generation == m_generation)
                handleLine(line);
        },
        [this, generation](const ScriptResult &result) {
            if (generation != m_generation)
                return; // an old stream we replaced or stopped
            m_streamId = 0;
            if (!m_wanted)
                return;
            if (result.ok()) {
                launch(); // session limit reached: continue seamlessly
                return;
            }
            if (result.outcome == ScriptResult::Outcome::Rejected) {
                // A configuration problem: retrying cannot help.
                m_wanted = false;
                setStatus(QStringLiteral("Monitor could not start: %1").arg(result.message));
                emit runningChanged(false);
                return;
            }
            setStatus(QStringLiteral("Monitor stopped (%1): %2. Retrying in %3 s.")
                          .arg(ScriptResult::outcomeName(result.outcome), result.message)
                          .arg(kRetryMs / 1000));
            QTimer::singleShot(kRetryMs, this, [this, generation] {
                if (m_wanted && generation == m_generation && !m_streamId)
                    launch();
            });
        });
}

void MonitorService::handleLine(const QJsonObject &line)
{
    const QString type = line.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("started")) {
        m_sessionStarted = QDateTime::fromString(line.value(QStringLiteral("time")).toString(), Qt::ISODateWithMs);
        setStatus(QStringLiteral("Monitoring %1 every %2 s").arg(hostCount(m_hosts)).arg(m_interval));
        return;
    }
    if (type == QLatin1String("check")) {
        QString host;
        const auto check = HostCheck::fromLine(line, &host);
        auto it = m_stats.find(host);
        if (!check || it == m_stats.end())
            return; // a host that was removed meanwhile
        it->add(*check);
        emit hostUpdated(host);
        return;
    }
    if (type == QLatin1String("round")) {
        setStatus(QStringLiteral("Monitoring %1 every %2 s · round %3")
                      .arg(hostCount(m_hosts)).arg(m_interval).arg(line.value(QStringLiteral("round")).toInt()));
    }
}

void MonitorService::setStatus(const QString &status)
{
    if (status == m_status)
        return;
    m_status = status;
    emit statusChanged(status);
}
