#pragma once

#include "services/UtilitiesService.h"

#include <QAbstractTableModel>

// Two files side by side: line number and text of A, a mark, then B.
class DiffModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { LineA, TextA, Mark, LineB, TextB, ColumnCount };

    using QAbstractTableModel::QAbstractTableModel;

    void setRows(const QList<DiffRow> &rows);
    void setOnlyDifferences(bool only);
    // The first row of the next group of differences after `row`, wrapping around; -1 if there is none.
    int nextDifference(int row) const;
    const DiffRow &rowAt(int row) const { return m_all.at(m_shown.at(row)); }

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    void rebuild();

    QList<DiffRow> m_all;
    QList<int> m_shown;
    bool m_onlyDifferences = false;
};
