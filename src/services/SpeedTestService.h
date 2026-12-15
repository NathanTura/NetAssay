#pragma once

#include "core/WslRunner.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <optional>

// One direction of a speed test: bytes really transferred in seconds really elapsed.
struct SpeedTransfer
{
    qint64 bytes = 0;
    double seconds = 0;
    double mbps = 0; // megabits per second = bytes * 8 / seconds / 1,000,000
    qint64 probeBytes = 0;
    QString note;

    static std::optional<SpeedTransfer> fromJson(const QJsonValue &value);
    QJsonObject toJson() const;
};

// The "finished" line of backend/speedtest/speedtest.sh.
struct SpeedTestResult
{
    QDateTime time; // UTC
    bool complete = false;
    double durationSeconds = 0;
    QString serverHost, serverIp, serverSite;      // site = Cloudflare airport code, may be empty
    std::optional<double> latencyMs;               // median TCP handshake time
    std::optional<SpeedTransfer> download, upload; // empty = not measured
    qint64 dataUsedBytes = 0;
    QStringList errors;
    QStringList sources;

    static std::optional<SpeedTestResult> fromJson(const QJsonObject &line, QString *error);
    QJsonObject toJson() const;
    QString serverText() const;
    QString errorFor(const QString &phase) const; // "download" / "upload"
};

struct SpeedProgress
{
    QString phase; // "download" / "upload"
    qint64 bytes = 0;
    qint64 plannedBytes = 0;
    qint64 elapsedMs = 0;
};

// Runs the speed test on request (never automatically: it uses internet data)
// and keeps the history of finished tests in a JSON file.
class SpeedTestService : public QObject
{
    Q_OBJECT

public:
    explicit SpeedTestService(WslRunner *runner, QObject *parent = nullptr);

    void start(int maxMbPerDirection, int seconds);
    void stop();
    bool isRunning() const { return m_id != 0; }

    const QList<SpeedTestResult> &history() const { return m_history; } // newest first
    void clearHistory();
    static QString historyPath();

    // Handles one NDJSON line (public so tests can replay a recorded run).
    void handleLine(const QJsonObject &line);

    static constexpr int kMinMb = 2, kMaxMb = 90, kMinSeconds = 2, kMaxSeconds = 15, kMaxHistory = 200;

signals:
    void started();
    void latencyMeasured(double medianMs);
    void progress(const SpeedProgress &progress);
    void transferMeasured(const QString &phase, const SpeedTransfer &transfer); // one direction is done
    void finished(const SpeedTestResult &result);
    void failed(const ScriptResult &result); // includes Cancelled
    void historyChanged();

private:
    void loadHistory();
    void saveHistory() const;

    WslRunner *m_runner;
    quint64 m_id = 0;
    bool m_gotResult = false;
    QList<SpeedTestResult> m_history;
};
