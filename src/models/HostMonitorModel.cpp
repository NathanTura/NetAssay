#include "models/HostMonitorModel.h"

#include "services/MonitorService.h"
#include "ui/Theme.h"

#include <QPainter>

namespace {

QString timeText(const QDateTime &t)
{
    if (!t.isValid())
        return QStringLiteral("Never");
    const QDateTime local = t.toLocalTime();
    return local.date() == QDate::currentDate() ? local.toString(QStringLiteral("HH:mm:ss"))
                                                : local.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QString msText(double v)
{
    return QStringLiteral("%1 ms").arg(v, 0, 'f', v < 10 ? 2 : 1);
}

} // namespace

HostMonitorModel::HostMonitorModel(MonitorService *service, QObject *parent)
    : QAbstractTableModel(parent)
    , m_service(service)
    , m_hosts(service ? service->hosts() : QStringList())
{
    if (!m_service)
        return;
    connect(m_service, &MonitorService::hostsChanged, this, [this] {
        beginResetModel();
        m_hosts = m_service->hosts();
        endResetModel();
    });
    connect(m_service, &MonitorService::hostUpdated, this, [this](const QString &host) {
        const int row = rowOf(host);
        if (row >= 0)
            emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
    });
}

QString HostMonitorModel::hostAt(int row) const
{
    return row >= 0 && row < m_hosts.size() ? m_hosts.at(row) : QString();
}

int HostMonitorModel::rowOf(const QString &host) const
{
    return int(m_hosts.indexOf(host));
}

int HostMonitorModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_hosts.size());
}

int HostMonitorModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant HostMonitorModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || !m_service)
        return {};
    const HostStats *s = m_service->stats(hostAt(index.row()));
    if (!s)
        return {};
    const Theme::Palette &c = Theme::colors();

    if (role == StateRole)
        return int(s->state);
    if (role == HistoryRole)
        return QVariant::fromValue(s->history);

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case Host:   return s->host;
        case Status: return HostStats::stateName(s->state);
        case Latency:
            if (s->lastRttMs)
                return msText(*s->lastRttMs);
            return s->checks == 0 ? QStringLiteral("Not tested") : QStringLiteral("No reply");
        case Availability:
            if (const auto a = s->availabilityPercent())
                return QStringLiteral("%1 %").arg(*a, 0, 'f', *a == 100.0 || *a == 0.0 ? 0 : 1);
            return QStringLiteral("Not tested");
        case Checks:
            return s->checks == 0 ? QStringLiteral("0")
                                  : QStringLiteral("%1 / %2").arg(s->successes).arg(s->checks);
        case LastCheck:   return timeText(s->lastCheck);
        case LastSuccess: return timeText(s->lastSuccess);
        case Range:
            if (s->minRttMs) {
                // Two decimals below 10 ms, so a fast LAN host does not read "0.0".
                const int d = *s->maxRttMs < 10 ? 2 : 1;
                return QStringLiteral("%1 / %2 / %3")
                    .arg(*s->minRttMs, 0, 'f', d).arg(*s->avgRttMs(), 0, 'f', d).arg(*s->maxRttMs, 0, 'f', d);
            }
            return s->checks == 0 ? QStringLiteral("Not tested") : QStringLiteral("Unavailable");
        }
    }

    if (role == Qt::ToolTipRole) {
        if (index.column() == Status) {
            switch (s->state) {
            case HostStats::State::Pending:    return QStringLiteral("Not checked yet in this session.");
            case HostStats::State::Online:     return QStringLiteral("The latest check got a reply.");
            case HostStats::State::Offline:    return QStringLiteral("The latest check got no reply: %1").arg(s->lastError);
            case HostStats::State::Unresolved: return QStringLiteral("The name could not be resolved: %1").arg(s->lastError);
            }
        }
        if (index.column() == Availability)
            return QStringLiteral("Checks answered / checks made since monitoring started in this session.");
        if (index.column() == Range)
            return QStringLiteral("Minimum / average / maximum round-trip time of the replies (ms).");
        if (index.column() == Host && !s->address.isEmpty() && s->address != s->host)
            return QStringLiteral("Resolved to %1").arg(s->address);
    }

    if (role == Qt::FontRole) {
        if (index.column() == Host)
            return Theme::uiFont(13, QFont::DemiBold);
        if (index.column() == Status)
            return Theme::uiFont(13, QFont::Medium);
        if (index.column() == Latency || index.column() == Availability || index.column() == Checks
            || index.column() == LastCheck || index.column() == LastSuccess || index.column() == Range)
            return Theme::monoFont(13);
    }

    if (role == Qt::ForegroundRole) {
        if (index.column() == Status) {
            switch (s->state) {
            case HostStats::State::Online:     return c.ok;
            case HostStats::State::Offline:    return c.failed;
            case HostStats::State::Unresolved: return c.stale;
            case HostStats::State::Pending:    return c.muted;
            }
        }
        if ((index.column() == Latency && !s->lastRttMs) || (index.column() == LastSuccess && !s->lastSuccess.isValid())
            || ((index.column() == Availability || index.column() == Range) && s->checks == 0))
            return c.muted;
    }
    if (role == Qt::TextAlignmentRole)
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    return {};
}

QVariant HostMonitorModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    static const char *names[] = {"Host", "Status", "Latency", "Last checks", "Availability", "Answered", "Last check",
                                  "Last success", "Min / avg / max ms"};
    return section >= 0 && section < ColumnCount ? QString::fromLatin1(names[section]) : QVariant();
}

void TrendDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    paintGround(painter, option, index);
    const auto history = index.data(HostMonitorModel::HistoryRole).value<QList<HostCheck>>();
    if (history.isEmpty())
        return;
    const Theme::Palette &c = Theme::colors();
    const QRectF area = QRectF(option.rect).adjusted(TableStyle::kPadding, 7, -TableStyle::kPadding, -8);
    constexpr double kStep = 5;
    const int n = qMin<int>(int(history.size()), int(area.width() / kStep));
    double most = 1;
    for (int i = int(history.size()) - n; i < history.size(); ++i)
        most = qMax(most, history.at(i).rttMs.value_or(0));
    for (int k = 0; k < n; ++k) {
        const HostCheck &check = history.at(history.size() - n + k);
        const double x = area.left() + k * kStep;
        const double h = check.rttMs ? qMax(2.0, area.height() * *check.rttMs / most) : 4;
        painter->fillRect(QRectF(x, area.bottom() - h, 3, h), check.rttMs ? c.accent : c.failed);
    }
}
