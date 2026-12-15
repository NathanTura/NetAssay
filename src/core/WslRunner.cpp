#include "core/WslRunner.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QLoggingCategory>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

Q_LOGGING_CATEGORY(lcRunner, "assay.runner")

struct WslRunner::Job
{
    quint64 id = 0;
    ScriptRequest request;
    Callback done;
    QProcess *process = nullptr;
    QTimer *watchdog = nullptr;
    QElapsedTimer clock;
    QDateTime startedAt;
    QByteArray out;
    QByteArray err;
    QString commandLine;
    bool timedOut = false;
    bool cancelled = false;
    bool overflow = false;
    bool finished = false;

    // Streaming mode.
    bool streaming = false;
    WslRunner::LineCallback onLine;
    QByteArray lineBuffer;
    QJsonObject lastObject;
    int lines = 0;
    int badLines = 0;
};

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {

// Ties a wsl.exe process to this application: if the application crashes or is
// ended in the Task Manager, Windows ends wsl.exe too, and with it the script in
// Ubuntu. Without this a monitor would go on until its own time limit.
void endWithThisApp(qint64 processId)
{
#ifdef Q_OS_WIN
    static const HANDLE job = [] { // stays open until the application ends
        HANDLE h = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (h && !SetInformationJobObject(h, JobObjectExtendedLimitInformation, &limits, sizeof limits)) {
            CloseHandle(h);
            h = nullptr;
        }
        return h;
    }();
    if (!job)
        return;
    if (HANDLE process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(processId))) {
        AssignProcessToJobObject(job, process);
        CloseHandle(process);
    }
#else
    Q_UNUSED(processId)
#endif
}

QString shellQuote(const QString &arg)
{
    static const QRegularExpression safe(QStringLiteral("^[A-Za-z0-9_@%+=:,./-]+$"));
    if (!arg.isEmpty() && safe.match(arg).hasMatch())
        return arg;
    QString q = arg;
    q.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + q + QLatin1Char('\'');
}

QString firstErrorMessage(const QJsonObject &envelope)
{
    const QJsonArray errors = envelope.value(QStringLiteral("errors")).toArray();
    if (errors.isEmpty())
        return {};
    const QJsonObject e = errors.first().toObject();
    return e.value(QStringLiteral("message")).toString();
}

QString clipped(const QString &text, int max = 300)
{
    // One line: messages end up in table cells, tooltips and the status bar.
    const QString t = text.simplified();
    return t.size() <= max ? t : t.left(max) + QStringLiteral("…");
}

} // namespace

QString ScriptResult::outcomeName(Outcome outcome)
{
    switch (outcome) {
    case Outcome::Ok:             return QStringLiteral("ok");
    case Outcome::ScriptError:    return QStringLiteral("script-error");
    case Outcome::Timeout:        return QStringLiteral("timeout");
    case Outcome::InvalidOutput:  return QStringLiteral("invalid-output");
    case Outcome::WslUnavailable: return QStringLiteral("wsl-unavailable");
    case Outcome::StartFailed:    return QStringLiteral("start-failed");
    case Outcome::Rejected:       return QStringLiteral("rejected");
    case Outcome::Cancelled:      return QStringLiteral("cancelled");
    }
    return QStringLiteral("unknown");
}

WslRunner::WslRunner(BackendConfig config, QObject *parent)
    : QObject(parent)
    , m_config(std::move(config))
{
}

WslRunner::~WslRunner()
{
    // Do not leave wsl.exe children running when the app closes.
    for (Job *job : std::as_const(m_active)) {
        job->finished = true;
        if (job->process) {
            job->process->disconnect();
            job->process->kill();
            job->process->waitForFinished(1000);
        }
        delete job;
    }
    qDeleteAll(m_queue);
}

QString WslRunner::displayCommand(const QString &program, const QStringList &args)
{
    QStringList parts{program};
    for (const QString &a : args)
        parts << shellQuote(a);
    return parts.join(QLatin1Char(' '));
}

