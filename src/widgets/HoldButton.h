#pragma once

#include <QPushButton>

class QTimer;

// For something that cannot be undone. Holding it fills the button and then
// acts; letting go earlier cancels. A plain click (or Enter) asks in the usual
// way instead, so nobody has to know about holding or be able to do it.
class HoldButton : public QPushButton
{
    Q_OBJECT

public:
    explicit HoldButton(const QString &text, QWidget *parent = nullptr);

    double progress() const { return m_part; }
    static constexpr int kHoldMs = 900;
    static constexpr int kClickMs = 220; // shorter than this is a click

signals:
    void held();           // long enough: do it
    void questionNeeded(); // clicked: ask first

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void begin();
    void end();

    double m_part = 0;
    bool m_holding = false;
    bool m_done = false;
    QTimer *m_tick = nullptr;
    qint64 m_started = 0;
};
