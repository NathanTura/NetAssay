#include "assistant/AssayPanel.h"

#include "ui/Motion.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

namespace {

constexpr int kSide = 18;

// A soft shadow under a rounded shape, strongest close to it.
void paintShadow(QPainter *p, const QRectF &shape, double radius, int reach, int strength)
{
    p->setPen(Qt::NoPen);
    for (int i = reach; i > 0; i -= 2) {
        const double near = 1.0 - double(i) / reach;
        p->setBrush(QColor(0, 0, 0, qRound(strength * near * near) + 1));
        p->drawRoundedRect(shape.adjusted(-i, -i + 3, i, i + 3), radius + i, radius + i);
    }
}

QLabel *textLabel(const QString &text, const char *name, QWidget *parent, Qt::TextFormat format = Qt::PlainText)
{
    auto *l = new QLabel(parent);
    l->setObjectName(QString::fromLatin1(name));
    l->setTextFormat(format); // values come from the network: as markup only through richText()
    l->setText(text);
    l->setWordWrap(true);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}

QPushButton *linkButton(const QString &text, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setObjectName(QStringLiteral("assayLink"));
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

// Assay's face: the symbol of her button, small, beside her name.
class Face : public QWidget
{
public:
    Face(int size, QWidget *parent)
        : QWidget(parent)
    {
        setFixedSize(size, size);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::colors();
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.setPen(Qt::NoPen);
        p.setBrush(c.fill);
        p.drawEllipse(rect());
        const int s = width() * 11 / 20;
        p.drawPixmap(QRectF((width() - s) / 2.0, (height() - s) / 2.0, s, s), Theme::iconPixmap(QStringLiteral("assay"), c.onFill, s, devicePixelRatioF()), QRectF());
    }
};

} // namespace

// ---- The round button -----------------------------------------------------------------------

AssayButton::AssayButton(QWidget *parent)
    : QAbstractButton(parent)
{
    setObjectName(QStringLiteral("assayButton"));
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setFixedSize(sizeHint());
    setAccessibleName(QStringLiteral("Ask Assay"));
    setToolTip(QStringLiteral("Ask Assay about this page (F1). Drag to move."));
    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        setToolTip(on ? QStringLiteral("Close Assay (F1). Drag to move.") : QStringLiteral("Ask Assay about this page (F1). Drag to move."));
        const double from = m_open, to = on ? 1 : 0;
        Motion::run(this, "turn", Motion::kNormal, [this, from, to](double t) {
            m_open = from + (to - from) * t;
            update();
        });
    });
    const auto press = [this](double to) {
        const double from = m_press;
        Motion::run(this, "press", 100, [this, from, to](double t) {
            m_press = from + (to - from) * t;
            update();
        });
    };
    connect(this, &QAbstractButton::pressed, this, [press] { press(1); });
    connect(this, &QAbstractButton::released, this, [press] { press(0); });
    connect(Theme::notifier(), &Theme::Notifier::changed, this, qOverload<>(&QWidget::update));
}

bool AssayButton::hitButton(const QPoint &pos) const
{
    return QLineF(rect().toRectF().center(), pos).length() <= kCircle / 2.0;
}

void AssayButton::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        event->ignore(); // a second button during a drag changes nothing
        return;
    }
    m_pressedAt = event->globalPosition().toPoint();
    m_circleWas = circle().topLeft();
    m_moving = false;
    QAbstractButton::mousePressEvent(event);
}

void AssayButton::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint way = event->globalPosition().toPoint() - m_pressedAt;
    if (!m_moving && isDown() && way.manhattanLength() >= QApplication::startDragDistance()) {
        m_moving = true; // from here on it is a move and no click any more
        setCursor(Qt::ClosedHandCursor);
    }
    if (m_moving)
        emit dragged(m_circleWas + way);
    else
        QAbstractButton::mouseMoveEvent(event);
}

void AssayButton::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    if (!m_moving) {
        QAbstractButton::mouseReleaseEvent(event);
        return;
    }
    m_moving = false;
    setCursor(Qt::PointingHandCursor);
    setDown(false); // without a click
    emit released();
    emit dropped();
}

void AssayButton::focusInEvent(QFocusEvent *event)
{
    m_byKeyboard = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
    QAbstractButton::focusInEvent(event);
}

