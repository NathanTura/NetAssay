#include "widgets/HoldButton.h"

#include "ui/Motion.h"
#include "ui/Theme.h"

#include <QDateTime>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

HoldButton::HoldButton(const QString &text, QWidget *parent)
    : QPushButton(text, parent)
    , m_tick(new QTimer(this))
{
    setToolTip(QStringLiteral("Hold to do it at once, or click to be asked first"));
    m_tick->setInterval(16);
    connect(m_tick, &QTimer::timeout, this, [this] {
        const qint64 ms = QDateTime::currentMSecsSinceEpoch() - m_started;
        m_part = qBound(0.0, double(ms - kClickMs) / (kHoldMs - kClickMs), 1.0);
        update();
        if (ms < kHoldMs)
            return;
        m_tick->stop();
        m_done = true;
        m_holding = false;
        setDown(false);
        emit held();
        end();
    });
    connect(this, &QPushButton::pressed, this, &HoldButton::begin);
    connect(this, &QPushButton::released, this, [this] {
        if (!m_holding)
            return;
        m_holding = false;
        m_tick->stop();
        end(); // let go too early: nothing happens
    });
    connect(this, &QPushButton::clicked, this, [this] {
        if (!m_done && QDateTime::currentMSecsSinceEpoch() - m_started < kClickMs)
            emit questionNeeded();
    });
}

void HoldButton::begin()
{
    m_started = QDateTime::currentMSecsSinceEpoch();
    m_done = false;
    m_holding = true;
    Motion::cancel(this, "drain");
    m_tick->start();
}

void HoldButton::end()
{
    const double from = m_part;
    Motion::run(this, "drain", Motion::kNormal, [this, from](double t) {
        m_part = from * (1 - t);
        update();
    });
}

void HoldButton::paintEvent(QPaintEvent *event)
{
    QPushButton::paintEvent(event);
    if (m_part <= 0)
        return;
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath shape;
    shape.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    p.setClipPath(shape);
    p.fillRect(QRectF(0, 0, width() * m_part, height()), c.failed);
    // The same text again in a colour that can be read on the fill.
    p.setClipRect(QRectF(0, 0, width() * m_part, height()), Qt::IntersectClip);
    p.setPen(Theme::isDark() ? c.sheet : QColor(Qt::white));
    p.setFont(font());
    p.drawText(rect(), Qt::AlignCenter, text());
}
