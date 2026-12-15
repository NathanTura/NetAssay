// Phase 7 tests: host statistics from a recorded real monitor stream, the
// host list rules, the table, the chart and remembered settings.

#include <QFile>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTableView>
#include <QCheckBox>
#include <QtTest>

#include "models/HostMonitorModel.h"
#include "pages/MonitorPage.h"
#include "services/MonitorService.h"
#include "widgets/LatencyChart.h"

namespace {

QList<QJsonObject> recordedLines()
{
    QList<QJsonObject> lines;
    QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/monitor_recorded.ndjson"));
    if (!f.open(QIODevice::ReadOnly))
        qFatal("missing monitor fixture");
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (!line.trimmed().isEmpty())
            lines << QJsonDocument::fromJson(line).object();
    }
    return lines;
}

const QStringList kRecordedHosts{QStringLiteral("127.0.0.1"), QStringLiteral("192.0.2.1"),
                                 QStringLiteral("no-such-host.invalid"), QStringLiteral("1.1.1.1")};

} // namespace

class TestMonitor : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Never touch the real user's settings file.
        QStandardPaths::setTestModeEnabled(true);
        QFile::remove(MonitorPage::settingsPath());
    }

    void cleanup()
    {
        QFile::remove(MonitorPage::settingsPath());
    }

    void statsComeFromTheRecordedStream()
    {
        WslRunner runner(BackendConfig::defaults());
        MonitorService service(&runner);
        service.setHosts(kRecordedHosts);
        const QList<QJsonObject> lines = recordedLines();
        int rounds = 0;
        for (const QJsonObject &l : lines) {
            service.handleLine(l);
            rounds += l.value(QStringLiteral("type")).toString() == QLatin1String("round");
        }
        QVERIFY(rounds >= 2);

        const HostStats *local = service.stats(QStringLiteral("127.0.0.1"));
        QCOMPARE(local->state, HostStats::State::Online);
        QCOMPARE(local->checks, rounds);
        QCOMPARE(local->successes, rounds);
        QCOMPARE(*local->availabilityPercent(), 100.0);
        QVERIFY(local->lastSuccess.isValid());
        QVERIFY(*local->minRttMs <= *local->avgRttMs() && *local->avgRttMs() <= *local->maxRttMs);

        const HostStats *dead = service.stats(QStringLiteral("192.0.2.1"));
        QCOMPARE(dead->state, HostStats::State::Offline);
        QCOMPARE(dead->successes, 0);
        QCOMPARE(*dead->availabilityPercent(), 0.0);
        QVERIFY(!dead->avgRttMs().has_value()); // no invented latency
        QVERIFY(!dead->lastSuccess.isValid());
        QVERIFY(dead->lastError.contains(QStringLiteral("no reply")));

        const HostStats *unknown = service.stats(QStringLiteral("no-such-host.invalid"));
        QCOMPARE(unknown->state, HostStats::State::Unresolved);
        QVERIFY(unknown->lastError.contains(QStringLiteral("not known")));
    }

    void hostListIsValidated()
    {
        WslRunner runner(BackendConfig::defaults());
        MonitorService service(&runner);
        QVERIFY(service.addHost(QStringLiteral("1.1.1.1")).isEmpty());
        QVERIFY(!service.addHost(QStringLiteral("1.1.1.1")).isEmpty()); // duplicate
        QVERIFY(!service.addHost(QStringLiteral("x;id")).isEmpty());
        QVERIFY(!service.addHost(QStringLiteral("1.2.3")).isEmpty());
        for (int i = 2; i <= MonitorService::kMaxHosts; ++i)
            QVERIFY(service.addHost(QStringLiteral("10.0.0.%1").arg(i)).isEmpty());
        QCOMPARE(service.hosts().size(), MonitorService::kMaxHosts);
        QVERIFY(service.addHost(QStringLiteral("10.0.1.1")).contains(QStringLiteral("At most")));
        service.removeHost(QStringLiteral("1.1.1.1"));
        QVERIFY(!service.hosts().contains(QStringLiteral("1.1.1.1")));
        QCOMPARE(service.stats(QStringLiteral("1.1.1.1")), nullptr);
    }

    void checksForUnknownHostsAreIgnored()
    {
        WslRunner runner(BackendConfig::defaults());
        MonitorService service(&runner);
        service.setHosts({QStringLiteral("127.0.0.1")});
        for (const QJsonObject &l : recordedLines())
            service.handleLine(l); // includes lines for hosts not in this list
        QCOMPARE(service.hosts().size(), 1);
        QVERIFY(service.stats(QStringLiteral("127.0.0.1"))->checks > 0);
    }

    void timeoutStaysBelowTheInterval()
    {
        WslRunner runner(BackendConfig::defaults());
        MonitorService service(&runner);
        for (int interval : {2, 3, 5, 60}) {
            service.setIntervalSeconds(interval);
            QVERIFY(service.timeoutSeconds() < service.intervalSeconds());
            QVERIFY(service.timeoutSeconds() >= 1);
        }
        service.setIntervalSeconds(1);
        QCOMPARE(service.intervalSeconds(), 2); // clamped
    }

    void startWithoutHostsDoesNothing()
    {
        WslRunner runner(BackendConfig::defaults());
        MonitorService service(&runner);
        service.start();
        QVERIFY(!service.isRunning());
        QVERIFY(service.statusText().contains(QStringLiteral("Add a host")));
    }

    void tableSaysNotTestedBeforeTheFirstCheck()
    {
        WslRunner runner(BackendConfig::defaults());
        MonitorService service(&runner);
        HostMonitorModel model(&service);
        service.setHosts(kRecordedHosts);
        QCOMPARE(model.rowCount(), 4);
        QCOMPARE(model.index(0, HostMonitorModel::Status).data().toString(), QStringLiteral("Pending"));
        QCOMPARE(model.index(0, HostMonitorModel::Availability).data().toString(), QStringLiteral("Not tested"));
        QCOMPARE(model.index(0, HostMonitorModel::Latency).data().toString(), QStringLiteral("Not tested"));

        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        for (const QJsonObject &l : recordedLines())
            service.handleLine(l);
        QVERIFY(changed.count() > 0);
        const int dead = model.rowOf(QStringLiteral("192.0.2.1"));
        QCOMPARE(model.index(dead, HostMonitorModel::Status).data().toString(), QStringLiteral("Offline"));
        QCOMPARE(model.index(dead, HostMonitorModel::Latency).data().toString(), QStringLiteral("No reply"));
        QCOMPARE(model.index(dead, HostMonitorModel::Availability).data().toString(), QStringLiteral("0 %"));
        QCOMPARE(model.index(dead, HostMonitorModel::LastSuccess).data().toString(), QStringLiteral("Never"));
        QCOMPARE(model.index(0, HostMonitorModel::Availability).data().toString(), QStringLiteral("100 %"));
    }

    void twoMissesInARowAreReportedOnce()
    {
        WslRunner runner(BackendConfig::defaults());
        MonitorService service(&runner);
        MonitorPage page(&service);
        service.setHosts({QStringLiteral("192.0.2.1")});
        page.notifyBox()->setChecked(true);
        QSignalSpy told(&page, &MonitorPage::notify);
        const auto check = [&service](bool online) {
            QJsonObject line{{QStringLiteral("type"), QStringLiteral("check")}, {QStringLiteral("host"), QStringLiteral("192.0.2.1")},
                             {QStringLiteral("time"), QStringLiteral("2026-12-15T10:00:00Z")}, {QStringLiteral("online"), online},
                             {QStringLiteral("resolved"), true}, {QStringLiteral("address"), QStringLiteral("192.0.2.1")}};
            line.insert(QStringLiteral("rtt_ms"), online ? QJsonValue(12.5) : QJsonValue());
            service.handleLine(line);
        };
        check(true);
        check(false);
        QCOMPARE(told.count(), 0); // one lost packet is no news
        check(false);
        check(false);
        QCOMPARE(told.count(), 1);
        QVERIFY(told.last().first().toString().contains(QStringLiteral("does not answer")));
        check(true);
        QCOMPARE(told.count(), 2);
        QVERIFY(told.last().first().toString().contains(QStringLiteral("answers again")));
        page.resize(1100, 600);
        page.grab(); // draws the small graphs
    }

    void chartShowsOnlyRealChecks()
    {
        LatencyChart chart;
        QCOMPARE(chart.pointCount(), 0);
        WslRunner runner(BackendConfig::defaults());
        MonitorService service(&runner);
        service.setHosts(kRecordedHosts);
        for (const QJsonObject &l : recordedLines())
            service.handleLine(l);
        const HostStats *s = service.stats(QStringLiteral("192.0.2.1"));
        chart.setChecks(s->history);
        QCOMPARE(chart.pointCount(), s->checks);
        QVERIFY(chart.accessibleDescription().contains(QStringLiteral("0 replies")));
        chart.resize(600, 170);
        QVERIFY(!chart.grab().isNull()); // paints without a reply to draw
    }

    void pageRemembersHostsAndInterval()
    {
        WslRunner runner(BackendConfig::defaults());
        {
            MonitorService service(&runner);
            MonitorPage page(&service);
            page.hostInput()->setText(QStringLiteral("example.com"));
            page.addHostFromInput();
            QVERIFY(page.validationText().isEmpty());
            page.hostInput()->setText(QStringLiteral("not a host"));
            page.addHostFromInput();
            QVERIFY(!page.validationText().isEmpty());
            page.intervalBox()->setValue(9);
            QCOMPARE(service.hosts(), QStringList{QStringLiteral("example.com")});
        }
        MonitorService again(&runner);
        MonitorPage restored(&again);
        QCOMPARE(again.hosts(), QStringList{QStringLiteral("example.com")});
        QCOMPARE(again.intervalSeconds(), 9);
        QVERIFY(!again.isRunning()); // it was not running when saved
        QCOMPARE(restored.model()->rowCount(), 1);
    }

    void pageWithoutBackendIsDisabled()
    {
        MonitorPage page(nullptr);
        QVERIFY(!page.addButton()->isEnabled());
        QVERIFY(!page.startStopButton()->isEnabled());
    }
};

QTEST_MAIN(TestMonitor)
#include "tst_monitor.moc"
