#include "widgets/StatePanel.h"

#include "widgets/Skeleton.h"
#include "ui/Theme.h"
#include "widgets/StatusStamp.h"

#include <QEasingCurve>
#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QStyle>
#include <QVBoxLayout>
#include <QVariantAnimation>

// ---------------------------------------------------------------------------
// ProgressRule

ProgressRule::ProgressRule(QWidget *parent)
    : QWidget(parent)
    , m_animation(new QVariantAnimation(this))
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(3);
    setAccessibleName(QStringLiteral("Working"));

    m_animation->setStartValue(0.0);
    m_animation->setEndValue(1.0);
    m_animation->setDuration(1400);
    m_animation->setLoopCount(-1);
    m_animation->setEasingCurve(QEasingCurve::InOutCubic);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_phase = v.toReal();
        update();
    });
}

void ProgressRule::setActive(bool active)
{
    m_active = active;
    syncAnimation();
    update();
}

void ProgressRule::syncAnimation()
{
    const bool shouldRun = m_active && isVisible();
    if (shouldRun && m_animation->state() != QAbstractAnimation::Running)
        m_animation->start();
    else if (!shouldRun && m_animation->state() == QAbstractAnimation::Running)
        m_animation->stop();
}

void ProgressRule::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    syncAnimation();
}

void ProgressRule::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    syncAnimation();
}

void ProgressRule::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const Theme::Palette &c = Theme::colors();
    p.fillRect(QRect(0, height() / 2, width(), 1), c.ruleSoft);
    if (!m_active)
        return;
    const int segment = qMax(48, width() / 4);
    const int x = int(-segment + m_phase * (width() + segment));
    p.fillRect(QRect(x, 0, segment, height()), c.accent);
}

// ---------------------------------------------------------------------------
// StatePanel

StatePanel::StatePanel(Kind kind, QWidget *parent)
    : QFrame(parent)
    , m_kind(kind)
{
    setObjectName(QStringLiteral("statePanel"));
    setMaximumWidth(820);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    m_progress = new ProgressRule(this);
    layout->addWidget(m_progress);

    m_stamp = new StatusStamp(MeasurementState::NotTested, this);
    layout->addWidget(m_stamp, 0, Qt::AlignLeft);

    m_title = new QLabel(this);
    m_title->setObjectName(QStringLiteral("stateTitle"));
    m_title->setWordWrap(true);
    layout->addWidget(m_title);

    m_body = new QLabel(this);
    m_body->setObjectName(QStringLiteral("stateBody"));
    m_body->setWordWrap(true);
    layout->addWidget(m_body);

    m_skeleton = new Skeleton(5, this);
    m_skeleton->hide();
    layout->addWidget(m_skeleton);

    m_detail = new QLabel(this);
    m_detail->setObjectName(QStringLiteral("stateDetail"));
    m_detail->setWordWrap(true);
    m_detail->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    m_detail->setTextFormat(Qt::PlainText);
    m_detail->hide();
    layout->addWidget(m_detail);

    m_commandsHeading = new QLabel(QStringLiteral("Commands this page will run"), this);
    m_commandsHeading->setObjectName(QStringLiteral("sectionTitle"));
    m_commandsHeading->hide();
    layout->addSpacing(14);
    layout->addWidget(m_commandsHeading);

    m_commands = new QWidget(this);
    m_commandGrid = new QGridLayout(m_commands);
    m_commandGrid->setContentsMargins(0, 4, 0, 0);
    m_commandGrid->setHorizontalSpacing(24);
    m_commandGrid->setVerticalSpacing(4);
    m_commandGrid->setColumnStretch(1, 1);
    m_commands->hide();
    layout->addWidget(m_commands);

    setKind(kind);
}

void StatePanel::setKind(Kind kind)
{
    m_kind = kind;

    // Content with a known shape shows that shape; anything else a moving line.
    const bool loading = kind == Kind::Loading;
    m_skeleton->setVisible(loading && m_hasShape);
    m_progress->setVisible(loading && !m_hasShape);
    m_progress->setActive(loading && !m_hasShape);

    const QString look = kind == Kind::Error ? QStringLiteral("errorText") : QStringLiteral("stateDetail");
    if (m_detail->objectName() != look) {
        m_detail->setObjectName(look);
        style()->unpolish(m_detail);
        style()->polish(m_detail);
    }

    switch (kind) {
    case Kind::Error:
        m_stamp->setState(MeasurementState::Failed);
        m_stamp->show();
        break;
    case Kind::Unavailable:
        m_stamp->setState(MeasurementState::Unavailable);
        m_stamp->show();
        break;
    case Kind::Loading:
        m_stamp->setState(MeasurementState::Pending);
        m_stamp->show();
        break;
    case Kind::Empty:
        m_stamp->setState(MeasurementState::NotTested);
        m_stamp->show();
        break;
    case Kind::Planned:
        m_stamp->hide();
        break;
    }
}

void StatePanel::setTitle(const QString &title)
{
    m_title->setText(title);
    setAccessibleName(title);
}

QString StatePanel::title() const
{
    return m_title->text();
}

void StatePanel::setBody(const QString &body)
{
    m_body->setText(body);
    m_body->setVisible(!body.isEmpty());
}

void StatePanel::setDetail(const QString &detail)
{
    m_detail->setText(detail);
    m_detail->setVisible(!detail.isEmpty());
}

QString StatePanel::detail() const
{
    return m_detail->text();
}

void StatePanel::setCommandsHeading(const QString &heading)
{
    m_commandsHeading->setText(heading);
}

void StatePanel::addCommand(const QString &command, const QString &purpose)
{
    // Command on its own line (never squeezed into a narrow column), its
    // purpose underneath, then a hairline.
    const int row = m_commandCount * 3;

    auto *cmd = new QLabel(command, m_commands);
    cmd->setObjectName(QStringLiteral("commandText"));
    cmd->setTextFormat(Qt::PlainText);
    cmd->setTextInteractionFlags(Qt::TextSelectableByMouse);
    cmd->setWordWrap(true);

    auto *why = new QLabel(purpose, m_commands);
    why->setObjectName(QStringLiteral("commandPurpose"));
    why->setWordWrap(true);

    m_commandGrid->addWidget(cmd, row, 0, 1, 2);
    m_commandGrid->addWidget(why, row + 1, 0, 1, 2);

    auto *rule = new QFrame(m_commands);
    rule->setObjectName(QStringLiteral("commandRule"));
    rule->setFixedHeight(1);
    m_commandGrid->addWidget(rule, row + 2, 0, 1, 2);
    m_commandGrid->setRowMinimumHeight(row + 2, 9);

    ++m_commandCount;
    m_commandsHeading->show();
    m_commands->show();
}

void StatePanel::clearCommands()
{
    while (QLayoutItem *item = m_commandGrid->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    m_commandCount = 0;
    m_commandsHeading->hide();
    m_commands->hide();
}
