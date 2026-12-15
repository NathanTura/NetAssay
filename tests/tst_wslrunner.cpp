// Integration tests: WslRunner against the real Ubuntu WSL distribution.
// Skipped (not failed) when WSL or the Ubuntu distribution is not available.

#include <QElapsedTimer>
#include <QJsonArray>
#include <QProcess>
#include <QSignalSpy>
#include <QtTest>

#include "core/WslRunner.h"
#include "services/NetworkService.h"
#include "services/DiagnosticsService.h"
#include "services/MonitorService.h"
#include "services/ConnectionsService.h"
#include "services/PacketService.h"
#include "services/UtilitiesService.h"
#include "services/BackendContext.h"
#include "services/DiagnosticsService.h"
#include "services/Report.h"
#include "services/SessionRecord.h"

#include <QTemporaryDir>

namespace {

ScriptResult runAndWait(WslRunner &runner, const ScriptRequest &request, int waitMs = 60000)
{
    ScriptResult result;
    result.message = QStringLiteral("TEST: no result within %1 ms").arg(waitMs);
    bool done = false;
    runner.run(request, [&](const ScriptResult &r) {
        result = r;
        done = true;
    });
    QElapsedTimer t;
    t.start();
    while (!done && t.elapsed() < waitMs)
        QTest::qWait(20); // keeps the event loop running, like the GUI does
    return result;
}

ScriptRequest fixture(const QString &name, const QStringList &args = {}, int timeoutMs = 15000)
{
    return {QStringLiteral("tests/fixtures/") + name, args, timeoutMs};
}

} // namespace

class TestWslRunner : public QObject
{
    Q_OBJECT

private:
    BackendConfig m_config = BackendConfig::defaults();

private slots:
    void initTestCase()
    {
        QVERIFY2(!m_config.backendDir.isEmpty(), "backend folder not found");
        WslRunner runner(m_config);
        const ScriptResult r = runAndWait(runner, {QStringLiteral("system/env_check.sh"), {}, 30000});
        if (r.outcome == ScriptResult::Outcome::StartFailed
            || r.outcome == ScriptResult::Outcome::WslUnavailable)
            QSKIP(qPrintable(QStringLiteral("WSL/Ubuntu not available: ") + r.message));
    }

    void envCheckReturnsAValidEnvelope()
    {
        WslRunner runner(m_config);
        const ScriptResult r = runAndWait(runner, {QStringLiteral("system/env_check.sh"), {}, 30000});
        QVERIFY2(r.ok(), qPrintable(ScriptResult::outcomeName(r.outcome) + QStringLiteral(": ") + r.message));
        QCOMPARE(r.exitCode, 0);
        QCOMPARE(r.envelope.value(QStringLiteral("script")).toString(), QStringLiteral("system/env_check"));
        QVERIFY(r.envelopeStatus == QLatin1String("ok") || r.envelopeStatus == QLatin1String("partial"));
        QVERIFY(r.commandLine.contains(QStringLiteral("-d Ubuntu")));
        QVERIFY(r.commandLine.contains(QStringLiteral("/usr/bin/timeout")));
        QVERIFY(r.elapsedMs > 0);
        QVERIFY(r.finishedAt >= r.startedAt);
    }

    void networkScriptRunsAndParses()
    {
        WslRunner runner(m_config);
        const ScriptResult r = runAndWait(runner, {QStringLiteral("network/interfaces.sh"), {}, 20000});
        QVERIFY2(r.ok(), qPrintable(r.message));
        QString error;
        const auto snapshot = NetworkSnapshot::fromEnvelope(r.envelope, &error);
        QVERIFY2(snapshot.has_value(), qPrintable(error));
        QVERIFY(snapshot->find(QStringLiteral("lo")));
        QVERIFY(!snapshot->interfaces.isEmpty());
    }

