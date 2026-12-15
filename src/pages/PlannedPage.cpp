#include "pages/PlannedPage.h"

#include "app/PageRegistry.h"
#include "widgets/PageHeader.h"
#include "widgets/StatePanel.h"

#include <QScrollArea>
#include <QVBoxLayout>

PlannedPage::PlannedPage(const PageInfo &info, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_header = new PageHeader(info.title, info.description, this);
    m_header->setSimulated(info.simulated);
    layout->addWidget(m_header);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    layout->addWidget(scroll, 1);

    auto *contents = new QWidget;
    contents->setObjectName(QStringLiteral("pageScrollContents"));
    scroll->setWidget(contents);

    auto *body = new QVBoxLayout(contents);
    body->setContentsMargins(32, 28, 32, 28);

    m_state = new StatePanel(StatePanel::Kind::Planned, contents);
    m_state->setTitle(QStringLiteral("Not built yet"));
    QString text = QStringLiteral("This page is built in Phase %1. Until then it shows nothing, "
                                  "rather than placeholder data.")
                       .arg(info.phase);
    if (!info.note.isEmpty())
        text += QStringLiteral("\n\n") + info.note;
    m_state->setBody(text);
    for (const PlannedCommand &cmd : info.commands)
        m_state->addCommand(cmd.command, cmd.purpose);

    body->addWidget(m_state);
    body->addStretch();
}
