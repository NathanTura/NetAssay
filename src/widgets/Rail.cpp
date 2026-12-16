#include "widgets/Rail.h"

#include "core/AppInfo.h"
#include "ui/Motion.h"
#include "ui/Theme.h"
#include "widgets/StatusStamp.h"

#include <QFocusEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
constexpr int kRowHeight = 34;
constexpr int kHeaderHeight = 34;
constexpr int kCompactRowHeight = 28;
constexpr int kCompactHeaderHeight = 24;
constexpr int kInsetX = 10;  // row ground to the edge of the sidebar
constexpr int kTextX = 22;   // icons, headings and brand share this line
constexpr int kIcon = 18;
} // namespace

// ---------------------------------------------------------------------------
// NavList

void NavList::focusInEvent(QFocusEvent *event)
{
    const Qt::FocusReason r = event->reason();
    m_keyboardFocus = r == Qt::TabFocusReason || r == Qt::BacktabFocusReason
                      || r == Qt::ShortcutFocusReason;
    QListWidget::focusInEvent(event);
    viewport()->update();
}

void NavList::glideFrom(int oldRow)
{
    const QRect before = visualItemRect(item(oldRow));
    const QRect now = visualItemRect(currentItem());
    if (!isVisible() || !before.isValid() || !now.isValid())
        return;
    // Kept as a distance from the chosen row, so a new layout meanwhile does no harm.
    const double distance = before.top() - now.top() + m_offset;
    Motion::run(this, "glide", Motion::kNormal, [this, distance](double t) {
        m_offset = distance * (1 - t);
        viewport()->update();
    });
}

void NavList::paintEvent(QPaintEvent *event)
{
    if (currentItem()) {
        const Theme::Palette &c = Theme::colors();
        QPainter p(viewport());
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF ground = QRectF(visualItemRect(currentItem())).adjusted(kInsetX, 1, -kInsetX, -1).translated(0, m_offset);
        p.setPen(Qt::NoPen);
        p.setBrush(c.railSelected);
        p.drawRoundedRect(ground, 5, 5);
        p.setBrush(c.accent);
        p.drawRoundedRect(QRectF(ground.left(), ground.center().y() - 8, 3, 16), 1.5, 1.5);
    }
    QListWidget::paintEvent(event);
}

void NavList::keyPressEvent(QKeyEvent *event)
{
    m_keyboardFocus = true;
    QListWidget::keyPressEvent(event);
    viewport()->update();
}

void NavList::mousePressEvent(QMouseEvent *event)
{
    m_keyboardFocus = false;
    QListWidget::mousePressEvent(event);
    viewport()->update();
}

// ---------------------------------------------------------------------------
// NavDelegate

void NavDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                        const QModelIndex &index) const
{
    const Theme::Palette &c = Theme::colors();
    const QRect r = option.rect;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    if (index.data(NavRole::IsHeader).toBool()) {
        painter->setFont(Theme::uiFont(12));
        painter->setPen(c.railMuted);
        painter->drawText(r.adjusted(kTextX, 0, -12, m_compact ? -4 : -6), Qt::AlignLeft | Qt::AlignBottom,
                          index.data(Qt::DisplayRole).toString());
        painter->restore();
        return;
    }

    const bool selected = option.state & QStyle::State_Selected;
    const bool hovered = option.state & QStyle::State_MouseOver;
    const auto *list = qobject_cast<const NavList *>(option.widget);
    const bool focused = (option.state & QStyle::State_HasFocus) && list && list->hasKeyboardFocus();

    const QRectF ground = QRectF(r).adjusted(kInsetX, 1, -kInsetX, -1);
    if (hovered && !selected) { // the ground of the open page is drawn by NavList, which moves it
        painter->setPen(Qt::NoPen);
        painter->setBrush(c.railHover);
        painter->drawRoundedRect(ground, 5, 5);
    }

    const QString iconName = index.data(NavRole::IconName).toString();
    if (!iconName.isEmpty()) {
        const qreal ratio = painter->device()->devicePixelRatioF();
        painter->drawPixmap(QPointF(kTextX, r.center().y() - kIcon / 2 + 1),
                            Theme::iconPixmap(iconName, selected ? c.accent : c.railMuted, kIcon, ratio));
    }

    QRect textRect = r.adjusted(kTextX + kIcon + 11, 0, -kInsetX - 10, 0);
    if (index.data(NavRole::Simulated).toBool()) {
        const QFont tagFont = Theme::uiFont(11);
        const QString tag = QStringLiteral("Simulated");
        painter->setFont(tagFont);
        painter->setPen(c.railMuted);
        painter->drawText(textRect, Qt::AlignRight | Qt::AlignVCenter, tag);
        textRect.setRight(textRect.right() - QFontMetrics(tagFont).horizontalAdvance(tag) - 8);
    }

    const QFont textFont = Theme::uiFont(14, selected ? QFont::DemiBold : QFont::Normal);
    painter->setFont(textFont);
    painter->setPen(selected ? c.ink : c.railText);
    painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                      QFontMetrics(textFont).elidedText(index.data(Qt::DisplayRole).toString(),
                                                        Qt::ElideRight, textRect.width()));
    if (focused) {
        painter->setPen(QPen(c.accent, 1.5));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(ground.adjusted(0.75, 0.75, -0.75, -0.75), 5, 5);
    }
    painter->restore();
}