    void twoRealSamplesGiveNonNegativeRates()
    {
        WslRunner runner(m_config);
        const ScriptResult a = runAndWait(runner, {QStringLiteral("network/interfaces.sh"), {}, 20000});
        QTest::qWait(1200);
        const ScriptResult b = runAndWait(runner, {QStringLiteral("network/interfaces.sh"), {}, 20000});
        QVERIFY(a.ok() && b.ok());
        const auto first = NetworkSnapshot::fromEnvelope(a.envelope, nullptr);
        auto second = NetworkSnapshot::fromEnvelope(b.envelope, nullptr);
        QVERIFY(first && second);
        computeRates(*second, *first);
        QVERIFY(second->rateIntervalSeconds.has_value());
        QVERIFY(*second->rateIntervalSeconds > 1.0);
        for (const NetInterface &i : second->interfaces) {
            if (i.rxBitsPerSecond)
                QVERIFY(*i.rxBitsPerSecond >= 0.0);
        }
    }

    void diagnosticsRunForReal()
    {
        WslRunner runner(m_config);
        DiagnosticsService service(&runner);
        ScriptResult result;
        bool done = false;
        auto capture = [&](const ScriptResult &r) { result = r; done = true; };

        service.ping(QStringLiteral("127.0.0.1"), 2, capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 30000);
        QVERIFY2(result.ok(), qPrintable(result.message));
        const auto ping = PingResult::fromEnvelope(result.envelope, nullptr);
        QVERIFY(ping && ping->reachable && ping->received == 2 && ping->avgMs);

        done = false;
        service.dnsLookup(false, QStringLiteral("no-such-host.invalid"), capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 60000);
        QVERIFY2(result.ok(), qPrintable(result.message));
        const auto dns = DnsResult::fromEnvelope(result.envelope, nullptr);
        QVERIFY(dns && !dns->found);

        done = false;
        service.traceroute(QStringLiteral("127.0.0.1"), 3, capture);
        QTRY_VERIFY_WITH_TIMEOUT(done, 60000);
        QVERIFY2(result.ok(), qPrintable(result.message));
        const auto trace = TraceResult::fromEnvelope(result.envelope, nullptr);
        QVERIFY(trace && trace->reached);
    }

    void portCheckForReal()
    {
        WslRunner runner(m_config);
        DiagnosticsService service(&runner);
        ScriptResult result;
        bool done = false;
        service.checkPort(QStringLiteral("127.0.0.1"), 1, [&](const ScriptResult &r) { result = r; done = true; });
        QTRY_VERIFY_WITH_TIMEOUT(done, 30000);
        const auto port = PortResult::fromEnvelope(result.envelope, nullptr);
        QVERIFY2(port, qPrintable(result.message));
        QCOMPARE(port->result, QStringLiteral("closed")); // nothing listens at port 1
        QVERIFY(!port->connectMs);
        done = false;
        service.checkPort(QStringLiteral("a b"), 80, [&](const ScriptResult &r) { result = r; done = true; });
        QTRY_VERIFY(done);
        QCOMPARE(result.outcome, ScriptResult::Outcome::Rejected);
    }

    void streamDeliversLinesBeforeTheEnd()
    {
        WslRunner runner(m_config);
        QList<QJsonObject> lines;
        QList<bool> doneWhenReceived;
        bool done = false;
        ScriptResult result;
        runner.runStream({QStringLiteral("monitoring/monitor.sh"),
                          {QStringLiteral("2"), QStringLiteral("1"), QStringLiteral("5"), QStringLiteral("127.0.0.1")},
                          30000},
                         [&](const QJsonObject &line) {
                             lines << line;
                             doneWhenReceived << done;
                         },
                         [&](const ScriptResult &r) {
                             result = r;
                             done = true;
                         });
        QTRY_VERIFY_WITH_TIMEOUT(done, 30000);
        QVERIFY2(result.ok(), qPrintable(result.message));
        QVERIFY(lines.size() >= 4);
        QCOMPARE(lines.first().value(QStringLiteral("type")).toString(), QStringLiteral("started"));
        QCOMPARE(lines.last().value(QStringLiteral("type")).toString(), QStringLiteral("finished"));
        QVERIFY(!doneWhenReceived.contains(true)); // every line arrived before the end
    }

