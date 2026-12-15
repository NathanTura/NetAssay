#include "pages/SpeedTestPage.h"

#include "app/PageRegistry.h"
#include "ui/Theme.h"
#include "widgets/PageHeader.h"
#include "widgets/TableStyle.h"
#include "widgets/StatePanel.h"
#include "widgets/StatusStamp.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

constexpr int kRowHeight = 36;
constexpr double kSteadySeconds = 3.0; // TCP is still speeding up in shorter transfers

QString mb(qint64 bytes)
{
    return QStringLiteral("%1 MB").arg(bytes / 1e6, 0, 'f', 1);
}

QString mbps(double v)
{
    return QStringLiteral("%1 Mbps").arg(v, 0, 'f', v < 10 ? 2 : 1);
}

QLabel *label(const char *objectName, QWidget *parent, const QString &text = {}, bool wrap = true)
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QLatin1String(objectName));
    l->setWordWrap(wrap);
    return l;
}

} // namespace

SpeedTestPage::SpeedTestPage(SpeedTestService *service, QWidget *parent)
    : QWidget(parent)
    , m_service(service)
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);
    const PageInfo &info = PageRegistry::pages().at(PageRegistry::indexOf(QStringLiteral("speedtest")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *header = new PageHeader(info.title, info.description, this);
    m_run = header->addAction(QStringLiteral("Run test"), QStringLiteral("Run backend/speedtest/speedtest.sh"));
    layout->addWidget(header);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *contents = new QWidget;
    contents->setObjectName(QStringLiteral("pageScrollContents"));
    scroll->setWidget(contents);
    layout->addWidget(scroll, 1);
    auto *b = new QVBoxLayout(contents);
    b->setContentsMargins(32, 18, 32, 28);
    b->setSpacing(0);

    // Options and what they cost.
    auto *options = new QHBoxLayout;
    options->setSpacing(10);
    options->addWidget(label("methodKey", contents, QStringLiteral("Data limit each way"), false));
    m_limit = new QSpinBox(contents);
    m_limit->setRange(SpeedTestService::kMinMb, SpeedTestService::kMaxMb);
    m_limit->setValue(25);
    m_limit->setSuffix(QStringLiteral(" MB"));
    m_limit->setAccessibleName(QStringLiteral("Data limit per direction in megabytes"));
    options->addWidget(m_limit);
    options->addSpacing(14);
    options->addWidget(label("methodKey", contents, QStringLiteral("Aim for"), false));
    m_seconds = new QSpinBox(contents);
    m_seconds->setRange(SpeedTestService::kMinSeconds, SpeedTestService::kMaxSeconds);
    m_seconds->setValue(8);
    m_seconds->setSuffix(QStringLiteral(" s each"));
    m_seconds->setAccessibleName(QStringLiteral("Target seconds per direction"));
    options->addWidget(m_seconds);
    options->addStretch(1);
    b->addLayout(options);
    b->addSpacing(8);
    m_dataNote = label("sectionNote", contents);
    b->addWidget(m_dataNote);
    b->addSpacing(18);

    // Progress while running.
    m_progressBox = new QWidget(contents);
    auto *pl = new QVBoxLayout(m_progressBox);
    pl->setContentsMargins(0, 0, 0, 18);
    pl->setSpacing(8);
    m_progressLabel = label("methodTitle", m_progressBox);
    m_bar = new QProgressBar(m_progressBox);
    m_bar->setTextVisible(false);
    m_bar->setAccessibleName(QStringLiteral("Transfer progress"));
    pl->addWidget(m_progressLabel);
    pl->addWidget(m_bar);
    m_progressBox->hide();
    b->addWidget(m_progressBox);

    m_state = new StatePanel(StatePanel::Kind::Empty, contents);
    m_state->setTitle(QStringLiteral("Not tested"));
    m_state->setBody(QStringLiteral("Press Run test. It only runs when you ask, because it uses internet data."));
    b->addWidget(m_state);

    // Latest result.
    m_result = new QWidget(contents);
    auto *rl = new QVBoxLayout(m_result);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(12);
    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(12);
    m_stamp = new StatusStamp(MeasurementState::NotTested, m_result);
    m_resultTitle = label("methodTitle", m_result);
    titleRow->addWidget(m_stamp);
    titleRow->addWidget(m_resultTitle, 1);
    rl->addLayout(titleRow);
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(2, 1);
    auto addRow = [&](int row, const QString &name, QLabel *&value, QLabel *&detail) {
        value = label("methodTitle", m_result, {}, false);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        detail = label("methodText", m_result);
        grid->addWidget(label("methodKey", m_result, name, false), row, 0, Qt::AlignVCenter);
        grid->addWidget(value, row, 1, Qt::AlignVCenter);
        grid->addWidget(detail, row, 2, Qt::AlignVCenter);
    };
    addRow(0, QStringLiteral("Download"), m_down, m_downDetail);
    addRow(1, QStringLiteral("Upload"), m_up, m_upDetail);
    addRow(2, QStringLiteral("Latency"), m_latency, m_latencyDetail);
    rl->addLayout(grid);
    m_provenance = label("recordFoot", m_result);
    rl->addWidget(m_provenance);
    m_result->hide();
    b->addWidget(m_result);
    b->addSpacing(22);

    // History.
    auto *historyRow = new QHBoxLayout;
    m_historyTitle = label("sectionTitle", contents);
    m_clear = new QPushButton(QStringLiteral("Clear history"), contents);
    m_clear->setProperty("variant", QStringLiteral("secondary"));
    historyRow->addWidget(m_historyTitle, 1);
    historyRow->addWidget(m_clear);
    b->addLayout(historyRow);
    b->addSpacing(8);
    m_history = new QTableWidget(0, 6, contents);
    m_history->setHorizontalHeaderLabels({QStringLiteral("When"), QStringLiteral("Download"),
                                          QStringLiteral("Upload"), QStringLiteral("Latency"),
                                          QStringLiteral("Data used"), QStringLiteral("Server")});
    m_history->setAccessibleName(QStringLiteral("Speed test history"));
    m_history->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_history->setSelectionBehavior(QAbstractItemView::SelectRows);
    TableStyle::apply(m_history, kRowHeight);
    m_history->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_history->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QHeaderView *h = m_history->horizontalHeader();
    h->setHighlightSections(false);
    h->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    h->setSectionResizeMode(QHeaderView::ResizeToContents);
    h->setStretchLastSection(true);
    b->addWidget(m_history);
    b->addSpacing(22);

    // Method and limits, always visible.
    auto *howTitle = label("sectionTitle", contents, QStringLiteral("How it works and what it cannot tell you"));
    b->addWidget(howTitle);
    b->addSpacing(8);
    auto *how = label("methodText", contents,
                      QStringLiteral(
                          "A small transfer estimates your speed, then one larger transfer is sized to last about the "
                          "time you chose, never above the data limit. Speed = bytes × 8 ÷ seconds ÷ "
                          "1,000,000, in megabits per second (Mbps). Download apps often show megabytes per second "
                          "(MB/s): 8 Mbps = 1 MB/s.\n\n"
                          "Latency is the median of 5 TCP connection times to the test server.\n\n"
                          "It uses one connection, so a very fast line can measure below its full speed. Other "
                          "programs and devices on the same connection lower the result. The traffic goes from Ubuntu "
                          "through Windows, and the result describes the path to this one server at this moment."));
    how->setMaximumWidth(820);
    b->addWidget(how);
    b->addStretch(1);

    connect(m_limit, &QSpinBox::valueChanged, this, &SpeedTestPage::updateDataNote);
    updateDataNote();

    if (!m_service) {
        m_run->setEnabled(false);
        m_limit->setEnabled(false);
        m_seconds->setEnabled(false);
        m_state->setKind(StatePanel::Kind::Unavailable);
        m_state->setTitle(QStringLiteral("No backend in this window"));
        m_state->setBody(QStringLiteral("This window has no connection to WSL, so no test can run."));
        rebuildHistory();
        return;
    }

    connect(m_run, &QPushButton::clicked, this, [this] {
        if (m_service->isRunning())
            m_service->stop();
        else
            m_service->start(m_limit->value(), m_seconds->value());
    });
    connect(m_service, &SpeedTestService::started, this, [this] {
        setRunning(true);
        m_progressLabel->setText(QStringLiteral("Measuring latency…"));
        m_bar->setRange(0, 0); // no byte count yet: indeterminate, not an invented percentage
    });
    connect(m_service, &SpeedTestService::latencyMeasured, this, [this](double ms) {
        m_progressLabel->setText(
            QStringLiteral("Latency %1 ms. Estimating the download speed…").arg(ms, 0, 'f', 1));
    });
    connect(m_service, &SpeedTestService::progress, this, &SpeedTestPage::showProgress);
    connect(m_service, &SpeedTestService::finished, this, &SpeedTestPage::showResult);
    connect(m_service, &SpeedTestService::failed, this, &SpeedTestPage::showFailure);
    connect(m_service, &SpeedTestService::historyChanged, this, &SpeedTestPage::rebuildHistory);
    connect(m_clear, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, QStringLiteral("Clear history"),
                                  QStringLiteral("Delete all %1 saved speed test results? This cannot be undone.")
                                      .arg(m_service->history().size()))
            == QMessageBox::Yes)
            m_service->clearHistory();
    });
    rebuildHistory();
    if (!m_service->history().isEmpty())
        showResult(m_service->history().first());
}

