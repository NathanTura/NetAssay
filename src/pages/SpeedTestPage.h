#pragma once

#include "services/SpeedTestService.h"

#include <QWidget>

class QLabel;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTableWidget;
class StatePanel;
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

    QPushButton *runButton() const { return m_run; }
    QSpinBox *limitBox() const { return m_limit; }
    QTableWidget *historyTable() const { return m_history; }
    StatePanel *statePanel() const { return m_state; }
    StatusStamp *stamp() const { return m_stamp; }
    QString downloadText() const;
    QString uploadText() const;
    QString uploadDetail() const;
    QString latencyText() const;
    QString dataNote() const;
    QString progressText() const;

private:
    void setRunning(bool running);
    void updateDataNote();
    void rebuildHistory();

    SpeedTestService *m_service;
    QPushButton *m_run = nullptr;
    QSpinBox *m_limit = nullptr;
    QSpinBox *m_seconds = nullptr;
    QLabel *m_dataNote = nullptr;
    QWidget *m_progressBox = nullptr;
    QLabel *m_progressLabel = nullptr;
    QProgressBar *m_bar = nullptr;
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
    QTableWidget *m_history = nullptr;
    QPushButton *m_clear = nullptr;
};