void AssayButton::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    update();
}

void AssayButton::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    update();
}

void AssayButton::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.translate(rect().toRectF().center());
    const double size = 1.0 - 0.05 * m_press;
    p.scale(size, size);
    const double r = kCircle / 2.0;
    const QRectF circle(-r, -r, 2 * r, 2 * r);
    paintShadow(&p, circle.adjusted(1, 1, -1, -1), r, 6, 26);
    p.setBrush(isDown() ? c.fillPressed : underMouse() ? c.fillHover : c.fill);
    p.drawEllipse(circle);
    if (hasFocus() && m_byKeyboard) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(c.onFill, 2));
        p.drawEllipse(circle.adjusted(4, 4, -4, -4));
    }
    // One symbol turns away while the other turns in.
    const auto symbol = [&](const QString &name, double shown, double angle) {
        if (shown <= 0.01)
            return;
        constexpr int s = 24;
        p.save();
        p.setOpacity(shown);
        p.rotate(angle);
        p.scale(0.6 + 0.4 * shown, 0.6 + 0.4 * shown);
        p.drawPixmap(QRectF(-s / 2.0, -s / 2.0, s, s), Theme::iconPixmap(name, c.onFill, s, devicePixelRatioF()), QRectF());
        p.restore();
    };
    symbol(QStringLiteral("assay"), 1 - m_open, 60 * m_open);
    symbol(QStringLiteral("close"), m_open, -60 * (1 - m_open));
}

// ---- Questions beside each other ---------------------------------------------------------------

ChipLayout::~ChipLayout()
{
    qDeleteAll(m_items);
}

QSize ChipLayout::minimumSize() const
{
    const QMargins m = contentsMargins();
    return {60, m.top() + m.bottom()}; // the width decides; see heightForWidth()
}

void ChipLayout::setGeometry(const QRect &rect)
{
    QLayout::setGeometry(rect);
    arrange(rect, true);
}

int ChipLayout::arrange(const QRect &rect, bool apply) const
{
    const QRect inner = rect.marginsRemoved(contentsMargins());
    int x = inner.x(), y = inner.y(), row = 0;
    for (QLayoutItem *item : m_items) {
        const QSize size = item->sizeHint().boundedTo({inner.width(), 1000});
        if (x > inner.x() && x + size.width() > inner.x() + inner.width()) {
            x = inner.x();
            y += row + m_gap;
            row = 0;
        }
        if (apply)
            item->setGeometry(QRect(QPoint(x, y), size));
        x += size.width() + m_gap;
        row = qMax(row, size.height());
    }
    return y + row - rect.y() + contentsMargins().bottom();
}

// ---- Opening and closing ----------------------------------------------------------------------

