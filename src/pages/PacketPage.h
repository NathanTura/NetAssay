#pragma once

#include "services/PacketService.h"

#include <QWidget>

class PacketModel;
class PacketTimeline;
class QAction;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QSplitter;
class QTableView;
class QTreeWidget;
class StatePanel;
class TrafficMap;

// Packet analysis (Phase 10): capture with dumpcap, or open a PCAP / PCAPNG
// file; list, filter and inspect packets as TShark decodes them.
class PacketPage : public QWidget
{
    Q_OBJECT

public:
    explicit PacketPage(PacketService *service, QWidget *parent = nullptr);

    void showInterfaces(const QList<CaptureInterface> &interfaces);
    void showInterfacesFailure(const ScriptResult &result);
    void showPackets(const PacketList &list);
    void beginLiveList(const QString &interfaceName); // empty, waiting for the first packet
    void addLivePackets(const QList<PacketSummary> &packets);
    void showLoadFailure(const ScriptResult &result);
    void showCaptureFailure(const ScriptResult &result);
    void showDetails(int frame, const QList<PacketField> &tree, const QString &hex);

    QComboBox *interfaceBox() const { return m_interface; }
    QSpinBox *secondsBox() const { return m_seconds; }
    QLineEdit *displayFilter() const { return m_displayFilter; }
    QLineEdit *captureFilter() const { return m_captureFilter; }
    QPushButton *captureButton() const { return m_capture; }
    QPushButton *optionsButton() const { return m_options; }
    QPushButton *trafficButton() const { return m_traffic; }
    PacketTimeline *timeline() const { return m_timeline; }
    bool filterShown() const;
    TrafficMap *map() const { return m_map; }
    QPushButton *listButton() const { return m_listButton; }
    QPushButton *mapButton() const { return m_mapButton; }
    bool mapOffered() const; // only with packets
    PacketModel *model() const { return m_model; }
    QTableView *table() const { return m_table; }
    QTreeWidget *tree() const { return m_tree; }
    QPlainTextEdit *hexView() const { return m_hex; }
    StatePanel *statePanel() const { return m_state; }
    QString statusText() const;
    QString appliedFilter() const { return m_applied; } // the one the list was made with
    bool isLive() const { return m_live; }
    QString problemText() const;

protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void toggleCapture();
    void openFile();
    void exportFile();
    void openInWireshark();
    void applyFilter();
    void setCapturing(bool capturing);
    void setProblem(const QString &text);
    void showNothingYet();
    void showView(); // list or map; neither without packets
    void showPacketsOf(const QString &address);

    PacketService *m_service;
    bool m_asked = false;
    bool m_canCapture = false;
    bool m_live = false; // the list is being filled by a running capture
    bool m_hasPackets = false; // a list is on screen, even if a filter left it empty
    QString m_applied;
    QString m_captureNote; // how the file on screen was captured
    QComboBox *m_interface = nullptr;
    QSpinBox *m_seconds = nullptr;
    QSpinBox *m_max = nullptr;
    QLineEdit *m_captureFilter = nullptr;
    QPushButton *m_capture = nullptr;
    QPushButton *m_traffic = nullptr;
    QPushButton *m_open = nullptr;
    QPushButton *m_options = nullptr;
    QWidget *m_optionRow = nullptr;
    QWidget *m_filterRow = nullptr;
    QPushButton *m_file = nullptr;
    QAction *m_export = nullptr;
    QAction *m_wireshark = nullptr;
    PacketTimeline *m_timeline = nullptr;
    QLabel *m_fileLabel = nullptr;
    QLineEdit *m_displayFilter = nullptr;
    QPushButton *m_apply = nullptr;
    QWidget *m_views = nullptr;
    QPushButton *m_listButton = nullptr;
    QPushButton *m_mapButton = nullptr;
    TrafficMap *m_map = nullptr;
    QLabel *m_problem = nullptr;
    QLabel *m_status = nullptr;
    StatePanel *m_state = nullptr;
    QWidget *m_stateHost = nullptr;
    QSplitter *m_split = nullptr;
    PacketModel *m_model = nullptr;
    QTableView *m_table = nullptr;
    QTreeWidget *m_tree = nullptr;
    QPlainTextEdit *m_hex = nullptr;
};
