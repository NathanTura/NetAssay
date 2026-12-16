// Phase 6 tests: input validation, parsing recorded real diagnostics output,
// the Diagnostics tabs (validation, no process for bad input), and the
// Dashboard rows 04-06.

#include <QFile>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTabWidget>
#include <QSignalSpy>
#include <QSpinBox>
#include <QtTest>

#include "core/InputValidator.h"
#include "models/MeasurementRecordModel.h"
#include "pages/DashboardPage.h"
#include "pages/DiagnosticsPage.h"
#include "widgets/TracePath.h"

#include <QLabel>
#include "services/DiagnosticsService.h"
#include "widgets/StatePanel.h"

namespace {

QJsonObject fixture(const char *name)
{
    QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/") + QLatin1String(name));
    if (!f.open(QIODevice::ReadOnly))
        qFatal("missing fixture %s", name);
    return QJsonDocument::fromJson(f.readAll()).object();
}

} // namespace

class TestDiagnostics : public QObject
{
    Q_OBJECT

private slots:
    // ---- InputValidator (same vectors as backend/tests/run_all.sh) ----------
    void acceptsValidTargets_data()
    {
        QTest::addColumn<QString>("text");
        for (const char *t : {"example.com", "localhost", "a-b.c.d", "1.1.1.1", "255.255.255.255", "::1",
                              "fe80::1", "2606:4700::6810:84e5", "::ffff:192.0.2.1", "xn--bcher-kva.example",
                              "example.com."})
            QTest::newRow(t) << QString::fromLatin1(t);
    }
    void acceptsValidTargets()
    {
        QFETCH(QString, text);
        QVERIFY2(InputValidator::isTarget(text), qPrintable(text));
        QVERIFY(InputValidator::targetProblem(text).isEmpty());
    }

    void rejectsInvalidTargets_data()
    {
        QTest::addColumn<QString>("text");
        for (const char *t : {"", "-c", "--help", "a b", "x;id", "$(whoami)", "`id`", "256.1.1.1", "1.2.3",
                              "-1.1.1.1", "host_name", "a..b", ".a", "1::2::3", "12345::", "fe80:::1",
                              " example.com", "example.com\n"})
            QTest::newRow(t) << QString::fromLatin1(t);
        QTest::newRow("254 chars") << QString(254, QLatin1Char('x'));
        QTest::newRow("unicode") << QStringLiteral("bücher.example");
    }
    void rejectsInvalidTargets()
    {
        QFETCH(QString, text);
        QVERIFY2(!InputValidator::isTarget(text) || text != text.trimmed(), qPrintable(text));
        QVERIFY2(!InputValidator::targetProblem(text).isEmpty(), qPrintable(text));
    }

    void explainsWhyInPlainWords()
    {
        QVERIFY(InputValidator::targetProblem(QStringLiteral("256.1.1.1")).contains(QStringLiteral("not a valid IPv4")));
        QVERIFY(InputValidator::targetProblem(QStringLiteral("-c")).contains(QStringLiteral("cannot start with '-'")));
        QVERIFY(InputValidator::hostnameProblem(QStringLiteral("1.1.1.1")).contains(QStringLiteral("Reverse")));
        QVERIFY(InputValidator::addressProblem(QStringLiteral("example.com")).contains(QStringLiteral("not an IP")));
    }

    // ---- parsing recorded real output -------------------------------------------
    void parsesARealPing()
    {
        QString error;
        const auto r = PingResult::fromEnvelope(fixture("ping_ok_recorded.json"), &error);
        QVERIFY2(r, qPrintable(error));
        QCOMPARE(r->target, QStringLiteral("1.1.1.1"));
        QCOMPARE(r->transmitted, 4);
        QVERIFY(r->received > 0);
        QVERIFY(r->reachable);
        QVERIFY(r->avgMs.has_value());
        QVERIFY(*r->minMs <= *r->avgMs && *r->avgMs <= *r->maxMs);
        QCOMPARE(r->replies.size(), r->received);
        QCOMPARE(r->command, QStringLiteral("ping -c 4 -W 2 -n 1.1.1.1"));
        QVERIFY(r->collectedAt.isValid());
    }

    void parsesAPingWithNoReply()
    {
        const auto r = PingResult::fromEnvelope(fixture("ping_noreply_recorded.json"), nullptr);
        QVERIFY(r);
        QVERIFY(!r->reachable);
        QCOMPARE(r->received, 0);
        QCOMPARE(r->lossPercent, 100.0);
        QVERIFY(!r->avgMs.has_value()); // no invented round-trip time
        QVERIFY(r->replies.isEmpty());
    }

