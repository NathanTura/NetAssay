#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QPointF>
#include <QTimer>
#include <QWidget>

// Paper confetti over a widget, once, for something that was really achieved.
// It takes no clicks and removes itself. Nothing happens with animations off.
class Celebration : public QWidget
{
public:
    static void over(QWidget *widget);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    explicit Celebration(QWidget *parent);

    struct Piece
    {
        QPointF at, speed;
        double angle = 0, turn = 0, flutter = 0, size = 0;
        int colour = 0;
    };
    QList<Piece> m_pieces;
    QTimer m_frames;
    QElapsedTimer m_clock;
    double m_time = 0;
};
