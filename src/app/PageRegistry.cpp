#include "app/PageRegistry.h"

namespace {

QList<PageInfo> buildPages()
{
    QList<PageInfo> list;

    // ---- OBSERVE -----------------------------------------------------------
    list.append({QStringLiteral("dashboard"), QStringLiteral("Dashboard"), QStringLiteral("Observe"),
                 QStringLiteral("Real measurements from Ubuntu on WSL 2. Nothing on this page is estimated."),
                 3, false, {}, {}});

    list.append({QStringLiteral("network"), QStringLiteral("Network"), QStringLiteral("Observe"),
                 QStringLiteral("Interfaces, addresses, routes, DNS and traffic counters as Ubuntu on WSL sees them."),
                 5, false,
                 {{QStringLiteral("ip -j addr"),
                   QStringLiteral("Interfaces, MAC addresses, IPv4 and IPv6 addresses with prefix length, as JSON.")},
                  {QStringLiteral("ip -j -s link"),
                   QStringLiteral("Link state (UP or DOWN) and received / transmitted byte and packet counters.")},
                  {QStringLiteral("ip -j route"),
                   QStringLiteral("The routing table, including the default gateway.")},
                  {QStringLiteral("cat /etc/resolv.conf"),
                   QStringLiteral("DNS servers the resolver uses. Under WSL this is usually a WSL-managed proxy.")}},
                 {}});

    list.append({QStringLiteral("connections"), QStringLiteral("Connections"), QStringLiteral("Observe"),
                 QStringLiteral("Listening ports and active sockets inside WSL, with owning processes where permissions allow."),
                 8, false,
                 {{QStringLiteral("ss -H -tulnp"),
                   QStringLiteral("Listening TCP and UDP sockets. -p adds the owning process when permitted.")},
                  {QStringLiteral("ss -H -tunap"),
                   QStringLiteral("All TCP and UDP sockets, including established connections.")},
                  {QStringLiteral("lsof -i -n -P"),
                   QStringLiteral("Cross-check of which processes own which network sockets.")}},
                 {}});

    list.append({QStringLiteral("monitor"), QStringLiteral("Host monitor"), QStringLiteral("Observe"),
                 QStringLiteral("Watch the hosts you add: online state, latency and availability over time."),
                 7, false,
                 {{QStringLiteral("getent ahosts <host>"),
                   QStringLiteral("Resolves the name first, so a DNS failure is reported separately from a dead host.")},
                  {QStringLiteral("ping -c 1 -W <timeout> <host>"),
                   QStringLiteral("One echo request per host per interval; online when a reply arrives in time.")}},
                 {}});

    // ---- TEST --------------------------------------------------------------
    list.append({QStringLiteral("diagnostics"), QStringLiteral("Diagnostics"), QStringLiteral("Test"),
                 QStringLiteral("Ping, traceroute, DNS lookup and port check for a host you choose."),
                 6, false,
                 {{QStringLiteral("ping -c <count> -W 2 <host>"),
                   QStringLiteral("Packet loss and minimum / average / maximum round-trip time.")},
                  {QStringLiteral("traceroute -n -w 2 -q 1 <host>"),
                   QStringLiteral("Each router hop on the path and its latency; * marks a hop that did not answer.")},
                  {QStringLiteral("tracepath -n <host>"),
                   QStringLiteral("Path discovery without root, used when traceroute is unavailable; also reports MTU.")},
                  {QStringLiteral("dig +short A <name>  /  dig +short AAAA <name>"),
                   QStringLiteral("IPv4 and IPv6 address records for a name.")},
                  {QStringLiteral("dig -x <address>"),
                   QStringLiteral("Reverse lookup: the name registered for an address (PTR record).")}},
                 {}});

    list.append({QStringLiteral("speedtest"), QStringLiteral("Speed test"), QStringLiteral("Test"),
                 QStringLiteral("Download and upload throughput measured from real transfers, reported in Mbps."),
                 9, false,
                 {{QStringLiteral("curl -o /dev/null -w '%{size_download} %{time_total}' <url>"),
                   QStringLiteral("Download: bytes really received over seconds really elapsed. Mbps = bytes × 8 ÷ seconds ÷ 1,000,000.")},
                  {QStringLiteral("curl -X POST -T <file> -w '%{size_upload} %{time_total}' <url>"),
                   QStringLiteral("Upload: the same calculation for bytes sent.")},
                  {QStringLiteral("iperf3 -c <server>"),
                   QStringLiteral("Optional: throughput to an iperf3 server you choose.")}},
                 {}});

    list.append({QStringLiteral("packets"), QStringLiteral("Packet analysis"), QStringLiteral("Test"),
                 QStringLiteral("Capture and decode packets with TShark, or open an existing PCAP / PCAPNG file."),
                 10, false,
                 {{QStringLiteral("tshark -D"),
                   QStringLiteral("Capture interfaces visible to TShark.")},
                  {QStringLiteral("dumpcap -i <interface> -w <file>.pcapng"),
                   QStringLiteral("Writes captured packets to a file. Needs capture permission (wireshark group).")},
                  {QStringLiteral("tshark -r <file> -Y <display filter> -T fields"),
                   QStringLiteral("Decodes packets from a file and applies a Wireshark display filter.")},
                  {QStringLiteral("tshark -r <file> -Y \"frame.number == N\" -V"),
                   QStringLiteral("The full protocol tree of one packet.")},
                  {QStringLiteral("capinfos <file>"),
                   QStringLiteral("Capture file summary: packet count, duration, size.")}},
                 {}});

    // ---- MODEL -------------------------------------------------------------
    list.append({QStringLiteral("topology"), QStringLiteral("Topology"), QStringLiteral("Model"),
                 QStringLiteral("Build and test a simulated network. Nothing on this page touches your real network."),
                 11, true, {},
                 QStringLiteral("Runs no Unix commands. The simulation engine is plain C++ inside the app, "
                                "and its results are always labelled SIMULATED.")});

    // ---- TOOLS -------------------------------------------------------------
    list.append({QStringLiteral("reports"), QStringLiteral("Reports"), QStringLiteral("Tools"),
                 QStringLiteral("Export the measurements recorded in this session as TXT, JSON, HTML or PDF."),
                 13, false, {},
                 QStringLiteral("Runs no new commands. A report contains only measurements other pages "
                                "really recorded, each with its source command and time; anything never "
                                "measured is written as Not tested.")});

    list.append({QStringLiteral("utilities"), QStringLiteral("Utilities"), QStringLiteral("Tools"),
                 QStringLiteral("Calendar, clock, system information, file comparison and a subnet calculator."),
                 12, false,
                 {{QStringLiteral("uname -srm  /  cat /etc/os-release"),
                   QStringLiteral("Kernel version and Ubuntu release.")},
                  {QStringLiteral("lscpu -J  /  free -b  /  df -B1  /  uptime -s"),
                   QStringLiteral("CPU, memory, disk and uptime of the WSL environment.")},
                  {QStringLiteral("diff -u <file A> <file B>"),
                   QStringLiteral("Line-by-line differences between two files.")},
                  {QStringLiteral("cmp <file A> <file B>"),
                   QStringLiteral("Whether two files are identical, and the first differing byte if not.")}},
                 {}});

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
