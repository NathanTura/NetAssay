#include "pages/DiagnosticsPage.h"

#include "app/PageRegistry.h"
#include "core/InputValidator.h"
#include "ui/Motion.h"
#include "ui/Theme.h"
#include "widgets/MonoLabel.h"
#include "pages/MonitorPage.h"
#include "widgets/PageHeader.h"
#include "widgets/TracePath.h"
#include "widgets/TableStyle.h"
#include "widgets/StatePanel.h"
#include "widgets/StatusStamp.h"

#include <QButtonGroup>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QCompleter>
#include <QSettings>
#include <QStringListModel>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

constexpr int kRowHeight = 36;

QLabel *caption(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QStringLiteral("sectionTitle"));
    return l;
}

QTableWidget *makeTable(const QStringList &headers, QWidget *parent)
{
    auto *t = new QTableWidget(0, int(headers.size()), parent);
    t->setHorizontalHeaderLabels(headers);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    TableStyle::apply(t, kRowHeight);
    t->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    t->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QHeaderView *h = t->horizontalHeader();
    h->setHighlightSections(false);
    h->setSectionResizeMode(QHeaderView::ResizeToContents);
    h->setStretchLastSection(true);
    return t;
}

void fitTable(QTableWidget *t)
{
    t->setFixedHeight(t->horizontalHeader()->sizeHint().height() + qMax(1, t->rowCount()) * kRowHeight
                      + 2 * t->frameWidth());
}

QTableWidgetItem *cell(const QString &text, bool mono = false, const QColor &color = QColor())
{
    auto *item = new QTableWidgetItem(text);
    if (mono)
        item->setFont(Theme::monoFont(13));
    if (color.isValid())
        item->setForeground(color);
    return item;
}

QString ms(double v)
{
    return QStringLiteral("%1 ms").arg(v, 0, 'f', v < 10 ? 2 : 1);
}

void clearGrid(QGridLayout *grid)
{
    while (QLayoutItem *item = grid->takeAt(0)) {
        delete item->widget();
        delete item;
    }
}

void addFact(QGridLayout *grid, int row, int col, const QString &key, const QString &value)
{
    auto *k = new QLabel(key, grid->parentWidget());
    k->setObjectName(QStringLiteral("methodKey"));
    auto *v = new MonoLabel(grid->parentWidget());
    v->setText(value);
    v->setObjectName(QStringLiteral("methodValue"));
    v->setTextInteractionFlags(Qt::TextSelectableByMouse);
    grid->addWidget(k, row, col * 2, Qt::AlignTop);
    grid->addWidget(v, row, col * 2 + 1, Qt::AlignTop);
}

} // namespace

// ============================================================================
// DiagnosticTab

