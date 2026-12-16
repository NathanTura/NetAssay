#include "widgets/TableStyle.h"

#include "ui/Theme.h"
#include "widgets/TableTextSelection.h"

#include <QHeaderView>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QTableView>
#include <QTextLayout>

namespace {

const char kHoverRow[] = "hoverRow";

// Remembers the row under the mouse; Qt itself only knows the cell.
class RowHover : public QObject
{
public:
    explicit RowHover(QTableView *table)
        : QObject(table)
        , m_table(table)
    {
        table->viewport()->installEventFilter(this);
        table->viewport()->setMouseTracking(true);
    }

    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::MouseMove)
            setRow(m_table->rowAt(static_cast<QMouseEvent *>(event)->position().toPoint().y()));
        else if (event->type() == QEvent::Leave || event->type() == QEvent::Wheel)
            setRow(-1);
        return false;
    }

private:
    void setRow(int row)
    {
        if (m_table->selectionMode() == QAbstractItemView::NoSelection)
            row = -1; // nothing to click, so nothing to promise
        if (m_table->property(kHoverRow).toInt() == row + 1)
            return;
        m_table->setProperty(kHoverRow, row + 1); // 0: none
        m_table->viewport()->update();
    }
    QTableView *m_table;
};

} // namespace

void TableStyle::apply(QTableView *table, int rowHeight)
{
    table->setItemDelegate(new RowDelegate(table));
    table->setShowGrid(false);
    table->setWordWrap(false);
    table->setTextElideMode(Qt::ElideRight);
    table->setFrameShape(QFrame::NoFrame);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(rowHeight);
    table->verticalHeader()->setMinimumSectionSize(20);
    table->horizontalHeader()->setHighlightSections(false);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    new RowHover(table);
    new TableTextSelection(table);
}

int TableStyle::fullHeight(const QTableView *table, int minimumRows)
{
    const int rows = qMax(minimumRows, table->model() ? table->model()->rowCount() : 0);
    return table->horizontalHeader()->sizeHint().height() + rows * table->verticalHeader()->defaultSectionSize()
           + 2 * table->frameWidth();
}

void RowDelegate::paintGround(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index)
{
    const Theme::Palette &c = Theme::colors();
    const QVariant own = index.data(Qt::BackgroundRole);
    if (own.canConvert<QBrush>())
        painter->fillRect(option.rect, own.value<QBrush>());
    if (option.state & QStyle::State_Selected)
        painter->fillRect(option.rect, c.selection);
    else if (option.widget && option.widget->property(kHoverRow).toInt() == index.row() + 1 && !own.isValid())
        painter->fillRect(option.rect, c.hover);
    painter->fillRect(QRect(option.rect.left(), option.rect.bottom(), option.rect.width(), 1), c.ruleSoft);
}

void RowDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    painter->save();
    paintGround(painter, option, index);

    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index); // font, colour, alignment and text from the model
    painter->setFont(opt.font);
    const QVariant colour = index.data(Qt::ForegroundRole);
    painter->setPen(colour.canConvert<QBrush>() ? colour.value<QBrush>().color() : Theme::colors().ink);
    const QRect box = option.rect.adjusted(TableStyle::kPadding, 0, -TableStyle::kPadding / 2, -1);
    const auto draw = [&] {
        painter->drawText(box, int(opt.displayAlignment) | Qt::TextSingleLine,
                          opt.fontMetrics.elidedText(opt.text, opt.textElideMode, box.width()));
    };
    draw();

    if (const TableTextSelection *selection = TableTextSelection::of(option.widget)) {
        const Text text = textOf(option, index);
        const auto [start, length] = selection->rangeIn(index, int(text.full.size()));
        if (length > 0) {
            QTextLayout layout(text.shown, text.font);
            layout.beginLayout();
            const QTextLine line = layout.createLine();
            layout.endLayout();
            const int end = start + length == text.full.size() ? int(text.shown.size()) : start + length;
            const double left = text.box.left() + line.cursorToX(qMin(start, int(text.shown.size())));
            const double right = text.box.left() + line.cursorToX(qMin(end, int(text.shown.size())));
            const int height = QFontMetrics(text.font).height() + 2;
            const QRectF mark(left, box.center().y() - height / 2, right - left, height);
            painter->setClipRect(mark);
            painter->fillRect(mark, Theme::colors().accent);
            painter->setPen(Theme::colors().onAccent);
            draw();
        }
    }
    painter->restore();
}

RowDelegate::Text RowDelegate::textOf(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    const QFontMetrics metrics(opt.font);
    const QRect space = option.rect.adjusted(TableStyle::kPadding, 0, -TableStyle::kPadding / 2, -1);
    Text text{opt.text, metrics.elidedText(opt.text, opt.textElideMode, space.width()), opt.font, {}};
    const QSize size(qMin(metrics.horizontalAdvance(text.shown), space.width()), space.height());
    text.box = QStyle::alignedRect(opt.direction, opt.displayAlignment, size, space);
    return text;
}

QSize RowDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    return {QFontMetrics(opt.font).horizontalAdvance(opt.text) + 2 * TableStyle::kPadding + 2,
            QFontMetrics(opt.font).height() + 12};
}
