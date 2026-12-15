#pragma once

#include "services/ConnectionsService.h"

#include <QAbstractTableModel>
#include <QSortFilterProxyModel>

// All sockets from one snapshot. Sorting uses numeric values for ports and
// queues (SortRole), not their text.
class SocketModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { Protocol, State, LocalAddress, LocalPort, PeerAddress, PeerPort, Process, Pid, RecvQ, SendQ,
                  ColumnCount };
    enum Role { SortRole = Qt::UserRole + 1, ListeningRole, StateRole, SearchRole };

    using QAbstractTableModel::QAbstractTableModel;

    void setSnapshot(const SocketSnapshot &snapshot);
    const SocketEntry &entryAt(int row) const { return m_rows.at(row); }

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    QList<SocketEntry> m_rows;
};

// Filters sockets by kind (all / listening / established / other) and by text
// (address, port, process or state).
class SocketFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    enum class Kind { All, Listening, Established, Other };

    using QSortFilterProxyModel::QSortFilterProxyModel;

    void setKind(Kind kind);
    void setText(const QString &text);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    Kind m_kind = Kind::All;
    QString m_text;
};
