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
#include "ui/Motion.h"
#include "widgets/PacketTimeline.h"
#include "widgets/TrafficMap.h"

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

// Documentation addresses: 192.0.2.10 talks to a name server and some others.
PacketSummary packet(double time, const char *from, const char *to, const char *protocol, int length, const QString &name = {}, const QString &info = {})
{
    PacketSummary p;
    p.timeEpoch = 1797303259.0 + time;
    p.source = QLatin1String(from);
    p.destination = QLatin1String(to);
    p.protocol = QLatin1String(protocol);
    p.length = length;
    p.name = name;
    p.info = info;
    return p;
}

QList<PacketSummary> conversation()
{
    const char *me = "192.0.2.10", *dns = "198.51.100.53", *web = "203.0.113.7";
    QList<PacketSummary> list{
        packet(0.0, me, dns, "DNS", 80, QStringLiteral("DNS query: example.com"), QStringLiteral("Standard query 0x1 A example.com")),
        packet(0.1, dns, me, "DNS", 120, QStringLiteral("DNS answer: example.com"),
               QStringLiteral("Standard query response 0x1 A example.com CNAME x.example.net A 203.0.113.7 NS ns.example.net A 203.0.113.99")),
        packet(0.2, me, web, "TCP", 74),
        packet(0.3, web, me, "TCP", 74),
        packet(0.4, me, web, "TLSv1.3", 583),
        packet(0.5, web, me, "TLSv1.3", 1514),
        packet(8.0, me, "203.0.113.99", "ICMP", 98),
        packet(8.5, "203.0.113.99", me, "ICMP", 98),
    };
    for (int i = 0; i < list.size(); ++i)
        list[i].number = i + 1;
    return list;
}

PacketList listOf(const QList<PacketSummary> &packets)
{
    PacketList list;
    list.packets = packets;
    list.filePackets = int(packets.size());
    return list;
}

