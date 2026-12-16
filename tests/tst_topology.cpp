// Phase 11 tests: the simulation engine. Pure C++; no network and no WSL.

#include <QJsonArray>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QSet>
#include <QtTest>

#include "topology/Challenge.h"
#include "topology/Simulations.h"
#include "topology/Simulator.h"

using namespace Topo;

namespace {

Network example(int i) { return examples().at(i).network; }
int idOf(const Network &n, const char *name) { return n.deviceByName(QString::fromLatin1(name))->id; }
Ip ip(const char *text) { return *parseIp(QString::fromLatin1(text)); }

bool hasProblem(const Network &n, const char *part, Problem::Severity severity)
{
    for (const Problem &p : Simulator::check(n)) {
        if (p.severity == severity && p.text.contains(QLatin1String(part)))
            return true;
    }
    return false;
}

PingResult ping(const Network &n, const char *from, const char *to)
{
    Simulator s;
    return s.ping(n, idOf(n, from), QString::fromLatin1(to));
}

// Every hop must use a working cable, and continue where the one before ended.
bool pathsAreConnected(const Network &n, const PingResult &r)
{
    for (const Step &s : r.steps) {
        for (int i = 0; i < s.hops.size(); ++i) {
            const Hop &h = s.hops.at(i);
            const Link *l = n.link(h.link);
            if (!l || !l->up || !l->touches(h.from) || l->other(h.from) != h.to)
                return false;
            if (i > 0 && s.kind != Step::Kind::Broadcast && s.hops.at(i - 1).to != h.from)
                return false;
        }
    }
    return true;
}

} // namespace

class TestTopology : public QObject
{
    Q_OBJECT

private slots:
    void addressesAndMasks()
    {
        QCOMPARE(ipText(ip("192.168.1.10")), QStringLiteral("192.168.1.10"));
        for (const char *bad : {"", "1.2.3", "1.2.3.256", "1.2.3.4.5", "01.2.3.4", "a.b.c.d", "1..2.3", "+1.2.3.4"})
            QVERIFY2(!parseIp(QString::fromLatin1(bad)), bad);
        QCOMPARE(*parseMask(QStringLiteral("255.255.255.0")), 24);
        QCOMPARE(*parseMask(QStringLiteral("/30")), 30);
        QCOMPARE(*parseMask(QStringLiteral("8")), 8);
        for (const char *bad : {"", "33", "255.0.255.0", "/", "-1", "abc"})
            QVERIFY2(!parseMask(QString::fromLatin1(bad)), bad);
        QCOMPARE(maskText(20), QStringLiteral("255.255.240.0"));
        QCOMPARE(networkText(ip("172.18.151.254"), 20), QStringLiteral("172.18.144.0/20"));
    }

    void networkAndBroadcastAddressesAreNotUsable()
    {
        const auto problem = [](const char *a, int prefix) { return Interface{{}, {}, ip(a), prefix}.problem(); };
        QVERIFY(problem("192.168.1.10", 24).isEmpty());
        QVERIFY(problem("192.168.1.0", 24).contains(QStringLiteral("network")));
        QVERIFY(problem("192.168.1.255", 24).contains(QStringLiteral("broadcast")));
        QVERIFY(problem("192.168.1.127", 25).contains(QStringLiteral("broadcast")));
        QVERIFY(problem("192.168.1.0", 31).isEmpty()); // point-to-point link, RFC 3021
        QVERIFY(!problem("127.0.0.1", 8).isEmpty());
        QVERIFY(!problem("224.0.0.5", 24).isEmpty());
    }

    void routesAreParsedAndChecked()
    {
        QString error;
        const auto r = parseRoutes(QStringLiteral("10.0.2.0/24 via 10.0.1.2\n\ndefault via 10.0.1.1\n"), &error);
        QVERIFY(r);
        QCOMPARE(r->size(), 2);
        QCOMPARE(routesText(*r), QStringLiteral("10.0.2.0/24 via 10.0.1.2\ndefault via 10.0.1.1"));
        QVERIFY(!parseRoutes(QStringLiteral("default via 10.0.1.1\n10.0.2.5/24 via 10.0.1.2"), &error));
        QVERIFY(error.contains(QStringLiteral("line 2")) && error.contains(QStringLiteral("10.0.2.0/24")));
        QVERIFY(!parseRoutes(QStringLiteral("10.0.2.0/24 10.0.1.2"), &error));
        QVERIFY(!parseRoutes(QStringLiteral("10.0.2.0 via 10.0.1.2"), &error));
    }

