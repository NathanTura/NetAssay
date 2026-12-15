// Phase 5 tests: parsing network/interfaces.sh output (recorded real output),
// rate computation, table models, the Network page states, and the Dashboard
// rows 01-03 including the STALE rule.

#include <QFile>
#include <QJsonDocument>
#include <QTableView>
#include <QPushButton>
#include <QtTest>

#include "models/InterfaceModel.h"
#include "models/MeasurementRecordModel.h"
#include "pages/DashboardPage.h"
#include "pages/NetworkPage.h"
#include "widgets/TrafficGraph.h"
#include "services/NetworkService.h"
#include "widgets/StatePanel.h"
#include "widgets/StatusStamp.h"

namespace {

QJsonObject recorded()
{
    QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/interfaces_recorded.json"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

NetworkSnapshot recordedSnapshot()
{
    QString error;
    auto s = NetworkSnapshot::fromEnvelope(recorded(), &error);
    if (!s)
        qFatal("fixture does not parse: %s", qPrintable(error));
    return *s;
}

ScriptResult okResult()
{
    ScriptResult r;
    r.outcome = ScriptResult::Outcome::Ok;
    r.elapsedMs = 180;
    r.finishedAt = QDateTime::currentDateTimeUtc();
    return r;
}

ScriptResult failedResult(const QString &message)
{
    ScriptResult r;
    r.outcome = ScriptResult::Outcome::Timeout;
    r.message = message;
    r.finishedAt = QDateTime::currentDateTimeUtc();
    return r;
}

} // namespace

class TestNetwork : public QObject
{
    Q_OBJECT

private slots:
    // ---- parsing ----------------------------------------------------------
    void parsesTheRecordedOutput()
    {
        const NetworkSnapshot s = recordedSnapshot();
        QVERIFY(s.collectedAt.isValid());
        QVERIFY(s.sampledAtEpoch > 1.7e9); // seconds since 1970, with fraction
        QVERIFY(s.sources.contains(QStringLiteral("ip -j addr")));
        QVERIFY(s.sources.contains(QStringLiteral("ip -j -s link")));

        const NetInterface *lo = s.find(QStringLiteral("lo"));
        QVERIFY(lo);
        QVERIFY(lo->ipv4.size() >= 1);
        QCOMPARE(lo->ipv4.first().cidr, QStringLiteral("127.0.0.1/8"));
        QCOMPARE(lo->ipv4.first().netmask, QStringLiteral("255.0.0.0"));
        QCOMPARE(lo->ipv4.first().network, QStringLiteral("127.0.0.0/8"));
        QCOMPARE(lo->ipv4.first().broadcast, QStringLiteral("127.255.255.255"));
        QCOMPARE(lo->ipv4.first().usableHosts, qint64(16777214));

        const NetInterface *eth0 = s.find(QStringLiteral("eth0"));
        QVERIFY(eth0);
        QCOMPARE(eth0->operstate, QStringLiteral("UP"));
        QVERIFY(eth0->adminUp && eth0->carrier);
        QCOMPARE(eth0->mac.count(QLatin1Char(':')), 5);
        QVERIFY(eth0->stats.has_value());
        QVERIFY(eth0->stats->rxBytes > 0);
        QVERIFY(!eth0->rxBitsPerSecond.has_value()); // one sample: no rate yet
    }

    void gatewayAndDnsFromTheRecordedOutput()
    {
        const NetworkSnapshot s = recordedSnapshot();
        QVERIFY(!s.gateway4.isEmpty());
        QCOMPARE(s.gateway4Dev, QStringLiteral("eth0"));
        QVERIFY(s.gateway6.isEmpty()); // recorded machine: no IPv6 default route
        QVERIFY(s.dnsKnown);
        QVERIFY(!s.nameservers.isEmpty());
        QVERIFY(s.dnsGeneratedByWsl);
        bool hasDefault = false;
        for (const Route &r : s.routes)
            hasDefault |= r.dst == QLatin1String("default");
        QVERIFY(hasDefault);
    }

