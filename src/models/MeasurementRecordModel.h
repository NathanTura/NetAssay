#pragma once

#include "core/Measurement.h"

#include <QAbstractTableModel>
#include <QList>

// One quantity the Dashboard reports, plus the teaching notes shown in the
// method panel when the row is selected.
struct QuantitySpec
{
    QString number;      // "01" .. used to refer to rows ("see row 06")
    QString quantity;    // "Average latency"
    QString unit;        // "ms"
    QString command;     // the full command, shown in the table and the method panel
    QString tool;        // package / program
    QString needsSudo;   // "No", "Yes", or an explanation
    QString reads;       // which part of the output is used
    QString explanation; // what the measurement means, in plain words
    QString phase;       // "Phase 5" - when the app starts measuring it
    int staleAfterSeconds = 300; // an OK value older than this is shown as STALE
};

// The Dashboard's measurement record: one row per quantity.
// Rows never move and columns never change; only cells update in place.
class MeasurementRecordModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { Number, Quantity, Value, Unit, Method, Collected, Status, ColumnCount };
    enum Role { StateRole = Qt::UserRole + 1 };

    explicit MeasurementRecordModel(QList<QuantitySpec> specs, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    const QuantitySpec &spec(int row) const { return m_specs.at(row); }
    const Measurement &measurement(int row) const { return m_measurements.at(row); }

    // Updates one row's measurement in place (fixed cells).
    void setMeasurement(int row, const Measurement &measurement);

    // Rows whose value is shown (Ok or Stale).
    int measuredCount() const;

    // Turns OK rows older than their freshness limit into STALE. Returns how
    // many rows changed. Called on a timer by the Dashboard.
    int markStale(const QDateTime &nowUtc);

    // When the Unit column is hidden (narrow window), measured values carry
    // their unit inside the Value cell instead ("23.4 ms", "25%", "94.2 Mbps").
    void setUnitInValue(bool on);
    bool unitInValue() const { return m_unitInValue; }

    void setSpecs(const QList<QuantitySpec> &specs); // same rows, new descriptions

signals:
    void summaryChanged();

private:
    QList<QuantitySpec> m_specs;
    QList<Measurement> m_measurements;
    bool m_unitInValue = false;
};

// The quantities listed on the Dashboard, in order.
QList<QuantitySpec> dashboardQuantities(const QString &pingTarget = QStringLiteral("1.1.1.1"));