// A picture of the window that grows out of the button. The real one waits
// outside meanwhile, with the keyboard focus already in it.
class AssayZoom : public QWidget
{
public:
    explicit AssayZoom(QWidget *parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    void show(const QPixmap &picture, const QRect &place, const QPoint &origin)
    {
        m_picture = picture;
        m_origin = origin - place.topLeft();
        setGeometry(place);
        raise();
        QWidget::show();
    }
    // Also turns around half-way, from where it is.
    void go(bool open, const std::function<void()> &done)
    {
        const double from = m_shown, to = open ? 1 : 0;
        Motion::run(this, "zoom", open ? 220 : 130, [this, from, to](double t) {
            m_shown = from + (to - from) * t;
            update();
        }, done);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setOpacity(qMin(1.0, m_shown * 1.8));
        const double size = 0.7 + 0.3 * m_shown;
        p.translate(m_origin);
        p.scale(size, size);
        p.translate(-m_origin);
        p.drawPixmap(0, 0, m_picture);
    }

private:
    QPixmap m_picture;
    QPointF m_origin;
    double m_shown = 0;
};

void AssayPanel::setOpen(bool open, const QPoint &origin)
{
    if (open == m_open)
        return;
    m_open = open;
    Motion::cancel(this, "side");
    m_late = {};
    const QRect full = m_home.adjusted(-kShadow, -kShadow, kShadow, kShadow);
    if (open)
        refreshQuestions(); // before it is shown, so that the growing picture is complete
    if (!Motion::enabled()) {
        setGeometry(full);
        setVisible(open);
        raise();
        return;
    }
    if (!m_zoom)
        m_zoom = new AssayZoom(parentWidget());
    if (open) {
        resize(full.size());
        move(parentWidget()->width(), full.y());
        show();
        raise();
        layout()->activate();
    }
    m_zoom->show(grab(), full, origin);
    if (!open)
        hide();
    m_zoom->go(open, [this, open] {
        m_zoom->deleteLater();
        m_zoom = nullptr;
        if (open)
            moveHome();
    });
}

// ---- Place ------------------------------------------------------------------------------------------

void AssayPanel::placeBeside(const QRect &circle, const QRect &area)
{
    const QRect before = m_home;
    const Qt::Edges freeBefore = m_free;
    const int above = circle.top() - kGap - area.top();
    const int below = area.bottom() - circle.bottom() - kGap;
    const bool right = circle.center().x() >= area.center().x(); // the window reaches to the left then
    const QSize size = m_wanted.boundedTo(area.size());
    QRect r(QPoint(), size);
    if (qMax(above, below) >= kSmallest.height()) {
        // Above or below. It stays where it is until the other side is clearly better.
        bool up = above >= below;
        if (m_free & Qt::TopEdge && above >= kSmallest.height() && above + 60 > below)
            up = true;
        else if (m_free & Qt::BottomEdge && below >= kSmallest.height() && below + 60 > above)
            up = false;
        r.setHeight(qMin(size.height(), up ? above : below));
        if (up)
            r.moveBottom(circle.top() - kGap - 1);
        else
            r.moveTop(circle.bottom() + kGap + 1);
        if (right)
            r.moveRight(circle.right());
        else
            r.moveLeft(circle.left());
        m_free = (right ? Qt::LeftEdge : Qt::RightEdge) | (up ? Qt::TopEdge : Qt::BottomEdge);
    } else {
        // Half-way up in a low window: beside the button.
        r.setWidth(qMin(size.width(), right ? circle.left() - kGap - area.left() : area.right() - circle.right() - kGap));
        if (right)
            r.moveRight(circle.left() - kGap - 1);
        else
            r.moveLeft(circle.right() + kGap + 1);
        r.moveBottom(circle.bottom());
        m_free = (right ? Qt::LeftEdge : Qt::RightEdge) | Qt::TopEdge;
    }
    r.moveLeft(qBound(area.left(), r.left(), area.right() + 1 - r.width()));
    r.moveTop(qBound(area.top(), r.top(), area.bottom() + 1 - r.height()));
    m_home = r;
    if (m_free != freeBefore)
        putEdges();

    // A change of sides is a jump: glide over what is left of it, while it keeps
    // following the button.
    const QPoint jump = before.topLeft() - r.topLeft();
    if (m_free != freeBefore && isVisible() && !m_zoom && before.isValid() && Motion::enabled()) {
        const QPointF from = m_late + jump;
        Motion::run(this, "side", 200, [this, from](double t) {
            m_late = from * (1 - t);
            moveHome();
        });
        return;
    }
    moveHome();
}

void AssayPanel::moveHome()
{
    if (!m_zoom)
        setGeometry(m_home.adjusted(-kShadow, -kShadow, kShadow, kShadow).translated(m_late.toPoint()));
}

// ---- Resizing -------------------------------------------------------------------------------------

// An edge of the window, invisible: only the mouse pointer shows that it can be
// dragged. The edges next to the button stay where they are.
class AssayEdge : public QWidget
{
public:
    explicit AssayEdge(AssayPanel *panel)
        : QWidget(panel)
        , m_panel(panel)
    {
    }
    void setEdges(Qt::Edges edges)
    {
        m_edges = edges;
        const bool falling = edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge);
        setCursor(!(edges & (Qt::TopEdge | Qt::BottomEdge)) ? Qt::SizeHorCursor
                  : !(edges & (Qt::LeftEdge | Qt::RightEdge)) ? Qt::SizeVerCursor
                  : falling ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        m_from = event->globalPosition().toPoint();
        m_size = m_panel->card().size();
        m_dragging = true;
        m_moved = false;
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_dragging)
            return;
        const QPoint way = event->globalPosition().toPoint() - m_from;
        if (!m_moved && way.isNull())
            return;
        m_moved = true;
        // The other direction keeps what was wanted, even if there is no room for it now.
        QSize size = m_panel->wantedSize();
        if (m_edges & (Qt::LeftEdge | Qt::RightEdge))
            size.setWidth(m_size.width() + (m_edges & Qt::LeftEdge ? -way.x() : way.x()));
        if (m_edges & (Qt::TopEdge | Qt::BottomEdge))
            size.setHeight(m_size.height() + (m_edges & Qt::TopEdge ? -way.y() : way.y()));
        m_panel->setWantedSize(size.expandedTo(AssayPanel::kSmallest));
        emit m_panel->sizeWanted();
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!m_dragging || event->button() != Qt::LeftButton)
            return;
        m_dragging = false;
        if (!m_moved)
            return; // a click is no new size
        // What did not fit is not remembered.
        QSize size = m_panel->wantedSize();
        if (m_edges & (Qt::LeftEdge | Qt::RightEdge))
            size.setWidth(m_panel->card().width());
        if (m_edges & (Qt::TopEdge | Qt::BottomEdge))
            size.setHeight(m_panel->card().height());
        m_panel->setWantedSize(size);
        emit m_panel->sizeChosen();
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        m_dragging = false;
        m_panel->setWantedSize({});
        emit m_panel->sizeWanted();
        emit m_panel->sizeChosen();
    }

