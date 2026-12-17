#include "topology/ExecutionPanel.h"

#include "ui/Theme.h"

#include <QClipboard>
#include <QEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTime>
#include <QVBoxLayout>

#include <utility>

namespace Topo {

namespace {

constexpr int kRow = 34;
constexpr int kCorner = 84;    // the round Assay button floats over the lower right corner
constexpr int kBelowLast = 60; // so the last entry can be scrolled clear of it
constexpr int kNarrow = 640;   // below this From and To stand in the details
constexpr int kLeft = 12, kGap = 12, kPad = 5;
enum Role { DeviceRole = Qt::UserRole + 1, EventRole, FromRole, ToRole, DetailRole, ToneRole };
enum Tone { Plain, Good, Warn, Bad, Quiet };

QColor toneColor(int tone)
{
    const Theme::Palette &c = Theme::editorPalette();
    return tone == Good ? c.ok : tone == Warn ? c.stale : tone == Bad ? c.failed : tone == Quiet ? c.muted : c.ink2;
}

using Column = std::pair<int, int>; // left edge and width

// Where the columns of the step list are at this width.
struct Columns
{
    explicit Columns(int width)
        : narrow(width < kNarrow)
    {
        const int names = narrow ? 0 : qBound(86, width / 9, 150);
        number = {kLeft, 24};
        event = {kLeft + 30, 98};
        from = {event.first + event.second + (narrow ? 0 : kGap), names};
        to = {from.first + names + (narrow ? 0 : kGap), narrow ? 0 : names + 20};
        const int x = to.first + to.second + kGap;
        detail = {x, qMax(80, width - x - kLeft)};
    }
    bool narrow;
    Column number, event, from, to, detail;
};

int textHeight(const QFont &font, const QString &text, int width)
{
    return QFontMetrics(font).boundingRect(QRect(0, 0, width, 10000), Qt::TextWordWrap, text).height();
}

// The rows can be scrolled a little further than usual.
class List : public QListWidget
{
public:
    using QListWidget::QListWidget;

protected:
    void updateGeometries() override
    {
        QListWidget::updateGeometries();
        const int needed = contentsSize().height() + kBelowLast - viewport()->height();
        if (count() && needed > verticalScrollBar()->maximum())
            verticalScrollBar()->setRange(0, needed);
    }
    void resizeEvent(QResizeEvent *event) override
    {
        QListWidget::resizeEvent(event);
        if (event->oldSize().width() != event->size().width())
            scheduleDelayedItemsLayout(); // other line breaks, other heights
    }
};

// The text ends before the round button; the scroll bar stays at the edge.
class OutputText : public QPlainTextEdit
{
public:
    explicit OutputText(QWidget *parent)
        : QPlainTextEdit(parent)
    {
        setViewportMargins(0, 0, kCorner - 12, 0);
    }
};

class RowDelegate : public QStyledItemDelegate
{
public:
    explicit RowDelegate(QListWidget *list)
        : QStyledItemDelegate(list)
        , m_list(list)
    {
    }

protected:
    QListWidget *m_list;

