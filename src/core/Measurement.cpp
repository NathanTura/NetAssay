#include "core/Measurement.h"

namespace MeasurementText {

QString stateLabel(MeasurementState state)
{
    switch (state) {
    case MeasurementState::NotTested:   return QStringLiteral("NOT TESTED");
    case MeasurementState::Pending:     return QStringLiteral("PENDING");
    case MeasurementState::Ok:          return QStringLiteral("OK");
    case MeasurementState::Failed:      return QStringLiteral("FAILED");
    case MeasurementState::Unavailable: return QStringLiteral("UNAVAILABLE");
    case MeasurementState::Stale:       return QStringLiteral("STALE");
    }
    return QStringLiteral("UNKNOWN");
}

QString stateMeaning(MeasurementState state)
{
    switch (state) {
    case MeasurementState::NotTested:
        return QStringLiteral("No measurement has been taken yet.");
    case MeasurementState::Pending:
        return QStringLiteral("The command is running now.");
    case MeasurementState::Ok:
        return QStringLiteral("Measured successfully; the value is current.");
    case MeasurementState::Failed:
        return QStringLiteral("The command ran and failed; its real error is shown.");
    case MeasurementState::Unavailable:
        return QStringLiteral("Cannot be measured here: a tool, permission or interface is missing.");
    case MeasurementState::Stale:
        return QStringLiteral("Measured earlier and now older than its freshness limit.");
    }
    return {};
}

QString stateShort(MeasurementState state)
{
    switch (state) {
    case MeasurementState::NotTested:   return QStringLiteral("Not run yet");
    case MeasurementState::Pending:     return QStringLiteral("Running now");
    case MeasurementState::Ok:          return QStringLiteral("Measured, current");
    case MeasurementState::Failed:      return QStringLiteral("Command failed");
    case MeasurementState::Unavailable: return QStringLiteral("Cannot run here");
    case MeasurementState::Stale:       return QStringLiteral("Older than its limit");
    }
    return {};
}

QString valueText(const Measurement &m)
{
    switch (m.state) {
    case MeasurementState::NotTested:
        return QStringLiteral("Not tested");
    case MeasurementState::Pending:
        return QStringLiteral("Measuring…");
    case MeasurementState::Unavailable:
        return QStringLiteral("Unavailable");
    case MeasurementState::Failed:
        return m.error.isEmpty() ? QStringLiteral("Failed") : m.error;
    case MeasurementState::Ok:
    case MeasurementState::Stale:
        // A successful state without a value is a programming error; say so
        // instead of printing an empty cell or a zero.
        return m.value.isValid() ? m.value.toString() : QStringLiteral("(no value recorded)");
    }
    return {};
}

QString collectedText(const Measurement &m)
{
    if (!m.collectedAt.isValid())
        return QStringLiteral("Never");
    const QDateTime local = m.collectedAt.toLocalTime();
    // Today: the time is enough. Earlier: the date (full time is in collectedFull).
    if (local.date() == QDate::currentDate())
        return local.toString(QStringLiteral("HH:mm:ss"));
    return local.toString(QStringLiteral("yyyy-MM-dd"));
}

QString collectedFull(const Measurement &m)
{
    if (!m.collectedAt.isValid())
        return QStringLiteral("Never collected");
    return m.collectedAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
           + QStringLiteral(" (local time)");
}

} // namespace MeasurementText
