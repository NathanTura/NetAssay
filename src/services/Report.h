#pragma once

#include "core/Measurement.h"

#include <QJsonObject>
#include <QList>
#include <QStringList>

class SessionRecord;

struct ReportTable
{
    QString title;
    QStringList columns;
    QList<QStringList> rows;
};

struct ReportSection
{
    QString id;
    QString title;
    MeasurementState state = MeasurementState::NotTested;
    QDateTime collectedAt;
    QStringList sources; // the commands that produced it
    QString message;     // the real error, or what "not tested" means here
    QList<std::pair<QString, QString>> facts;
    QList<ReportTable> tables;
    QStringList notes;
};

// A network report: every section the brief asks for, always in the same order.
// A section that was never measured stays in the report and says so.
struct Report
{
    QDateTime createdAt;
    QDateTime sessionStartedAt;
    QString appVersion;
    QString distro;
    QList<ReportSection> sections;
    QJsonObject raw; // unchanged script results, for the JSON format

    static Report build(const SessionRecord &record, const QDateTime &now);

    const ReportSection *section(const QString &id) const;

    // The same report without MAC addresses, the hostname, and the IPv6
    // addresses made from a MAC address. For sharing.
    Report withoutIdentity() const;

    QString toText() const;
    QByteArray toJson() const;
    QByteArray toPdf() const;
    QString toHtml() const; // one file, no scripts and nothing loaded from the internet

    static constexpr int kFreshSeconds = 5 * 60;       // addresses, ports, counters
    static constexpr int kSpeedFreshSeconds = 60 * 60; // as on the Dashboard
};