private:
    AssayPanel *m_panel;
    Qt::Edges m_edges;
    QPoint m_from;
    QSize m_size;
    bool m_dragging = false;
    bool m_moved = false;
};

void AssayPanel::setWantedSize(const QSize &size)
{
    m_wanted = size.isValid() ? size.expandedTo(kSmallest) : QSize(kWidth, kHeight);
}

void AssayPanel::putEdges()
{
    constexpr int kOut = 6, kThick = 11, kCorner = 20; // outside the edge, in all, and the corner
    const Qt::Edges side = m_free & (Qt::LeftEdge | Qt::RightEdge), end = m_free & (Qt::TopEdge | Qt::BottomEdge);
    const QRect c = rect().adjusted(kShadow, kShadow, -kShadow, -kShadow);
    const bool left = side == Qt::LeftEdge, top = end == Qt::TopEdge;
    const int x = left ? c.left() - kOut : c.right() + 1 + kOut - kThick;
    const int y = top ? c.top() - kOut : c.bottom() + 1 + kOut - kThick;
    m_edges.at(0)->setGeometry(x, c.top(), kThick, c.height());
    m_edges.at(1)->setGeometry(c.left(), y, c.width(), kThick);
    m_edges.at(2)->setGeometry(left ? c.left() - kOut : c.right() + 1 + kOut - kCorner, top ? c.top() - kOut : c.bottom() + 1 + kOut - kCorner, kCorner, kCorner);
    m_edges.at(0)->setEdges(side);
    m_edges.at(1)->setEdges(end);
    m_edges.at(2)->setEdges(m_free);
    for (AssayEdge *e : std::as_const(m_edges))
        e->raise(); // the corner last
}

void AssayPanel::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    putEdges();
    fitQuestions();
}

// A long question is shortened to the width of the window.
void AssayPanel::fitQuestions()
{
    const int room = qMax(60, width() - 2 * kShadow - 2 * kSide - 30);
    for (QPushButton *b : m_buttons + m_simulationButtons) {
        b->ensurePolished(); // otherwise a new one is measured without its border
        const QString words = b->property("words").toString();
        const QString fitting = b->fontMetrics().elidedText(words, Qt::ElideRight, room);
        b->setText(QString(fitting).replace(QLatin1Char('&'), QStringLiteral("&&")));
        b->setToolTip(fitting == words ? QString() : words);
    }
    // As high as they need, but the answers keep the larger part.
    const int card = height() - 2 * kShadow, rest = 112; // title and footnote
    const int most = qMax(40, card - rest - card * 2 / 5);
    const auto heightFor = [this](int wide) {
        int high = 0;
        for (QWidget *part : std::initializer_list<QWidget *>{m_questions, m_simulationsTitle, m_simulationsHost}) {
            const int h = part == m_simulationsTitle ? part->sizeHint().height() : part->layout()->heightForWidth(wide);
            part->setFixedHeight(h);
            high += part->isHidden() ? 0 : h;
        }
        return high;
    };
    const int inner = width() - 2 * kShadow - 2;
    int high = heightFor(inner);
    if (high > most)
        high = heightFor(inner - m_askScroll->verticalScrollBar()->sizeHint().width()); // the bar takes some width
    m_askScroll->setFixedHeight(qMin(high, most));
}