    static void ground(QPainter *p, const QStyleOptionViewItem &option)
    {
        const Theme::Palette &c = Theme::editorPalette();
        if (option.state & QStyle::State_Selected)
            p->fillRect(option.rect, c.selection);
        else if (option.state & QStyle::State_MouseOver)
            p->fillRect(option.rect, c.hover);
    }
    static void line(QPainter *p, const QRect &row, const Column &column, const QString &text, const QColor &colour)
    {
        p->setPen(colour);
        const QFontMetrics fm = p->fontMetrics();
        p->drawText(QRect(row.left() + column.first, row.top() + kPad, column.second, fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                    fm.elidedText(text, Qt::ElideRight, column.second));
    }
};

class StepDelegate : public RowDelegate
{
public:
    using RowDelegate::RowDelegate;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const override
    {
        const int width = m_list->viewport()->width();
        const Columns col(width);
        const QFont font = Theme::uiFont(13);
        return {width, qMax(QFontMetrics(font).height(), textHeight(font, detail(index, col), col.detail.second)) + 2 * kPad};
    }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const Theme::Palette &c = Theme::editorPalette();
        const Columns col(m_list->viewport()->width());
        const int tone = index.data(ToneRole).toInt();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        ground(p, option);
        p->setFont(Theme::uiFont(13));
        line(p, option.rect, col.number, QString::number(index.row() + 1), c.muted);
        p->setFont(Theme::uiFont(13, tone == Plain ? QFont::Normal : QFont::DemiBold));
        line(p, option.rect, {col.event.first + 13, col.event.second - 13}, index.data(EventRole).toString(), toneColor(tone));
        const QPointF dot(option.rect.left() + col.event.first + 4, option.rect.top() + kPad + p->fontMetrics().height() / 2.0);
        p->setPen(tone == Plain ? QPen(c.muted, 1.2) : QPen(Qt::NoPen));
        p->setBrush(tone == Plain ? QBrush(Qt::NoBrush) : QBrush(toneColor(tone)));
        p->drawEllipse(dot, 3, 3);
        p->setFont(Theme::uiFont(13));
        if (!col.narrow) {
            line(p, option.rect, col.from, index.data(FromRole).toString(), c.ink2);
            line(p, option.rect, col.to, index.data(ToRole).toString(), c.ink2);
        }
        p->setPen(tone == Bad ? c.failed : c.ink);
        p->drawText(QRect(option.rect.left() + col.detail.first, option.rect.top() + kPad, col.detail.second, option.rect.height()),
                    Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, detail(index, col));
        p->restore();
    }

private:
    static QString detail(const QModelIndex &index, const Columns &col)
    {
        const QString text = index.data(DetailRole).toString();
        const QString from = index.data(FromRole).toString(), to = index.data(ToRole).toString();
        // A step at one device names it in its text already.
        return col.narrow && !from.isEmpty() && !to.isEmpty() ? QStringLiteral("%1 → %2: %3").arg(from, to, text) : text;
    }
};

class ProblemDelegate : public RowDelegate
{
public:
    using RowDelegate::RowDelegate;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const override
    {
        const int width = m_list->viewport()->width();
        return {width, textHeight(Theme::uiFont(13), index.data(DetailRole).toString(), textColumn(index, width).second) + 2 * kPad};
    }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const Theme::Palette &c = Theme::editorPalette();
        const int width = m_list->viewport()->width();
        const bool entry = !index.data(EventRole).toString().isEmpty();
        p->save();
        if (entry) {
            ground(p, option);
            p->setFont(Theme::uiFont(13, QFont::DemiBold));
            line(p, option.rect, {kLeft, kKind}, index.data(EventRole).toString(), toneColor(index.data(ToneRole).toInt()));
            line(p, option.rect, {kLeft + kKind + kGap, names(width)}, index.data(FromRole).toString(), c.ink);
        }
        const Column col = textColumn(index, width);
        p->setFont(Theme::uiFont(13));
        p->setPen(entry ? c.ink2 : c.muted);
        p->drawText(QRect(option.rect.left() + col.first, option.rect.top() + kPad, col.second, option.rect.height()),
                    Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, index.data(DetailRole).toString());
        p->restore();
    }

private:
    static constexpr int kKind = 48;
    static int names(int width) { return width < kNarrow ? 72 : 110; }
    static Column textColumn(const QModelIndex &index, int width)
    {
        const int x = index.data(EventRole).toString().isEmpty() ? kLeft : kLeft + kKind + kGap + names(width) + kGap;
        return {x, qMax(80, width - x - kLeft)};
    }
};

// The names of the step columns.
class ColumnNames : public QWidget
{
public:
    ColumnNames(const QListWidget *list, QWidget *parent)
        : QWidget(parent)
        , m_list(list)
    {
        setFixedHeight(20);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Columns col(m_list->viewport()->width());
        QPainter p(this);
        p.setFont(Theme::uiFont(11, QFont::DemiBold));
        p.setPen(Theme::editorPalette().muted);
        const auto name = [&](const Column &c, const QString &text) {
            p.drawText(QRect(c.first, 0, c.second, height()), Qt::AlignLeft | Qt::AlignVCenter, text);
        };
        name(col.number, QStringLiteral("#"));
        name(col.event, QStringLiteral("Event"));
        if (!col.narrow) {
            name(col.from, QStringLiteral("From"));
            name(col.to, QStringLiteral("To"));
        }
        name(col.detail, QStringLiteral("Details"));
    }

private:
    const QListWidget *m_list;
};

QPushButton *action(const QString &text, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setObjectName(QStringLiteral("panelAction"));
    return b;
}

} // namespace

