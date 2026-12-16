#include "pages/SpeedTestPage.h"

#include "app/PageRegistry.h"
#include "widgets/HoldButton.h"
#include "ui/Theme.h"
#include "widgets/PageHeader.h"
#include "widgets/ReadingWidth.h"
#include "widgets/SpeedDial.h"
#include "widgets/SpeedHistory.h"
#include "widgets/TableStyle.h"
#include "widgets/StatePanel.h"
#include "widgets/StatusStamp.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStyle>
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

enum class Look { Measured, Nothing, Failed };
void setValue(QLabel *value, const QString &text, Look look = Look::Measured)
{
    value->setText(text);
    value->setProperty("look", look == Look::Measured ? QVariant() : QVariant(look == Look::Failed ? QStringLiteral("failed") : QStringLiteral("nothing")));
    value->style()->unpolish(value);
    value->style()->polish(value);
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

    // The dial: start, live speed, stop.
    m_run = new SpeedDial(contents);
    b->addWidget(m_run, 0, Qt::AlignHCenter);
    b->addSpacing(8);
    m_progressLabel = label("methodText", contents);
    m_progressLabel->setAlignment(Qt::AlignCenter);
    b->addWidget(m_progressLabel);
    b->addSpacing(18);

    m_state = new StatePanel(StatePanel::Kind::Empty, contents);
    m_state->setTitle(QStringLiteral("Not tested"));
    m_state->setBody(QStringLiteral("Press Go. A test only runs when you ask, because it uses internet data."));
    m_state->hide(); // the dial says it; shown for errors
    b->addWidget(m_state, 0, Qt::AlignHCenter);

    // Results, side by side.
    m_result = new QWidget(contents);
    m_result->setMaximumWidth(760);
    auto *rl = new QVBoxLayout(m_result);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(10);
    auto *columns = new QHBoxLayout;
    columns->setSpacing(24);
    const auto addColumn = [&](const QString &name, QLabel *&value, QLabel *&detail) {
        auto *column = new QVBoxLayout;
        column->setSpacing(2);
        auto *key = label("methodKey", m_result, name, false);
        value = label("speedValue", m_result, {}, false);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        detail = label("sectionNote", m_result);
        for (QLabel *l : {key, value, detail}) {
            l->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
            column->addWidget(l);
        }
        column->addStretch(1);
        columns->addLayout(column, 1);
    };
    addColumn(QStringLiteral("Download"), m_down, m_downDetail);
    addColumn(QStringLiteral("Upload"), m_up, m_upDetail);
    addColumn(QStringLiteral("Latency"), m_latency, m_latencyDetail);
    rl->addLayout(columns);
    auto *statusRow = new QHBoxLayout;
    statusRow->setSpacing(10);
    m_stamp = new StatusStamp(MeasurementState::NotTested, m_result);
    m_resultTitle = label("sectionNote", m_result, {}, false);
    statusRow->addStretch(1);
    statusRow->addWidget(m_stamp);
    statusRow->addWidget(m_resultTitle);
    statusRow->addStretch(1);
    rl->addSpacing(4);
    rl->addLayout(statusRow);
    m_provenance = label("recordFoot", m_result);
    m_provenance->setAlignment(Qt::AlignCenter);
    rl->addWidget(m_provenance);
    auto *resultRow = new QHBoxLayout;
    resultRow->addStretch(1);
    resultRow->addWidget(m_result, 20);
    resultRow->addStretch(1);
    b->addLayout(resultRow);
    b->addSpacing(20);

    // Options and what they cost.
    auto *options = new QHBoxLayout;
    options->setSpacing(10);
    options->addStretch(1);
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
    m_dataNote->setAlignment(Qt::AlignCenter);
    b->addWidget(m_dataNote);
    b->addSpacing(26);
    showNothing();

    // History.
    auto *historyRow = new QHBoxLayout;
    m_historyTitle = label("sectionTitle", contents);
    m_clear = new HoldButton(QStringLiteral("Clear history"), contents);
    m_clear->setProperty("variant", QStringLiteral("secondary"));
    historyRow->addWidget(m_historyTitle, 1);
    historyRow->addWidget(m_clear);
    b->addLayout(historyRow);
    b->addSpacing(8);
    m_chart = new SpeedHistory(contents);
    b->addWidget(m_chart);
    b->addSpacing(6);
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
    addWithReadingWidth(b, how);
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

    connect(m_run, &QAbstractButton::clicked, this, [this] {
        if (m_service->isRunning())
            m_service->stop();
        else
            m_service->start(m_limit->value(), m_seconds->value());
    });
    connect(m_service, &SpeedTestService::started, this, [this] {
        setRunning(true);
        m_progressLabel->setText(QStringLiteral("Measuring latency\u2026"));
    });
    connect(m_service, &SpeedTestService::latencyMeasured, this, [this](double ms) {
        setValue(m_latency, QStringLiteral("%1 ms").arg(ms, 0, 'f', 1));
        m_run->setMode(SpeedDial::Mode::Working, QStringLiteral("Download"));
        m_progressLabel->setText(QStringLiteral("Estimating the download speed\u2026"));
    });
    connect(m_service, &SpeedTestService::transferMeasured, this, [this](const QString &phase, const SpeedTransfer &t) {
        if (phase == QLatin1String("download")) {
            setValue(m_down, mbps(t.mbps));
            m_run->setMode(SpeedDial::Mode::Working, QStringLiteral("Upload"));
            m_progressLabel->setText(QStringLiteral("Estimating the upload speed\u2026"));
        } else {
            setValue(m_up, mbps(t.mbps));
        }
    });
    connect(m_service, &SpeedTestService::progress, this, &SpeedTestPage::showProgress);
    connect(m_service, &SpeedTestService::finished, this, &SpeedTestPage::showResult);
    connect(m_service, &SpeedTestService::failed, this, &SpeedTestPage::showFailure);
    connect(m_service, &SpeedTestService::historyChanged, this, &SpeedTestPage::rebuildHistory);
    connect(m_clear, &HoldButton::held, m_service, &SpeedTestService::clearHistory);
    connect(m_clear, &HoldButton::questionNeeded, this, [this] {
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
    m_limit->setEnabled(!running);
    m_seconds->setEnabled(!running);
    m_samples.clear();
    if (!running) {
        m_run->setMode(SpeedDial::Mode::Ready);
        m_progressLabel->setText(QStringLiteral("From Ubuntu in WSL to speed.cloudflare.com, over one connection"));
        return;
    }
    m_shown.reset();
    m_state->hide();
    m_result->show();
    m_run->setMode(SpeedDial::Mode::Working, QStringLiteral("Latency"));
    for (QLabel *value : {m_down, m_up, m_latency})
        setValue(value, QStringLiteral("\u2013"), Look::Nothing); // filled in as each part is done
    for (QLabel *detail : {m_downDetail, m_upDetail, m_latencyDetail, m_provenance})
        detail->clear();
    m_stamp->setState(MeasurementState::Pending);
    m_resultTitle->clear();
}

void SpeedTestPage::showNothing()
{
    m_shown.reset();
    for (QLabel *value : {m_down, m_up, m_latency})
        setValue(value, QStringLiteral("Not tested"), Look::Nothing);
    for (QLabel *detail : {m_downDetail, m_upDetail, m_latencyDetail, m_provenance})
        detail->clear();
    m_stamp->setState(MeasurementState::NotTested);
    m_resultTitle->clear();
    m_progressLabel->setText(QStringLiteral("From Ubuntu in WSL to speed.cloudflare.com, over one connection"));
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
    // The speed of the last 1.5 seconds, from bytes really moved.
    if (!m_samples.isEmpty() && (p.bytes < m_samples.last().first || p.elapsedMs < m_samples.last().second))
        m_samples.clear(); // the other direction has begun
    m_samples << std::pair{p.bytes, p.elapsedMs};
    while (m_samples.size() > 2 && p.elapsedMs - m_samples.at(1).second >= 1500)
        m_samples.removeFirst();
    const auto [bytes, ms] = m_samples.size() > 1 ? m_samples.first() : std::pair<qint64, qint64>{0, 0};
    m_run->setMode(SpeedDial::Mode::Transfer, down ? QStringLiteral("Download") : QStringLiteral("Upload"));
    if (p.elapsedMs > ms)
        m_run->setSpeed((p.bytes - bytes) * 8.0 / (p.elapsedMs - ms) / 1000.0);
    m_progressLabel->setText(QStringLiteral("%1: %2 of %3")
                                 .arg(down ? QStringLiteral("Downloading") : QStringLiteral("Uploading"),
                                      mb(p.bytes), mb(p.plannedBytes)));
}

void SpeedTestPage::showResult(const SpeedTestResult &r)
{
    m_shown = r;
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
            setValue(value, QStringLiteral("Failed"), Look::Failed);
            detail->setText(why.isEmpty() ? QStringLiteral("No figure was measured.") : why);
            return;
        }
        setValue(value, mbps(t->mbps));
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
    if (r.latencyMs)
        setValue(m_latency, QStringLiteral("%1 ms").arg(*r.latencyMs, 0, 'f', 1));
    else
        setValue(m_latency, QStringLiteral("Unavailable"), Look::Nothing);
    m_latencyDetail->setText(QStringLiteral("to %1").arg(r.serverText()));
    m_provenance->setText(QStringLiteral("Server %1 at %2 · measured with curl · test took %3 s · used %4")
                              .arg(r.serverText(), r.serverIp)
                              .arg(r.durationSeconds, 0, 'f', 1)
                              .arg(mb(r.dataUsedBytes)));
}

void SpeedTestPage::showFailure(const ScriptResult &result)
{
    setRunning(false);
    showNothing();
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
    m_chart->setResults(history);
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
