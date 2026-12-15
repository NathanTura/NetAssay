// Unit tests: parsing env_check output into EnvironmentInfo, and the
// Dashboard's TShark measurement derived from it. Uses a recorded real output
// (tests/fixtures/env_check_recorded.json), so no WSL is needed.

#include <QFile>
#include <QJsonDocument>
#include <QtTest>

#include "services/EnvironmentService.h"

namespace {

QJsonObject recorded()
{
    QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/env_check_recorded.json"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

} // namespace

class TestEnvironment : public QObject
{
    Q_OBJECT

private slots:
    void recordedFixtureIsARealEnvelope()
    {
        const QJsonObject env = recorded();
        QVERIFY2(!env.isEmpty(), "fixture missing or not JSON");
        QCOMPARE(env.value(QStringLiteral("schema")).toInt(), 1);
        QCOMPARE(env.value(QStringLiteral("script")).toString(), QStringLiteral("system/env_check"));
    }

    void parsesTheRecordedOutput()
    {
        QString error;
        const auto info = EnvironmentInfo::fromEnvelope(recorded(), &error);
        QVERIFY2(info.has_value(), qPrintable(error));
        QCOMPARE(info->distroId, QStringLiteral("ubuntu"));
        QVERIFY(info->distroPretty.startsWith(QStringLiteral("Ubuntu")));
        QVERIFY(info->kernel.contains(QStringLiteral("microsoft")));
        QVERIFY(info->isWsl);
        QCOMPARE(info->networkingMode, QStringLiteral("nat"));
        QCOMPARE(info->tools.size(), 22);
        QVERIFY(info->collectedAt.isValid());
        QCOMPARE(info->collectedAt.timeSpec(), Qt::UTC);
        QVERIFY(info->pingUnprivileged);
    }

    void missingToolsMatchTheErrors()
    {
        const auto info = EnvironmentInfo::fromEnvelope(recorded(), nullptr);
        QVERIFY(info);
        const QStringList missing = info->missingRequiredTools();
        // Recorded on a machine without Wireshark tools.
        QCOMPARE(missing, (QStringList{QStringLiteral("tshark"), QStringLiteral("dumpcap"),
                                       QStringLiteral("capinfos")}));
        QCOMPARE(info->errors.size(), missing.size());
        QCOMPARE(info->envelopeStatus, QStringLiteral("partial"));
        QVERIFY(info->tool(QStringLiteral("ip"))->present);
        QVERIFY(!info->tool(QStringLiteral("ip"))->path.isEmpty());
        QCOMPARE(info->tool(QStringLiteral("nope")), nullptr);
    }

    void missingTsharkIsUnavailableNeverZero()
    {
        const auto info = EnvironmentInfo::fromEnvelope(recorded(), nullptr);
        QVERIFY(info);
        const Measurement m = info->tsharkMeasurement();
        QCOMPARE(m.state, MeasurementState::Unavailable);
        QVERIFY(!m.value.isValid());
        QVERIFY(m.error.contains(QStringLiteral("sudo apt install tshark")));
        QCOMPARE(m.source, QStringLiteral("tshark --version"));
        QCOMPARE(m.collectedAt, info->collectedAt);
        QVERIFY(!info->canCapture);
        QCOMPARE(info->captureReason, QStringLiteral("tshark is not installed"));
    }

    void presentTsharkReportsItsVersion()
    {
        // Synthetic parser input (not shown anywhere): the recorded envelope with
        // the tshark block as a real installation reports it.
        QJsonObject env = recorded();
        QJsonObject data = env.value(QStringLiteral("data")).toObject();
        QJsonObject tshark = data.value(QStringLiteral("tshark")).toObject();
        tshark.insert(QStringLiteral("present"), true);
        tshark.insert(QStringLiteral("version"), QStringLiteral("TShark (Wireshark) 4.6.4."));
        data.insert(QStringLiteral("tshark"), tshark);
        env.insert(QStringLiteral("data"), data);

        const auto info = EnvironmentInfo::fromEnvelope(env, nullptr);
        QVERIFY(info);
        const Measurement m = info->tsharkMeasurement();
        QCOMPARE(m.state, MeasurementState::Ok);
        QCOMPARE(m.value.toString(), QStringLiteral("4.6.4"));
    }

    void rejectsEnvelopesItCannotTrust_data()
    {
        QTest::addColumn<QString>("field");
        QTest::addColumn<QJsonValue>("value");
        QTest::addColumn<QString>("why");
        QTest::newRow("other script") << "script" << QJsonValue(QStringLiteral("network/interfaces")) << "not from";
        QTest::newRow("error status") << "status" << QJsonValue(QStringLiteral("error")) << "status";
        QTest::newRow("no data") << "data" << QJsonValue(QJsonValue::Null) << "missing";
    }

    void rejectsEnvelopesItCannotTrust()
    {
        QFETCH(QString, field);
        QFETCH(QJsonValue, value);
        QFETCH(QString, why);
        QJsonObject env = recorded();
        env.insert(field, value);
        QString error;
        QVERIFY(!EnvironmentInfo::fromEnvelope(env, &error).has_value());
        QVERIFY2(error.contains(why), qPrintable(error));
    }

    void failedCheckMarksTheRowFailedWithTheRealMessage()
    {
        ScriptResult r;
        r.outcome = ScriptResult::Outcome::WslUnavailable;
        r.message = QStringLiteral("There is no distribution with the supplied name.");
        r.finishedAt = QDateTime::currentDateTimeUtc();
        const Measurement m = tsharkMeasurementForFailure(r);
        QCOMPARE(m.state, MeasurementState::Failed);
        QVERIFY(m.error.contains(r.message));
        QCOMPARE(MeasurementText::valueText(m), m.error);
    }
};

QTEST_GUILESS_MAIN(TestEnvironment)
#include "tst_environment.moc"
