// Phase 8 tests: parsing recorded real ss output, the socket table and its
// filters, the Connections page states, and Dashboard row 09.

#include <QComboBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QtTest>

#include "models/MeasurementRecordModel.h"
#include "models/SocketModel.h"
#include "pages/ConnectionsPage.h"
#include "pages/DashboardPage.h"
#include "services/ConnectionsService.h"
#include "widgets/StatePanel.h"
#include "widgets/StatusStamp.h"

namespace {

QJsonObject recorded()
{
    QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/sockets_recorded.json"));
    if (!f.open(QIODevice::ReadOnly))
        qFatal("missing sockets fixture");
    return QJsonDocument::fromJson(f.readAll()).object();
}

SocketSnapshot snapshot()
{
    QString error;
    const auto s = SocketSnapshot::fromEnvelope(recorded(), &error);
    if (!s)
        qFatal("fixture does not parse: %s", qPrintable(error));
    return *s;
}

ScriptResult result(ScriptResult::Outcome outcome, const QString &message = {})
{
    ScriptResult r;
    r.outcome = outcome;
    r.message = message;
    r.elapsedMs = 120;
    r.finishedAt = QDateTime::currentDateTimeUtc();
    return r;
}

int rowOfPort(const SocketModel &m, int port)
{
    for (int r = 0; r < m.rowCount(); ++r) {
        if (m.entryAt(r).localPort == port)
            return r;
    }
    return -1;
}

} // namespace

class TestConnections : public QObject
{
    Q_OBJECT

private slots:
    void parsesTheRecordedOutput()
    {
        const SocketSnapshot s = snapshot();
        QCOMPARE(int(s.sockets.size()), s.total);
        QCOMPARE(s.listeningTcp + s.listeningUdp + s.established + s.otherStates, s.total);
        QVERIFY(s.listeningTcpPorts.contains(18080)); // the listener opened while recording
        QVERIFY(!s.runningAsRoot);
        QVERIFY(s.collectedAt.isValid());
        QCOMPARE(s.sources, QStringList{QStringLiteral("ss -H -tunap")});
    }

    void ownProcessIsShownOthersAreHiddenNotGuessed()
    {
        SocketModel m;
        m.setSnapshot(snapshot());
        const int own = rowOfPort(m, 18080);
        QVERIFY(own >= 0);
        QCOMPARE(m.index(own, SocketModel::Process).data().toString(), QStringLiteral("python3"));
        QVERIFY(m.index(own, SocketModel::Pid).data().toString().toInt() > 0);
        QCOMPARE(m.index(own, SocketModel::State).data().toString(), QStringLiteral("LISTEN"));

        const int dns = rowOfPort(m, 53); // systemd-resolved, another user
        QVERIFY(dns >= 0);
        QCOMPARE(m.index(dns, SocketModel::Process).data().toString(), QStringLiteral("Hidden (needs root)"));
        QVERIFY(m.index(dns, SocketModel::Process).data(Qt::ToolTipRole).toString().contains(QStringLiteral("root")));
    }

    void timeWaitHasNoProcessInsteadOfAHiddenOne()
    {
        SocketSnapshot s = snapshot();
        SocketEntry e; // synthetic row: whether TIME-WAIT occurs depends on the moment of recording
        e.protocol = QStringLiteral("tcp");
        e.state = QStringLiteral("TIME-WAIT");
        e.localPort = 40000;
        e.hasOwner = false;
        s.sockets = {e};
        SocketModel m;
        m.setSnapshot(s);
        QCOMPARE(m.index(0, SocketModel::Process).data().toString(), QStringLiteral("None (closed)"));
        QVERIFY(!m.index(0, SocketModel::Process).data(Qt::ToolTipRole).toString().contains(QStringLiteral("root")));
    }

    void zoneAndWildcardPeerAreReadable()
    {
        SocketModel m;
        m.setSnapshot(snapshot());
        bool zone = false;
        for (int r = 0; r < m.rowCount(); ++r) {
            zone |= m.index(r, SocketModel::LocalAddress).data().toString() == QLatin1String("127.0.0.53%lo");
            if (m.entryAt(r).listening)
                QCOMPARE(m.index(r, SocketModel::PeerPort).data().toString(), QStringLiteral("—"));
        }
        QVERIFY(zone);
    }

    void refusesOtherEnvelopes()
    {
        QJsonObject e = recorded();
        e.insert(QStringLiteral("script"), QStringLiteral("diagnostics/ping"));
        QString error;
        QVERIFY(!SocketSnapshot::fromEnvelope(e, &error));
        QVERIFY(error.contains(QStringLiteral("not from")));
    }