TrafficMap::Node nodeOf(const TrafficMap &map, const char *address)
{
    for (const TrafficMap::Node &n : map.nodes()) {
        if (n.addresses.contains(QLatin1String(address)))
            return n;
    }
    return {};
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

    void init() { Motion::overrideForTests(std::nullopt); } // offscreen: no movement

    void mapCountsWhatIsInTheList()
    {
        TrafficMap map;
        map.setPackets(conversation());
        QCOMPARE(map.total().packets, 8);
        QCOMPARE(map.total().bytes, 80 + 120 + 74 + 74 + 583 + 1514 + 98 + 98);
        QCOMPARE(map.nodes().size(), 4);
        const TrafficMap::Node centre = map.nodes().first();
        QVERIFY(centre.centre);
        QCOMPARE(centre.addresses, QStringList{QStringLiteral("192.0.2.10")}); // it takes part in most packets
        QCOMPARE(centre.tally.packets, 8);
        QCOMPARE(centre.tally.bytes, map.total().bytes);
        const TrafficMap::Node web = nodeOf(map, "203.0.113.7");
        QVERIFY(!web.centre);
        QCOMPARE(web.tally.packets, 4);
        QCOMPARE(web.tally.bytes, 74 + 74 + 583 + 1514);
        QCOMPARE(web.tally.groupPackets[TrafficMap::Tcp], 2);
        QCOMPARE(web.tally.groupPackets[TrafficMap::Web], 2);
        QVERIFY(web.radius < centre.radius);
        QCOMPARE(TrafficMap::groupOf(QStringLiteral("QUIC")), TrafficMap::Web);
        QCOMPARE(TrafficMap::groupOf(QStringLiteral("ICMPv6")), TrafficMap::Icmp);
        QCOMPARE(TrafficMap::groupOf(QStringLiteral("ARP")), TrafficMap::Other);

        // The recorded capture: an address that talks to itself counts each packet once.
        const PacketList real = packets();
        map.setPackets(real.packets);
        QCOMPARE(map.total().packets, int(real.packets.size()));
        for (const TrafficMap::Node &n : map.nodes()) {
            int wanted = 0;
            for (const PacketSummary &p : real.packets)
                wanted += n.addresses.contains(p.source) || n.addresses.contains(p.destination);
            QCOMPARE(n.tally.packets, wanted);
        }
    }

    void mapShowsOnlyThePacketsUpToTheMoment()
    {
        const PacketList real = packets();
        for (const QList<PacketSummary> &list : {conversation(), real.packets}) {
            for (const TrafficMap::Speed speed : {TrafficMap::Fit, TrafficMap::Real, TrafficMap::Four, TrafficMap::Sixteen}) {
                TrafficMap map;
                map.setPackets(list);
                map.setSpeed(speed);
                QCOMPARE(map.total().packets, int(list.size())); // it starts with the final state
                const double start = list.first().timeEpoch;
                // Backwards and between two packets too.
                for (int i = int(list.size()) - 1; i >= 0; --i) {
                    const double next = i + 1 < list.size() ? list.at(i + 1).timeEpoch : list.at(i).timeEpoch;
                    for (const double moment : {list.at(i).timeEpoch - start, (list.at(i).timeEpoch + next) / 2 - start}) {
                        map.setMoment(moment);
                        int wanted = 0;
                        for (const PacketSummary &p : list)
                            wanted += p.timeEpoch <= start + moment;
                        QCOMPARE(map.total().packets, wanted);
                        QVERIFY(std::abs(map.moment() - moment) < 1e-4);
                    }
                }
            }
        }
        TrafficMap map;
        map.setPackets(conversation());
        map.setMoment(0.15);
        QCOMPARE(map.nodes().size(), 2); // the others have not been seen yet
        QCOMPARE(nodeOf(map, "203.0.113.7").tally.packets, 0);
    }

    void mapOnlyShowsNamesThatThePacketsGive()
    {
        TrafficMap map;
        map.setPackets(conversation());
        QCOMPARE(nodeOf(map, "203.0.113.7").name, QStringLiteral("example.com")); // from the DNS answer
        QCOMPARE(nodeOf(map, "203.0.113.99").name, QString()); // a name server in the same answer
        QCOMPARE(nodeOf(map, "198.51.100.53").name, QString()); // who answers is not who was asked about
        QCOMPARE(nodeOf(map, "192.0.2.10").name, QString());
        map.setMoment(0.05); // the answer is not there yet
        for (const TrafficMap::Node &n : map.nodes())
            QCOMPARE(n.name, QString());

        QList<PacketSummary> list = conversation();
        list << packet(9, "192.0.2.10", "203.0.113.7", "TLSv1.3", 583, QStringLiteral("TLS to www.example.com"));
        map.setPackets(list);
        QCOMPARE(nodeOf(map, "203.0.113.7").name, QStringLiteral("www.example.com")); // what was really asked of it
        list << packet(10, "192.0.2.10", "203.0.113.7", "HTTP", 200, QStringLiteral("HTTP GET other.example.org:8080/a/b"));
        map.setPackets(list);
        QCOMPARE(nodeOf(map, "203.0.113.7").name, QString()); // two names: not certain which
        map.setPackets({packet(0, "192.0.2.10", "203.0.113.8", "HTTP", 200, QStringLiteral("HTTP GET other.example.org:8080/a/b")),
                        packet(1, "203.0.113.8", "192.0.2.10", "HTTP", 200, QStringLiteral("HTTP status 200")),
                        packet(2, "192.0.2.10", "203.0.113.9", "HTTP", 200, QStringLiteral("HTTP GET 203.0.113.9/"))});
        QCOMPARE(nodeOf(map, "203.0.113.8").name, QStringLiteral("other.example.org"));
        QCOMPARE(nodeOf(map, "192.0.2.10").name, QString());
        QCOMPARE(nodeOf(map, "203.0.113.9").name, QString()); // an address is no name

        map.setPackets(packets().packets);
        for (const TrafficMap::Node &n : map.nodes())
            QCOMPARE(n.name, QString()); // the recording holds no such link
    }

    void mapPutsTheRestInOneNode()
    {
        QList<PacketSummary> list;
        for (int i = 0; i < 40; ++i) {
            const QByteArray address = "203.0.113." + QByteArray::number(i + 1);
            for (int k = 0; k <= i % 7; ++k)
                list << packet(double(list.size()) * 0.01, "192.0.2.10", address.constData(), "UDP", 100 + i);
        }
        list << packet(5, "203.0.113.1", "203.0.113.8", "UDP", 60); // both are among the others: one packet
        TrafficMap map;
        map.resize(1100, 600);
        map.show();
        map.setPackets(list);
        const QList<TrafficMap::Node> nodes = map.nodes();
        QCOMPARE(nodes.size(), TrafficMap::kMostNodes);
        const TrafficMap::Node others = nodes.last();
        QVERIFY(others.others);
        QCOMPARE(others.addresses.size(), 41 - (TrafficMap::kMostNodes - 1));
        QVERIFY(others.addresses.contains(QStringLiteral("203.0.113.1")) && others.addresses.contains(QStringLiteral("203.0.113.8")));
        QSet<QString> all;
        int wanted = 0;
        qint64 bytes = 0;
        for (const PacketSummary &p : list) {
            if (others.addresses.contains(p.source) || others.addresses.contains(p.destination)) {
                ++wanted;
                bytes += p.length;
            }
        }
        for (const TrafficMap::Node &n : nodes) {
            for (const QString &a : n.addresses)
                all << a;
            if (!n.others && !n.centre)
                QVERIFY(n.tally.packets >= 2); // the quiet ones are the others
        }
        QCOMPARE(all.size(), 41);
        QCOMPARE(others.tally.packets, wanted);
        QCOMPARE(others.tally.bytes, bytes);
    }

    void fitShortensLongPausesAndSaysSo()
    {
        QList<PacketSummary> list;
        for (int i = 0; i < 200; ++i)
            list << packet(i * 0.5 + (i >= 100 ? 600 : 0), "192.0.2.10", "203.0.113.7", "UDP", 100);
        TrafficMap map;
        map.setPackets(list);
        QVERIFY(qAbs(map.playTime() - 12) < 0.1);
        QVERIFY2(map.speedNote().contains(QStringLiteral("faster, pauses over")), qPrintable(map.speedNote()));
        map.setSpeed(TrafficMap::Four);
        QVERIFY(qAbs(map.playTime() - map.duration() / 4) < 0.001);
        QVERIFY(map.speedNote().isEmpty());
    }

    void withoutMotionNothingFlies()
    {
        TrafficMap map;
        map.resize(900, 500);
        map.show();
        map.setPackets(conversation());
        map.play();
        QVERIFY(!map.isPlaying());
        QVERIFY(!map.playButton()->isEnabled());
        map.setMoment(0.25);
        QCOMPARE(map.total().packets, 3); // the time line still works
        QCOMPARE(map.flying(), 0);
        map.beginLive();
        map.addPackets(conversation());
        QCOMPARE(map.total().packets, 8);
        QCOMPARE(map.flying(), 0);
        QVERIFY(!map.isMoving());
    }

    void replayFliesAndStopsAtTheEnd()
    {
        Motion::overrideForTests(true);
        TrafficMap map;
        map.resize(900, 500);
        map.show();
        map.setPackets(conversation());
        QVERIFY(!map.isMoving()); // a finished capture stands still
        QCOMPARE(map.flying(), 0);
        map.play();
        QVERIFY(map.isPlaying() && map.isMoving());
        QCOMPARE(map.total().packets, 1);
        QTRY_VERIFY(map.flying() > 0);
        map.hide(); // another page
        QVERIFY(!map.isMoving());
        const double there = map.moment();
        QTest::qWait(80);
        QCOMPARE(map.moment(), there);
        map.show();
        QVERIFY(map.isMoving());
        map.setWindowState(Qt::WindowMinimized);
        QTRY_VERIFY(!map.isMoving());
        map.setWindowState(Qt::WindowNoState);
        QTRY_VERIFY(map.isMoving());
        map.pause();
        QVERIFY(!map.isMoving());
        map.setMoment(8.4);
        map.play();
        QTRY_VERIFY(!map.isPlaying());
        QVERIFY(!map.isMoving());
        QCOMPARE(map.total().packets, 8);
        QCOMPARE(map.flying(), 0);
    }

    void manyPacketsFlyTogether()
    {
        Motion::overrideForTests(true);
        QList<PacketSummary> list;
        for (int i = 0; i < 2000; ++i) {
            const QByteArray address = "203.0.113." + QByteArray::number(i % 60);
            list << packet(i * 0.0005, "192.0.2.10", address.constData(), i % 2 ? "UDP" : "TCP", 1000);
        }
        TrafficMap map;
        map.resize(1100, 600);
        map.show();
        map.setPackets(list);
        map.setSpeed(TrafficMap::Real);
        for (double moment = 0; moment < 1; moment += 0.05) {
            map.setMoment(moment);
            QVERIFY(map.flyingDots() <= TrafficMap::kMostDots);
        }
        QVERIFY(map.flying() > 1000); // none is left out
    }

    void mapIsOfferedWithPacketsAndLeadsToTheList()
    {
        Motion::overrideForTests(true);
        PacketPage page(nullptr);
        page.resize(1000, 700);
        page.show();
        QVERIFY(!page.mapOffered());
        page.beginLiveList(QStringLiteral("eth0"));
        QVERIFY(!page.mapOffered());
        page.addLivePackets(conversation().mid(0, 3));
        QVERIFY(page.mapOffered());
        QVERIFY(page.table()->isVisible() && !page.map()->isVisible()); // the list comes first
        QVERIFY(!page.map()->isMoving()); // and costs nothing more

        page.mapButton()->click();
        QVERIFY(page.map()->isVisible() && page.map()->isLive());
        QVERIFY(!page.table()->isVisible() && !page.timeline()->isVisible());
        page.addLivePackets(conversation().mid(3));
        QVERIFY(page.map()->isMoving());
        QTRY_VERIFY(page.map()->flying() > 0);
        QTRY_COMPARE(page.map()->total().packets, 8);
        QTRY_VERIFY(!page.map()->isMoving()); // nothing new: it rests

        // While capturing there is no file to filter: the click goes to the newest packet.
        QTest::mouseClick(page.map()->stage(), Qt::LeftButton, {}, nodeOf(*page.map(), "203.0.113.7").position.toPoint());
        QVERIFY(page.table()->isVisible() && !page.map()->isVisible() && page.timeline()->isVisible());
        QCOMPARE(page.table()->currentIndex().row(), 5);
        QVERIFY(page.displayFilter()->text().isEmpty());

        page.mapButton()->click();
        page.showPackets(listOf(conversation()));
        QVERIFY(page.map()->isVisible() && !page.map()->isLive()); // the view stays as it was chosen
        QCOMPARE(page.map()->total().packets, 8);
        QTest::qWait(500); // the circles have arrived
        QTest::mouseClick(page.map()->stage(), Qt::LeftButton, {}, nodeOf(*page.map(), "203.0.113.7").position.toPoint());
        QVERIFY(page.table()->isVisible());
        QCOMPARE(page.displayFilter()->text(), QStringLiteral("ip.addr == 203.0.113.7"));

        page.mapButton()->click();
        page.showPackets(listOf({packet(0, "2001:db8::1", "2001:db8::2", "UDP", 90), packet(1, "00:15:5d:01:02:03", "Broadcast", "ARP", 42)}));
        QTest::qWait(500);
        emit page.map()->addressChosen(QStringLiteral("2001:db8::2"));
        QCOMPARE(page.displayFilter()->text(), QStringLiteral("ipv6.addr == 2001:db8::2"));
        emit page.map()->addressChosen(QStringLiteral("00:15:5d:01:02:03")); // no IP address: its packet is selected
        QCOMPARE(page.displayFilter()->text(), QStringLiteral("ipv6.addr == 2001:db8::2"));
        QCOMPARE(page.table()->currentIndex().row(), 1);

        page.mapButton()->click();
        page.beginLiveList(QStringLiteral("eth0"));
        QVERIFY(!page.mapOffered() && !page.map()->isVisible());
        page.showPackets(listOf({})); // an empty file
        QVERIFY(!page.mapOffered() && page.table()->isVisible());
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
