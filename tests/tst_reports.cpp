// Phase 13 tests: reports built from recorded real results. Function only.

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>

#include "pages/ReportsPage.h"
#include "services/Report.h"
#include "services/SessionRecord.h"

namespace {

QByteArray read(const QString &name)
{
    QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/") + name);
    if (!f.open(QIODevice::ReadOnly))
        qFatal("missing fixture %s", qPrintable(name));
    return f.readAll();
}

ScriptResult good(const char *script, const char *fixture)
{
    ScriptResult r;
    r.outcome = ScriptResult::Outcome::Ok;
    r.exitCode = 0;
    r.script = QString::fromLatin1(script);
    r.envelope = QJsonDocument::fromJson(read(QString::fromLatin1(fixture))).object();
    r.finishedAt = QDateTime::fromString(r.envelope.value(QStringLiteral("collected_at")).toString(), Qt::ISODate);
    return r;
}

ScriptResult bad(const char *script, const QString &message, int exitCode, const QStringList &args = {})
{
    ScriptResult r;
    r.outcome = ScriptResult::Outcome::ScriptError;
    r.exitCode = exitCode;
    r.script = QString::fromLatin1(script);
    r.args = args;
    r.message = message;
    r.finishedAt = QDateTime::currentDateTimeUtc();
    return r;
}

void fill(SessionRecord &record)
{
    record.add(good("utilities/system_info.sh", "system_info_recorded.json"));
    record.add(good("network/interfaces.sh", "interfaces_recorded.json"));
    record.add(good("connections/sockets.sh", "sockets_recorded.json"));
    record.add(good("diagnostics/ping.sh", "ping_ok_recorded.json"));
    record.add(good("diagnostics/ping.sh", "ping_noreply_recorded.json"));
    record.add(good("diagnostics/traceroute.sh", "traceroute_recorded.json"));
    record.add(good("diagnostics/dns_lookup.sh", "dns_forward_recorded.json"));
    for (const QByteArray &line : read(QStringLiteral("speedtest_recorded.ndjson")).split('\n')) {
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.value(QStringLiteral("type")).toString() == QLatin1String("finished"))
            record.setSpeedTest(*SpeedTestResult::fromJson(o, nullptr));
    }
    HostStats host(QStringLiteral("1.1.1.1"));
    for (const QByteArray &line : read(QStringLiteral("monitor_recorded.ndjson")).split('\n')) {
        QString name;
        const auto check = HostCheck::fromLine(QJsonDocument::fromJson(line).object(), &name);
        if (check && name == host.host)
            host.add(*check);
    }
    if (host.checks > 0)
        record.setMonitoredHosts({host});
}

const QStringList kSections{QStringLiteral("system"), QStringLiteral("interfaces"), QStringLiteral("ip"), QStringLiteral("gateway"),
                            QStringLiteral("dns"), QStringLiteral("connectivity"), QStringLiteral("monitoring"),
                            QStringLiteral("ports"), QStringLiteral("statistics"), QStringLiteral("speed")};

} // namespace

class TestReports : public QObject
{
    Q_OBJECT

private slots:
    void anEmptySessionSaysNotTestedEverywhere()
    {
        SessionRecord record;
        const Report r = Report::build(record, QDateTime::currentDateTimeUtc());
        QCOMPARE(r.sections.size(), kSections.size());
        for (int i = 0; i < kSections.size(); ++i) {
            const ReportSection &s = r.sections.at(i);
            QCOMPARE(s.id, kSections.at(i));
            QCOMPARE(s.state, MeasurementState::NotTested);
            QVERIFY(!s.message.isEmpty());
            QVERIFY(s.facts.isEmpty() && s.tables.isEmpty() && !s.collectedAt.isValid());
        }
        QCOMPARE(r.toText().count(QStringLiteral("NOT TESTED")), 10);
        QVERIFY(r.raw.isEmpty());
    }

