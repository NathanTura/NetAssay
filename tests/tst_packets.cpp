// Phase 10 tests: a recorded real loopback capture (own ping, HTTP request and
// DNS lookup) as TShark decoded it, the protocol tree, the table and the page.

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableView>
#include <QTreeWidget>
#include <QtTest>

#include "models/PacketModel.h"
#include "pages/PacketPage.h"
#include "widgets/PacketTimeline.h"

#include <QLineEdit>
#include "services/PacketService.h"
#include "widgets/StatePanel.h"

namespace {

QJsonObject fixture(const char *name)
{
    QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/") + QLatin1String(name));
    if (!f.open(QIODevice::ReadOnly))
        qFatal("missing fixture %s", name);
    return QJsonDocument::fromJson(f.readAll()).object();
}

PacketList packets()
{
    return *PacketList::fromEnvelope(fixture("packets_recorded.json"), nullptr);
}

ScriptResult failure(const QString &message, ScriptResult::Outcome outcome = ScriptResult::Outcome::ScriptError)
{
    ScriptResult r;
    r.outcome = outcome;
    r.message = message;
    return r;
}

} // namespace

class TestPackets : public QObject
{
    Q_OBJECT

private slots:
    void parsesTheRecordedCapture()
    {
        const PacketList list = packets();
        QCOMPARE(int(list.packets.size()), list.filePackets);
        QVERIFY(!list.truncated);
        int icmp = 0;
        QStringList names;
        bool synAck = false;
        for (const PacketSummary &p : list.packets) {
            icmp += p.protocol == QLatin1String("ICMP");
            QCOMPARE(p.protocol == QLatin1String("ICMP"), !p.sourcePort.has_value()); // ICMP has no ports
            synAck |= p.tcpFlags == QLatin1String("SYN, ACK");
            if (!p.name.isEmpty())
                names << p.name;
        }
        QCOMPARE(icmp, 4); // 2 pings, each with a reply
        QVERIFY(synAck);
        QVERIFY(names.contains(QStringLiteral("HTTP GET 127.0.0.1:18077/index.html")));
        QVERIFY(names.contains(QStringLiteral("HTTP status 200")));
        QVERIFY(names.contains(QStringLiteral("DNS query: example.com")));
        QVERIFY(names.contains(QStringLiteral("DNS answer: example.com")));
    }

    void refusesOtherEnvelopes()
    {
        QString error;
        QVERIFY(!PacketList::fromEnvelope(fixture("packet_details_recorded.json"), &error));
        QVERIFY(!error.isEmpty());
    }

    void protocolTreeFollowsTheLayers()
    {
        const QJsonObject d = fixture("packet_details_recorded.json").value(QStringLiteral("data")).toObject();
        const QList<PacketField> tree = PacketField::fromPdml(d.value(QStringLiteral("pdml")).toString());
        QStringList layers;
        for (const PacketField &f : tree)
            layers << f.text.section(QLatin1Char(','), 0, 0);
        QVERIFY(layers.at(0).startsWith(QStringLiteral("Frame")));
        QCOMPARE(layers.at(1), QStringLiteral("Ethernet II"));
        QCOMPARE(layers.at(2), QStringLiteral("Internet Protocol Version 4"));
        QCOMPARE(layers.at(3), QStringLiteral("Transmission Control Protocol"));
        QCOMPARE(layers.at(4), QStringLiteral("Hypertext Transfer Protocol"));
        QVERIFY(!tree.at(3).children.isEmpty());
        QVERIFY(PacketField::fromPdml(QStringLiteral("not xml")).isEmpty());
    }

    void tableShowsDashesForFieldsThatDoNotExist()
    {
        PacketModel m;
        m.setPackets(packets().packets);
        for (int r = 0; r < m.rowCount(); ++r) {
            if (m.packetAt(r).protocol != QLatin1String("ICMP"))
                continue;
            QCOMPARE(m.index(r, PacketModel::SourcePort).data().toString(), QStringLiteral("—"));
            QCOMPARE(m.index(r, PacketModel::Flags).data().toString(), QStringLiteral("—"));
        }
    }

    void pageListsPacketsAndDetails()
    {
        PacketPage page(nullptr);
        PacketList list = packets();
        page.showPackets(list);
        QCOMPARE(page.model()->rowCount(), list.filePackets);
        QCOMPARE(page.statusText(), QStringLiteral("%1 packets").arg(list.filePackets));

        const QJsonObject d = fixture("packet_details_recorded.json").value(QStringLiteral("data")).toObject();
        page.showDetails(d.value(QStringLiteral("frame")).toInt(),
                         PacketField::fromPdml(d.value(QStringLiteral("pdml")).toString()),
                         d.value(QStringLiteral("hex")).toString());
        QVERIFY(page.tree()->topLevelItemCount() >= 5);
        QVERIFY(page.hexView()->toPlainText().contains(QStringLiteral("GET /index.h")));

        list.packets.resize(4);
        list.displayFilter = QStringLiteral("icmp");
        page.showPackets(list);
        QCOMPARE(page.statusText(), QStringLiteral("4 of %1 packets match “icmp”").arg(list.filePackets));

        list.truncated = true;
        page.showPackets(list);
        QVERIFY(page.statusText().contains(QStringLiteral("first 4 matching")));
    }

