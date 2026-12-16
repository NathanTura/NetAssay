#include "topology/Simulations.h"

#include "topology/Simulator.h"

#include <QSet>

#include <algorithm>

namespace Topo {

namespace {

const QString kSimulated = QStringLiteral("All of this is simulated. It says nothing about your real network.");

struct Try
{
    int from = 0, to = 0;
    bool ok = false;    // answered by the device that was meant
    QString summary;
    bool other = false; // answered, but by another one with the same address
};

// End devices that could talk to each other.
QList<int> talkers(const Network &net)
{
    QList<int> ids;
    for (const Device &d : net.devices()) {
        if (d.isHost() && d.ports.first().usable() && ids.size() < kMostSimulated)
            ids << d.id;
    }
    return ids;
}

int talkerCount(const Network &net)
{
    int n = 0;
    for (const Device &d : net.devices())
        n += d.isHost() && d.ports.first().usable();
    return n;
}

QString nameOf(const Network &net, int id)
{
    const Device *d = net.device(id);
    return d ? d->name : QString();
}

QString addressOf(const Network &net, int id)
{
    return ipText(*net.device(id)->ports.first().ip);
}

PingResult pingFresh(const Network &net, int from, const QString &target)
{
    Simulator s; // nothing learned yet
    return s.ping(net, from, target);
}

bool answeredBy(const PingResult &r, const QString &name)
{
    return r.summary.startsWith(name + QLatin1Char(' '));
}

// Everyone pings everyone. The targets are those of `before`: an address that
// moved to another device is then noticed. Devices that are gone do not send.
QList<Try> everyone(const Network &net, const Network &before)
{
    QList<Try> all;
    const QList<int> ids = talkers(before);
    for (int a : ids) {
        for (int b : ids) {
            if (a == b)
                continue;
            Try t{a, b, false, {}, false};
            if (net.device(a)) {
                const PingResult r = pingFresh(net, a, addressOf(before, b));
                // Answered, and by the device that was meant.
                t.ok = r.ok && answeredBy(r, nameOf(before, b));
                t.other = r.ok && !t.ok;
                t.summary = r.summary;
            }
            all << t;
        }
    }
    return all;
}

int working(const QList<Try> &tries)
{
    return int(std::count_if(tries.begin(), tries.end(), [](const Try &t) { return t.ok; }));
}

// Pairs that worked before and do not now, each once.
QList<Try> lost(const QList<Try> &before, const QList<Try> &after)
{
    QList<Try> list;
    for (int i = 0; i < before.size(); ++i) {
        if (!before.at(i).ok || after.at(i).ok)
            continue;
        const bool known = std::any_of(list.begin(), list.end(), [&](const Try &t) { return t.from == after.at(i).to && t.to == after.at(i).from; });
        if (!known)
            list << after.at(i);
    }
    return list;
}

QString pairs(const Network &net, const QList<Try> &tries)
{
    constexpr int kMost = 6;
    QStringList lines;
    for (const Try &t : tries.mid(0, kMost))
        lines << QStringLiteral("• %1 and %2").arg(nameOf(net, t.from), nameOf(net, t.to));
    if (tries.size() > kMost)
        lines << QStringLiteral("• and %1 more pairs").arg(tries.size() - kMost);
    return lines.join(QLatin1Char('\n'));
}

QString technical(const Network &net, const QList<Try> &tries)
{
    QStringList lines;
    for (const Try &t : tries) {
        if (!t.summary.isEmpty())
            lines << QStringLiteral("%1 to %2: %3").arg(nameOf(net, t.from), nameOf(net, t.to), t.summary);
    }
    return lines.join(QLatin1Char('\n'));
}

QString pairsWord(qsizetype n)
{
    return n == 1 ? QStringLiteral("1 pair") : QStringLiteral("%1 pairs").arg(n);
}

QString join(QStringList paragraphs)
{
    paragraphs.removeAll(QString());
    return paragraphs.join(QStringLiteral("\n\n"));
}

QString onlySome(const Network &net)
{
    return talkerCount(net) > kMostSimulated ? QStringLiteral("To keep it quick, only the first %1 of %2 end devices took part.").arg(kMostSimulated).arg(talkerCount(net)) : QString();
}

// Without a single working pair a fault cannot change anything.
std::optional<SimulationResult> nothingWorks(const QList<Try> &before)
{
    if (working(before) > 0)
        return std::nullopt;
    SimulationResult r;
    r.text = join({QStringLiteral("In this drawing no end device reaches another one yet, so a fault would change nothing."),
                   QStringLiteral("“Find configuration mistakes” may show the reason."), kSimulated});
    return r;
}

// ---- The experiments -----------------------------------------------------------------------------

int cablesIn(const PingResult &r)
{
    QSet<int> cables; // the address questions (ARP) use the same ones again
    for (const Step &s : r.steps) {
        if (s.kind != Step::Kind::Frame || s.returning)
            continue;
        for (const Hop &h : s.hops)
            cables << h.link;
    }
    return int(cables.size());
}

std::optional<SimulationResult> across(const Network &net)
{
    const QList<int> ids = talkers(net);
    if (ids.size() < 2)
        return std::nullopt;
    PingResult best;
    int from = 0, to = 0, longest = -1;
    for (int a : ids) {
        for (int b : ids) {
            if (a == b)
                continue;
            const PingResult r = pingFresh(net, a, addressOf(net, b));
            const int length = r.ok && answeredBy(r, nameOf(net, b)) ? cablesIn(r) : -1;
            if (length > longest || !from) {
                best = r;
                from = a;
                to = b;
                longest = length;
            }
        }
    }
    SimulationResult out;
    out.from = from;
    out.target = addressOf(net, to);
    QStringList steps;
    for (const Step &s : std::as_const(best.steps))
        steps << QStringLiteral("%1. %2").arg(steps.size() + 1).arg(s.text);
    out.technical = steps.join(QLatin1Char('\n'));
    if (longest < 0) {
        out.text = join({QStringLiteral("I tried every pair of end devices, and none gets an answer from the device that was meant. For example, %1 pings %2: %3").arg(nameOf(net, from), nameOf(net, to), best.summary),
                         QStringLiteral("“Find configuration mistakes” may show the reason."), onlySome(net), kSimulated});
        return out;
    }
    // The same ping twice with one simulator: the second time the devices know each other.
    Simulator s;
    s.ping(net, from, out.target);
    const qsizetype second = s.ping(net, from, out.target).steps.size();
    out.text = join({QStringLiteral("The longest way in this drawing is from %1 to %2, over %3.").arg(nameOf(net, from), nameOf(net, to), longest == 1 ? QStringLiteral("1 cable") : QStringLiteral("%1 cables").arg(longest)),
                     best.summary,
                     second < best.steps.size() ? QStringLiteral("The first ping takes %1 steps, a second one only %2. At first the devices have to ask who has which address (ARP); after that they remember it.").arg(best.steps.size()).arg(second) : QString(),
                     onlySome(net), kSimulated});
    return out;
}

std::optional<SimulationResult> reach(const Network &net)
{
    if (talkers(net).size() < 2)
        return std::nullopt;
    const QList<Try> all = everyone(net, net);
    QList<Try> bad;
    for (const Try &t : all) {
        if (!t.ok)
            bad << t;
    }
    SimulationResult out;
    out.technical = technical(net, all);
    const QString done = QStringLiteral("Every end device pinged every other one: %1 pings.").arg(all.size());
    if (bad.isEmpty()) {
        out.text = join({done, QStringLiteral("All of them were answered. Everyone reaches everyone."), onlySome(net), kSimulated});
        return out;
    }
    QStringList lines;
    for (const Try &t : bad.mid(0, 6))
        lines << QStringLiteral("• %1 to %2%3").arg(nameOf(net, t.from), nameOf(net, t.to), t.other ? QStringLiteral(" (another device with the same address answered)") : QString());
    if (bad.size() > 6)
        lines << QStringLiteral("• and %1 more").arg(bad.size() - 6);
    out.from = bad.first().from;
    out.target = addressOf(net, bad.first().to);
    out.text = join({done, QStringLiteral("%1 reached the right device, %2 did not:\n%3").arg(working(all)).arg(bad.size()).arg(lines.join(QLatin1Char('\n'))),
                     QStringLiteral("The first one, in the words of the simulator: %1").arg(bad.first().summary), onlySome(net), kSimulated});
    return out;
}

// Takes something away, one after the other, and keeps the case that hurts most.
struct Worst
{
    Network net;
    QList<Try> gone;
    QString name;
    int harmless = 0, tried = 0;
};

std::optional<SimulationResult> breakCable(const Network &net)
{
    if (talkers(net).size() < 2 || net.links().isEmpty())
        return std::nullopt;
    const QList<Try> before = everyone(net, net);
    if (const auto r = nothingWorks(before))
        return r;
    std::optional<Worst> worst;
    int harmless = 0, tried = 0;
    for (const Link &l : net.links()) {
        if (!l.up)
            continue;
        Network copy = net;
        copy.setLinkUp(l.id, false);
        const QList<Try> gone = lost(before, everyone(copy, net));
        ++tried;
        harmless += gone.isEmpty();
        if (!worst || gone.size() > worst->gone.size())
            worst = Worst{copy, gone, QStringLiteral("%1 – %2").arg(nameOf(net, l.a), nameOf(net, l.b)), 0, 0};
    }
    if (!worst)
        return std::nullopt;
    SimulationResult out;
    out.technical = technical(net, worst->gone);
    if (worst->gone.isEmpty()) {
        out.text = join({QStringLiteral("I unplugged each of the %1 cables once, one at a time. Every time, everyone could still reach everyone.").arg(tried),
                         QStringLiteral("So this network has a second way everywhere. That is called redundancy."), onlySome(net), kSimulated});
        return out;
    }
    out.changed = worst->net;
    out.from = worst->gone.first().from;
    out.target = addressOf(net, worst->gone.first().to);
    out.text = join({QStringLiteral("I unplugged each of the %1 cables once, one at a time. The most important one is %2.").arg(tried).arg(worst->name),
                     QStringLiteral("Without it, %1 can no longer talk:\n%2").arg(pairsWord(worst->gone.size()), pairs(net, worst->gone)),
                     QStringLiteral("For example: %1").arg(worst->gone.first().summary),
                     harmless ? QStringLiteral("%1 of the cables can fail without breaking any connection that was tested.").arg(harmless)
                              : QStringLiteral("No cable here can fail unnoticed, because there is only one way to each device."),
                     onlySome(net), kSimulated});
    return out;
}

std::optional<SimulationResult> routerOff(const Network &net)
{
    if (talkers(net).size() < 2 || std::none_of(net.devices().begin(), net.devices().end(), [](const Device &d) { return d.type == DeviceType::Router; }))
        return std::nullopt;
    const QList<Try> before = everyone(net, net);
    if (const auto r = nothingWorks(before))
        return r;
    std::optional<Worst> worst;
    for (const Device &d : net.devices()) {
        if (d.type != DeviceType::Router)
            continue;
        Network copy = net;
        for (const Link &l : net.links()) { // without power all its cables are dead
            if (l.touches(d.id))
                copy.setLinkUp(l.id, false);
        }
        const QList<Try> gone = lost(before, everyone(copy, net));
        if (!worst || gone.size() > worst->gone.size())
            worst = Worst{copy, gone, d.name, 0, 0};
    }
    SimulationResult out;
    out.technical = technical(net, worst->gone);
    if (worst->gone.isEmpty()) {
        out.text = join({QStringLiteral("Every pair that worked before still works without the router %1, so none of them depends on it.").arg(worst->name), onlySome(net), kSimulated});
        return out;
    }
    const QList<Try> after = everyone(worst->net, net);
    const int still = working(after);
    const bool onlyNear = std::all_of(after.begin(), after.end(), [&net](const Try &t) {
        const Interface &i = net.device(t.from)->ports.first();
        return !t.ok || sameNetwork(*i.ip, *net.device(t.to)->ports.first().ip, i.prefix);
    });
    out.changed = worst->net;
    out.from = worst->gone.first().from;
    out.target = addressOf(net, worst->gone.first().to);
    out.text = join({QStringLiteral("I switched off the router %1.").arg(worst->name),
                     QStringLiteral("%1 can no longer talk:\n%2").arg(pairsWord(worst->gone.size()), pairs(net, worst->gone)),
                     still && !onlyNear ? QStringLiteral("The other pairs still work, because their way does not lead through %1.").arg(worst->name)
                     : still ? QStringLiteral("Devices in the same network still reach each other. They need only a switch or a cable between them, no router.")
                           : QStringLiteral("Nobody reaches anybody any more, because every way led through this router."),
                     QStringLiteral("For example: %1").arg(worst->gone.first().summary), onlySome(net), kSimulated});
    return out;
}

bool isUsed(const Network &net, Ip ip)
{
    for (const Device &d : net.devices()) {
        for (const Interface &i : d.ports) {
            if (i.ip == ip)
                return true;
        }
    }
    return false;
}

std::optional<SimulationResult> wrongGateway(const Network &net)
{
    // Someone who needs the gateway: a pair in different networks that works.
    const QList<int> ids = talkers(net);
    bool candidate = false;
    for (int a : ids) {
        const Device *d = net.device(a);
        for (int b : ids)
            candidate |= d->gateway && a != b && !sameNetwork(*d->ports.first().ip, *net.device(b)->ports.first().ip, d->ports.first().prefix);
    }
    if (!candidate)
        return std::nullopt;
    const QList<Try> before = everyone(net, net);
    if (const auto r = nothingWorks(before))
        return r;
    for (const Try &t : before) {
        const Device *d = net.device(t.from);
        const Interface &i = d->ports.first();
        if (!t.ok || !d->gateway || sameNetwork(*i.ip, *net.device(t.to)->ports.first().ip, i.prefix))
            continue;
        // The highest address of its network that nobody has: a typical typing mistake.
        Ip wrong = (*i.ip | ~maskOf(i.prefix)) - 1;
        while (wrong > (*i.ip & maskOf(i.prefix)) && isUsed(net, wrong))
            --wrong;
        if (!sameNetwork(wrong, *i.ip, i.prefix) || wrong == (*i.ip & maskOf(i.prefix)))
            continue;
        Network copy = net;
        copy.device(t.from)->gateway = wrong;
        const QList<Try> gone = lost(before, everyone(copy, net));
        if (gone.isEmpty())
            continue;
        const PingResult shown = pingFresh(copy, t.from, addressOf(net, t.to));
        bool neighbour = false;
        for (int b : ids)
            neighbour |= b != t.from && sameNetwork(*i.ip, *net.device(b)->ports.first().ip, i.prefix) && pingFresh(copy, t.from, addressOf(net, b)).ok;
        SimulationResult out;
        out.changed = copy;
        out.from = t.from;
        out.target = addressOf(net, t.to);
        out.technical = technical(net, gone);
        out.text = join({QStringLiteral("I gave %1 the wrong default gateway: %2 instead of %3. Nobody has that address.").arg(d->name, ipText(wrong), ipText(*d->gateway)),
                         QStringLiteral("%1 can no longer talk:\n%2").arg(pairsWord(gone.size()), pairs(net, gone)),
                         QStringLiteral("For example, %1 pings %2: %3").arg(d->name, nameOf(net, t.to), shown.summary),
                         neighbour ? QStringLiteral("Devices in its own network still answer %1. That is the typical sign of a wrong gateway: near works, far does not.").arg(d->name)
                                   : QStringLiteral("A device uses its gateway only for other networks. If near devices answer and far ones do not, look at the gateway first."),
                         onlySome(net), kSimulated});
        return out;
    }
    return std::nullopt;
}

std::optional<SimulationResult> sameAddress(const Network &net)
{
    const QList<int> ids = talkers(net);
    for (int a : ids) {
        for (int b : ids) {
            const Interface &i = net.device(a)->ports.first(), &j = net.device(b)->ports.first();
            if (a >= b || i.ip == j.ip || i.prefix != j.prefix || !sameNetwork(*i.ip, *j.ip, i.prefix))
                continue;
            Network copy = net;
            copy.device(b)->ports.first().ip = i.ip;
            const QList<Try> before = everyone(net, net), after = everyone(copy, net);
            if (const auto r = nothingWorks(before))
                return r;
            const QList<Try> gone = lost(before, after);
            QString found;
            const QList<Problem> problems = Simulator::check(copy);
            for (const Problem &p : problems) {
                if (found.isEmpty() && p.severity == Problem::Severity::Error)
                    found = p.text;
            }
            SimulationResult out;
            out.changed = copy;
            if (!gone.isEmpty()) {
                out.from = gone.first().from;
                out.target = addressOf(net, gone.first().to);
            }
            out.technical = technical(net, gone);
            out.text = join({QStringLiteral("I gave %1 the address of %2: both now have %3.").arg(nameOf(net, b), nameOf(net, a), ipText(*i.ip)),
                             found.isEmpty() ? QString() : QStringLiteral("The check of the settings says: %1").arg(found),
                             gone.isEmpty() ? QStringLiteral("Here no ping that worked before was affected.")
                                            : QStringLiteral("%1 can no longer talk reliably:\n%2").arg(pairsWord(gone.size()), pairs(net, gone)),
                             QStringLiteral("An address works like a house number. If two houses have the same one, it is chance who gets the letter. In a real network such a fault comes and goes, which makes it hard to find."),
                             onlySome(net), kSimulated});
            return out;
        }
    }
    return std::nullopt;
}

std::optional<SimulationResult> dnsOff(const Network &net)
{
    for (const Device &server : net.devices()) {
        if (!server.dnsServer || !server.ports.first().usable() || !net.linkAt(server.id, 0))
            continue;
        for (const Device &client : net.devices()) {
            if (!client.isHost() || client.id == server.id || client.dns != server.ports.first().ip)
                continue;
            for (const Device &target : net.devices()) {
                if (!target.isHost() || target.id == client.id || target.id == server.id || !target.ports.first().usable())
                    continue;
                const QString address = ipText(*target.ports.first().ip);
                if (!pingFresh(net, client.id, target.name).ok)
                    continue; // must work before
                Network copy = net;
                copy.setLinkUp(net.linkAt(server.id, 0)->id, false);
                const PingResult byName = pingFresh(copy, client.id, target.name), byAddress = pingFresh(copy, client.id, address);
                if (byName.ok || !byAddress.ok)
                    continue;
                SimulationResult out;
                out.changed = copy;
                out.from = client.id;
                out.target = target.name;
                out.technical = QStringLiteral("%1 to “%2”: %3\n%1 to %4: %5").arg(client.name, target.name, byName.summary, address, byAddress.summary);
                out.text = join({QStringLiteral("I disconnected the DNS server %1 and let %2 ping %3 twice.").arg(server.name, client.name, target.name),
                                 QStringLiteral("• By name (“%1”): no answer.\n• By address (%2): %3").arg(target.name, address, byAddress.summary),
                                 QStringLiteral("So the way is fine, only the phone book is missing. That is why it helps to try both: if the address works and the name does not, DNS is the problem."),
                                 kSimulated});
                return out;
            }
        }
    }
    return std::nullopt;
}

struct Entry
{
    const char *id;
    const char *title;
    std::optional<SimulationResult> (*run)(const Network &);
};
const Entry kAll[] = {{"across", "Ping across", across},         {"reach", "Who reaches whom?", reach}, {"cable", "Break a cable", breakCable},
                      {"router", "Router fails", routerOff},     {"gateway", "Wrong gateway", wrongGateway},
                      {"address", "Same address twice", sameAddress}, {"dns", "DNS server off", dnsOff}};

} // namespace

QList<Simulation> simulationsFor(const Network &net)
{
    // Only what the drawing obviously lacks is left out here, without simulating.
    const QList<int> ids = talkers(net);
    bool router = false, dns = false, twoNetworks = false, sharedNetwork = false;
    for (const Device &d : net.devices()) {
        router |= d.type == DeviceType::Router;
        dns |= d.dnsServer && d.ports.first().usable() && net.linkAt(d.id, 0);
    }
    for (int a : ids) {
        for (int b : ids) {
            const Interface &i = net.device(a)->ports.first(), &j = net.device(b)->ports.first();
            if (a == b)
                continue;
            const bool same = sameNetwork(*i.ip, *j.ip, i.prefix);
            twoNetworks |= !same && net.device(a)->gateway.has_value();
            sharedNetwork |= same && i.prefix == j.prefix && i.ip != j.ip;
        }
    }
    QList<Simulation> list;
    if (ids.size() < 2)
        return list;
    for (const Entry &e : kAll) {
        const QLatin1String id(e.id);
        if ((id == QLatin1String("cable") && net.links().isEmpty()) || (id == QLatin1String("router") && !router) || (id == QLatin1String("gateway") && !twoNetworks)
            || (id == QLatin1String("address") && !sharedNetwork) || (id == QLatin1String("dns") && !(dns && ids.size() > 2)))
            continue;
        list << Simulation{id, QString::fromLatin1(e.title)};
    }
    return list;
}

std::optional<SimulationResult> simulate(const QString &id, const Network &net)
{
    for (const Entry &e : kAll) {
        if (id == QLatin1String(e.id))
            return e.run(net);
    }
    return std::nullopt;
}

} // namespace Topo
