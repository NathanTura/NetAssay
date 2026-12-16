#include "assistant/AssayPanel.h"

#include "ui/Motion.h"
#include "ui/Theme.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

namespace {

constexpr int kSide = 20;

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

QLabel *textLabel(const QString &text, const char *name, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QString::fromLatin1(name));
    l->setTextFormat(Qt::PlainText); // values come from the network: never as markup
    l->setWordWrap(true);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}

QPushButton *linkButton(const QString &text, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setObjectName(QStringLiteral("linkButton"));
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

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
    setToolTip(QStringLiteral("Ask Assay about this page (F1)"));
    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        setToolTip(on ? QStringLiteral("Close Assay (F1)") : QStringLiteral("Ask Assay about this page (F1)"));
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
    const QPointF middle = rect().toRectF().center();
    p.translate(middle);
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

// ---- Opening and closing ----------------------------------------------------------------------

// A picture of the card that grows out of the button. The real card waits
// outside the window meanwhile, with the keyboard focus already in it.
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
    if (open)
        refreshQuestions(); // before it is shown, so that the growing picture is complete
    if (!Motion::enabled()) {
        setGeometry(m_home);
        setVisible(open);
        raise();
        return;
    }
    if (!m_zoom)
        m_zoom = new AssayZoom(parentWidget());
    if (open) {
        resize(m_home.size());
        move(parentWidget()->width(), m_home.y());
        show();
        raise();
        layout()->activate();
    }
    m_zoom->show(grab(), m_home, origin);
    if (!open)
        hide();
    m_zoom->go(open, [this, open] {
        if (open)
            setGeometry(m_home);
        m_zoom->deleteLater();
        m_zoom = nullptr;
    });
}

void AssayPanel::place(const QRect &card)
{
    m_home = card.adjusted(-kShadow, -kShadow, kShadow, kShadow);
    if (!m_zoom)
        setGeometry(m_home);
}

void AssayPanel::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF card = rect().adjusted(kShadow, kShadow, -kShadow, -kShadow);
    paintShadow(&p, card, 10, kShadow - 4, 16);
    p.setPen(QPen(c.rule, 1));
    p.setBrush(c.surface);
    p.drawRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
}

// ---- The card ---------------------------------------------------------------------------------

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

    auto *head = new QHBoxLayout;
    head->setContentsMargins(kSide, 16, 12, 12);
    head->setSpacing(4);
    auto *names = new QVBoxLayout;
    names->setSpacing(1);
    auto *title = new QLabel(QStringLiteral("Assay"), this);
    title->setObjectName(QStringLiteral("methodTitle"));
    m_about = new QLabel(this);
    m_about->setObjectName(QStringLiteral("recordFoot"));
    names->addWidget(title);
    names->addWidget(m_about);
    m_clear = linkButton(QStringLiteral("Clear"), this);
    m_clear->setToolTip(QStringLiteral("Remove all answers"));
    m_clear->hide();
    auto *close = new QPushButton(this);
    close->setObjectName(QStringLiteral("iconButton"));
    close->setIcon(Theme::icon(QStringLiteral("close"), &Theme::Palette::muted));
    close->setAccessibleName(QStringLiteral("Close Assay"));
    close->setToolTip(QStringLiteral("Close (F1)"));
    head->addLayout(names, 1);
    head->addWidget(m_clear, 0, Qt::AlignTop);
    head->addWidget(close, 0, Qt::AlignTop);
    layout->addLayout(head);

    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("assayScroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *contents = new QWidget;
    contents->setObjectName(QStringLiteral("assayContents"));
    m_entries = new QVBoxLayout(contents);
    m_entries->setContentsMargins(kSide, 4, kSide, 16);
    m_entries->setSpacing(0);
    m_hello = textLabel(QStringLiteral("Choose a question below. I explain what this page shows, using only its real values.\n\n"
                                       "If something was not measured, I say so."), "stateBody", contents);
    m_entries->addWidget(m_hello);
    m_entries->addStretch(1);
    m_scroll->setWidget(contents);
    layout->addWidget(m_scroll, 1);

    auto *rule = new QFrame(this);
    rule->setObjectName(QStringLiteral("hairline"));
    rule->setFixedHeight(1);
    layout->addWidget(rule);
    m_questions = new QVBoxLayout;
    m_questions->setContentsMargins(12, 10, 12, 4);
    m_questions->setSpacing(1);
    layout->addLayout(m_questions);
    auto *note = textLabel(QStringLiteral("Built-in explanations, no AI. Nothing leaves this PC."), "recordFoot", this);
    note->setContentsMargins(kSide, 4, kSide, 12);
    layout->addWidget(note);

    connect(close, &QPushButton::clicked, this, &AssayPanel::closeRequested);
    connect(m_clear, &QPushButton::clicked, this, &AssayPanel::clear);
    // Pages announce changes in many ways; while the panel is open it simply looks.
    m_watch = new QTimer(this);
    m_watch->setInterval(700);
    connect(m_watch, &QTimer::timeout, this, &AssayPanel::refreshQuestions);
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
    const QList<AssayQuestion> questions = Explainer::questions(context);
    const QString about = QStringLiteral("About: %1%2").arg(context.title, context.part.isEmpty() ? QString() : QStringLiteral(", %1").arg(context.part));
    if (m_about->text() != about)
        m_about->setText(about);

    QStringList key{context.page};
    for (const AssayQuestion &q : questions)
        key << q.id + QLatin1Char('\t') + q.text;
    const QString offered = key.join(QLatin1Char('\n'));
    if (offered == m_offered)
        return; // the buttons stay as they are, and so does the keyboard focus
    m_offered = offered;

    while (m_buttons.size() > questions.size())
        delete m_buttons.takeLast();
    while (m_buttons.size() < questions.size()) {
        auto *b = new QPushButton(this);
        b->setObjectName(QStringLiteral("assayQuestion"));
        b->setCursor(Qt::PointingHandCursor);
        connect(b, &QPushButton::clicked, this, [this, b] {
            ask({b->property("question").toString(), b->property("words").toString()});
        });
        m_questions->addWidget(b);
        m_buttons << b;
    }
    for (int i = 0; i < questions.size(); ++i) {
        QPushButton *b = m_buttons.at(i);
        b->setProperty("question", questions.at(i).id);
        b->setProperty("words", questions.at(i).text);
        b->setText(b->fontMetrics().elidedText(questions.at(i).text, Qt::ElideRight, kWidth - 56).replace(QLatin1Char('&'), QStringLiteral("&&")));
        b->setAccessibleName(questions.at(i).text);
    }
}