    void hostsHaveOnePort()
    {
        Network n;
        const int a = n.addDevice(DeviceType::Pc, {});
        const int b = n.addDevice(DeviceType::Pc, {});
        const int c = n.addDevice(DeviceType::Laptop, {});
        QVERIFY(n.connectDevices(a, b).isEmpty());
        QVERIFY(n.connectDevices(a, c).contains(QStringLiteral("already in use")));
        QVERIFY(!n.connectDevices(c, c).isEmpty());
        n.removeDevice(b);
        QCOMPARE(n.links().size(), 0);
        QVERIFY(n.connectDevices(a, c).isEmpty());
    }

    void namesAreUniqueAndSimple()
    {
        Network n = example(0);
        const int pc1 = idOf(n, "PC1");
        QVERIFY(!n.rename(pc1, QStringLiteral("pc2")).isEmpty());
        QVERIFY(!n.rename(pc1, QStringLiteral("a b")).isEmpty());
        QVERIFY(!n.rename(pc1, QString()).isEmpty());
        QVERIFY(!n.rename(pc1, QStringLiteral("123")).isEmpty());
        QVERIFY(n.rename(pc1, QStringLiteral("Reception")).isEmpty());
        QCOMPARE(n.device(pc1)->name, QStringLiteral("Reception"));
    }

    void pingInsideOneNetworkUsesNoRouter()
    {
        const Network n = example(0);
        const PingResult r = ping(n, "PC1", "192.168.1.11");
        QVERIFY2(r.ok, qPrintable(r.summary));
        QVERIFY(r.summary.contains(QStringLiteral("without a router")));
        QVERIFY(pathsAreConnected(n, r));
    }

    void pingThroughARouterAndBack()
    {
        const Network n = example(0);
        const PingResult r = ping(n, "PC1", "192.168.2.10");
        QVERIFY2(r.ok, qPrintable(r.summary));
        QVERIFY(r.summary.contains(QStringLiteral("through R1")));
        QVERIFY(pathsAreConnected(n, r));
        QCOMPARE(r.steps.last().device, idOf(n, "PC1")); // the reply came home
        QVERIFY(r.steps.last().returning);
    }

    void switchesLearnAndArpIsRemembered()
    {
        const Network n = example(0);
        Simulator s;
        const int pc1 = idOf(n, "PC1");
        const int sw1 = idOf(n, "SW1");
        QVERIFY(s.macTable(sw1).isEmpty());
        const PingResult first = s.ping(n, pc1, QStringLiteral("192.168.1.11"));
        QCOMPARE(s.macTable(sw1).size(), 2);
        QCOMPARE(s.macTable(sw1).value(n.device(pc1)->ports.first().mac), 0); // PC1 is on the first port
        QVERIFY(s.arpTable(pc1).contains(ip("192.168.1.11")));
        const PingResult second = s.ping(n, pc1, QStringLiteral("192.168.1.11"));
        QVERIFY(second.ok && second.steps.size() < first.steps.size()); // no ARP the second time
        s.reset();
        QVERIFY(s.macTable(sw1).isEmpty());
    }

    void staticRoutesAreNeededBothWays()
    {
        Network n = example(1);
        QVERIFY(ping(n, "PC1", "10.0.2.10").ok);

        n.device(idOf(n, "R2"))->routes.clear(); // the way back is gone
        PingResult r = ping(n, "PC1", "10.0.2.10");
        QVERIFY(!r.ok);
        QVERIFY(r.summary.contains(QStringLiteral("Request timed out")) && r.summary.contains(QStringLiteral("R2 has no route")));

        n.device(idOf(n, "R1"))->routes.clear(); // now the way there as well
        r = ping(n, "PC1", "10.0.2.10");
        QVERIFY(!r.ok);
        QVERIFY(r.summary.contains(QStringLiteral("R1 has no route")));
    }

    void mostSpecificRouteWins()
    {
        Network n = example(1);
        // A wrong default route must not matter while the /24 route exists.
        n.device(idOf(n, "R1"))->routes.prepend(Route{0, 0, ip("10.0.1.99")});
        QVERIFY(ping(n, "PC1", "10.0.2.10").ok);
    }

