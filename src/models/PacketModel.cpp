#include "models/PacketModel.h"

#include "ui/Theme.h"

void PacketModel::setPackets(const QList<PacketSummary> &packets)
{
    beginResetModel();
    m_rows = packets;
    endResetModel();
}

void PacketModel::appendPackets(const QList<PacketSummary> &packets)
{
    if (packets.isEmpty())
        return;
    beginInsertRows({}, int(m_rows.size()), int(m_rows.size() + packets.size()) - 1);
    m_rows << packets;
    endInsertRows();
}

int PacketModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

int PacketModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant PacketModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const PacketSummary &p = m_rows.at(index.row());
    const QString dash = QStringLiteral("—"); // the packet has no such field

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case Number:          return p.number;
        case Time:
            return QDateTime::fromMSecsSinceEpoch(qint64(p.timeEpoch * 1000)).toString(QStringLiteral("HH:mm:ss.zzz"));
        case Source:          return p.source.isEmpty() ? dash : p.source;
        case SourcePort:      return p.sourcePort ? QString::number(*p.sourcePort) : dash;
        case Destination:     return p.destination.isEmpty() ? dash : p.destination;
        case DestinationPort: return p.destinationPort ? QString::number(*p.destinationPort) : dash;
        case Protocol:        return p.protocol;
        case Length:          return p.length;
        case Flags:           return p.tcpFlags.isEmpty() ? dash : p.tcpFlags;
        case Name:            return p.name.isEmpty() ? dash : p.name;
        case Info:            return p.info;
        }
        break;
    case Qt::ToolTipRole:
        if (index.column() == Info)
            return p.info;
        if (index.column() == Name && !p.name.isEmpty())
            return p.name;
        if (index.column() == Length)
            return QStringLiteral("%1 bytes on the wire").arg(p.length);
        break;
    case Qt::FontRole:
        return index.column() == Protocol ? Theme::monoFont(12, QFont::Bold) : Theme::monoFont(12);
    case Qt::ForegroundRole:
        if (index.column() == Protocol)
            return Theme::colors().accent;
        if (p.tcpFlags.contains(QLatin1String("RST")) && index.column() == Flags)
            return Theme::colors().failed;
        break;
    case Qt::TextAlignmentRole:
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    }
    return {};
}

QVariant PacketModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal)
        return {};
    if (role == Qt::TextAlignmentRole)
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    if (role != Qt::DisplayRole)
        return {};
    static const char *names[] = {"No.", "Time", "Source", "Port", "Destination", "Port", "Protocol", "Bytes",
                                  "TCP flags", "Name or request", "Info"};
    return section >= 0 && section < ColumnCount ? QString::fromLatin1(names[section]) : QVariant();
}
