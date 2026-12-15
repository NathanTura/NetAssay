#include "services/SessionRecord.h"

SessionRecord::SessionRecord(QObject *parent)
    : QObject(parent)
{
}

void SessionRecord::listenTo(WslRunner *runner, MonitorService *monitor, SpeedTestService *speedTest)
{
    m_distro = runner->config().distro;
    m_monitor = monitor;
    m_speedTest = speedTest;
    connect(runner, &WslRunner::finished, this, [this](quint64, const ScriptResult &result) { add(result); });
    connect(speedTest, &SpeedTestService::finished, this, [this] {
        m_speedFailure.clear();
        emit changed();
    });
    connect(speedTest, &SpeedTestService::failed, this, [this](const ScriptResult &result) {
        if (result.outcome == ScriptResult::Outcome::Cancelled)
            return;
        m_speedFailure = result.message;
        emit changed();
    });
}

void SessionRecord::add(const ScriptResult &result)
{
    // Stopped by the user or refused before it ran: no measurement took place.
    if (result.outcome == ScriptResult::Outcome::Cancelled || result.outcome == ScriptResult::Outcome::Rejected)
        return;
    static const QStringList single{QStringLiteral("system/env_check.sh"), QStringLiteral("utilities/system_info.sh"),
                                    QStringLiteral("network/interfaces.sh"), QStringLiteral("connections/sockets.sh")};
    if (single.contains(result.script)) {
        Entry &e = m_latest[result.script];
        if (result.ok()) {
            e.good = result;
            e.failed.reset();
        } else {
            e.failed = result;
        }
        emit changed();
    } else if (result.script.startsWith(QLatin1String("diagnostics/"))) {
        m_tests << result;
        if (m_tests.size() > kMaxTests)
            m_tests.removeFirst();
        emit changed();
    }
}

QList<HostStats> SessionRecord::monitoredHosts() const
{
    if (!m_monitor)
        return m_testHosts;
    QList<HostStats> list;
    for (const QString &host : m_monitor->hosts()) {
        if (const HostStats *s = m_monitor->stats(host); s && s->checks > 0)
            list << *s;
    }
    return list;
}

std::optional<SpeedTestResult> SessionRecord::speedTest() const
{
    if (!m_speedTest)
        return m_testSpeed;
    return m_speedTest->history().isEmpty() ? std::nullopt : std::optional(m_speedTest->history().first());
}
