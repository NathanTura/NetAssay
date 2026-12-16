#pragma once

#include "core/WslRunner.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <optional>

// ---- Parsed results -------------------------------------------------------

struct PingReply
{
    QString from;
    int seq = 0;
    int ttl = 0;
    double timeMs = 0;
};

struct PingResult
{
    QString target;
    QString resolvedAddress;
    QString command;
    int count = 0;
    int transmitted = 0;
    int received = 0;
    double lossPercent = 0;
    bool reachable = false;
    std::optional<double> minMs, avgMs, maxMs, mdevMs; // only when replies arrived
    QList<PingReply> replies;
    QStringList icmpMessages; // "From ... Destination Host Unreachable"
    QDateTime collectedAt;

    static std::optional<PingResult> fromEnvelope(const QJsonObject &envelope, QString *error);
};

struct TraceHop
{
    int hop = 0;
    QString address;            // empty when the router did not answer
    std::optional<double> rttMs;
    bool timeout = false;
    QString note;               // e.g. "!H" (host unreachable)
};

struct TraceResult
{
    QString target;
    QString destination;
    QString tool;
    QString command;
    int maxHops = 0;
    QList<TraceHop> hops;
    int answeredHops = 0;
    int silentHops = 0;
    bool reached = false;
    QStringList errors;
    QDateTime collectedAt;

    static std::optional<TraceResult> fromEnvelope(const QJsonObject &envelope, QString *error);
};

// The answer of one port: open, closed (refused) or silent.
struct PortResult
{
    QString target;
    int port = 0;
    QString result;
    QString command;
    std::optional<double> connectMs; // only for an open port
    QDateTime collectedAt;

    static std::optional<PortResult> fromEnvelope(const QJsonObject &envelope, QString *error);
};

// What a website answered when asked for by name, as a browser does.
struct WebResult
{
    QString target;
    int status = 0;  // HTTP status, 0 when no web server could be reached
    QString title;   // of the page, plain text, may be empty
    QString url;     // after redirects
    QString address; // the server that answered
    QString reason;  // why nothing answered
    std::optional<double> timeMs;
    QStringList sources;

    static std::optional<WebResult> fromEnvelope(const QJsonObject &envelope, QString *error);
};

struct DnsRecord
{
    QString name;
    int ttl = 0;
    QString type;
    QString value;
};

struct DnsQuery
{
    QString type;   // A, AAAA, PTR
    QString status; // NOERROR, NXDOMAIN, SERVFAIL, NO_ANSWER
    QString server;
    std::optional<int> queryTimeMs;
    QList<DnsRecord> answers;
};

struct DnsResult
{
    QString mode; // forward / reverse
    QString query;
    QString server;
    QList<DnsQuery> queries;
    QStringList systemResolver; // addresses from getent ahosts
    QStringList addresses;
    QStringList names;
    bool found = false;
    bool nxdomain = false;
    QStringList sources;
    QStringList errors;
    QDateTime collectedAt;

    static std::optional<DnsResult> fromEnvelope(const QJsonObject &envelope, QString *error);
};

// ---- Service ----------------------------------------------------------------

// Runs the diagnostics scripts. Inputs are validated here first; an invalid
// request never reaches WSL and comes back as Outcome::Rejected.
class DiagnosticsService : public QObject
{
    Q_OBJECT

public:
    using Callback = WslRunner::Callback;

    explicit DiagnosticsService(WslRunner *runner, QObject *parent = nullptr);

    quint64 ping(const QString &target, int count, Callback done);
    quint64 traceroute(const QString &target, int maxHops, Callback done);
    quint64 dnsLookup(bool reverse, const QString &query, Callback done);
    quint64 checkPort(const QString &target, int port, Callback done);
    quint64 checkWebsite(const QString &host, Callback done);
    void cancel(quint64 id);

    // The command line each script will run (shown to the learner before running).
    static QString pingCommand(const QString &target, int count);
    static QString tracerouteCommand(const QString &target, int maxHops);
    static QString dnsCommand(bool reverse, const QString &query);

private:
    quint64 reject(const QString &script, const QStringList &args, const QString &why, Callback done);

    WslRunner *m_runner;
};
