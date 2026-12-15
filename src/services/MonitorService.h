#pragma once

#include "core/WslRunner.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <optional>

// One real check of one host (a "check" line from monitor.sh).
struct HostCheck
{
    QDateTime time;              // UTC, from the script
    bool online = false;
    bool resolved = false;
    std::optional<double> rttMs; // only when a reply arrived
    QString address;
    QString error;               // ping's message when not online

    static std::optional<HostCheck> fromLine(const QJsonObject &line, QString *host);
};

// Everything known about one monitored host, computed from its checks only.
struct HostStats
{
    enum class State { Pending, Online, Offline, Unresolved };

    explicit HostStats(QString hostName = {})
        : host(std::move(hostName))
    {
    }

    QString host;
    State state = State::Pending; // Pending = not checked yet in this session
    int checks = 0;
    int successes = 0;
    std::optional<double> lastRttMs;
    std::optional<double> minRttMs, maxRttMs;
    double rttSum = 0;           // for the average over successful checks
    QDateTime lastCheck;
    QDateTime lastSuccess;       // invalid = never answered in this session
    QString lastError;
    QString address;
    QList<HostCheck> history;    // newest last, at most kHistory

    static constexpr int kHistory = 120;

    void add(const HostCheck &check);
    std::optional<double> availabilityPercent() const; // empty until the first check
    std::optional<double> avgRttMs() const;            // empty until the first reply
    static QString stateName(State state);
};

// Keeps one long-lived monitor.sh stream running for the configured hosts.
// The stream stops by itself after kSessionSeconds and is restarted here, so
// nothing runs indefinitely; changing the host list or interval restarts it.
class MonitorService : public QObject
{
    Q_OBJECT

public:
    explicit MonitorService(WslRunner *runner, QObject *parent = nullptr);
    ~MonitorService() override;

    // Validated host list (max kMaxHosts, duplicates removed). Returns an error
    // sentence for a rejected host, or an empty string.
    QString addHost(const QString &host);
    void removeHost(const QString &host);
    void setHosts(const QStringList &hosts); // invalid entries are dropped
    QStringList hosts() const { return m_hosts; }

    void setIntervalSeconds(int seconds); // 2-300
    int intervalSeconds() const { return m_interval; }
    int timeoutSeconds() const;           // per check, below the interval

    void start();
    void stop();
    bool isRunning() const { return m_wanted; }
    QString statusText() const { return m_status; }

    const HostStats *stats(const QString &host) const;
    QDateTime sessionStartedAt() const { return m_sessionStarted; }

    // Feeds one NDJSON line (also used by tests with recorded output).
    void handleLine(const QJsonObject &line);

    QString checkCommand() const; // the command each check runs

    static constexpr int kMaxHosts = 20;
    static constexpr int kSessionSeconds = 3600;
    static constexpr int kRetryMs = 10000;

signals:
    void hostsChanged();
    void hostUpdated(const QString &host);
    void runningChanged(bool running);
    void statusChanged(const QString &status);

private:
    void launch();
    void restartIfRunning();
    void setStatus(const QString &status);

    WslRunner *m_runner;
    QStringList m_hosts;
    QHash<QString, HostStats> m_stats;
    int m_interval = 5;
    bool m_wanted = false;
    quint64 m_streamId = 0;
    quint64 m_generation = 0;
    QString m_status = QStringLiteral("Stopped");
    QDateTime m_sessionStarted;
};
