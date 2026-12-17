#pragma once

#include <QList>
#include <QString>

// The list of pages, in navigation order. MainWindow builds both the
// navigation rail and the page stack from this one list, so the two can never
// drift apart.

struct PageInfo
{
    QString id;          // stable identifier, e.g. "diagnostics"
    QString title;       // navigation and header title
    QString group;       // navigation group heading
    QString description; // one line under the page title
    bool simulated = false;
};

namespace PageRegistry {

const QList<PageInfo> &pages();
int indexOf(const QString &id); // -1 if unknown

} // namespace PageRegistry