// ---- The window ---------------------------------------------------------------------------------

AssayPanel::AssayPanel(Source source, QWidget *parent)
    : QFrame(parent)
    , m_source(std::move(source))
{
    setObjectName(QStringLiteral("assayPanel"));
    setAccessibleName(QStringLiteral("Assay"));
    setFocusPolicy(Qt::StrongFocus);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(kShadow + 1, kShadow + 1, kShadow + 1, kShadow + 1);
    layout->setSpacing(0);

    // Title: also the handle to move her.
    m_title = new QWidget(this);
    m_title->setCursor(Qt::OpenHandCursor);
    m_title->installEventFilter(this);
    auto *head = new QHBoxLayout(m_title);
    head->setContentsMargins(kSide, 14, 10, 12);
    head->setSpacing(11);
    auto *names = new QVBoxLayout;
    names->setSpacing(0);
    auto *name = new QLabel(QStringLiteral("Assay"), m_title);
    name->setObjectName(QStringLiteral("methodTitle"));
    m_about = new QLabel(m_title);
    m_about->setObjectName(QStringLiteral("recordFoot"));
    names->addWidget(name);
    names->addWidget(m_about);
    m_clear = linkButton(QStringLiteral("Clear"), m_title);
    m_clear->setToolTip(QStringLiteral("Remove all answers"));
    m_clear->hide();
    auto *close = new QPushButton(m_title);
    close->setObjectName(QStringLiteral("iconButton"));
    close->setIcon(Theme::icon(QStringLiteral("close"), &Theme::Palette::muted));
    close->setAccessibleName(QStringLiteral("Close Assay"));
    close->setToolTip(QStringLiteral("Close (F1)"));
    close->setCursor(Qt::ArrowCursor);
    head->addWidget(new Face(34, m_title));
    head->addLayout(names, 1);
    head->addWidget(m_clear);
    head->addWidget(close);
    layout->addWidget(m_title);

    const auto hairline = [this, layout] {
        auto *rule = new QFrame(this);
        rule->setObjectName(QStringLiteral("hairline"));
        rule->setFixedHeight(1);
        layout->addWidget(rule);
    };
    hairline();

    // The conversation.
    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("assayScroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *contents = new QWidget;
    contents->setObjectName(QStringLiteral("assayContents"));
    contents->setMinimumWidth(1); // one long word must not push everything else out of sight
    m_entries = new QVBoxLayout(contents);
    m_entries->setContentsMargins(kSide, 16, kSide, 8);
    m_entries->setSpacing(0);
    m_hello = new QWidget(contents);
    auto *hello = new QVBoxLayout(m_hello);
    hello->setContentsMargins(0, 2, 0, 0);
    hello->setSpacing(6);
    hello->addWidget(textLabel(QStringLiteral("What would you like to know?"), "assayHello", m_hello));
    hello->addWidget(textLabel(QStringLiteral("I explain what this page shows, using only its real values. If something was not measured, I say so."), "stateBody", m_hello));
    m_entries->addWidget(m_hello);
    m_entries->addStretch(1);
    m_scroll->setWidget(contents);
    layout->addWidget(m_scroll, 1);

    // What can be asked.
    hairline();
    m_askScroll = new QScrollArea(this);
    m_askScroll->setObjectName(QStringLiteral("assayScroll"));
    m_askScroll->setWidgetResizable(true);
    m_askScroll->setFrameShape(QFrame::NoFrame);
    m_askScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_askScroll->setFocusPolicy(Qt::NoFocus);
    auto *askContents = new QWidget;
    askContents->setObjectName(QStringLiteral("assayContents"));
    askContents->setMinimumWidth(1);
    auto *ask = new QVBoxLayout(askContents);
    ask->setContentsMargins(0, 0, 0, 0);
    ask->setSpacing(0);
    m_askScroll->setWidget(askContents);
    layout->addWidget(m_askScroll);
    const auto chipHost = [askContents, ask](int above) {
        auto *host = new QWidget(askContents);
        auto *chips = new ChipLayout(7);
        chips->setContentsMargins(kSide, above, kSide, 4);
        host->setLayout(chips);
        QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        policy.setHeightForWidth(true);
        host->setSizePolicy(policy);
        ask->addWidget(host);
        return host;
    };
    m_questions = chipHost(13);
    m_simulationsTitle = textLabel(QStringLiteral("Simulate"), "assayNote", askContents);
    m_simulationsTitle->setContentsMargins(kSide, 5, kSide, 0);
    m_simulationsTitle->hide();
    ask->addWidget(m_simulationsTitle);
    m_simulationsHost = chipHost(6);
    m_simulationsHost->hide();
    auto *note = textLabel(QStringLiteral("Built-in explanations, no AI. Nothing leaves this PC."), "assayNote", this);
    note->setContentsMargins(kSide, 5, kSide, 12);
    layout->addWidget(note);

    for (int i = 0; i < 3; ++i)
        m_edges << new AssayEdge(this);

    connect(close, &QPushButton::clicked, this, &AssayPanel::closeRequested);
    connect(m_clear, &QPushButton::clicked, this, &AssayPanel::clear);
    // Pages announce changes in many ways; while the window is open it simply looks.
    m_watch = new QTimer(this);
    m_watch->setInterval(700);
    connect(m_watch, &QTimer::timeout, this, &AssayPanel::refreshQuestions);
}

void AssayPanel::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF card = rect().adjusted(kShadow, kShadow, -kShadow, -kShadow);
    paintShadow(&p, card, 14, kShadow - 4, 7);
    p.setPen(QPen(c.rule, 1));
    p.setBrush(c.surface);
    p.drawRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
}

