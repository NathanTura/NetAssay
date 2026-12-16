#include "widgets/SpeedDial.h"

#include "ui/Motion.h"
#include "ui/Theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QVariantAnimation>
#include <QtMath>

namespace {
const QList<double> kMarks{0, 5, 10, 25, 50, 100, 250, 500, 1000}; // Mbps
constexpr double kStart = 225; // degrees, counter-clockwise from 3 o'clock
constexpr double kSweep = 270; // clockwise
} // namespace

SpeedDial::SpeedDial(QWidget *parent)
    : QAbstractButton(parent)
    , m_move(new QVariantAnimation(this))
    , m_spin(new QVariantAnimation(this))
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_move->setDuration(350);
    m_move->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_move, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_shown = v.toDouble();
        update();
    });
    m_spin->setStartValue(0.0);
    m_spin->setEndValue(1.0);
    m_spin->setDuration(1400);
    m_spin->setLoopCount(-1);
    connect(m_spin, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_turn = v.toDouble();
        update();
    });
    setMode(Mode::Ready);
}

double SpeedDial::position(double mbps)
{
    if (mbps <= 0)
        return 0;
    for (int i = 1; i < kMarks.size(); ++i) {
        if (mbps <= kMarks.at(i)) {
            const double part = (mbps - kMarks.at(i - 1)) / (kMarks.at(i) - kMarks.at(i - 1));
            return (i - 1 + part) / (kMarks.size() - 1);
        }
    }
    return 1;
}

void SpeedDial::setMode(Mode mode, const QString &caption)
{
    m_caption = caption;
    if (mode != m_mode || mode == Mode::Ready) {
        m_move->stop();
        m_target = m_shown = 0;
    }
    m_mode = mode;
    setAccessibleName(mode == Mode::Ready ? QStringLiteral("Start the speed test") : QStringLiteral("Stop the speed test"));
    setToolTip(accessibleName());
    syncSpin();
    update();
}

void SpeedDial::setSpeed(double mbps)
{
    m_target = mbps;
    if (!isVisible() || !Theme::animationsEnabled()) {
        m_shown = mbps;
        update();
        return;
    }
    m_move->stop();
    m_move->setStartValue(m_shown);
    m_move->setEndValue(mbps);
    m_move->start();
}

void SpeedDial::syncSpin()
{
    const bool run = m_mode == Mode::Working && isVisible() && Theme::animationsEnabled();
    if (run && m_spin->state() != QAbstractAnimation::Running)
        m_spin->start();
    else if (!run)
        m_spin->stop();
}

void SpeedDial::showEvent(QShowEvent *event)
{
    QAbstractButton::showEvent(event);
    syncSpin();
}

void SpeedDial::hideEvent(QHideEvent *event)
{
    QAbstractButton::hideEvent(event);
    m_spin->stop();
}

void SpeedDial::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    update();
}

// Ready to start, the button leans a few pixels towards the mouse. The area
// that can be clicked does not move.
void SpeedDial::mouseMoveEvent(QMouseEvent *event)
{
    QAbstractButton::mouseMoveEvent(event);
    if (m_mode != Mode::Ready || !isEnabled() || !Motion::enabled())
        return;
    m_pull = (event->position() - QRectF(rect()).center()) * 0.045;
    update();
}

void SpeedDial::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    const QPointF from = m_pull;
    Motion::run(this, "pull", Motion::kNormal, [this, from](double t) {
        m_pull = from * (1 - t);
        update();
    });
    update();
}

bool SpeedDial::hitButton(const QPoint &pos) const
{
    return QLineF(QRectF(rect()).center(), pos).length() <= qMin(width(), height()) / 2.0;
}

void SpeedDial::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF centre = QRectF(rect()).center();
    const double radius = qMin(width(), height()) / 2.0 - 10;
    const QRectF ring(centre.x() - radius, centre.y() - radius, 2 * radius, 2 * radius);
    const QColor line = isEnabled() ? c.accent : c.rule;

    if (m_mode == Mode::Ready) {
        p.save();
        p.translate(m_pull);
        p.setPen(Qt::NoPen);
        p.setBrush(isDown() ? c.railSelected : underMouse() && isEnabled() ? c.selection : c.sheet);
        p.drawEllipse(ring);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(line, 3));
        p.drawEllipse(ring);
        p.setPen(QPen(isEnabled() ? c.selection : c.neutralTint, 6));
        p.drawEllipse(ring.adjusted(9, 9, -9, -9));
        p.setPen(isEnabled() ? c.accent : c.muted);
        p.setFont(Theme::uiFont(40, QFont::DemiBold));
        p.drawText(ring, Qt::AlignCenter, QStringLiteral("Go"));
        p.restore();
    } else {
        p.setPen(QPen(c.neutralTint, 10, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        const QRectF arc = ring.adjusted(5, 5, -5, -5);
        p.drawArc(arc, int(kStart * 16), int(-kSweep * 16));
        p.setPen(QPen(c.accent, 10, Qt::SolidLine, Qt::RoundCap));
        if (m_mode == Mode::Working) {
            // A part of the ring travels along it: working, nothing to show yet.
            const double from = m_turn * (kSweep - 40);
            p.drawArc(arc, int((kStart - from) * 16), int(-40 * 16));
        } else {
            const double part = position(m_shown);
            if (part > 0)
                p.drawArc(arc, int(kStart * 16), int(-kSweep * part * 16));
            p.setFont(Theme::uiFont(11));
            p.setPen(c.muted);
            for (int i = 0; i < kMarks.size(); ++i) {
                const double angle = qDegreesToRadians(kStart - kSweep * i / (kMarks.size() - 1));
                const QPointF at = centre + QPointF(qCos(angle), -qSin(angle)) * (radius - 28);
                p.drawText(QRectF(at.x() - 18, at.y() - 8, 36, 16), Qt::AlignCenter, QString::number(kMarks.at(i)));
            }
        }
        p.setPen(c.muted);
        p.setFont(Theme::uiFont(13));
        p.drawText(QRectF(centre.x() - 80, centre.y() - 48, 160, 18), Qt::AlignCenter, m_caption);
        if (m_mode == Mode::Transfer) {
            p.setPen(c.ink);
            p.setFont(Theme::uiFont(36, QFont::DemiBold));
            p.drawText(QRectF(centre.x() - 80, centre.y() - 28, 160, 46), Qt::AlignCenter,
                       QString::number(m_shown, 'f', m_shown < 100 ? 1 : 0));
            p.setPen(c.muted);
            p.setFont(Theme::uiFont(13));
            p.drawText(QRectF(centre.x() - 80, centre.y() + 20, 160, 18), Qt::AlignCenter, QStringLiteral("Mbps now"));
        }
        // A click stops the test: said in the gap of the ring.
        p.setPen(underMouse() ? c.accent : c.ink2);
        p.setFont(Theme::uiFont(13, QFont::DemiBold));
        p.drawText(QRectF(centre.x() - 50, centre.y() + radius - 34, 100, 20), Qt::AlignCenter, QStringLiteral("Stop"));
    }
    if (hasFocus()) {
        p.setPen(QPen(c.accent, 1.5, Qt::DotLine));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(ring.adjusted(-6, -6, 6, 6));
    }
}
