#include "ui/HoverTip.h"

#include "ui/Motion.h"
#include "ui/Theme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QGraphicsItem>
#include <QGraphicsView>
#include <QHeaderView>
#include <QHelpEvent>
#include <QLabel>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QTabBar>
#include <QTextLayout>

#include <cmath>

namespace {

constexpr int kShadow = 14, kPadX = 13, kPadY = 10, kGap = 4;

// The card itself: a small window that takes no clicks and no focus.
class Card : public QWidget
{
public:
    Card()
        : QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setObjectName(QStringLiteral("hoverTip"));
    }
    void present(const Tip &tip, const QPoint &mouse, const QScreen *screen)
    {
        const bool wasVisible = isVisible();
        m_tip = tip;
        setAccessibleName(tip.title);
        setAccessibleDescription(tip.body);
        const QFontMetrics title(titleFont()), body(bodyFont());
        constexpr int flags = Qt::TextWordWrap;
        const QRect room(0, 0, HoverTip::kWidth - 2 * kPadX, 2000);
        m_titleBox = tip.title.isEmpty() ? QRect() : title.boundingRect(room, flags, tip.title);
        m_bodyBox = tip.body.isEmpty() ? QRect() : body.boundingRect(room, flags, tip.body);
        const int gap = m_titleBox.isEmpty() || m_bodyBox.isEmpty() ? 0 : kGap;
        const QSize card(qMax(m_titleBox.width(), m_bodyBox.width()) + 2 * kPadX + 2, m_titleBox.height() + gap + m_bodyBox.height() + 2 * kPadY);
        m_titleBox = QRect(kShadow + kPadX, kShadow + kPadY, card.width() - 2 * kPadX, m_titleBox.height());
        m_bodyBox = QRect(kShadow + kPadX, m_titleBox.top() + m_titleBox.height() + gap, card.width() - 2 * kPadX, m_bodyBox.height());

        // Below the mouse, or above it at the lower edge of the screen.
        const QRect area = screen ? screen->availableGeometry() : QRect(0, 0, 1920, 1080);
        QPoint at(mouse.x() + 10, mouse.y() + 20);
        if (at.y() + card.height() > area.bottom() - 4)
            at.setY(mouse.y() - card.height() - 10);
        at.setX(qBound(area.left() + 4, at.x(), qMax(area.left() + 4, area.right() - card.width() - 4)));
        m_place = QPoint(at.x() - kShadow, at.y() - kShadow);
        resize(card + QSize(2 * kShadow, 2 * kShadow));
        update();
        if (wasVisible && windowOpacity() > 0.9) { // from one thing to the next: no new entrance
            move(m_place);
            return;
        }
        setWindowOpacity(Motion::enabled() ? 0 : 1);
        move(m_place);
        show();
        Motion::run(this, "appear", 130, [this](double t) {
            setWindowOpacity(t);
            move(m_place + QPoint(0, int(std::lround(5 * (1 - t)))));
        });
    }
    void dismiss()
    {
        Motion::cancel(this, "appear");
        hide();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF card = QRectF(rect()).adjusted(kShadow, kShadow, -kShadow, -kShadow);
        p.setPen(Qt::NoPen);
        for (int i = kShadow - 2; i > 0; i -= 2) {
            const double near = 1.0 - double(i) / kShadow;
            p.setBrush(QColor(0, 0, 0, int(13 * near * near) + 1));
            p.drawRoundedRect(card.adjusted(-i, -i + 3, i, i + 3), 9 + i, 9 + i);
        }
        p.setPen(QPen(c.rule, 1));
        p.setBrush(c.surface);
        p.drawRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), 9, 9);
        p.setFont(titleFont());
        p.setPen(c.ink);
        p.drawText(m_titleBox, Qt::TextWordWrap, m_tip.title);
        p.setFont(bodyFont());
        p.setPen(m_tip.title.isEmpty() ? c.ink : c.ink2);
        p.drawText(m_bodyBox, Qt::TextWordWrap, m_tip.body);
    }

private:
    static QFont titleFont() { return Theme::uiFont(13, QFont::DemiBold); }
    static QFont bodyFont() { return Theme::uiFont(13); }

    Tip m_tip;
    QRect m_titleBox, m_bodyBox;
    QPoint m_place;
};

QPointer<Card> g_card;
QRect g_area; // global, what the card is about

// "Title\n\nText" or just text.
Tip split(const QString &text, const QRect &area = {})
{
    const qsizetype cut = text.indexOf(QStringLiteral("\n\n"));
    if (cut > 0 && cut < 60)
        return {text.left(cut), text.mid(cut + 2), area};
    return {{}, text, area};
}

Tip about(const QString &word, const QRect &area)
{
    Tip t = Glossary::explain(word);
    t.area = area;
    return t;
}

Tip ofCell(const QAbstractItemView *view, const QPoint &pos)
{
    const QModelIndex index = view->indexAt(pos);
    if (!index.isValid())
        return {};
    const QRect area = view->visualRect(index);
    const QString shown = index.data(Qt::DisplayRole).toString().simplified();
    const QString words = index.data(Qt::ToolTipRole).toString();
    if (!words.isEmpty()) {
        Tip t = split(words, area);
        if (t.title.isEmpty() && shown != t.body && !shown.isEmpty() && shown.size() <= 40)
            t.title = shown;
        return t;
    }
    if (Tip t = about(shown, area); !t.isEmpty())
        return t;
    // At least the whole text, where the column is too narrow for it.
    if (!shown.isEmpty() && view->sizeHintForIndex(index).width() > area.width() + 2)
        return {{}, shown, area};
    return {};
}

