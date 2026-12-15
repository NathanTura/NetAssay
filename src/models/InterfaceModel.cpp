#include "models/InterfaceModel.h"

#include "ui/Theme.h"

#include <QLocale>

namespace {

QString joined(const QStringList &list)
{
    return list.join(QStringLiteral(", "));
}

} // namespace

// ---------------------------------------------------------------------------
// InterfaceModel

void InterfaceModel::setSnapshot(const NetworkSnapshot &snapshot)
{
    bool sameShape = snapshot.interfaces.size() == m_rows.size();
    for (int i = 0; sameShape && i < m_rows.size(); ++i)
        sameShape = m_rows.at(i).name == snapshot.interfaces.at(i).name;

    m_hasRates = snapshot.rateIntervalSeconds.has_value();
    if (sameShape) {
        m_rows = snapshot.interfaces;
        if (!m_rows.isEmpty())
            emit dataChanged(index(0, 0), index(rowCount() - 1, ColumnCount - 1));
    } else {
        beginResetModel();
        m_rows = snapshot.interfaces;
        endResetModel();
    }
}

int InterfaceModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

int InterfaceModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant InterfaceModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const NetInterface &i = m_rows.at(index.row());
    const Theme::Palette &c = Theme::colors();

    auto rateText = [this](const std::optional<double> &rate) -> QString {
        if (rate)
            return NetFormat::bitRate(*rate);
        return m_hasRates ? QStringLiteral("Unavailable") : QStringLiteral("Pending");
    };

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case Name:  return i.name;
        case State: return i.operstate.isEmpty() ? QStringLiteral("UNKNOWN") : i.operstate;
        case Mac:   return i.mac.isEmpty() ? QStringLiteral("None") : i.mac;
        case Ipv4: {
            QStringList list;
            for (const Ipv4Address &a : i.ipv4)
                list << a.cidr;
            return list.isEmpty() ? QStringLiteral("None") : joined(list);
        }
        case Mtu:      return i.mtu > 0 ? QString::number(i.mtu) : QStringLiteral("Unavailable");
        case Received: return i.stats ? NetFormat::bytes(i.stats->rxBytes) : QStringLiteral("Unavailable");
        case Sent:     return i.stats ? NetFormat::bytes(i.stats->txBytes) : QStringLiteral("Unavailable");
        case RxRate:   return rateText(i.rxBitsPerSecond);
        case TxRate:   return rateText(i.txBitsPerSecond);
        }
        break;

    case Qt::ToolTipRole:
        switch (index.column()) {
        case State:
            return QStringLiteral("Kernel operstate %1. Flags: %2.%3")
                .arg(i.operstate, joined(i.flags),
                     i.operstate == QLatin1String("UNKNOWN")
                         ? QStringLiteral(" UNKNOWN is normal for loopback: it has no carrier to detect.")
                         : QString());
        case Ipv4: {
            QStringList list;
            for (const Ipv4Address &a : i.ipv4)
                list << a.cidr;
            return list.join(QLatin1Char('\n'));
        }
        case Mac:
            return i.name.startsWith(QLatin1String("eth"))
                       ? QStringLiteral("WSL gives its virtual network card a new MAC address each time WSL restarts.")
                       : QString();
        case Received:
            return i.stats ? QStringLiteral("%1 bytes in %2 packets, %3 errors, %4 dropped")
                                 .arg(QLocale().toString(i.stats->rxBytes), QLocale().toString(i.stats->rxPackets))
                                 .arg(i.stats->rxErrors).arg(i.stats->rxDropped)
                           : QString();
        case Sent:
            return i.stats ? QStringLiteral("%1 bytes in %2 packets, %3 errors, %4 dropped")
                                 .arg(QLocale().toString(i.stats->txBytes), QLocale().toString(i.stats->txPackets))
                                 .arg(i.stats->txErrors).arg(i.stats->txDropped)
                           : QString();
        case RxRate:
        case TxRate:
            return m_hasRates ? QStringLiteral("Change in the byte counter between the last two samples, × 8, "
                                               "divided by the time between them.")
                              : QStringLiteral("A rate needs two samples; it appears after the next refresh.");
        }
        break;

    case Qt::FontRole:
        if (index.column() == Name)
            return Theme::uiFont(14, QFont::DemiBold);
        if (index.column() == State)
            return Theme::monoFont(12, QFont::Bold);
        if (index.column() == Mac || index.column() == Ipv4 || index.column() == Mtu
            || index.column() == Received || index.column() == Sent
            || ((index.column() == RxRate && i.rxBitsPerSecond) || (index.column() == TxRate && i.txBitsPerSecond)))
            return Theme::monoFont(13);
        break;

    case Qt::ForegroundRole:
        if (index.column() == State) {
            if (i.operstate == QLatin1String("UP"))
                return c.ok;
            if (i.operstate == QLatin1String("DOWN"))
                return c.failed;
            return c.muted;
        }
        if ((index.column() == RxRate && !i.rxBitsPerSecond) || (index.column() == TxRate && !i.txBitsPerSecond))
            return c.muted;
        break;

    case Qt::TextAlignmentRole:
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    }
    return {};
}

QVariant InterfaceModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    static const char *names[] = {"Name", "State", "IPv4", "MAC", "MTU",
                                  "Received", "Sent", "RX rate", "TX rate"};
    return section >= 0 && section < ColumnCount ? QString::fromLatin1(names[section]) : QVariant();
}

// ---------------------------------------------------------------------------
// RouteModel

void RouteModel::setRoutes(const QList<Route> &routes)
{
    beginResetModel();
    m_routes = routes;
    endResetModel();
}

int RouteModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_routes.size());
}

int RouteModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant RouteModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_routes.size())
        return {};
    const Route &r = m_routes.at(index.row());
    auto orDash = [](const QString &s) { return s.isEmpty() ? QStringLiteral("—") : s; };

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case Family:      return r.family == QLatin1String("ipv6") ? QStringLiteral("IPv6") : QStringLiteral("IPv4");
        case Destination: return r.dst;
        case Gateway:     return r.gateway.isEmpty() ? QStringLiteral("direct") : r.gateway;
        case Device:      return orDash(r.dev);
        case Protocol:    return orDash(r.protocol);
        case Scope:       return orDash(r.scope);
        case Source:      return orDash(r.prefsrc);
        case Metric:      return r.metric >= 0 ? QString::number(r.metric) : QStringLiteral("—");
        }
    }
    if (role == Qt::ToolTipRole && index.column() == Gateway && r.gateway.isEmpty())
        return QStringLiteral("No gateway: the destination is on a directly connected network.");
    if (role == Qt::FontRole && (index.column() == Destination || index.column() == Gateway
                                 || index.column() == Source || index.column() == Metric))
        return Theme::monoFont(13);
    if (role == Qt::ForegroundRole
        && (index.column() == Device || index.column() == Protocol || index.column() == Scope
            || index.column() == Source || index.column() == Metric))
        return Theme::colors().ink2;
    if (role == Qt::TextAlignmentRole)
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    return {};
}

QVariant RouteModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    static const char *names[] = {"Family", "Destination", "Gateway", "Device", "Protocol", "Scope", "Source", "Metric"};
    return section >= 0 && section < ColumnCount ? QString::fromLatin1(names[section]) : QVariant();
}
