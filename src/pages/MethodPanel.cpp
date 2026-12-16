#include "pages/MethodPanel.h"

#include "models/MeasurementRecordModel.h"
#include "ui/Motion.h"
#include "ui/Theme.h"
#include "widgets/StatusStamp.h"

#include <QClipboard>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace {

QLabel *makeLabel(const char *objectName, QWidget *parent, const QString &text = {})
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QLatin1String(objectName));
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

QPushButton *iconButton(const QString &icon, const QString &tip, QWidget *parent)
{
    auto *b = new QPushButton(parent);
    b->setObjectName(QStringLiteral("iconButton"));
    b->setIcon(Theme::icon(icon, &Theme::Palette::muted));
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    return b;
}

} // namespace

MethodPanel::MethodPanel(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("methodPanel"));
    setAttribute(Qt::WA_StyledBackground);
    setAccessibleName(QStringLiteral("Details of the selected measurement"));

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(1, 1, 0, 0); // room for the separator
    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setStyleSheet(
        QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    outer->addWidget(m_scroll);
    auto *body = new QWidget;
    m_scroll->setWidget(body);
    m_body = new QGridLayout(body);
    m_body->setContentsMargins(22, 18, 16, 20);
    m_body->setHorizontalSpacing(32);
    m_body->setVerticalSpacing(18);

    // What was measured.
    m_measured = new QWidget(body);
    auto *measured = new QVBoxLayout(m_measured);
    measured->setContentsMargins(0, 0, 0, 0);
    measured->setSpacing(6);
    auto *titleRow = new QHBoxLayout;
    m_title = makeLabel("methodTitle", m_measured);
    auto *close = iconButton(QStringLiteral("close"), QStringLiteral("Close the details"), m_measured);
    connect(close, &QPushButton::clicked, this, &MethodPanel::closeRequested);
    titleRow->addWidget(m_title, 1);
    titleRow->addWidget(close, 0, Qt::AlignTop);
    measured->addLayout(titleRow);
    auto *statusRow = new QHBoxLayout;
    statusRow->setSpacing(10);
    m_status = new StatusStamp(MeasurementState::NotTested, m_measured);
    m_collected = makeLabel("methodKey", m_measured);
    statusRow->addWidget(m_status);
    statusRow->addWidget(m_collected, 1);
    measured->addLayout(statusRow);
    measured->addSpacing(2);
    m_value = makeLabel("measuredValue", m_measured);
    measured->addWidget(m_value);
    m_error = makeLabel("errorText", m_measured);
    m_error->setAccessibleDescription(QStringLiteral("Reason"));
    measured->addWidget(m_error);

    // How it is measured.
    m_how = new QWidget(body);
    auto *how = new QVBoxLayout(m_how);
    how->setContentsMargins(0, 0, 0, 0);
    how->setSpacing(8);
    auto *commandRow = new QHBoxLayout;
    commandRow->addWidget(makeLabel("sectionTitle", m_how, QStringLiteral("How it is measured")), 1);
    m_copy = iconButton(QStringLiteral("copy"), QStringLiteral("Copy the command"), m_how);
    commandRow->addWidget(m_copy);
    how->addLayout(commandRow);
    m_command = makeLabel("methodCommand", m_how);
    m_command->setAccessibleDescription(QStringLiteral("Command"));
    how->addWidget(m_command);
    m_text = makeLabel("methodText", m_how);
    how->addWidget(m_text);
    how->addSpacing(4);
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(1, 1);
    const QStringList keys{QStringLiteral("Tool"), QStringLiteral("Reads"), QStringLiteral("Unit"), QStringLiteral("Needs sudo")};
    const QList<QLabel **> values{&m_tool, &m_reads, &m_unitLabel, &m_sudo};
    for (int i = 0; i < keys.size(); ++i) {
        auto *key = makeLabel("methodKey", m_how, keys.at(i));
        key->setWordWrap(false);
        *values[i] = makeLabel("methodValue", m_how);
        grid->addWidget(key, i, 0, Qt::AlignTop);
        grid->addWidget(*values[i], i, 1, Qt::AlignTop);
    }
    how->addLayout(grid);

    connect(m_copy, &QPushButton::clicked, this, [this] {
        QGuiApplication::clipboard()->setText(m_command->text());
        Motion::confirm(m_copy);
        m_copy->setToolTip(QStringLiteral("Copied"));
        QTimer::singleShot(1500, m_copy, [this] { m_copy->setToolTip(QStringLiteral("Copy the command")); });
    });

    setCompact(false);
    showMeasurement({});
}

void MethodPanel::setCompact(bool compact)
{
    m_compact = compact;
    m_body->removeWidget(m_measured);
    m_body->removeWidget(m_how);
    m_body->setRowStretch(1, 0);
    m_body->setRowStretch(2, 0);
    m_body->addWidget(m_measured, 0, 0, Qt::AlignTop);
    m_body->addWidget(m_how, compact ? 0 : 1, compact ? 1 : 0, Qt::AlignTop);
    m_body->setColumnStretch(0, compact ? 2 : 1);
    m_body->setColumnStretch(1, compact ? 3 : 0);
    m_body->setRowStretch(compact ? 1 : 2, 1);
    setProperty("stacked", compact);
    style()->unpolish(this);
    style()->polish(this);
    m_scroll->verticalScrollBar()->setValue(0); // always start at the top
}

void MethodPanel::holdContentWidth(int width)
{
    m_scroll->widget()->setMinimumWidth(width);
}

void MethodPanel::showQuantity(const QuantitySpec &spec)
{
    m_title->setText(spec.quantity);
    m_command->setText(spec.command);
    m_tool->setText(spec.tool);
    m_sudo->setText(spec.needsSudo);
    m_reads->setText(spec.reads);
    m_unitLabel->setText(spec.unit);
    m_text->setText(spec.explanation);
    // "CIDR", "IPv4" and "count" describe the value; only real units follow it.
    static const QStringList units{QStringLiteral("ms"), QStringLiteral("%"), QStringLiteral("Mbps")};
    m_unit = units.contains(spec.unit) ? spec.unit : QString();
}

void MethodPanel::showMeasurement(const Measurement &m)
{
    const bool hasValue = m.state == MeasurementState::Ok || m.state == MeasurementState::Stale;
    m_status->setState(m.state);
    QString value = hasValue ? MeasurementText::valueText(m) : QString();
    if (hasValue && !m_unit.isEmpty())
        value += QLatin1Char(' ') + m_unit;
    m_value->setText(value);
    m_value->setVisible(hasValue);
    m_collected->setText(m.collectedAt.isValid()
                             ? m.collectedAt.toLocalTime().toString(QStringLiteral("d MMM yyyy, HH:mm:ss"))
                             : QString());

    // The reason, whole: a failure in red, "cannot be measured here" in neutral.
    QString reason = m.error;
    if (!reason.isEmpty())
        reason = reason.left(1).toUpper() + reason.mid(1);
    m_error->setText(reason);
    m_error->setVisible(!reason.isEmpty());
    const QString look = m.state == MeasurementState::Failed ? QStringLiteral("errorText") : QStringLiteral("stateDetail");
    if (m_error->objectName() != look) {
        m_error->setObjectName(look);
        style()->unpolish(m_error);
        style()->polish(m_error);
    }
}

QString MethodPanel::shownTitle() const { return m_title->text(); }
QString MethodPanel::shownCommand() const { return m_command->text(); }
QString MethodPanel::shownError() const { return m_error->isHidden() ? QString() : m_error->text(); }
