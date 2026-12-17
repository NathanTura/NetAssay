#include "ui/HoverTip.h"

#include <QHash>
#include <QStringList>

// The technical words of the app in everyday language. One or two sentences, no
// word that needs another explanation. General knowledge only: values that were
// measured are explained where they are shown.
namespace {

struct Entry
{
    const char *words; // several spellings, separated by |
    const char *title;
    const char *body;
};

const Entry kEntries[] = {
    // Addresses
    {"IP address|IPv4|IPv4 address", "IPv4 address", "The number of a device in a network, like a house number. The part after the slash says how many devices fit into the same network."},
    {"IPv6|IPv6 address", "IPv6 address", "The newer and much longer kind of address. Many devices have one besides their IPv4 address."},
    {"MAC|MAC address", "MAC address", "The number of the network card itself. It is used only inside the own network and never travels to the internet."},
    {"Netmask|Subnet mask|Mask", "Subnet mask", "Says which part of an address is shared by everyone in the network. Devices with the same part reach each other directly, all others through the gateway."},
    {"Network", "Network", "All addresses that belong together. Devices in the same network talk directly, without a router."},
    {"Broadcast", "Broadcast address", "A message to this address reaches every device in the network at once."},
    {"Usable hosts|Usable addresses", "Usable addresses", "How many devices fit into this network. Two addresses are reserved: one names the network, one reaches everybody."},
    {"First device|Last device", "Range for devices", "Every address between the first and the last one can be given to a device."},
    {"Wildcard mask", "Wildcard mask", "The subnet mask turned around. Some routers and firewalls want it written like this."},
    {"Gateway|Default gateway|IPv4 gateway|IPv6 gateway", "Gateway", "The way out of the own network. Everything for other networks, such as the internet, is handed to it first."},
    {"DNS|DNS server|DNS servers|DNS lookup|DNS resolver|Resolver", "DNS", "The phone book of the internet: it turns a name such as example.com into an address."},
    {"Search domain|Search domains", "Search domain", "Added to short names automatically, so that \"printer\" can mean \"printer.office.example\"."},
    {"Scope", "Scope", "How far an address is valid: global everywhere, link only in the own network, host only inside this computer."},
    // Interfaces
    {"Interface|Interfaces|Device", "Network interface", "A network connection of the computer: a real card, or a virtual one such as eth0 in Ubuntu."},
    {"MTU", "MTU", "The largest packet that fits through this connection, in bytes. 1500 is the usual value."},
    {"Link type", "Link type", "What kind of connection it is. \"ether\" behaves like a normal network cable, \"loopback\" stays inside the computer."},
    {"Flags", "Flags", "Short notes of Linux about a connection or packet, such as UP: it is switched on."},
    {"UP", "UP", "The connection is switched on and works."},
    {"DOWN", "DOWN", "The connection is switched off or not plugged in."},
    {"UNKNOWN", "UNKNOWN", "Linux cannot tell whether a cable is plugged in, because this connection has none. Normal for lo."},
    {"Received|RX rate", "Received", "Data that came in. A rate in bit/s says how much per second right now."},
    {"Sent|TX rate", "Sent", "Data that went out. A rate in bit/s says how much per second right now."},
    {"RX errors / dropped|TX errors / dropped", "Errors and dropped packets", "Packets that arrived damaged or had to be thrown away. A few over a long time are normal; a growing number is not."},
    {"Route|Routes|Destination", "Route", "A signpost: which way packets take to a certain network. \"default\" is for everything that has no signpost of its own."},
    {"Metric", "Metric", "If two ways lead to the same place, the one with the smaller number is used."},
    {"Family", "Family", "IPv4 or IPv6, the two kinds of addresses."},
    // Connections
    {"Port|Local port|Source port|Destination port", "Port", "Tells programs on one computer apart, like flat numbers in a house. Port 443, for example, is usually for secure websites."},
    {"TCP ports|Listening TCP sockets|Listening ports", "Listening ports", "Programs that wait for others to connect. That is normal, and no sign of a problem by itself."},
    {"UDP ports", "UDP ports", "Programs that can receive single messages without a connection."},
    {"Established|ESTAB", "Established", "Both sides are connected and can exchange data right now."},
    {"LISTEN", "Listening", "A program waits here for others to connect, like a shop with its door open."},
    {"UNCONN", "Open, not connected", "It can receive messages but is not tied to one partner. Normal for UDP."},
    {"TIME-WAIT", "Just closed", "The connection is over. Linux remembers it for about a minute in case a late packet arrives."},
    {"CLOSE-WAIT", "Waiting to close", "The other side has hung up, the program here not yet."},
    {"SYN-SENT", "Connecting", "Ubuntu knocked and is waiting for an answer."},
    {"Local address", "Local address", "The address on this side. 127.0.0.1 means: only programs inside Ubuntu can reach it."},
    {"Peer address", "Peer address", "The address of the other side of the connection."},
    {"Process|Program", "Program", "Which program uses the connection. Linux hides the programs of the system and of other users."},
    {"PID", "Process number", "The number Linux gave the running program."},
    {"Recv-Q", "Waiting to be read", "Bytes that arrived but were not picked up by the program yet. Normally 0."},
    {"Send-Q", "Waiting to be sent", "Bytes that the other side has not confirmed yet. For a listening port: how many callers may queue."},
    {"Socket|Sockets", "Socket", "One end of a network connection, belonging to a program."},
    // Protocols
    {"Protocol", "Protocol", "The language two computers speak with each other, with fixed rules."},
    {"TCP|tcp", "TCP", "Delivers everything completely and in order, like registered mail. Used by websites, mail and downloads."},
    {"UDP|udp|UDP v6", "UDP", "Sends single messages without confirmation, like postcards. Quick, so good for calls, games and DNS."},
    {"ICMP|ICMPv6|ICMPV6", "ICMP", "Messages about the network itself: ping, and errors such as \"cannot be reached\"."},
    {"ARP", "ARP", "Asks inside the own network: who has this address? The answer is a MAC address."},
    {"HTTP|HTTP/1.1|HTTP/JSON", "HTTP", "Web pages without encryption. Everybody on the way can read them."},
    {"TLS|TLSv1|TLSv1.2|TLSv1.3", "TLS", "Encryption, as with the lock in the browser. Others can see that you talk to a server, but not what about."},
    {"QUIC", "QUIC", "A newer, encrypted way to load websites, over UDP."},
    {"MDNS|mDNS", "mDNS", "Devices in the own network call out their names, so that printers and televisions are found."},
    {"NTP", "NTP", "Sets the clock over the network."},
    {"DHCP", "DHCP", "Hands out addresses, so that nobody has to type them in."},
    {"SSH", "SSH", "Encrypted remote control of another computer."},
    // Measurements
    {"Ping", "Ping", "Sends small packets and waits for the echo. Shows whether an address answers, and how fast."},
    {"Latency|Round-trip time|Average|Average latency|Average reply", "Response time", "How long a packet takes there and back. Below about 50 ms nobody notices; above about 150 ms calls and games feel slow."},
    {"Minimum|Maximum", "Fastest and slowest", "The quickest and the slowest answer of this test. A large difference means an unsteady line."},
    {"Deviation (mdev)", "Deviation", "How much the answers differ from each other. Small is good: the line is steady."},
    {"Packet loss", "Packet loss", "The share of packets that got no answer. One can be chance; if it happens often, calls stutter and pages load slowly."},
    {"Internet reachability", "Internet reachability", "Whether a test address on the internet answers."},
    {"Availability", "Availability", "How many of the checks were answered since the monitor was started."},
    {"Last checks", "Last checks", "Each bar is one check: the higher, the slower the answer. A short red mark is a check without an answer."},
    {"Min / avg / max ms", "Fastest, average, slowest", "The answer times of all checks in thousandths of a second."},
    {"Traceroute|Hop|Hops|Max hops", "Traceroute", "Shows the stations on the way to an address. Many never answer, although they pass the data on."},
    {"Port check", "Port check", "Knocks at one port to see whether a program answers there. Also works when a host ignores ping."},
    {"TTL", "TTL", "For packets: how many stations they may still pass. For DNS records: how many seconds the answer may be remembered."},
    {"Seq", "Number", "The number of the test packet, counted from 1. A gap is a packet without an answer."},
    {"Download|Download throughput", "Download", "How fast data comes to you, in megabits per second. Eight megabits are one megabyte."},
    {"Upload|Upload throughput", "Upload", "How fast data leaves you: for sending files and your camera picture in calls."},
    // DNS results
    {"NOERROR", "NOERROR", "The DNS server found the name."},
    {"NXDOMAIN", "NXDOMAIN", "This name does not exist. The DNS server itself works."},
    {"SERVFAIL", "SERVFAIL", "The DNS server could not find out. The name may still exist."},
    {"NO_ANSWER", "No answer", "The DNS server did not reply at all."},
    {"A", "A record", "The IPv4 address that belongs to a name."},
    {"AAAA", "AAAA record", "The IPv6 address that belongs to a name."},
    {"PTR", "PTR record", "The other way round: the name that belongs to an address."},
    {"CNAME", "CNAME record", "A nickname: it points to another name."},
    // Packets
    {"Source", "Source", "Where it came from."},
    {"Bytes|Length", "Size", "How large the packet is, in bytes, with all its wrapping."},
    {"TCP flags", "TCP flags", "What a TCP packet is for: SYN opens a connection, ACK confirms, PSH carries data, FIN closes, RST cuts off."},
    {"SYN", "SYN", "Opens a connection, like dialling a number."},
    {"SYN, ACK|ACK, SYN", "SYN, ACK", "The other side picks up the phone."},
    {"ACK", "ACK", "Confirms that earlier data arrived."},
    {"ACK, PSH", "ACK, PSH", "Carries data and confirms what came before."},
    {"ACK, FIN", "ACK, FIN", "This side has nothing more to send and closes its end."},
    {"RST|ACK, RST|RST, ACK", "RST", "Cuts the connection off at once, for example because nobody listens at that port."},
    // System
    {"Kernel", "Kernel", "The core of Linux. It talks to the hardware and starts the programs."},
    {"Swap", "Swap", "Space on the disk that is used when the memory is full. Much slower than memory."},
    {"Uptime|Running since", "Running since", "How long Ubuntu has been running. It stops when WSL is shut down, not when the app is closed."},
    {"Hostname", "Hostname", "The name of this computer in the network."},
    // Dashboard
    {"Network activity", "Network activity", "What Ubuntu receives and sends, read every two seconds. Your Windows programs are not in it."},
    {"Check a website", "Check a website", "Three real tests: does the name exist, does the server answer a ping, does the page open?"},
    {"Recent activity", "Recent activity", "The tests of this session, and watched hosts that went away or came back."},
    {"Packet steps", "Packet steps", "What each device decides on the way, one step at a time. Click a step to see it on the drawing."},
    {"Problems", "Problems", "Settings that cannot work or look like a mistake. Click one to find the device."},
    {"Subnet calculator", "Subnet calculator", "Shows which addresses belong to the same network. Calculated, nothing is tested."},
};

QHash<QString, const Entry *> index()
{
    QHash<QString, const Entry *> all;
    for (const Entry &e : kEntries) {
        for (const QString &word : QString::fromLatin1(e.words).split(QLatin1Char('|')))
            all.insert(word.toLower(), &e);
    }
    return all;
}

const QHash<QString, const Entry *> &entries()
{
    static const QHash<QString, const Entry *> all = index();
    return all;
}

} // namespace

Tip Glossary::explain(const QString &word)
{
    QString w = word.simplified();
    if (w.endsWith(QLatin1Char(':')))
        w.chop(1);
    const Entry *e = entries().value(w.toLower());
    // Single letters are words only exactly as written: "A", but not "a".
    if (!e || (w.size() == 1 && w != QLatin1String("A")))
        return {};
    return {QString::fromLatin1(e->title), QString::fromLatin1(e->body), {}};
}

QStringList Glossary::words()
{
    QStringList list;
    for (const Entry &e : kEntries)
        list << QString::fromLatin1(e.words).split(QLatin1Char('|'));
    return list;
}