    void routingLoopIsFound()
    {
        Network n = example(1);
        n.device(idOf(n, "R1"))->routes = *parseRoutes(QStringLiteral("default via 10.0.12.2"), nullptr);
        n.device(idOf(n, "R2"))->routes = *parseRoutes(QStringLiteral("default via 10.0.12.1"), nullptr);
        const PingResult r = ping(n, "PC1", "8.8.8.8");
        QVERIFY(!r.ok);
        QVERIFY(r.summary.contains(QStringLiteral("routing loop")));
    }

    void commonMistakesGiveTheRightReason()
    {
        const auto reason = [](const std::function<void(Network &)> &breakIt, const char *to = "192.168.2.10") {
            Network n = example(0);
            breakIt(n);
            const PingResult r = ping(n, "PC1", to);
            return r.ok ? QStringLiteral("it worked") : r.summary;
        };
        const auto host = [](Network &n, const char *name) { return n.device(idOf(n, name)); };
        QVERIFY(reason([&](Network &n) { host(n, "PC1")->ports[0].ip.reset(); }).contains(QStringLiteral("no IP address")));
        QVERIFY(reason([&](Network &n) { host(n, "PC1")->gateway.reset(); }).contains(QStringLiteral("no default gateway")));
        QVERIFY(reason([&](Network &n) { host(n, "PC1")->gateway = ip("192.168.2.1"); }).contains(QStringLiteral("outside its own network")));
        QVERIFY(reason([&](Network &n) { host(n, "PC1")->gateway = ip("192.168.1.11"); }).contains(QStringLiteral("does not forward")));
        QVERIFY(reason([&](Network &n) { n.setLinkUp(n.linkAt(idOf(n, "PC1"), 0)->id, false); }).contains(QStringLiteral("no working cable")));
        QVERIFY(reason([&](Network &n) { n.setLinkUp(n.linkAt(idOf(n, "PC2"), 0)->id, false); }).contains(QStringLiteral("Nobody answers")));
        QVERIFY(reason([](Network &) {}, "192.168.1.200").contains(QStringLiteral("No device in this workspace")));
        QVERIFY(reason([](Network &) {}, "192.168.1.255").contains(QStringLiteral("broadcast")));
        // PC2 believes PC1 is in its own network, because its mask is too short.
        QVERIFY(reason([&](Network &n) { host(n, "PC2")->ports[0].prefix = 16; }).contains(QStringLiteral("reply could not get back")));
    }

    void theFaultExampleHasExactlyThatFault()
    {
        const Network n = example(2);
        const PingResult r = ping(n, "PC1", "192.168.2.10");
        QVERIFY(!r.ok);
        QVERIFY(r.summary.contains(QStringLiteral("reply could not get back")));
        int errors = 0;
        for (const Problem &p : Simulator::check(n))
            errors += p.severity == Problem::Severity::Error;
        QCOMPARE(errors, 1);
        QVERIFY(hasProblem(n, "PC2: no router", Problem::Severity::Error));
    }

    void namesAreLookedUpWithDns()
    {
        Network n = example(0);
        QVERIFY(ping(n, "PC1", "pc2").ok);
        QVERIFY(ping(n, "PC1", "nothere").summary.contains(QStringLiteral("does not exist")));
        n.device(idOf(n, "Server1"))->dnsServer = false;
        QVERIFY(ping(n, "PC1", "PC2").summary.contains(QStringLiteral("does not run a DNS service")));
        n.device(idOf(n, "PC1"))->dns.reset();
        QVERIFY(ping(n, "PC1", "PC2").summary.contains(QStringLiteral("no DNS server is set")));
        QVERIFY(ping(n, "PC1", "192.168.2.10").ok); // an address needs no DNS
    }

    void routersCanPingAndHostsCanPingThemselves()
    {
        const Network n = example(0);
        QVERIFY(ping(n, "R1", "192.168.2.10").ok);
        QVERIFY(ping(n, "PC1", "192.168.1.10").summary.contains(QStringLiteral("itself")));
        QVERIFY(ping(n, "PC1", "192.168.2.1").ok); // the far side of the router
        QVERIFY(!ping(n, "SW1", "192.168.1.10").ok);
        QVERIFY(!ping(n, "PC1", "127.0.0.1").ok);
    }

