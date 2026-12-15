#pragma once

#include "core/BackendConfig.h"

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QQueue>
#include <QStringList>
#include <functional>

class QProcess;
class QTimer;

// What to run: a script from the backend folder (relative path such as
// "system/env_check.sh") and its arguments as a list. Arguments are never
// joined into a shell command line.
struct ScriptRequest
{
    QString script;
    QStringList args;
    int timeoutMs = 15000;
};

// Everything that happened, classified.
struct ScriptResult
{
    enum class Outcome {
        Ok,             // exit 0 and a valid JSON envelope (status ok or partial)
        ScriptError,    // the script ran and reported failure (non-zero exit)
        Timeout,        // stopped because it ran longer than the request allowed
        InvalidOutput,  // the script broke the contract (stdout is not an envelope)
        WslUnavailable, // wsl.exe ran but the distribution could not be used
        StartFailed,    // wsl.exe itself could not be started
        Rejected,       // the request was refused before anything ran
        Cancelled       // stopped on request
    };

    Outcome outcome = Outcome::Rejected;
    QString script;
    QStringList args;
    int exitCode = -1;
    QJsonObject envelope;   // the parsed envelope, when there was one
    QString envelopeStatus; // "ok", "partial" or "error"
    QString stdoutText;
    QString stderrText;
    QString message;        // short human explanation when not Ok
    QString commandLine;    // what was executed, for logs and the learner
    QDateTime startedAt;
    QDateTime finishedAt;
    qint64 elapsedMs = 0;

    bool ok() const { return outcome == Outcome::Ok; }
    static QString outcomeName(Outcome outcome);
};

// Runs backend scripts inside WSL with QProcess, asynchronously.
//
//   wsl.exe -d <distro> --exec /usr/bin/timeout --kill-after=2 <secs>
//           /usr/bin/bash /mnt/c/.../backend/<script> <args...>
//
// Two timeouts: timeout(1) stops the script inside Linux, and a Qt-side
// watchdog kills wsl.exe if that ever fails. Results arrive through the
// callback / finished() signal; nothing here blocks the GUI thread.
class WslRunner : public QObject
{
    Q_OBJECT

public:
    using Callback = std::function<void(const ScriptResult &)>;
    using LineCallback = std::function<void(const QJsonObject &)>;

    explicit WslRunner(BackendConfig config, QObject *parent = nullptr);
    ~WslRunner() override;

    const BackendConfig &config() const { return m_config; }

    // Queues a run and returns its id (> 0). A rejected request finishes
    // immediately (asynchronously) with Outcome::Rejected.
    quint64 run(const ScriptRequest &request, Callback done = {});

    // Streaming run for long-lived scripts that print NDJSON (one JSON object
    // per line). onLine is called for every complete line as soon as it
    // arrives; done is called once at the end, classified like run(). A clean
    // exit (0) is Ok; no final envelope is required.
    quint64 runStream(const ScriptRequest &request, LineCallback onLine, Callback done);

    void cancel(quint64 id);
    void cancelAll();
    int activeCount() const { return int(m_active.size()); }
    int queuedCount() const { return int(m_queue.size()); }

    static constexpr int kMaxConcurrent = 4;
    static constexpr qint64 kMaxOutputBytes = 16 * 1024 * 1024;
    static constexpr qint64 kMaxLineBytes = 1024 * 1024; // a stream line longer than this is a broken contract
    static constexpr int kWatchdogGraceMs = 5000;
    static constexpr int kMaxRunMs = 600 * 1000;      // one-shot scripts
    static constexpr int kMaxStreamMs = 7200 * 1000;  // one streaming session

    // The display form of a command (quoted like a shell would need), for logs.
    static QString displayCommand(const QString &program, const QStringList &args);

signals:
    void started(quint64 id, const QString &commandLine);
    void finished(quint64 id, const ScriptResult &result);

private:
    struct Job;

    QString validate(const ScriptRequest &request, bool streaming) const;
    quint64 enqueue(const ScriptRequest &request, Callback done, LineCallback onLine);
    void drainLines(Job *job, bool flush);
    void startNext();
    void startJob(Job *job);
    void complete(Job *job, ScriptResult result);
    ScriptResult classify(Job *job, int exitCode, bool crashed) const;

    BackendConfig m_config;
    quint64 m_nextId = 1;
    QQueue<Job *> m_queue;
    QHash<quint64, Job *> m_active;
};
