#pragma once

#include <QObject>
#include <QPersistentModelIndex>

class QMenu;
class QTableView;

// Lets the text in a table be selected like text on a page: drag over it, or
// double-click a word, then Ctrl+C or right-click and Copy. A drag may run over
// several rows of the same column, which copies one value per line.
// Clicking still selects the row. TableStyle::apply() adds this to every table.
class TableTextSelection : public QObject
{
    Q_OBJECT

public:
    explicit TableTextSelection(QTableView *table);

    static const TableTextSelection *of(const QWidget *table);

    // The selected characters of one cell: start and length, length 0 for none.
    std::pair<int, int> rangeIn(const QModelIndex &index, int textLength) const;

    QString selectedText() const;
    bool hasSelection() const { return !selectedText().isEmpty(); }
    void clear();

    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Cell; // the text of a cell, laid out as RowDelegate paints it
    Cell cellAt(const QModelIndex &index) const;
    QModelIndex indexNear(const QPoint &pos) const; // in the column of the drag
    QString rowText(const QModelIndex &index) const;
    void select(const QModelIndex &from, int fromPos, const QModelIndex &to, int toPos);
    void showMenu(const QPoint &pos);

    QTableView *m_table;
    QPersistentModelIndex m_anchor; // where the drag began
    QPersistentModelIndex m_caret;  // where it is now
    int m_anchorPos = 0;
    int m_caretPos = 0;
    bool m_dragging = false;
};
