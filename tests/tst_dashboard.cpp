// Tests for the Dashboard's measurement record and method panel.

#include <QLineEdit>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHeaderView>
#include <QScrollBar>
#include <QTableView>
#include <QTableWidget>
#include <QSplitter>
#include <QSignalSpy>
#include <QtTest>

#include "models/MeasurementRecordModel.h"
#include "services/DiagnosticsService.h"
#include <QPushButton>
#include "pages/DashboardPage.h"
#include "services/SessionRecord.h"
#include "widgets/Overview.h"
#include "widgets/PageHeader.h"
#include "widgets/WebsiteCheck.h"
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
        QVERIFY(page.summaryText().startsWith(QStringLiteral("Not checked yet")));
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
        QVERIFY(page.summaryText().startsWith(QStringLiteral("Online. Checked at ")));
        page.markRunning({DashboardPage::kReachRow}); // a known value is not hidden while measuring again
        QCOMPARE(page.model()->measurement(DashboardPage::kReachRow).state, MeasurementState::Ok);

        ping.received = 3;
        ping.lossPercent = 25;
        page.applyPing(ping); // a loss is never hidden behind "Online"
        QVERIFY(page.summaryText().startsWith(QStringLiteral("Online, but some answers got lost")));
        QVERIFY(page.summaryText().contains(QStringLiteral("25% lost")));

        ping.reachable = false;
        ping.received = 0;
        ping.lossPercent = 100;
        ping.avgMs.reset();
        page.applyPing(ping);
        QVERIFY(page.summaryText().startsWith(QStringLiteral("No answer from the internet")));
        QVERIFY(page.summaryText().contains(QStringLiteral("100% lost")));
        // A web request that works at the same time proves the connection.
        ExternalAddress address;
        address.ip = QStringLiteral("203.0.113.7");
        address.collectedAt = ping.collectedAt.addSecs(-600);
        page.applyExternalAddress(address); // too long ago to say anything
        QVERIFY(page.summaryText().startsWith(QStringLiteral("No answer from the internet")));
        address.collectedAt = ping.collectedAt.addSecs(3);
        page.applyExternalAddress(address);
        QVERIFY(page.summaryText().startsWith(QStringLiteral("Online, but pings get no answer")));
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

    void theOverviewShowsOnlyWhatWasMeasured()
    {
        DashboardPage page;
        SessionRecord record;
        page.setRecord(&record);
        const auto words = [&page](const char *part) { return page.overview()->words(QString::fromLatin1(part)); };
        QCOMPARE(words("path"), QStringLiteral("Internet not tested, your address there Not tested, gateway Not tested, this PC Not tested"));
        QCOMPARE(words("traffic"), QStringLiteral("↓ —, ↑ —")); // not "0 bit/s"
        QVERIFY(words("counters").contains(QStringLiteral("not read yet")));
        QCOMPARE(words("activity"), QStringLiteral("Nothing yet"));

        PingResult ping;
        ping.transmitted = ping.received = 4;
        ping.reachable = true;
        ping.avgMs = 23.4;
        ping.collectedAt = QDateTime::currentDateTimeUtc();
        page.applyPing(ping);
        ExternalAddress address;
        address.ip = QStringLiteral("203.0.113.7");
        address.collectedAt = ping.collectedAt;
        page.applyExternalAddress(address);
        QTRY_VERIFY(words("path").startsWith(QStringLiteral("Internet answers in 23.4 ms, your address there 203.0.113.7")));
        const QDateTime now = ping.collectedAt;
        page.setTraffic({{now.addSecs(-2), 4000, 2000}, {now, 12400, 1000}});
        QTRY_COMPARE(words("traffic"), QStringLiteral("↓ 12.4 kbit/s, ↑ 1.0 kbit/s"));

        HostStats host(QStringLiteral("1.1.1.1"));
        HostCheck up;
        up.time = now;
        up.online = up.resolved = true;
        up.rttMs = 20;
        host.add(up);
        HostStats gone(QStringLiteral("192.0.2.1"));
        HostCheck lost;
        lost.time = now;
        lost.resolved = true;
        gone.add(up);
        for (int i = 0; i < 3; ++i)
            gone.add(lost);
        host.add(lost); // a single lost ping is no outage
        host.add(up);
        record.setMonitoredHosts({host, gone});
        emit record.changed(); // as MonitorService does after every check
        emit record.changed(); // as MonitorService does after every check
        page.resize(1050, 760);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        QVERIFY(!page.overview()->isStacked());
        page.grab();
        // More height is used, not left empty, and is given back again.
        const int low = page.overview()->height();
        page.resize(1600, 1000);
        QTRY_VERIFY(page.overview()->height() > low + 200);
        page.grab();
        page.resize(1050, 760);
        QTRY_COMPARE(page.overview()->height(), low);
        page.resize(680, 560);
        QTRY_VERIFY(page.overview()->isStacked());
        page.grab();

        // Test results and changes of hosts, newest first.
        QTRY_COMPARE(words("activity"), QStringLiteral("192.0.2.1 stopped answering"));
        ScriptResult failed;
        failed.outcome = ScriptResult::Outcome::ScriptError;
        failed.script = QStringLiteral("diagnostics/ping.sh");
        failed.args = {QStringLiteral("no.invalid"), QStringLiteral("4")};
        failed.message = QStringLiteral("ping: no.invalid: Name or service not known");
        failed.finishedAt = now.addSecs(60);
        record.add(failed);
        QTRY_COMPARE(words("activity"), QStringLiteral("no.invalid was not found; 192.0.2.1 stopped answering"));

        // Hidden for pictures that are published.
        page.hideExternalAddress();
        QTRY_VERIFY(!words("path").contains(QStringLiteral("203.0.113.7")));
        page.applyExternalAddress(address);
        QTest::qWait(200);
        QVERIFY(!words("path").contains(QStringLiteral("203.0.113.7")));
    }

    void aWebsiteIsCheckedInThreeSteps()
    {
        QCOMPARE(WebsiteCheck::hostIn(QStringLiteral(" https://example.com/a?b=1 ")), QStringLiteral("example.com"));
        QCOMPARE(WebsiteCheck::hostIn(QStringLiteral("example.com/a")), QStringLiteral("example.com"));
        QCOMPARE(WebsiteCheck::hostIn(QStringLiteral("2606:4700::1")), QStringLiteral("2606:4700::1"));

        const auto fixture = [](const char *name) {
            QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/") + QLatin1String(name));
            ScriptResult r;
            if (f.open(QIODevice::ReadOnly)) {
                r.outcome = ScriptResult::Outcome::Ok;
                r.envelope = QJsonDocument::fromJson(f.readAll()).object();
            }
            return r;
        };
        const auto page = [](const QJsonObject &data) {
            ScriptResult r;
            r.outcome = ScriptResult::Outcome::Ok;
            r.envelope = {{QStringLiteral("schema"), 1}, {QStringLiteral("script"), QStringLiteral("diagnostics/web_check")}, {QStringLiteral("status"), QStringLiteral("ok")},
                          {QStringLiteral("collected_at"), QStringLiteral("2026-12-16T06:00:00Z")}, {QStringLiteral("data"), data}};
            return r;
        };

        WebsiteCheck check;
        QSignalSpy asked(&check, &WebsiteCheck::checkRequested);
        for (const char *bad : {"", "a b", "x;reboot", "$(id)"}) {
            check.input()->setText(QString::fromLatin1(bad));
            check.button()->click();
            QVERIFY(!check.verdict().isEmpty());
        }
        QCOMPARE(asked.count(), 0); // nothing wrong ever leaves the field

        check.input()->setText(QStringLiteral("https://example.com/"));
        QTest::keyClick(check.input(), Qt::Key_Return);
        QCOMPARE(asked.count(), 1);
        QCOMPARE(asked.first().at(0).toString(), QStringLiteral("example.com"));
        QCOMPARE(asked.first().at(1).toBool(), false);
        QVERIFY(!check.button()->isEnabled()); // one at a time
        check.applyName(fixture("dns_forward_recorded.json"));
        QCOMPARE(check.state(WebsiteCheck::Name), MeasurementState::Ok);
        QVERIFY(check.nameIsKnown());
        check.applyPing(fixture("ping_noreply_recorded.json"));
        QCOMPARE(check.state(WebsiteCheck::Ping), MeasurementState::Unavailable); // no red cross: this is normal
        QVERIFY(!check.button()->isEnabled()); // the website is still being tried
        check.applyWeb(page({{QStringLiteral("result"), QStringLiteral("page")}, {QStringLiteral("status"), 200}, {QStringLiteral("time_ms"), 1240.0},
                             {QStringLiteral("title"), QStringLiteral("Tom &amp; Jerry <b>x</b>")}}));
        QCOMPARE(check.stepText(WebsiteCheck::Web), QStringLiteral("Opens in 1.2 s: “Tom & Jerry <b>x</b>”")); // markup stays text
        QCOMPARE(check.verdict(), QStringLiteral("example.com is up")); // although it ignores pings
        QVERIFY(check.button()->isEnabled());

        // An address needs no name; a host without a website is not "down".
        check.input()->setText(QStringLiteral("1.1.1.1"));
        check.button()->click();
        QCOMPARE(asked.last().at(1).toBool(), true);
        QCOMPARE(check.state(WebsiteCheck::Name), MeasurementState::NotTested);
        check.applyWeb(page({{QStringLiteral("result"), QStringLiteral("none")}, {QStringLiteral("reason"), QStringLiteral("Connection refused")}}));
        check.applyPing(fixture("ping_ok_recorded.json"));
        QCOMPARE(check.verdict(), QStringLiteral("1.1.1.1 is on, but has no website that answers"));

        // A server asked by its address may not know which website is meant.
        check.button()->click();
        check.applyPing(fixture("ping_noreply_recorded.json"));
        check.applyWeb(page({{QStringLiteral("result"), QStringLiteral("page")}, {QStringLiteral("status"), 404}, {QStringLiteral("time_ms"), 90.0}}));
        QCOMPARE(check.stepText(WebsiteCheck::Web), QStringLiteral("Error 404, page not found"));
        QCOMPARE(check.verdict(), QStringLiteral("1.1.1.1 answers with an error page"));

        // Without an address nothing else is tested, and that is said.
        check.input()->setText(QStringLiteral("no.invalid"));
        check.button()->click();
        ScriptResult unknown;
        unknown.outcome = ScriptResult::Outcome::ScriptError;
        unknown.message = QStringLiteral("no answer from the resolver");
        check.applyName(unknown);
        QCOMPARE(check.verdict(), QStringLiteral("no.invalid was not found"));
        QCOMPARE(check.state(WebsiteCheck::Web), MeasurementState::NotTested);
        QVERIFY(check.button()->isEnabled());
    }

    void theOverviewLeadsToTheOtherPagesAndTheRecord()
    {
        DashboardPage page;
        page.resize(1050, 760);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        QSignalSpy asked(&page, &DashboardPage::pageRequested);
        QSignalSpy refreshed(&page, &DashboardPage::refreshRequested);
        for (QPushButton *link : page.overview()->findChildren<QPushButton *>(QStringLiteral("linkButton")))
            link->click();
        QStringList pages;
        for (const QList<QVariant> &call : asked)
            pages << call.first().toString();
        pages.sort();
        QCOMPARE(pages, (QStringList{QStringLiteral("diagnostics"), QStringLiteral("network")}));
        page.overview()->refreshButton()->click();
        QCOMPARE(refreshed.count(), 1);

        QVERIFY(!page.table()->isVisible());
        page.overview()->detailsButton()->click();
        QVERIFY(page.table()->isVisible() && page.header()->isVisible());
        page.showOverview();
        QVERIFY(page.overview()->isVisible() && !page.header()->isVisible());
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

    void partsCanBeResizedAndGoBack()
    {
        DashboardPage page;
        page.resize(1150, 800);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        Overview *o = page.overview();
        QSignalSpy moved(o, &Overview::sharesChanged);
        const QList<QSplitter *> rows = o->findChildren<QSplitter *>(QStringLiteral("dashboardRows"));
        QSplitter *columns = o->findChild<QSplitter *>(QStringLiteral("contentSplitter"));
        QCOMPARE(rows.size(), 2);
        QVERIFY(columns);
        QVERIFY(o->shares().isEmpty());
        const auto drag = [](QSplitter *s, const QPoint &by) {
            QWidget *h = s->handle(1);
            const QPoint at = h->rect().center();
            QTest::mousePress(h, Qt::LeftButton, {}, at);
            QTest::mouseMove(h, at + by / 2);
            QTest::mouseMove(h, h->mapFromGlobal(h->mapToGlobal(at) + by - by / 2));
            QTest::mouseRelease(h, Qt::LeftButton);
        };
        for (const auto &[s, by] : {std::pair{rows.at(0), QPoint(0, 70)}, std::pair{columns, QPoint(-90, 0)}, std::pair{rows.at(1), QPoint(0, 40)}}) {
            const QList<int> before = s->sizes();
            drag(s, by);
            QVERIFY2(s->sizes().at(0) != before.at(0), qPrintable(s->objectName()));
            QTest::mouseDClick(s->handle(1), Qt::LeftButton);
            QVERIFY2(qAbs(s->sizes().at(0) - before.at(0)) <= 12, qPrintable(QStringLiteral("%1 %2").arg(s->sizes().at(0)).arg(before.at(0))));
            drag(s, by);
        }
        QTRY_COMPARE(moved.count() > 0, true);
        QCOMPARE(o->shares().size(), 3);

        // The same places again in a new window, also of another size.
        DashboardPage second;
        second.resize(1500, 950);
        second.overview()->setShares(o->shares());
        second.show();
        QVERIFY(QTest::qWaitForWindowExposed(&second));
        const QList<int> a = rows.at(0)->sizes(), b = second.overview()->findChildren<QSplitter *>(QStringLiteral("dashboardRows")).at(0)->sizes();
        QVERIFY(qAbs(double(a.at(0)) / (a.at(0) + a.at(1)) - double(b.at(0)) / (b.at(0) + b.at(1))) < 0.04);
        QTest::qWait(50);
        const QList<int> c = rows.at(1)->sizes(), d = second.overview()->findChildren<QSplitter *>(QStringLiteral("dashboardRows")).at(1)->sizes();
        QVERIFY2(qAbs(double(c.at(0)) / (c.at(0) + c.at(1)) - double(d.at(0)) / (d.at(0) + d.at(1))) < 0.06, qPrintable(QStringLiteral("%1/%2 %3/%4").arg(c.at(0)).arg(c.at(1)).arg(d.at(0)).arg(d.at(1))));
        // Never gone, however far it is dragged.
        drag(rows.at(0), {0, -2000});
        QVERIFY(rows.at(0)->sizes().at(0) >= 190);
        drag(rows.at(0), {0, 4000});
        QVERIFY(rows.at(0)->sizes().at(1) >= 190);
    }

    void anOldWebAnswerDoesNotMakeItOnline()
    {
        DashboardPage page;
        page.resize(1150, 800);
        page.show();
        const QDateTime now = QDateTime::currentDateTimeUtc();
        PingResult lost;
        lost.target = DashboardPage::pingTarget();
        lost.transmitted = 4;
        lost.lossPercent = 100;
        lost.collectedAt = now;
        page.applyExternalAddress({QStringLiteral("203.0.113.7"), {}, now.addSecs(-30)});
        page.pingStarted(); // a new check: the web answer is from before it
        page.pingEnded();
        page.applyPing(lost);
        QVERIFY2(page.summaryText().contains(QStringLiteral("No answer from the internet")), qPrintable(page.summaryText()));
        page.applyExternalAddress({QStringLiteral("203.0.113.7"), {}, now.addSecs(1)}); // asked in the same round
        QVERIFY(page.summaryText().contains(QStringLiteral("Online, but pings get no answer")));
        ScriptResult failed;
        failed.outcome = ScriptResult::Outcome::ScriptError;
        failed.message = QStringLiteral("curl: (6) Could not resolve host");
        page.applyExternalFailure(failed);
        QVERIFY(page.summaryText().contains(QStringLiteral("No answer from the internet")));
    }
};

QTEST_MAIN(TestDashboard)
#include "tst_dashboard.moc"
