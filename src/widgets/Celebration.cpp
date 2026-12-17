#include "widgets/Celebration.h"

#include "ui/Motion.h"
#include "ui/Theme.h"

#include <QPainter>
#include <QRandomGenerator>

#include <cmath>

namespace {
constexpr double kSeconds = 2.6;
constexpr int kPieces = 130;
constexpr double kGravity = 620; // px/s^2
} // namespace

void Celebration::over(QWidget *widget)
{
    if (!widget || !widget->isVisible() || !Motion::enabled())
        return;
    auto *c = new Celebration(widget);
    c->setGeometry(widget->rect());
    c->show();
    c->raise();
}

Celebration::Celebration(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    QRandomGenerator &r = *QRandomGenerator::global();
    const auto real = [&r](double from, double to) { return from + (to - from) * r.generateDouble(); };
    for (int i = 0; i < kPieces; ++i) { // from both lower corners, towards the middle
        const bool left = i % 2;
        const double angle = real(0.95, 1.4), speed = real(0.75, 1.3) * std::sqrt(2 * kGravity * parent->height() * 0.8);
        m_pieces << Piece{{left ? 0.0 : parent->width(), double(parent->height())}, {(left ? 1 : -1) * std::cos(angle) * speed, -std::sin(angle) * speed},
                          real(0, 360), real(-400, 400), real(0, 6.3), real(6, 11), i % 4};
    }
    m_frames.setTimerType(Qt::PreciseTimer);
    m_clock.start();
    connect(&m_frames, &QTimer::timeout, this, [this] {
        const double s = qMin(0.05, m_clock.restart() / 1000.0);
        m_time += s;
        if (m_time >= kSeconds || !Motion::enabled()) {
            m_frames.stop();
            hide();
            deleteLater();
            return;
        }
        for (Piece &p : m_pieces) {
            p.speed.ry() += kGravity * s;
            p.speed *= 1 - 0.9 * s; // paper is light
            p.at += p.speed * s;
            p.angle += p.turn * s;
            p.flutter += 9 * s;
        }
        update();
    });
    m_frames.start(16);
}

void Celebration::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors(this);
    const QColor colours[] = {c.accent, c.upload, c.ok, c.stale};
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setOpacity(qBound(0.0, (kSeconds - m_time) / 0.7, 1.0));
    for (const Piece &piece : std::as_const(m_pieces)) {
        p.save();
        p.translate(piece.at);
        p.rotate(piece.angle);
        p.scale(1, std::cos(piece.flutter)); // it turns over while it falls
        p.setBrush(colours[piece.colour]);
        p.drawRect(QRectF(-piece.size / 2, -piece.size / 3.2, piece.size, piece.size / 1.6));
        p.restore();
    }
}
