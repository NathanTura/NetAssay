#pragma once

#include <QJsonObject>
#include <QList>
#include <QPointF>
#include <QString>
#include <optional>

// The SIMULATED network of the Topology page: devices, cables and their settings.
// Plain data without any user interface. Nothing here touches a real network.
namespace Topo {

using Ip = quint32; // an IPv4 address in host byte order

std::optional<Ip> parseIp(const QString &text);
QString ipText(Ip ip);
// Accepts 255.255.255.0, /24 and 24. A mask with gaps (255.0.255.0) is refused.
std::optional<int> parseMask(const QString &text);
QString maskText(int prefix);
constexpr Ip maskOf(int prefix) { return prefix <= 0 ? 0u : 0xFFFFFFFFu << (32 - prefix); }
constexpr bool sameNetwork(Ip a, Ip b, int prefix) { return (a & maskOf(prefix)) == (b & maskOf(prefix)); }
QString networkText(Ip ip, int prefix); // "192.168.1.0/24"

enum class DeviceType { Pc, Laptop, Server, Switch, Router };
QString typeName(DeviceType type);

struct Interface
{
    QString name; // eth0, g0/1, f0/3
    QString mac;
    std::optional<Ip> ip;
    int prefix = 24;

    // Why this address cannot be used (network address, broadcast ...), or empty.
    QString problem() const;
    bool usable() const { return ip && problem().isEmpty(); }
};

struct Route
{
    Ip network = 0;
    int prefix = 0;
    Ip nextHop = 0;
};

// One route per line: "10.0.2.0/24 via 10.0.1.2". On error returns nullopt and says which line.
std::optional<QList<Route>> parseRoutes(const QString &text, QString *error);
QString routesText(const QList<Route> &routes);

struct Device
{
    int id = 0;
    DeviceType type = DeviceType::Pc;
    QString name;
    QPointF pos;
    QList<Interface> ports;
    std::optional<Ip> gateway; // PC, laptop, server
    std::optional<Ip> dns;     // PC, laptop, server
    bool dnsServer = false;    // server only: answers with the addresses of all devices by name
    QList<Route> routes;       // router only

    bool isHost() const { return type != DeviceType::Switch && type != DeviceType::Router; }
};

struct Link
{
    int id = 0;
    int a = 0, portA = 0;
    int b = 0, portB = 0;
    bool up = true;

    bool touches(int device) const { return a == device || b == device; }
    int other(int device) const { return a == device ? b : a; }
    int portOf(int device) const { return a == device ? portA : portB; }
};

class Network
{
public:
    static constexpr int kMaxDevices = 100;

    const QList<Device> &devices() const { return m_devices; }
    const QList<Link> &links() const { return m_links; }
    const Device *device(int id) const;
    Device *device(int id);
    const Device *deviceByName(const QString &name) const; // ignores case
    const Link *link(int id) const;
    const Link *linkAt(int device, int port) const;

    int addDevice(DeviceType type, const QPointF &pos); // the new id, or 0 when full
    void removeDevice(int id); // and its cables
    QString rename(int id, const QString &name); // a problem, or empty
    // Uses the first free port at both ends. Returns a problem, or empty.
    QString connectDevices(int a, int b);
    void removeLink(int id);
    void setLinkUp(int id, bool up);

    QJsonObject toJson() const;
    static std::optional<Network> fromJson(const QJsonObject &json, QString *error);

private:
    QList<Device> m_devices;
    QList<Link> m_links;
    int m_nextId = 1;
};

// Ready-made networks for learning.
struct Example
{
    QString title;
    Network network;
};
QList<Example> examples();

} // namespace Topo
