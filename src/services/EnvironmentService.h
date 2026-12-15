#pragma once

#include "core/Measurement.h"
#include "core/WslRunner.h"

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <optional>

// The parsed result of backend/system/env_check.sh.
struct EnvironmentInfo
{
    struct Tool
    {
        QString name;
        QString path; // empty when not installed
        bool present = false;
        bool required = false;
        int neededFromPhase = 0;
    };

    QString envelopeStatus; // "ok" or "partial"
    QDateTime collectedAt;  // UTC, from the envelope
    QStringList sources;
    QStringList errors;     // error messages from the envelope

    QString distroId;
    QString distroVersion;
    QString distroPretty;
    QString kernel;
    QString machine;
    QString hostname;
    QString user;
    QStringList groups;

    bool isWsl = false;
    QString networkingMode; // "nat", "mirrored", ... or "unknown"
    QString init;

    QList<Tool> tools;

    QString pingCapabilities;
    bool pingUnprivileged = false;

    bool tsharkPresent = false;
    QString tsharkVersionLine; // e.g. "TShark (Wireshark) 4.6.4."
    bool canCapture = false;
    QString captureReason;

    // Parses an env_check envelope. Returns nullopt (and sets *error) if the
    // envelope is not from env_check or lacks required fields.
    static std::optional<EnvironmentInfo> fromEnvelope(const QJsonObject &envelope, QString *error);

    QStringList missingRequiredTools() const;
    const Tool *tool(const QString &name) const;

    // Dashboard row "TShark available" as a measurement derived from this check.
    Measurement tsharkMeasurement() const;
};

// Runs the environment check through the WslRunner.
class EnvironmentService : public QObject
{
    Q_OBJECT

public:
    explicit EnvironmentService(WslRunner *runner, QObject *parent = nullptr);

    void check();
    bool isChecking() const { return m_checking; }
    const std::optional<EnvironmentInfo> &lastInfo() const { return m_last; }

    static constexpr int kTimeoutMs = 30000; // first WSL start can take several seconds

signals:
    void checkStarted();
    void checked(const EnvironmentInfo &info, const ScriptResult &result);
    void checkFailed(const ScriptResult &result);

private:
    WslRunner *m_runner;
    bool m_checking = false;
    std::optional<EnvironmentInfo> m_last;
};

// Measurement for the TShark row when the check itself failed.
Measurement tsharkMeasurementForFailure(const ScriptResult &result);
