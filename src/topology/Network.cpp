#include "topology/Network.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

namespace Topo {

// ---- Addresses ------------------------------------------------------------------

std::optional<Ip> parseIp(const QString &text)
{
    const QStringList parts = text.trimmed().split(QLatin1Char('.'));
    if (parts.size() != 4)
        return std::nullopt;
    Ip ip = 0;
    for (const QString &p : parts) {
        if (p.isEmpty() || p.size() > 3 || (p.size() > 1 && p.startsWith(QLatin1Char('0'))))
            return std::nullopt;
        for (const QChar c : p) {
            if (c < QLatin1Char('0') || c > QLatin1Char('9'))
                return std::nullopt;
        }
        const int n = p.toInt();
        if (n > 255)
            return std::nullopt;
        ip = (ip << 8) | Ip(n);
    }
    return ip;
}

QString ipText(Ip ip)
{
    return QStringLiteral("%1.%2.%3.%4").arg(ip >> 24).arg((ip >> 16) & 255).arg((ip >> 8) & 255).arg(ip & 255);
}

std::optional<int> parseMask(const QString &text)
{
    QString t = text.trimmed();
    if (t.contains(QLatin1Char('.'))) {
        const auto mask = parseIp(t);
        if (!mask)
            return std::nullopt;
        for (int p = 0; p <= 32; ++p) {
            if (maskOf(p) == *mask)
                return p;
        }
        return std::nullopt;
    }
    if (t.startsWith(QLatin1Char('/')))
        t.remove(0, 1);
    static const QRegularExpression digits(QStringLiteral("^[0-9]{1,2}$"));
    if (!digits.match(t).hasMatch() || t.toInt() > 32)
        return std::nullopt;
    return t.toInt();
}

QString maskText(int prefix) { return ipText(maskOf(prefix)); }

QString networkText(Ip ip, int prefix)
{
    return QStringLiteral("%1/%2").arg(ipText(ip & maskOf(prefix))).arg(prefix);
}

QString typeName(DeviceType type)
{
    switch (type) {
    case DeviceType::Pc:     return QStringLiteral("PC");
    case DeviceType::Laptop: return QStringLiteral("Laptop");
    case DeviceType::Server: return QStringLiteral("Server");
    case DeviceType::Switch: return QStringLiteral("Switch");
    case DeviceType::Router: return QStringLiteral("Router");
    }
    return {};
}

QString Interface::problem() const
{
    if (!ip)
        return {};
    const int first = int(*ip >> 24);
    if (first == 0 || first == 127 || first >= 224)
        return QStringLiteral("%1 is reserved and cannot be given to a device").arg(ipText(*ip));
    if (prefix < 1)
        return QStringLiteral("the subnet mask %1 leaves no network part").arg(maskText(prefix));
    if (prefix <= 30) {
        const Ip host = *ip & ~maskOf(prefix);
        if (host == 0)
            return QStringLiteral("%1 is the address of the network %2 itself, not of a device")
                .arg(ipText(*ip), networkText(*ip, prefix));
        if (host == ~maskOf(prefix))
            return QStringLiteral("%1 is the broadcast address of %2").arg(ipText(*ip), networkText(*ip, prefix));
    }
    return {};
}

std::optional<QList<Route>> parseRoutes(const QString &text, QString *error)
{
    static const QRegularExpression form(QStringLiteral("^(\\S+?)(?:/(\\d{1,2}))?\\s+via\\s+(\\S+)$"),
                                         QRegularExpression::CaseInsensitiveOption);
    QList<Route> routes;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines.at(i).trimmed();
        if (line.isEmpty())
            continue;
        const auto fail = [&](const QString &why) {
            if (error)
                *error = QStringLiteral("Route line %1: %2").arg(i + 1).arg(why);
            return std::nullopt;
        };
        const QRegularExpressionMatch m = form.match(line);
        if (!m.hasMatch())
            return fail(QStringLiteral("write it like 10.0.2.0/24 via 10.0.1.2"));
        const bool isDefault = m.captured(1).compare(QLatin1String("default"), Qt::CaseInsensitive) == 0;
        const auto network = isDefault ? std::optional<Ip>(0) : parseIp(m.captured(1));
        const auto prefix = isDefault ? std::optional<int>(0) : parseMask(m.captured(2));
        const auto hop = parseIp(m.captured(3));
        if (!network || !prefix)
            return fail(QStringLiteral("the network must look like 10.0.2.0/24, or be the word default"));
        if (!hop)
            return fail(QStringLiteral("%1 is not an IPv4 address").arg(m.captured(3)));
        if ((*network & ~maskOf(*prefix)) != 0)
            return fail(QStringLiteral("%1 is not a network address; with /%2 it would be %3")
                            .arg(ipText(*network)).arg(*prefix).arg(networkText(*network, *prefix)));
        routes << Route{*network, *prefix, *hop};
    }
    return routes;
}

