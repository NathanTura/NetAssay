#pragma once

#include "services/PacketService.h"

#include <QAbstractTableModel>

// The packet list: one row per packet, exactly as TShark decoded it.
class PacketModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { Number, Time, Source, SourcePort, Destination, DestinationPort, Protocol, Length, Flags, Name,
                  Info, ColumnCount };

    using QAbstractTableModel::QAbstractTableModel;

    void setPackets(const QList<PacketSummary> &packets);
    void appendPackets(const QList<PacketSummary> &packets);
    const QList<PacketSummary> &packets() const { return m_rows; }
    const PacketSummary &packetAt(int row) const { return m_rows.at(row); }

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    QList<PacketSummary> m_rows;
};