bool AssayPanel::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_title) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (event->type() == QEvent::MouseButtonPress && mouse->button() == Qt::LeftButton) {
            m_titleHeld = mouse->globalPosition().toPoint();
            m_title->setCursor(Qt::ClosedHandCursor);
            emit dragStarted();
            return true;
        }
        if (event->type() == QEvent::MouseMove && m_titleHeld) {
            emit dragged(mouse->globalPosition().toPoint() - *m_titleHeld);
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease && m_titleHeld && mouse->button() == Qt::LeftButton) {
            m_titleHeld.reset();
            m_title->setCursor(Qt::OpenHandCursor);
            emit dropped();
            return true;
        }
    }
    return QFrame::eventFilter(object, event);
}

void AssayPanel::showEvent(QShowEvent *event)
{
    QFrame::showEvent(event);
    refreshQuestions();
    m_watch->start();
}

void AssayPanel::hideEvent(QHideEvent *event)
{
    m_watch->stop();
    QFrame::hideEvent(event);
}

void AssayPanel::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        emit closeRequested();
        return;
    }
    QFrame::keyPressEvent(event);
}

void AssayPanel::refreshQuestions()
{
    const PageContext context = m_source({});
    const QString only = m_simulations.only ? m_simulations.only() : QString();
    const QList<AssayQuestion> questions = only.isEmpty() ? Explainer::questions(context) : QList<AssayQuestion>();
    const QString about = context.title + (context.part.isEmpty() ? QString() : QStringLiteral(" · ") + context.part);
    if (m_about->text() != about)
        m_about->setText(about);

    const QList<AssayQuestion> simulations = m_simulations.offered ? m_simulations.offered() : QList<AssayQuestion>();

    QStringList key{context.page, only};
    for (const AssayQuestion &q : questions + simulations)
        key << q.id + QLatin1Char('\t') + q.text;
    const QString offered = key.join(QLatin1Char('\n'));
    if (offered == m_offered)
        return; // the buttons stay as they are, and so does the keyboard focus
    m_offered = offered;
    offer(m_questions, m_buttons, questions);
    offer(m_simulationsHost, m_simulationButtons, simulations);
    m_simulationsTitle->setText(!only.isEmpty() ? only : m_simulations.heading ? m_simulations.heading() : QStringLiteral("Simulate"));
    m_simulationsTitle->setVisible(!simulations.isEmpty());
    m_questions->setVisible(!questions.isEmpty());
    m_simulationsHost->setVisible(!simulations.isEmpty());
    fitQuestions();
    for (QWidget *host : {m_questions, m_simulationsHost}) {
        host->layout()->invalidate();
        host->updateGeometry();
    }
}