QString routesText(const QList<Route> &routes)
{
    QStringList lines;
    for (const Route &r : routes)
        lines << QStringLiteral("%1 via %2").arg(r.prefix == 0 ? QStringLiteral("default")
                                                               : networkText(r.network, r.prefix),
                                                 ipText(r.nextHop));
    return lines.join(QLatin1Char('\n'));
}

// ---- Network ---------------------------------------------------------------------

namespace {

struct TypeInfo
{
    DeviceType type;
    const char *key;
    const char *namePrefix;
    const char *portPattern;
    int ports;
    int firstPort;
};
const TypeInfo kTypes[] = {
    {DeviceType::Pc, "pc", "PC", "eth%1", 1, 0},
    {DeviceType::Laptop, "laptop", "Laptop", "eth%1", 1, 0},
    {DeviceType::Server, "server", "Server", "eth%1", 1, 0},
    {DeviceType::Switch, "switch", "SW", "f0/%1", 8, 1},
    {DeviceType::Router, "router", "R", "g0/%1", 4, 0},
};
const TypeInfo &infoOf(DeviceType type) { return kTypes[int(type)]; }

QList<Interface> makePorts(DeviceType type, int id)
{
    const TypeInfo &info = infoOf(type);
    QList<Interface> ports;
    for (int i = 0; i < info.ports; ++i) {
        Interface p;
        p.name = QString::fromLatin1(info.portPattern).arg(i + info.firstPort);
        // 02: the "locally administered" range, never used by a real network card.
        p.mac = QStringLiteral("02:00:00:%1:%2:%3")
                    .arg((id >> 8) & 255, 2, 16, QLatin1Char('0'))
                    .arg(id & 255, 2, 16, QLatin1Char('0'))
                    .arg(i, 2, 16, QLatin1Char('0'));
        ports << p;
    }
    return ports;
}

} // namespace

const Device *Network::device(int id) const
{
    for (const Device &d : m_devices) {
        if (d.id == id)
            return &d;
    }
    return nullptr;
}

Device *Network::device(int id)
{
    m_devices.detach(); // a copy of this network must not change with it
    return const_cast<Device *>(std::as_const(*this).device(id));
}

const Device *Network::deviceByName(const QString &name) const
{
    for (const Device &d : m_devices) {
        if (d.name.compare(name, Qt::CaseInsensitive) == 0)
            return &d;
    }
    return nullptr;
}

const Link *Network::link(int id) const
{
    for (const Link &l : m_links) {
        if (l.id == id)
            return &l;
    }
    return nullptr;
}

const Link *Network::linkAt(int device, int port) const
{
    for (const Link &l : m_links) {
        if ((l.a == device && l.portA == port) || (l.b == device && l.portB == port))
            return &l;
    }
    return nullptr;
}

int Network::addDevice(DeviceType type, const QPointF &pos)
{
    if (m_devices.size() >= kMaxDevices)
        return 0;
    Device d;
    d.id = m_nextId++;
    d.type = type;
    d.pos = pos;
    d.ports = makePorts(type, d.id);
    for (int n = 1; d.name.isEmpty(); ++n) {
        const QString candidate = QString::fromLatin1(infoOf(type).namePrefix) + QString::number(n);
        if (!deviceByName(candidate))
            d.name = candidate;
    }
    m_devices << d;
    return d.id;
}