    void streamRejectsBadInputWithTheScriptsMessage()
    {
        WslRunner runner(m_config);
        bool done = false;
        ScriptResult result;
        runner.runStream({QStringLiteral("monitoring/monitor.sh"),
                          {QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("5"), QStringLiteral("127.0.0.1")},
                          30000},
                         [](const QJsonObject &) {}, [&](const ScriptResult &r) { result = r; done = true; });
        QTRY_VERIFY_WITH_TIMEOUT(done, 30000);
        QCOMPARE(result.outcome, ScriptResult::Outcome::ScriptError);
        QCOMPARE(result.exitCode, 2);
        QVERIFY(result.message.contains(QStringLiteral("interval")));
    }

    void monitorServiceRunsAndStopsCleanly()
    {
        WslRunner runner(m_config);
        MonitorService service(&runner);
        service.setIntervalSeconds(2);
        service.setHosts({QStringLiteral("127.0.0.1")});
        service.start();
        QVERIFY(service.isRunning());
        QTRY_VERIFY_WITH_TIMEOUT(service.stats(QStringLiteral("127.0.0.1"))->checks >= 2, 30000);
        QCOMPARE(service.stats(QStringLiteral("127.0.0.1"))->state, HostStats::State::Online);
        service.stop();
        QTRY_COMPARE_WITH_TIMEOUT(runner.activeCount(), 0, 10000);

        QTest::qWait(1500);
        QProcess pgrep;
        pgrep.start(QStringLiteral("wsl.exe"), {QStringLiteral("-d"), m_config.distro, QStringLiteral("--exec"),
                                                QStringLiteral("pgrep"), QStringLiteral("-f"),
                                                QStringLiteral("monitoring/monitor.sh")});
        QVERIFY(pgrep.waitForFinished(20000));
        QCOMPARE(pgrep.exitCode(), 1); // nothing left running inside Ubuntu
    }

    void socketsRunForReal()
    {
        WslRunner runner(m_config);
        const ScriptResult r = runAndWait(runner, {QStringLiteral("connections/sockets.sh"), {}, 20000});
        QVERIFY2(r.ok(), qPrintable(r.message));
        QString error;
        const auto s = SocketSnapshot::fromEnvelope(r.envelope, &error);
        QVERIFY2(s.has_value(), qPrintable(error));
        QCOMPARE(int(s->sockets.size()), s->total);
    }

    void captureStopFilterAndDetailsForReal()
    {
        // Own loopback pings only, saved to a temporary folder.
        WslRunner runner(m_config);
        PacketService service(&runner);
        QTemporaryDir dir;
        service.setCapturesDir(dir.path());
        QSignalSpy listed(&service, &PacketService::interfacesListed);
        QSignalSpy unavailable(&service, &PacketService::interfacesFailed);
        service.listInterfaces();
        QTRY_VERIFY_WITH_TIMEOUT(listed.count() + unavailable.count() > 0, 30000);
        if (unavailable.count() > 0)
            QSKIP("tshark is missing or capture is not permitted");

        QSignalSpy started(&service, &PacketService::captureStarted);
        QSignalSpy finished(&service, &PacketService::captureFinished);
        QSignalSpy failed(&service, &PacketService::captureFailed);
        QVERIFY(service.startCapture(QStringLiteral("lo"), 60, 500, QStringLiteral("icmp")).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(started.count() + failed.count() > 0, 20000);
        QCOMPARE(failed.count(), 0);
        const ScriptResult ping = runAndWait(runner, {QStringLiteral("diagnostics/ping.sh"),
                                                      {QStringLiteral("127.0.0.1"), QStringLiteral("2")}, 20000});
        QVERIFY(ping.ok());
        QTest::qWait(800);
        service.stopCapture();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 15000);
        const auto summary = finished.first().first().value<CaptureSummary>();
        QCOMPARE(summary.reason, QStringLiteral("stopped"));
        QCOMPARE(summary.packets, 4);
        QVERIFY(QFile::exists(summary.windowsFile));

        QSignalSpy loaded(&service, &PacketService::packetsLoaded);
        QSignalSpy loadFailed(&service, &PacketService::loadFailed);
        service.openFile(summary.windowsFile, QStringLiteral("icmp.type == 8"));
        QTRY_COMPARE_WITH_TIMEOUT(loaded.count(), 1, 30000);
        QCOMPARE(int(loaded.first().first().value<PacketList>().packets.size()), 2); // requests only
        service.openFile(summary.windowsFile, QStringLiteral("icmp.type =="));
        QTRY_COMPARE_WITH_TIMEOUT(loadFailed.count(), 1, 30000);
        QVERIFY(loadFailed.first().first().value<ScriptResult>().message.contains(QStringLiteral("filter")));

        QSignalSpy details(&service, &PacketService::detailsLoaded);
        service.loadDetails(1);
        QTRY_COMPARE_WITH_TIMEOUT(details.count(), 1, 30000);
    }