    void switchLoopsEndAndAreReported()
    {
        Network n;
        int sw[3];
        for (int &s : sw)
            s = n.addDevice(DeviceType::Switch, {});
        n.connectDevices(sw[0], sw[1]);
        n.connectDevices(sw[1], sw[2]);
        n.connectDevices(sw[2], sw[0]);
        const int a = n.addDevice(DeviceType::Pc, {});
        const int b = n.addDevice(DeviceType::Pc, {});
        n.device(a)->ports[0].ip = ip("10.0.0.1");
        n.device(b)->ports[0].ip = ip("10.0.0.2");
        n.connectDevices(a, sw[0]);
        n.connectDevices(b, sw[2]);
        Simulator s;
        const PingResult r = s.ping(n, a, QStringLiteral("10.0.0.2"));
        QVERIFY2(r.ok, qPrintable(r.summary));
        QVERIFY(pathsAreConnected(n, r));
        QVERIFY(hasProblem(n, "loop", Problem::Severity::Note));
        QVERIFY(!hasProblem(example(0), "loop", Problem::Severity::Note));
    }

    void troubleshootingFindsWrongSettings()
    {
        QVERIFY(Simulator::check(example(0)).isEmpty());
        for (const Problem &p : Simulator::check(example(1)))
            QVERIFY2(p.severity != Problem::Severity::Error, qPrintable(p.text));

        Network n = example(0);
        n.device(idOf(n, "Laptop1"))->ports[0].ip = ip("192.168.1.10");
        QVERIFY(hasProblem(n, "both use 192.168.1.10", Problem::Severity::Error));
        n = example(0);
        n.device(idOf(n, "Laptop1"))->ports[0].ip = ip("192.168.7.11");
        QVERIFY(hasProblem(n, "different networks", Problem::Severity::Warning));
        QVERIFY(hasProblem(n, "outside its network", Problem::Severity::Error));
        n = example(0);
        n.device(idOf(n, "R1"))->ports[2].ip = ip("192.168.1.2");
        QVERIFY(hasProblem(n, "overlapping", Problem::Severity::Error));
        n = example(1);
        n.device(idOf(n, "R1"))->routes[0].nextHop = ip("10.9.9.9");
        QVERIFY(hasProblem(n, "next hop 10.9.9.9", Problem::Severity::Error));
    }

    void savingAndLoadingKeepsEverything()
    {
        for (const Example &e : examples()) {
            Network n = e.network;
            n.setLinkUp(n.links().first().id, false);
            QString error;
            const auto again = Network::fromJson(n.toJson(), &error);
            QVERIFY2(again, qPrintable(error));
            QCOMPARE(again->toJson(), n.toJson());
        }
    }

    void damagedFilesAreRefused()
    {
        QString error;
        QVERIFY(!Network::fromJson({}, &error));
        QVERIFY(error.contains(QStringLiteral("not a NetAssay topology")));
        const QJsonObject good = example(0).toJson();

        const auto withDevice = [&](const char *key, const QJsonValue &value) {
            QJsonObject o = good;
            QJsonArray devices = o.value(QStringLiteral("devices")).toArray();
            QJsonObject d = devices.at(0).toObject();
            d.insert(QLatin1String(key), value);
            devices[0] = d;
            o.insert(QStringLiteral("devices"), devices);
            return Network::fromJson(o, &error).has_value();
        };
        QVERIFY(withDevice("name", QStringLiteral("Fine")));
        QVERIFY(!withDevice("type", QStringLiteral("toaster")));
        QVERIFY(!withDevice("id", 2));       // used twice
        QVERIFY(!withDevice("name", QStringLiteral("PC2")));
        QVERIFY(!withDevice("gateway", QStringLiteral("nonsense")));

        QJsonObject o = good;
        QJsonArray links = o.value(QStringLiteral("links")).toArray();
        links << links.first(); // two cables in one port
        o.insert(QStringLiteral("links"), links);
        QVERIFY(!Network::fromJson(o, &error));
    }

