#include "app/PageRegistry.h"

namespace {

QList<PageInfo> buildPages()
{
    QList<PageInfo> list;

    // ---- OBSERVE -----------------------------------------------------------
    list.append({QStringLiteral("dashboard"), QStringLiteral("Dashboard"), QStringLiteral("Observe"),
                 QStringLiteral("Every value with the command it comes from. Nothing is estimated."), false});
    list.append({QStringLiteral("network"), QStringLiteral("Network"), QStringLiteral("Observe"),
                 QStringLiteral("Interfaces, addresses, routes, DNS and traffic counters as Ubuntu on WSL sees them."), false});
    list.append({QStringLiteral("connections"), QStringLiteral("Connections"), QStringLiteral("Observe"),
                 QStringLiteral("Listening ports and active sockets inside WSL, with owning processes where permissions allow."), false});
    list.append({QStringLiteral("monitor"), QStringLiteral("Host monitor"), QStringLiteral("Observe"),
                 QStringLiteral("Watch the hosts you add: online state, latency and availability over time."), false});

    // ---- TEST --------------------------------------------------------------
    list.append({QStringLiteral("diagnostics"), QStringLiteral("Diagnostics"), QStringLiteral("Test"),
                 QStringLiteral("Ping, traceroute, DNS lookup and port check for a host you choose."), false});
    list.append({QStringLiteral("speedtest"), QStringLiteral("Speed test"), QStringLiteral("Test"),
                 QStringLiteral("Download and upload throughput measured from real transfers, reported in Mbps."), false});
    list.append({QStringLiteral("packets"), QStringLiteral("Packet analysis"), QStringLiteral("Test"),
                 QStringLiteral("Capture and decode packets with TShark, or open an existing PCAP / PCAPNG file."), false});

    // ---- MODEL -------------------------------------------------------------
    list.append({QStringLiteral("topology"), QStringLiteral("Topology"), QStringLiteral("Model"),
                 QStringLiteral("Build and test a simulated network. Nothing on this page touches your real network."), true});

    // ---- TOOLS -------------------------------------------------------------
    list.append({QStringLiteral("reports"), QStringLiteral("Reports"), QStringLiteral("Tools"),
                 QStringLiteral("Export the measurements recorded in this session as TXT, JSON, HTML or PDF."), false});
    list.append({QStringLiteral("utilities"), QStringLiteral("Utilities"), QStringLiteral("Tools"),
                 QStringLiteral("Calendar, clock, system information, file comparison and a subnet calculator."), false});

    return list;
}

} // namespace

namespace PageRegistry {

const QList<PageInfo> &pages()
{
    static const QList<PageInfo> list = buildPages();
    return list;
}

int indexOf(const QString &id)
{
    const QList<PageInfo> &list = pages();
    for (int i = 0; i < list.size(); ++i) {
        if (list.at(i).id == id)
            return i;
    }
    return -1;
}

} // namespace PageRegistry
