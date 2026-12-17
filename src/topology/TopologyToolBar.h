#pragma once

#include "topology/Network.h"
#include "topology/TopologyView.h"

#include <QPushButton>
#include <QWidget>

class QComboBox;
class QLabel;
class QMenu;

namespace Topo {

// A device button: click to add it near the middle, or drag it onto the workspace.
class DeviceButton : public QPushButton
{
    Q_OBJECT

public:
    DeviceButton(DeviceType type, QWidget *parent = nullptr);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    DeviceType m_type;
    QPoint m_pressed;
};

// The narrow strip left of the canvas with one button per device type.
class DevicePalette : public QWidget
{
    Q_OBJECT

public:
    explicit DevicePalette(QWidget *parent = nullptr);

signals:
    void deviceRequested(Topo::DeviceType type);
};

// The one row above the canvas: tools, undo, view, and the simulated ping.
class TopologyToolBar : public QWidget
{
    Q_OBJECT

public:
    // `menu` holds files, examples and challenges; the page fills it.
    explicit TopologyToolBar(QWidget *parent = nullptr);

    void setTool(TopologyView::Tool tool);       // marks it, without a signal
    void setZoom(qreal zoom);                    // 1.0 is 100 %
    void setCan(bool undo, bool redo, bool remove, bool run, bool replay);
    void setPlaying(bool playing);               // Run becomes Stop

    QComboBox *fromBox() const { return m_from; }
    QComboBox *toBox() const { return m_to; } // editable: a device or a typed address or name
    QMenu *menu() const { return m_menu; }
    QPushButton *menuButton() const { return m_menuButton; }
    QPushButton *connectButton() const { return m_connect; }

signals:
    void toolChosen(Topo::TopologyView::Tool tool);
    void deleteRequested();
    void undoRequested();
    void redoRequested();
    void fitRequested();
    void zoomRequested(qreal zoom);
    void runRequested();
    void stopRequested();
    void replayRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QSize minimumSizeHint() const override;
    bool event(QEvent *event) override;
    void arrange(); // fewer words when there is less room
    void applyLevel(int level);
    void choose(TopologyView::Tool tool);
    void step(int direction); // to the next round zoom

    QPushButton *m_select = nullptr, *m_connect = nullptr, *m_move = nullptr, *m_delete = nullptr;
    QPushButton *m_undo = nullptr, *m_redo = nullptr;
    QPushButton *m_fit = nullptr, *m_zoomOut = nullptr, *m_zoomLabel = nullptr, *m_zoomIn = nullptr;
    QComboBox *m_from = nullptr, *m_to = nullptr;
    QPushButton *m_run = nullptr, *m_replay = nullptr, *m_menuButton = nullptr;
    QMenu *m_menu = nullptr;
    QLabel *m_fromLabel = nullptr, *m_toLabel = nullptr;
    qreal m_zoom = 1;
    bool m_playing = false;
    bool m_canRun = true;
    int m_level = -1;
};

} // namespace Topo
