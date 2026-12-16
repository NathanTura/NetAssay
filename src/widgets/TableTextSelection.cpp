#include "widgets/TableTextSelection.h"

#include "widgets/TableStyle.h"

#include <QClipboard>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QHeaderView>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QTableView>
#include <QTextLayout>

struct TableTextSelection::Cell
{
    RowDelegate::Text text;
    bool valid = false;

    // Character position under x. The "…" of a shortened text stands for all
    // the text it hides, so selecting it copies the rest too.
    int positionAt(int x) const
    {
        QTextLayout layout(text.shown, text.font);
        layout.beginLayout();
        const QTextLine line = layout.createLine();
        layout.endLayout();
        const int pos = line.isValid() ? line.xToCursor(x - text.box.left()) : 0;
        return text.shown != text.full && pos >= text.shown.size() ? int(text.full.size()) : pos;
    }
    bool contains(const QPoint &pos) const { return valid && !text.full.isEmpty() && text.box.contains(pos); }
};

TableTextSelection::TableTextSelection(QTableView *table)
    : QObject(table)
    , m_table(table)
{
    table->installEventFilter(this);
    table->viewport()->installEventFilter(this);
    table->viewport()->setMouseTracking(true);
}

const TableTextSelection *TableTextSelection::of(const QWidget *table)
{
    return table ? table->findChild<const TableTextSelection *>(Qt::FindDirectChildrenOnly) : nullptr;
}

TableTextSelection::Cell TableTextSelection::cellAt(const QModelIndex &index) const
{
    const auto *delegate = index.isValid() ? qobject_cast<const RowDelegate *>(m_table->itemDelegateForIndex(index)) : nullptr;
    if (!delegate || !delegate->hasSelectableText())
        return {};
    QStyleOptionViewItem option;
    option.initFrom(m_table);
    option.font = m_table->font();
    option.rect = m_table->visualRect(index);
    option.textElideMode = m_table->textElideMode();
    option.displayAlignment = Qt::AlignLeft | Qt::AlignVCenter;
    return {delegate->textOf(option, index), true};
}

QModelIndex TableTextSelection::indexNear(const QPoint &pos) const
{
    int row = m_table->rowAt(pos.y());
    if (row < 0) // above the first row or below the last
        row = pos.y() < 0 ? qMax(0, m_table->rowAt(0)) : m_table->model()->rowCount() - 1;
    return m_anchor.sibling(row, m_anchor.column());
}

std::pair<int, int> TableTextSelection::rangeIn(const QModelIndex &index, int textLength) const
{
    if (!m_anchor.isValid() || !m_caret.isValid() || index.column() != m_anchor.column())
        return {0, 0};
    const bool forward = std::pair(m_anchor.row(), m_anchorPos) <= std::pair(m_caret.row(), m_caretPos);
    const int firstRow = forward ? m_anchor.row() : m_caret.row();
    const int lastRow = forward ? m_caret.row() : m_anchor.row();
    if (index.row() < firstRow || index.row() > lastRow)
        return {0, 0};
    const int from = index.row() == firstRow ? (forward ? m_anchorPos : m_caretPos) : 0;
    const int to = index.row() == lastRow ? (forward ? m_caretPos : m_anchorPos) : textLength;
    const int start = qBound(0, from, textLength); // the value may have changed since
    return {start, qBound(start, to, textLength) - start};
}

QString TableTextSelection::selectedText() const
{
    if (!m_anchor.isValid() || !m_caret.isValid())
        return {};
    QStringList lines;
    for (int row = qMin(m_anchor.row(), m_caret.row()); row <= qMax(m_anchor.row(), m_caret.row()); ++row) {
        if (m_table->isRowHidden(row))
            continue;
        const QModelIndex index = m_anchor.sibling(row, m_anchor.column());
        const QString full = cellAt(index).text.full;
        const auto [start, length] = rangeIn(index, int(full.size()));
        if (length > 0)
            lines << full.mid(start, length);
    }
    return lines.join(QLatin1Char('\n'));
}

void TableTextSelection::select(const QModelIndex &from, int fromPos, const QModelIndex &to, int toPos)
{
    m_anchor = from;
    m_anchorPos = fromPos;
    m_caret = to;
    m_caretPos = toPos;
    m_table->viewport()->update();
}

void TableTextSelection::clear()
{
    m_dragging = false;
    if (m_anchor.isValid())
        select({}, 0, {}, 0);
}

