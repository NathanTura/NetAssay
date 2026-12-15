#include "models/SocketModel.h"

#include "ui/Theme.h"

#include <QHash>

namespace {

QString addressText(const QString &address, const QString &zone)
{
    if (address == QLatin1String("*"))
        return QStringLiteral("* (any)");
    return zone.isEmpty() ? address : address + QLatin1Char('%') + zone;
}

QString portText(const std::optional<int> &port)
{
    return port ? QString::number(*port) : QStringLiteral("*");
}

// Services usually found at these ports. "Usually": the port alone proves nothing.
QString serviceOf(const std::optional<int> &port)
{
    static const QHash<int, QString> names{
        {20, QStringLiteral("FTP data")}, {21, QStringLiteral("FTP")}, {22, QStringLiteral("SSH")}, {23, QStringLiteral("Telnet")},
        {25, QStringLiteral("SMTP")}, {53, QStringLiteral("DNS")}, {67, QStringLiteral("DHCP")}, {68, QStringLiteral("DHCP")},
        {80, QStringLiteral("HTTP")}, {110, QStringLiteral("POP3")}, {123, QStringLiteral("NTP")}, {143, QStringLiteral("IMAP")},
        {323, QStringLiteral("chrony")}, {443, QStringLiteral("HTTPS")}, {445, QStringLiteral("SMB")}, {546, QStringLiteral("DHCPv6")},
        {631, QStringLiteral("printing")}, {853, QStringLiteral("DNS over TLS")}, {3306, QStringLiteral("MySQL")}, {3389, QStringLiteral("remote desktop")},
        {4460, QStringLiteral("NTP security")}, {5353, QStringLiteral("mDNS")}, {5432, QStringLiteral("PostgreSQL")}, {6379, QStringLiteral("Redis")},
        {8080, QStringLiteral("HTTP, alternative")}};
    return port ? names.value(*port) : QString();
}

QString portWithService(const std::optional<int> &port)
{
    const QString name = serviceOf(port);
    return name.isEmpty() ? portText(port) : QStringLiteral("%1  %2").arg(portText(port), name);
}

} // namespace

void SocketModel::setSnapshot(const SocketSnapshot &snapshot)
{
    beginResetModel();
    m_rows = snapshot.sockets;
    endResetModel();
}

int SocketModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

int SocketModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant SocketModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const SocketEntry &e = m_rows.at(index.row());
    const Theme::Palette &c = Theme::colors();

    QStringList names;
    QStringList pids;
    for (const SocketProcess &p : e.processes) {
        if (!names.contains(p.name))
            names << p.name;
        pids << QString::number(p.pid);
    }

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case Protocol:     return e.protocol.toUpper() + (e.family == QLatin1String("ipv6") ? QStringLiteral(" v6") : QString());
        case State:        return e.state;
        case LocalAddress: return addressText(e.localAddress, e.localZone);
        case LocalPort:    return portWithService(e.localPort);
        case PeerAddress:  return e.listening ? QStringLiteral("—") : addressText(e.peerAddress, QString());
        case PeerPort:     return e.listening ? QStringLiteral("—") : portWithService(e.peerPort);
        case Process:
            if (!names.isEmpty())
                return names.join(QStringLiteral(", "));
            return e.hasOwner ? QStringLiteral("Hidden (needs root)") : QStringLiteral("None (closed)");
        case Pid:          return pids.isEmpty() ? QStringLiteral("—") : pids.join(QStringLiteral(", "));
        case RecvQ:        return QString::number(e.recvQ);
        case SendQ:        return QString::number(e.sendQ);
        }
        break;

    case SortRole:
        switch (index.column()) {
        case LocalPort: return e.localPort.value_or(-1);
        case PeerPort:  return e.peerPort.value_or(-1);
        case Pid:       return e.processes.isEmpty() ? -1 : e.processes.first().pid;
        case RecvQ:     return e.recvQ;
        case SendQ:     return e.sendQ;
        default:        return data(index, Qt::DisplayRole);
        }

    case ListeningRole:
        return e.listening;
    case StateRole:
        return e.state;
    case SearchRole:
        return QStringList{e.protocol, e.state, e.localAddress, portText(e.localPort), e.peerAddress,
                           portText(e.peerPort), names.join(QLatin1Char(' ')), pids.join(QLatin1Char(' ')),
                           serviceOf(e.localPort), serviceOf(e.peerPort)}
            .join(QLatin1Char(' '));

    case Qt::ToolTipRole:
        if ((index.column() == LocalPort && !serviceOf(e.localPort).isEmpty()) || (index.column() == PeerPort && !serviceOf(e.peerPort).isEmpty()))
            return QStringLiteral("The service usually found at this port. Any program may use it.");
        if (index.column() == Process && !e.hasOwner)
            return QStringLiteral("The program has already closed this connection; only the kernel still keeps it, "
                                  "so it has no process.");
        if (index.column() == Process && e.processes.isEmpty())
            return QStringLiteral("This socket belongs to another user or the system. ss shows its "
                                  "process only when run as root (sudo); this app never uses sudo.");
        if (index.column() == State) {
            if (e.state == QLatin1String("LISTEN"))
                return QStringLiteral("TCP socket waiting for incoming connections.");
            if (e.state == QLatin1String("UNCONN"))
                return QStringLiteral("UDP socket receiving datagrams (UDP has no connections).");
            if (e.state == QLatin1String("ESTAB"))
                return QStringLiteral("Open TCP connection.");
            if (e.state == QLatin1String("TIME-WAIT"))
                return QStringLiteral("Recently closed connection; the kernel keeps it briefly so late packets are not mistaken for a new connection.");
        }
        if (index.column() == SendQ && e.listening && e.protocol == QLatin1String("tcp"))
            return QStringLiteral("For a listening TCP socket ss shows the backlog limit here (maximum queued connections), not queued bytes.");
        if (index.column() == LocalAddress && e.localAddress == QLatin1String("*"))
            return QStringLiteral("Listens on every address, IPv4 and IPv6 (dual-stack).");
        break;

    case Qt::FontRole:
        if (index.column() == Protocol || index.column() == State)
            return Theme::monoFont(12, QFont::Bold);
        if (index.column() == Process)
            return e.processes.isEmpty() ? Theme::uiFont(13) : Theme::uiFont(14, QFont::DemiBold);
        return Theme::monoFont(13);

    case Qt::ForegroundRole:
        if (index.column() == State) {
            if (e.listening)
                return c.accent;
            if (e.state == QLatin1String("ESTAB"))
                return c.ok;
            return c.muted;
        }
        if (index.column() == Process && e.processes.isEmpty())
            return c.muted;
        if ((index.column() == PeerAddress || index.column() == PeerPort) && e.listening)
            return c.muted;
        break;

    case Qt::TextAlignmentRole:
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    }
    return {};
}

QVariant SocketModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    static const char *names[] = {"Protocol", "State", "Local address", "Port", "Peer address", "Port",
                                  "Process", "PID", "Recv-Q", "Send-Q"};
    return section >= 0 && section < ColumnCount ? QString::fromLatin1(names[section]) : QVariant();
}

// ---------------------------------------------------------------------------

void SocketFilterModel::setKind(Kind kind)
{
    beginFilterChange();
    m_kind = kind;
    endFilterChange();
}

void SocketFilterModel::setText(const QString &text)
{
    beginFilterChange();
    m_text = text.trimmed();
    endFilterChange();
}

bool SocketFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    const QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
    const bool listening = idx.data(SocketModel::ListeningRole).toBool();
    const QString state = idx.data(SocketModel::StateRole).toString();
    switch (m_kind) {
    case Kind::All:         break;
    case Kind::Listening:   if (!listening) return false; break;
    case Kind::Established: if (state != QLatin1String("ESTAB")) return false; break;
    case Kind::Other:       if (listening || state == QLatin1String("ESTAB")) return false; break;
    }
    if (m_text.isEmpty())
        return true;
    return idx.data(SocketModel::SearchRole).toString().contains(m_text, Qt::CaseInsensitive);
}