void Network::removeDevice(int id)
{
    m_links.removeIf([id](const Link &l) { return l.touches(id); });
    m_devices.removeIf([id](const Device &d) { return d.id == id; });
}

QString Network::rename(int id, const QString &name)
{
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9](?:[A-Za-z0-9-]{0,18}[A-Za-z0-9])?$"));
    Device *d = device(id);
    if (!d)
        return QStringLiteral("The device no longer exists.");
    if (!valid.match(name).hasMatch())
        return QStringLiteral("A name has 1 to 20 letters, digits or hyphens, for example PC1.");
    static const QRegularExpression letter(QStringLiteral("[A-Za-z]"));
    if (!name.contains(letter))
        return QStringLiteral("A name needs at least one letter, so it cannot be mistaken for an address.");
    const Device *same = deviceByName(name);
    if (same && same->id != id)
        return QStringLiteral("Another device is already called %1.").arg(same->name);
    d->name = name;
    return {};
}

QString Network::connectDevices(int a, int b)
{
    if (!device(a) || !device(b))
        return QStringLiteral("The device no longer exists.");
    if (a == b)
        return QStringLiteral("A cable needs two different devices.");
    const auto freePort = [this](int id) {
        const Device *d = device(id);
        for (int p = 0; p < d->ports.size(); ++p) {
            if (!linkAt(id, p))
                return p;
        }
        return -1;
    };
    const int pa = freePort(a);
    const int pb = freePort(b);
    for (const auto &[id, port] : {std::pair{a, pa}, std::pair{b, pb}}) {
        if (port >= 0)
            continue;
        const Device *d = device(id);
        return d->isHost() ? QStringLiteral("%1 has one network port and it is already in use. Connect it through a switch.").arg(d->name)
                           : QStringLiteral("All %1 ports of %2 are in use.").arg(d->ports.size()).arg(d->name);
    }
    m_links << Link{m_nextId++, a, pa, b, pb, true};
    return {};
}

void Network::removeLink(int id)
{
    m_links.removeIf([id](const Link &l) { return l.id == id; });
}

void Network::setLinkUp(int id, bool up)
{
    for (Link &l : m_links) {
        if (l.id == id)
            l.up = up;
    }
}

// ---- Files -----------------------------------------------------------------------

QJsonObject Network::toJson() const
{
    const auto address = [](const std::optional<Ip> &ip) { return ip ? QJsonValue(ipText(*ip)) : QJsonValue(); };
    QJsonArray devices;
    for (const Device &d : m_devices) {
        QJsonObject o{{QStringLiteral("id"), d.id},
                      {QStringLiteral("type"), QString::fromLatin1(infoOf(d.type).key)},
                      {QStringLiteral("name"), d.name},
                      {QStringLiteral("x"), d.pos.x()},
                      {QStringLiteral("y"), d.pos.y()}};
        if (d.type != DeviceType::Switch) {
            QJsonArray ports;
            for (const Interface &p : d.ports)
                ports << QJsonObject{{QStringLiteral("ip"), address(p.ip)}, {QStringLiteral("prefix"), p.prefix}};
            o.insert(QStringLiteral("ports"), ports);
        }
        if (d.isHost()) {
            o.insert(QStringLiteral("gateway"), address(d.gateway));
            o.insert(QStringLiteral("dns"), address(d.dns));
        }
        if (d.type == DeviceType::Server)
            o.insert(QStringLiteral("dns_server"), d.dnsServer);
        if (d.type == DeviceType::Router)
            o.insert(QStringLiteral("routes"), routesText(d.routes));
        devices << o;
    }
    QJsonArray links;
    for (const Link &l : m_links)
        links << QJsonObject{{QStringLiteral("a"), l.a}, {QStringLiteral("port_a"), l.portA},
                             {QStringLiteral("b"), l.b}, {QStringLiteral("port_b"), l.portB},
                             {QStringLiteral("up"), l.up}};
    return {{QStringLiteral("format"), QStringLiteral("assay-topology")},
            {QStringLiteral("version"), 1},
            {QStringLiteral("note"), QStringLiteral("Simulated network, not a real one")},
            {QStringLiteral("devices"), devices},
            {QStringLiteral("links"), links}};
}