    void simulationsAreTrueAndLeaveTheDrawingAlone()
    {
        const QList<Example> all = examples();
        for (const Example &e : all) {
            const QJsonObject drawn = e.network.toJson();
            const QList<Simulation> offered = simulationsFor(e.network);
            QVERIFY(offered.size() >= 4);
            for (const Simulation &one : offered) {
                const auto r = simulate(one.id, e.network);
                const QByteArray where = (e.title + QStringLiteral(": ") + one.title).toUtf8();
                QVERIFY2(r, where.constData());
                if (qEnvironmentVariableIsSet("ASSAY_PRINT"))
                    qInfo().noquote() << "\n####" << where << "\n" + r->text;
                QVERIFY(r->text.contains(QStringLiteral("simulated")));
                QVERIFY2(!r->text.contains(QRegularExpression(QStringLiteral("%\\d"))), where.constData());
                QCOMPARE(e.network.toJson(), drawn);
                if (!r->changed)
                    continue;
                QVERIFY2(r->changed->toJson() != drawn, where.constData());
                if (!r->from)
                    continue;
                // The ping that is shown worked before and fails with the fault.
                Simulator before, after;
                QVERIFY2(before.ping(e.network, r->from, r->target).ok, where.constData());
                const PingResult now = after.ping(*r->changed, r->from, r->target);
                QVERIFY2(!now.ok || one.id == QLatin1String("address"), where.constData());
            }
        }
    }

    void simulationsFindTheImportantPart()
    {
        const Network office = examples().at(0).network;
        const auto cable = simulate(QStringLiteral("cable"), office);
        QVERIFY(cable->text.contains(QStringLiteral("R1"))); // one of the two cables of the router
        QVERIFY(cable->text.contains(QStringLiteral("only one way")));
        const auto router = simulate(QStringLiteral("router"), office);
        QVERIFY(router->text.contains(QStringLiteral("switched off the router R1")));
        QVERIFY(router->text.contains(QStringLiteral("same network still reach each other")));
        const auto dns = simulate(QStringLiteral("dns"), office);
        QVERIFY(dns->text.contains(QStringLiteral("phone book")));
        QVERIFY(simulate(QStringLiteral("reach"), office)->text.contains(QStringLiteral("Everyone reaches everyone")));
        QVERIFY(!simulate(QStringLiteral("reach"), examples().at(2).network)->text.contains(QStringLiteral("Everyone reaches everyone")));
        QVERIFY(!simulate(QStringLiteral("nonsense"), office));
        QVERIFY(simulationsFor(Network()).isEmpty());
        for (const Simulation &one : simulationsFor(examples().at(1).network))
            QVERIFY(one.id != QLatin1String("dns") && one.id != QLatin1String("address")); // it has neither
    }

    void aSecondWayIsFound()
    {
        // Two hosts on two switches that are joined by two cables.
        Network n;
        const int a = n.addDevice(DeviceType::Pc, {}), b = n.addDevice(DeviceType::Pc, {}), s1 = n.addDevice(DeviceType::Switch, {}), s2 = n.addDevice(DeviceType::Switch, {}), s3 = n.addDevice(DeviceType::Switch, {});
        n.device(a)->ports[0].ip = parseIp(QStringLiteral("10.0.0.1"));
        n.device(b)->ports[0].ip = parseIp(QStringLiteral("10.0.0.2"));
        for (const auto &[x, y] : {std::pair{a, s1}, std::pair{b, s2}, std::pair{s1, s2}, std::pair{s1, s3}, std::pair{s3, s2}})
            QVERIFY(n.connectDevices(x, y).isEmpty());
        QVERIFY(simulate(QStringLiteral("cable"), n)->text.contains(QStringLiteral("3 of the cables can fail")));
    }

    void aLargeNetworkIsSimulatedQuickly()
    {
        Network n;
        int sw = 0;
        for (int i = 0; n.devices().size() < Network::kMaxDevices; ++i) {
            if (i % 12 == 0) {
                const int next = n.addDevice(DeviceType::Switch, {});
                if (sw)
                    n.connectDevices(sw, next);
                sw = next;
                continue;
            }
            const int pc = n.addDevice(DeviceType::Pc, {});
            n.device(pc)->ports[0].ip = *parseIp(QStringLiteral("10.0.0.1")) + quint32(i);
            n.connectDevices(sw, pc);
        }
        for (const Simulation &one : simulationsFor(n)) {
            QElapsedTimer t;
            t.start();
            QVERIFY(simulate(one.id, n));
            qInfo() << one.id << t.elapsed() << "ms";
            QVERIFY2(t.elapsed() < 2500, qPrintable(one.id));
        }
    }

