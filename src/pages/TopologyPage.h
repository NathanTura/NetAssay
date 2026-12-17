#pragma once

#include "topology/Challenge.h"
#include "topology/Simulator.h"
#include "topology/TopologyView.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QWidget>
#include <functional>
#include <memory>

class QComboBox;
class QFrame;
class QTimer;
class QLabel;
class QListWidget;
class QPushButton;
class QSplitter;

namespace Topo {
class ExecutionPanel;
class TopologyInspector;
class TopologyToolBar;
}

// The network topology simulator. Everything here is SIMULATED; the
// page uses neither WSL nor the real network.
//
// The page owns the network and the undo list. The canvas (TopologyView), the toolbar,
// the inspector and the execution panel only show it and say what the user wants.
class TopologyPage : public QWidget
{
    Q_OBJECT

public:
    explicit TopologyPage(QWidget *parent = nullptr);
    ~TopologyPage() override;

    const Topo::Network &network() const { return m_network; }
    void setNetwork(const Topo::Network &network, bool undoable = true);
    void loadExample(int index);

    // Keeps the workspace in this file between runs. Not set in tests.
    // Returns a problem with the existing file, or empty.
    QString setStorage(const QString &file);

    void addDevice(Topo::DeviceType type, const QPointF &pos);
    void connectDevices(int a, int b);
    void deleteSelected();
    void removeCables(int device);
    void editDevice(int id); // selects it and puts the cursor in its name
    void undo();
    void redo();
    void sendPing();
    // An address or a name; `device` says whose, where two have the same address.
    void chooseTarget(const QString &target, int device = 0);

    // Find the hidden mistake. The own drawing waits meanwhile and comes back at the end.
    void startChallenge(Topo::ChallengeLevel level);
    void startChallenge(const Topo::Challenge &challenge);
    QString nextHint();      // each one is plainer; empty when there are no more
    QStringList giveUp();    // repairs it and returns what was wrong
    void endChallenge();     // back to the own drawing
    bool inChallenge() const { return m_challenge.has_value(); }
    bool isChallengeSolved() const { return m_solved; }
    bool challengeIsOver() const { return m_challenge && m_challengeMs > 0; } // solved or given up
    const std::optional<Topo::Challenge> &challenge() const { return m_challenge; }
    int hintsUsed() const { return m_hints; }
    Topo::ChallengeLevel suggestedLevel() const { return m_nextLevel; }
    QString challengeTime() const; // "1:07"

    // Plays a ping on the drawing. With `changed` the drawing becomes that network
    // first, as one step that Undo takes back.
    void showSimulation(const std::optional<Topo::Network> &changed, int from, const QString &target);

    // Files. Return a problem, or empty.
    QString saveTo(const QString &file) const;
    QString loadFrom(const QString &file);

    Topo::TopologyView *view() const { return m_view; }
    Topo::TopologyToolBar *toolBar() const { return m_tools; }
    Topo::ExecutionPanel *execution() const { return m_panel; }
    QComboBox *fromBox() const { return m_from; }
    QComboBox *toBox() const { return m_to; }
    QListWidget *stepList() const;
    QListWidget *problemList() const;
    QWidget *inspector() const; // the fields shown now
    void setInspectorVisible(bool visible);
    bool isInspectorVisible() const;
    void setPanelCollapsed(bool collapsed);
    QString resultText() const;
    bool resultIsFailure() const;

signals:
    void challengeChanged();
    void challengeSolved(bool isBest);

protected:
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void remember();                // call before a change: makes it undoable
    void changed(bool rebuildView); // call after a change
    void setMessage(const QString &text, bool isProblem);
    void updateTargets();
    void updateProblems();
    void rebuildInspector();
    void updateTools();
    void useTool(Topo::TopologyView::Tool tool);
    QString addressOf(int device) const;
    void makeStartCard();
    bool eventFilter(QObject *object, QEvent *event) override;
    void arrange();                 // sizes of the three areas for this window
    QString edit(const std::function<QString(Topo::Network &)> &change);
    void toggleLink(int link, bool on);
    void showMenu(int device, int link, const QPointF &scenePos, const QPoint &globalPos);
    void openFile();
    void saveFile();
    void savePicture();

    Topo::Network m_network;
    Topo::Simulator m_simulator;
    Topo::PingResult m_result;
    QList<QJsonObject> m_undo;
    QList<QJsonObject> m_redo;
    QString m_storage;

    void checkChallenge();
    void showChallenge();
    std::optional<Topo::Challenge> m_challenge;
    QJsonObject m_mine;            // the own drawing during a challenge
    QList<QJsonObject> m_mineUndo;
    bool m_solved = false;
    int m_hints = 0;
    Topo::ChallengeLevel m_nextLevel = Topo::ChallengeLevel::Easy;
    QElapsedTimer m_challengeClock;
    qint64 m_challengeMs = 0;      // once it is over
    QTimer *m_challengeTick = nullptr;
    QFrame *m_challengeBar = nullptr;
    QLabel *m_challengeText = nullptr;
    QLabel *m_challengeTimeLabel = nullptr;
    QPushButton *m_hintButton = nullptr;
    QPushButton *m_giveUpButton = nullptr;
    QPushButton *m_againButton = nullptr;
    QPushButton *m_backButton = nullptr;

    class Host;
    std::unique_ptr<Host> m_host; // what the inspector sees of this page
    Topo::TopologyView *m_view = nullptr;
    Topo::TopologyToolBar *m_tools = nullptr;
    Topo::TopologyInspector *m_inspector = nullptr;
    Topo::ExecutionPanel *m_panel = nullptr;
    QComboBox *m_from = nullptr;
    QComboBox *m_to = nullptr;
    QString m_target;               // pinged instead of the usual address of the chosen device
    QWidget *m_start = nullptr;     // only on an empty canvas
    QPushButton *m_showInspector = nullptr; // the strip that is left of a hidden inspector
    QSplitter *m_columns = nullptr;
    QSplitter *m_rows = nullptr;
    int m_inspectorWidth = 0; // chosen by hand; 0: not yet
    int m_panelHeight = 0;
};