    void recordedResultsFillEverySection()
    {
        SessionRecord record;
        fill(record);
        const Report r = Report::build(record, QDateTime::currentDateTimeUtc());
        for (const ReportSection &s : r.sections) {
            QVERIFY2(s.state == MeasurementState::Ok || s.state == MeasurementState::Stale, qPrintable(s.id));
            QVERIFY2(!s.facts.isEmpty() || !s.tables.isEmpty(), qPrintable(s.id));
            QVERIFY2(!s.sources.isEmpty() && s.collectedAt.isValid(), qPrintable(s.id));
        }
        // The text holds the values the scripts returned.
        const QString text = r.toText();
        const QJsonObject system = good("", "system_info_recorded.json").envelope.value(QStringLiteral("data")).toObject();
        QVERIFY(text.contains(system.value(QStringLiteral("kernel")).toString()));
        QVERIFY(text.contains(QStringLiteral("No reply")));
        QVERIFY(text.contains(QStringLiteral("Mbps")));
        QCOMPARE(r.section(QStringLiteral("connectivity"))->tables.size(), 3); // no port was checked
        QVERIFY(!text.contains(QStringLiteral(" 0.0 ms")) && !text.contains(QStringLiteral(" 0.000 ms")));
        QCOMPARE(r.section(QStringLiteral("dns"))->sources, QStringList{QStringLiteral("cat /etc/resolv.conf")});
        QCOMPARE(r.section(QStringLiteral("connectivity"))->tables.first().rows.size(), 2);
    }

    void oldResultsAreStale()
    {
        SessionRecord record;
        const ScriptResult net = good("network/interfaces.sh", "interfaces_recorded.json");
        record.add(net);
        const auto state = [&](int seconds) {
            return Report::build(record, net.finishedAt.addSecs(seconds)).section(QStringLiteral("interfaces"))->state;
        };
        QCOMPARE(state(10), MeasurementState::Ok);
        QCOMPARE(state(Report::kFreshSeconds + 1), MeasurementState::Stale);
    }

    void failuresAreReportedWithTheirReason()
    {
        SessionRecord record;
        record.add(bad("network/interfaces.sh", QStringLiteral("ip is not installed"), 3));
        record.add(bad("connections/sockets.sh", QStringLiteral("ss failed"), 6));
        record.add(bad("diagnostics/ping.sh", QStringLiteral("Name or service not known"), 5, {QStringLiteral("no.invalid"), QStringLiteral("4")}));
        Report r = Report::build(record, QDateTime::currentDateTimeUtc());
        QCOMPARE(r.section(QStringLiteral("ip"))->state, MeasurementState::Unavailable);
        QCOMPARE(r.section(QStringLiteral("ports"))->state, MeasurementState::Failed);
        QCOMPARE(r.section(QStringLiteral("ports"))->message, QStringLiteral("ss failed"));
        QCOMPARE(r.section(QStringLiteral("connectivity"))->state, MeasurementState::Failed);
        QVERIFY(r.toText().contains(QStringLiteral("no.invalid")) && r.toText().contains(QStringLiteral("Name or service not known")));

        // A later failure does not delete the older values, but marks them.
        record.add(good("connections/sockets.sh", "sockets_recorded.json"));
        record.add(bad("connections/sockets.sh", QStringLiteral("ss failed again"), 6));
        r = Report::build(record, good("", "sockets_recorded.json").finishedAt);
        QCOMPARE(r.section(QStringLiteral("ports"))->state, MeasurementState::Stale);
        QVERIFY(r.section(QStringLiteral("ports"))->message.contains(QStringLiteral("ss failed again")));
        QVERIFY(!r.section(QStringLiteral("ports"))->tables.isEmpty());
    }

    void stoppedTestsAreNotRecorded()
    {
        SessionRecord record;
        QSignalSpy changed(&record, &SessionRecord::changed);
        ScriptResult r = bad("diagnostics/ping.sh", {}, -1);
        r.outcome = ScriptResult::Outcome::Cancelled;
        record.add(r);
        r.outcome = ScriptResult::Outcome::Rejected;
        record.add(r);
        QCOMPARE(record.tests().size(), 0);
        QCOMPARE(changed.count(), 0);
        for (int i = 0; i < SessionRecord::kMaxTests + 5; ++i)
            record.add(good("diagnostics/ping.sh", "ping_ok_recorded.json"));
        QCOMPARE(record.tests().size(), SessionRecord::kMaxTests);
    }