void AssayPanel::offer(QWidget *host, QList<QPushButton *> &buttons, const QList<AssayQuestion> &questions)
{
    while (buttons.size() > questions.size()) {
        if (buttons.last()->hasFocus())
            setFocus(Qt::OtherFocusReason); // Esc and Tab go on working in here
        delete buttons.takeLast();
    }
    while (buttons.size() < questions.size()) {
        auto *b = new QPushButton(host);
        b->setObjectName(QStringLiteral("assayQuestion"));
        b->setCursor(Qt::PointingHandCursor);
        connect(b, &QPushButton::clicked, this, [this, b] {
            ask({b->property("question").toString(), b->property("words").toString()});
        });
        host->layout()->addWidget(b);
        b->show();
        buttons << b;
    }
    for (int i = 0; i < questions.size(); ++i) {
        QPushButton *b = buttons.at(i);
        b->setProperty("question", questions.at(i).id);
        b->setProperty("words", questions.at(i).text);
        b->setAccessibleName(questions.at(i).text);
    }
}

void AssayPanel::ask(const AssayQuestion &question)
{
    if (m_simulations.run && question.id.startsWith(QLatin1String("simulate:"))) {
        add(m_simulations.run(question));
        return;
    }
    // The values are read at the moment of the question.
    const PageContext context = m_source({});
    add(Explainer::answer(question, context, context.page == QLatin1String("dashboard") ? context : m_source(QStringLiteral("dashboard"))));
}

void AssayPanel::add(const AssayAnswer &answer)
{
    m_answers << answer;
    if (m_answers.size() > kMostAnswers) {
        m_answers.removeFirst();
        if (QLayoutItem *oldest = m_entries->itemAt(1)) { // after the greeting
            QWidget *entry = oldest->widget();
            m_entries->removeWidget(entry);
            entry->hide();
            entry->deleteLater();
        }
    }
    m_hello->hide();
    m_clear->show();
    QWidget *entry = makeEntry(answer);
    m_entries->insertWidget(m_entries->count() - 1, entry);
    // The start of the new answer comes to the top, or as far up as there is text
    // below it. Where that is gets known only when the layout is done.
    QTimer::singleShot(30, entry, [this, entry] {
        QScrollBar *bar = m_scroll->verticalScrollBar();
        const int from = bar->value();
        Motion::run(m_scroll, "scroll", Motion::kNormal, [bar, from, entry = QPointer<QWidget>(entry)](double t) {
            if (entry)
                bar->setValue(from + int((qMin(qMax(0, entry->y() - 14), bar->maximum()) - from) * t));
        });
    });
}

