#pragma once

#include "services/SpeedTestService.h"

#include <QWidget>

class HoldButton;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;
class StatePanel;
class SpeedDial;
class SpeedHistory;
class StatusStamp;

// Speed test (Phase 9): download, upload and latency from
// backend/speedtest/speedtest.sh, with live progress and a saved history.
class SpeedTestPage : public QWidget
{
    Q_OBJECT

public:
    explicit SpeedTestPage(SpeedTestService *service, QWidget *parent = nullptr);

    void showProgress(const SpeedProgress &progress);
    void showResult(const SpeedTestResult &result);
    void showFailure(const ScriptResult &result);

    SpeedDial *runButton() const { return m_run; }
    QSpinBox *limitBox() const { return m_limit; }
    QTableWidget *historyTable() const { return m_history; }
    SpeedHistory *historyChart() const { return m_chart; }
    StatePanel *statePanel() const { return m_state; }
    StatusStamp *stamp() const { return m_stamp; }
    QString downloadText() const;
    QString uploadText() const;
    QString uploadDetail() const;
    QString latencyText() const;
    QString dataNote() const;
    QString progressText() const;
    const std::optional<SpeedTestResult> &shown() const { return m_shown; } // the result on screen
    bool isRunning() const { return m_service && m_service->isRunning(); }

private:
    void setRunning(bool running);
    void updateDataNote();
    void showNothing(); // "Not tested" in all three places
    void rebuildHistory();

    SpeedTestService *m_service;
    std::optional<SpeedTestResult> m_shown;
    SpeedDial *m_run = nullptr;
    QList<std::pair<qint64, qint64>> m_samples; // bytes and time, for the live speed
    QSpinBox *m_limit = nullptr;
    QSpinBox *m_seconds = nullptr;
    QLabel *m_dataNote = nullptr;
    QLabel *m_progressLabel = nullptr;
    StatePanel *m_state = nullptr;
    QWidget *m_result = nullptr;
    StatusStamp *m_stamp = nullptr;
    QLabel *m_resultTitle = nullptr;
    QLabel *m_down = nullptr;
    QLabel *m_up = nullptr;
    QLabel *m_latency = nullptr;
    QLabel *m_downDetail = nullptr;
    QLabel *m_upDetail = nullptr;
    QLabel *m_latencyDetail = nullptr;
    QLabel *m_provenance = nullptr;
    QLabel *m_historyTitle = nullptr;
    SpeedHistory *m_chart = nullptr;
    QTableWidget *m_history = nullptr;
    HoldButton *m_clear = nullptr;
};
