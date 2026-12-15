#pragma once

#include "services/NetworkService.h"

#include <QWidget>

class QPainter;

// Traffic of one interface over the last samples: received above the middle
// line, sent below it, both on the same scale. Each step is the average between
// two real counter readings; where none were taken the graph is empty.
namespace TrafficGraph {

// One scale for both directions: a round number at or above the highest rate.
double scaleFor(const QList<TrafficSample> &samples);
void paint(QPainter &p, const QRectF &area, const QList<TrafficSample> &samples, bool withScale = true);
// "↓ 12.4 kbit/s   ↑ 3.1 kbit/s" drawn at the right end of `area`.
void paintNow(QPainter &p, const QRectF &area, const QList<TrafficSample> &samples);

} // namespace TrafficGraph

// The interfaces of the Network page, drawn: state, name, addresses and live
// traffic. Click or the arrow keys choose one.
class InterfaceList : public QWidget
{
    Q_OBJECT

public:
    explicit InterfaceList(QWidget *parent = nullptr);

    void setInterfaces(const QList<NetInterface> &interfaces, const QHash<QString, QList<TrafficSample>> &traffic);
    int count() const { return int(m_interfaces.size()); }
    int current() const { return m_current; }
    void setCurrent(int row);
    QString description(int row) const; // the row in words

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    static constexpr int kRow = 92;

signals:
    void currentChanged(int row);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QList<NetInterface> m_interfaces;
    QHash<QString, QList<TrafficSample>> m_traffic;
    int m_current = -1;
    int m_hover = -1;
};
