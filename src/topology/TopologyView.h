#pragma once

#include "topology/Simulator.h"

#include <QGraphicsView>
#include <QHash>
#include <QImage>

class QVariantAnimation;

namespace Topo {

class DeviceItem;
class LinkItem;

// MIME type used when a device is dragged from the palette; the data is its DeviceType number.
inline constexpr char kDeviceMime[] = "application/x-assay-device";

// The simulator's workspace: draws a Network and turns mouse and keyboard
// actions into signals. It never changes the Network itself; the page does.
class TopologyView : public QGraphicsView
{
    Q_OBJECT

public:
    static constexpr int kGrid = 20;

    explicit TopologyView(QWidget *parent = nullptr);

    // Redraws everything; keeps the selection where the item still exists.
    void setNetwork(const Network *network);
    void refresh();

    // Select: click, drag devices, drag over empty canvas to select several.
    // Connect: click two devices. Move: like Select, but empty canvas moves the view.
    enum class Tool { Select, Connect, Move };
    Q_ENUM(Tool)
    void setTool(Tool tool);
    Tool tool() const { return m_tool; }
    void setConnectMode(bool on); // Connect or Select
    bool connectMode() const { return m_tool == Tool::Connect; }

    static constexpr qreal kMinZoom = 0.3, kMaxZoom = 2.5;
    qreal zoom() const { return transform().m11(); }
    void setZoom(qreal zoom); // around the middle of the view

    // Marks what is wrong in the settings. Off during a challenge: that would give it away.
    void setProblems(const QList<Problem> &problems, bool visible);
    // Points at a cable that is in the way (its port is taken) until the next click or change.
    void pointOutLink(int link);
    int pointedOutLink() const { return m_pointedOut; }

    // One cable without the Connect button: it hangs on the mouse until a device
    // is clicked. Esc, a right-click or a click on empty canvas drops it.
    void pullCable(int device);
    bool isPullingCable() const { return m_oneCable; }
    // Where the cable handle of a device is, in view coordinates.
    QPoint handleOf(int device) const;

    int selectedDevice() const; // 0 when none
    QList<int> selectedDevices() const;
    // The whole drawing as a picture, without selection and grid. Null when empty.
    QImage picture();
    int selectedLink() const;
    void selectDevice(int id);
    void selectLink(int id);

    // Shows everything in the middle, at most at 140 %.
    void fitAll();
    // Where a device added without the mouse goes: near the middle, not on another one.
    QPointF freeSpot() const;

    // Plays the steps one after another; stepShown() announces each one.
    void play(const QList<Step> &steps);
    void showStep(const Step &step, bool animate);
    void stopPlaying();
    bool isPlaying() const { return m_playing; }

signals:
    void deviceDropped(Topo::DeviceType type, const QPointF &pos);
    void devicesMoved(const QHash<int, QPointF> &positions);
    void connectRequested(int a, int b);
    void connectModeEnded();
    void zoomChanged(qreal zoom);
    void selectionChanged();
    void deleteRequested();
    void editRequested(int device);
    // Right-click or the menu key. Both ids are 0 on empty canvas.
    void menuRequested(int device, int link, const QPointF &scenePos, const QPoint &globalPos);
    void cableHanging(); // pulled out, waiting for the second device
    void cableDropped();
    void stepShown(int index);
    void playingFinished();

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void drawForeground(QPainter *painter, const QRectF &rect) override;
    void drawBackground(QPainter *painter, const QRectF &rect) override;

private:
    int deviceAt(const QPoint &viewPos) const;
    int handleAt(const QPoint &viewPos) const;
    void setConnectSource(int id);
    void setConnectTarget(int id);
    void finishCable(int target);
    void clearHighlights();
    void runHop(const Step &step, int index);
    void nextStep();
    void reportMoves();
    void layOut();
    QRectF drawnExtent() const;
    void zoomHasChanged();
    Qt::CursorShape canvasCursor() const;
    Qt::CursorShape deviceCursor() const;

    const Network *m_network = nullptr;
    QHash<int, DeviceItem *> m_devices;
    QHash<int, LinkItem *> m_links;
    bool m_rebuilding = false;
    bool m_userZoomed = false;

    Tool m_tool = Tool::Select;
    int m_pointedOut = 0;
    QHash<int, int> m_severity; // the worst problem of a device
    bool m_showProblems = false;
    double m_textScale = 1;
    bool m_plainText = false;
    qreal m_toldZoom = 1;
    Qt::MouseButton m_panning = Qt::NoButton;
    QPoint m_panAt;
    int m_connectFrom = 0;
    int m_connectOver = 0;   // the device the loose end is over
    bool m_oneCable = false; // pulled from a handle or the menu, not with Connect
    QPoint m_pulledAt;
    QGraphicsLineItem *m_rubber = nullptr;

    QVariantAnimation *m_animation = nullptr;
    QGraphicsItem *m_packet = nullptr;
    QList<Step> m_steps;
    int m_stepIndex = 0;
    quint64 m_run = 0; // changes whenever an animation is stopped or replaced
    bool m_playing = false;
};

// Draws the symbol of a device type; also used on the palette buttons.
void paintDeviceSymbol(QPainter *painter, DeviceType type, const QRectF &box);

} // namespace Topo
