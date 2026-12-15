#pragma once

#include "services/MonitorService.h"

#include <QWidget>

// Round-trip time of one host's recent checks, drawn only from real checks:
// a line through the replies, a red tick for each check without a reply, and
// nothing at all where no check exists. The y axis starts at 0 ms.
class LatencyChart : public QWidget
{
    Q_OBJECT

public:
    explicit LatencyChart(QWidget *parent = nullptr);

    void setChecks(const QList<HostCheck> &checks);
    int pointCount() const { return int(m_checks.size()); }

    QSize sizeHint() const override { return {600, 170}; }
    QSize minimumSizeHint() const override { return {240, 140}; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QList<HostCheck> m_checks;
};