ExecutionPanel::ExecutionPanel(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("executionPanel"));
    setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 1, 0, 0); // the line at the top
    layout->setSpacing(0);

    // The row that is always there.
    m_row = new QWidget(this);
    m_row->setObjectName(QStringLiteral("executionRow"));
    m_row->setFixedHeight(kRow);
    auto *row = new QHBoxLayout(m_row);
    row->setContentsMargins(6, 0, kLeft, 0);
    row->setSpacing(4);
    m_collapse = action({}, m_row);
    m_collapse->setProperty("iconOnly", true);
    m_collapse->setFixedSize(26, 26);
    m_collapse->setIconSize({16, 16});
    m_tabs = new QTabBar(m_row);
    m_tabs->setExpanding(false);
    m_tabs->setDrawBase(false);
    m_tabs->setUsesScrollButtons(false);
    m_tabs->setElideMode(Qt::ElideNone);
    m_tabs->addTab(QStringLiteral("Packet steps"));
    m_tabs->addTab(QStringLiteral("Problems"));
    m_tabs->addTab(QStringLiteral("Output"));
    m_copy = action(QStringLiteral("Copy"), m_row);
    m_copy->setToolTip(QStringLiteral("Copy the whole output"));
    m_clear = action(QStringLiteral("Clear"), m_row);
    m_clear->setToolTip(QStringLiteral("Empty the output"));
    m_message = new QLabel(m_row);
    m_message->setObjectName(QStringLiteral("executionMessage"));
    m_message->setTextFormat(Qt::RichText);
    m_message->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_message->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_message->installEventFilter(this);
    row->addWidget(m_collapse);
    row->addSpacing(6);
    row->addWidget(m_tabs, 0, Qt::AlignBottom);
    row->addWidget(m_copy);
    row->addWidget(m_clear);
    row->addWidget(m_message, 1);
    layout->addWidget(m_row);

    // Steps.
    m_stack = new QStackedWidget(this);
    auto *stepPage = new QWidget(m_stack);
    auto *steps = new QVBoxLayout(stepPage);
    steps->setContentsMargins(0, 0, 0, 0);
    steps->setSpacing(0);
    m_summary = new QLabel(stepPage);
    m_summary->setObjectName(QStringLiteral("executionSummary"));
    m_summary->setTextFormat(Qt::RichText);
    m_summary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_steps = new List(stepPage);
    m_columns = new ColumnNames(m_steps, stepPage);
    m_emptySteps = new QLabel(QStringLiteral("No simulation yet. Choose From and To above and press Run simulation."), stepPage);
    m_emptySteps->setObjectName(QStringLiteral("executionEmpty"));
    m_emptySteps->setWordWrap(true);
    m_emptySteps->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    steps->addWidget(m_summary);
    steps->addWidget(m_columns);
    steps->addWidget(m_steps, 1);
    steps->addWidget(m_emptySteps, 1);

    // Problems and output.
    m_problems = new List(m_stack);
    for (QListWidget *list : {m_steps, m_problems}) {
        list->setObjectName(QStringLiteral("simList"));
        list->setFrameShape(QFrame::NoFrame);
        list->setMouseTracking(true);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    }
    m_steps->setItemDelegate(new StepDelegate(m_steps));
    m_problems->setItemDelegate(new ProblemDelegate(m_problems));
    m_steps->setAccessibleName(QStringLiteral("Steps of the simulated packet"));
    m_problems->setAccessibleName(QStringLiteral("Problems found in the simulated network"));
    m_output = new OutputText(m_stack);
    m_output->setObjectName(QStringLiteral("executionOutput"));
    m_output->setAccessibleName(QStringLiteral("Output of the simulation"));
    m_output->setReadOnly(true);
    m_output->setFrameShape(QFrame::NoFrame);
    m_output->setFont(Theme::monoFont(12));
    m_output->setMaximumBlockCount(500);
    m_output->setPlaceholderText(QStringLiteral("Simulations and changes are listed here."));
    for (QWidget *page : std::initializer_list<QWidget *>{stepPage, m_problems, m_output})
        m_stack->addWidget(page);
    // The panel may become low; its contents then scroll.
    for (QWidget *w : std::initializer_list<QWidget *>{m_steps, m_problems, m_output, m_emptySteps})
        w->setMinimumHeight(24);
    m_stack->setMinimumHeight(50);
    for (QLabel *l : {m_summary, m_emptySteps})
        l->setIndent(0); // the padding of the stylesheet is enough
    layout->addWidget(m_stack, 1);

    connect(m_tabs, &QTabBar::currentChanged, this, [this](int tab) {
        m_stack->setCurrentIndex(tab);
        arrange();
    });
    connect(m_tabs, &QTabBar::tabBarClicked, this, [this](int tab) {
        if (tab >= 0)
            setCollapsed(false);
    });
    connect(m_collapse, &QPushButton::clicked, this, [this] { setCollapsed(!m_collapsed); });
    connect(m_clear, &QPushButton::clicked, this, [this] {
        m_output->clear();
        m_lastLogged.clear();
        arrange();
    });
    connect(m_copy, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(m_output->toPlainText()); });
    connect(m_steps, &QListWidget::currentRowChanged, this, [this](int index) {
        if (index >= 0)
            emit stepChosen(index);
    });
    const auto choose = [this](const QListWidgetItem *item) {
        if (const int device = item ? item->data(DeviceRole).toInt() : 0)
            emit problemChosen(device);
    };
    connect(m_problems, &QListWidget::itemClicked, this, choose);
    connect(m_problems, &QListWidget::itemActivated, this, choose);
    arrange();
}