void SpeedTestPage::setRunning(bool running)
{
    m_run->setText(running ? QStringLiteral("Stop") : QStringLiteral("Run test"));
    m_limit->setEnabled(!running);
    m_seconds->setEnabled(!running);
    m_progressBox->setVisible(running);
    if (running) {
        m_state->hide();
        m_result->hide();
    }
}

void SpeedTestPage::updateDataNote()
{
    m_dataNote->setText(QStringLiteral("One test uses up to about %1 MB of internet data (%2 MB down, %2 MB up). "
                                       "On mobile data, choose a lower limit.")
                            .arg(2 * m_limit->value())
                            .arg(m_limit->value()));
}

void SpeedTestPage::showProgress(const SpeedProgress &p)
{
    const bool down = p.phase == QLatin1String("download");
    m_bar->setRange(0, 1000);
    m_bar->setValue(p.plannedBytes > 0 ? int(1000.0 * p.bytes / p.plannedBytes) : 0);
    m_progressLabel->setText(QStringLiteral("%1: %2 of %3")
                                 .arg(down ? QStringLiteral("Downloading") : QStringLiteral("Uploading"),
                                      mb(p.bytes), mb(p.plannedBytes)));
}

void SpeedTestPage::showResult(const SpeedTestResult &r)
{
    setRunning(false);
    m_state->hide();
    m_result->show();
    const bool old = r.time.secsTo(QDateTime::currentDateTimeUtc()) > 3600;
    m_stamp->setState(!r.complete ? MeasurementState::Failed
                                  : old ? MeasurementState::Stale : MeasurementState::Ok);
    m_resultTitle->setText((r.complete ? QStringLiteral("Measured %1") : QStringLiteral("Only partly measured, %1"))
                               .arg(r.time.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
    auto show = [&r](const std::optional<SpeedTransfer> &t, const QString &phase, QLabel *value, QLabel *detail) {
        if (!t) {
            const QString why = r.errorFor(phase);
            value->setText(QStringLiteral("Failed"));
            detail->setText(why.isEmpty() ? QStringLiteral("No figure was measured.") : why);
            return;
        }
        value->setText(mbps(t->mbps));
        detail->setText(QStringLiteral("%1 in %2 s%3")
                            .arg(mb(t->bytes))
                            .arg(t->seconds, 0, 'f', 2)
                            .arg(t->note.isEmpty() ? QString() : QStringLiteral(" · ") + t->note)
                        + (t->seconds < kSteadySeconds
                               ? QStringLiteral(". Short transfer, so only a rough figure; a higher data limit is steadier.")
                               : QString()));
    };
    show(r.download, QStringLiteral("download"), m_down, m_downDetail);
    show(r.upload, QStringLiteral("upload"), m_up, m_upDetail);
    m_latency->setText(r.latencyMs ? QStringLiteral("%1 ms").arg(*r.latencyMs, 0, 'f', 1)
                                   : QStringLiteral("Unavailable"));
    m_latencyDetail->setText(QStringLiteral("to %1").arg(r.serverText()));
    m_provenance->setText(QStringLiteral("Server %1 at %2 · measured with curl · test took %3 s · used %4")
                              .arg(r.serverText(), r.serverIp)
                              .arg(r.durationSeconds, 0, 'f', 1)
                              .arg(mb(r.dataUsedBytes)));
}

void SpeedTestPage::showFailure(const ScriptResult &result)
{
    setRunning(false);
    m_result->hide();
    m_state->show();
    const bool stopped = result.outcome == ScriptResult::Outcome::Cancelled;
    m_state->setKind(stopped ? StatePanel::Kind::Empty : StatePanel::Kind::Error);
    m_state->setTitle(stopped ? QStringLiteral("Stopped") : QStringLiteral("The test could not run"));
    m_state->setBody(stopped ? QStringLiteral("The test was stopped before it finished, so no result was recorded.")
                             : QStringLiteral("No speed is shown because none was measured."));
    m_state->setDetail(stopped ? QString() : result.message);
}

void SpeedTestPage::rebuildHistory()
{
    const QList<SpeedTestResult> history = m_service ? m_service->history() : QList<SpeedTestResult>();
    m_historyTitle->setText(QStringLiteral("History (%1 saved)").arg(history.size()));
    m_clear->setEnabled(!history.isEmpty());
    m_history->setVisible(!history.isEmpty());
    m_history->setRowCount(int(history.size()));
    const QString failed = QStringLiteral("Failed");
    for (int row = 0; row < history.size(); ++row) {
        const SpeedTestResult &r = history.at(row);
        const QStringList cells{r.time.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                                r.download ? mbps(r.download->mbps) : failed,
                                r.upload ? mbps(r.upload->mbps) : failed,
                                r.latencyMs ? QStringLiteral("%1 ms").arg(*r.latencyMs, 0, 'f', 1)
                                            : QStringLiteral("Unavailable"),
                                mb(r.dataUsedBytes),
                                r.serverText()};
        for (int c = 0; c < cells.size(); ++c) {
            auto *item = new QTableWidgetItem(cells.at(c));
            item->setFont(Theme::monoFont(13));
            if (cells.at(c) == failed)
                item->setForeground(Theme::colors().failed);
            m_history->setItem(row, c, item);
        }
    }
    m_history->setFixedHeight(m_history->horizontalHeader()->sizeHint().height()
                              + int(history.size()) * kRowHeight + 2 * m_history->frameWidth());
}

QString SpeedTestPage::downloadText() const { return m_down->text(); }
QString SpeedTestPage::uploadText() const { return m_up->text(); }
QString SpeedTestPage::uploadDetail() const { return m_upDetail->text(); }
QString SpeedTestPage::latencyText() const { return m_latency->text(); }
QString SpeedTestPage::dataNote() const { return m_dataNote->text(); }
QString SpeedTestPage::progressText() const { return m_progressLabel->text(); }