    void jsonIsValidAndKeepsTheRawResults()
    {
        SessionRecord record;
        fill(record);
        const Report r = Report::build(record, QDateTime::currentDateTimeUtc());
        QJsonParseError error;
        const QJsonObject o = QJsonDocument::fromJson(r.toJson(), &error).object();
        QCOMPARE(error.error, QJsonParseError::NoError);
        QCOMPARE(o.value(QStringLiteral("format")).toString(), QStringLiteral("assay-report"));
        QCOMPARE(o.value(QStringLiteral("sections")).toArray().size(), 10);
        QCOMPARE(o.value(QStringLiteral("raw_results")).toObject().value(QStringLiteral("network")).toObject(),
                 good("", "interfaces_recorded.json").envelope);
    }

    void htmlIsWellFormedAndEscaped()
    {
        SessionRecord record;
        fill(record);
        record.add(bad("diagnostics/ping.sh", QStringLiteral("<script>alert(1)</script> & \"x\""), 5, {QStringLiteral("<b>host</b>")}));
        QString html = Report::build(record, QDateTime::currentDateTimeUtc()).toHtml();
        QVERIFY(!html.contains(QStringLiteral("<script")) && !html.contains(QStringLiteral("<b>")));
        QVERIFY(html.contains(QStringLiteral("&lt;script&gt;")));
        QVERIFY(!html.contains(QStringLiteral("http://")) && !html.contains(QStringLiteral("src=")));
        // Read as XML (after closing the void tags) to prove that every tag is closed.
        html.replace(QStringLiteral("<br>"), QStringLiteral("<br/>"));
        html.replace(QRegularExpression(QStringLiteral("(<meta [^>]*)>")), QStringLiteral("\\1/>"));
        QXmlStreamReader xml(html);
        while (!xml.atEnd())
            xml.readNext();
        QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));
    }

    void aReportCanLeaveOutWhatIdentifiesThePc()
    {
        SessionRecord record;
        fill(record);
        const Report full = Report::build(record, QDateTime::currentDateTimeUtc());
        const QJsonObject system = good("", "system_info_recorded.json").envelope.value(QStringLiteral("data")).toObject();
        const QString host = system.value(QStringLiteral("hostname")).toString();
        const QString mac = full.section(QStringLiteral("interfaces"))->tables.first().rows.last().at(2);
        QVERIFY(!host.isEmpty() && mac.count(QLatin1Char(':')) == 5);
        QVERIFY(full.toText().contains(mac) && full.toText().contains(host));
        const Report safe = full.withoutIdentity();
        for (const QString &text : {safe.toText(), QString::fromUtf8(safe.toJson()), safe.toHtml()}) {
            QVERIFY(!text.contains(mac));
            QVERIFY(!text.contains(QRegularExpression(QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(host)))));
            QVERIFY(!text.contains(QRegularExpression(QStringLiteral("ff:fe[0-9a-f]{2}:"))));
        }
        QVERIFY(safe.toText().contains(QStringLiteral("172."))); // ordinary addresses stay
        QCOMPARE(safe.sections.size(), full.sections.size());
    }

    void pageSavesWhatItShows()
    {
        SessionRecord record;
        fill(record);
        ReportsPage page(nullptr);
        const Report r = Report::build(record, QDateTime::currentDateTimeUtc());
        page.showReport(r);
        QCOMPARE(page.previewText(), r.toText());
        QVERIFY(page.statusText().startsWith(QStringLiteral("All 10")));
        QTemporaryDir dir;
        const auto saved = [&](const char *name, ReportsPage::Format format) {
            const QString file = dir.filePath(QString::fromLatin1(name));
            if (!page.saveTo(file, format).isEmpty())
                return QByteArray();
            QFile f(file);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        QCOMPARE(saved("r.txt", ReportsPage::Format::Text), r.toText().toUtf8());
        QCOMPARE(saved("r.json", ReportsPage::Format::Json), r.toJson());
        QCOMPARE(saved("r.html", ReportsPage::Format::Html), r.toHtml().toUtf8());
        const QByteArray pdf = saved("r.pdf", ReportsPage::Format::Pdf);
        QVERIFY(pdf.startsWith("%PDF-") && pdf.trimmed().endsWith("%%EOF"));
        QVERIFY(!page.saveTo(dir.filePath(QStringLiteral("no/such/folder/r.txt")), ReportsPage::Format::Text).isEmpty());

        SessionRecord empty;
        page.showReport(Report::build(empty, QDateTime::currentDateTimeUtc()));
        QVERIFY(page.statusText().startsWith(QStringLiteral("0 of 10")));
    }
};

QTEST_MAIN(TestReports)
#include "tst_reports.moc"