void ExecutionPanel::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    // When the panel is low, the round button would lie on this row.
    m_row->layout()->setContentsMargins(6, 0, height() < kRow + 70 ? kCorner : kLeft, 0);
}

bool ExecutionPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_message && event->type() == QEvent::Resize)
        elideMessage();
    return QWidget::eventFilter(watched, event);
}

void ExecutionPanel::arrange()
{
    const bool some = m_steps->count() > 0;
    m_summary->setVisible(some);
    m_columns->setVisible(some);
    m_steps->setVisible(some);
    m_emptySteps->setVisible(!some);
    const bool output = currentTab() == Output && !m_collapsed;
    const bool text = !m_output->document()->isEmpty();
    m_copy->setVisible(output);
    m_clear->setVisible(output);
    m_copy->setEnabled(text);
    m_clear->setEnabled(text);
    m_stack->setVisible(!m_collapsed);
    const QString words = m_collapsed ? QStringLiteral("Open this panel") : QStringLiteral("Collapse this panel");
    m_collapse->setIcon(Theme::editorIcon(m_collapsed ? QStringLiteral("topo-collapse-up") : QStringLiteral("topo-collapse-down"), &Theme::Palette::ink2));
    m_collapse->setToolTip(words);
    m_collapse->setAccessibleName(words);
}

// ---- Result -------------------------------------------------------------------------------

