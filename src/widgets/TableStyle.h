#pragma once

#include <QStyledItemDelegate>

class QTableView;

// How every table in the application looks: quiet header, hairline between rows,
// one continuous highlight for the selected row and the row under the mouse.
namespace TableStyle {

constexpr int kRowHeight = 38;
constexpr int kPadding = 12; // left and right of the text in a cell

void apply(QTableView *table, int rowHeight = kRowHeight);

// Exact height of header and rows, for tables that scroll with their page.
int fullHeight(const QTableView *table, int minimumRows = 1);

} // namespace TableStyle

// Paints one cell completely, so a row reads as one surface without cell edges.
class RowDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    // The text of a cell and where it is drawn, for selecting it with the mouse.
    struct Text
    {
        QString full;
        QString shown; // shortened with "…" when the column is too narrow
        QFont font;
        QRect box; // exactly around the shown text, full height of the cell
    };
    Text textOf(const QStyleOptionViewItem &option, const QModelIndex &index) const;
    virtual bool hasSelectableText() const { return true; } // false for cells that draw a picture

protected:
    // Selection, hover and the hairline.
    static void paintGround(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index);
};