    void tracePathDrawsEveryHop()
    {
        const auto r = TraceResult::fromEnvelope(fixture("traceroute_recorded.json"), nullptr);
        TracePath path;
        path.setResult(*r);
        QCOMPARE(path.hopCount(), int(r->hops.size()));
        for (int i = 0; i < path.hopCount(); ++i) {
            QVERIFY(path.description(i).startsWith(QStringLiteral("Hop %1:").arg(r->hops.at(i).hop)));
            QCOMPARE(path.description(i).contains(QStringLiteral("no reply")), r->hops.at(i).timeout);
        }
        path.resize(320, path.sizeHint().height());
        path.grab();
        path.resize(700, path.sizeHint().height());
        path.grab();
        // Every address can be selected, and is shown in full.
        QStringList shown;
        for (const QLabel *label : path.findChildren<QLabel *>()) {
            QVERIFY(label->textInteractionFlags() & Qt::TextSelectableByMouse);
            QVERIFY(label->width() >= label->sizeHint().width());
            shown << label->text();
        }
        QStringList expected;
        for (const TraceHop &h : r->hops)
            if (!h.timeout)
                expected << h.address;
        QCOMPARE(shown, expected);
    }

    void parsesARealTraceroute()
    {
        const auto r = TraceResult::fromEnvelope(fixture("traceroute_recorded.json"), nullptr);
        QVERIFY(r);
        QVERIFY(!r->hops.isEmpty());
        QCOMPARE(r->hops.first().hop, 1);
        QCOMPARE(r->answeredHops + r->silentHops, int(r->hops.size()));
        for (const TraceHop &h : r->hops) {
            QCOMPARE(h.timeout, h.address.isEmpty());
            if (h.timeout)
                QVERIFY(!h.rttMs.has_value()); // a silent hop has no time
        }
        if (r->reached)
            QCOMPARE(r->hops.last().address, r->destination);
    }

    void parsesRealDnsLookups()
    {
        const auto fwd = DnsResult::fromEnvelope(fixture("dns_forward_recorded.json"), nullptr);
        QVERIFY(fwd);
        QCOMPARE(fwd->mode, QStringLiteral("forward"));
        QCOMPARE(fwd->queries.size(), 2);
        QCOMPARE(fwd->queries.at(0).type, QStringLiteral("A"));
        QCOMPARE(fwd->queries.at(1).type, QStringLiteral("AAAA"));
        QVERIFY(fwd->found);
        QVERIFY(!fwd->addresses.isEmpty());
        QVERIFY(!fwd->server.isEmpty());

        const auto rev = DnsResult::fromEnvelope(fixture("dns_reverse_recorded.json"), nullptr);
        QVERIFY(rev);
        QCOMPARE(rev->mode, QStringLiteral("reverse"));
        QCOMPARE(rev->queries.first().type, QStringLiteral("PTR"));
        QVERIFY(!rev->names.isEmpty());
    }

    void refusesEnvelopesFromOtherScripts()
    {
        QString error;
        QVERIFY(!PingResult::fromEnvelope(fixture("dns_forward_recorded.json"), &error));
        QVERIFY(error.contains(QStringLiteral("not from")));
        QVERIFY(!TraceResult::fromEnvelope(fixture("ping_ok_recorded.json"), nullptr));
    }

    // ---- service + tabs (no WSL needed: bad input never reaches it) ------------
    void invalidInputIsRejectedBeforeWsl()
    {
        WslRunner runner(BackendConfig::defaults());
        QSignalSpy started(&runner, &WslRunner::started);
        DiagnosticsService service(&runner);
        ScriptResult result;
        bool done = false;
        service.ping(QStringLiteral("x;id"), 4, [&](const ScriptResult &r) {
            result = r;
            done = true;
        });
        QTRY_VERIFY(done);
        QCOMPARE(result.outcome, ScriptResult::Outcome::Rejected);
        QCOMPARE(started.count(), 0);

        done = false;
        service.ping(QStringLiteral("1.1.1.1"), 99, [&](const ScriptResult &r) {
            result = r;
            done = true;
        });
        QTRY_VERIFY(done);
        QCOMPARE(result.outcome, ScriptResult::Outcome::Rejected);
        QCOMPARE(started.count(), 0);
    }

