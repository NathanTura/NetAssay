#include "widgets/ToggleSwitch.h"

#include "ui/Motion.h"
#include "ui/Theme.h"

#include <QPainter>
#include <cmath>

namespace {
constexpr int kTrack = 34;
constexpr int kHeight = 20;
constexpr int kGap = 9;

QColor blend(const QColor &a, const QColor &b, double t)
{
    return QColor(int(a.red() + (b.red() - a.red()) * t), int(a.green() + (b.green() - a.green()) * t), int(a.blue() + (b.blue() - a.blue()) * t));
}
} // namespace

ToggleSwitch::ToggleSwitch(const QString &text, QWidget *parent)
    : QCheckBox(text, parent)
{
    setCursor(Qt::PointingHandCursor);
    connect(this, &QCheckBox::toggled, this, [this](bool on) {
        const double from = m_position;
        const double to = on ? 1 : 0;
        if (!isVisible()) {
            Motion::cancel(this, "knob");
            m_position = to;
            m_travel = 1;
            return;
        }
        Motion::run(this, "knob", Motion::kNormal, [this, from, to](double t) {
            m_position = from + (to - from) * t;
            m_travel = t;
            update();
        });
    });
}

double ToggleSwitch::knobStretch() const { return m_travel >= 1 || m_travel <= 0 ? 0 : std::sin(m_travel * 3.14159265); }

QSize ToggleSwitch::sizeHint() const
{
    const QFontMetrics fm(Theme::uiFont(13));
    return {kTrack + kGap + fm.horizontalAdvance(text()) + 4, qMax(28, fm.height() + 8)};
}

void ToggleSwitch::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors(this);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF track(1, (height() - kHeight) / 2.0, kTrack, kHeight);
    const QColor off = underMouse() && isEnabled() ? c.railMuted : c.muted;
    p.setPen(QPen(blend(isEnabled() ? off : c.rule, isEnabled() ? c.fill : c.rule, m_position), 1.4));
    p.setBrush(blend(c.surface, isEnabled() ? c.fill : c.neutralTint, m_position));
    p.drawRoundedRect(track.adjusted(0.7, 0.7, -0.7, -0.7), kHeight / 2.0, kHeight / 2.0);

    const double round = 12 + 1.5 * m_position;
    const double w = round + 6 * knobStretch();
    const double h = round - 1.5 * knobStretch();
    const double travel = kTrack - 2 * 4 - round;
    const double x = track.left() + 4 + round / 2 + travel * m_position;
    p.setPen(Qt::NoPen);
    p.setBrush(blend(isEnabled() ? off : c.rule, isEnabled() ? c.onFill : c.muted, m_position));
    p.drawRoundedRect(QRectF(x - w / 2, track.center().y() - h / 2, w, h), h / 2, h / 2);

    if (hasFocus()) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(c.accent, 1.5));
        p.drawRoundedRect(track.adjusted(-0.2, -1.2, 0.2, 1.2), kHeight / 2.0 + 1, kHeight / 2.0 + 1);
    }
    p.setFont(Theme::uiFont(13));
    p.setPen(isEnabled() ? c.ink : c.muted);
    p.drawText(QRectF(kTrack + kGap, 0, width() - kTrack - kGap, height()), int(Qt::AlignLeft | Qt::AlignVCenter) | Qt::TextSingleLine, text());
}