    void rejectsOtherEnvelopes()
    {
        QJsonObject env = recorded();
        env.insert(QStringLiteral("script"), QStringLiteral("system/env_check"));
        QString error;
        QVERIFY(!NetworkSnapshot::fromEnvelope(env, &error));
        QVERIFY(error.contains(QStringLiteral("not from")));
    }

    // ---- rates --------------------------------------------------------------
    void ratesComeFromTwoRealSamples()
    {
        const NetworkSnapshot first = recordedSnapshot();
        NetworkSnapshot second = first; // synthetic second sample for the arithmetic
        second.sampledAtEpoch = first.sampledAtEpoch + 2.0;
        for (NetInterface &i : second.interfaces) {
            if (i.stats) {
                i.stats->rxBytes += 1000; // 1000 bytes in 2 s = 4000 bit/s
                i.stats->txBytes += 250;  //  250 bytes in 2 s = 1000 bit/s
            }
        }
        computeRates(second, first);
        QVERIFY(second.rateIntervalSeconds.has_value());
        QCOMPARE(*second.rateIntervalSeconds, 2.0);
        const NetInterface *eth0 = second.find(QStringLiteral("eth0"));
        QCOMPARE(*eth0->rxBitsPerSecond, 4000.0);
        QCOMPARE(*eth0->txBitsPerSecond, 1000.0);
    }

    void counterResetGivesNoRateInsteadOfANegativeOne()
    {
        const NetworkSnapshot first = recordedSnapshot();
        NetworkSnapshot second = first;
        second.sampledAtEpoch = first.sampledAtEpoch + 1.0;
        for (NetInterface &i : second.interfaces) {
            if (i.stats)
                i.stats->rxBytes = 0; // interface reset
        }
        computeRates(second, first);
        const NetInterface *eth0 = second.find(QStringLiteral("eth0"));
        QVERIFY(!eth0->rxBitsPerSecond.has_value());
        QVERIFY(eth0->txBitsPerSecond.has_value()); // tx counter did not go back
    }

    void sameTimestampGivesNoRate()
    {
        const NetworkSnapshot first = recordedSnapshot();
        NetworkSnapshot second = first;
        computeRates(second, first);
        QVERIFY(!second.rateIntervalSeconds.has_value());
    }

    void formatsUseDecimalBitsAndBytes()
    {
        QCOMPARE(NetFormat::bitRate(950), QStringLiteral("950 bit/s"));
        QCOMPARE(NetFormat::bitRate(4000), QStringLiteral("4.0 kbit/s"));
        QCOMPARE(NetFormat::bitRate(94200000), QStringLiteral("94.20 Mbit/s"));
        QCOMPARE(NetFormat::bytes(999), QStringLiteral("999 B"));
        QCOMPARE(NetFormat::bytes(43100), QStringLiteral("43.1 KB"));
        QCOMPARE(NetFormat::bytes(2500000), QStringLiteral("2.5 MB"));
    }

    // ---- models ---------------------------------------------------------------
    void interfaceModelShowsKernelStateAndPendingRates()
    {
        InterfaceModel model;
        model.setSnapshot(recordedSnapshot());
        QVERIFY(model.rowCount() >= 2);
        int ethRow = -1;
        for (int r = 0; r < model.rowCount(); ++r) {
            if (model.interfaceAt(r).name == QLatin1String("eth0"))
                ethRow = r;
        }
        QVERIFY(ethRow >= 0);
        QCOMPARE(model.index(ethRow, InterfaceModel::State).data().toString(), QStringLiteral("UP"));
        QCOMPARE(model.index(ethRow, InterfaceModel::RxRate).data().toString(), QStringLiteral("Pending"));
        QVERIFY(model.index(ethRow, InterfaceModel::Ipv4).data().toString().contains(QLatin1Char('/')));
    }

    void sameInterfacesUpdateInPlace()
    {
        InterfaceModel model;
        model.setSnapshot(recordedSnapshot());
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        model.setSnapshot(recordedSnapshot());
        QCOMPARE(reset.count(), 0);
        QCOMPARE(changed.count(), 1);
    }