    void packetsAppearWhileTheCaptureRuns()
    {
        PacketPage page(nullptr);
        page.resize(1000, 700);
        page.show();
        const PacketList list = packets();
        page.beginLiveList(QStringLiteral("eth0"));
        QCOMPARE(page.statePanel()->kind(), StatePanel::Kind::Loading); // not "Not tested"
        QVERIFY(page.statePanel()->isVisible());
        QVERIFY(!page.table()->isVisible());

        page.addLivePackets(list.packets.mid(0, 4));
        QCOMPARE(page.model()->rowCount(), 4);
        QVERIFY(page.table()->isVisible());
        QVERIFY(!page.statePanel()->isVisible());
        QVERIFY(!page.filterShown()); // no finished file to filter yet
        page.addLivePackets(list.packets.mid(4));
        QCOMPARE(page.model()->rowCount(), int(list.packets.size()));

        // The saved file replaces the live list and keeps the chosen packet.
        page.table()->selectRow(5);
        page.showPackets(list);
        QCOMPARE(page.model()->rowCount(), int(list.packets.size()));
        QCOMPARE(page.table()->currentIndex().row(), 5);
        QVERIFY(page.filterShown());

        // A capture that fails leaves no packets that were never saved.
        page.beginLiveList(QStringLiteral("eth0"));
        page.addLivePackets(list.packets);
        page.showCaptureFailure(failure(QStringLiteral("disk full")));
        QCOMPARE(page.model()->rowCount(), 0);
        QCOMPARE(page.statePanel()->kind(), StatePanel::Kind::Empty);
        QCOMPARE(page.problemText(), QStringLiteral("disk full"));
    }

    void aFinishedCaptureStaysAtTheNewestPacket()
    {
        PacketPage page(nullptr);
        page.resize(1000, 700);
        page.show();
        const PacketList list = packets();
        page.beginLiveList(QStringLiteral("eth0"));
        page.addLivePackets(list.packets);
        page.showPackets(list); // nothing was chosen: no jump back to the first packet
        QCOMPARE(page.table()->currentIndex().row(), int(list.packets.size()) - 1);
        page.showPackets(list); // a file opened by hand starts at its beginning
        QCOMPARE(page.table()->currentIndex().row(), 0);
        QVERIFY(!page.trafficButton()->isVisible()); // only useful during a capture
    }

    void controlsAppearWhenTheyAreNeeded()
    {
        PacketPage page(nullptr);
        page.resize(1000, 700);
        page.show();
        QVERIFY(!page.filterShown()); // no file: nothing to filter
        QVERIFY(!page.captureFilter()->isVisible());
        page.optionsButton()->click();
        QVERIFY(page.captureFilter()->isVisible());
        const PacketList list = packets();
        page.showPackets(list);
        QVERIFY(page.filterShown());
        int sum = 0;
        for (const int n : page.timeline()->bars())
            sum += n;
        QCOMPARE(sum, int(list.packets.size())); // every packet is in exactly one bar
        QTest::mouseClick(page.timeline(), Qt::LeftButton, {}, QPoint(page.timeline()->width() - 2, 20));
        QVERIFY(page.table()->currentIndex().row() > 0);
        page.timeline()->setPackets({list.packets.first()});
        QVERIFY(page.timeline()->isHidden());
    }

    void wrongFilterKeepsTheListAndShowsTsharksMessage()
    {
        PacketPage page(nullptr);
        page.showPackets(packets());
        const int before = page.model()->rowCount();
        page.showLoadFailure(failure(QStringLiteral("Unexpected end of filter expression.")));
        QCOMPARE(page.problemText(), QStringLiteral("Unexpected end of filter expression."));
        QCOMPARE(page.model()->rowCount(), before);
    }

    void noPermissionDisablesCaptureButExplainsWhy()
    {
        PacketPage page(nullptr);
        QVERIFY(!page.captureButton()->isEnabled());
        page.showInterfacesFailure(failure(QStringLiteral("your user may not run dumpcap")));
        QVERIFY(!page.captureButton()->isEnabled());
        QCOMPARE(page.problemText(), QStringLiteral("your user may not run dumpcap"));
        page.showInterfaces({{QStringLiteral("lo"), QStringLiteral("loopback")}});
        QVERIFY(page.captureButton()->isEnabled());
    }

    void unreachableFilesAreRefusedBeforeWsl()
    {
        WslRunner runner(BackendConfig::defaults());
        QSignalSpy started(&runner, &WslRunner::started);
        PacketService service(&runner);
        QSignalSpy failed(&service, &PacketService::loadFailed);
        service.openFile(QStringLiteral("\\\\server\\share\\x.pcapng"));
        QCOMPARE(failed.count(), 1);
        QCOMPARE(started.count(), 0);
    }
};

QTEST_MAIN(TestPackets)
#include "tst_packets.moc"
