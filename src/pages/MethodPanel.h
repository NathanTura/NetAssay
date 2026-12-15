#pragma once

#include "core/Measurement.h"

#include <QWidget>

struct QuantitySpec;
class QGridLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class StatusStamp;

// The inspector of the Dashboard: everything about the selected measurement.
// First what was measured (status, value, time, the full error), then how: the
// exact command, the tool, what is read from its output and what it means.
//
// Beside the table in a wide window; under it in a narrow one ("compact").
class MethodPanel : public QWidget
{
    Q_OBJECT

public:
    explicit MethodPanel(QWidget *parent = nullptr);

    void showQuantity(const QuantitySpec &spec);
    void showMeasurement(const Measurement &measurement);
    QString shownTitle() const;
    QString shownCommand() const;
    QString shownError() const; // empty when there is none

    void setCompact(bool compact);
    bool isCompact() const { return m_compact; }

    // While the panel slides open its content keeps this width, so text does not reflow.
    void holdContentWidth(int width); // 0: follow the panel again

signals:
    void closeRequested();

private:
    QScrollArea *m_scroll = nullptr;
    QGridLayout *m_body = nullptr;
    QWidget *m_measured = nullptr;
    QWidget *m_how = nullptr;
    bool m_compact = false;
    QString m_unit;

    QLabel *m_title = nullptr;
    StatusStamp *m_status = nullptr;
    QLabel *m_value = nullptr;
    QLabel *m_collected = nullptr;
    QLabel *m_error = nullptr;
    QLabel *m_command = nullptr;
    QPushButton *m_copy = nullptr;
    QLabel *m_tool = nullptr;
    QLabel *m_sudo = nullptr;
    QLabel *m_reads = nullptr;
    QLabel *m_unitLabel = nullptr;
    QLabel *m_text = nullptr;
};
