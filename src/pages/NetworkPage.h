#pragma once

#include "services/NetworkService.h"

#include <QWidget>

class InterfaceModel;
class PageHeader;
class QCheckBox;
class QGridLayout;
class QLabel;
class QPushButton;
class QTableView;
class QTimer;
class RouteModel;
class StatePanel;
class InterfaceList;
class StatusStamp;

// Network information page (Phase 5): interfaces, addresses, link state,
// counters and rates, default gateway, DNS and routes, all from
// backend/network/interfaces.sh. Refreshes on demand and every 2 s while
// visible (optional). Keeps the last good data visible but marked STALE when
// a refresh fails.
class NetworkPage : public QWidget
{
    Q_OBJECT

public:
    // service may be null (tests / no backend): the page then says so.
    explicit NetworkPage(NetworkService *service, QWidget *parent = nullptr);

    void setNetworkingMode(const QString &mode); // from the environment check

    // Results (connected to the service; public so tests can drive the page).
    void applySnapshot(const NetworkSnapshot &snapshot, const ScriptResult &result);
    void applyFailure(const ScriptResult &result);
    void showRefreshing();

    InterfaceModel *interfaceModel() const { return m_interfaces; }
    RouteModel *routeModel() const { return m_routes; }
    StatePanel *statePanel() const { return m_state; }
    StatusStamp *snapshotStamp() const { return m_stamp; }
    QString statusText() const;
    QString gatewayText() const;
    QString dnsText() const;
    QString provenanceText() const;
    bool hasData() const { return m_snapshot.has_value(); }
    const std::optional<NetworkSnapshot> &snapshot() const { return m_snapshot; }
    QString networkingMode() const { return m_networkingMode; } // empty until Ubuntu was checked
    InterfaceList *interfaceList() const { return m_list; }
    QPushButton *detailsButton() const { return m_more; }
    bool detailsShown() const;

    static constexpr int kAutoRefreshMs = 2000;
    // Below this page width the details use one column.
    static constexpr int kNarrowBelowWidth = 1000;
    bool isNarrow() const { return m_narrow; }

protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void requestRefresh();
    void showInterfaceDetails(int row);
    void updateNotes();
    void fitTable(QTableView *table, int rows);

    NetworkService *m_service;
    std::optional<NetworkSnapshot> m_snapshot;
    QString m_networkingMode;
    bool m_narrow = false;

    PageHeader *m_header = nullptr;
    QLabel *m_countValue = nullptr;
    QLabel *m_lastValue = nullptr;
    QPushButton *m_refresh = nullptr;
    QCheckBox *m_auto = nullptr;
    StatusStamp *m_stamp = nullptr;
    QLabel *m_status = nullptr;
    QTimer *m_timer = nullptr;

    StatePanel *m_state = nullptr;
    QWidget *m_body = nullptr;
    InterfaceModel *m_interfaces = nullptr;
    InterfaceList *m_list = nullptr;
    QPushButton *m_more = nullptr;
    QWidget *m_details = nullptr;
    QLabel *m_detailTitle = nullptr;
    QGridLayout *m_detailGrid = nullptr;
    QLabel *m_gateway4 = nullptr;
    QLabel *m_gateway6 = nullptr;
    QLabel *m_dns = nullptr;
    QLabel *m_search = nullptr;
    QLabel *m_resolver = nullptr;
    QLabel *m_note = nullptr;
    RouteModel *m_routes = nullptr;
    QTableView *m_routeTable = nullptr;
    QLabel *m_provenance = nullptr;
};
