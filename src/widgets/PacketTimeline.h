#pragma once

#include "services/PacketService.h"

#include <QWidget>

// When the listed packets were on the wire: one bar per slice of time, as high
// as the number of packets in it. A click goes to the first packet of a slice.
class PacketTimeline : public QWidget
{
    Q_OBJECT

public:
    explicit PacketTimeline(QWidget *parent = nullptr);

    void setPackets(const QList<PacketSummary> &packets);
    void setCurrent(int row); // the packet selected in the list
    const QList<int> &bars() const { return m_bars; }

    QSize sizeHint() const override { return {600, 52}; }
    QSize minimumSizeHint() const override { return {200, 52}; }

signals:
    void packetChosen(int row);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:
    int barAt(double x) const;

    static constexpr int kBars = 120;
    QList<int> m_bars;       // packets per slice
    QList<int> m_firstRow;   // first listed packet of a slice, -1 for none
    QList<int> m_barOfRow;
    double m_start = 0, m_duration = 0;
    int m_current = -1;
};