    void routeModelSaysDirectWhenThereIsNoGateway()
    {
        RouteModel model;
        Route r;
        r.family = QStringLiteral("ipv4");
        r.dst = QStringLiteral("172.18.144.0/20");
        r.dev = QStringLiteral("eth0");
        model.setRoutes({r});
        QCOMPARE(model.index(0, RouteModel::Gateway).data().toString(), QStringLiteral("direct"));
        QCOMPARE(model.index(0, RouteModel::Metric).data().toString(), QStringLiteral("—"));
    }

    // ---- Network page ----------------------------------------------------------
    void pageWithoutBackendSaysSo()
    {
        NetworkPage page(nullptr);
        QCOMPARE(page.statePanel()->kind(), StatePanel::Kind::Unavailable);
        QVERIFY(!page.hasData());
    }

    void pageShowsSnapshotThenMarksItStaleOnFailure()
    {
        NetworkPage page(nullptr);
        page.setNetworkingMode(QStringLiteral("nat"));
        page.applySnapshot(recordedSnapshot(), okResult());
        QVERIFY(page.hasData());
        QCOMPARE(page.snapshotStamp()->state(), MeasurementState::Ok);
        QVERIFY(page.gatewayText().contains(QStringLiteral(" via eth0")));
        QVERIFY(!page.dnsText().isEmpty());
        QVERIFY(page.provenanceText().contains(QStringLiteral("ip -j addr")));

        page.applyFailure(failedResult(QStringLiteral("stopped by timeout after 20 s")));
        QCOMPARE(page.snapshotStamp()->state(), MeasurementState::Stale);
        QVERIFY(page.statusText().contains(QStringLiteral("stopped by timeout")));
        QVERIFY(page.statusText().contains(QStringLiteral("Showing data read at")));
        QVERIFY(page.hasData()); // old data stays visible, marked STALE
    }

    void pageFailureWithoutDataShowsTheError()
    {
        NetworkPage page(nullptr);
        page.applyFailure(failedResult(QStringLiteral("ip -j addr failed: boom")));
        QCOMPARE(page.statePanel()->kind(), StatePanel::Kind::Error);
        QCOMPARE(page.statePanel()->detail(), QStringLiteral("ip -j addr failed: boom"));
        QCOMPARE(page.snapshotStamp()->state(), MeasurementState::Failed);
    }

    void interfacesAreDrawnAndDetailsOpenOnRequest()
    {
        NetworkPage page(nullptr);
        page.applySnapshot(recordedSnapshot(), okResult());
        page.resize(1200, 800);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        InterfaceList *list = page.interfaceList();
        QCOMPARE(list->count(), int(recordedSnapshot().interfaces.size()));
        QVERIFY(list->description(list->current()).startsWith(QStringLiteral("eth0, up"))); // not loopback
        QVERIFY(!page.detailsShown());
        page.detailsButton()->click();
        QVERIFY(page.detailsShown());
        QSignalSpy changed(list, &InterfaceList::currentChanged);
        QTest::mouseClick(list, Qt::LeftButton, {}, QPoint(40, 20));
        QCOMPARE(list->current(), 0);
        QCOMPARE(changed.count(), 1);
        QTest::keyClick(list, Qt::Key_Down);
        QCOMPARE(list->current(), 1);
        page.resize(650, 600);
        QTRY_VERIFY(page.isNarrow());
        page.grab();
    }

    void trafficHistoryHoldsOnlyFreshRates()
    {
        NetworkService service(nullptr);
        NetworkSnapshot s = recordedSnapshot();
        service.remember(s); // the first reading has no rate
        QVERIFY(service.traffic().isEmpty());
        for (NetInterface &i : s.interfaces) {
            i.rxBitsPerSecond = 8000;
            i.txBitsPerSecond = 4000;
        }
        s.rateIntervalSeconds = 2;
        for (int i = 0; i < NetworkService::kHistory + 5; ++i)
            service.remember(s);
        QCOMPARE(service.traffic().value(QStringLiteral("eth0")).size(), NetworkService::kHistory);
        QCOMPARE(TrafficGraph::scaleFor(service.traffic().value(QStringLiteral("eth0"))), 10000.0);
        s.rateIntervalSeconds = 120; // after a pause: an average over two minutes is not "now"
        service.remember(s);
        QVERIFY(service.traffic().isEmpty());
    }

