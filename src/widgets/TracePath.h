#pragma once

#include "services/DiagnosticsService.h"

#include <QList>
#include <QWidget>

class QLabel;

// A traceroute as the path it describes: one station per hop from top to
// bottom, with the round-trip time as a bar. Routers that did not answer are
// hollow stations on a dashed line; they have no time, and none is drawn.
class TracePath : public QWidget
{
    Q_OBJECT

public:
    explicit TracePath(QWidget *parent = nullptr);

    void setResult(const TraceResult &result);
    int hopCount() const { return int(m_result.hops.size()); }
    QString description(int hop) const; // index from 0

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {300, sizeHint().height()}; }

    static constexpr int kRow = 34;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    double addressWidth() const;
    void placeAddresses();

    TraceResult m_result;
    QList<QLabel *> m_addresses; // one per hop, null without a reply; labels, so they can be selected
};
