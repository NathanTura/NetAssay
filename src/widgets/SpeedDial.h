#pragma once

#include <QAbstractButton>

class QVariantAnimation;

// The round button of the speed test. At rest it says "Go". While a test runs
// it is a dial that shows the speed being measured right now, and a click stops
// the test.
class SpeedDial : public QAbstractButton
{
    Q_OBJECT

public:
    enum class Mode {
        Ready,   // "Go"
        Working, // latency and the first estimate: no speed is known yet
        Transfer // the dial follows the live speed
    };

    explicit SpeedDial(QWidget *parent = nullptr);

    void setMode(Mode mode, const QString &caption = {});
    Mode mode() const { return m_mode; }
    void setSpeed(double mbps);
    double speed() const { return m_target; }

    // Position on the scale, 0 to 1. The marks are evenly spaced, so slow and
    // fast lines both move the dial visibly.
    static double position(double mbps);

    QSize sizeHint() const override { return {248, 248}; }
    QSize minimumSizeHint() const override { return {200, 200}; }

protected:
    void paintEvent(QPaintEvent *event) override;
    bool hitButton(const QPoint &pos) const override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void syncSpin();

    Mode m_mode = Mode::Ready;
    QString m_caption;
    double m_target = 0; // the measured speed
    double m_shown = 0;  // moves towards it
    double m_turn = 0;   // 0-1, while working
    QPointF m_pull; // towards the mouse
    QVariantAnimation *m_move = nullptr;
    QVariantAnimation *m_spin = nullptr;
};