QWidget *AssayPanel::makeEntry(const AssayAnswer &answer)
{
    auto *entry = new QWidget(m_scroll->widget());
    entry->setObjectName(QStringLiteral("assayEntry"));
    auto *v = new QVBoxLayout(entry);
    v->setContentsMargins(0, 0, 0, 22);
    v->setSpacing(0);

    // The question at the right, as what the user said.
    auto *asked = new QHBoxLayout;
    asked->addStretch(1);
    auto *question = new QLabel(answer.question, entry);
    question->setObjectName(QStringLiteral("assayAsked"));
    question->setTextFormat(Qt::PlainText);
    question->setWordWrap(question->sizeHint().width() > 260);
    asked->addWidget(question, question->wordWrap() ? 4 : 0);
    if (answer.question.isEmpty()) { // she speaks up by herself
        question->hide();
        delete asked;
    } else {
        v->addLayout(asked);
        v->addSpacing(13);
    }

    v->addWidget(textLabel(richText(answer.text), "assayText", entry, Qt::RichText));
    v->addSpacing(9);
    if (answer.action) {
        auto *act = new QPushButton(answer.actionText, entry);
        act->setProperty("variant", QStringLiteral("secondary"));
        act->setCursor(Qt::PointingHandCursor);
        connect(act, &QPushButton::clicked, entry, [act, action = answer.action] {
            act->setEnabled(false);
            act->setText(action() ? QStringLiteral("Shown on the drawing") : QStringLiteral("The drawing has changed"));
        });
        v->addWidget(act, 0, Qt::AlignLeft);
        v->addSpacing(9);
    }
    v->addWidget(textLabel(answer.basis, "assayNote", entry));
    v->addSpacing(2);

    auto *row = new QHBoxLayout;
    row->setSpacing(14);
    v->addLayout(row);
    if (!answer.technical.isEmpty()) {
        auto *more = linkButton(QStringLiteral("Technical details"), entry);
        more->setCheckable(true);
        auto *details = textLabel(answer.technical, "assayDetails", entry);
        details->hide();
        connect(more, &QPushButton::toggled, details, [more, details](bool on) {
            more->setText(on ? QStringLiteral("Hide details") : QStringLiteral("Technical details"));
            details->setVisible(on);
        });
        row->addWidget(more);
        v->addSpacing(6);
        v->addWidget(details);
    }
    auto *copy = linkButton(QStringLiteral("Copy"), entry);
    copy->setAccessibleName(QStringLiteral("Copy this answer"));
    connect(copy, &QPushButton::clicked, entry, [copy, answer] {
        QGuiApplication::clipboard()->setText(plainText(answer));
        copy->setText(QStringLiteral("Copied"));
        QTimer::singleShot(1500, copy, [copy] { copy->setText(QStringLiteral("Copy")); });
    });
    row->addWidget(copy);
    row->addStretch(1);
    return entry;
}

QString AssayPanel::plainText(const AssayAnswer &a)
{
    QString text = QStringLiteral("%1\n(%2)\n\n%3\n").arg(a.question, a.basis, a.text);
    if (!a.technical.isEmpty())
        text += QStringLiteral("\nTechnical details\n%1\n").arg(a.technical);
    return text;
}

QString AssayPanel::richText(const QString &answer)
{
    // Addresses and values with a unit: what the eye looks for.
    static const QRegularExpression value(QStringLiteral("(?<![\\w.:])(\\d{1,3}(?:\\.\\d{1,3}){3}(?:/\\d{1,2})?|\\d+(?:\\.\\d+)? (?:ms|Mbps|KB|MB|GB|MiB|GiB)\\b|\\d+(?:\\.\\d+)?%)"));
    QString html;
    const QStringList paragraphs = answer.split(QStringLiteral("\n\n"));
    for (int i = 0; i < paragraphs.size(); ++i) {
        const int below = i + 1 < paragraphs.size() ? 10 : 0;
        QString text;
        const auto flush = [&](int margin) {
            if (!text.isEmpty())
                html += QStringLiteral("<p style=\"margin:0 0 %1px 0; line-height:120%\">%2</p>").arg(margin).arg(text);
            text.clear();
        };
        const QStringList lines = paragraphs.at(i).split(QLatin1Char('\n'));
        for (int n = 0; n < lines.size(); ++n) {
            const bool point = lines.at(n).startsWith(QStringLiteral("• "));
            // Escaped first: nothing from the network is ever taken as markup.
            QString line = (point ? lines.at(n).mid(2) : lines.at(n)).toHtmlEscaped();
            line.replace(value, QStringLiteral("<b>\\1</b>"));
            if (point) {
                flush(4);
                const bool last = n + 1 == lines.size();
                html += QStringLiteral("<table cellspacing=\"0\" cellpadding=\"0\" style=\"margin:0 0 %1px 0\"><tr><td width=\"14\">•</td><td style=\"line-height:118%\">%2</td></tr></table>").arg(last ? below : 3).arg(line);
            } else {
                text += (text.isEmpty() ? QString() : QStringLiteral("<br>")) + line;
            }
        }
        flush(below);
    }
    return html;
}

void AssayPanel::clear()
{
    setFocus(Qt::OtherFocusReason); // not on to the next button, which closes the window
    m_answers.clear();
    for (QWidget *entry : m_scroll->widget()->findChildren<QWidget *>(QStringLiteral("assayEntry"), Qt::FindDirectChildrenOnly)) {
        m_entries->removeWidget(entry);
        entry->hide();
        entry->deleteLater();
    }
    m_hello->show();
    m_clear->hide();
}
