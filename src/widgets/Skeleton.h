#pragma once

#include <QWidget>

class QVariantAnimation;

// Grey bars in the place of content that is being read, with a faint light
// passing over them. They hold no figures, so nobody can take them for data.
class Skeleton : public QWidget
{
    Q_OBJECT

public:
    explicit Skeleton(int rows, QWidget *parent = nullptr);

    QSize sizeHint() const override;
    bool isMoving() const;

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    int m_rows;
    double m_phase = -1;
    QVariantAnimation *m_light = nullptr;
};
