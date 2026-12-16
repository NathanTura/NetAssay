#include "topology/Simulator.h"

#include <QSet>

namespace Topo {

void Simulator::reset()
{
    m_mac.clear();
    m_arp.clear();
}

bool Simulator::portWorks(const Network &net, const Device &d, int port)
{
    const Link *l = net.linkAt(d.id, port);
    return d.ports.at(port).usable() && l && l->up;
}

Simulator::Segment Simulator::broadcastDomain(const Network &net, int device, int port)
{
    Segment s;
    QSet<int> seenSwitches;
    if (net.device(device)->type == DeviceType::Switch)
        seenSwitches.insert(device); // coming back to the start is a loop too
    QSet<int> seenLinks;
    struct Pending { int device; int port; QList<Hop> path; };
    QList<Pending> queue{{device, port, {}}};
    while (!queue.isEmpty()) {
        const Pending out = queue.takeFirst();
        const Link *l = net.linkAt(out.device, out.port);
        if (!l || !l->up || seenLinks.contains(l->id))
            continue;
        seenLinks.insert(l->id);
        Endpoint e;
        e.device = l->other(out.device);
        e.port = l->portOf(e.device);
        e.path = out.path;
        e.path << Hop{l->id, out.device, e.device};
        s.hops << e.path.last();
        const Device *d = net.device(e.device);
        if (d->type != DeviceType::Switch) {
            s.endpoints << e;
            continue;
        }
        if (seenSwitches.contains(d->id)) {
            s.loop = true; // a second way to the same switch
            continue;
        }
        seenSwitches.insert(d->id);
        s.switches << e;
        for (int p = 0; p < d->ports.size(); ++p) {
            if (p != e.port)
                queue << Pending{d->id, p, e.path};
        }
    }
    return s;
}

int Simulator::carry(const Network &net, int start, std::optional<Ip> &source, Ip to, const QString &what,
                     bool returning, PingResult &result, QString &failure)
{
    const auto add = [&](Step::Kind kind, int device, const QString &text, const QList<Hop> &hops = {}) {
        result.steps << Step{kind, device, text, hops, returning};
    };
    const auto fail = [&](int device, const QString &text) {
        add(Step::Kind::Failure, device, text);
        failure = text;
        return 0;
    };

    QSet<int> visited;
    int current = start;
    while (true) {
        const Device &d = *net.device(current);

        // Has it arrived?
        for (int p = 0; p < d.ports.size(); ++p) {
            const bool mine = d.ports.at(p).usable() && d.ports.at(p).ip == to;
            if (!mine || (current != start && !portWorks(net, d, p)))
                continue;
            if (!source)
                source = to;
            add(Step::Kind::Delivered, current, QStringLiteral("%1 receives the %2: %3 is its own address.")
                                                    .arg(d.name, what, ipText(to)));
            return current;
        }

        // Where next?
        int outPort = -1;
        Ip next = to;
        if (d.type == DeviceType::Router) {
            if (visited.contains(current))
                return fail(current, QStringLiteral("The %1 has come back to %2: this is a routing loop. A real packet "
                                                    "would circle until its time to live (TTL) runs out.")
                                         .arg(what, d.name));
            visited.insert(current);
            int best = -1;
            QString reason;
            for (int p = 0; p < d.ports.size(); ++p) {
                const Interface &i = d.ports.at(p);
                if (portWorks(net, d, p) && sameNetwork(*i.ip, to, i.prefix) && i.prefix > best) {
                    best = i.prefix;
                    outPort = p;
                    next = to;
                    reason = QStringLiteral("%1 is directly connected at %2").arg(networkText(*i.ip, i.prefix), i.name);
                }
            }
            for (const Route &r : d.routes) {
                if (!sameNetwork(r.network, to, r.prefix) || r.prefix <= best)
                    continue;
                for (int p = 0; p < d.ports.size(); ++p) {
                    const Interface &i = d.ports.at(p);
                    if (portWorks(net, d, p) && sameNetwork(*i.ip, r.nextHop, i.prefix)) {
                        best = r.prefix;
                        outPort = p;
                        next = r.nextHop;
                        reason = r.prefix == 0 ? QStringLiteral("the default route leads to %1").arg(ipText(next))
                                               : QStringLiteral("the route to %1 leads to %2")
                                                     .arg(networkText(r.network, r.prefix), ipText(next));
                        break;
                    }
                }
            }
            if (outPort < 0)
                return fail(current, QStringLiteral("%1 has no route to %2 (Destination Net Unreachable). It needs an "
                                                    "interface in that network, or a static route.")
                                         .arg(d.name, ipText(to)));
            add(Step::Kind::Decision, current,
                QStringLiteral("%1 checks its routing table for %2: %3.").arg(d.name, ipText(to), reason));
        } else {
            const Interface &i = d.ports.first();
            if (current != start)
                return fail(current, QStringLiteral("%1 drops the %2: it is not addressed to it, and a %3 does not "
                                                    "forward packets for others. Only a router does.")
                                         .arg(d.name, what, typeName(d.type)));
            if (!i.ip)
                return fail(current, QStringLiteral("%1 has no IP address.").arg(d.name));
            if (!i.usable())
                return fail(current, QStringLiteral("%1 cannot use its address: %2.").arg(d.name, i.problem()));
            if (!portWorks(net, d, 0))
                return fail(current, QStringLiteral("%1 is offline: %2 has no working cable.").arg(d.name, i.name));
            outPort = 0;
            if (sameNetwork(*i.ip, to, i.prefix)) {
                if (Interface target{{}, {}, to, i.prefix}; !target.usable())
                    return fail(current, QStringLiteral("No device can answer: %1.").arg(target.problem()));
                add(Step::Kind::Decision, current,
                    QStringLiteral("%1 sees that %2 is in its own network %3, so it sends directly.")
                        .arg(d.name, ipText(to), networkText(*i.ip, i.prefix)));
            } else {
                if (!d.gateway)
                    return fail(current, QStringLiteral("%1 cannot reach other networks: %2 is outside %3 and no "
                                                        "default gateway is set (Network is unreachable).")
                                             .arg(d.name, ipText(to), networkText(*i.ip, i.prefix)));
                if (!sameNetwork(*i.ip, *d.gateway, i.prefix))
                    return fail(current, QStringLiteral("The default gateway %1 of %2 is outside its own network %3, "
                                                        "so it can never be reached.")
                                             .arg(ipText(*d.gateway), d.name, networkText(*i.ip, i.prefix)));
                next = *d.gateway;
                add(Step::Kind::Decision, current,
                    QStringLiteral("%1 sees that %2 is outside its own network %3, so it uses its default gateway %4.")
                        .arg(d.name, ipText(to), networkText(*i.ip, i.prefix), ipText(next)));
            }
        }
        const Interface &out = d.ports.at(outPort);
        if (!source)
            source = out.ip;

        // Find the neighbour's MAC address, then send the frame through the switches.
        const Segment segment = broadcastDomain(net, current, outPort);
        const Endpoint *neighbour = nullptr;
        for (const Endpoint &e : segment.endpoints) {
            const Device *n = net.device(e.device);
            if (n->ports.at(e.port).usable() && n->ports.at(e.port).ip == next && !neighbour)
                neighbour = &e;
        }
        if (m_arp.value(current).contains(next) && neighbour) {
            add(Step::Kind::Decision, current,
                QStringLiteral("%1 already knows the MAC address of %2 from its ARP table.").arg(d.name, ipText(next)));
        } else {
            for (const Endpoint &s : segment.switches)
                m_mac[s.device].insert(out.mac, s.port); // every switch learns where the sender is
            add(Step::Kind::Broadcast, current,
                QStringLiteral("%1 asks everyone in its network by ARP broadcast: who has %2?").arg(d.name, ipText(next)),
                segment.hops);
            if (!neighbour) {
                QString hint = QStringLiteral("No device in this workspace has that address.");
                for (const Device &x : net.devices()) {
                    for (const Interface &i : x.ports) {
                        if (i.ip == next)
                            hint = i.usable() ? QStringLiteral("%1 has that address, but is not connected to the same network segment.").arg(x.name)
                                              : QStringLiteral("%1 is set to that address, but it cannot be used: %2.").arg(x.name, i.problem());
                    }
                }
                return fail(current, QStringLiteral("Nobody answers for %1 (Destination Host Unreachable). %2")
                                         .arg(ipText(next), hint));
            }
            const Device *n = net.device(neighbour->device);
            const Interface &port = n->ports.at(neighbour->port);
            QList<Hop> back;
            for (const Hop &h : neighbour->path) {
                back.prepend(Hop{h.link, h.to, h.from});
                if (net.device(h.from)->type == DeviceType::Switch)
                    m_mac[h.from].insert(port.mac, net.link(h.link)->portOf(h.from));
            }
            m_arp[current].insert(next, port.mac);
            m_arp[neighbour->device].insert(*out.ip, out.mac);
            add(Step::Kind::Frame, neighbour->device,
                QStringLiteral("%1 answers: %2 is at %3.").arg(n->name, ipText(next), port.mac), back);
        }

        const Device *n = net.device(neighbour->device);
        QStringList through;
        for (const Hop &h : neighbour->path) {
            const Device *from = net.device(h.from);
            if (from->type == DeviceType::Switch)
                through << QStringLiteral("%1 (out of %2)").arg(from->name, from->ports.at(net.link(h.link)->portOf(h.from)).name);
        }
        add(Step::Kind::Frame, current,
            through.isEmpty()
                ? QStringLiteral("%1 sends the %2 over the cable to %3.").arg(d.name, what, n->name)
                : QStringLiteral("%1 sends the %2 to %3. The MAC table gives the way through %4.")
                      .arg(d.name, what, n->name, through.join(QStringLiteral(", "))),
            neighbour->path);
        current = neighbour->device;
    }
}

bool Simulator::lookUp(const Network &net, int from, const QString &name, Ip &address, PingResult &result,
                       QString &failure)
{
    const Device &d = *net.device(from);
    const auto fail = [&](int device, const QString &text) {
        result.steps << Step{Step::Kind::Failure, device, text, {}, false};
        failure = text;
        return false;
    };
    if (!d.dns)
        return fail(from, QStringLiteral("%1 cannot look up the name “%2”: no DNS server is set. Use an IP "
                                         "address instead, or set a DNS server.").arg(d.name, name));
    std::optional<Ip> source;
    const int server = carry(net, from, source, *d.dns, QStringLiteral("DNS query for %1").arg(name), false, result, failure);
    if (!server) {
        failure = QStringLiteral("The DNS server %1 could not be reached. %2").arg(ipText(*d.dns), failure);
        return false;
    }
    const Device &s = *net.device(server);
    if (!s.dnsServer)
        return fail(server, QStringLiteral("%1 received the question, but it does not run a DNS service.").arg(s.name));
    const Device *wanted = net.deviceByName(name);
    std::optional<Ip> found;
    if (wanted) {
        for (const Interface &i : wanted->ports) {
            if (i.usable() && !found)
                found = i.ip;
        }
    }
    result.steps << Step{Step::Kind::Decision, server,
                         found ? QStringLiteral("%1 knows the name: %2 is %3.").arg(s.name, wanted->name, ipText(*found))
                               : wanted ? QStringLiteral("%1 finds no address for “%2”: that device has none that can be used.").arg(s.name, wanted->name)
                                        : QStringLiteral("%1 does not know the name “%2”.").arg(s.name, name), {}, false};
    std::optional<Ip> serverIp = *d.dns;
    if (!carry(net, server, serverIp, *source, QStringLiteral("DNS answer"), true, result, failure)) {
        failure = QStringLiteral("The DNS answer could not get back. %1").arg(failure);
        return false;
    }
    if (!found)
        return fail(from, wanted ? QStringLiteral("%1 exists, but has no usable IP address, so the DNS server has nothing to answer.").arg(wanted->name)
                                 : QStringLiteral("The name “%1” does not exist in this workspace.").arg(name));
    address = *found;
    return true;
}

PingResult Simulator::ping(const Network &net, int from, const QString &target)
{
    PingResult r;
    const Device *d = net.device(from);
    const QString t = target.trimmed();
    if (!d || d->type == DeviceType::Switch) {
        r.summary = QStringLiteral("Choose a PC, laptop, server or router to send from.");
        return r;
    }
    if (t.isEmpty()) {
        r.summary = QStringLiteral("Enter the address or name to ping.");
        return r;
    }
    Ip address = 0;
    QString failure;
    if (const auto ip = parseIp(t)) {
        address = *ip;
        if ((address >> 24) == 0 || (address >> 24) == 127 || (address >> 24) >= 224) {
            r.summary = QStringLiteral("%1 is a reserved address. Ping the address of a device.").arg(t);
            return r;
        }
    } else if (!lookUp(net, from, t, address, r, failure)) {
        r.summary = QStringLiteral("Failed: %1").arg(failure);
        return r;
    }

    std::optional<Ip> source;
    const qsizetype first = r.steps.size(); // before it: the question to the DNS server
    const int destination = carry(net, from, source, address, QStringLiteral("echo request"), false, r, failure);
    if (!destination) {
        r.summary = QStringLiteral("Failed: %1").arg(failure);
        return r;
    }
    if (destination == from) {
        r.ok = true;
        r.summary = QStringLiteral("%1 answered itself; nothing was sent over a cable.").arg(d->name);
        return r;
    }
    std::optional<Ip> replySource = address;
    if (!carry(net, destination, replySource, *source, QStringLiteral("echo reply"), true, r, failure)) {
        r.summary = QStringLiteral("Failed (Request timed out): the request reached %1, but the reply could not get back. %2")
                        .arg(net.device(destination)->name, failure);
        return r;
    }
    QStringList routers;
    for (const Step &s : r.steps.mid(first)) {
        const Device *at = net.device(s.device);
        if (s.kind == Step::Kind::Decision && at->type == DeviceType::Router && !s.returning && s.device != from && !routers.contains(at->name))
            routers << at->name;
    }
    r.ok = true;
    r.summary = QStringLiteral("%1 answered %2%3.")
                    .arg(net.device(destination)->name, d->name,
                         routers.isEmpty() ? QStringLiteral(", without a router in between")
                                           : QStringLiteral(" through %1").arg(routers.join(QStringLiteral(", "))));
    return r;
}

// ---- Troubleshooting ---------------------------------------------------------------

QList<Problem> Simulator::check(const Network &net)
{
    using S = Problem::Severity;
    QList<Problem> list;
    const auto owned = [&net](Ip ip) {
        for (const Device &d : net.devices()) {
            for (const Interface &i : d.ports) {
                if (i.usable() && *i.ip == ip)
                    return true;
            }
        }
        return false;
    };
    const auto joined = [&net](int a, int b) { // by cables that are switched on
        QList<int> found{a};
        for (int n = 0; n < found.size(); ++n) {
            for (const Link &l : net.links()) {
                if (l.up && l.touches(found.at(n)) && !found.contains(l.other(found.at(n))))
                    found << l.other(found.at(n));
            }
        }
        return found.contains(b);
    };
    QSet<QString> seenSegments;
    bool loopReported = false;

    for (const Device &d : net.devices()) {
        const auto add = [&](S severity, const QString &text) { list << Problem{severity, d.id, text}; };
        if (d.type == DeviceType::Switch) {
            for (int p = 0; p < d.ports.size() && !loopReported; ++p) {
                if (broadcastDomain(net, d.id, p).loop) {
                    list << Problem{S::Note, d.id,
                                    QStringLiteral("The switches around %1 are connected in a loop. Real switches need the "
                                                   "spanning tree protocol for this; the simulator just uses the shortest way.")
                                        .arg(d.name)};
                    loopReported = true;
                }
            }
            continue;
        }

        for (int p = 0; p < d.ports.size(); ++p) {
            const Interface &i = d.ports.at(p);
            if (!i.ip)
                continue;
            if (!i.usable()) {
                add(S::Error, QStringLiteral("%1 %2: %3.").arg(d.name, i.name, i.problem()));
                continue;
            }
            for (int q = 0; q < p; ++q) {
                const Interface &j = d.ports.at(q);
                if (j.usable() && sameNetwork(*i.ip, *j.ip, qMin(i.prefix, j.prefix)))
                    add(S::Error, QStringLiteral("%1: %2 and %3 are in overlapping networks. Each router port needs its own network.")
                                      .arg(d.name, j.name, i.name));
            }
            if (!portWorks(net, d, p))
                continue;

            // Others on the same segment.
            const Segment segment = broadcastDomain(net, d.id, p);
            QStringList segmentKey{QStringLiteral("%1:%2").arg(d.id).arg(p)};
            QString different;
            int differentFrom = 0;
            for (const Endpoint &e : segment.endpoints) {
                const Device *o = net.device(e.device);
                const Interface &j = o->ports.at(e.port);
                segmentKey << QStringLiteral("%1:%2").arg(e.device).arg(e.port);
                if (!j.usable())
                    continue;
                if (j.ip == i.ip && (o->id > d.id || (o->id == d.id && e.port > p)))
                    list << Problem{S::Error, o->id, QStringLiteral("%1 and %2 both use %3. An address may exist only once.")
                                                         .arg(d.name, o->name, ipText(*i.ip)), d.id};
                else if (different.isEmpty() && (i.prefix != j.prefix || !sameNetwork(*i.ip, *j.ip, i.prefix))) {
                    differentFrom = o->id;
                    different = QStringLiteral("%1 (%2) and %3 (%4) are on the same cable or switch, but in different networks.")
                                    .arg(d.name, networkText(*i.ip, i.prefix), o->name, networkText(*j.ip, j.prefix));
                }
            }
            segmentKey.sort();
            const QString key = segmentKey.join(QLatin1Char(' '));
            if (!different.isEmpty() && !seenSegments.contains(key)) {
                list << Problem{S::Warning, d.id, different, differentFrom};
                seenSegments.insert(key); // once per segment is enough
            }
        }

        if (d.type == DeviceType::Router) {
            for (const Route &r : d.routes) {
                bool reachable = false;
                for (const Interface &i : d.ports)
                    reachable |= i.usable() && sameNetwork(*i.ip, r.nextHop, i.prefix);
                if (!reachable)
                    add(S::Error, QStringLiteral("%1: the next hop %2 is not in any network of this router, so the route is not used.")
                                      .arg(d.name, ipText(r.nextHop)));
                else if (!owned(r.nextHop))
                    add(S::Warning, QStringLiteral("%1: nobody has the next hop %2, so the route to %3 leads nowhere.")
                                        .arg(d.name, ipText(r.nextHop), networkText(r.network, r.prefix)));
            }
            bool works = false;
            for (int p = 0; p < d.ports.size(); ++p) {
                const Link *cable = net.linkAt(d.id, p);
                works |= d.ports.at(p).usable() && portWorks(net, d, p);
                if (d.ports.at(p).usable() && cable && !cable->up)
                    add(S::Warning, QStringLiteral("%1 %2: its cable is switched off.").arg(d.name, d.ports.at(p).name));
            }
            // Networks with end devices that are joined to this router by cables,
            // but that it does not know a way to.
            QStringList unknown;
            for (const Device &o : net.devices()) {
                if (!works || !o.isHost() || !o.ports.first().usable() || !joined(d.id, o.id))
                    continue;
                const Ip ip = *o.ports.first().ip;
                bool knows = false;
                for (const Interface &i : d.ports)
                    knows |= i.usable() && sameNetwork(*i.ip, ip, i.prefix);
                for (const Route &r : d.routes)
                    knows |= sameNetwork(r.network, ip, r.prefix);
                const QString network = networkText(ip, o.ports.first().prefix);
                if (!knows && !unknown.contains(network))
                    unknown << network;
            }
            for (const QString &network : std::as_const(unknown))
                add(S::Warning, QStringLiteral("%1 has no route to %2, so it cannot pass anything on to it.").arg(d.name, network));
            continue;
        }

        const Interface &i = d.ports.first();
        const Link *l = net.linkAt(d.id, 0);
        if (!i.ip)
            add(S::Warning, QStringLiteral("%1 has no IP address.").arg(d.name));
        if (!l)
            add(S::Warning, QStringLiteral("%1 is not connected to anything.").arg(d.name));
        else if (!l->up)
            add(S::Warning, QStringLiteral("%1 is offline: its cable is switched off.").arg(d.name));
        if (!i.usable())
            continue;
        if (!d.gateway) {
            add(S::Note, QStringLiteral("%1 has no default gateway, so it reaches only %2.")
                             .arg(d.name, networkText(*i.ip, i.prefix)));
        } else if (!sameNetwork(*i.ip, *d.gateway, i.prefix)) {
            add(S::Error, QStringLiteral("%1: the default gateway %2 is outside its network %3.")
                              .arg(d.name, ipText(*d.gateway), networkText(*i.ip, i.prefix)));
        } else if (portWorks(net, d, 0)) {
            bool router = false;
            for (const Endpoint &e : broadcastDomain(net, d.id, 0).endpoints) {
                const Device *o = net.device(e.device);
                router |= o->type == DeviceType::Router && o->ports.at(e.port).usable() && o->ports.at(e.port).ip == d.gateway;
            }
            if (!router)
                add(S::Error, QStringLiteral("%1: no router in its network has the default gateway address %2.")
                                  .arg(d.name, ipText(*d.gateway)));
        }
        if (d.dns) {
            bool service = false;
            for (const Device &o : net.devices())
                service |= o.dnsServer && o.ports.first().usable() && o.ports.first().ip == d.dns;
            if (!service)
                add(S::Warning, QStringLiteral("%1: no server with a DNS service has the address %2.").arg(d.name, ipText(*d.dns)));
        }
    }
    std::stable_sort(list.begin(), list.end(), [](const Problem &a, const Problem &b) { return a.severity < b.severity; });
    return list;
}

} // namespace Topo