    void onlyTheRoutersOnTheWayAreNamed()
    {
        const Network n = examples().at(0).network;
        Simulator s;
        const int pc1 = n.deviceByName(QStringLiteral("PC1"))->id, r1 = n.deviceByName(QStringLiteral("R1"))->id;
        // The question to the DNS server crosses R1, the ping itself does not.
        QVERIFY(s.ping(n, pc1, QStringLiteral("Laptop1")).summary.contains(QStringLiteral("without a router in between")));
        QVERIFY(s.ping(n, r1, QStringLiteral("192.168.1.10")).summary.contains(QStringLiteral("without a router in between")));
        QVERIFY(s.ping(n, pc1, QStringLiteral("PC2")).summary.contains(QStringLiteral("through R1")));
        QVERIFY(s.ping(n, pc1, QStringLiteral("SW1")).summary.contains(QStringLiteral("SW1 exists, but has no usable IP address")));
    }

    void missingRoutesAndDeadCablesAreFound()
    {
        Network n = examples().at(1).network; // PC1 - R1 - R2 - PC2
        QVERIFY(Simulator::check(n).isEmpty());
        const int r1 = n.deviceByName(QStringLiteral("R1"))->id;
        const QList<Route> routes = n.device(r1)->routes;
        const auto found = [&n](const QString &part) {
            const QList<Problem> all = Simulator::check(n);
            return std::any_of(all.begin(), all.end(), [&](const Problem &p) { return p.text.contains(part); });
        };
        n.device(r1)->routes.clear();
        QVERIFY(found(QStringLiteral("R1 has no route to 10.0.2.0/24")));
        n.device(r1)->routes = routes;
        n.device(r1)->routes.first().nextHop = *parseIp(QStringLiteral("10.0.12.3"));
        n.device(r1)->routes.first().nextHop = *parseIp(QStringLiteral("10.0.1.77"));
        QVERIFY(found(QStringLiteral("nobody has the next hop 10.0.1.77")));
        n.device(r1)->routes = routes;
        n.setLinkUp(n.linkAt(r1, 1)->id, false);
        QVERIFY(found(QStringLiteral("its cable is switched off")));
    }

    void anAnswerOfTheWrongDeviceIsNotCounted()
    {
        Network n = examples().at(0).network;
        n.device(n.deviceByName(QStringLiteral("Laptop1"))->id)->ports.first().ip = parseIp(QStringLiteral("192.168.1.10"));
        const auto r = simulate(QStringLiteral("reach"), n);
        QVERIFY(r->text.contains(QStringLiteral("another device with the same address answered")));
        for (const Problem &p : Simulator::check(n)) {
            if (p.text.contains(QStringLiteral("both use")))
                QVERIFY(p.device && p.other && p.device != p.other); // both are told
        }
    }

    void everyChallengeIsBrokenAndCanBeRepaired()
    {
        QSet<QString> kinds;
        for (quint32 seed = 1; seed <= 400; ++seed) {
            QRandomGenerator random(seed);
            const auto level = ChallengeLevel(seed % 3);
            const Challenge c = makeChallenge(level, random);
            const QByteArray where = QByteArray("seed ") + QByteArray::number(seed) + ": " + c.solution.join(QLatin1Char(' ')).toUtf8();
            QVERIFY2(isRepaired(c.healthy, c.healthy), where.constData());
            QVERIFY2(!isRepaired(c.broken, c.healthy), where.constData());
            Simulator s;
            const PingResult r = s.ping(c.broken, c.from, c.target);
            const bool right = r.ok && r.summary.startsWith(c.broken.device(c.to)->name + QLatin1Char(' '));
            QVERIFY2(!right, where.constData()); // what the complaint says is true
            QCOMPARE(c.solution.size(), level == ChallengeLevel::Hard ? 2 : 1);
            QCOMPARE(c.hints.size(), c.solution.size() * 3);
            for (const QString &hint : c.hints)
                QVERIFY2(!hint.isEmpty() && !hint.contains(QLatin1Char('%')), where.constData());
            QVERIFY2(c.hints.at(1).contains(c.broken.device(c.suspect)->name), where.constData());
            kinds << c.hints.at(2).section(QStringLiteral("check "), 1);
            // Removing the device with the mistake is no repair.
            Network cheat = c.broken;
            cheat.removeDevice(c.suspect);
            QVERIFY2(!isRepaired(cheat, c.healthy), where.constData());
        }
        QVERIFY2(kinds.size() >= 7, qPrintable(QStringList(kinds.values()).join(QLatin1Char('|')))); // all sorts turn up
    }
};

QTEST_GUILESS_MAIN(TestTopology)
#include "tst_topology.moc"
