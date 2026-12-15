#pragma once

#include <QDateTime>
#include <QString>
#include <QVariant>

// The data-integrity model from the implementation plan (section 4).
//
// Every value the app shows is a Measurement. A value is only displayed as a
// number when it was really measured (Ok) or was measured earlier and is now
// older than its freshness limit (Stale). Every other state shows words, never
// a made-up number or a zero.
enum class MeasurementState {
    NotTested,   // nothing has been run yet
    Pending,     // the command is running now
    Ok,          // measured successfully, value is current
    Failed,      // the command ran and failed; error holds the real message
    Unavailable, // cannot be measured here (missing tool, permission, interface)
    Stale        // measured earlier, older than its freshness limit
};

struct Measurement
{
    MeasurementState state = MeasurementState::NotTested;
    QVariant value;        // meaningful only for Ok and Stale
    QString unit;          // "ms", "Mbps", "%", ...
    QString source;        // the exact command or file that produced the value
    QDateTime collectedAt; // UTC; invalid when never collected
    QString error;         // real error text (Failed) or reason (Unavailable)
};

namespace MeasurementText {

// Upper-case word printed inside a status stamp, e.g. "NOT TESTED".
QString stateLabel(MeasurementState state);

// One sentence explaining what the state means (legend, tooltips, screen readers).
QString stateMeaning(MeasurementState state);

// Two or three words for the legend under the table (full meaning in tooltips).
QString stateShort(MeasurementState state);

// What a Value cell shows. Never a number unless state is Ok or Stale.
QString valueText(const Measurement &m);

// What a Collected cell shows: "Never", the local time (today) or the date (earlier).
QString collectedText(const Measurement &m);

// Full local date and time, for tooltips and reports.
QString collectedFull(const Measurement &m);

} // namespace MeasurementText
