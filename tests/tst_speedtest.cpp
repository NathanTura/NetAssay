// Phase 9 tests: a recorded real speed test replayed through the service, the
// Mbps arithmetic, history, the page and Dashboard rows 07-08.
// No internet data is used and the user's real history file is never touched.

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPushButton>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTableWidget>
#include <QtTest>

#include "models/MeasurementRecordModel.h"
#include "pages/DashboardPage.h"
#include "pages/SpeedTestPage.h"
#include "ui/Theme.h"
#include "widgets/SpeedDial.h"
#include "widgets/SpeedHistory.h"
#include "services/SpeedTestService.h"
#include "widgets/StatePanel.h"
#include "widgets/StatusStamp.h"

namespace {

QList<QJsonObject> recordedLines()
{
    QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/speedtest_recorded.ndjson"));
    if (!f.open(QIODevice::ReadOnly))
        qFatal("missing speed test fixture");
    QList<QJsonObject> lines;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (!line.trimmed().isEmpty())
            lines << QJsonDocument::fromJson(line).object();
    }
    return lines;
}

// The recorded result, dated now so that it counts as current.
QJsonObject freshResult()
{
    QJsonObject o = recordedLines().last();
    o.insert(QStringLiteral("time"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    return o;
}

QJsonObject withoutUpload()
{
    QJsonObject o = freshResult();
    o.insert(QStringLiteral("upload"), QJsonValue::Null);
    o.insert(QStringLiteral("errors"),
             QJsonArray{QJsonObject{{QStringLiteral("message"), QStringLiteral("upload: the server refused (HTTP 429)")}}});
    return o;
}

} // namespace

class TestSpeedTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }
    void init() { QFile::remove(SpeedTestService::historyPath()); }
    void cleanupTestCase() { QFile::remove(SpeedTestService::historyPath()); }

    void parsesTheRecordedRun()
    {
        QString error;
        const auto r = SpeedTestResult::fromJson(recordedLines().last(), &error);
        QVERIFY2(r.has_value(), qPrintable(error));
        QVERIFY(r->complete);
        QCOMPARE(r->download->bytes, 7500000);
        // Worked out by hand: 7,500,000 x 8 / 2.079976 / 1,000,000 = 28.846
        QVERIFY(qAbs(r->download->mbps - 28.846) < 0.001);
        QCOMPARE(r->dataUsedBytes, r->download->bytes + r->download->probeBytes + r->upload->bytes + r->upload->probeBytes);
        QCOMPARE(*r->latencyMs, 23.640);
        QVERIFY(!r->serverHost.isEmpty());
    }

    void megabitsNotMegabytes()
    {
        const auto t = SpeedTransfer::fromJson(
            QJsonObject{{QStringLiteral("bytes"), 1000000}, {QStringLiteral("seconds"), 1.0}});
        QCOMPARE(t->mbps, 8.0); // 1 MB in 1 s = 1 MB/s = 8 Mbps
    }

    void nothingTransferredGivesNoFigure()
    {
        QVERIFY(!SpeedTransfer::fromJson(QJsonValue(QJsonValue::Null)));
        QVERIFY(!SpeedTransfer::fromJson(QJsonObject{{QStringLiteral("bytes"), 0}, {QStringLiteral("seconds"), 3}}));
        QVERIFY(!SpeedTransfer::fromJson(QJsonObject{{QStringLiteral("bytes"), 500}, {QStringLiteral("seconds"), 0}}));
        QVERIFY(!SpeedTestResult::fromJson(recordedLines().first(), nullptr)); // "started" line
    }

    void replayDrivesThePage()
    {
        WslRunner runner(BackendConfig::defaults());
        SpeedTestService service(&runner);
        SpeedTestPage page(&service);
        QSignalSpy finished(&service, &SpeedTestService::finished);
        bool sawDownload = false;
        bool sawUpload = false;
        for (const QJsonObject &line : recordedLines()) {
            service.handleLine(line);
            sawDownload |= page.progressText().startsWith(QStringLiteral("Downloading"));
            sawUpload |= page.progressText().startsWith(QStringLiteral("Uploading"));
        }
        QVERIFY(sawDownload && sawUpload);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(page.downloadText(), QStringLiteral("28.8 Mbps"));
        QCOMPARE(page.uploadText(), QStringLiteral("21.7 Mbps"));
        QVERIFY(page.uploadDetail().contains(QStringLiteral("rough figure"))); // 2.5 s is short
        QCOMPARE(page.latencyText(), QStringLiteral("23.6 ms"));
        QCOMPARE(page.historyTable()->rowCount(), 1);
    }

    void theDialShowsTheLiveSpeed()
    {
        QCOMPARE(SpeedDial::position(0), 0.0);
        QCOMPARE(SpeedDial::position(5), 1.0 / 8);
        QCOMPARE(SpeedDial::position(1000), 1.0);
        QCOMPARE(SpeedDial::position(5000), 1.0); // faster than the scale: full, the number still tells
        SpeedTestPage page(nullptr);
        QCOMPARE(page.runButton()->mode(), SpeedDial::Mode::Ready);
        page.showProgress({QStringLiteral("download"), 1'000'000, 10'000'000, 400});
        QCOMPARE(page.runButton()->mode(), SpeedDial::Mode::Transfer);
        QCOMPARE(page.runButton()->speed(), 20.0); // 1 MB in 0.4 s
        page.showProgress({QStringLiteral("download"), 3'000'000, 10'000'000, 800});
        QCOMPARE(page.runButton()->speed(), 40.0); // 2 MB more in 0.4 s
        if (qEnvironmentVariableIsSet("ASSAY_SHOT")) { // to look at the running dial
            Theme::apply(*qApp);
            page.resize(1055, 780);
            page.show();
            QTest::qWait(600);
            page.grab().save(qEnvironmentVariable("ASSAY_SHOT"));
        }
        page.showProgress({QStringLiteral("upload"), 500'000, 4'000'000, 400});
        QCOMPARE(page.runButton()->speed(), 10.0); // starts afresh
        ScriptResult stopped;
        stopped.outcome = ScriptResult::Outcome::Cancelled;
        page.showFailure(stopped);
        QCOMPARE(page.runButton()->mode(), SpeedDial::Mode::Ready);
        QCOMPARE(page.downloadText(), QStringLiteral("Not tested"));
    }

    void partialResultShowsTheReasonNotAZero()
    {
        WslRunner runner(BackendConfig::defaults());
        SpeedTestService service(&runner);
        SpeedTestPage page(&service);
        service.handleLine(withoutUpload());
        QCOMPARE(page.uploadText(), QStringLiteral("Failed"));
        QVERIFY(page.uploadDetail().contains(QStringLiteral("429")));
        QCOMPARE(page.downloadText(), QStringLiteral("28.8 Mbps"));
        QCOMPARE(page.stamp()->state(), MeasurementState::Failed);
        QCOMPARE(page.historyTable()->item(0, 2)->text(), QStringLiteral("Failed"));
    }

    void thePastIsDrawnFromTheSecondTestOn()
    {
        SpeedHistory chart;
        const auto full = *SpeedTestResult::fromJson(recordedLines().last(), nullptr);
        const auto partial = *SpeedTestResult::fromJson(withoutUpload(), nullptr);
        chart.setResults({full});
        QVERIFY(chart.isHidden());
        chart.setResults({full, partial, full});
        QCOMPARE(chart.shownCount(), 3);
        chart.resize(700, 150);
        chart.grab();
        chart.setResults(QList<SpeedTestResult>(60, full));
        QCOMPARE(chart.shownCount(), SpeedHistory::kMost);
    }

    void historySurvivesARestart()
    {
        WslRunner runner(BackendConfig::defaults());
        {
            SpeedTestService service(&runner);
            service.handleLine(recordedLines().last());
            service.handleLine(withoutUpload());
        }
        SpeedTestService again(&runner);
        QCOMPARE(again.history().size(), 2);
        QVERIFY(!again.history().at(0).complete); // newest first
        QVERIFY(again.history().at(1).complete);
        QVERIFY(qAbs(again.history().at(1).download->mbps - 28.846) < 0.001);
        again.clearHistory();
        QVERIFY(SpeedTestService(&runner).history().isEmpty());
    }

    void pageStatesTheDataCost()
    {
        WslRunner runner(BackendConfig::defaults());
        SpeedTestService service(&runner);
        SpeedTestPage page(&service);
        page.limitBox()->setValue(10);
        QVERIFY(page.dataNote().contains(QStringLiteral("up to about 20 MB")));
        QCOMPARE(page.statePanel()->title(), QStringLiteral("Not tested"));
        QVERIFY(!service.isRunning()); // opening the page never starts a test
    }

    void failureAndStopAreDifferent()
    {
        SpeedTestPage page(nullptr);
        QVERIFY(!page.runButton()->isEnabled());
        ScriptResult r;
        r.outcome = ScriptResult::Outcome::ScriptError;
        r.message = QStringLiteral("the test server could not be reached: Could not resolve host");
        page.showFailure(r);
        QCOMPARE(page.statePanel()->kind(), StatePanel::Kind::Error);
        QCOMPARE(page.statePanel()->detail(), r.message);
        r.outcome = ScriptResult::Outcome::Cancelled;
        page.showFailure(r);
        QCOMPARE(page.statePanel()->title(), QStringLiteral("Stopped"));
    }

    void dashboardRowsSevenAndEight()
    {
        DashboardPage dash;
        const MeasurementRecordModel *m = dash.model();
        dash.applySpeedTest(*SpeedTestResult::fromJson(freshResult(), nullptr));
        QCOMPARE(m->measurement(DashboardPage::kDownloadRow).state, MeasurementState::Ok);
        QCOMPARE(m->measurement(DashboardPage::kDownloadRow).value.toString(), QStringLiteral("28.8"));
        QCOMPARE(m->measurement(DashboardPage::kUploadRow).value.toString(), QStringLiteral("21.7"));

        ScriptResult stopped;
        stopped.outcome = ScriptResult::Outcome::Cancelled;
        dash.applySpeedTestFailure(stopped);
        QCOMPARE(m->measurement(DashboardPage::kDownloadRow).state, MeasurementState::Ok); // unchanged

        dash.applySpeedTest(*SpeedTestResult::fromJson(withoutUpload(), nullptr));
        QCOMPARE(m->measurement(DashboardPage::kUploadRow).state, MeasurementState::Failed);
        QVERIFY(m->measurement(DashboardPage::kUploadRow).error.contains(QStringLiteral("429")));
    }

    void anOldSavedResultIsStale()
    {
        QJsonObject o = recordedLines().last();
        o.insert(QStringLiteral("time"),
                 QDateTime::currentDateTimeUtc().addSecs(-2 * 3600).toString(Qt::ISODate));
        DashboardPage dash;
        dash.applySpeedTest(*SpeedTestResult::fromJson(o, nullptr));
        QCOMPARE(dash.model()->measurement(DashboardPage::kDownloadRow).state, MeasurementState::Stale);
    }
};

QTEST_MAIN(TestSpeedTest)
#include "tst_speedtest.moc"
