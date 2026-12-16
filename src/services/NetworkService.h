#pragma once

#include "core/WslRunner.h"

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <optional>

// Parsed output of backend/network/interfaces.sh.

struct Ipv4Address
{
    QString address;
    int prefix = 0;
    QString cidr;      // "172.18.151.254/20"
    QString netmask;   // "255.255.240.0"
    QString network;   // "172.18.144.0/20"
    QString broadcast; // "172.18.159.255"
    qint64 usableHosts = 0;
    QString scope;
};

struct Ipv6Address
{
    QString address;
    int prefix = 0;
    QString cidr;
    QString scope; // "global", "link", "host"
};

struct InterfaceStats
{
    qint64 rxBytes = 0, rxPackets = 0, rxErrors = 0, rxDropped = 0;
    qint64 txBytes = 0, txPackets = 0, txErrors = 0, txDropped = 0;
};

struct NetInterface
{
    QString name;
    int index = 0;
    QString mac;
    QString linkType;
    int mtu = 0;
    QString operstate; // kernel value, verbatim: UP, DOWN, UNKNOWN, ...
    QStringList flags;
    bool adminUp = false;
    bool carrier = false;
    QList<Ipv4Address> ipv4;
    QList<Ipv6Address> ipv6;
    std::optional<InterfaceStats> stats;

    // Filled by computeRates() from two real samples; empty until then.
    std::optional<double> rxBitsPerSecond;
    std::optional<double> txBitsPerSecond;
};

// The average rate between two counter readings.
struct TrafficSample
{
    QDateTime time;
    double rxBitsPerSecond = 0;
    double txBitsPerSecond = 0;
};

struct Route
{
    QString family; // "ipv4" or "ipv6"
    QString dst;
    QString gateway;
    QString dev;
    QString protocol;
    QString scope;
    QString prefsrc;
    int metric = -1; // -1 = not reported
};

struct NetworkSnapshot
{
    QString envelopeStatus;
    QDateTime collectedAt;   // UTC, second resolution (envelope)
    double sampledAtEpoch = 0; // seconds since 1970 with nanoseconds (for rates)
    QStringList sources;
    QStringList errors;

    QList<NetInterface> interfaces;
    QList<Route> routes;

    QString gateway4, gateway4Dev; // empty = no IPv4 default route
    QString gateway6, gateway6Dev;

    bool dnsKnown = false;
    QStringList nameservers;
    QStringList searchDomains;
    QStringList dnsOptions;
    bool dnsGeneratedByWsl = false;

    // Seconds between the previous sample and this one, when rates were computed.
    std::optional<double> rateIntervalSeconds;

    static std::optional<NetworkSnapshot> fromEnvelope(const QJsonObject &envelope, QString *error);
    const NetInterface *find(const QString &name) const;
};

// Fills rx/txBitsPerSecond in `current` from the counters of `previous`.
// No rate is produced when the interval is not positive or a counter went
// backwards (interface reset): that rate is simply not known.
void computeRates(NetworkSnapshot &current, const NetworkSnapshot &previous);

namespace NetFormat {
QString bytes(qint64 bytes);           // "43.1 KB" (decimal, 1 KB = 1000 B) + exact in tooltip
QString bitRate(double bitsPerSecond); // "12.4 kbit/s" (decimal SI units)
} // namespace NetFormat

struct ExternalAddress
{
    QString ip;
    QString country; // two letters; empty when the server does not know it
    QDateTime collectedAt;

    static std::optional<ExternalAddress> fromEnvelope(const QJsonObject &envelope);
};

class NetworkService : public QObject
{
    Q_OBJECT

public:
    explicit NetworkService(WslRunner *runner, QObject *parent = nullptr);

    void refresh();
    // The address the internet sees. Asks one outside server, so only at start-up
    // and when the user refreshes, never in the live updates.
    void checkExternalAddress();
    bool isRefreshing() const { return m_refreshing; }
    const std::optional<NetworkSnapshot> &last() const { return m_last; }

    // Rates of each interface since the app was started, oldest first.
    const QHash<QString, QList<TrafficSample>> &traffic() const { return m_traffic; }
    // Adds the rates of a snapshot (public for tests).
    void remember(const NetworkSnapshot &snapshot);

    static constexpr int kTimeoutMs = 20000;
    static constexpr int kHistory = 160;      // samples kept per interface: five minutes at one every 2 s
    static constexpr int kMaxGapSeconds = 15; // older neighbours say nothing about "now"

signals:
    void refreshStarted();
    void refreshed(const NetworkSnapshot &snapshot, const ScriptResult &result);
    void refreshFailed(const ScriptResult &result);
    void externalAddressStarted();
    void externalAddressKnown(const ExternalAddress &address);
    void externalAddressFailed(const ScriptResult &result);

private:
    WslRunner *m_runner;
    bool m_refreshing = false;
    bool m_askingExternal = false;
    std::optional<NetworkSnapshot> m_last;
    QHash<QString, QList<TrafficSample>> m_traffic;
};
