#include "pages/ConnectionsPage.h"

#include "app/PageRegistry.h"
#include "models/SocketModel.h"
#include "ui/Motion.h"
#include "ui/Theme.h"
#include "widgets/PageHeader.h"
#include "widgets/TableStyle.h"
#include "widgets/StatePanel.h"
#include "widgets/StatusStamp.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QVBoxLayout>

ConnectionsPage::ConnectionsPage(ConnectionsService *service, QWidget *parent)
    : QWidget(parent)
    , m_service(service)
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);
    const PageInfo &info = PageRegistry::pages().at(PageRegistry::indexOf(QStringLiteral("connections")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_header = new PageHeader(info.title, info.description, this);
    m_tcp = m_header->addMeta(QStringLiteral("TCP ports"), QStringLiteral("Not read"),
                                QStringLiteral("Listening TCP sockets"));
    m_udp = m_header->addMeta(QStringLiteral("UDP ports"), QStringLiteral("Not read"),
                                QStringLiteral("Listening UDP sockets"));
    m_estab = m_header->addMeta(QStringLiteral("Established"), QStringLiteral("Not read"));
    m_refresh = m_header->addAction(QStringLiteral("Refresh"), QStringLiteral("Run backend/connections/sockets.sh now"));
    layout->addWidget(m_header);

    // Filter bar.
    auto *bar = new QWidget(this);
    auto *bl = new QHBoxLayout(bar);
    bl->setContentsMargins(32, 14, 32, 6);
    bl->setSpacing(10);
    auto *showLabel = new QLabel(QStringLiteral("Show"), bar);
    showLabel->setObjectName(QStringLiteral("methodKey"));
    m_kind = new QComboBox(bar);
    m_kind->addItem(QStringLiteral("All sockets"), int(SocketFilterModel::Kind::All));
    m_kind->addItem(QStringLiteral("Listening"), int(SocketFilterModel::Kind::Listening));
    m_kind->addItem(QStringLiteral("Established"), int(SocketFilterModel::Kind::Established));
    m_kind->addItem(QStringLiteral("Other states"), int(SocketFilterModel::Kind::Other));
    m_kind->setAccessibleName(QStringLiteral("Socket filter"));
    m_search = new QLineEdit(bar);
    m_search->setPlaceholderText(QStringLiteral("Filter by port, address or process"));
    m_search->setClearButtonEnabled(true);
    m_search->setAccessibleName(QStringLiteral("Search sockets"));
    m_shown = new QLabel(bar);
    m_shown->setObjectName(QStringLiteral("sectionNote"));
    m_stamp = new StatusStamp(MeasurementState::NotTested, bar);
    m_status = new QLabel(QStringLiteral("Not read yet."), bar);
    m_status->setObjectName(QStringLiteral("sectionNote"));
    bl->addWidget(showLabel);
    bl->addWidget(m_kind);
    bl->addWidget(m_search, 1);
    bl->addWidget(m_shown);
    layout->addWidget(bar);

    // State of the data on its own row: beside the filters it would force the
    // page wider than a 900 px window allows.
    auto *stateRow = new QHBoxLayout;
    stateRow->setContentsMargins(32, 4, 32, 4);
    stateRow->setSpacing(12);
    m_status->setWordWrap(true);
    stateRow->addWidget(m_stamp);
    stateRow->addWidget(m_status, 1);
    layout->addLayout(stateRow);

    auto *content = new QWidget(this);
    content->setObjectName(QStringLiteral("pageScrollContents"));
    auto *cl = new QVBoxLayout(content);
    cl->setContentsMargins(32, 10, 32, 22);
    cl->setSpacing(0);

    m_state = new StatePanel(StatePanel::Kind::Empty, content);
    m_state->setLoadsRows(true);
    m_state->setTitle(QStringLiteral("Sockets not read yet"));
    m_state->setBody(QStringLiteral("Opening this page runs ss -H -tunap inside Ubuntu."));
    cl->addWidget(m_state);
    cl->addStretch(0);

    m_body = new QWidget(content);
    auto *b = new QVBoxLayout(m_body);
    b->setContentsMargins(0, 0, 0, 0);
    b->setSpacing(10);
    m_model = new SocketModel(this);
    m_filter = new SocketFilterModel(this);
    m_filter->setSourceModel(m_model);
    m_filter->setSortRole(SocketModel::SortRole);
    m_table = new QTableView(m_body);
    m_table->setModel(m_filter);
    m_table->setAccessibleName(QStringLiteral("Sockets"));
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(SocketModel::LocalPort, Qt::AscendingOrder);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    TableStyle::apply(m_table, 36);
    QHeaderView *h = m_table->horizontalHeader();
    h->setHighlightSections(false);
    h->setSectionResizeMode(QHeaderView::ResizeToContents);
    h->setSectionResizeMode(SocketModel::Process, QHeaderView::Stretch);
    h->setSortIndicatorShown(true);
    h->moveSection(h->visualIndex(SocketModel::Process), h->visualIndex(SocketModel::LocalPort) + 1);
    h->setMinimumSectionSize(40);
    b->addWidget(m_table, 1);
    m_note = new QLabel(m_body);
    m_note->setObjectName(QStringLiteral("methodText"));
    m_note->setWordWrap(true);
    b->addWidget(m_note);
    m_provenance = new QLabel(m_body);
    m_provenance->setObjectName(QStringLiteral("recordFoot"));
    m_provenance->setWordWrap(true);
    b->addWidget(m_provenance);
    cl->addWidget(m_body, 1);
    m_body->hide();
    layout->addWidget(content, 1);

    connect(m_kind, &QComboBox::currentIndexChanged, this, [this] {
        m_filter->setKind(static_cast<SocketFilterModel::Kind>(m_kind->currentData().toInt()));
        updateShownCount();
    });
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &t) {
        m_filter->setText(t);
        updateShownCount();
    });

    if (!m_service) {
        m_refresh->setEnabled(false);
        m_state->setKind(StatePanel::Kind::Unavailable);
        m_state->setTitle(QStringLiteral("No backend in this window"));
        m_state->setBody(QStringLiteral("This window has no connection to WSL, so sockets cannot be read."));
        return;
    }
    connect(m_refresh, &QPushButton::clicked, m_service, &ConnectionsService::refresh);
    connect(m_service, &ConnectionsService::refreshStarted, this, [this] {
        m_refresh->setEnabled(false);
        Motion::setBusy(m_refresh, true);
        if (!m_hasData) {
            m_state->setKind(StatePanel::Kind::Loading);
            m_state->setTitle(QStringLiteral("Reading sockets…"));
            m_stamp->setState(MeasurementState::Pending);
        }
    });
    connect(m_service, &ConnectionsService::refreshed, this, &ConnectionsPage::applySnapshot);
    connect(m_service, &ConnectionsService::refreshFailed, this, &ConnectionsPage::applyFailure);
}

void ConnectionsPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_service && !m_hasData && !m_service->isRefreshing())
        m_service->refresh();
}

void ConnectionsPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    // Narrow page: drop the least important columns first. Below that the
    // table scrolls sideways; the process keeps the width its text needs.
    const bool narrow = width() < 900;
    m_table->setColumnHidden(SocketModel::Pid, narrow);
    for (int c : {int(SocketModel::RecvQ), int(SocketModel::SendQ)})
        m_table->setColumnHidden(c, width() < 1150);
    m_table->horizontalHeader()->setSectionResizeMode(SocketModel::Process,
                                                      narrow ? QHeaderView::ResizeToContents : QHeaderView::Stretch);
}

void ConnectionsPage::applySnapshot(const SocketSnapshot &s, const ScriptResult &result)
{
    const bool first = !m_hasData;
    m_hasData = true;
    m_snapshot = s;
    m_refresh->setEnabled(m_service != nullptr);
    Motion::setBusy(m_refresh, false);
    m_state->hide();
    m_body->show();
    m_model->setSnapshot(s);
    if (first)
        Motion::reveal(m_body);
    m_tcp->setText(QString::number(s.listeningTcp));
    m_udp->setText(QString::number(s.listeningUdp));
    m_estab->setText(QString::number(s.established));
    const QString when = s.collectedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss"));
    m_stamp->setState(MeasurementState::Ok);
    m_status->setText(QStringLiteral("Read at %1 in %2 s").arg(when).arg(result.elapsedMs / 1000.0, 0, 'f', 1));

    QStringList notes;
    if (s.withoutProcess > 0 && !s.runningAsRoot)
        notes << QStringLiteral("%1 of %2 sockets show “Hidden (needs root)”: they belong to other users or the system, usually "
                                "system services such as systemd-resolved (port 53). Linux shows their process only to "
                                "root, and this app never runs sudo. Your own processes are always shown.")
                     .arg(s.withoutProcess)
                     .arg(s.total);
    notes << QStringLiteral("These are the sockets of Ubuntu in WSL, not of Windows programs.");
    m_note->setText(notes.join(QStringLiteral("\n")));
    m_provenance->setText(QStringLiteral("Collected %1 from %2 · %3 sockets (%4 listening TCP, %5 listening UDP, "
                                         "%6 established, %7 other states)")
                              .arg(when, s.sources.join(QStringLiteral(" · ")))
                              .arg(s.total).arg(s.listeningTcp).arg(s.listeningUdp).arg(s.established).arg(s.otherStates));
    updateShownCount();
}

void ConnectionsPage::applyFailure(const ScriptResult &result)
{
    m_refresh->setEnabled(m_service != nullptr);
    Motion::setBusy(m_refresh, false);
    const QString when = result.finishedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss"));
    if (!m_hasData) {
        m_state->show();
        m_body->hide();
        m_state->setKind(StatePanel::Kind::Error);
        m_state->setTitle(QStringLiteral("Could not read sockets"));
        m_state->setBody(QStringLiteral("backend/connections/sockets.sh failed (%1).").arg(ScriptResult::outcomeName(result.outcome)));
        m_state->setDetail(result.message);
        m_stamp->setState(MeasurementState::Failed);
        m_status->setText(QStringLiteral("Failed at %1.").arg(when));
        return;
    }
    m_stamp->setState(MeasurementState::Stale);
    m_status->setText(QStringLiteral("Refresh failed at %1 (%2); showing the previous list.").arg(when, result.message));
}

void ConnectionsPage::updateShownCount()
{
    m_shown->setText(QStringLiteral("%1 of %2 shown").arg(m_filter->rowCount()).arg(m_model->rowCount()));
}

QString ConnectionsPage::permissionNote() const
{
    return m_note->text();
}

QString ConnectionsPage::statusText() const
{
    return m_status->text();
}
