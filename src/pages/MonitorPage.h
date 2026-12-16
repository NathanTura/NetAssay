#pragma once

#include <QSet>
#include <QWidget>

class HostMonitorModel;
class LatencyChart;
class MonitorService;
class PageHeader;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QCheckBox;
class QTableView;
class StatePanel;

// Live host monitoring (Phase 7): add / remove hosts, start / stop, interval,
// live table, latency chart of the selected host. Host list and interval are
// remembered between runs (QSettings INI file in the app's config folder).
class MonitorPage : public QWidget
{
    Q_OBJECT

public:
    explicit MonitorPage(MonitorService *service, QWidget *parent = nullptr);

    QLineEdit *hostInput() const { return m_input; }
    QPushButton *addButton() const { return m_add; }
    QPushButton *removeButton() const { return m_remove; }
    QPushButton *startStopButton() const { return m_startStop; }
    QSpinBox *intervalBox() const { return m_interval; }
    QTableView *table() const { return m_table; }
    HostMonitorModel *model() const { return m_model; }
    LatencyChart *chart() const { return m_chart; }
    StatePanel *statePanel() const { return m_state; }
    QString validationText() const;
    MonitorService *service() const { return m_service; }
    QString statusText() const;

    void addHostFromInput();

    // Remembered settings (also used by tests).
    static QString settingsPath();
    QCheckBox *notifyBox() const { return m_notify; }

signals:
    void notify(const QString &title, const QString &text);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void removeSelected();
    void watchForChange(const QString &host);
    void updateControls();
    void showDetails();
    void save() const;
    void load();
    void fitTable();

    MonitorService *m_service;
    PageHeader *m_header = nullptr;
    QLabel *m_hostCount = nullptr;
    QLabel *m_runState = nullptr;
    QPushButton *m_startStop = nullptr;
    QLineEdit *m_input = nullptr;
    QPushButton *m_add = nullptr;
    QPushButton *m_remove = nullptr;
    QSpinBox *m_interval = nullptr;
    QCheckBox *m_notify = nullptr;
    QSet<QString> m_down; // hosts reported as not answering
    QLabel *m_validation = nullptr;
    QLabel *m_status = nullptr;
    StatePanel *m_state = nullptr;
    QWidget *m_body = nullptr;
    HostMonitorModel *m_model = nullptr;
    QTableView *m_table = nullptr;
    QLabel *m_detailTitle = nullptr;
    LatencyChart *m_chart = nullptr;
    QGridLayout *m_facts = nullptr;
    QLabel *m_provenance = nullptr;
};
