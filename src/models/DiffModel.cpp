#include "models/DiffModel.h"

#include "ui/Theme.h"

void DiffModel::setRows(const QList<DiffRow> &rows)
{
    beginResetModel();
    m_all = rows;
    rebuild();
    endResetModel();
}

void DiffModel::setOnlyDifferences(bool only)
{
    beginResetModel();
    m_onlyDifferences = only;
    rebuild();
    endResetModel();
}

void DiffModel::rebuild()
{
    m_shown.clear();
    for (int i = 0; i < m_all.size(); ++i) {
        if (!m_onlyDifferences || m_all.at(i).kind != DiffRow::Kind::Same)
            m_shown << i;
    }
}

int DiffModel::nextDifference(int row) const
{
    const int n = int(m_shown.size());
    for (int step = 1; step <= n; ++step) {
        const int r = (qMax(row, -1) + step) % n;
        const bool starts = r == 0 || rowAt(r - 1).kind == DiffRow::Kind::Same || m_shown.at(r - 1) != m_shown.at(r) - 1;
        if (rowAt(r).kind != DiffRow::Kind::Same && starts)
            return r;
    }
    return -1;
}

int DiffModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_shown.size()); }
int DiffModel::columnCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : ColumnCount; }

QVariant DiffModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_shown.size())
        return {};
    const DiffRow &r = rowAt(index.row());
    using K = DiffRow::Kind;
    const auto tidy = [](QString text) { // tabs as spaces, and a visible sign for a Windows line ending
        text.replace(QLatin1Char('\t'), QStringLiteral("    "));
        if (text.endsWith(QLatin1Char('\r')))
            text.replace(text.size() - 1, 1, QStringLiteral(" ␍"));
        return text;
    };
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case LineA: return r.lineA ? QString::number(r.lineA) : QString();
        case LineB: return r.lineB ? QString::number(r.lineB) : QString();
        case TextA: return tidy(r.a);
        case TextB: return tidy(r.b);
        case Mark:
            return r.kind == K::Modified ? QStringLiteral("~") : r.kind == K::Removed ? QStringLiteral("−")
                 : r.kind == K::Added ? QStringLiteral("+") : QString();
        }
        break;
    case Qt::ToolTipRole:
    case Qt::AccessibleDescriptionRole:
        return r.kind == K::Modified ? QStringLiteral("Modified line") : r.kind == K::Removed ? QStringLiteral("Removed: only in file A")
             : r.kind == K::Added ? QStringLiteral("Added: only in file B") : QVariant();
    case Qt::BackgroundRole: {
        if (r.kind == K::Same)
            return {};
        const Theme::Palette &c = Theme::colors();
        QColor tint = r.kind == K::Modified ? c.stale : r.kind == K::Removed ? c.failed : c.ok;
        tint.setAlpha(34);
        return tint;
    }
    case Qt::FontRole:
        return Theme::monoFont(12, index.column() == Mark ? QFont::Bold : QFont::Normal);
    case Qt::ForegroundRole:
        if (index.column() == LineA || index.column() == LineB)
            return Theme::colors().muted;
        break;
    case Qt::TextAlignmentRole:
        return index.column() == Mark ? int(Qt::AlignCenter) : int(Qt::AlignLeft | Qt::AlignVCenter);
    }
    return {};
}

QVariant DiffModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || section < 0 || section >= ColumnCount)
        return {};
    if (role == Qt::TextAlignmentRole)
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    if (role != Qt::DisplayRole)
        return {};
    static const char *names[] = {"Line", "File A", "", "Line", "File B"};
    return QString::fromLatin1(names[section]);
}
