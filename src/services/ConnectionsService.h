#pragma once

#include "core/WslRunner.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <optional>

struct SocketProcess
{
    QString name;
    int pid = 0;
};

struct SocketEntry
{
    QString protocol; // tcp / udp
    QString state;    // LISTEN, ESTAB, TIME-WAIT, UNCONN, ...
    QString family;   // ipv4 / ipv6 / any
    int recvQ = 0;
    int sendQ = 0;
    QString localAddress;
    QString localZone; // "lo" in 127.0.0.53%lo
    std::optional<int> localPort;
    QString peerAddress;
    std::optional<int> peerPort; // empty for "*"
    bool listening = false;
    QList<SocketProcess> processes; // empty when not visible to this user
    bool hasOwner = true;           // false for TIME-WAIT: closed, kept only by the kernel
};

struct SocketSnapshot
{
    QString envelopeStatus;
    QDateTime collectedAt;
    QStringList sources;
    QStringList errors;
    QList<SocketEntry> sockets;
    int total = 0;
    int listeningTcp = 0;
    int listeningUdp = 0;
    int established = 0;
    int otherStates = 0;
    int withoutProcess = 0; // owned sockets whose process is hidden (TIME-WAIT excluded)
    bool runningAsRoot = false;
    QList<int> listeningTcpPorts;

    static std::optional<SocketSnapshot> fromEnvelope(const QJsonObject &envelope, QString *error);
};

// Runs backend/connections/sockets.sh.
class ConnectionsService : public QObject
{
    Q_OBJECT

public:
    explicit ConnectionsService(WslRunner *runner, QObject *parent = nullptr);

    void refresh();
    bool isRefreshing() const { return m_refreshing; }
    const std::optional<SocketSnapshot> &last() const { return m_last; }

signals:
    void refreshStarted();
    void refreshed(const SocketSnapshot &snapshot, const ScriptResult &result);
    void refreshFailed(const ScriptResult &result);

private:
    WslRunner *m_runner;
    bool m_refreshing = false;
    std::optional<SocketSnapshot> m_last;
};
