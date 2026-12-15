#pragma once

#include <QList>
#include <QWidget>

class QGridLayout;

// The status vocabulary under a table: every mark once.
// The full meaning of each state is in the stamp's tooltip.
class StatusLegend : public QWidget
{
    Q_OBJECT

public:
    explicit StatusLegend(QWidget *parent = nullptr);

    // Marks per row (6 normally, 3 when narrow).
    void setColumns(int columns);
    int columns() const { return m_columns; }

private:
    QGridLayout *m_grid = nullptr;
    QList<QWidget *> m_stamps;
    int m_columns = 0;
};