QSize NavDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const bool header = index.data(NavRole::IsHeader).toBool();
    const int h = m_compact ? (header ? kCompactHeaderHeight : kCompactRowHeight)
                            : (header ? kHeaderHeight : kRowHeight);
    return {option.rect.width(), h};
}

// ---------------------------------------------------------------------------
// Rail

Rail::Rail(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("Rail"));
    setMinimumWidth(200);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 16, 0, 12);
    layout->setSpacing(0);

    // Brand: mark and name on one line; the long name is in the title bar.
    auto *brand = new QHBoxLayout;
    brand->setContentsMargins(kTextX - 2, 0, 12, 4);
    brand->setSpacing(9);
    auto *mark = new QLabel(this);
    mark->setPixmap(Theme::brandMark(24, devicePixelRatioF()));
    mark->setFixedSize(24, 24);
    mark->setAccessibleName(QStringLiteral("NetAssay logo"));
    auto *name = new QLabel(AppInfo::displayName(), this);
    name->setObjectName(QStringLiteral("brandName"));
    name->setToolTip(AppInfo::descriptiveName());
    auto *search = new QPushButton(this);
    search->setObjectName(QStringLiteral("iconButton"));
    search->setIcon(Theme::icon(QStringLiteral("search"), &Theme::Palette::railMuted));
    search->setAccessibleName(QStringLiteral("Search"));
    search->setToolTip(QStringLiteral("Find a page or test a host (Ctrl+K)"));
    connect(search, &QPushButton::clicked, this, [this, search] { emit searchRequested(QRect(search->mapToGlobal(QPoint(0, 0)), search->size())); });
    auto *settings = new QPushButton(this);
    settings->setObjectName(QStringLiteral("iconButton"));
    settings->setIcon(Theme::icon(QStringLiteral("settings"), &Theme::Palette::railMuted));
    settings->setAccessibleName(QStringLiteral("Settings"));
    settings->setToolTip(QStringLiteral("Settings (Ctrl+,)"));
    connect(settings, &QPushButton::clicked, this, &Rail::settingsRequested);
    brand->addWidget(mark);
    brand->addWidget(name, 1);
    brand->addWidget(search);
    brand->addSpacing(-7);
    brand->addWidget(settings);
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this, mark] {
        mark->setPixmap(Theme::brandMark(24, devicePixelRatioF()));
        paintDot();
    });
    layout->addLayout(brand);

    // Navigation.
    m_nav = new NavList(this);
    m_nav->setObjectName(QStringLiteral("NavList"));
    m_nav->setAccessibleName(QStringLiteral("Pages"));
    m_delegate = new NavDelegate(m_nav);
    m_nav->setItemDelegate(m_delegate);
    m_nav->setFrameShape(QFrame::NoFrame);
    m_nav->setMouseTracking(true);
    m_nav->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_nav->setSelectionMode(QAbstractItemView::SingleSelection);
    m_nav->setFocusPolicy(Qt::StrongFocus);
    m_nav->viewport()->setAutoFillBackground(false);
    m_nav->setAutoFillBackground(false);
    layout->addWidget(m_nav, 1);

    connect(m_nav, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem *current, QListWidgetItem *previous) {
                if (current && previous)
                    m_nav->glideFrom(m_nav->row(previous));
                if (current && !current->data(NavRole::IsHeader).toBool())
                    emit pageRequested(current->data(NavRole::PageIndex).toInt());
            });

    // Connection to Ubuntu: symbol, words, and a button to check it again.
    auto *foot = new QHBoxLayout;
    foot->setContentsMargins(kTextX + 3, 8, 10, 0);
    foot->setSpacing(8);
    m_dot = new QLabel(this);
    m_dot->setFixedSize(14, 18);
    m_footer = new QLabel(this);
    m_footer->setObjectName(QStringLiteral("railFooter"));
    m_footer->setWordWrap(true);
    m_footer->setTextFormat(Qt::PlainText);
    m_checkButton = new QPushButton(this);
    m_checkButton->setObjectName(QStringLiteral("iconButton"));
    m_checkButton->setIcon(Theme::icon(QStringLiteral("refresh"), &Theme::Palette::railMuted));
    m_checkButton->setAccessibleName(QStringLiteral("Check the connection to Ubuntu again"));
    m_checkButton->setToolTip(QStringLiteral("Check the connection to Ubuntu again"));
    m_checkButton->hide();
    foot->addWidget(m_dot, 0, Qt::AlignTop);
    foot->addWidget(m_footer, 1);
    foot->addWidget(m_checkButton, 0, Qt::AlignTop);
    layout->addLayout(foot);
    connect(m_checkButton, &QPushButton::clicked, this, &Rail::checkRequested);
}

