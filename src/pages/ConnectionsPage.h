#pragma once

#include "services/ConnectionsService.h"

#include <QWidget>

class PageHeader;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableView;
class SocketFilterModel;
class SocketModel;
class StatePanel;
class StatusStamp;

// Listening ports and active connections (Phase 8), from
// backend/connections/sockets.sh (ss -H -tunap).
class ConnectionsPage : public QWidget
{
    Q_OBJECT

public:
    explicit ConnectionsPage(ConnectionsService *service, QWidget *parent = nullptr);

    void applySnapshot(const SocketSnapshot &snapshot, const ScriptResult &result);
    void applyFailure(const ScriptResult &result);

    SocketModel *model() const { return m_model; }
    SocketFilterModel *filter() const { return m_filter; }
    QComboBox *kindBox() const { return m_kind; }
    QLineEdit *searchBox() const { return m_search; }
    QTableView *table() const { return m_table; }
    StatePanel *statePanel() const { return m_state; }
    StatusStamp *stamp() const { return m_stamp; }
    QString permissionNote() const;
    const std::optional<SocketSnapshot> &snapshot() const { return m_snapshot; }
    QString statusText() const;

protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void updateShownCount();

    ConnectionsService *m_service;
    bool m_hasData = false;
    std::optional<SocketSnapshot> m_snapshot;
    PageHeader *m_header = nullptr;
    QLabel *m_tcp = nullptr;
    QLabel *m_udp = nullptr;
    QLabel *m_estab = nullptr;
    QPushButton *m_refresh = nullptr;
    QComboBox *m_kind = nullptr;
    QLineEdit *m_search = nullptr;
    StatusStamp *m_stamp = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_shown = nullptr;
    StatePanel *m_state = nullptr;
    QWidget *m_body = nullptr;
    SocketModel *m_model = nullptr;
    SocketFilterModel *m_filter = nullptr;
    QTableView *m_table = nullptr;
    QLabel *m_note = nullptr;
    QLabel *m_provenance = nullptr;
};
