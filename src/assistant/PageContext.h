#pragma once

#include "core/Measurement.h"

#include <QJsonObject>
#include <QList>
#include <QStringList>

// What a page shows at one moment, as data: the only thing the assistant knows.
// An explanation can use a value only when it is in here, with its state, time
// and source, so nothing can be explained that was not really on the screen.

struct ContextFact
{
    QString id;           // "gateway"; stable, for code
    QString label;        // "Default gateway"
    Measurement value;
    QString meaning;      // what the quantity is, in plain words (may be empty)
    bool personal = false; // names this PC or its owner, or is content of traffic

    bool known() const { return (value.state == MeasurementState::Ok || value.state == MeasurementState::Stale) && value.value.isValid(); }
    QString text() const;  // "23.4 ms", or the word for the state. Never a number that was not measured.
    double number() const { return value.value.toDouble(); } // only when known()
};

struct ContextTable
{
    QString id;
    QString title;
    QStringList columns;
    QList<QStringList> rows;
    int total = 0;          // how many there are, when not all are listed
    bool personal = false;
};

struct PageContext
{
    // Where the values come from. A simulation is never mixed with measurements.
    enum class Origin { Ubuntu, Simulation, Calculation, ThisPc };

    QString page;  // id from the PageRegistry
    QString title;
    QString part;  // the open tab, when the page has tabs
    Origin origin = Origin::Ubuntu;
    QDateTime takenAt;  // when the page was looked at
    QDateTime readAt;   // when its data was collected; invalid when there is none
    bool busy = false;  // a measurement of this page is running

    QList<ContextFact> facts;
    QList<ContextTable> tables;

    QString selectionKind;  // "interface", "socket", "host", "packet", "device", "cable", "measurement"
    QString selectionName;  // "eth0"
    QList<ContextFact> selection;

    QStringList errors; // word for word
    QStringList limits; // what this page cannot know

    const ContextFact *fact(const QString &id) const;
    const ContextFact *selected(const QString &id) const;
    const ContextTable *table(const QString &id) const;
    bool knows(const QString &id) const;       // the fact exists and has a value
    QString text(const QString &id) const;     // its text, or empty

    ContextFact &add(const QString &id, const QString &label, const Measurement &value, const QString &meaning = {});

    static QString originText(Origin origin);

    // The same without anything personal.
    PageContext withoutPersonal() const;
    QJsonObject toJson() const;
};

// "12 seconds ago", "3 minutes ago", "on 14 December at 10:20".
QString timeAgo(const QDateTime &then, const QDateTime &now);
