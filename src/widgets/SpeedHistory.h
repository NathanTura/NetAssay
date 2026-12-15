#pragma once

#include "services/SpeedTestService.h"

#include <QWidget>

// Past speed tests side by side: a pair of bars per test, download and upload,
// on one scale. A direction that was not measured has no bar, only a mark.
class SpeedHistory : public QWidget
{
    Q_OBJECT

public:
    explicit SpeedHistory(QWidget *parent = nullptr);

    void setResults(const QList<SpeedTestResult> &newestFirst);
    int shownCount() const { return int(m_results.size()); }

    QSize sizeHint() const override { return {600, 150}; }
    QSize minimumSizeHint() const override { return {240, 150}; }

    static constexpr int kMost = 24;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:
    QRectF plot() const;

    QList<SpeedTestResult> m_results; // oldest first
};
