#pragma once

#include <QCheckBox>

// A switch for something that takes effect at once. Behaves like a check box
// in every way (keyboard, accessibility); only its look is different. The knob
// stretches a little while it travels and is round again when it arrives.
class ToggleSwitch : public QCheckBox
{
    Q_OBJECT

public:
    explicit ToggleSwitch(const QString &text, QWidget *parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }
    double knobPosition() const { return m_position; } // 0 off, 1 on
    double knobStretch() const;                        // 0 when at rest

protected:
    void paintEvent(QPaintEvent *event) override;
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }

private:
    double m_position = 0;
    double m_travel = 1; // 0..1 of the current movement
};