Tip ofOne(QWidget *w, const QPoint &pos)
{
    if (const auto *source = dynamic_cast<const TipSource *>(w))
        return source->tipAt(pos);
    if (auto *header = qobject_cast<QHeaderView *>(w->parentWidget()); header && w == header->viewport()) {
        const int section = header->logicalIndexAt(pos);
        if (section < 0 || !header->model())
            return {};
        const bool across = header->orientation() == Qt::Horizontal;
        const int from = header->sectionViewportPosition(section), size = header->sectionSize(section);
        const QRect area = across ? QRect(from, 0, size, w->height()) : QRect(0, from, w->width(), size);
        const QString words = header->model()->headerData(section, header->orientation(), Qt::ToolTipRole).toString();
        const QString name = header->model()->headerData(section, header->orientation(), Qt::DisplayRole).toString();
        Tip t = words.isEmpty() ? about(name, area) : split(words, area);
        if (t.title.isEmpty() && !t.body.isEmpty())
            t.title = name;
        return t;
    }
    if (const auto *view = qobject_cast<QAbstractItemView *>(w->parentWidget()); view && w == view->viewport()) {
        if (Tip t = ofCell(view, pos); !t.isEmpty())
            return t;
    }
    if (const auto *scene = qobject_cast<QGraphicsView *>(w->parentWidget()); scene && w == scene->viewport()) {
        for (QGraphicsItem *item = scene->itemAt(pos); item; item = item->parentItem()) {
            if (!item->toolTip().isEmpty())
                return split(item->toolTip(), scene->mapFromScene(item->sceneBoundingRect()).boundingRect());
        }
    }
    if (const auto *bar = qobject_cast<QTabBar *>(w)) {
        const int tab = bar->tabAt(pos);
        if (tab >= 0)
            return bar->tabToolTip(tab).isEmpty() ? about(bar->tabText(tab), bar->tabRect(tab)) : split(bar->tabToolTip(tab), bar->tabRect(tab));
    }
    if (!w->toolTip().isEmpty())
        return split(w->toolTip());
    // The names in front of values.
    if (const auto *label = qobject_cast<QLabel *>(w)) {
        static const QStringList keys{QStringLiteral("methodKey"), QStringLiteral("metaKey"), QStringLiteral("sectionTitle"), QStringLiteral("panelTitle"), QStringLiteral("legendText")};
        if (keys.contains(label->objectName()))
            return Glossary::explain(label->text());
    }
    return {};
}

class Filter : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject *object, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::ToolTip: {
            if (!object->isWidgetType())
                return false;
            auto *widget = static_cast<QWidget *>(object);
            const auto *help = static_cast<QHelpEvent *>(event);
            for (QWidget *w = widget; w; w = w->isWindow() ? nullptr : w->parentWidget()) {
                const QPoint pos = w->mapFromGlobal(help->globalPos());
                const Tip tip = ofOne(w, pos);
                if (tip.isEmpty())
                    continue;
                const QRect area = tip.area.isEmpty() ? w->rect() : tip.area;
                g_area = QRect(w->mapToGlobal(area.topLeft()), area.size());
                if (!g_card)
                    g_card = new Card;
                g_card->present(tip, help->globalPos(), widget->screen());
                return true;
            }
            HoverTip::hide();
            return false;
        }
        case QEvent::MouseMove:
            if (g_card && g_card->isVisible() && !g_area.contains(static_cast<QMouseEvent *>(event)->globalPosition().toPoint()))
                HoverTip::hide();
            break;
        case QEvent::Leave:
            if (g_card && g_card->isVisible() && object->isWidgetType() && !g_area.contains(QCursor::pos()))
                HoverTip::hide();
            break;
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::Wheel:
        case QEvent::KeyPress:
        case QEvent::WindowDeactivate:
        case QEvent::ApplicationDeactivate:
            HoverTip::hide();
            break;
        default:
            break;
        }
        return false;
    }
};

} // namespace

namespace HoverTip {

void install(QApplication &app)
{
    if (app.property("hoverTipInstalled").toBool())
        return;
    app.setProperty("hoverTipInstalled", true);
    app.installEventFilter(new Filter(&app));
    QObject::connect(&app, &QApplication::aboutToQuit, [] { delete g_card.data(); });
}

Tip find(QWidget *widget, const QPoint &pos)
{
    for (QWidget *w = widget; w; w = w->isWindow() ? nullptr : w->parentWidget()) {
        const Tip tip = ofOne(w, w->mapFromGlobal(widget->mapToGlobal(pos)));
        if (!tip.isEmpty())
            return tip;
    }
    return {};
}

QWidget *shown() { return g_card && g_card->isVisible() ? g_card.data() : nullptr; }

void hide()
{
    if (g_card)
        g_card->dismiss();
}

} // namespace HoverTip
