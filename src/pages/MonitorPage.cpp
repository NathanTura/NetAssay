#include "pages/MonitorPage.h"

#include "app/PageRegistry.h"
#include "models/HostMonitorModel.h"
#include "services/MonitorService.h"
#include "ui/Theme.h"
#include "widgets/LatencyChart.h"
#include "widgets/PageHeader.h"
#include "widgets/TableStyle.h"
#include "widgets/StatePanel.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTableView>
#include <QVBoxLayout>

namespace {

constexpr int kRowHeight = 38;

QLabel *caption(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QStringLiteral("sectionTitle"));
    return l;
}

void addFact(QGridLayout *grid, int row, int col, const QString &key, const QString &value)
{
    auto *k = new QLabel(key, grid->parentWidget());
    k->setObjectName(QStringLiteral("methodKey"));
    auto *v = new QLabel(value, grid->parentWidget());
    v->setObjectName(QStringLiteral("methodValue"));
    v->setWordWrap(true);
    v->setTextInteractionFlags(Qt::TextSelectableByMouse);
    grid->addWidget(k, row, col * 2, Qt::AlignTop);
    grid->addWidget(v, row, col * 2 + 1, Qt::AlignTop);
}

} // namespace

QString MonitorPage::settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/assay.ini");
}

MonitorPage::MonitorPage(MonitorService *service, QWidget *parent)
    : QWidget(parent)
    , m_service(service)
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);
    const PageInfo &info = PageRegistry::pages().at(PageRegistry::indexOf(QStringLiteral("monitor")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_header = new PageHeader(info.title, info.description, this);
    m_hostCount = m_header->addMeta(QStringLiteral("Hosts"), QStringLiteral("0"));
    m_runState = m_header->addMeta(QStringLiteral("Monitoring"), QStringLiteral("Stopped"));
    m_startStop = m_header->addAction(QStringLiteral("Start"), QStringLiteral("Start or stop the monitor"));
    layout->addWidget(m_header);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *contents = new QWidget;
    contents->setObjectName(QStringLiteral("pageScrollContents"));
    scroll->setWidget(contents);
    layout->addWidget(scroll, 1);

    auto *body = new QVBoxLayout(contents);
    body->setContentsMargins(32, 20, 32, 28);
    body->setSpacing(0);

    // Add / remove / interval.
    auto *row = new QHBoxLayout;
    row->setSpacing(10);
    m_input = new QLineEdit(contents);
    m_input->setPlaceholderText(QStringLiteral("Host to watch: name or IP, e.g. 1.1.1.1"));
    m_input->setAccessibleName(QStringLiteral("Host to add"));
    m_input->setMaxLength(253);
    m_input->setClearButtonEnabled(true);
    m_add = new QPushButton(QStringLiteral("Add"), contents);
    m_remove = new QPushButton(QStringLiteral("Remove selected"), contents);
    m_remove->setProperty("variant", QStringLiteral("secondary"));
    auto *every = new QLabel(QStringLiteral("Check every"), contents);
    every->setObjectName(QStringLiteral("methodKey"));
    m_interval = new QSpinBox(contents);
    m_interval->setRange(2, 300);
    m_interval->setSuffix(QStringLiteral(" s"));
    m_interval->setValue(5);
    m_interval->setAccessibleName(QStringLiteral("Check interval in seconds"));
    row->addWidget(m_input, 1);
    row->addWidget(m_add);
    row->addWidget(m_remove);
    row->addSpacing(16);
    row->addWidget(every);
    row->addWidget(m_interval);
    body->addLayout(row);
    body->addSpacing(6);
    m_validation = new QLabel(contents);
    m_validation->setObjectName(QStringLiteral("validationText"));
    m_validation->hide();
    body->addWidget(m_validation);
    auto *statusRow = new QHBoxLayout;
    m_status = new QLabel(contents);
    m_status->setObjectName(QStringLiteral("sectionNote"));
    m_notify = new QCheckBox(QStringLiteral("Notify me when a host goes offline"), contents);
    m_notify->setToolTip(QStringLiteral("Shows a Windows notification after two checks in a row without an answer, and when the host is back"));
    statusRow->addWidget(m_status, 1);
    statusRow->addWidget(m_notify);
    body->addLayout(statusRow);
    body->addSpacing(18);

    m_state = new StatePanel(StatePanel::Kind::Empty, contents);
    m_state->setTitle(QStringLiteral("No hosts yet"));
    m_state->setBody(QStringLiteral("Add a hostname or IP address above, then press Start. Each host is pinged once "
                                    "per interval by backend/monitoring/monitor.sh inside Ubuntu."));
    body->addWidget(m_state);

    m_body = new QWidget(contents);
    auto *b = new QVBoxLayout(m_body);
    b->setContentsMargins(0, 0, 0, 0);
    b->setSpacing(0);
    b->addWidget(caption(QStringLiteral("Hosts"), m_body));
    b->addSpacing(10);
    m_model = new HostMonitorModel(service, this);
    m_table = new QTableView(m_body);
    m_table->setModel(m_model);
    m_table->setAccessibleName(QStringLiteral("Monitored hosts"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    TableStyle::apply(m_table, kRowHeight);
    m_table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QHeaderView *h = m_table->horizontalHeader();
    h->setHighlightSections(false);
    h->setSectionResizeMode(QHeaderView::ResizeToContents);
    h->setSectionResizeMode(HostMonitorModel::Host, QHeaderView::Stretch);
    m_table->setItemDelegateForColumn(HostMonitorModel::Trend, new TrendDelegate(m_table));
    b->addWidget(m_table);
    b->addSpacing(20);

    m_detailTitle = caption(QString(), m_body);
    b->addWidget(m_detailTitle);
    b->addSpacing(8);
    m_chart = new LatencyChart(m_body);
    b->addWidget(m_chart);
    b->addSpacing(10);
    auto *factsHost = new QWidget(m_body);
    m_facts = new QGridLayout(factsHost);
    m_facts->setContentsMargins(0, 0, 0, 0);
    m_facts->setHorizontalSpacing(16);
    m_facts->setVerticalSpacing(5);
    b->addWidget(factsHost);
    b->addSpacing(16);
    m_provenance = new QLabel(m_body);
    m_provenance->setObjectName(QStringLiteral("recordFoot"));
    m_provenance->setWordWrap(true);
    b->addWidget(m_provenance);
    body->addWidget(m_body);
    body->addStretch(1);

    if (!m_service) {
        for (QWidget *w : {static_cast<QWidget *>(m_input), static_cast<QWidget *>(m_add),
                           static_cast<QWidget *>(m_remove), static_cast<QWidget *>(m_interval),
                           static_cast<QWidget *>(m_startStop), static_cast<QWidget *>(m_notify)})
            w->setEnabled(false);
        m_state->setKind(StatePanel::Kind::Unavailable);
        m_state->setTitle(QStringLiteral("No backend in this window"));
        m_state->setBody(QStringLiteral("This window has no connection to WSL, so nothing can be monitored."));
        m_body->hide();
        return;
    }

    load();

    connect(m_add, &QPushButton::clicked, this, &MonitorPage::addHostFromInput);
    connect(m_input, &QLineEdit::returnPressed, this, &MonitorPage::addHostFromInput);
    connect(m_input, &QLineEdit::textChanged, m_validation, &QWidget::hide);
    connect(m_remove, &QPushButton::clicked, this, &MonitorPage::removeSelected);
    connect(m_startStop, &QPushButton::clicked, this, [this] {
        if (m_service->isRunning())
            m_service->stop();
        else
            m_service->start();
        save();
    });
    connect(m_interval, &QSpinBox::valueChanged, this, [this](int v) {
        m_service->setIntervalSeconds(v);
        save();
        updateControls();
    });
    connect(m_service, &MonitorService::hostsChanged, this, [this] {
        save();
        updateControls();
        if (m_model->rowCount() > 0 && !m_table->currentIndex().isValid())
            m_table->selectRow(0);
        showDetails();
    });
    connect(m_service, &MonitorService::runningChanged, this, &MonitorPage::updateControls);
    connect(m_service, &MonitorService::statusChanged, this, &MonitorPage::updateControls);
    connect(m_notify, &QCheckBox::toggled, this, &MonitorPage::save);
    connect(m_service, &MonitorService::hostUpdated, this, [this](const QString &host) {
        watchForChange(host);
        const QModelIndex cur = m_table->currentIndex();
        if (cur.isValid() && m_model->hostAt(cur.row()) == host)
            showDetails();
    });
    connect(m_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this, &MonitorPage::showDetails);

    updateControls();
    if (m_model->rowCount() > 0)
        m_table->selectRow(0);
    showDetails();
}

void MonitorPage::addHostFromInput()
{
    if (!m_service)
        return;
    const QString why = m_service->addHost(m_input->text());
    if (!why.isEmpty()) {
        m_validation->setText(why);
        m_validation->show();
        return;
    }
    m_validation->hide();
    const QString added = m_input->text().trimmed();
    m_input->clear();
    m_table->selectRow(m_model->rowOf(added));
}

void MonitorPage::removeSelected()
{
    const QModelIndex cur = m_table->currentIndex();
    if (cur.isValid())
        m_service->removeHost(m_model->hostAt(cur.row()));
}

void MonitorPage::updateControls()
{
    const int n = int(m_service->hosts().size());
    const bool running = m_service->isRunning();
    m_hostCount->setText(QString::number(n));
    m_runState->setText(running ? QStringLiteral("Running") : QStringLiteral("Stopped"));
    m_startStop->setText(running ? QStringLiteral("Stop") : QStringLiteral("Start"));
    m_startStop->setEnabled(n > 0 || running);
    m_remove->setEnabled(n > 0);
    m_add->setEnabled(n < MonitorService::kMaxHosts);
    m_status->setText(m_service->statusText());
    m_state->setVisible(n == 0);
    m_body->setVisible(n > 0);
    fitTable();
    m_provenance->setText(QStringLiteral("Each check: %1. All hosts of a round are checked in parallel by one "
                                         "long-lived backend/monitoring/monitor.sh process, restarted every %2 min. "
                                         "Statistics cover this session only.")
                              .arg(m_service->checkCommand())
                              .arg(MonitorService::kSessionSeconds / 60));
}

void MonitorPage::fitTable()
{
    m_table->setFixedHeight(m_table->horizontalHeader()->sizeHint().height()
                            + qMax(1, m_model->rowCount()) * kRowHeight + 2 * m_table->frameWidth());
}

void MonitorPage::showDetails()
{
    while (QLayoutItem *item = m_facts->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const QModelIndex cur = m_table->currentIndex();
    const HostStats *s = cur.isValid() ? m_service->stats(m_model->hostAt(cur.row())) : nullptr;
    if (!s) {
        m_detailTitle->setText(QStringLiteral("Select a host"));
        m_chart->setChecks({});
        return;
    }
    m_detailTitle->setText(QStringLiteral("Latency of %1, last %2 checks")
                               .arg(s->host).arg(s->history.size()));
    m_chart->setChecks(s->history);
    addFact(m_facts, 0, 0, QStringLiteral("State"), HostStats::stateName(s->state));
    addFact(m_facts, 1, 0, QStringLiteral("Address"), s->address.isEmpty() ? QStringLiteral("Not resolved") : s->address);
    addFact(m_facts, 2, 0, QStringLiteral("Last error"), s->lastError.isEmpty() ? QStringLiteral("None") : s->lastError);
    const auto avail = s->availabilityPercent();
    addFact(m_facts, 0, 1, QStringLiteral("Availability"),
            avail ? QStringLiteral("%1 % (%2 of %3 checks answered)").arg(*avail, 0, 'f', 1).arg(s->successes).arg(s->checks)
                  : QStringLiteral("Not tested"));
    addFact(m_facts, 1, 1, QStringLiteral("Last success"),
            s->lastSuccess.isValid() ? s->lastSuccess.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                                     : QStringLiteral("Never in this session"));
    addFact(m_facts, 2, 1, QStringLiteral("Average reply"),
            s->avgRttMs() ? QStringLiteral("%1 ms").arg(*s->avgRttMs(), 0, 'f', 1) : QStringLiteral("Unavailable (no replies)"));
    m_facts->setColumnStretch(1, 1);
    m_facts->setColumnStretch(3, 1);
}

void MonitorPage::watchForChange(const QString &host)
{
    const HostStats *s = m_service->stats(host);
    if (!s || s->history.isEmpty())
        return;
    // Two misses in a row: a single lost packet is no news.
    const auto &h = s->history;
    const bool down = h.size() > 1 && !h.last().online && !h.at(h.size() - 2).online;
    if (down && !m_down.contains(host)) {
        m_down.insert(host);
        if (m_notify->isChecked())
            emit notify(QStringLiteral("%1 does not answer").arg(host), s->lastError.isEmpty() ? QStringLiteral("Two checks in a row got no reply.") : s->lastError);
    } else if (h.last().online && m_down.remove(host) && m_notify->isChecked()) {
        emit notify(QStringLiteral("%1 answers again").arg(host), QStringLiteral("Reply after %1 ms.").arg(h.last().rttMs.value_or(0), 0, 'f', 1));
    }
}

void MonitorPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    // Narrow page: the graph stays, the figures that can be read from it go.
    m_table->setColumnHidden(HostMonitorModel::LastSuccess, width() < 1000);
    m_table->setColumnHidden(HostMonitorModel::Range, width() < 1000);
    m_table->setColumnHidden(HostMonitorModel::Checks, width() < 800);
    m_table->setColumnHidden(HostMonitorModel::LastCheck, width() < 800);
}

void MonitorPage::save() const
{
    QSettings settings(settingsPath(), QSettings::IniFormat);
    settings.setValue(QStringLiteral("monitor/hosts"), m_service->hosts());
    settings.setValue(QStringLiteral("monitor/interval"), m_service->intervalSeconds());
    settings.setValue(QStringLiteral("monitor/running"), m_service->isRunning());
    settings.setValue(QStringLiteral("monitor/notify"), m_notify->isChecked());
}

void MonitorPage::load()
{
    QSettings settings(settingsPath(), QSettings::IniFormat);
    const int interval = settings.value(QStringLiteral("monitor/interval"), 5).toInt();
    m_interval->setValue(qBound(2, interval, 300));
    m_service->setIntervalSeconds(m_interval->value());
    m_notify->setChecked(settings.value(QStringLiteral("monitor/notify"), false).toBool());
    m_service->setHosts(settings.value(QStringLiteral("monitor/hosts")).toStringList());
    if (settings.value(QStringLiteral("monitor/running"), false).toBool() && !m_service->hosts().isEmpty())
        m_service->start(); // it was running when the app was closed
}

QString MonitorPage::validationText() const
{
    return m_validation->isHidden() ? QString() : m_validation->text();
}

QString MonitorPage::statusText() const
{
    return m_status->text();
}
