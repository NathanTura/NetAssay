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

protected:
    // Selection, hover and the hairline.
    static void paintGround(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index);
};