QString WslRunner::validate(const ScriptRequest &request, bool streaming) const
{
    // Script: a relative path inside backend/, lower-case words, ending in .sh.
    static const QRegularExpression scriptPattern(
        QStringLiteral("^[a-z0-9_]+(/[a-z0-9_]+)*\\.sh$"));
    if (!scriptPattern.match(request.script).hasMatch())
        return QStringLiteral("script name '%1' is not an allowed backend path").arg(request.script);
    if (m_config.backendDir.isEmpty())
        return QStringLiteral("backend folder not found (it must contain lib/common.sh)");
    const QString file = m_config.backendDir + QLatin1Char('/') + request.script;
    if (!QFileInfo(file).isFile())
        return QStringLiteral("backend script not found: %1").arg(file);
    if (WslPath::fromWindows(file).isEmpty())
        return QStringLiteral("cannot translate %1 to a WSL path").arg(file);

    if (request.args.size() > 64)
        return QStringLiteral("too many arguments (%1, limit 64)").arg(request.args.size());
    for (const QString &a : request.args) {
        if (a.size() > 4096)
            return QStringLiteral("argument longer than 4096 characters");
        for (const QChar c : a) {
            if (c.unicode() < 0x20 || c.unicode() == 0x7f)
                return QStringLiteral("arguments may not contain control characters");
        }
    }
    // One-shot runs: at most 10 minutes. Streams (long-lived monitors): at most
    // 2 hours per session; the caller restarts a new session after that.
    const int maxMs = streaming ? kMaxStreamMs : kMaxRunMs;
    if (request.timeoutMs < 1000 || request.timeoutMs > maxMs)
        return QStringLiteral("timeout must be between 1 and %1 seconds").arg(maxMs / 1000);
    return {};
}

quint64 WslRunner::run(const ScriptRequest &request, Callback done)
{
    return enqueue(request, std::move(done), {});
}

quint64 WslRunner::runStream(const ScriptRequest &request, LineCallback onLine, Callback done)
{
    return enqueue(request, std::move(done), std::move(onLine));
}

quint64 WslRunner::enqueue(const ScriptRequest &request, Callback done, LineCallback onLine)
{
    auto *job = new Job;
    job->id = m_nextId++;
    job->request = request;
    job->done = std::move(done);
    job->streaming = static_cast<bool>(onLine);
    job->onLine = std::move(onLine);

    const QString problem = validate(request, job->streaming);
    if (!problem.isEmpty()) {
        // Report asynchronously so callers always get the result the same way.
        ScriptResult result;
        result.outcome = ScriptResult::Outcome::Rejected;
        result.script = request.script;
        result.args = request.args;
        result.message = problem;
        result.startedAt = result.finishedAt = QDateTime::currentDateTimeUtc();
        qCWarning(lcRunner) << "rejected" << request.script << ":" << problem;
        QTimer::singleShot(0, this, [this, job, result] { complete(job, result); });
        return job->id;
    }

    m_queue.enqueue(job);
    startNext();
    return job->id;
}

void WslRunner::startNext()
{
    while (m_active.size() < kMaxConcurrent && !m_queue.isEmpty()) {
        Job *job = m_queue.dequeue();
        m_active.insert(job->id, job);
        startJob(job);
    }
}

void WslRunner::startJob(Job *job)
{
    const int seconds = (job->request.timeoutMs + 999) / 1000;
    const QString scriptPath =
        WslPath::fromWindows(m_config.backendDir + QLatin1Char('/') + job->request.script);

    QStringList args{QStringLiteral("-d"), m_config.distro, QStringLiteral("--exec"),
                     QStringLiteral("/usr/bin/timeout"), QStringLiteral("--kill-after=2"),
                     QString::number(seconds), QStringLiteral("/usr/bin/bash"), scriptPath};
    args += job->request.args;
    job->commandLine = displayCommand(m_config.wslExecutable, args);

    job->process = new QProcess(this);
    // WSL_UTF8=1: wsl.exe prints its own messages in UTF-8 instead of UTF-16.
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("WSL_UTF8"), QStringLiteral("1"));
    job->process->setProcessEnvironment(env);

    connect(job->process, &QProcess::readyReadStandardOutput, this, [this, job] {
        if (job->streaming) {
            job->lineBuffer += job->process->readAllStandardOutput();
            drainLines(job, false);
            return;
        }
        job->out += job->process->readAllStandardOutput();
        if (job->out.size() > kMaxOutputBytes && !job->overflow) {
            job->overflow = true;
            job->process->kill();
        }
    });
    connect(job->process, &QProcess::readyReadStandardError, this, [job] {
        job->err += job->process->readAllStandardError();
        if (job->err.size() > kMaxOutputBytes)
            job->err = job->err.right(kMaxOutputBytes);
    });
    connect(job->process, &QProcess::finished, this,
            [this, job](int exitCode, QProcess::ExitStatus status) {
                if (job->streaming) {
                    job->lineBuffer += job->process->readAllStandardOutput();
                    drainLines(job, true);
                } else {
                    job->out += job->process->readAllStandardOutput();
                }
                job->err += job->process->readAllStandardError();
                complete(job, classify(job, exitCode, status == QProcess::CrashExit));
            });
    connect(job->process, &QProcess::started, this, [job] { endWithThisApp(job->process->processId()); });
    connect(job->process, &QProcess::errorOccurred, this, [this, job](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return; // other errors are followed by finished()
        ScriptResult r;
        r.outcome = ScriptResult::Outcome::StartFailed;
        r.message = QStringLiteral("could not start %1: %2")
                        .arg(m_config.wslExecutable, job->process->errorString());
        complete(job, r);
    });

    // Watchdog: if timeout(1) inside Linux did not stop it, kill wsl.exe.
    job->watchdog = new QTimer(this);
    job->watchdog->setSingleShot(true);
    connect(job->watchdog, &QTimer::timeout, this, [job] {
        job->timedOut = true;
        if (job->process)
            job->process->kill();
    });

    job->startedAt = QDateTime::currentDateTimeUtc();
    job->clock.start();
    qCInfo(lcRunner).noquote() << "run" << job->id << job->commandLine;
    emit started(job->id, job->commandLine);
    job->process->start(m_config.wslExecutable, args);
    job->watchdog->start(job->request.timeoutMs + kWatchdogGraceMs);
}

