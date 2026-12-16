#include "widgets/Skeleton.h"

#include "ui/Motion.h"
#include "ui/Theme.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>

Skeleton::Skeleton(int rows, QWidget *parent)
    : QWidget(parent)
    , m_rows(rows)
    , m_light(new QVariantAnimation(this))
{
    setObjectName(QStringLiteral("skeleton"));
    setAccessibleName(QStringLiteral("Loading"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_light->setStartValue(0.0);
    m_light->setEndValue(1.0);
    m_light->setDuration(1500);
    m_light->setLoopCount(-1);
    connect(m_light, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_phase = v.toDouble();
        update();
    });
}

QSize Skeleton::sizeHint() const { return {600, m_rows * 34}; }
bool Skeleton::isMoving() const { return m_light->state() == QAbstractAnimation::Running; }

void Skeleton::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (Motion::enabled())
        m_light->start();
}

void Skeleton::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    m_light->stop();
    m_phase = -1;
}

void Skeleton::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    static constexpr double kColumns[][2] = {{0, 0.20}, {0.26, 0.14}, {0.46, 0.26}, {0.78, 0.16}}; // left and width
    QPainterPath bars;
    for (int row = 0; row < m_rows; ++row) {
        for (const auto &column : kColumns) {
            const double shorter = 1 - 0.12 * ((row * 7 + int(column[0] * 10)) % 3);
            bars.addRoundedRect(QRectF(column[0] * width(), row * 34 + 11, column[1] * width() * shorter, 11), 4, 4);
        }
    }
    p.fillPath(bars, c.neutralTint);
    if (m_phase < 0)
        return;
    const double x = -0.3 * width() + m_phase * 1.6 * width();
    QColor light = c.rule, none = c.rule;
    light.setAlpha(150);
    none.setAlpha(0);
    QLinearGradient g(x - 130, 0, x + 130, 0);
    g.setColorAt(0, none);
    g.setColorAt(0.5, light);
    g.setColorAt(1, none);
    p.fillPath(bars, g);
}
