#pragma once

#include <QList>
#include <QString>

// The list of pages, in navigation order. MainWindow builds both the
// navigation rail and the page stack from this one list, so the two can never
// drift apart.

struct PlannedCommand
{
    QString command; // exact command line the page will run inside WSL
    QString purpose; // what it tells the learner
};

struct PageInfo
{
    QString id;          // stable identifier, e.g. "diagnostics"
    QString title;       // navigation and header title
    QString group;       // navigation group heading
    QString description; // one line under the page title
    int phase = 0;       // development phase that implements the page
    bool simulated = false;
    QList<PlannedCommand> commands;
    QString note;        // extra honest note for pages that run no commands
};

namespace PageRegistry {

const QList<PageInfo> &pages();
int indexOf(const QString &id); // -1 if unknown

} // namespace PageRegistry