    // ---- Dashboard rows 01-03 -----------------------------------------------------
    void dashboardRowsComeFromTheSnapshot()
    {
        DashboardPage dash;
        const NetworkSnapshot s = recordedSnapshot();
        dash.applyNetwork(s);
        MeasurementRecordModel *m = dash.model();
        QCOMPARE(m->measurement(DashboardPage::kAddressRow).state, MeasurementState::Ok);
        QCOMPARE(m->measurement(DashboardPage::kAddressRow).value.toString(),
                 s.find(QStringLiteral("eth0"))->ipv4.first().cidr);
        QCOMPARE(m->measurement(DashboardPage::kGatewayRow).value.toString(), s.gateway4);
        QCOMPARE(m->measurement(DashboardPage::kDnsRow).value.toString(), s.nameservers.join(QStringLiteral(", ")));
        QCOMPARE(m->measurement(DashboardPage::kAddressRow).collectedAt, s.collectedAt);
        QCOMPARE(m->measuredCount(), 3);
        QVERIFY(dash.provenanceText().contains(QStringLiteral("3 of 10")));
    }

    void missingEth0IsUnavailableNotInvented()
    {
        DashboardPage dash;
        NetworkSnapshot s = recordedSnapshot();
        s.interfaces.removeIf([](const NetInterface &i) { return i.name == QLatin1String("eth0"); });
        s.gateway4.clear();
        dash.applyNetwork(s);
        const Measurement addr = dash.model()->measurement(DashboardPage::kAddressRow);
        QCOMPARE(addr.state, MeasurementState::Unavailable);
        QVERIFY(addr.error.contains(QStringLiteral("no interface named eth0")));
        QCOMPARE(dash.model()->measurement(DashboardPage::kGatewayRow).state, MeasurementState::Unavailable);
    }

    void failureAfterSuccessKeepsTheValueAsStale()
    {
        DashboardPage dash;
        dash.applyNetwork(recordedSnapshot());
        dash.applyNetworkFailure(failedResult(QStringLiteral("no answer")));
        const Measurement gw = dash.model()->measurement(DashboardPage::kGatewayRow);
        QCOMPARE(gw.state, MeasurementState::Stale);
        QVERIFY(gw.value.isValid()); // old value still shown...
        QVERIFY(gw.error.contains(QStringLiteral("no answer"))); // ...with the reason
    }

    void failureWithoutValueIsFailed()
    {
        DashboardPage dash;
        dash.applyNetworkFailure(failedResult(QStringLiteral("no answer")));
        QCOMPARE(dash.model()->measurement(DashboardPage::kDnsRow).state, MeasurementState::Failed);
    }

    void oldValuesTurnStale()
    {
        MeasurementRecordModel model(dashboardQuantities());
        Measurement m;
        m.state = MeasurementState::Ok;
        m.value = QStringLiteral("172.18.144.1");
        m.collectedAt = QDateTime::currentDateTimeUtc().addSecs(-301);
        model.setMeasurement(1, m);
        m.collectedAt = QDateTime::currentDateTimeUtc().addSecs(-10);
        model.setMeasurement(2, m);
        QCOMPARE(model.markStale(QDateTime::currentDateTimeUtc()), 1);
        QCOMPARE(model.measurement(1).state, MeasurementState::Stale);
        QCOMPARE(model.measurement(2).state, MeasurementState::Ok);
        QCOMPARE(model.index(1, MeasurementRecordModel::Value).data().toString(), QStringLiteral("172.18.144.1"));
    }
};

QTEST_MAIN(TestNetwork)
#include "tst_network.moc"
