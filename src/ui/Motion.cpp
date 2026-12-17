#include "ui/Motion.h"

#include "ui/Theme.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCursor>
#include <QDialog>
#include <QElapsedTimer>
#include <QEvent>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QVariantAnimation>
#include <cmath>

namespace {

std::optional<bool> g_override;

double mix(double a, double b, double t) { return a + (b - a) * t; }

// A tick, drawn along its own line from 0 to 1.
void paintTick(QPainter &p, const QPointF &centre, double size, double part, const QColor &colour)
{
    const QPointF a = centre + QPointF(-0.36, 0.02) * size, b = centre + QPointF(-0.08, 0.28) * size, c = centre + QPointF(0.38, -0.26) * size;
    QPolygonF line{a};
    if (part <= 0.4) {
        line << a + (b - a) * (part / 0.4);
    } else {
        line << b << b + (c - b) * ((part - 0.4) / 0.6);
    }
    p.setPen(QPen(colour, qMax(1.6, size * 0.12), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPolyline(line);
}

// Lies on a button and shows what its work is doing. Clicks go through it.
class ButtonCover : public QWidget
{
public:
    explicit ButtonCover(QAbstractButton *button)
        : QWidget(button)
        , m_spin(new QVariantAnimation(this))
    {
        setObjectName(QStringLiteral("buttonCover"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(button->rect());
        button->installEventFilter(this);
        m_spin->setStartValue(0.0);
        m_spin->setEndValue(1.0);
        m_spin->setDuration(900);
        m_spin->setLoopCount(-1);
        connect(m_spin, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            m_turn = v.toDouble();
            update();
        });
    }
    static ButtonCover *of(const QAbstractButton *button, bool create)
    {
        auto *cover = static_cast<ButtonCover *>(button->findChild<QWidget *>(QStringLiteral("buttonCover"), Qt::FindDirectChildrenOnly));
        return cover || !create ? cover : new ButtonCover(const_cast<QAbstractButton *>(button));
    }

    bool isBusy() const { return m_busy; }
    void setBusy(bool busy)
    {
        if (busy == m_busy)
            return;
        m_busy = busy;
        if (busy) {
            m_since.start();
            m_tick = -1;
            setGeometry(parentWidget()->rect());
            show();
            raise();
            if (Motion::enabled())
                m_spin->start();
            fade(1);
        } else {
            // Very short work would only flicker. The button itself works again already.
            const qint64 left = Motion::enabled() ? qMax<qint64>(0, 320 - m_since.elapsed()) : 0;
            QTimer::singleShot(int(left), this, [this] {
                if (!m_busy && m_tick < 0)
                    fade(0);
            });
        }
    }
    void confirm()
    {
        m_busy = false;
        m_spin->stop();
        m_tick = 0;
        setGeometry(parentWidget()->rect());
        show();
        raise();
        fade(1);
        Motion::run(this, "tick", 260, [this](double t) {
            m_tick = t;
            update();
        });
        QTimer::singleShot(1100, this, [this] {
            if (!m_busy && m_tick >= 0)
                fade(0);
        });
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Resize)
            setGeometry(static_cast<QWidget *>(object)->rect());
        return false;
    }
    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::colors(this);
        const QString variant = parentWidget()->property("variant").toString();
        const bool quiet = variant == QLatin1String("secondary");
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setOpacity(m_opacity);
        // The button's own shape, so it seems to change rather than to be covered.
        p.setPen(QPen(quiet ? c.rule : c.fill, 1));
        p.setBrush(quiet ? c.surface : c.fill);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
        const QColor ink = quiet ? c.accent : c.onFill;
        const QPointF centre = QRectF(rect()).center();
        const double size = qMin(16.0, height() * 0.55);
        if (m_tick >= 0) {
            const double pulse = 1 + 0.18 * std::sin(m_tick * 3.14159);
            paintTick(p, centre, size * 1.05 * pulse, m_tick, quiet ? c.ok : c.onFill);
            return;
        }
        const QRectF ring(centre.x() - size / 2, centre.y() - size / 2, size, size);
        QColor track = ink;
        track.setAlpha(60);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(track, 2));
        p.drawEllipse(ring);
        p.setPen(QPen(ink, 2, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(ring, int((90 - m_turn * 360) * 16), -100 * 16);
    }

private:
    void fade(double to)
    {
        const double from = m_opacity;
        Motion::run(this, "fade", Motion::kQuick, [this, from, to](double t) {
            m_opacity = mix(from, to, t);
            update();
        }, [this, to] {
            if (to > 0)
                return;
            m_spin->stop();
            m_tick = -1;
            hide();
        });
    }

    QVariantAnimation *m_spin;
    QElapsedTimer m_since;
    bool m_busy = false;
    double m_turn = 0;
    double m_tick = -1; // 0..1 while a tick is shown
    double m_opacity = 0;
};

// The line under the chosen tab. The stylesheet draws none of its own.
class TabLine : public QWidget
{
public:
    explicit TabLine(QTabBar *bar)
        : QWidget(bar)
        , m_bar(bar)
    {
        setObjectName(QStringLiteral("tabLine"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        bar->installEventFilter(this);
        connect(bar, &QTabBar::currentChanged, this, [this] { go(true); });
        go(false);
        show();
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show || event->type() == QEvent::StyleChange)
            QTimer::singleShot(0, this, [this] { go(false); }); // the tabs have their new places then
        return false;
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(Theme::colors(this).accent);
        p.drawRoundedRect(QRectF(m_left, height() - 2, m_width, 2), 1, 1);
    }

private:
    void go(bool glide)
    {
        setGeometry(m_bar->rect());
        raise();
        const int i = m_bar->currentIndex();
        if (i < 0)
            return;
        // The margins are those of QTabBar::tab in the stylesheet.
        const auto *tabs = qobject_cast<const QTabWidget *>(m_bar->parentWidget());
        const int before = i == 0 && tabs && tabs->objectName() == QLatin1String("toolTabs") ? 32 : 0;
        const QRect r = m_bar->tabRect(i).adjusted(before, 0, -22, 0);
        if (glide && m_bar->isVisible()) {
            const double left = m_left, right = m_left + m_width;
            const bool forward = r.left() > left;
            Motion::run(this, "glide", Motion::kNormal, [this, left, right, r, forward](double t) {
                // The leading end moves first, the other follows.
                const double late = t * t;
                m_left = mix(left, r.left(), forward ? late : t);
                m_width = mix(right, r.left() + r.width(), forward ? t : late) - m_left;
                update();
            });
            return;
        }
        Motion::cancel(this, "glide");
        m_left = r.left();
        m_width = r.width();
        update();
    }

    QTabBar *m_bar;
    double m_left = 0, m_width = 0;
};

// Covers new content and gives it free from top to bottom.
class Curtain : public QWidget
{
public:
    explicit Curtain(QWidget *content)
        : QWidget(content)
    {
        setObjectName(QStringLiteral("curtain"));
        setAttribute(Qt::WA_TransparentForMouseEvents); // the content can be used at once
        setGeometry(content->rect());
        content->installEventFilter(this);
        show();
        raise();
        Motion::run(this, "reveal", Motion::kNormal + 60, [this](double t) {
            m_part = t;
            update();
        }, [this] { deleteLater(); });
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Resize)
            setGeometry(static_cast<QWidget *>(object)->rect());
        return false;
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        // A soft edge of 60 px travels over what can be seen, not over the whole page.
        const double seen = qMin(height(), 900);
        const double edge = m_part * (seen + 60) - 60;
        QColor solid = Theme::colors(this).sheet, clear = solid;
        clear.setAlpha(0);
        QLinearGradient soft(0, edge, 0, edge + 60);
        soft.setColorAt(0, clear);
        soft.setColorAt(1, solid);
        p.fillRect(QRectF(0, edge, width(), 60), soft);
        p.fillRect(QRectF(0, edge + 60, width(), height()), solid);
    }

private:
    double m_part = 0;
};

class Dim : public QWidget
{
public:
    explicit Dim(QWidget *window)
        : QWidget(window)
    {
        setObjectName(QStringLiteral("stageDim"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(window->rect());
        show();
        raise();
        to(1);
    }
    void to(double target)
    {
        const double from = m_part;
        Motion::run(this, "dim", Motion::kQuick, [this, from, target](double t) {
            m_part = mix(from, target, t);
            update();
        }, [this, target] {
            if (target <= 0)
                deleteLater();
        });
    }

protected:
    void paintEvent(QPaintEvent *) override { QPainter(this).fillRect(rect(), QColor(0, 0, 0, int((Theme::isDark() ? 120 : 70) * m_part))); }

private:
    double m_part = 0;
};

class AppFilter : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() != QEvent::Show || !object->isWidgetType())
            return false;
        auto *widget = static_cast<QWidget *>(object);
        if (auto *bar = qobject_cast<QTabBar *>(widget)) {
            if (!bar->findChild<QWidget *>(QStringLiteral("tabLine"), Qt::FindDirectChildrenOnly))
                new TabLine(bar);
        } else if (qobject_cast<QMenu *>(widget) || widget->inherits("QComboBoxPrivateContainer")) {
            // Opened by a click: it comes from there. By keyboard: from its own top.
            const QPoint at = QCursor::pos();
            const QRect place = widget->geometry();
            const bool near = place.adjusted(-60, -60, 60, 60).contains(at);
            Motion::growFrom(widget, near ? QRect(at, QSize(1, 1)) : QRect(place.topLeft(), QSize(1, 1)));
        }
        return false;
    }
};

} // namespace

namespace Motion {

bool enabled()
{
    if (g_override)
        return *g_override;
    static const bool offscreen = QGuiApplication::platformName() == QLatin1String("offscreen");
    return !offscreen && Theme::animationsEnabled();
}

void overrideForTests(std::optional<bool> on) { g_override = on; }

void install(QApplication &app)
{
    if (app.property("motionInstalled").toBool())
        return;
    app.setProperty("motionInstalled", true);
    app.installEventFilter(new AppFilter(&app));
}

void cancel(QObject *owner, const char *name)
{
    const QString key = QStringLiteral("motion.") + QLatin1String(name);
    for (QVariantAnimation *old : owner->findChildren<QVariantAnimation *>(key, Qt::FindDirectChildrenOnly)) {
        old->disconnect();
        old->stop();
        old->setObjectName({});
        old->deleteLater();
    }
}

void run(QObject *owner, const char *name, int ms, const std::function<void(double)> &step, const std::function<void()> &done,
         QEasingCurve::Type curve)
{
    cancel(owner, name);
    if (!enabled()) {
        step(1);
        if (done)
            done();
        return;
    }
    auto *a = new QVariantAnimation(owner);
    a->setObjectName(QStringLiteral("motion.") + QLatin1String(name));
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    a->setDuration(ms);
    a->setEasingCurve(curve);
    QObject::connect(a, &QVariantAnimation::valueChanged, owner, [step](const QVariant &v) { step(v.toDouble()); });
    QObject::connect(a, &QVariantAnimation::finished, owner, [a, done] {
        a->setObjectName({});
        a->deleteLater();
        if (done)
            done();
    });
    step(0);
    a->start();
}

void setBusy(QAbstractButton *button, bool busy)
{
    if (ButtonCover *cover = ButtonCover::of(button, busy))
        cover->setBusy(busy);
    button->setAccessibleDescription(busy ? QStringLiteral("Working") : QString());
}

bool isBusy(const QAbstractButton *button)
{
    const ButtonCover *cover = ButtonCover::of(button, false);
    return cover && cover->isBusy();
}

void confirm(QAbstractButton *button)
{
    if (button->text().isEmpty() && !button->icon().isNull()) {
        // An icon button: its icon shrinks away while the tick grows in.
        if (!button->property("motionIcon").isValid())
            button->setProperty("motionIcon", button->icon());
        const QIcon own = button->property("motionIcon").value<QIcon>();
        const QSize size = button->iconSize();
        const auto show = [button, own, size](double part) {
            const double ratio = button->devicePixelRatioF();
            QPixmap canvas(size * ratio);
            canvas.setDevicePixelRatio(ratio);
            canvas.fill(Qt::transparent);
            {
                QPainter p(&canvas);
                p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
                const QPointF centre(size.width() / 2.0, size.height() / 2.0);
                if (part < 1) {
                    p.save();
                    p.setOpacity(1 - part);
                    p.translate(centre);
                    p.scale(1 - 0.5 * part, 1 - 0.5 * part);
                    p.translate(-centre);
                    own.paint(&p, QRect(QPoint(0, 0), size));
                    p.restore();
                }
                p.setOpacity(part);
                if (part > 0)
                    paintTick(p, centre, size.width() * 0.95 * (1 + 0.15 * std::sin(part * 3.14159)), part, Theme::colors().ok);
            }
            button->setIcon(QIcon(canvas));
        };
        run(button, "icon", kNormal + 60, show);
        QTimer::singleShot(1200, button, [button, own, show] {
            run(button, "icon", kNormal, [show](double t) { show(1 - t); }, [button, own] {
                button->setIcon(own); // follows the appearance again
                button->setProperty("motionIcon", QVariant());
            });
        });
        return;
    }
    ButtonCover::of(button, true)->confirm();
}

void reveal(QWidget *content)
{
    if (!enabled() || !content->isVisible())
        return;
    delete content->findChild<QWidget *>(QStringLiteral("curtain"), Qt::FindDirectChildrenOnly);
    new Curtain(content);
}

void stage(QWidget *window, QDialog *dialog)
{
    auto *dim = new Dim(window);
    QObject::connect(dialog, &QDialog::finished, dim, [dim] { dim->to(0); });
    QObject::connect(dialog, &QObject::destroyed, dim, [dim] { dim->to(0); });
}

void growFrom(QWidget *popup, const QRect &origin)
{
    if (!enabled())
        return;
    const QRect full(QPoint(0, 0), popup->size());
    QRect from = origin.translated(-popup->pos()).intersected(full);
    if (from.isEmpty()) // the origin lies beside the popup: take the nearest point of its edge
        from = QRect(QPoint(qBound(0, origin.center().x() - popup->x(), full.width() - 1), qBound(0, origin.center().y() - popup->y(), full.height() - 1)), QSize(1, 1));
    run(popup, "grow", kQuick, [popup, full, from](double t) {
        // Already half open in the first frame: the entries can be read and used at once.
        const double s = 0.5 + 0.5 * t;
        popup->setMask(QRect(QPoint(int(mix(from.left(), 0, s)), int(mix(from.top(), 0, s))),
                             QPoint(int(mix(from.right(), full.right(), s)), int(mix(from.bottom(), full.bottom(), s)))));
        popup->setWindowOpacity(qMin(1.0, 0.6 + t));
    }, [popup] {
        popup->clearMask();
        popup->setWindowOpacity(1);
    });
}

} // namespace Motion
