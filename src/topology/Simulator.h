#pragma once

#include "topology/Network.h"

#include <QHash>
#include <QMap>

// The educational simulation engine. It follows the rules real devices follow
// (subnet decision, ARP, switch MAC tables, longest-prefix routing, a separate
// way back), but only inside the workspace. It reports no times, because a
// simulation has none to measure.
//
// Left out on purpose: IPv6, VLANs, NAT, firewalls, DHCP, routing protocols
// and the spanning tree protocol.
namespace Topo {

// The packet crossing one cable.
struct Hop
{
    int link = 0;
    int from = 0;
    int to = 0;
};

struct Step
{
    enum class Kind { Decision, Broadcast, Frame, Delivered, Failure };
    Kind kind = Kind::Decision;
    int device = 0;  // where it happens
    QString text;
    QList<Hop> hops; // cables crossed, in order (for a broadcast: every cable reached)
    bool returning = false; // part of an answer on its way back
};

struct PingResult
{
    bool ok = false;
    QString summary;
    QList<Step> steps;
};

struct Problem
{
    enum class Severity { Error, Warning, Note };
    Severity severity = Severity::Warning;
    int device = 0; // 0: about the whole network
    QString text;
    int other = 0;  // the second device of a conflict
};

class Simulator
{
public:
    // target: an IPv4 address, or a name to be looked up with the sender's DNS server.
    PingResult ping(const Network &net, int from, const QString &target);

    // Forgets what devices learned. Call after every change of the network.
    void reset();

    // What a switch has learned: MAC address -> port index.
    QMap<QString, int> macTable(int switchId) const { return m_mac.value(switchId); }
    // What a device has learned with ARP: IP address -> MAC address.
    QMap<Ip, QString> arpTable(int deviceId) const { return m_arp.value(deviceId); }

    // Settings that will not work, or are unusual. Independent of any ping.
    static QList<Problem> check(const Network &net);

private:
    struct Endpoint // a device port reached through switches
    {
        int device = 0;
        int port = 0;
        QList<Hop> path;
    };
    struct Segment // everything one broadcast reaches
    {
        QList<Endpoint> endpoints;
        QList<Endpoint> switches;
        QList<Hop> hops;
        bool loop = false;
    };
    static Segment broadcastDomain(const Network &net, int device, int port);
    static bool portWorks(const Network &net, const Device &d, int port);

    // Carries one packet from a device to the owner of the address `to`.
    // Returns that device's id, or 0 with `failure` set. `source` is filled with
    // the sender's address when it is not set yet.
    int carry(const Network &net, int start, std::optional<Ip> &source, Ip to, const QString &what, bool returning,
              PingResult &result, QString &failure);
    bool lookUp(const Network &net, int from, const QString &name, Ip &address, PingResult &result, QString &failure);

    QHash<int, QMap<QString, int>> m_mac;
    QHash<int, QMap<Ip, QString>> m_arp;
};

} // namespace Topo