QString TableTextSelection::rowText(const QModelIndex &index) const
{
    QStringList cells;
    const QHeaderView *header = m_table->horizontalHeader();
    for (int visual = 0; visual < header->count(); ++visual) { // in the order on screen
        const int column = header->logicalIndex(visual);
        const QString text = index.sibling(index.row(), column).data().toString();
        if (!m_table->isColumnHidden(column) && !text.isEmpty())
            cells << text;
    }
    return cells.join(QLatin1Char('\t'));
}

void TableTextSelection::showMenu(const QPoint &pos)
{
    const QModelIndex index = m_table->indexAt(pos);
    if (!index.isValid())
        return;
    const Cell cell = cellAt(index);
    if (rangeIn(index, int(cell.text.full.size())).second == 0) {
        clear();
        if (cell.valid && !cell.text.full.isEmpty()) // nothing selected here: take the whole value
            select(index, 0, index, int(cell.text.full.size()));
    }
    const QString selected = selectedText();
    const QString row = rowText(index);
    auto *menu = new QMenu(m_table);
    menu->setObjectName(QStringLiteral("tableCopyMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    QAction *copy = menu->addAction(QStringLiteral("Copy"), this, [selected] { QGuiApplication::clipboard()->setText(selected); });
    copy->setEnabled(!selected.isEmpty());
    QAction *copyRow = menu->addAction(QStringLiteral("Copy row"), this, [row] { QGuiApplication::clipboard()->setText(row); });
    copyRow->setEnabled(!row.isEmpty());
    menu->popup(m_table->viewport()->mapToGlobal(pos));
}

bool TableTextSelection::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_table) {
        if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->matches(QKeySequence::Copy)) {
            const QString text = selectedText();
            if (text.isEmpty())
                return false; // Qt copies the current cell
            QGuiApplication::clipboard()->setText(text);
            return true;
        }
        if (event->type() == QEvent::ContextMenu) { // the menu key
            showMenu(m_table->visualRect(m_table->currentIndex()).center());
            return true;
        }
        if (event->type() == QEvent::FocusOut) {
            const Qt::FocusReason reason = static_cast<QFocusEvent *>(event)->reason();
            if (reason != Qt::PopupFocusReason && reason != Qt::ActiveWindowFocusReason)
                clear();
        }
        return false;
    }

    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        const auto *e = static_cast<QMouseEvent *>(event);
        if (e->button() != Qt::LeftButton)
            break;
        clear();
        const QModelIndex index = m_table->indexAt(e->position().toPoint());
        const Cell cell = cellAt(index);
        if (cell.valid && !cell.text.full.isEmpty()) {
            const int pos = cell.positionAt(e->position().toPoint().x());
            select(index, pos, index, pos);
            m_dragging = true;
            m_table->setFocus(Qt::MouseFocusReason); // so that Ctrl+C arrives here
        }
        break; // the table still selects the row
    }
    case QEvent::MouseMove: {
        const auto *e = static_cast<QMouseEvent *>(event);
        const QPoint pos = e->position().toPoint();
        if (m_dragging && (e->buttons() & Qt::LeftButton) && m_anchor.isValid()) {
            const QModelIndex index = indexNear(pos);
            const Cell cell = cellAt(index);
            if (cell.valid) {
                m_caret = index;
                m_caretPos = cell.positionAt(pos.x());
                m_table->viewport()->update();
            }
            return true; // keeps the row selection where the drag began
        }
        if (cellAt(m_table->indexAt(pos)).contains(pos))
            m_table->viewport()->setCursor(Qt::IBeamCursor);
        else
            m_table->viewport()->unsetCursor();
        break;
    }
    case QEvent::MouseButtonRelease:
        m_dragging = false;
        break;
    case QEvent::MouseButtonDblClick: {
        const QPoint pos = static_cast<QMouseEvent *>(event)->position().toPoint();
        const QModelIndex index = m_table->indexAt(pos);
        const Cell cell = cellAt(index);
        if (!cell.contains(pos))
            break;
        // A word ends at a space, so that an address is one word.
        const QString &full = cell.text.full;
        int start = qMin(cell.positionAt(pos.x()), int(full.size()) - 1);
        if (full.at(start).isSpace())
            break;
        int end = start;
        while (start > 0 && !full.at(start - 1).isSpace())
            --start;
        while (end < full.size() && !full.at(end).isSpace())
            ++end;
        select(index, start, index, end);
        break;
    }
    case QEvent::ContextMenu:
        showMenu(static_cast<QContextMenuEvent *>(event)->pos());
        return true;
    default:
        break;
    }
    return false;
}