    void systemInfoAndFileComparisonForReal()
    {
        WslRunner runner(m_config);
        UtilitiesService service(&runner);
        QSignalSpy info(&service, &UtilitiesService::systemInfoReady);
        service.readSystemInfo();
        QTRY_COMPARE_WITH_TIMEOUT(info.count(), 1, 30000);
        QVERIFY(info.first().first().value<SystemInfo>().notes.isEmpty());

        QTemporaryDir dir;
        const auto write = [&dir](const char *name, const QByteArray &text) {
            QFile f(dir.filePath(QString::fromUtf8(name)));
            if (f.open(QIODevice::WriteOnly))
                f.write(text);
            return f.fileName();
        };
        // Spaces, an accent, a quote and a dollar sign in the names.
        const QString a = write("my caf\xc3\xa9 $HOME.txt", "one\ntwo\nthree\n");
        const QString b = write("it's B.txt", "one\nTWO\nthree\nfour\n");
        QSignalSpy compared(&service, &UtilitiesService::compared);
        QSignalSpy failed(&service, &UtilitiesService::compareFailed);
        service.compare(a, b);
        QTRY_VERIFY_WITH_TIMEOUT(compared.count() + failed.count() == 1, 30000);
        QCOMPARE(failed.count(), 0);
        const auto c = compared.first().first().value<FileComparison>();
        QCOMPARE(c.modified, 1);
        QCOMPARE(c.added, 1);
        QCOMPARE(c.removed, 0);
        service.compare(a, dir.filePath(QStringLiteral("missing.txt")));
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 30000);
        QVERIFY(failed.first().first().value<ScriptResult>().message.contains(QStringLiteral("does not exist")));
    }

    void reportHoldsWhatTheSessionReallyMeasured()
    {
        BackendContext backend(m_config);
        backend.utilities()->readSystemInfo();
        backend.network()->refresh();
        backend.connections()->refresh();
        bool pinged = false;
        backend.diagnostics()->ping(QStringLiteral("127.0.0.1"), 2, [&pinged](const ScriptResult &) { pinged = true; });
        QTRY_VERIFY_WITH_TIMEOUT(pinged && backend.runner()->activeCount() == 0 && backend.runner()->queuedCount() == 0, 60000);
        const Report r = Report::build(*backend.record(), QDateTime::currentDateTimeUtc());
        for (const char *id : {"system", "interfaces", "ip", "gateway", "dns", "connectivity", "ports", "statistics"})
            QVERIFY2(r.section(QString::fromLatin1(id))->state == MeasurementState::Ok, id);
        QCOMPARE(r.section(QStringLiteral("monitoring"))->state, MeasurementState::NotTested);
        QVERIFY(r.toText().contains(backend.network()->last()->gateway4));
        if (qEnvironmentVariableIsSet("ASSAY_KEEP_REPORT")) { // to look at a real one
            QFile f(qEnvironmentVariable("ASSAY_KEEP_REPORT"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(r.toText().toUtf8());
        }
    }

    void hostileArgumentsArriveLiterally()
    {
        const QStringList args{QStringLiteral("plain"),
                               QStringLiteral("two words"),
                               QStringLiteral("x; rm -rf ~"),
                               QStringLiteral("$(whoami)"),
                               QStringLiteral("`id`"),
                               QStringLiteral("\"double\" and 'single'"),
                               QStringLiteral("back\\slash"),
                               QStringLiteral("trailing\\"),
                               QStringLiteral("*"),
                               QStringLiteral("--help"),
                               QStringLiteral("Gr\u00fc\u00dfe \u2713"),
                               QString()};
        WslRunner runner(m_config);
        const ScriptResult r = runAndWait(runner, fixture(QStringLiteral("echo_args.sh"), args));
        QVERIFY2(r.ok(), qPrintable(r.message));
        const QJsonObject data = r.envelope.value(QStringLiteral("data")).toObject();
        QCOMPARE(data.value(QStringLiteral("argc")).toInt(), int(args.size()));
        const QJsonArray got = data.value(QStringLiteral("args")).toArray();
        for (int i = 0; i < args.size(); ++i)
            QCOMPARE(got.at(i).toString(), args.at(i));
    }

    void nonZeroExitIsAScriptError()
    {
        WslRunner runner(m_config);
        const ScriptResult r = runAndWait(runner, fixture(QStringLiteral("exit_code.sh"), {QStringLiteral("5")}));
        QCOMPARE(r.outcome, ScriptResult::Outcome::ScriptError);
        QCOMPARE(r.exitCode, 5);
        QCOMPARE(r.envelopeStatus, QStringLiteral("error"));
        QCOMPARE(r.message, QStringLiteral("fixture asked to fail with code 5"));
        QVERIFY(r.stderrText.contains(QStringLiteral("diagnostic line on stderr")));
    }

    void brokenContractIsInvalidOutput()
    {
        WslRunner runner(m_config);
        const ScriptResult r = runAndWait(runner, fixture(QStringLiteral("bad_json.sh")));
        QCOMPARE(r.outcome, ScriptResult::Outcome::InvalidOutput);
        QCOMPARE(r.exitCode, 0);
        QVERIFY(r.message.contains(QStringLiteral("this is not json")));
        QVERIFY(r.envelope.isEmpty());
    }

    void timeoutStopsTheScriptInsideLinux()
    {
        WslRunner runner(m_config);
        QElapsedTimer t;
        t.start();
        const ScriptResult r = runAndWait(runner, fixture(QStringLiteral("sleep.sh"), {QStringLiteral("37")}, 2000));
        QCOMPARE(r.outcome, ScriptResult::Outcome::Timeout);
        QVERIFY2(t.elapsed() < 2000 + WslRunner::kWatchdogGraceMs + 2000,
                 qPrintable(QStringLiteral("took %1 ms").arg(t.elapsed())));

        // Nothing may be left running inside Ubuntu.
        QTest::qWait(1500);
        QProcess pgrep;
        pgrep.start(QStringLiteral("wsl.exe"), {QStringLiteral("-d"), m_config.distro, QStringLiteral("--exec"),
                                                QStringLiteral("pgrep"), QStringLiteral("-f"),
                                                QStringLiteral("fixtures/sleep.sh 37")});
        QVERIFY(pgrep.waitForFinished(20000));
        QCOMPARE(pgrep.exitCode(), 1); // 1 = no matching process
    }

    void unknownDistroIsWslUnavailable()
    {
        BackendConfig bad = m_config;
        bad.distro = QStringLiteral("NoSuchDistro-Assay");
        WslRunner runner(bad);
        const ScriptResult r = runAndWait(runner, {QStringLiteral("system/env_check.sh"), {}, 15000});
        QCOMPARE(r.outcome, ScriptResult::Outcome::WslUnavailable);
        QVERIFY2(r.message.contains(QStringLiteral("distribution")), qPrintable(r.message));
        QVERIFY(!r.message.contains(QChar(0))); // readable UTF-8, not UTF-16
    }

    void missingExecutableIsStartFailed()
    {
        BackendConfig bad = m_config;
        bad.wslExecutable = QStringLiteral("C:/nowhere/wsl-missing.exe");
        WslRunner runner(bad);
        const ScriptResult r = runAndWait(runner, {QStringLiteral("system/env_check.sh"), {}, 15000});
        QCOMPARE(r.outcome, ScriptResult::Outcome::StartFailed);
    }

    void unsafeRequestsAreRejectedWithoutRunning_data()
    {
        QTest::addColumn<QString>("script");
        QTest::addColumn<QStringList>("args");
        QTest::addColumn<int>("timeoutMs");
        QTest::newRow("parent directory") << "../outside.sh" << QStringList{} << 5000;
        QTest::newRow("absolute path") << "/etc/passwd" << QStringList{} << 5000;
        QTest::newRow("windows path") << "C:\\Windows\\x.sh" << QStringList{} << 5000;
        QTest::newRow("shell syntax in name") << "system/env_check.sh;id" << QStringList{} << 5000;
        QTest::newRow("not a .sh file") << "lib/common" << QStringList{} << 5000;
        QTest::newRow("does not exist") << "system/nope.sh" << QStringList{} << 5000;
        QTest::newRow("newline in argument") << "tests/fixtures/echo_args.sh" << QStringList{"a\nb"} << 5000;
        QTest::newRow("timeout too short") << "system/env_check.sh" << QStringList{} << 10;
    }

    void unsafeRequestsAreRejectedWithoutRunning()
    {
        QFETCH(QString, script);
        QFETCH(QStringList, args);
        QFETCH(int, timeoutMs);
        WslRunner runner(m_config);
        QSignalSpy started(&runner, &WslRunner::started);
        const ScriptResult r = runAndWait(runner, {script, args, timeoutMs}, 5000);
        QCOMPARE(r.outcome, ScriptResult::Outcome::Rejected);
        QVERIFY(!r.message.isEmpty());
        QCOMPARE(started.count(), 0); // no process was started
    }

    void guiStaysResponsiveWhileAScriptRuns()
    {
        WslRunner runner(m_config);
        int ticks = 0;
        QTimer ticker;
        connect(&ticker, &QTimer::timeout, this, [&ticks] { ++ticks; });
        ticker.start(50);
        const ScriptResult r = runAndWait(runner, fixture(QStringLiteral("sleep.sh"), {QStringLiteral("2")}));
        ticker.stop();
        QVERIFY2(r.ok(), qPrintable(r.message));
        // ~2 s of script at a 50 ms tick: the event loop kept running throughout.
        QVERIFY2(ticks >= 20, qPrintable(QStringLiteral("only %1 ticks").arg(ticks)));
    }

    void parallelRunsAllComplete()
    {
        WslRunner runner(m_config);
        int done = 0;
        int ok = 0;
        for (int i = 0; i < 6; ++i) { // more than kMaxConcurrent: some are queued
            runner.run(fixture(QStringLiteral("echo_args.sh"), {QString::number(i)}),
                       [&](const ScriptResult &r) {
                           ++done;
                           ok += r.ok() ? 1 : 0;
                       });
        }
        QVERIFY(runner.activeCount() <= WslRunner::kMaxConcurrent);
        QTRY_COMPARE_WITH_TIMEOUT(done, 6, 60000);
        QCOMPARE(ok, 6);
    }

    void cancelStopsARunningScript()
    {
        WslRunner runner(m_config);
        ScriptResult result;
        bool done = false;
        const quint64 id = runner.run(fixture(QStringLiteral("sleep.sh"), {QStringLiteral("31")}, 60000),
                                      [&](const ScriptResult &r) {
                                          result = r;
                                          done = true;
                                      });
        QTest::qWait(500);
        runner.cancel(id);
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
        QCOMPARE(result.outcome, ScriptResult::Outcome::Cancelled);
    }
};

QTEST_GUILESS_MAIN(TestWslRunner)
#include "tst_wslrunner.moc"