std::optional<Network> Network::fromJson(const QJsonObject &json, QString *error)
{
    const auto fail = [error](const QString &why) -> std::optional<Network> {
        if (error)
            *error = why;
        return std::nullopt;
    };
    if (json.value(QStringLiteral("format")).toString() != QLatin1String("assay-topology"))
        return fail(QStringLiteral("This is not a NetAssay topology file."));
    if (json.value(QStringLiteral("version")).toInt() != 1)
        return fail(QStringLiteral("This file was made by a newer version of NetAssay."));

    Network net;
    const QJsonArray devices = json.value(QStringLiteral("devices")).toArray();
    if (devices.size() > kMaxDevices)
        return fail(QStringLiteral("The file has more than %1 devices.").arg(kMaxDevices));
    for (const QJsonValue &v : devices) {
        const QJsonObject o = v.toObject();
        Device d;
        d.id = o.value(QStringLiteral("id")).toInt();
        const QString key = o.value(QStringLiteral("type")).toString();
        const TypeInfo *type = nullptr;
        for (const TypeInfo &t : kTypes) {
            if (key == QLatin1String(t.key))
                type = &t;
        }
        if (!type || d.id < 1 || d.id > 1000000 || net.device(d.id))
            return fail(QStringLiteral("The file contains a device that is not valid."));
        d.type = type->type;
        d.pos = {o.value(QStringLiteral("x")).toDouble(), o.value(QStringLiteral("y")).toDouble()};
        d.ports = makePorts(d.type, d.id);
        bool ok = true;
        const auto address = [&ok](const QJsonValue &value) -> std::optional<Ip> {
            if (value.isNull() || value.isUndefined())
                return std::nullopt;
            const auto ip = parseIp(value.toString());
            ok = ok && ip;
            return ip;
        };
        const QJsonArray ports = o.value(QStringLiteral("ports")).toArray();
        for (int i = 0; i < ports.size() && i < d.ports.size() && d.type != DeviceType::Switch; ++i) {
            d.ports[i].ip = address(ports.at(i).toObject().value(QStringLiteral("ip")));
            d.ports[i].prefix = ports.at(i).toObject().value(QStringLiteral("prefix")).toInt(24);
            ok = ok && d.ports[i].prefix >= 0 && d.ports[i].prefix <= 32;
        }
        if (d.isHost()) {
            d.gateway = address(o.value(QStringLiteral("gateway")));
            d.dns = address(o.value(QStringLiteral("dns")));
        }
        d.dnsServer = d.type == DeviceType::Server && o.value(QStringLiteral("dns_server")).toBool();
        if (d.type == DeviceType::Router) {
            const auto routes = parseRoutes(o.value(QStringLiteral("routes")).toString(), nullptr);
            ok = ok && routes;
            d.routes = routes.value_or(QList<Route>{});
        }
        net.m_devices << d;
        const QString name = o.value(QStringLiteral("name")).toString();
        if (!ok || !net.rename(d.id, name).isEmpty())
            return fail(QStringLiteral("The settings of device “%1” are not valid.").arg(name.left(30)));
        net.m_nextId = qMax(net.m_nextId, d.id + 1);
    }
    for (const QJsonValue &v : json.value(QStringLiteral("links")).toArray()) {
        const QJsonObject o = v.toObject();
        Link l;
        l.a = o.value(QStringLiteral("a")).toInt();
        l.b = o.value(QStringLiteral("b")).toInt();
        l.portA = o.value(QStringLiteral("port_a")).toInt(-1);
        l.portB = o.value(QStringLiteral("port_b")).toInt(-1);
        l.up = o.value(QStringLiteral("up")).toBool(true);
        const Device *a = net.device(l.a);
        const Device *b = net.device(l.b);
        if (!a || !b || l.a == l.b || l.portA < 0 || l.portA >= a->ports.size() || l.portB < 0
            || l.portB >= b->ports.size() || net.linkAt(l.a, l.portA) || net.linkAt(l.b, l.portB))
            return fail(QStringLiteral("The file contains a cable that is not valid."));
        l.id = net.m_nextId++;
        net.m_links << l;
    }
    return net;
}