void ExecutionPanel::setResult(const Network &network, const PingResult &result, const QString &fromName, const QString &target)
{
    const auto name = [&network](int id) {
        const Device *d = network.device(id);
        return d ? d->name : QString();
    };
    // An address is shown with the device that has it.
    QString goal = target;
    if (const auto ip = parseIp(target)) {
        for (const Device &d : network.devices()) {
            for (const Interface &i : d.ports) {
                if (i.ip == ip)
                    goal = QStringLiteral("%1 (%2)").arg(d.name, target);
            }
        }
    }

    m_lastLogged.clear(); // the same ping twice is two entries
    log(QStringLiteral("ping %1 -> %2 (simulated)").arg(fromName, target));
    QString failedAt;
    {
        const QSignalBlocker block(m_steps);
        m_steps->clear();
        for (int i = 0; i < result.steps.size(); ++i) {
            const Step &s = result.steps.at(i);
            QString event, from = name(s.device), to;
            int tone = Plain;
            switch (s.kind) {
            case Step::Kind::Decision:
                event = QStringLiteral("Decision");
                break;
            case Step::Kind::Broadcast:
                event = QStringLiteral("Broadcast");
                to = QStringLiteral("all in the network");
                break;
            case Step::Kind::Frame:
                event = s.returning ? QStringLiteral("Frame, reply") : QStringLiteral("Frame");
                if (!s.hops.isEmpty()) {
                    from = name(s.hops.first().from);
                    to = name(s.hops.last().to);
                }
                break;
            case Step::Kind::Delivered:
                event = QStringLiteral("Delivered");
                to = std::exchange(from, QString());
                tone = Good;
                break;
            case Step::Kind::Failure:
                event = QStringLiteral("Failed");
                tone = Bad;
                failedAt = from;
                break;
            }
            auto *item = new QListWidgetItem(QStringLiteral("%1.  %2").arg(i + 1).arg(s.text), m_steps);
            item->setData(DeviceRole, s.device);
            item->setData(EventRole, event);
            item->setData(FromRole, from);
            item->setData(ToRole, to);
            item->setData(DetailRole, s.text);
            item->setData(ToneRole, tone);
            m_output->appendPlainText(QStringLiteral("          %1. %2%3").arg(i + 1, 2).arg(tone == Bad ? QStringLiteral("FAILED  ") : QString(), s.text));
        }
    }
    m_resultText = result.summary;
    m_output->appendPlainText(QStringLiteral("          %1").arg(result.summary));
    m_lastLogged = result.summary;

    const QString how = result.ok ? QStringLiteral("Delivered") : failedAt.isEmpty() ? QStringLiteral("Failed") : QStringLiteral("Failed at %1").arg(failedAt);
    const QString space = QStringLiteral("&nbsp;&nbsp;&nbsp;&nbsp;");
    m_writeSummary = [this, fromName, goal, how, space, ok = result.ok, steps = result.steps.size()] { // again when the appearance changes
        const Theme::Palette &c = Theme::editorPalette();
        m_summary->setText(QStringLiteral("<span style='color:%1; font-weight:600'>%2 → %3</span>").arg(c.ink.name(), fromName.toHtmlEscaped(), goal.toHtmlEscaped()) + space
                       + QStringLiteral("<span style='color:%1; font-weight:600'>%2</span>").arg((ok ? c.ok : c.failed).name(), how.toHtmlEscaped()) + space
                       + (steps == 1 ? QStringLiteral("1 step") : QStringLiteral("%1 steps").arg(steps)) + space
                       + QStringLiteral("<span style='color:%1'>no times: this is a simulation</span>").arg(c.muted.name()));
    };
    m_writeSummary();
    if (result.steps.isEmpty()) // refused before anything was sent
        m_emptySteps->setText(result.summary);
    m_steps->scrollToTop();
    showTab(Steps);
    arrange();
}

void ExecutionPanel::clearResult(bool otherNetwork)
{
    if (m_resultText.isEmpty() && !otherNetwork)
        return;
    m_resultText.clear();
    {
        const QSignalBlocker block(m_steps);
        m_steps->clear();
    }
    m_emptySteps->setText(otherNetwork ? QStringLiteral("No simulation yet. Choose From and To above and press Run simulation.")
                                       : QStringLiteral("The network has changed. Run the simulation again."));
    arrange();
}

void ExecutionPanel::setCurrentStep(int index)
{
    const QSignalBlocker block(m_steps);
    m_steps->setCurrentRow(index);
    if (QListWidgetItem *item = m_steps->item(index))
        m_steps->scrollToItem(item);
}