static QString noResult(int exitCode)
{
    return QStringLiteral("the script ended without a result (exit code %1); WSL may have been stopped").arg(exitCode);
}

ScriptResult WslRunner::classify(Job *job, int exitCode, bool crashed) const
{
    ScriptResult r;
    r.exitCode = exitCode;
    r.stdoutText = QString::fromUtf8(job->out);
    r.stderrText = QString::fromUtf8(job->err);
    const int seconds = (job->request.timeoutMs + 999) / 1000;

    if (job->cancelled) {
        r.outcome = ScriptResult::Outcome::Cancelled;
        r.message = QStringLiteral("stopped on request");
        return r;
    }
    if (job->timedOut) {
        r.outcome = ScriptResult::Outcome::Timeout;
        r.message = QStringLiteral("no answer within %1 s; wsl.exe was killed").arg(seconds);
        return r;
    }
    if (job->overflow) {
        r.outcome = ScriptResult::Outcome::InvalidOutput;
        r.message = QStringLiteral("output exceeded %1 MB and was stopped").arg(kMaxOutputBytes / (1024 * 1024));
        return r;
    }
    // timeout(1) exits 124 when it stopped the command, 137 if it had to KILL it.
    if (exitCode == 124 || exitCode == 137) {
        r.outcome = ScriptResult::Outcome::Timeout;
        r.message = QStringLiteral("stopped by timeout after %1 s").arg(seconds);
        return r;
    }
    // wsl.exe's own failures (unknown distro, WSL disabled, ...): exit -1 and
    // a "Wsl/..." error code in its output.
    const QString combined = r.stdoutText + QLatin1Char('\n') + r.stderrText;
    if (exitCode == -1 || combined.contains(QStringLiteral("Error code: Wsl/"))) {
        r.outcome = ScriptResult::Outcome::WslUnavailable;
        r.message = clipped(combined.isEmpty() ? QStringLiteral("wsl.exe failed") : combined);
        return r;
    }
    if (crashed) {
        r.outcome = ScriptResult::Outcome::ScriptError;
        r.message = QStringLiteral("wsl.exe crashed");
        return r;
    }

    if (job->streaming) {
        // A stream ends cleanly with exit 0. On failure the script usually
        // printed a normal error envelope as its last line.
        const QJsonObject &last = job->lastObject;
        if (last.value(QStringLiteral("schema")).toInt() == 1) {
            r.envelope = last;
            r.envelopeStatus = last.value(QStringLiteral("status")).toString();
        }
        if (exitCode == 0) {
            r.outcome = ScriptResult::Outcome::Ok;
            if (job->badLines > 0)
                r.message = QStringLiteral("%1 line(s) were not JSON and were ignored").arg(job->badLines);
            return r;
        }
        r.outcome = ScriptResult::Outcome::ScriptError;
        const QString fromEnvelope = firstErrorMessage(last);
        r.message = !fromEnvelope.isEmpty()
                        ? fromEnvelope
                        : clipped(r.stderrText.isEmpty() ? noResult(exitCode) : r.stderrText);
        return r;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(job->out.trimmed(), &parseError);
    const QJsonObject envelope = doc.object();
    const bool validEnvelope = parseError.error == QJsonParseError::NoError && doc.isObject()
                               && envelope.value(QStringLiteral("schema")).toInt() == 1
                               && envelope.value(QStringLiteral("status")).isString();
    if (validEnvelope) {
        r.envelope = envelope;
        r.envelopeStatus = envelope.value(QStringLiteral("status")).toString();
    }

    if (exitCode == 0 && validEnvelope) {
        r.outcome = ScriptResult::Outcome::Ok;
        return r;
    }
    if (exitCode != 0) {
        r.outcome = ScriptResult::Outcome::ScriptError;
        const QString fromEnvelope = firstErrorMessage(envelope);
        r.message = !fromEnvelope.isEmpty()
                        ? fromEnvelope
                        : clipped(r.stderrText.isEmpty() ? noResult(exitCode)
                                                         : r.stderrText);
        return r;
    }
    r.outcome = ScriptResult::Outcome::InvalidOutput;
    r.message = QStringLiteral("script output is not a JSON envelope: %1")
                    .arg(clipped(r.stdoutText.isEmpty() ? QStringLiteral("(empty)") : r.stdoutText, 160));
    return r;
}

void WslRunner::drainLines(Job *job, bool flush)
{
    for (;;) {
        int nl = job->lineBuffer.indexOf('\n');
        if (nl < 0) {
            if (!flush || job->lineBuffer.trimmed().isEmpty()) {
                if (job->lineBuffer.size() > kMaxLineBytes && !job->overflow) {
                    job->overflow = true; // a "line" this long breaks the contract
                    if (job->process)
                        job->process->kill();
                }
                if (flush)
                    job->lineBuffer.clear();
                return;
            }
            nl = int(job->lineBuffer.size()); // last line without a newline
        }
        const QByteArray line = job->lineBuffer.left(nl).trimmed();
        job->lineBuffer.remove(0, nl + 1);
        if (line.isEmpty())
            continue;
        QJsonParseError error;
        const QJsonDocument doc = QJsonDocument::fromJson(line, &error);
        if (error.error != QJsonParseError::NoError || !doc.isObject()) {
            ++job->badLines;
            if (job->out.size() < 4096)
                job->out += line + '\n'; // kept for the error message
            continue;
        }
        ++job->lines;
        job->lastObject = doc.object();
        if (job->onLine && !job->finished)
            job->onLine(job->lastObject);
    }
}

void WslRunner::complete(Job *job, ScriptResult result)
{
    if (job->finished)
        return;
    job->finished = true;

    result.script = job->request.script;
    result.args = job->request.args;
    result.commandLine = job->commandLine;
    if (!result.startedAt.isValid())
        result.startedAt = job->startedAt.isValid() ? job->startedAt : QDateTime::currentDateTimeUtc();
    result.finishedAt = QDateTime::currentDateTimeUtc();
    result.elapsedMs = job->clock.isValid() ? job->clock.elapsed() : 0;

    if (job->watchdog)
        job->watchdog->stop();
    m_active.remove(job->id);

    qCInfo(lcRunner).noquote() << "done" << job->id << ScriptResult::outcomeName(result.outcome)
                               << "exit" << result.exitCode << result.elapsedMs << "ms"
                               << (result.message.isEmpty() ? QString() : QStringLiteral("- ") + result.message);

    const quint64 id = job->id;
    Callback done = std::move(job->done);
    if (job->process) {
        job->process->disconnect(this);
        if (job->process->state() != QProcess::NotRunning) {
            job->process->kill();
        }
        job->process->deleteLater();
    }
    if (job->watchdog)
        job->watchdog->deleteLater();
    delete job;

    if (done)
        done(result);
    emit finished(id, result);
    startNext();
}

void WslRunner::cancel(quint64 id)
{
    for (int i = 0; i < m_queue.size(); ++i) {
        if (m_queue.at(i)->id == id) {
            Job *job = m_queue.takeAt(i);
            job->cancelled = true;
            ScriptResult r;
            r.outcome = ScriptResult::Outcome::Cancelled;
            r.message = QStringLiteral("cancelled before it started");
            complete(job, r);
            return;
        }
    }
    if (Job *job = m_active.value(id)) {
        job->cancelled = true;
        if (job->process)
            job->process->kill(); // finished() follows and classifies as Cancelled
    }
}

void WslRunner::cancelAll()
{
    const QList<quint64> queued = [this] {
        QList<quint64> ids;
        for (Job *j : std::as_const(m_queue))
            ids << j->id;
        return ids;
    }();
    for (quint64 id : queued)
        cancel(id);
    const QList<quint64> active = m_active.keys();
    for (quint64 id : active)
        cancel(id);
}