void AssayPanel::ask(const AssayQuestion &question)
{
    // The values are read at the moment of the question.
    const PageContext context = m_source({});
    const AssayAnswer answer = Explainer::answer(question, context, context.page == QLatin1String("dashboard") ? context : m_source(QStringLiteral("dashboard")));
    m_answers << answer;
    m_hello->hide();
    m_clear->show();
    QWidget *entry = makeEntry(answer);
    m_entries->insertWidget(m_entries->count() - 1, entry);
    // The start of the new answer comes to the top; its size is known only after the layout.
    QTimer::singleShot(0, entry, [this, entry] {
        m_scroll->widget()->layout()->activate();
        QScrollBar *bar = m_scroll->verticalScrollBar();
        const int from = bar->value(), to = qMin(entry->y(), bar->maximum());
        Motion::run(m_scroll, "scroll", Motion::kNormal, [bar, from, to](double t) { bar->setValue(from + int((to - from) * t)); });
    });
}

QWidget *AssayPanel::makeEntry(const AssayAnswer &answer)
{
    auto *entry = new QWidget(m_scroll->widget());
    entry->setObjectName(QStringLiteral("assayEntry"));
    auto *v = new QVBoxLayout(entry);
    v->setContentsMargins(0, 0, 0, 14);
    v->setSpacing(0);
    if (m_answers.size() > 1) {
        auto *rule = new QFrame(entry);
        rule->setObjectName(QStringLiteral("hairline"));
        rule->setFixedHeight(1);
        v->addWidget(rule);
        v->addSpacing(14);
    }
    v->addWidget(textLabel(answer.question, "sectionTitle", entry));
    v->addSpacing(2);
    v->addWidget(textLabel(answer.basis, "recordFoot", entry));
    v->addSpacing(10);
    v->addWidget(textLabel(answer.text, "assayText", entry));
    v->addSpacing(6);

    auto *row = new QHBoxLayout;
    row->setSpacing(14);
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
        v->addLayout(row);
        v->addSpacing(4);
        v->addWidget(details);
    } else {
        v->addLayout(row);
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

void AssayPanel::clear()
{
    m_answers.clear();
    for (QWidget *entry : m_scroll->widget()->findChildren<QWidget *>(QStringLiteral("assayEntry"), Qt::FindDirectChildrenOnly)) {
        m_entries->removeWidget(entry);
        entry->hide();
        entry->deleteLater();
    }
    m_hello->show();
    m_clear->hide();
}
