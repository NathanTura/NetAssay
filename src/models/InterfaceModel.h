#pragma once

#include "services/NetworkService.h"

#include <QAbstractTableModel>

// Interfaces table on the Network page. When the same interfaces come back in
// the same order, cells update in place (rows never jump).
class InterfaceModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    // IPv6 addresses are listed in the interface details below the table.
    enum Column { Name, State, Ipv4, Mac, Mtu, Received, Sent, RxRate, TxRate, ColumnCount };

    using QAbstractTableModel::QAbstractTableModel;

    void setSnapshot(const NetworkSnapshot &snapshot);
    const NetInterface &interfaceAt(int row) const { return m_rows.at(row); }

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    QList<NetInterface> m_rows;
    bool m_hasRates = false;
};

// Routing table on the Network page.
class RouteModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { Family, Destination, Gateway, Device, Protocol, Scope, Source, Metric, ColumnCount };

    using QAbstractTableModel::QAbstractTableModel;

    void setRoutes(const QList<Route> &routes);

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    QList<Route> m_routes;
};