    void tabShowsTheValidationMessageAndRunsNothing()
    {
        WslRunner runner(BackendConfig::defaults());
        QSignalSpy started(&runner, &WslRunner::started);
        DiagnosticsService service(&runner);
        DiagnosticsPage page(&service);
        PingTab *tab = page.pingTab();
        tab->input()->setText(QStringLiteral("256.1.1.1"));
        tab->run();
        QVERIFY(tab->validationText().contains(QStringLiteral("not a valid IPv4")));
        QVERIFY(!tab->isRunning());
        QCOMPARE(started.count(), 0);
    }

    void commandPreviewFollowsTheInputs()
    {
        DiagnosticsPage page(nullptr);
        page.pingTab()->input()->setText(QStringLiteral("example.com"));
        page.pingTab()->countBox()->setValue(7);
        QCOMPARE(page.pingTab()->commandPreview(), QStringLiteral("ping -c 7 -W 2 -n example.com"));
        page.tracerouteTab()->input()->setText(QStringLiteral("1.1.1.1"));
        page.tracerouteTab()->hopsBox()->setValue(12);
        QCOMPARE(page.tracerouteTab()->commandPreview(), QStringLiteral("traceroute -n -w 2 -q 1 -m 12 1.1.1.1"));
        page.dnsTab()->reverseButton()->setChecked(true);
        page.dnsTab()->input()->setText(QStringLiteral("1.1.1.1"));
        QVERIFY(page.dnsTab()->commandPreview().contains(QStringLiteral("-x 1.1.1.1")));
    }

    void pageWithoutBackendCannotRun()
    {
        DiagnosticsPage page(nullptr);
        QCOMPARE(page.tabs()->count(), 4);
        QVERIFY(!page.pingTab()->runButton()->isEnabled());
        QCOMPARE(page.pingTab()->statePanel()->kind(), StatePanel::Kind::Unavailable);
    }

    // ---- Dashboard rows 04-06 -------------------------------------------------------
    void dashboardRowsFromAReachablePing()
    {
        DashboardPage dash;
        const auto r = PingResult::fromEnvelope(fixture("ping_ok_recorded.json"), nullptr);
        dash.applyPing(*r);
        const MeasurementRecordModel *m = dash.model();
        QCOMPARE(m->measurement(DashboardPage::kReachRow).state, MeasurementState::Ok);
        QVERIFY(m->measurement(DashboardPage::kReachRow).value.toString().startsWith(QStringLiteral("Yes")));
        QCOMPARE(m->measurement(DashboardPage::kLatencyRow).value.toString(), QString::number(*r->avgMs, 'f', 1));
        QCOMPARE(m->measurement(DashboardPage::kLossRow).value.toString(), QString::number(r->lossPercent, 'g', 4));
        QCOMPARE(m->measurement(DashboardPage::kLatencyRow).source, QStringLiteral("ping -c 4 -W 2 -n 1.1.1.1"));
    }

    void unreachablePingIsMeasuredButHasNoLatency()
    {
        DashboardPage dash;
        dash.applyPing(*PingResult::fromEnvelope(fixture("ping_noreply_recorded.json"), nullptr));
        const MeasurementRecordModel *m = dash.model();
        QCOMPARE(m->measurement(DashboardPage::kReachRow).state, MeasurementState::Ok);
        QVERIFY(m->measurement(DashboardPage::kReachRow).value.toString().startsWith(QStringLiteral("No")));
        QCOMPARE(m->measurement(DashboardPage::kLatencyRow).state, MeasurementState::Unavailable);
        QCOMPARE(m->measurement(DashboardPage::kLossRow).value.toString(), QStringLiteral("100"));
    }

    void failedPingMarksTheRowsFailed()
    {
        DashboardPage dash;
        ScriptResult r;
        r.outcome = ScriptResult::Outcome::ScriptError;
        r.message = QStringLiteral("ping: 1.1.1.1: Temporary failure in name resolution");
        r.finishedAt = QDateTime::currentDateTimeUtc();
        dash.applyPingFailure(r);
        QCOMPARE(dash.model()->measurement(DashboardPage::kLatencyRow).state, MeasurementState::Failed);
        QVERIFY(dash.model()->measurement(DashboardPage::kLatencyRow).error.contains(r.message));
    }
};

QTEST_MAIN(TestDiagnostics)
#include "tst_diagnostics.moc"
