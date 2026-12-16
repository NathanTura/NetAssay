#pragma once

#include "topology/Simulator.h"

#include <QPushButton>
#include <QWidget>

class QComboBox;
class QLabel;
class QListWidget;
class QScrollArea;
class QTabWidget;
class QSplitter;

namespace Topo {
class TopologyView;
}

// A device button: click to add it near the middle, or drag it onto the workspace.
class DeviceButton : public QPushButton
{
    Q_OBJECT

public:
    DeviceButton(Topo::DeviceType type, QWidget *parent = nullptr);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:
    Topo::DeviceType m_type;
    QPoint m_pressed;
};

// The network topology simulator (Phase 11). Everything here is SIMULATED; the
// page uses neither WSL nor the real network.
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
    // Plays a ping on the drawing. With `changed` the drawing becomes that network
    // first, as one step that Undo takes back.
    void showSimulation(const std::optional<Topo::Network> &changed, int from, const QString &target);

    // Files. Return a problem, or empty.
    QString saveTo(const QString &file) const;
    QString loadFrom(const QString &file);

    Topo::TopologyView *view() const { return m_view; }
    QComboBox *fromBox() const { return m_from; }
    QComboBox *toBox() const { return m_to; }
    QListWidget *stepList() const { return m_steps; }
    QListWidget *problemList() const { return m_problems; }
    QWidget *inspector() const { return m_inspector; }
    QString resultText() const;
    bool resultIsFailure() const;

protected:
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void remember();                // call before a change: makes it undoable
    void changed(bool rebuildView); // call after a change
    void setMessage(const QString &text, bool isProblem);
    void updateTargets();
    void updateProblems();
    void rebuildInspector();
    void fillDevice(class QVBoxLayout *layout, const Topo::Device &d);
    void fillLink(QVBoxLayout *layout, const Topo::Link &l);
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

    Topo::TopologyView *m_view = nullptr;
    QPushButton *m_connect = nullptr;
    QPushButton *m_undoButton = nullptr;
    QPushButton *m_menuButton = nullptr;
    QAction *m_redoAction = nullptr;
    QSplitter *m_top = nullptr;
    bool m_wide = true; // as the sizes set at the start
    QScrollArea *m_inspectorScroll = nullptr;
    QWidget *m_inspector = nullptr;
    QComboBox *m_from = nullptr;
    QComboBox *m_to = nullptr;
    QPushButton *m_replay = nullptr;
    QLabel *m_message = nullptr;
    QTabWidget *m_tabs = nullptr;
    QListWidget *m_steps = nullptr;
    QListWidget *m_problems = nullptr;
};