DiagnosticTab::DiagnosticTab(DiagnosticsService *service, QWidget *parent)
    : QWidget(parent)
    , m_service(service)
{
    setObjectName(QStringLiteral("pageScrollContents"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll);
    auto *contents = new QWidget;
    contents->setObjectName(QStringLiteral("pageScrollContents"));
    scroll->setWidget(contents);

    auto *layout = new QVBoxLayout(contents);
    layout->setContentsMargins(32, 22, 32, 28);
    layout->setSpacing(0);

    // Input row.
    auto *row = new QHBoxLayout;
    row->setSpacing(10);
    m_input = new QLineEdit(contents);
    m_input->setMinimumWidth(260);
    m_input->setMaxLength(253);
    m_input->setClearButtonEnabled(true);
    m_recent = new QStringListModel(QSettings(MonitorPage::settingsPath(), QSettings::IniFormat)
                                        .value(QStringLiteral("diagnostics/recent")).toStringList(), this);
    auto *completer = new QCompleter(m_recent, this);
    completer->setFilterMode(Qt::MatchContains);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_input->setCompleter(completer);
    row->addWidget(m_input, 1);
    m_optionHost = new QWidget(contents);
    auto *opts = new QHBoxLayout(m_optionHost);
    opts->setContentsMargins(0, 0, 0, 0);
    opts->setSpacing(10);
    row->addWidget(m_optionHost);
    m_run = new QPushButton(QStringLiteral("Run"), contents);
    m_run->setCursor(Qt::PointingHandCursor);
    m_stop = new QPushButton(QStringLiteral("Stop"), contents);
    m_stop->setProperty("variant", QStringLiteral("secondary"));
    m_stop->setEnabled(false);
    row->addWidget(m_run);
    row->addWidget(m_stop);
    layout->addLayout(row);
    layout->addSpacing(8);

    m_validation = new QLabel(contents);
    m_validation->setObjectName(QStringLiteral("validationText"));
    m_validation->setWordWrap(true);
    m_validation->hide();
    layout->addWidget(m_validation);

    auto *previewRow = new QHBoxLayout;
    previewRow->setSpacing(8);
    auto *previewKey = new QLabel(QStringLiteral("Runs inside Ubuntu:"), contents);
    previewKey->setObjectName(QStringLiteral("methodKey"));
    m_preview = new QLabel(contents);
    m_preview->setObjectName(QStringLiteral("commandText"));
    m_preview->setTextInteractionFlags(Qt::TextSelectableByMouse);
    previewRow->addWidget(previewKey);
    previewRow->addWidget(m_preview, 1);
    layout->addLayout(previewRow);
    layout->addSpacing(20);

    m_state = new StatePanel(StatePanel::Kind::Empty, contents);
    m_state->setLoadsRows(true);
    m_state->setTitle(QStringLiteral("Not run yet"));
    m_state->setBody(QStringLiteral("Enter a target and press Run (or Enter)."));
    layout->addWidget(m_state);

    m_resultsHost = new QWidget(contents);
    auto *rh = new QVBoxLayout(m_resultsHost);
    rh->setContentsMargins(0, 0, 0, 0);
    rh->setSpacing(12);
    auto *summaryRow = new QHBoxLayout;
    m_stamp = new StatusStamp(MeasurementState::NotTested, m_resultsHost);
    m_summary = new QLabel(m_resultsHost);
    m_summary->setObjectName(QStringLiteral("methodTitle"));
    m_summary->setWordWrap(true);
    m_summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    summaryRow->addWidget(m_stamp, 0, Qt::AlignVCenter);
    summaryRow->addSpacing(8);
    summaryRow->addWidget(m_summary, 1);
    rh->addLayout(summaryRow);
    m_resultsHost->hide();
    layout->addWidget(m_resultsHost);

    m_provenance = new QLabel(contents);
    m_provenance->setObjectName(QStringLiteral("recordFoot"));
    m_provenance->setWordWrap(true);
    m_provenance->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_provenance->hide();
    layout->addSpacing(16);
    layout->addWidget(m_provenance);
    layout->addStretch(1);

    connect(m_run, &QPushButton::clicked, this, &DiagnosticTab::run);
    connect(m_stop, &QPushButton::clicked, this, &DiagnosticTab::stop);
    connect(m_input, &QLineEdit::returnPressed, this, &DiagnosticTab::run);
    connect(m_input, &QLineEdit::textChanged, this, [this] {
        m_validation->hide();
        updatePreview();
    });

    if (!m_service) {
        m_run->setEnabled(false);
        m_state->setKind(StatePanel::Kind::Unavailable);
        m_state->setTitle(QStringLiteral("No backend in this window"));
        m_state->setBody(QStringLiteral("This window has no connection to WSL, so nothing can run."));
    }
}

void DiagnosticTab::rememberTarget()
{
    const QString target = m_input->text().trimmed();
    QSettings settings(MonitorPage::settingsPath(), QSettings::IniFormat);
    const QString key = QStringLiteral("diagnostics/recent");
    QStringList recent = settings.value(key).toStringList();
    recent.removeAll(target);
    recent.prepend(target);
    settings.setValue(key, recent.mid(0, 12));
    m_recent->setStringList(recent.mid(0, 12));
}

void DiagnosticTab::addOption(QWidget *widget)
{
    m_optionHost->layout()->addWidget(widget);
}

void DiagnosticTab::setResultsWidget(QWidget *widget)
{
    m_results = widget;
    m_resultsHost->layout()->addWidget(widget);
}

void DiagnosticTab::updatePreview()
{
    m_preview->setText(preview());
}

QString DiagnosticTab::validationText() const
{
    return m_validation->isHidden() ? QString() : m_validation->text();
}

QString DiagnosticTab::commandPreview() const
{
    return m_preview->text();
}

QString DiagnosticTab::provenanceText() const
{
    return m_provenance->text();
}

void DiagnosticTab::run()
{
    if (!m_service || isRunning())
        return;
    const QString why = problem();
    if (!why.isEmpty()) {
        m_validation->setText(why);
        m_validation->show();
        m_input->setFocus();
        return;
    }
    m_validation->hide();
    m_run->setEnabled(false);
    Motion::setBusy(m_run, true);
    m_stop->setEnabled(true);
    m_state->setKind(StatePanel::Kind::Loading);
    m_state->setTitle(runningText());
    m_state->setBody(QStringLiteral("Running: %1").arg(preview()));
    m_state->setDetail(QString());
    m_state->show();
    m_resultsHost->hide();
    m_provenance->hide();

    m_shown.reset();
    const quint64 generation = ++m_generation;
    m_waiting = true;
    m_runningId = start([this, generation](const ScriptResult &r) {
        if (generation == m_generation)
            onFinished(r);
    });
}

void DiagnosticTab::stop()
{
    if (m_runningId)
        m_service->cancel(m_runningId);
}

void DiagnosticTab::onFinished(const ScriptResult &result)
{
    m_runningId = 0;
    m_waiting = false;
    m_run->setEnabled(m_service != nullptr);
    Motion::setBusy(m_run, false);
    m_stop->setEnabled(false);

    if (result.outcome == ScriptResult::Outcome::Cancelled) {
        m_state->setKind(StatePanel::Kind::Empty);
        m_state->setTitle(QStringLiteral("Stopped"));
        m_state->setBody(QStringLiteral("The run was stopped before it finished; no result was recorded."));
        return;
    }
    if (result.outcome == ScriptResult::Outcome::Rejected) {
        m_validation->setText(result.message);
        m_validation->show();
        m_state->setKind(StatePanel::Kind::Empty);
        m_state->setTitle(QStringLiteral("Not run"));
        m_state->setBody(QStringLiteral("The input was refused before anything ran."));
        return;
    }

    m_shown = result;
    QString error;
    if (result.ok() && showResult(result, &error)) {
        m_state->hide();
        m_resultsHost->show();
        Motion::reveal(m_resultsHost);
        rememberTarget();
        return;
    }
    // Failure: the real reason, verbatim.
    m_state->setKind(result.outcome == ScriptResult::Outcome::WslUnavailable
                             || result.outcome == ScriptResult::Outcome::StartFailed
                         ? StatePanel::Kind::Unavailable
                         : StatePanel::Kind::Error);
    m_state->setTitle(QStringLiteral("No result (%1)").arg(ScriptResult::outcomeName(
        result.ok() ? ScriptResult::Outcome::InvalidOutput : result.outcome)));
    m_state->setBody(QStringLiteral("Command: %1").arg(preview()));
    m_state->setDetail(result.ok() ? error : result.message);
    m_state->show();
    m_resultsHost->hide();
}

void DiagnosticTab::finishWithProvenance(const QStringList &sources, const QDateTime &collectedAt, qint64 elapsedMs)
{
    m_provenance->setText(QStringLiteral("Collected %1 from %2 · took %3 s")
                              .arg(collectedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss")),
                                   sources.join(QStringLiteral(" · ")))
                              .arg(elapsedMs / 1000.0, 0, 'f', 1));
    m_provenance->show();
}

// ============================================================================
// PingTab

PingTab::PingTab(DiagnosticsService *service, QWidget *parent)
    : DiagnosticTab(service, parent)
{
    m_input->setPlaceholderText(QStringLiteral("Hostname or IP address, e.g. 1.1.1.1"));
    m_input->setAccessibleName(QStringLiteral("Ping target"));
    auto *label = new QLabel(QStringLiteral("Packets"), this);
    label->setObjectName(QStringLiteral("methodKey"));
    m_count = new QSpinBox(this);
    m_count->setRange(1, 20);
    m_count->setValue(4);
    m_count->setAccessibleName(QStringLiteral("Packet count"));
    addOption(label);
    addOption(m_count);
    connect(m_count, &QSpinBox::valueChanged, this, &PingTab::updatePreview);

    auto *results = new QWidget(this);
    auto *v = new QVBoxLayout(results);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    auto *factsHost = new QWidget(results);
    m_facts = new QGridLayout(factsHost);
    m_facts->setContentsMargins(0, 0, 0, 0);
    m_facts->setHorizontalSpacing(16);
    m_facts->setVerticalSpacing(5);
    v->addWidget(factsHost);
    v->addSpacing(8);
    v->addWidget(caption(QStringLiteral("Replies"), results));
    m_replies = makeTable({QStringLiteral("Seq"), QStringLiteral("From"), QStringLiteral("TTL"),
                           QStringLiteral("Time")}, results);
    v->addWidget(m_replies);
    m_icmp = new QLabel(results);
    m_icmp->setObjectName(QStringLiteral("methodText"));
    m_icmp->setWordWrap(true);
    v->addWidget(m_icmp);
    setResultsWidget(results);
    updatePreview();
}

QString PingTab::problem() const
{
    return InputValidator::targetProblem(m_input->text());
}

QString PingTab::preview() const
{
    return DiagnosticsService::pingCommand(m_input->text().trimmed(), m_count->value());
}

quint64 PingTab::start(DiagnosticsService::Callback done)
{
    return m_service->ping(m_input->text(), m_count->value(), std::move(done));
}

QString PingTab::runningText() const
{
    return QStringLiteral("Pinging %1…").arg(m_input->text());
}

QString PingTab::summaryText() const
{
    return m_summary->text();
}

bool PingTab::showResult(const ScriptResult &result, QString *error)
{
    const auto r = PingResult::fromEnvelope(result.envelope, error);
    if (!r)
        return false;
    m_stamp->setState(r->reachable ? MeasurementState::Ok : MeasurementState::Failed);
    m_summary->setText(r->reachable
                           ? QStringLiteral("%1 answered: %2 of %3 replies, %4% loss")
                                 .arg(r->target).arg(r->received).arg(r->transmitted).arg(r->lossPercent)
                           : QStringLiteral("%1 did not answer: 0 of %2 replies (100% loss)")
                                 .arg(r->target).arg(r->transmitted));

    clearGrid(m_facts);
    addFact(m_facts, 0, 0, QStringLiteral("Target"), r->target);
    addFact(m_facts, 1, 0, QStringLiteral("Address used"), r->resolvedAddress.isEmpty() ? QStringLiteral("Unavailable") : r->resolvedAddress);
    addFact(m_facts, 2, 0, QStringLiteral("Sent / received"), QStringLiteral("%1 / %2").arg(r->transmitted).arg(r->received));
    addFact(m_facts, 3, 0, QStringLiteral("Packet loss"), QStringLiteral("%1 %").arg(r->lossPercent));
    if (r->avgMs) {
        addFact(m_facts, 0, 1, QStringLiteral("Minimum"), ms(*r->minMs));
        addFact(m_facts, 1, 1, QStringLiteral("Average"), ms(*r->avgMs));
        addFact(m_facts, 2, 1, QStringLiteral("Maximum"), ms(*r->maxMs));
        addFact(m_facts, 3, 1, QStringLiteral("Deviation (mdev)"), ms(*r->mdevMs));
    } else {
        addFact(m_facts, 0, 1, QStringLiteral("Round-trip time"),
                QStringLiteral("Unavailable: no reply came back, so there is nothing to time"));
    }
    m_facts->setColumnStretch(1, 1);
    m_facts->setColumnStretch(3, 1);

    m_replies->setRowCount(0);
    for (const PingReply &p : r->replies) {
        const int row = m_replies->rowCount();
        m_replies->insertRow(row);
        m_replies->setItem(row, 0, cell(QString::number(p.seq), true));
        m_replies->setItem(row, 1, cell(p.from, true));
        m_replies->setItem(row, 2, cell(QString::number(p.ttl), true));
        m_replies->setItem(row, 3, cell(ms(p.timeMs), true));
    }
    m_replies->setVisible(!r->replies.isEmpty());
    fitTable(m_replies);
    m_icmp->setText(r->icmpMessages.isEmpty()
                        ? (r->reachable ? QString()
                                        : QStringLiteral("No reply and no ICMP error came back within 2 s per packet. "
                                                         "The host may be down, or a firewall may drop ping."))
                        : QStringLiteral("ICMP messages: ") + r->icmpMessages.join(QStringLiteral("; ")));
    m_icmp->setVisible(!m_icmp->text().isEmpty());
    finishWithProvenance({r->command}, r->collectedAt, result.elapsedMs);
    return true;
}

// ============================================================================
// TracerouteTab

TracerouteTab::TracerouteTab(DiagnosticsService *service, QWidget *parent)
    : DiagnosticTab(service, parent)
{
    m_input->setPlaceholderText(QStringLiteral("Hostname or IP address, e.g. 1.1.1.1"));
    m_input->setAccessibleName(QStringLiteral("Traceroute target"));
    auto *label = new QLabel(QStringLiteral("Max hops"), this);
    label->setObjectName(QStringLiteral("methodKey"));
    m_hops = new QSpinBox(this);
    m_hops->setRange(1, 30);
    m_hops->setValue(20);
    m_hops->setAccessibleName(QStringLiteral("Maximum hops"));
    addOption(label);
    addOption(m_hops);
    connect(m_hops, &QSpinBox::valueChanged, this, &TracerouteTab::updatePreview);

    auto *results = new QWidget(this);
    auto *v = new QVBoxLayout(results);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    m_path = new TracePath(results);
    v->addWidget(m_path);
    auto *note = new QLabel(QStringLiteral("A hop without a reply sent none within 2 s. Many routers are configured "
                                           "not to answer; the path still continues through them."), results);
    note->setObjectName(QStringLiteral("methodText"));
    note->setWordWrap(true);
    v->addWidget(note);
    setResultsWidget(results);
    updatePreview();
}

QString TracerouteTab::problem() const
{
    return InputValidator::targetProblem(m_input->text());
}

QString TracerouteTab::preview() const
{
    return DiagnosticsService::tracerouteCommand(m_input->text().trimmed(), m_hops->value());
}

quint64 TracerouteTab::start(DiagnosticsService::Callback done)
{
    return m_service->traceroute(m_input->text(), m_hops->value(), std::move(done));
}

QString TracerouteTab::runningText() const
{
    return QStringLiteral("Tracing the path to %1… (this can take up to a minute)").arg(m_input->text());
}

QString TracerouteTab::summaryText() const
{
    return m_summary->text();
}

bool TracerouteTab::showResult(const ScriptResult &result, QString *error)
{
    const auto r = TraceResult::fromEnvelope(result.envelope, error);
    if (!r)
        return false;
    m_stamp->setState(r->reached ? MeasurementState::Ok : MeasurementState::Failed);
    m_summary->setText(r->reached
                           ? QStringLiteral("Reached %1 in %2 hops (%3 answered, %4 silent)")
                                 .arg(r->destination).arg(r->hops.size()).arg(r->answeredHops).arg(r->silentHops)
                           : QStringLiteral("%1 not reached within %2 hops (%3 answered, %4 silent)")
                                 .arg(r->target).arg(r->maxHops).arg(r->answeredHops).arg(r->silentHops));
    m_path->setResult(*r);
    finishWithProvenance({r->command}, r->collectedAt, result.elapsedMs);
    return true;
}

// ============================================================================
// DnsTab

DnsTab::DnsTab(DiagnosticsService *service, QWidget *parent)
    : DiagnosticTab(service, parent)
{
    m_input->setPlaceholderText(QStringLiteral("Name, e.g. example.com"));
    m_input->setAccessibleName(QStringLiteral("DNS query"));
    m_forward = new QRadioButton(QStringLiteral("Forward (name → address)"), this);
    m_reverse = new QRadioButton(QStringLiteral("Reverse (address → name)"), this);
    m_forward->setChecked(true);
    auto *group = new QButtonGroup(this);
    group->addButton(m_forward);
    group->addButton(m_reverse);
    addOption(m_forward);
    addOption(m_reverse);
    connect(m_reverse, &QRadioButton::toggled, this, [this](bool reverse) {
        m_input->setPlaceholderText(reverse ? QStringLiteral("IP address, e.g. 1.1.1.1")
                                            : QStringLiteral("Name, e.g. example.com"));
        updatePreview();
    });

    auto *results = new QWidget(this);
    auto *v = new QVBoxLayout(results);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    v->addWidget(caption(QStringLiteral("Records"), results));
    m_table = makeTable({QStringLiteral("Query"), QStringLiteral("Status"), QStringLiteral("Type"),
                         QStringLiteral("Name"), QStringLiteral("Value"), QStringLiteral("TTL"),
                         QStringLiteral("Server"), QStringLiteral("Time")}, results);
    v->addWidget(m_table);
    m_system = new QLabel(results);
    m_system->setObjectName(QStringLiteral("methodText"));
    m_system->setWordWrap(true);
    m_system->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(m_system);
    setResultsWidget(results);
    updatePreview();
}

QString DnsTab::problem() const
{
    return m_reverse->isChecked() ? InputValidator::addressProblem(m_input->text())
                                  : InputValidator::hostnameProblem(m_input->text());
}

QString DnsTab::preview() const
{
    return DiagnosticsService::dnsCommand(m_reverse->isChecked(), m_input->text().trimmed());
}

quint64 DnsTab::start(DiagnosticsService::Callback done)
{
    return m_service->dnsLookup(m_reverse->isChecked(), m_input->text(), std::move(done));
}

QString DnsTab::runningText() const
{
    return QStringLiteral("Looking up %1…").arg(m_input->text());
}

QString DnsTab::summaryText() const
{
    return m_summary->text();
}

bool DnsTab::showResult(const ScriptResult &result, QString *error)
{
    const auto r = DnsResult::fromEnvelope(result.envelope, error);
    if (!r)
        return false;
    const bool reverse = r->mode == QLatin1String("reverse");
    if (r->found) {
        m_stamp->setState(MeasurementState::Ok);
        m_summary->setText(reverse ? QStringLiteral("%1 is named %2").arg(r->query, r->names.join(QStringLiteral(", ")))
                                   : (r->addresses.size() == 1 ? QStringLiteral("%1 has 1 address").arg(r->query) : QStringLiteral("%1 has %2 addresses").arg(r->query).arg(r->addresses.size())));
    } else {
        m_stamp->setState(MeasurementState::Failed);
        m_summary->setText(r->nxdomain ? QStringLiteral("%1 does not exist (NXDOMAIN)").arg(r->query)
                                       : QStringLiteral("No records found for %1").arg(r->query));
    }

    const Theme::Palette &c = Theme::colors();
    m_table->setRowCount(0);
    for (const DnsQuery &q : r->queries) {
        const QString time = q.queryTimeMs ? QStringLiteral("%1 ms").arg(*q.queryTimeMs) : QStringLiteral("—");
        const QColor statusColor = q.status == QLatin1String("NOERROR") ? c.ok : c.failed;
        if (q.answers.isEmpty()) {
            const int row = m_table->rowCount();
            m_table->insertRow(row);
            m_table->setItem(row, 0, cell(q.type, true));
            m_table->setItem(row, 1, cell(q.status, true, statusColor));
            m_table->setItem(row, 2, cell(QStringLiteral("—"), false, c.muted));
            m_table->setItem(row, 3, cell(QStringLiteral("no records"), false, c.muted));
            m_table->setItem(row, 4, cell(QString()));
            m_table->setItem(row, 5, cell(QString()));
            m_table->setItem(row, 6, cell(q.server, true));
            m_table->setItem(row, 7, cell(time, true));
            continue;
        }
        for (const DnsRecord &a : q.answers) {
            const int row = m_table->rowCount();
            m_table->insertRow(row);
            m_table->setItem(row, 0, cell(q.type, true));
            m_table->setItem(row, 1, cell(q.status, true, statusColor));
            m_table->setItem(row, 2, cell(a.type, true));
            m_table->setItem(row, 3, cell(a.name, true));
            m_table->setItem(row, 4, cell(a.value, true));
            m_table->setItem(row, 5, cell(QStringLiteral("%1 s").arg(a.ttl), true));
            m_table->setItem(row, 6, cell(q.server, true));
            m_table->setItem(row, 7, cell(time, true));
        }
    }
    fitTable(m_table);

    QStringList notes;
    if (!reverse) {
        notes << (r->systemResolver.isEmpty()
                      ? QStringLiteral("The system resolver (getent ahosts) returned no addresses.")
                      : QStringLiteral("The system resolver (getent ahosts, what programs actually use) returned: %1.")
                            .arg(r->systemResolver.join(QStringLiteral(", "))));
    }
    if (r->server == QLatin1String("10.255.255.254"))
        notes << QStringLiteral("Server 10.255.255.254 is WSL's DNS address; it answers through Windows' DNS settings.");
    if (!r->errors.isEmpty())
        notes << QStringLiteral("Notes: ") + r->errors.join(QStringLiteral("; "));
    m_system->setText(notes.join(QStringLiteral("\n")));
    finishWithProvenance(r->sources, r->collectedAt, result.elapsedMs);
    return true;
}

// ============================================================================
// PortTab

PortTab::PortTab(DiagnosticsService *service, QWidget *parent)
    : DiagnosticTab(service, parent)
{
    m_input->setPlaceholderText(QStringLiteral("Hostname or IP address, e.g. example.com"));
    m_input->setAccessibleName(QStringLiteral("Host of the port"));
    auto *label = new QLabel(QStringLiteral("Port"), this);
    label->setObjectName(QStringLiteral("methodKey"));
    m_port = new QSpinBox(this);
    m_port->setRange(1, 65535);
    m_port->setValue(443);
    m_port->setAccessibleName(QStringLiteral("Port"));
    addOption(label);
    addOption(m_port);
    connect(m_port, &QSpinBox::valueChanged, this, &PortTab::updatePreview);
    m_meaning = new QLabel(this);
    m_meaning->setObjectName(QStringLiteral("methodText"));
    m_meaning->setWordWrap(true);
    setResultsWidget(m_meaning);
    updatePreview();
}

QString PortTab::problem() const { return InputValidator::targetProblem(m_input->text()); }

QString PortTab::preview() const
{
    const QString host = m_input->text().trimmed();
    return QStringLiteral("timeout 5 bash -c 'exec 3<>/dev/tcp/%1/%2'").arg(host.isEmpty() ? QStringLiteral("<host>") : host).arg(m_port->value());
}

quint64 PortTab::start(DiagnosticsService::Callback done) { return m_service->checkPort(m_input->text(), m_port->value(), std::move(done)); }
QString PortTab::runningText() const { return QStringLiteral("Connecting to port %1 of %2\u2026").arg(m_port->value()).arg(m_input->text()); }
QString PortTab::summaryLabel() const { return m_summary->text(); }

bool PortTab::showResult(const ScriptResult &result, QString *error)
{
    const auto r = PortResult::fromEnvelope(result.envelope, error);
    if (!r)
        return false;
    if (r->result == QLatin1String("open")) {
        m_stamp->setState(MeasurementState::Ok);
        m_summary->setText(QStringLiteral("Port %1 of %2 is open").arg(r->port).arg(r->target));
        m_meaning->setText(QStringLiteral("The connection was accepted after %1 ms. It was closed again at once, and nothing was sent.")
                               .arg(r->connectMs.value_or(0), 0, 'f', 1));
    } else if (r->result == QLatin1String("closed")) {
        m_stamp->setState(MeasurementState::Failed);
        m_summary->setText(QStringLiteral("Port %1 of %2 is closed").arg(r->port).arg(r->target));
        m_meaning->setText(QStringLiteral("The host answered and refused the connection: it is there, but no program listens at this port."));
    } else {
        m_stamp->setState(MeasurementState::Failed);
        m_summary->setText(QStringLiteral("No answer from port %1 of %2").arg(r->port).arg(r->target));
        m_meaning->setText(QStringLiteral("Nothing came back within 5 seconds. Usually a firewall drops the connection, or the host is off."));
    }
    finishWithProvenance({r->command}, r->collectedAt, result.elapsedMs);
    return true;
}

// ============================================================================
// DiagnosticsPage

DiagnosticsPage::DiagnosticsPage(DiagnosticsService *service, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);
    const PageInfo &info = PageRegistry::pages().at(PageRegistry::indexOf(QStringLiteral("diagnostics")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(new PageHeader(info.title, info.description, this));

    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("toolTabs"));
    m_tabs->setDocumentMode(true);
    m_ping = new PingTab(service, m_tabs);
    m_trace = new TracerouteTab(service, m_tabs);
    m_dns = new DnsTab(service, m_tabs);
    m_tabs->addTab(m_ping, QStringLiteral("Ping"));
    m_tabs->addTab(m_trace, QStringLiteral("Traceroute"));
    m_tabs->addTab(m_dns, QStringLiteral("DNS lookup"));
    m_port = new PortTab(service, m_tabs);
    m_tabs->addTab(m_port, QStringLiteral("Port check"));
    layout->addWidget(m_tabs, 1);
}
