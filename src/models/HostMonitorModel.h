#pragma once

#include <QAbstractTableModel>

class MonitorService;

// Live table of monitored hosts. Rows follow the service's host list; cells
// update in place when a check for that host arrives.
class HostMonitorModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { Host, Status, Latency, Availability, Checks, LastCheck, LastSuccess, Range, ColumnCount };
    enum Role { StateRole = Qt::UserRole + 1 };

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