    void portsSortAsNumbers()
    {
        SocketModel m;
        m.setSnapshot(snapshot());
        SocketFilterModel f;
        f.setSourceModel(&m);
        f.setSortRole(SocketModel::SortRole);
        f.sort(SocketModel::LocalPort, Qt::AscendingOrder);
        int previous = -1;
        for (int r = 0; r < f.rowCount(); ++r) {
            const int port = f.index(r, SocketModel::LocalPort).data(SocketModel::SortRole).toInt();
            QVERIFY(port >= previous);
            previous = port;
        }
    }

    void filtersByKindAndText()
    {
        const SocketSnapshot s = snapshot();
        ConnectionsPage page(nullptr);
        page.applySnapshot(s, result(ScriptResult::Outcome::Ok));
        QCOMPARE(page.filter()->rowCount(), s.total);

        auto choose = [&](SocketFilterModel::Kind k) {
            page.kindBox()->setCurrentIndex(page.kindBox()->findData(int(k)));
        };
        choose(SocketFilterModel::Kind::Listening);
        QCOMPARE(page.filter()->rowCount(), s.listeningTcp + s.listeningUdp);
        choose(SocketFilterModel::Kind::Established);
        QCOMPARE(page.filter()->rowCount(), s.established);
        choose(SocketFilterModel::Kind::Other);
        QCOMPARE(page.filter()->rowCount(), s.otherStates);

        choose(SocketFilterModel::Kind::All);
        page.searchBox()->setText(QStringLiteral("PYTHON3")); // case-insensitive
        QCOMPARE(page.filter()->rowCount(), 1);
        page.searchBox()->setText(QStringLiteral("no such thing"));
        QCOMPARE(page.filter()->rowCount(), 0);
        page.searchBox()->clear();
        QCOMPARE(page.filter()->rowCount(), s.total);
    }

    void pageExplainsHiddenProcesses()
    {
        ConnectionsPage page(nullptr);
        const SocketSnapshot s = snapshot();
        page.applySnapshot(s, result(ScriptResult::Outcome::Ok));
        QVERIFY(s.withoutProcess > 0);
        QVERIFY(page.permissionNote().contains(QStringLiteral("%1 of %2 sockets").arg(s.withoutProcess).arg(s.total)));
        QVERIFY(page.permissionNote().contains(QStringLiteral("not of Windows programs")));
    }

    void failureStates()
    {
        ConnectionsPage fresh(nullptr);
        fresh.applyFailure(result(ScriptResult::Outcome::ScriptError, QStringLiteral("ss -H -tunap failed: boom")));
        QCOMPARE(fresh.statePanel()->kind(), StatePanel::Kind::Error);
        QCOMPARE(fresh.statePanel()->detail(), QStringLiteral("ss -H -tunap failed: boom"));

        ConnectionsPage loaded(nullptr);
        loaded.applySnapshot(snapshot(), result(ScriptResult::Outcome::Ok));
        loaded.applyFailure(result(ScriptResult::Outcome::Timeout, QStringLiteral("stopped by timeout")));
        QCOMPARE(loaded.stamp()->state(), MeasurementState::Stale);
        QVERIFY(loaded.model()->rowCount() > 0); // old list kept, marked STALE
        QVERIFY(loaded.statusText().contains(QStringLiteral("stopped by timeout")));
    }

    void dashboardRowNine()
    {
        DashboardPage dash;
        const SocketSnapshot s = snapshot();
        dash.applySockets(s);
        const MeasurementRecordModel *m = dash.model();
        QCOMPARE(m->measurement(DashboardPage::kListeningRow).state, MeasurementState::Ok);
        QCOMPARE(m->measurement(DashboardPage::kListeningRow).value.toString(), QString::number(s.listeningTcp));
        QCOMPARE(m->measurement(DashboardPage::kListeningRow).source, m->spec(DashboardPage::kListeningRow).command);

        dash.applySocketsFailure(result(ScriptResult::Outcome::Timeout, QStringLiteral("no answer")));
        QCOMPARE(m->measurement(DashboardPage::kListeningRow).state, MeasurementState::Stale);

        DashboardPage never;
        never.applySocketsFailure(result(ScriptResult::Outcome::Timeout, QStringLiteral("no answer")));
        QCOMPARE(never.model()->measurement(DashboardPage::kListeningRow).state, MeasurementState::Failed);
    }
};

QTEST_MAIN(TestConnections)
#include "tst_connections.moc"