void ExecutionPanel::setProblems(const Network &network, const QList<Problem> &problems, bool hidden)
{
    m_problems->clear();
    const auto plain = [this](const QString &text) {
        auto *item = new QListWidgetItem(text, m_problems);
        item->setData(DetailRole, text);
        item->setFlags(Qt::ItemIsEnabled);
    };
    m_tabs->setTabText(Problems, problems.isEmpty() || hidden ? QStringLiteral("Problems") : QStringLiteral("Problems (%1)").arg(problems.size()));
    if (hidden) {
        plain(QStringLiteral("Hidden during the challenge. Look at the settings and send pings."));
        return;
    }
    for (const Problem &p : problems) {
        const bool error = p.severity == Problem::Severity::Error, warning = p.severity == Problem::Severity::Warning;
        const QString kind = error ? QStringLiteral("Error") : warning ? QStringLiteral("Check") : QStringLiteral("Note");
        auto *item = new QListWidgetItem(QStringLiteral("%1   %2").arg(kind, p.text), m_problems);
        const Device *d = network.device(p.device);
        // The name has its own column, so it is not repeated before the text.
        QString text = p.text;
        if (d && text.startsWith(d->name + QStringLiteral(": ")) && text.size() > d->name.size() + 2) {
            text = text.mid(d->name.size() + 2);
            text[0] = text.at(0).toUpper();
        }
        item->setData(DeviceRole, p.device);
        item->setData(EventRole, kind);
        item->setData(FromRole, d ? d->name : QStringLiteral("Network"));
        item->setData(DetailRole, text);
        item->setData(ToneRole, error ? Bad : warning ? Warn : Quiet);
        if (d)
            item->setToolTip(QStringLiteral("Click to select %1").arg(d->name));
    }
    if (problems.isEmpty())
        plain(network.devices().isEmpty() ? QStringLiteral("The workspace is empty.") : QStringLiteral("No problems found in the settings."));
}

// ---- Message and log ----------------------------------------------------------------------

void ExecutionPanel::setMessage(const QString &text, bool isProblem)
{
    m_text = text;
    m_problem = isProblem && !text.isEmpty();
    m_message->setToolTip(text);
    m_message->setAccessibleName(text);
    elideMessage();
    if (text != QStringLiteral("Simulated: ") + m_lastLogged) // the result itself is logged already
        log(text);
}

void ExecutionPanel::elideMessage()
{
    if (m_text.isEmpty()) {
        m_message->clear();
        return;
    }
    const Theme::Palette &c = Theme::editorPalette();
    const bool result = m_text.startsWith(QLatin1String("Simulated:"));
    const QString dot = m_problem || result ? QStringLiteral("<span style='color:%1'>●</span>&nbsp; ").arg((m_problem ? c.failed : c.ok).name()) : QString();
    const QString shown = QFontMetrics(Theme::uiFont(12)).elidedText(m_text.simplified(), Qt::ElideRight, qMax(0, m_message->width() - (dot.isEmpty() ? 4 : 26)));
    m_message->setText(dot + QStringLiteral("<span style='color:%1'>%2</span>").arg((m_problem ? c.failed : c.ink2).name(), shown.toHtmlEscaped()));
}

QString ExecutionPanel::message() const { return m_text; }
bool ExecutionPanel::messageIsProblem() const { return m_problem; }

void ExecutionPanel::log(const QString &text)
{
    if (text.isEmpty() || text == m_lastLogged)
        return;
    m_lastLogged = text;
    m_output->appendPlainText(QStringLiteral("%1  %2").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")), text.simplified()));
    arrange();
}

// ---- Tabs and size ------------------------------------------------------------------------

void ExecutionPanel::recolour()
{
    if (m_writeSummary)
        m_writeSummary();
    elideMessage();
}

void ExecutionPanel::showTab(Tab tab) { m_tabs->setCurrentIndex(tab); }
ExecutionPanel::Tab ExecutionPanel::currentTab() const { return Tab(m_tabs->currentIndex()); }
int ExecutionPanel::collapsedHeight() const { return kRow + 1; }

void ExecutionPanel::setCollapsed(bool collapsed)
{
    if (collapsed == m_collapsed)
        return;
    m_collapsed = collapsed;
    setMaximumHeight(collapsed ? collapsedHeight() : QWIDGETSIZE_MAX);
    arrange();
    emit collapseToggled(collapsed);
}

} // namespace Topo
