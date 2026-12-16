#pragma once

#include "services/MonitorService.h"
#include "widgets/TableStyle.h"

#include <QAbstractTableModel>

class MonitorService;

// Live table of monitored hosts. Rows follow the service's host list; cells
// update in place when a check for that host arrives.
class HostMonitorModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { Host, Status, Latency, Trend, Availability, Checks, LastCheck, LastSuccess, Range, ColumnCount };
    enum Role { StateRole = Qt::UserRole + 1, HistoryRole }; // HistoryRole: QList<HostCheck>

    explicit HostMonitorModel(MonitorService *service, QObject *parent = nullptr);

    QString hostAt(int row) const;
    int rowOf(const QString &host) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    MonitorService *m_service;
    QStringList m_hosts;
};

// Draws the last checks of a host in its row: height is latency, a short red
// mark is a check without an answer.
class TrendDelegate : public RowDelegate
{
    Q_OBJECT

public:
    using RowDelegate::RowDelegate;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {190, 30}; }
    bool hasSelectableText() const override { return false; }
};
