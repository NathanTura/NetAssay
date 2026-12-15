// Tests for the Dashboard's measurement record and method panel.

#include <QHeaderView>
#include <QScrollBar>
#include <QTableView>
#include <QtTest>

#include "models/MeasurementRecordModel.h"
#include "services/DiagnosticsService.h"
#include <QPushButton>
#include "pages/DashboardPage.h"
#include "services/SessionRecord.h"
#include "widgets/Overview.h"
#include "pages/MethodPanel.h"
#include "widgets/StatusLegend.h"
#include "widgets/StatusStamp.h"
#include "ui/Theme.h"

class TestDashboard : public QObject
{
    Q_OBJECT

private slots:
    void everyRowStartsNotTested()
    {
        MeasurementRecordModel model(dashboardQuantities());
        QCOMPARE(model.rowCount(), 10);
        QCOMPARE(model.measuredCount(), 0);
        for (int row = 0; row < model.rowCount(); ++row) {
            QCOMPARE(model.measurement(row).state, MeasurementState::NotTested);
            QCOMPARE(model.index(row, MeasurementRecordModel::Value).data().toString(),
                     QStringLiteral("Not tested"));
            QCOMPARE(model.index(row, MeasurementRecordModel::Collected).data().toString(),
                     QStringLiteral("Never"));
            QCOMPARE(model.index(row, MeasurementRecordModel::Status).data(Qt::AccessibleTextRole).toString(),
                     QStringLiteral("NOT TESTED"));
        }
    }

    void everyQuantityDocumentsItsMethod()
    {
        const QList<QuantitySpec> specs = dashboardQuantities();
        QSet<QString> numbers;
        for (const QuantitySpec &s : specs) {
            numbers.insert(s.number);
            QVERIFY2(!s.command.isEmpty(), qPrintable(s.quantity));
            QVERIFY2(!s.tool.isEmpty(), qPrintable(s.quantity));
            QVERIFY2(!s.needsSudo.isEmpty(), qPrintable(s.quantity));
            QVERIFY2(!s.explanation.isEmpty(), qPrintable(s.quantity));
            QVERIFY2(s.phase.startsWith(QStringLiteral("Phase ")), qPrintable(s.quantity));
        }
        QCOMPARE(numbers.size(), int(specs.size())); // row numbers are unique
    }

    void throughputIsInMegabitsNotMegabytes()
    {
        for (const QuantitySpec &s : dashboardQuantities()) {
            if (s.quantity.contains(QStringLiteral("throughput"))) {
                QCOMPARE(s.unit, QStringLiteral("Mbps"));
                QVERIFY(s.explanation.contains(QStringLiteral("× 8")));
            }
        }
    }

    void updatingOneRowChangesOnlyThatRow()
    {
        MeasurementRecordModel model(dashboardQuantities());
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        QSignalSpy layout(&model, &QAbstractItemModel::layoutChanged);
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);

