#include "topology/Challenge.h"

#include "topology/Simulator.h"

#include <functional>

namespace Topo {

namespace {

struct Mistake
{
    int device = 0;
    QString where;    // the vague hint
    QString what;     // "its default gateway"
    QString solution; // "PC1: the default gateway was 10.1.2.9 instead of 10.1.2.1."
};

QString nameOf(const Network &n, int id) { return n.device(id)->name; }

QList<int> hostsOf(const Network &n)
{
    QList<int> ids;
    for (const Device &d : n.devices()) {
        if (d.isHost())
            ids << d.id;
    }
    return ids;
}

// Two or three networks in a row: switch, end devices, router, router ...
Network draw(int routers, QRandomGenerator &random)
{
    Network n;
    const int block = random.bounded(3);
    QList<int> used;
    const auto subnet = [&]() -> Ip {
        int k;
        do
            k = random.bounded(1, 250);
        while (used.contains(k));
        used << k;
        return block == 0 ? *parseIp(QStringLiteral("192.168.%1.0").arg(k)) : block == 1 ? *parseIp(QStringLiteral("10.0.%1.0").arg(k)) : *parseIp(QStringLiteral("172.16.%1.0").arg(k));
    };
    const Ip left = subnet(), right = subnet(), middle = subnet();
    const double step = routers == 1 ? 200 : 130;
    const auto host = [&](DeviceType type, double x, double y, Ip net, int last) {
        const int id = n.addDevice(type, {x, y});
        Device *d = n.device(id);
        d->ports.first().ip = net + quint32(last);
        d->gateway = net + 1;
        return id;
    };
    const double edge = routers == 1 ? 380 : 400;
    const int a = host(DeviceType::Pc, -edge, -120, left, random.bounded(20, 60));
    const int b = host(DeviceType::Laptop, -edge, 120, left, random.bounded(100, 200));
    const int s1 = n.addDevice(DeviceType::Switch, {-edge + 170, 0});
    const int r1 = n.addDevice(DeviceType::Router, {routers == 1 ? 0.0 : -step / 1.6, 0});
    const int r2 = routers == 2 ? n.addDevice(DeviceType::Router, {step / 1.6, 0}) : 0;
    const int s2 = n.addDevice(DeviceType::Switch, {edge - 170, 0});
    const int c = host(DeviceType::Pc, edge, -120, right, random.bounded(20, 60));
    const int d = host(DeviceType::Server, edge, 120, right, random.bounded(100, 200));
    n.connectDevices(a, s1);
    n.connectDevices(b, s1);
    n.connectDevices(s1, r1);
    n.device(r1)->ports[0].ip = left + 1;
    if (r2) {
        n.connectDevices(r1, r2);
        n.connectDevices(r2, s2);
        n.device(r1)->ports[1].ip = middle + 1;
        n.device(r1)->ports[1].prefix = 30;
        n.device(r2)->ports[0].ip = middle + 2;
        n.device(r2)->ports[0].prefix = 30;
        n.device(r2)->ports[1].ip = right + 1;
        n.device(r1)->routes = {{right, 24, middle + 2}};
        n.device(r2)->routes = {{left, 24, middle + 1}};
    } else {
        n.connectDevices(r1, s2);
        n.device(r1)->ports[1].ip = right + 1;
    }
    n.connectDevices(c, s2);
    n.connectDevices(d, s2);
    n.device(d)->dnsServer = true;
    for (int id : {a, b, c, d})
        n.device(id)->dns = n.device(d)->ports.first().ip;
    return n;
}

QString sideOf(const Network &n, int host)
{
    const Link *l = n.linkAt(host, 0);
    return l ? QStringLiteral("The mistake is on the side of %1.").arg(nameOf(n, l->other(host))) : QString();
}

// ---- The mistakes: typing errors as they happen every day -------------------------------------

using Maker = std::function<std::optional<Mistake>(Network &, QRandomGenerator &)>;

int anyHost(const Network &n, QRandomGenerator &random, bool notTheServer = false)
{
    QList<int> ids = hostsOf(n);
    if (notTheServer)
        ids.removeIf([&n](int id) { return n.device(id)->dnsServer; });
    return ids.at(random.bounded(int(ids.size())));
}

std::optional<Mistake> wrongGateway(Network &n, QRandomGenerator &random)
{
    const int id = anyHost(n, random);
    Device *d = n.device(id);
    const Ip right = *d->gateway, wrong = right + quint32(random.bounded(1, 9));
    d->gateway = wrong;
    return Mistake{id, sideOf(n, id), QStringLiteral("its default gateway"),
                   QStringLiteral("%1: the default gateway was %2 instead of %3.").arg(d->name, ipText(wrong), ipText(right))};
}

std::optional<Mistake> wrongNetwork(Network &n, QRandomGenerator &random)
{
    const int id = anyHost(n, random, true);
    Device *d = n.device(id);
    const Ip right = *d->ports.first().ip, wrong = right + 256; // one digit in the third number
    d->ports.first().ip = wrong;
    return Mistake{id, sideOf(n, id), QStringLiteral("its IP address"),
                   QStringLiteral("%1: the IP address was %2 instead of %3, so it was in another network than its neighbours.").arg(d->name, ipText(wrong), ipText(right))};
}

std::optional<Mistake> sameAddress(Network &n, QRandomGenerator &random)
{
    const int id = anyHost(n, random, true);
    Device *d = n.device(id);
    for (int other : hostsOf(n)) {
        const Interface &o = n.device(other)->ports.first();
        if (other == id || !sameNetwork(*o.ip, *d->ports.first().ip, 24))
            continue;
        const Ip right = *d->ports.first().ip;
        d->ports.first().ip = o.ip;
        return Mistake{id, sideOf(n, id), QStringLiteral("its IP address, and compare it with the others"),
                       QStringLiteral("%1 had the same IP address as %2 (%3). It needs one of its own, such as %4.").arg(d->name, nameOf(n, other), ipText(*o.ip), ipText(right))};
    }
    return std::nullopt;
}

std::optional<Mistake> wrongMask(Network &n, QRandomGenerator &random)
{
    const int id = anyHost(n, random);
    Device *d = n.device(id);
    d->ports.first().prefix = 28; // the gateway ends in .1 and the devices start at .20
    return Mistake{id, sideOf(n, id), QStringLiteral("its subnet mask"),
                   QStringLiteral("%1: the mask was /28 instead of /24. With it the device takes its gateway for a stranger.").arg(d->name)};
}

std::optional<Mistake> wrongRouterPort(Network &n, QRandomGenerator &random)
{
    QList<int> routers;
    for (const Device &d : n.devices()) {
        if (d.type == DeviceType::Router)
            routers << d.id;
    }
    const int id = routers.at(random.bounded(int(routers.size())));
    Device *d = n.device(id);
    for (Interface &i : d->ports) {
        if (!i.ip || i.prefix != 24)
            continue;
        const Ip right = *i.ip, wrong = right + quint32(random.bounded(2, 9));
        i.ip = wrong;
        return Mistake{id, QStringLiteral("The mistake is not on an end device."), QStringLiteral("the addresses of its ports"),
                       QStringLiteral("%1 %2: the address was %3 instead of %4, so nobody found the gateway.").arg(d->name, i.name, ipText(wrong), ipText(right))};
    }
    return std::nullopt;
}

std::optional<Mistake> wrongRoute(Network &n, QRandomGenerator &random)
{
    QList<int> routers;
    for (const Device &d : n.devices()) {
        if (!d.routes.isEmpty())
            routers << d.id;
    }
    if (routers.isEmpty())
        return std::nullopt;
    const int id = routers.at(random.bounded(int(routers.size())));
    Device *d = n.device(id);
    const Route right = d->routes.first();
    const QString should = QStringLiteral("%1 via %2").arg(networkText(right.network, right.prefix), ipText(right.nextHop));
    if (random.bounded(2)) {
        d->routes.clear();
        return Mistake{id, QStringLiteral("The mistake is not on an end device."), QStringLiteral("its routes"),
                       QStringLiteral("%1 had no route to the other side. It needs: %2").arg(d->name, should)};
    }
    d->routes.first().network = right.network + 256;
    return Mistake{id, QStringLiteral("The mistake is not on an end device."), QStringLiteral("its routes"),
                   QStringLiteral("%1 had a route to %2, a network that does not exist here. It needs: %3").arg(d->name, networkText(right.network + 256, 24), should)};
}

std::optional<Mistake> wrongDns(Network &n, QRandomGenerator &random)
{
    const int id = anyHost(n, random, true);
    Device *d = n.device(id);
    const Ip right = *d->dns, wrong = right + 1;
    d->dns = wrong;
    return Mistake{id, QStringLiteral("Addresses work everywhere. Only names do not."), QStringLiteral("its DNS server"),
                   QStringLiteral("%1: the DNS server was %2 instead of %3.").arg(d->name, ipText(wrong), ipText(right))};
}

// ---- Does it work? -----------------------------------------------------------------------------

struct Broken
{
    int from = 0;
    int to = 0;
    bool byName = false;
};

// The first connection that should work and does not.
std::optional<Broken> firstBroken(const Network &n, const Network &healthy)
{
    const QList<int> ids = hostsOf(healthy);
    for (const bool byName : {false, true}) {
        for (int a : ids) {
            for (int b : ids) {
                const Device *from = n.device(a), *to = n.device(b);
                if (a == b)
                    continue;
                if (!from || !to || !to->ports.first().usable())
                    return Broken{a, b, false};
                if (byName && !healthy.device(a)->dns)
                    continue;
                Simulator s;
                const PingResult r = s.ping(n, a, byName ? to->name : ipText(*to->ports.first().ip));
                if (!r.ok || !r.summary.startsWith(to->name + QLatin1Char(' ')))
                    return Broken{a, b, byName};
            }
        }
    }
    return std::nullopt;
}

} // namespace

QString levelName(ChallengeLevel level)
{
    return level == ChallengeLevel::Easy ? QStringLiteral("Easy") : level == ChallengeLevel::Medium ? QStringLiteral("Medium") : QStringLiteral("Hard");
}

bool isRepaired(const Network &network, const Network &healthy)
{
    return !firstBroken(network, healthy);
}

Challenge makeChallenge(ChallengeLevel level, QRandomGenerator &random)
{
    const QList<Maker> simple{wrongGateway, wrongNetwork, sameAddress, wrongMask};
    const QList<Maker> all{wrongGateway, wrongNetwork, sameAddress, wrongMask, wrongRouterPort, wrongRoute, wrongRoute, wrongDns};
    const QList<Maker> &makers = level == ChallengeLevel::Easy ? simple : all;
    forever {
        Challenge c;
        c.level = level;
        c.healthy = draw(level == ChallengeLevel::Easy ? 1 : 2, random);
        c.broken = c.healthy;
        QList<Mistake> made;
        while (made.size() < (level == ChallengeLevel::Hard ? 2 : 1)) {
            const Network before = c.broken;
            const auto m = makers.at(random.bounded(int(makers.size())))(c.broken, random);
            const bool again = m && std::any_of(made.begin(), made.end(), [&](const Mistake &o) { return o.device == m->device; });
            if (!m || again)
                c.broken = before;
            else
                made << *m;
        }
        // Each mistake has to matter, and the network has to work without them.
        const auto shown = firstBroken(c.broken, c.healthy);
        if (!shown || firstBroken(c.healthy, c.healthy))
            continue;
        const Device *to = c.broken.device(shown->to);
        c.from = shown->from;
        c.to = shown->to;
        c.byName = shown->byName;
        c.target = shown->byName ? to->name : ipText(*to->ports.first().ip);
        c.complaint = shown->byName ? QStringLiteral("%1 cannot reach %2 by its name.").arg(nameOf(c.broken, shown->from), to->name)
                                    : QStringLiteral("%1 cannot reach %2.").arg(nameOf(c.broken, shown->from), to->name);
        c.suspect = made.first().device;
        for (const Mistake &m : std::as_const(made)) {
            const QString number = made.size() > 1 ? QStringLiteral("Mistake %1: ").arg(c.solution.size() + 1) : QString();
            c.hints << number + m.where << number + QStringLiteral("Look at %1.").arg(nameOf(c.broken, m.device)) << number + QStringLiteral("At %1, check %2.").arg(nameOf(c.broken, m.device), m.what);
            c.solution << m.solution;
        }
        return c;
    }
}

} // namespace Topo
