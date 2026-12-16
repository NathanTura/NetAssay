#include "pages/ReportsPage.h"

#include "app/PageRegistry.h"
#include "core/AppSettings.h"
#include "services/BackendContext.h"
#include "services/ConnectionsService.h"
#include "services/DiagnosticsService.h"
#include "services/NetworkService.h"
#include "services/SessionRecord.h"
#include "services/UtilitiesService.h"
#include "ui/Motion.h"
#include "widgets/ToggleSwitch.h"
#include "ui/Theme.h"
#include "widgets/PageHeader.h"

#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

ReportsPage::ReportsPage(BackendContext *backend, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_update(new QTimer(this))
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);
    const PageInfo &info = PageRegistry::pages().at(PageRegistry::indexOf(QStringLiteral("reports")));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(new PageHeader(info.title, info.description, this));

    auto *body = new QVBoxLayout;
    body->setContentsMargins(32, 14, 32, 16);
    body->setSpacing(8);
    layout->addLayout(body, 1);
    auto *row = new QHBoxLayout;
    row->setSpacing(6);
    const auto button = [this, row](const QString &text, const QString &tip) {
        auto *b = new QPushButton(text, this);
        b->setProperty("variant", QStringLiteral("secondary"));
        b->setProperty("density", QStringLiteral("compact"));
        b->setToolTip(tip);
        row->addWidget(b);
        return b;
    };
    m_collect = button(QStringLiteral("Measure again"),
                       QStringLiteral("Reads system, network and ports, and pings the target of the Dashboard once. It does not run a speed test"));
    for (const auto &[name, format] : {std::pair{"Save TXT…", Format::Text}, std::pair{"Save JSON…", Format::Json},
                                       std::pair{"Save HTML…", Format::Html}, std::pair{"Save PDF…", Format::Pdf}}) {
        QPushButton *b = button(QString::fromUtf8(name), QStringLiteral("Save the report shown below"));
        connect(b, &QPushButton::clicked, this, [this, format, b] {
            if (save(format))
                Motion::confirm(b);
        });
        m_saveButtons << b;
    }
    m_open = button(QStringLiteral("Open saved"), {});
    m_open->setEnabled(false);
    row->addStretch(1);
    body->addLayout(row);

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("sectionNote"));
    m_status->setWordWrap(true);
    body->addWidget(m_status);
    auto *privacy = new QLabel(QStringLiteral("A report contains addresses, MAC addresses, the hostname and program names. Check it "
                                              "before you share it."), this);
    privacy->setObjectName(QStringLiteral("sectionNote"));
    privacy->setWordWrap(true);
    auto *privacyRow = new QHBoxLayout;
    privacyRow->addWidget(privacy, 1);
    m_hide = new ToggleSwitch(QStringLiteral("Leave out MAC addresses and hostname"), this);
    privacyRow->addWidget(m_hide);
    body->addLayout(privacyRow);
    m_preview = new QPlainTextEdit(this);
    m_preview->setReadOnly(true);
    m_preview->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_preview->setFont(Theme::monoFont(12));
    m_preview->setAccessibleName(QStringLiteral("Preview of the report"));
    body->addWidget(m_preview, 1);

    connect(m_open, &QPushButton::clicked, this, [this] {
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(m_savedFile)))
            m_status->setText(QStringLiteral("Windows has no program for this file. It is saved at %1").arg(QDir::toNativeSeparators(m_savedFile)));
    });
    if (!m_backend) {
        m_collect->setEnabled(false);
        m_hide->setEnabled(false);
        for (QPushButton *b : std::as_const(m_saveButtons))
            b->setEnabled(false);
        m_status->setText(QStringLiteral("This window has no connection to WSL, so there is nothing to report."));
        return;
    }
    connect(m_collect, &QPushButton::clicked, this, &ReportsPage::collect);
    connect(m_hide, &QCheckBox::toggled, this, &ReportsPage::rebuild);
    // Several results often arrive together: update the preview once for all of them.
    m_update->setSingleShot(true);
    m_update->setInterval(150);
    connect(m_update, &QTimer::timeout, this, [this] {
        if (isVisible())
            rebuild();
    });
    connect(m_backend->record(), &SessionRecord::changed, m_update, qOverload<>(&QTimer::start));
}

void ReportsPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_backend)
        rebuild();
}

void ReportsPage::rebuild()
{
    const Report report = Report::build(*m_backend->record(), QDateTime::currentDateTimeUtc());
    showReport(m_hide->isChecked() ? report.withoutIdentity() : report);
}

void ReportsPage::showReport(const Report &report)
{
    m_report = report;
    const int position = m_preview->verticalScrollBar()->value();
    m_preview->setPlainText(report.toText());
    m_preview->verticalScrollBar()->setValue(position);

    QStringList missing;
    for (const ReportSection &s : report.sections) {
        if (s.state == MeasurementState::NotTested)
            missing << s.title;
    }
    const auto total = report.sections.size();
    m_status->setText(missing.isEmpty() ? QStringLiteral("All %1 sections have results.").arg(total)
                                        : QStringLiteral("%1 of %2 sections have results. Not tested: %3.")
                                              .arg(total - missing.size()).arg(total).arg(missing.join(QStringLiteral(", "))));
    for (QPushButton *b : std::as_const(m_saveButtons))
        b->setEnabled(true);
}

void ReportsPage::collect()
{
    m_status->setText(QStringLiteral("Measuring…"));
    m_backend->utilities()->readSystemInfo();
    m_backend->network()->refresh();
    m_backend->connections()->refresh();
    m_collect->setEnabled(false);
    Motion::setBusy(m_collect, true);
    // The ping ends last; its result reaches the report through the session record.
    m_backend->diagnostics()->ping(AppSettings::pingTarget(), 4, [this](const ScriptResult &) {
        m_collect->setEnabled(true);
        Motion::setBusy(m_collect, false);
        rebuild();
    });
}

QString ReportsPage::saveTo(const QString &file, Format format) const
{
    const QByteArray bytes = format == Format::Text   ? m_report.toText().toUtf8()
                             : format == Format::Json ? m_report.toJson()
                             : format == Format::Pdf  ? m_report.toPdf()
                                                      : m_report.toHtml().toUtf8();
    QSaveFile out(file); // replaces an existing file only when everything was written
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit())
        return QStringLiteral("The report could not be saved: %1").arg(out.errorString());
    return {};
}

bool ReportsPage::save(Format format)
{
    const QString extension = format == Format::Text ? QStringLiteral("txt") : format == Format::Json ? QStringLiteral("json")
                              : format == Format::Pdf ? QStringLiteral("pdf") : QStringLiteral("html");
    const QString name = QStringLiteral("network-report-%1.%2").arg(m_report.createdAt.toLocalTime().toString(QStringLiteral("yyyyMMdd-HHmm")), extension);
    const QString folder = m_savedFile.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                                                 : QFileInfo(m_savedFile).absolutePath();
    const QString file = QFileDialog::getSaveFileName(this, QStringLiteral("Save the report"), QDir(folder).filePath(name),
                                                      QStringLiteral("%1 file (*.%2)").arg(extension.toUpper(), extension));
    if (file.isEmpty())
        return false;
    const QString problem = saveTo(file, format);
    if (!problem.isEmpty()) {
        m_status->setText(problem);
        return false;
    }
    m_savedFile = file;
    m_open->setEnabled(true);
    m_status->setText(QStringLiteral("Saved to %1").arg(QDir::toNativeSeparators(file)));
    return true;
}

QString ReportsPage::previewText() const { return m_preview->toPlainText(); }
QString ReportsPage::statusText() const { return m_status->text(); }