        Measurement m;
        m.state = MeasurementState::Ok;
        m.value = QStringLiteral("23.4");
        m.unit = QStringLiteral("ms");
        m.source = QStringLiteral("ping -c 4 -W 2 1.1.1.1");
        m.collectedAt = QDateTime::currentDateTimeUtc();
        model.setMeasurement(4, m);

        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed.at(0).at(0).toModelIndex().row(), 4);
        QCOMPARE(changed.at(0).at(1).toModelIndex().row(), 4);
        QCOMPARE(layout.count(), 0); // rows never move
        QCOMPARE(reset.count(), 0);
        QCOMPARE(model.measuredCount(), 1);
        QCOMPARE(model.index(4, MeasurementRecordModel::Value).data().toString(), QStringLiteral("23.4"));
        QCOMPARE(model.index(3, MeasurementRecordModel::Value).data().toString(), QStringLiteral("Not tested"));
    }

    void selectingARowExplainsItsMethod()
    {
        DashboardPage page;
        QCOMPARE(page.methodPanel()->shownTitle(), page.model()->spec(0).quantity);

        page.table()->selectRow(6);
        QCOMPARE(page.methodPanel()->shownTitle(), page.model()->spec(6).quantity);
        QCOMPARE(page.methodPanel()->shownCommand(), page.model()->spec(6).command);
    }

    void quantityColumnIsNeverTruncated()
    {
        DashboardPage page;
        page.showRecord();
        page.resize(1196, 800); // page width inside a 1440 px window
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        const QFontMetrics fm(Theme::uiFont(14, QFont::DemiBold));
        int longest = 0;
        for (int row = 0; row < page.model()->rowCount(); ++row)
            longest = qMax(longest, fm.horizontalAdvance(page.model()->spec(row).quantity));
        const int column = page.table()->horizontalHeader()->sectionSize(MeasurementRecordModel::Quantity);
        QVERIFY2(column >= longest, qPrintable(QStringLiteral("column %1 < text %2").arg(column).arg(longest)));
    }

    void tableIsExactlyAsTallAsItsRows()
    {
        DashboardPage page;
        page.showRecord();
        page.resize(1196, 860);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        QTableView *t = page.table();
        const int expected = t->horizontalHeader()->sizeHint().height()
                             + page.model()->rowCount() * DashboardPage::kRowHeight + 2 * t->frameWidth();
        QCOMPARE(t->height(), expected);
        QCOMPARE(t->verticalScrollBar()->maximum(), 0); // every row visible, no empty well
    }

    void methodColumnShowsTheFullCommand()
    {
        MeasurementRecordModel model(dashboardQuantities());
        for (int row = 0; row < model.rowCount(); ++row)
            QCOMPARE(model.index(row, MeasurementRecordModel::Method).data().toString(),
                     model.spec(row).command);
    }

    void legendAndProvenanceCloseTheRecord()
    {
        DashboardPage page;
        QCOMPARE(page.legend()->findChildren<StatusStamp *>().size(), 6);
        QVERIFY(page.provenanceText().contains(QStringLiteral("0 of 10 quantities measured")));
        QVERIFY(page.provenanceText().contains(QStringLiteral("no value on this page is estimated")));

        Measurement m;
        m.state = MeasurementState::Ok;
        m.value = QStringLiteral("2");
        m.collectedAt = QDateTime::currentDateTimeUtc();
        page.model()->setMeasurement(8, m);
        QVERIFY(page.provenanceText().contains(QStringLiteral("1 of 10 quantities measured")));
    }

    void narrowPageHidesUnitAndCollectedAndFoldsUnits()
    {
        // Widths only mean something with the real fonts and stylesheet. CTest runs
        // this function again on the Windows platform (tst_dashboard_widths).
        if (QGuiApplication::platformName() == QLatin1String("offscreen"))
            QSKIP("needs real fonts; covered by tst_dashboard_widths");
        Theme::apply(*qApp);
        DashboardPage page;
        page.showRecord();
        page.resize(1196, 800);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        QVERIFY(!page.table()->isColumnHidden(MeasurementRecordModel::Unit));
        QVERIFY(!page.table()->isColumnHidden(MeasurementRecordModel::Collected));
        QCOMPARE(page.legend()->columns(), 6);

        page.resize(650, 560); // page width inside a 900 px window
        QTRY_VERIFY(page.table()->isColumnHidden(MeasurementRecordModel::Unit));
        QVERIFY(page.table()->isColumnHidden(MeasurementRecordModel::Method));
        QVERIFY(page.table()->isColumnHidden(MeasurementRecordModel::Collected));
        QCOMPARE(page.legend()->columns(), 3);

        // Status column stays fully inside the visible table width.
        QTRY_VERIFY(page.table()->columnViewportPosition(MeasurementRecordModel::Status)
                        + page.table()->columnWidth(MeasurementRecordModel::Status)
                    <= page.table()->viewport()->width());

        // A measured value now carries its unit; unmeasured values stay words.
        Measurement m;
        m.state = MeasurementState::Ok;
        m.value = QStringLiteral("23.4");
        page.model()->setMeasurement(4, m);
        QCOMPARE(page.model()->index(4, MeasurementRecordModel::Value).data().toString(), QStringLiteral("23.4 ms"));
        QCOMPARE(page.model()->index(5, MeasurementRecordModel::Value).data().toString(), QStringLiteral("Not tested"));

        // Form descriptors are not folded: an address stays an address.
        Measurement addr;
        addr.state = MeasurementState::Ok;
        addr.value = QStringLiteral("172.18.151.254/20");
        page.model()->setMeasurement(0, addr);
        QCOMPARE(page.model()->index(0, MeasurementRecordModel::Value).data().toString(),
                 QStringLiteral("172.18.151.254/20"));
    }

    void theSummaryFollowsTheMeasurements()
    {
        DashboardPage page;
        QVERIFY(page.summaryText().startsWith(QStringLiteral("Internet connection not tested yet")));
        page.markRunning({DashboardPage::kReachRow});
        QVERIFY(page.summaryText().startsWith(QStringLiteral("Checking")));
        QCOMPARE(page.model()->measurement(DashboardPage::kReachRow).state, MeasurementState::Pending);

        PingResult ping;
        ping.transmitted = 4;
        ping.received = 4;
        ping.reachable = true;
        ping.avgMs = 23.4;
        ping.collectedAt = QDateTime::currentDateTimeUtc();
        page.applyPing(ping);
        QVERIFY(page.summaryText().startsWith(QStringLiteral("Ubuntu reaches the internet. 23.4 ms average")));
        page.markRunning({DashboardPage::kReachRow}); // a known value is not hidden while measuring again
        QCOMPARE(page.model()->measurement(DashboardPage::kReachRow).state, MeasurementState::Ok);

        ping.reachable = false;
        ping.received = 0;
        ping.lossPercent = 100;
        ping.avgMs.reset();
        page.applyPing(ping);
        QVERIFY(page.summaryText().startsWith(QStringLiteral("Ubuntu does not reach the internet. 100% packet loss")));
    }

    void theInspectorShowsTheWholeErrorAndCanBeClosed()
    {
        DashboardPage page;
        page.showRecord();
        page.resize(1200, 800);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        QVERIFY(page.isInspectorOpen() && page.methodPanel()->isVisible());

        Measurement m;
        m.state = MeasurementState::Failed;
        m.error = QStringLiteral("download: the server refused the request because too much data was asked for (HTTP 429)");
        m.collectedAt = QDateTime::currentDateTimeUtc();
        page.model()->setMeasurement(DashboardPage::kDownloadRow, m);
        page.table()->selectRow(DashboardPage::kDownloadRow);
        QVERIFY(page.methodPanel()->shownError().endsWith(QStringLiteral("(HTTP 429)")));
        QCOMPARE(page.table()->columnSpan(DashboardPage::kDownloadRow, MeasurementRecordModel::Value), 2);
        m.state = MeasurementState::Ok;
        m.error.clear();
        m.value = 20.5;
        page.model()->setMeasurement(DashboardPage::kDownloadRow, m); // the open inspector follows
        QVERIFY(page.methodPanel()->shownError().isEmpty());
        QCOMPARE(page.table()->columnSpan(DashboardPage::kDownloadRow, MeasurementRecordModel::Value), 1);

        page.inspectorButton()->click();
        QTRY_VERIFY(!page.methodPanel()->isVisible());
        QVERIFY(!page.isInspectorOpen());
        page.inspectorButton()->click();
        QTRY_COMPARE(page.methodPanel()->width(), DashboardPage::kPanelWidth);

        page.resize(680, 560); // narrow: closed until asked for
        QTRY_VERIFY(!page.methodPanel()->isVisible());
        page.setInspectorOpen(true);
        QVERIFY(page.methodPanel()->isVisible() && page.methodPanel()->isCompact());
    }

    void theOverviewDrawsOnlyWhatWasMeasured()
    {
        DashboardPage page;
        SessionRecord record;
        page.setRecord(&record);
        const auto words = [&page](const char *id) { return page.overview()->block(QString::fromLatin1(id))->description(); };
        QVERIFY(words("network").contains(QStringLiteral("internet Not tested")));
        QCOMPARE(words("monitor"), QStringLiteral("No host is being monitored"));
        QCOMPARE(words("connections"), QStringLiteral("Listening ports: Not tested"));
        QCOMPARE(words("speedtest"), QStringLiteral("Download Not tested, upload Not tested"));
        QCOMPARE(words("diagnostics"), QStringLiteral("No test was run in this session"));
        QVERIFY(words("reports").startsWith(QStringLiteral("0 of 10")));

        PingResult ping;
        ping.transmitted = ping.received = 4;
        ping.reachable = true;
        ping.avgMs = 23.4;
        ping.collectedAt = QDateTime::currentDateTimeUtc();
        page.applyPing(ping);
        QTRY_VERIFY(words("network").endsWith(QStringLiteral("internet reached, 23.4 ms, 0% loss")));

        HostStats host(QStringLiteral("1.1.1.1"));
        HostCheck up;
        up.time = QDateTime::currentDateTimeUtc();
        up.online = up.resolved = true;
        up.rttMs = 20;
        HostCheck lost = up;
        lost.online = false;
        lost.rttMs.reset();
        host.add(up);
        host.add(lost);
        host.add(up);
        record.setMonitoredHosts({host});
        ScriptResult failed;
        failed.outcome = ScriptResult::Outcome::ScriptError;
        failed.script = QStringLiteral("diagnostics/ping.sh");
        failed.args = {QStringLiteral("no.invalid"), QStringLiteral("4")};
        failed.message = QStringLiteral("Name or service not known");
        record.add(failed);
        QTRY_COMPARE(words("diagnostics"), QStringLiteral("Ping no.invalid: Name or service not known"));
        QCOMPARE(words("monitor"), QStringLiteral("1.1.1.1 online, 2 of 3 checks answered"));

        // Drawing with and without data, wide and narrow; then a click leads to the page.
        page.resize(1050, 700);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        QCOMPARE(page.overview()->columns(), 3);
        page.grab();
        page.resize(680, 560);
        QTRY_COMPARE(page.overview()->columns(), 2);
        page.grab();
        QSignalSpy asked(&page, &DashboardPage::pageRequested);
        QTest::mouseClick(page.overview()->block(QStringLiteral("monitor")), Qt::LeftButton);
        QTest::keyClick(page.overview()->block(QStringLiteral("connections")), Qt::Key_Return);
        QCOMPARE(asked.count(), 2);
        QCOMPARE(asked.at(0).first().toString(), QStringLiteral("monitor"));
        QCOMPARE(asked.at(1).first().toString(), QStringLiteral("connections"));
    }

    void keyboardMovesThroughRows()
    {
        DashboardPage page;
        page.showRecord();
        page.resize(1300, 800);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        page.table()->setFocus();
        page.table()->selectRow(0);
        QTest::keyClick(page.table(), Qt::Key_Down);
        QCOMPARE(page.table()->currentIndex().row(), 1);
        QCOMPARE(page.methodPanel()->shownTitle(), page.model()->spec(1).quantity);
    }
};

QTEST_MAIN(TestDashboard)
#include "tst_dashboard.moc"