void Rail::addGroup(const QString &title)
{
    auto *item = new QListWidgetItem(title, m_nav);
    item->setData(NavRole::IsHeader, true);
    item->setFlags(Qt::NoItemFlags); // not selectable, skipped by arrow keys
}

int Rail::addPage(const QString &title, int pageIndex, bool simulated, const QString &iconName)
{
    auto *item = new QListWidgetItem(title, m_nav);
    item->setData(NavRole::IsHeader, false);
    item->setData(NavRole::PageIndex, pageIndex);
    item->setData(NavRole::Simulated, simulated);
    item->setData(NavRole::IconName, iconName);
    if (simulated)
        item->setData(Qt::AccessibleDescriptionRole, QStringLiteral("Simulated"));
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    return m_nav->row(item);
}

void Rail::selectPage(int pageIndex)
{
    for (int row = 0; row < m_nav->count(); ++row) {
        QListWidgetItem *item = m_nav->item(row);
        if (!item->data(NavRole::IsHeader).toBool()
            && item->data(NavRole::PageIndex).toInt() == pageIndex) {
            m_nav->setCurrentItem(item);
            return;
        }
    }
}

int Rail::currentPage() const
{
    const QListWidgetItem *item = m_nav->currentItem();
    if (!item || item->data(NavRole::IsHeader).toBool())
        return -1;
    return item->data(NavRole::PageIndex).toInt();
}

void Rail::setBackendStatus(const QString &command, const QString &status, MeasurementState state)
{
    m_footer->setText(status);
    m_footer->setAccessibleName(QStringLiteral("Backend %1. %2").arg(command, status));
    const QString tip = QStringLiteral("%1\n%2").arg(status, command);
    m_footer->setToolTip(tip);
    m_dot->setToolTip(tip);
    m_state = state;
    paintDot();
}

void Rail::paintDot()
{
    const qreal ratio = devicePixelRatioF();
    QPixmap dot(QSize(14, 18) * ratio);
    dot.setDevicePixelRatio(ratio);
    dot.fill(Qt::transparent);
    {
        QPainter p(&dot);
        Stamp::paintSymbol(&p, {7, 9}, m_state);
    }
    m_dot->setPixmap(dot);
}

void Rail::setCheckAvailable(bool visible, bool enabled)
{
    m_checkButton->setVisible(visible);
    m_checkButton->setEnabled(enabled);
}

void Rail::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    const bool compact = height() < kCompactBelowHeight;
    if (compact != m_delegate->isCompact()) {
        m_delegate->setCompact(compact);
        m_nav->doItemsLayout();
    }
}
