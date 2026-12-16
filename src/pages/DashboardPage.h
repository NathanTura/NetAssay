#pragma once

#include "core/AppSettings.h"
#include "core/Measurement.h"
#include "services/NetworkService.h"
#include "services/SpeedTestService.h"

#include <QWidget>

class MeasurementRecordModel;
struct EnvironmentInfo;
struct NetworkSnapshot;
struct PingResult;
struct SocketSnapshot;
class QPushButton;
class QTimer;
struct ScriptResult;
class MethodPanel;
class PageHeader;
class QLabel;
class QSplitter;
class QTabWidget;
class Overview;
class SessionRecord;
class QVariantAnimation;
class QScrollArea;
class QTableView;
class StatusLegend;

// Dashboard: the state of the connection in a sentence, the measurement record
// (one row per quantity), and an inspector for the selected row.
class DashboardPage : public QWidget
{
    Q_OBJECT

public:
    explicit DashboardPage(QWidget *parent = nullptr);

    PageHeader *header() const { return m_header; }
    MeasurementRecordModel *model() const { return m_model; }
    QTableView *table() const { return m_table; }
    QSplitter *contentSplitter() const { return m_split; }
    MethodPanel *methodPanel() const { return m_method; }
    StatusLegend *legend() const { return m_legend; }
    QString provenanceText() const;

    // The state of the connection in one sentence, from rows 04-06.
    QString summaryText() const;

    // Two views: the overview drawn from the results, and the full record.
    Overview *overview() const { return m_overview; }
    void showOverview();
    void showRecord();

    // The address seen from the internet. Only shown here, never in a report.
    void setExternalChecking();
    void applyExternalAddress(const ExternalAddress &address);
    void applyExternalFailure(const ScriptResult &result);
    void hideExternalAddress(); // for pictures that other people will see
    // Hosts, tests and report sections of the overview come from here.
    void setRecord(const SessionRecord *record);

    // What is really going on: shown on the button and on the line to the internet.
    void setRefreshing(bool on);
    static constexpr int kExternalFreshSeconds = 30 * 60;
    void pingStarted();
    void pingEnded();

    // True while the overview is on screen: its traffic is then read more often.
    bool isOverviewVisible() const;
    void setTraffic(const QList<TrafficSample> &samples);

    // Rows that have no value yet show "Pending" while their command runs.
    void markRunning(const QList<int> &rows);

    // The inspector (method panel): open by default beside the table, closed
    // by default when it would have to go under it.
    void setInspectorOpen(bool open);
    bool isInspectorOpen() const;
    QPushButton *inspectorButton() const { return m_details; }

    // Environment check (Phase 4): distro in the header, TShark row, last run.
    void setEnvironmentChecking();
    void applyEnvironment(const EnvironmentInfo &info);
    void applyEnvironmentFailure(const ScriptResult &result);
    QString distroText() const;
    QString lastRunText() const;

    static constexpr int kTsharkRow = 9;

    // Network (Phase 5): rows 01-03 from backend/network/interfaces.sh.
    void applyNetwork(const NetworkSnapshot &snapshot);
    void applyNetworkFailure(const ScriptResult &result);
    static constexpr int kAddressRow = 0;
    static constexpr int kGatewayRow = 1;
    static constexpr int kDnsRow = 2;

    // Diagnostics (Phase 6): rows 04-06 from backend/diagnostics/ping.sh.
    void applyPing(const PingResult &ping);
    void applyPingFailure(const ScriptResult &result);
    static constexpr int kReachRow = 3;
    static constexpr int kLatencyRow = 4;
    static constexpr int kLossRow = 5;
    static QString pingTarget() { return AppSettings::pingTarget(); }
    void pingTargetChanged(); // rows 04-06 describe and wait for the new target
    static constexpr int kPingCount = 4;

    // Connections (Phase 8): row 09 from backend/connections/sockets.sh.
    void applySockets(const SocketSnapshot &snapshot);
    void applySocketsFailure(const ScriptResult &result);
    static constexpr int kListeningRow = 8;

    // Speed test (Phase 9): rows 07-08, only when the user runs a test.
    void applySpeedTest(const SpeedTestResult &result);
    void applySpeedTestFailure(const ScriptResult &result);
    static constexpr int kDownloadRow = 6;
    static constexpr int kUploadRow = 7;

    QPushButton *refreshButton() const { return m_refresh; } // of the record; the overview has its own
    static constexpr int kStaleCheckMs = 15000;

    // Below this page width the method panel moves under the table
    // (a 1280 px wide window still shows it beside the table).
    static constexpr int kStackBelowWidth = 1000;
    // Below this width of the record Unit and Collected are hidden, so the
    // status stays on screen without sideways scrolling.
    static constexpr int kCompactColumnsBelowWidth = 700;
    // From this width of the record the commands have a column of their own.
    static constexpr int kMethodFromWidth = 850;
    static constexpr int kPanelWidth = 320;
    static constexpr int kRowHeight = 40;

signals:
    void refreshRequested();
    void pageRequested(const QString &pageId); // a part of the overview was clicked

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void updateProvenance();
    void updateLayoutForWidth();
    void updateColumns();
    void updateSummary();
    void updateOverview();
    void updateErrorSpans();
    void updateInspector(); // shows the selected row
    void applyInspector(bool animate);
    void setRowFromResult(int row, Measurement measurement);

    PageHeader *m_header = nullptr;
    MeasurementRecordModel *m_model = nullptr;
    QTableView *m_table = nullptr;
    QTabWidget *m_tabs = nullptr;
    Overview *m_overview = nullptr;
    const SessionRecord *m_record = nullptr;
    QList<TrafficSample> m_traffic;
    std::optional<InterfaceStats> m_counters;
    QString m_trafficProblem;
    QTimer *m_overviewTimer = nullptr;
    QSplitter *m_split = nullptr;
    QScrollArea *m_sheetScroll = nullptr;
    MethodPanel *m_method = nullptr;
    StatusLegend *m_legend = nullptr;
    QLabel *m_provenance = nullptr;
    Measurement m_external;
    bool m_hideExternal = false;
    int m_pings = 0; // on their way
    QDateTime m_webAnsweredAt; // the last successful web request; invalid after a failed one
    QDateTime m_pingStartedAt; // the newest ping
    QDateTime m_resultPingAt;  // when the ping behind the shown result was started
    bool webAnsweredWith(const Measurement &reach) const;
    QPushButton *m_details = nullptr;
    QVariantAnimation *m_slide = nullptr;
    bool m_openBeside = true;
    bool m_openBelow = false;
    QLabel *m_distroValue = nullptr;
    QLabel *m_lastRunValue = nullptr;
    QPushButton *m_refresh = nullptr;
    QTimer *m_staleTimer = nullptr;
};
