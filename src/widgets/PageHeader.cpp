#include "widgets/PageHeader.h"

#include "ui/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

PageHeader::PageHeader(const QString &title, const QString &description, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("pageHeader"));
    setAttribute(Qt::WA_StyledBackground); // lets the QSS border-bottom paint

    m_outer = new QBoxLayout(QBoxLayout::LeftToRight, this);
    m_outer->setSizeConstraint(QLayout::SetNoConstraint); // minimumSizeHint() decides
    QBoxLayout *outer = m_outer;
    outer->setContentsMargins(32, 22, 32, 14);
    outer->setSpacing(32);

    auto *left = new QVBoxLayout;
    left->setSpacing(3);

    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(12);
    m_title = new QLabel(title, this);
    m_title->setObjectName(QStringLiteral("pageTitle"));
    m_title->setAccessibleName(title);
    titleRow->addWidget(m_title);

    m_simulatedTag = new QLabel(QStringLiteral("Simulated"), this);
    m_simulatedTag->setObjectName(QStringLiteral("simulatedTag"));
    m_simulatedTag->setToolTip(
        QStringLiteral("Everything on this page is simulated. It is not your real network."));
    m_simulatedTag->setVisible(false);
    titleRow->addWidget(m_simulatedTag, 0, Qt::AlignVCenter);
    titleRow->addStretch();
    left->addLayout(titleRow);

    auto *desc = new QLabel(description, this);
    desc->setObjectName(QStringLiteral("pageDescription"));
    desc->setWordWrap(true);
    left->addWidget(desc);

    outer->addLayout(left, 1);

    m_metaRow = new QHBoxLayout;
    m_metaRow->setSpacing(24);
    outer->addLayout(m_metaRow, 0);
    outer->setAlignment(m_metaRow, Qt::AlignVCenter);
}

QString PageHeader::title() const
{
    return m_title->text();
}

QLabel *PageHeader::addMeta(const QString &key, const QString &value, const QString &toolTip)
{
    auto *column = new QVBoxLayout;
    column->setSpacing(1);

    auto *keyLabel = new QLabel(key, this);
    keyLabel->setObjectName(QStringLiteral("metaKey"));
    auto *valueLabel = new QLabel(value, this);
    valueLabel->setObjectName(QStringLiteral("metaValue"));
    valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    if (!toolTip.isEmpty()) {
        keyLabel->setToolTip(toolTip);
        valueLabel->setToolTip(toolTip);
    }
    column->addWidget(keyLabel);
    column->addWidget(valueLabel);
    m_metaRow->addLayout(column);
    return valueLabel;
}

QPushButton *PageHeader::addAction(const QString &text, const QString &toolTip)
{
    auto *button = new QPushButton(text, this);
    button->setToolTip(toolTip);
    m_metaRow->addWidget(button, 0, Qt::AlignVCenter);
    return button;
}

QPushButton *PageHeader::addToggle(const QString &text, const QString &iconName, const QString &toolTip)
{
    QPushButton *button = addAction(text, toolTip);
    button->setProperty("variant", QStringLiteral("secondary"));
    button->setCheckable(true);
    button->setIcon(Theme::icon(iconName, &Theme::Palette::ink2));
    button->setIconSize({16, 16});
    button->setCursor(Qt::ArrowCursor);
    return button;
}

void PageHeader::setSimulated(bool simulated)
{
    m_simulatedTag->setVisible(simulated);
}

bool PageHeader::isSimulated() const
{
    return !m_simulatedTag->isHidden();
}

bool PageHeader::isStacked() const
{
    return m_outer->direction() == QBoxLayout::TopToBottom;
}

QSize PageHeader::minimumSizeHint() const
{
    const QMargins m = m_outer->contentsMargins();
    const int content = qMax(m_title->sizeHint().width(), m_metaRow->minimumSize().width());
    return {content + m.left() + m.right(), m_outer->minimumSize().height()};
}

void PageHeader::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    constexpr int kTextWidth = 260; // room the description needs beside the strip
    const QMargins m = m_outer->contentsMargins();
    const bool stack = width() < m.left() + m.right() + 32 + kTextWidth + m_metaRow->minimumSize().width();
    if (stack == isStacked())
        return;
    m_outer->setDirection(stack ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    m_outer->setSpacing(stack ? 12 : 32);
    m_outer->setAlignment(m_metaRow, stack ? Qt::AlignLeft : Qt::AlignVCenter);
    updateGeometry();
}