// ---- Examples ----------------------------------------------------------------------

namespace {

int addHost(Network &n, DeviceType type, QPointF pos, const char *ip, const char *gateway, const char *dns)
{
    const int id = n.addDevice(type, pos);
    Device *d = n.device(id);
    d->ports[0].ip = parseIp(QString::fromLatin1(ip));
    d->gateway = parseIp(QString::fromLatin1(gateway));
    d->dns = parseIp(QString::fromLatin1(dns));
    return id;
}

Network officeNetwork()
{
    Network n;
    const char *dns = "192.168.2.53";
    const int pc1 = addHost(n, DeviceType::Pc, {-380, -120}, "192.168.1.10", "192.168.1.1", dns);
    const int laptop = addHost(n, DeviceType::Laptop, {-380, 120}, "192.168.1.11", "192.168.1.1", dns);
    const int sw1 = n.addDevice(DeviceType::Switch, {-200, 0});
    const int r1 = n.addDevice(DeviceType::Router, {0, 0});
    const int sw2 = n.addDevice(DeviceType::Switch, {200, 0});
    const int pc2 = addHost(n, DeviceType::Pc, {380, -120}, "192.168.2.10", "192.168.2.1", dns);
    const int server = addHost(n, DeviceType::Server, {380, 120}, dns, "192.168.2.1", dns);
    n.device(server)->dnsServer = true;
    n.device(r1)->ports[0].ip = parseIp(QStringLiteral("192.168.1.1"));
    n.device(r1)->ports[1].ip = parseIp(QStringLiteral("192.168.2.1"));
    n.connectDevices(pc1, sw1);
    n.connectDevices(laptop, sw1);
    n.connectDevices(sw1, r1);
    n.connectDevices(r1, sw2);
    n.connectDevices(pc2, sw2);
    n.connectDevices(server, sw2);
    return n;
}

Network twoRouters()
{
    Network n;
    const int pc1 = addHost(n, DeviceType::Pc, {-340, 0}, "10.0.1.10", "10.0.1.1", "");
    const int r1 = n.addDevice(DeviceType::Router, {-120, 0});
    const int r2 = n.addDevice(DeviceType::Router, {120, 0});
    const int pc2 = addHost(n, DeviceType::Pc, {340, 0}, "10.0.2.10", "10.0.2.1", "");
    n.connectDevices(pc1, r1); // R1 g0/0
    n.connectDevices(r1, r2);  // R1 g0/1 - R2 g0/0
    n.connectDevices(r2, pc2); // R2 g0/1
    Device *a = n.device(r1);
    a->ports[0].ip = parseIp(QStringLiteral("10.0.1.1"));
    a->ports[1].ip = parseIp(QStringLiteral("10.0.12.1"));
    a->ports[1].prefix = 30;
    a->routes = *parseRoutes(QStringLiteral("10.0.2.0/24 via 10.0.12.2"), nullptr);
    Device *b = n.device(r2);
    b->ports[0].ip = parseIp(QStringLiteral("10.0.12.2"));
    b->ports[0].prefix = 30;
    b->ports[1].ip = parseIp(QStringLiteral("10.0.2.1"));
    b->routes = *parseRoutes(QStringLiteral("10.0.1.0/24 via 10.0.12.1"), nullptr);
    return n;
}

// A home: everything on one switch, and the router as the way to the internet.
Network homeNetwork()
{
    Network n;
    const int sw = n.addDevice(DeviceType::Switch, {-120, 0});
    int y = -170;
    for (const auto &[type, name, ip] : {std::tuple{DeviceType::Pc, "Desktop", "192.168.0.20"}, std::tuple{DeviceType::Laptop, "Laptop", "192.168.0.21"}, std::tuple{DeviceType::Server, "Storage", "192.168.0.30"}}) {
        const int id = addHost(n, type, {-340, double(y)}, ip, "192.168.0.1", "203.0.113.53");
        n.rename(id, QString::fromLatin1(name));
        n.connectDevices(id, sw);
        y += 170;
    }
    const int router = n.addDevice(DeviceType::Router, {90, 0});
    n.rename(router, QStringLiteral("HomeRouter"));
    n.device(router)->ports[0].ip = parseIp(QStringLiteral("192.168.0.1"));
    n.device(router)->ports[1].ip = parseIp(QStringLiteral("203.0.113.1"));
    n.connectDevices(sw, router);
    const int website = addHost(n, DeviceType::Server, {330, 0}, "203.0.113.53", "203.0.113.1", "203.0.113.53");
    n.rename(website, QStringLiteral("Website"));
    n.device(website)->dnsServer = true;
    n.connectDevices(router, website);
    return n;
}

// A school: one router, and a network of its own for each room.
Network schoolNetwork()
{
    Network n;
    const int router = n.addDevice(DeviceType::Router, {0, -190});
    const char *const rooms[] = {"RoomA", "RoomB", "Teachers"};
    for (int room = 0; room < 3; ++room) {
        const QString net = QStringLiteral("10.1.%1.").arg(room + 1);
        const double x = (room - 1) * 290;
        const int sw = n.addDevice(DeviceType::Switch, {x, -20});
        n.rename(sw, QString::fromLatin1(rooms[room]));
        n.device(router)->ports[room].ip = parseIp(net + QStringLiteral("1"));
        n.connectDevices(router, sw);
        for (int i = 0; i < 2; ++i) {
            const bool server = room == 2 && i == 1;
            const int id = addHost(n, server ? DeviceType::Server : DeviceType::Pc, {x + (i ? 75 : -75), 160}, qPrintable(net + QString::number(i ? 11 : 10)), qPrintable(net + QStringLiteral("1")), "10.1.3.11");
            n.device(id)->dnsServer = server;
            n.connectDevices(id, sw);
        }
    }
    return n;
}

// Two offices joined twice: one cable may fail.
Network backupNetwork()
{
    Network n;
    const int left = n.addDevice(DeviceType::Switch, {-160, 40}), right = n.addDevice(DeviceType::Switch, {160, 40}), spare = n.addDevice(DeviceType::Switch, {0, -130});
    n.connectDevices(left, right);
    n.connectDevices(left, spare);
    n.connectDevices(spare, right);
    int last = 10;
    for (const auto &[x, y, sw] : {std::tuple{-360, -60, left}, std::tuple{-360, 140, left}, std::tuple{360, -60, right}, std::tuple{360, 140, right}}) {
        const int id = addHost(n, DeviceType::Pc, {double(x), double(y)}, qPrintable(QStringLiteral("10.9.0.%1").arg(last++)), "", "");
        n.connectDevices(id, sw);
    }
    return n;
}

} // namespace

QList<Example> examples()
{
    Network fault = officeNetwork();
    fault.device(fault.deviceByName(QStringLiteral("PC2"))->id)->gateway = parseIp(QStringLiteral("192.168.2.254"));
    return {{QStringLiteral("Two networks and a router"), officeNetwork()},
            {QStringLiteral("Two routers with static routes"), twoRouters()},
            {QStringLiteral("Find the fault: PC1 cannot ping PC2"), fault},
            {QStringLiteral("Home with internet"), homeNetwork()},
            {QStringLiteral("School with three rooms"), schoolNetwork()},
            {QStringLiteral("Offices with a backup cable"), backupNetwork()}};
}

} // namespace Topo
