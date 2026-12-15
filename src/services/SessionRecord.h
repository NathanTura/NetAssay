#pragma once

#include "core/WslRunner.h"
#include "services/MonitorService.h"
#include "services/SpeedTestService.h"

#include <QHash>
#include <QObject>
#include <optional>

// Remembers what the backend scripts really returned since the app started.
// It listens to the script runner, so nothing can get into a report that did
// not come out of a script. It never runs anything itself.
class SessionRecord : public QObject
{
    Q_OBJECT

public:
    explicit SessionRecord(QObject *parent = nullptr);

    // The newest results of one script.
    struct Entry
    {
        std::optional<ScriptResult> good;   // the last success
        std::optional<ScriptResult> failed; // the last failure, only when newer than `good`
    };

    void listenTo(WslRunner *runner, MonitorService *monitor, SpeedTestService *speedTest);
    void add(const ScriptResult &result);

    Entry latest(const QString &script) const { return m_latest.value(script); }
    // Pings, traceroutes and DNS lookups in the order they were run (the last kMaxTests).
    const QList<ScriptResult> &tests() const { return m_tests; }
    QList<HostStats> monitoredHosts() const;
    std::optional<SpeedTestResult> speedTest() const;
    QString speedTestFailure() const { return m_speedFailure; } // only when newer than speedTest()

    QDateTime startedAt() const { return m_startedAt; }
    QString distro() const { return m_distro; }

    // For tests.
    void setMonitoredHosts(const QList<HostStats> &hosts) { m_testHosts = hosts; }
    void setSpeedTest(const SpeedTestResult &result) { m_testSpeed = result; }

    static constexpr int kMaxTests = 50;

signals:
    void changed();

private:
    QHash<QString, Entry> m_latest;
    QList<ScriptResult> m_tests;
    QList<HostStats> m_testHosts;
    std::optional<SpeedTestResult> m_testSpeed;
    QString m_speedFailure;
    QDateTime m_startedAt = QDateTime::currentDateTimeUtc();
    QString m_distro;
    MonitorService *m_monitor = nullptr;
    SpeedTestService *m_speedTest = nullptr;
};
