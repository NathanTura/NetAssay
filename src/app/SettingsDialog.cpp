#include "app/SettingsDialog.h"

#include "core/AppSettings.h"
#include "core/InputValidator.h"
#include "ui/Theme.h"

#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

SettingsDialog::SettingsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Settings"));
    setObjectName(QStringLiteral("appDialog"));
    setMinimumWidth(460);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 18);
    layout->setSpacing(14);
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(4);
    grid->setColumnStretch(1, 1);
    layout->addLayout(grid);

    int row = 0;
    const auto add = [&](const QString &name, QWidget *field, const QString &hint) {
        auto *label = new QLabel(name, this);
        label->setObjectName(QStringLiteral("formLabel"));
        label->setBuddy(field);
        field->setAccessibleName(name);
        auto *note = new QLabel(hint, this);
        note->setObjectName(QStringLiteral("sectionNote"));
        note->setWordWrap(true);
        grid->addWidget(label, row, 0);
        grid->addWidget(field, row, 1);
        grid->addWidget(note, row + 1, 1);
        grid->setRowMinimumHeight(row + 2, 10);
        row += 3;
    };

    m_appearance = new QComboBox(this);
    m_appearance->addItems({QStringLiteral("Same as Windows"), QStringLiteral("Light"), QStringLiteral("Dark")});
    m_before = int(AppSettings::appearance());
    m_appearance->setCurrentIndex(m_before);
    add(QStringLiteral("Appearance"), m_appearance, QStringLiteral("Changes at once."));
    m_animations = new QComboBox(this);
    m_animations->addItems({QStringLiteral("Same as Windows"), QStringLiteral("On"), QStringLiteral("Off")});
    m_animationsBefore = int(AppSettings::animations());
    m_animations->setCurrentIndex(m_animationsBefore);
    Theme::setAnimations(AppSettings::Animations::System); // asks Windows
    const bool windows = Theme::animationsEnabled();
    Theme::setAnimations(AppSettings::Animations(m_animationsBefore));
    add(QStringLiteral("Animations"), m_animations, windows ? QStringLiteral("Windows has animation effects switched on.")
                                                            : QStringLiteral("Windows has animation effects switched off."));
    m_target = new QLineEdit(AppSettings::pingTarget(), this);
    add(QStringLiteral("Ping target"), m_target, QStringLiteral("The Dashboard pings this address to see whether the internet is reachable. Default: %1.")
                                                     .arg(AppSettings::defaultPingTarget()));
    m_distro = new QLineEdit(AppSettings::distro(), this);
    add(QStringLiteral("Ubuntu in WSL"), m_distro, QStringLiteral("Name of the distribution, as “wsl -l” lists it. Used from the next start on."));

    m_problem = new QLabel(this);
    m_problem->setObjectName(QStringLiteral("validationText"));
    m_problem->setWordWrap(true);
    m_problem->hide();
    layout->addWidget(m_problem);
    auto *buttons = new QHBoxLayout;
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), this);
    cancel->setProperty("variant", QStringLiteral("secondary"));
    cancel->setAutoDefault(false);
    auto *save = new QPushButton(QStringLiteral("Save"), this);
    save->setDefault(true);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(save);
    layout->addLayout(buttons);

    connect(m_appearance, &QComboBox::currentIndexChanged, this, [](int index) { Theme::setAppearance(AppSettings::Appearance(index)); });
    connect(m_animations, &QComboBox::currentIndexChanged, this, [](int index) { Theme::setAnimations(AppSettings::Animations(index)); });
    connect(cancel, &QPushButton::clicked, this, &SettingsDialog::reject);
    connect(save, &QPushButton::clicked, this, &SettingsDialog::accept);
}

QString SettingsDialog::problemText() const { return m_problem->isHidden() ? QString() : m_problem->text(); }

void SettingsDialog::accept()
{
    static const QRegularExpression distroName(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$"));
    QString problem = InputValidator::targetProblem(m_target->text().trimmed());
    if (problem.isEmpty() && !distroName.match(m_distro->text().trimmed()).hasMatch())
        problem = QStringLiteral("The name of the distribution has letters, digits, dots and hyphens, for example Ubuntu.");
    if (!problem.isEmpty()) {
        m_problem->setText(problem);
        m_problem->show();
        return;
    }
    AppSettings::setAppearance(AppSettings::Appearance(m_appearance->currentIndex()));
    AppSettings::setAnimations(AppSettings::Animations(m_animations->currentIndex()));
    AppSettings::setDistro(m_distro->text());
    if (m_target->text().trimmed() != AppSettings::pingTarget()) {
        AppSettings::setPingTarget(m_target->text());
        emit pingTargetChanged();
    }
    QDialog::accept();
}

void SettingsDialog::reject()
{
    Theme::setAppearance(AppSettings::Appearance(m_before));
    Theme::setAnimations(AppSettings::Animations(m_animationsBefore));
    QDialog::reject();
}
