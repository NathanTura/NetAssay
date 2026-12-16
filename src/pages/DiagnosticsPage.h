#pragma once

#include "services/DiagnosticsService.h"

#include <QWidget>

class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QTableWidget;
class QTabWidget;
class StatePanel;
class TracePath;
class QStringListModel;
class StatusStamp;

// Shared frame of one diagnostics tool: input row, command preview, inline
// validation message, state panel, results area, provenance line.
class DiagnosticTab : public QWidget
{
    Q_OBJECT

public:
    DiagnosticTab(DiagnosticsService *service, QWidget *parent = nullptr);

    QLineEdit *input() const { return m_input; }
    QPushButton *runButton() const { return m_run; }
    QPushButton *stopButton() const { return m_stop; }
    StatePanel *statePanel() const { return m_state; }
    StatusStamp *stamp() const { return m_stamp; }
    QString validationText() const;
    QString commandPreview() const;
    QString provenanceText() const;
    bool isRunning() const { return m_runningId != 0 || m_waiting; }
    // What the tab shows now: a result or a failure. Empty before the first run,
    // while running and after Stop.
    const std::optional<ScriptResult> &shown() const { return m_shown; }
    void showFinished(const ScriptResult &result) { onFinished(result); } // for tests

    // Starts the tool with the current inputs (same as pressing Run).
    void run();

protected:
    // Subclasses provide the tool.
    virtual QString problem() const = 0;               // validation message, empty if OK
    virtual QString preview() const = 0;               // command that will run
    virtual quint64 start(DiagnosticsService::Callback done) = 0;
    virtual bool showResult(const ScriptResult &result, QString *error) = 0; // parse + display
    virtual QString runningText() const = 0;

    void addOption(QWidget *widget);       // extra inputs after the main field
    void setResultsWidget(QWidget *widget);
    void updatePreview();
    void finishWithProvenance(const QStringList &sources, const QDateTime &collectedAt, qint64 elapsedMs);

    DiagnosticsService *m_service;
    QLineEdit *m_input = nullptr;
    StatusStamp *m_stamp = nullptr;
    QLabel *m_summary = nullptr;
    void rememberTarget(); // after a run that gave a result
    QStringListModel *m_recent = nullptr; // offered while typing

private:
    void stop();
    void onFinished(const ScriptResult &result);

    QWidget *m_optionHost = nullptr;
    QPushButton *m_run = nullptr;
    QPushButton *m_stop = nullptr;
    QLabel *m_preview = nullptr;
    QLabel *m_validation = nullptr;
    StatePanel *m_state = nullptr;
    QWidget *m_resultsHost = nullptr;
    QWidget *m_results = nullptr;
    QLabel *m_provenance = nullptr;
    std::optional<ScriptResult> m_shown;
    quint64 m_runningId = 0;
    bool m_waiting = false;
    quint64 m_generation = 0;
};

class PingTab : public DiagnosticTab
{
    Q_OBJECT
public:
    explicit PingTab(DiagnosticsService *service, QWidget *parent = nullptr);
    QSpinBox *countBox() const { return m_count; }
    QString summaryText() const;
    QTableWidget *repliesTable() const { return m_replies; }

protected:
    QString problem() const override;
    QString preview() const override;
    quint64 start(DiagnosticsService::Callback done) override;
    bool showResult(const ScriptResult &result, QString *error) override;
    QString runningText() const override;

private:
    QSpinBox *m_count = nullptr;
    QGridLayout *m_facts = nullptr;
    QTableWidget *m_replies = nullptr;
    QLabel *m_icmp = nullptr;
};

class TracerouteTab : public DiagnosticTab
{
    Q_OBJECT
public:
    explicit TracerouteTab(DiagnosticsService *service, QWidget *parent = nullptr);
    QSpinBox *hopsBox() const { return m_hops; }
    TracePath *path() const { return m_path; }
    QString summaryText() const;

protected:
    QString problem() const override;
    QString preview() const override;
    quint64 start(DiagnosticsService::Callback done) override;
    bool showResult(const ScriptResult &result, QString *error) override;
    QString runningText() const override;

private:
    QSpinBox *m_hops = nullptr;
    TracePath *m_path = nullptr;
};

class DnsTab : public DiagnosticTab
{
    Q_OBJECT
public:
    explicit DnsTab(DiagnosticsService *service, QWidget *parent = nullptr);
    QRadioButton *reverseButton() const { return m_reverse; }
    QTableWidget *recordsTable() const { return m_table; }
    QString summaryText() const;

protected:
    QString problem() const override;
    QString preview() const override;
    quint64 start(DiagnosticsService::Callback done) override;
    bool showResult(const ScriptResult &result, QString *error) override;
    QString runningText() const override;

private:
    QRadioButton *m_forward = nullptr;
    QRadioButton *m_reverse = nullptr;
    QTableWidget *m_table = nullptr;
    QLabel *m_system = nullptr;
};

// One port of one host. A check, not a scanner.
class PortTab : public DiagnosticTab
{
    Q_OBJECT
public:
    explicit PortTab(DiagnosticsService *service, QWidget *parent = nullptr);
    QSpinBox *portBox() const { return m_port; }
    QString summaryText() const { return summaryLabel(); }

protected:
    QString problem() const override;
    QString preview() const override;
    quint64 start(DiagnosticsService::Callback done) override;
    bool showResult(const ScriptResult &result, QString *error) override;
    QString runningText() const override;

private:
    QString summaryLabel() const;
    QSpinBox *m_port = nullptr;
    QLabel *m_meaning = nullptr;
};

// Ping, Traceroute, DNS lookup and Port check tabs.
class DiagnosticsPage : public QWidget
{
    Q_OBJECT

public:
    explicit DiagnosticsPage(DiagnosticsService *service, QWidget *parent = nullptr);

    QTabWidget *tabs() const { return m_tabs; }
    PingTab *pingTab() const { return m_ping; }
    TracerouteTab *tracerouteTab() const { return m_trace; }
    DnsTab *dnsTab() const { return m_dns; }
    PortTab *portTab() const { return m_port; }

private:
    QTabWidget *m_tabs = nullptr;
    PingTab *m_ping = nullptr;
    TracerouteTab *m_trace = nullptr;
    DnsTab *m_dns = nullptr;
    PortTab *m_port = nullptr;
};
