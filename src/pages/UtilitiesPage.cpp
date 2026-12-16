#include "pages/UtilitiesPage.h"

#include "app/PageRegistry.h"
#include "models/DiffModel.h"
#include "ui/Motion.h"
#include "widgets/ToggleSwitch.h"
#include "ui/Theme.h"
#include "widgets/MonoLabel.h"
#include "widgets/PageHeader.h"
#include "widgets/SubnetPanel.h"
#include "widgets/TableStyle.h"

#include <QCalendarWidget>
#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QMimeData>
#include <QProgressBar>
#include <QUrl>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QTabWidget>
#include <QTableView>
#include <QTextCharFormat>
#include <QTimeZone>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

const QLocale kEnglish(QLocale::English, QLocale::UnitedKingdom); // like the rest of the interface

QPushButton *secondary(const QString &text, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setProperty("variant", QStringLiteral("secondary"));
    return b;
}

QLabel *note(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QStringLiteral("sectionNote"));
    l->setWordWrap(true);
    return l;
}

// Memory and disks in binary units, as free -h and df -h show them.
QString bytes(qint64 n) { return kEnglish.formattedDataSize(n, 1, QLocale::DataSizeIecFormat); }

QString orUnavailable(const QString &text) { return text.isEmpty() ? QStringLiteral("Unavailable") : text; }

QString duration(qint64 s)
{
    const auto unit = [](qint64 n, const char *name) {
        return QStringLiteral("%1 %2%3").arg(n).arg(QLatin1String(name), n == 1 ? QString() : QStringLiteral("s"));
    };
    if (s < 60)
        return unit(s, "second");
    if (s < 3600)
        return unit(s / 60, "minute");
    if (s < 86400)
        return unit(s / 3600, "hour") + QStringLiteral(", ") + unit(s % 3600 / 60, "minute");
    return unit(s / 86400, "day") + QStringLiteral(", ") + unit(s % 86400 / 3600, "hour");
}

} // namespace

static QStringList droppedFiles(const QMimeData *data)
{
    QStringList files;
    for (const QUrl &url : data->urls()) {
        if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile())
            files << QDir::toNativeSeparators(url.toLocalFile());
    }
    return files;
}

UtilitiesPage::UtilitiesPage(UtilitiesService *service, QWidget *parent)
    : QWidget(parent)
    , m_service(service)
    , m_clock(new QTimer(this))
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);
    const PageInfo &info = PageRegistry::pages().at(PageRegistry::indexOf(QStringLiteral("utilities")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(new PageHeader(info.title, info.description, this));
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("toolTabs"));
    m_tabs->addTab(buildCalendarTab(), QStringLiteral("Calendar and clock"));
    m_tabs->addTab(buildSystemTab(), QStringLiteral("System information"));
    m_tabs->addTab(buildCompareTab(), QStringLiteral("Compare files"));
    m_subnet = new SubnetPanel;
    m_tabs->addTab(m_subnet, QStringLiteral("Subnet calculator"));
    layout->addWidget(m_tabs, 1);

    setAcceptDrops(true);
    m_clock->setSingleShot(true);
    m_clock->setTimerType(Qt::PreciseTimer);
    connect(m_clock, &QTimer::timeout, this, &UtilitiesPage::tick);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (index == 1 && !m_systemAsked)
            refreshSystem();
    });
    showTime(QDateTime::currentDateTime());

    if (!m_service) {
        m_refresh->setEnabled(false);
        m_compare->setEnabled(false);
        m_systemStatus->setText(QStringLiteral("This window has no connection to WSL."));
        return;
    }
    connect(m_service, &UtilitiesService::systemInfoReady, this, &UtilitiesPage::showSystemInfo);
    connect(m_service, &UtilitiesService::systemInfoFailed, this, &UtilitiesPage::showSystemInfoFailure);
    connect(m_service, &UtilitiesService::compared, this, &UtilitiesPage::showComparison);
    connect(m_service, &UtilitiesService::compareFailed, this, &UtilitiesPage::showCompareFailure);
}

void UtilitiesPage::dragEnterEvent(QDragEnterEvent *event)
{
    if (m_tabs->currentIndex() == 2 && !droppedFiles(event->mimeData()).isEmpty())
        event->acceptProposedAction();
}

void UtilitiesPage::dropEvent(QDropEvent *event)
{
    const QStringList files = droppedFiles(event->mimeData());
    if (m_tabs->currentIndex() != 2 || files.isEmpty())
        return;
    event->acceptProposedAction();
    if (files.size() >= 2) {
        m_fileA->setText(files.at(0));
        m_fileB->setText(files.at(1));
    } else { // one file: the first empty field, otherwise file B
        (m_fileA->text().isEmpty() ? m_fileA : m_fileB)->setText(files.first());
    }
    if (m_compare->isEnabled() && !m_fileA->text().isEmpty() && !m_fileB->text().isEmpty())
        compare();
}

// ---- Calendar and clock ------------------------------------------------------------------

QWidget *UtilitiesPage::buildCalendarTab()
{
    auto *tab = new QWidget;
    auto *l = new QVBoxLayout(tab);
    l->setContentsMargins(32, 18, 32, 18);
    l->setSpacing(6);
    m_time = new QLabel(tab);
    m_time->setFont(Theme::uiFont(30, QFont::DemiBold));
    m_time->setAccessibleName(QStringLiteral("Current time"));
    m_date = new QLabel(tab);
    m_date->setObjectName(QStringLiteral("stateTitle"));
    m_zone = note({}, tab);
    l->addWidget(m_time);
    l->addWidget(m_date);
    l->addWidget(m_zone);
    l->addSpacing(8);
    m_calendar = new QCalendarWidget(tab);
    m_calendar->setLocale(kEnglish);
    m_calendar->setFirstDayOfWeek(QLocale::system().firstDayOfWeek());
    m_calendar->setVerticalHeaderFormat(QCalendarWidget::ISOWeekNumbers);
    m_calendar->setMaximumSize(560, 360);
    const auto colour = [this] {
        QTextCharFormat quiet; // column of week numbers and row of weekdays
        quiet.setForeground(Theme::colors().muted);
        quiet.setBackground(Theme::colors().sheet);
        quiet.setFontPointSize(9);
        m_calendar->setHeaderTextFormat(quiet);
        QTextCharFormat weekend;
        weekend.setForeground(Theme::colors().muted);
        m_calendar->setWeekdayTextFormat(Qt::Saturday, weekend);
        m_calendar->setWeekdayTextFormat(Qt::Sunday, weekend);
    };
    colour();
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this, colour] {
        colour();
        m_calendar->setDateTextFormat(m_today, {});
        m_today = {}; // today's mark is made anew
        showTime(QDateTime::currentDateTime());
    });
    for (const auto &[button, name] : {std::pair{"qt_calendar_prevmonth", "left"}, std::pair{"qt_calendar_nextmonth", "right"}}) {
        if (auto *b = m_calendar->findChild<QToolButton *>(QLatin1String(button)))
            b->setIcon(Theme::icon(QLatin1String(name), &Theme::Palette::ink2));
    }
    l->addWidget(m_calendar, 1);
    l->addStretch(0);
    auto *row = new QHBoxLayout;
    auto *today = secondary(QStringLiteral("Go to today"), tab);
    today->setObjectName(QStringLiteral("goToday"));
    connect(today, &QPushButton::clicked, this, [this] { m_calendar->setSelectedDate(QDate::currentDate()); m_calendar->showToday(); });
    row->addWidget(today);
    row->addStretch(1);
    l->addLayout(row);
    return tab;
}

void UtilitiesPage::showTime(const QDateTime &now)
{
    m_time->setText(now.toString(QStringLiteral("HH:mm:ss")));
    m_date->setText(QStringLiteral("%1 \u00b7 week %2").arg(kEnglish.toString(now.date(), QStringLiteral("dddd, d MMMM yyyy"))).arg(now.date().weekNumber()));
    m_zone->setText(QStringLiteral("This PC's clock \u00b7 %1 \u00b7 UTC %2")
                        .arg(now.timeZone().displayName(now, QTimeZone::OffsetName), now.toUTC().toString(QStringLiteral("HH:mm:ss"))));
    if (m_today == now.date())
        return;
    // The day has changed (or the page is new): move the highlight.
    m_calendar->setDateTextFormat(m_today, {});
    m_today = now.date();
    QTextCharFormat f;
    f.setFontWeight(QFont::Bold);
    f.setBackground(Theme::colors().accent);
    f.setForeground(Theme::colors().onAccent);
    f.setToolTip(QStringLiteral("Today"));
    m_calendar->setDateTextFormat(m_today, f);
}

void UtilitiesPage::tick()
{
    const QDateTime now = QDateTime::currentDateTime();
    showTime(now);
    m_clock->start(1000 - now.time().msec() + 5); // just after the next full second
}

void UtilitiesPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    tick();
}

void UtilitiesPage::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    m_clock->stop();
}

QString UtilitiesPage::timeText() const { return m_time->text(); }

// ---- System information ---------------------------------------------------------------------

QWidget *UtilitiesPage::buildSystemTab()
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *tab = new QWidget;
    tab->setObjectName(QStringLiteral("pageScrollContents"));
    scroll->setWidget(tab);
    auto *l = new QVBoxLayout(tab);
    l->setContentsMargins(32, 18, 32, 18);
    l->setSpacing(10);
    auto *row = new QHBoxLayout;
    m_refresh = secondary(QStringLiteral("Read again"), tab);
    connect(m_refresh, &QPushButton::clicked, this, &UtilitiesPage::refreshSystem);
    m_systemStatus = note(QStringLiteral("Not read yet."), tab);
    row->addWidget(m_refresh);
    row->addWidget(m_systemStatus, 1);
    l->addLayout(row);
    m_systemGrid = new QGridLayout;
    m_systemGrid->setHorizontalSpacing(24);
    m_systemGrid->setVerticalSpacing(8);
    m_systemGrid->setColumnStretch(1, 1);
    l->addLayout(m_systemGrid);
    l->addWidget(note(QStringLiteral("These values describe Ubuntu in WSL, a virtual machine on this PC. Its memory is the share "
                                     "Windows allows WSL to use, and its uptime starts when WSL starts. Ubuntu's disk grows as "
                                     "needed, so its total can be larger than the free space on drive C:."), tab));
    l->addStretch(1);
    return scroll;
}

void UtilitiesPage::refreshSystem()
{
    if (!m_service)
        return;
    m_systemAsked = true;
    m_refresh->setEnabled(false);
    Motion::setBusy(m_refresh, true);
    m_systemStatus->setText(QStringLiteral("Reading\u2026"));
    m_service->readSystemInfo();
}

void UtilitiesPage::showSystemInfo(const SystemInfo &s)
{
    m_info = s;
    while (QLayoutItem *item = m_systemGrid->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const auto add = [this](const QString &key, const QString &value) {
        const int row = m_systemGrid->rowCount();
        auto *k = new QLabel(key);
        k->setObjectName(QStringLiteral("methodKey"));
        auto *v = new MonoLabel;
        v->setText(value);
        v->setObjectName(QStringLiteral("systemValue"));
        v->setProperty("key", key);
        v->setWordWrap(true);
        v->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_systemGrid->addWidget(k, row, 0, Qt::AlignTop);
        m_systemGrid->addWidget(v, row, 1);
    };
    // How full something is, drawn under its figures.
    const auto bar = [this](std::optional<qint64> used, std::optional<qint64> total) {
        if (!used || !total || *total <= 0)
            return;
        auto *b = new QProgressBar;
        b->setObjectName(QStringLiteral("usageBar"));
        b->setTextVisible(false);
        b->setRange(0, 1000);
        b->setValue(int(1000.0 * *used / *total));
        b->setFixedWidth(420);
        b->setAccessibleName(QStringLiteral("%1 % used").arg(100.0 * *used / *total, 0, 'f', 0));
        b->setToolTip(b->accessibleName());
        m_systemGrid->addWidget(b, m_systemGrid->rowCount(), 1, Qt::AlignLeft);
    };
    const auto share = [](std::optional<qint64> used, std::optional<qint64> total, std::optional<qint64> available) {
        if (!used || !total)
            return QStringLiteral("Unavailable");
        QString t = QStringLiteral("%1 used of %2").arg(bytes(*used), bytes(*total));
        if (available)
            t += QStringLiteral(", %1 available").arg(bytes(*available));
        return t;
    };
    add(QStringLiteral("Operating system"), orUnavailable(s.os));
    add(QStringLiteral("Kernel"), orUnavailable(s.kernel));
    add(QStringLiteral("Hostname"), orUnavailable(s.hostname));
    add(QStringLiteral("Processor"), orUnavailable(s.cpuModel));
    QStringList cpu;
    if (s.cores)
        cpu << QStringLiteral("%1 cores").arg(*s.cores);
    if (s.logicalCpus)
        cpu << QStringLiteral("%1 logical processors").arg(*s.logicalCpus);
    if (!s.architecture.isEmpty())
        cpu << s.architecture;
    add(QStringLiteral("Processor details"), orUnavailable(cpu.join(QStringLiteral(", "))));
    add(QStringLiteral("Memory"), share(s.memoryUsed, s.memoryTotal, s.memoryAvailable));
    bar(s.memoryUsed, s.memoryTotal);
    add(QStringLiteral("Swap"), share(s.swapUsed, s.swapTotal, std::nullopt));
    if (s.disks.isEmpty())
        add(QStringLiteral("Disk"), QStringLiteral("Unavailable"));
    for (const SystemInfo::Disk &d : s.disks) {
        add(d.path == QLatin1String("/") ? QStringLiteral("Disk of Ubuntu (/)") : QStringLiteral("Drive C: (%1)").arg(d.path),
            share(d.used, d.total, d.available));
        bar(d.used, d.total);
    }
    add(QStringLiteral("Uptime"), s.uptimeSeconds ? QStringLiteral("%1, since %2").arg(duration(*s.uptimeSeconds), orUnavailable(s.upSince))
                                                  : QStringLiteral("Unavailable"));

    m_refresh->setEnabled(m_service != nullptr);
    Motion::setBusy(m_refresh, false);
    QString status = QStringLiteral("Read at %1").arg(s.collectedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss")));
    if (!s.notes.isEmpty())
        status += QStringLiteral(" \u00b7 ") + s.notes.join(QStringLiteral("; "));
    m_systemStatus->setText(status);
    m_systemStatus->setToolTip(s.sources.join(QLatin1Char('\n')));
}

void UtilitiesPage::showSystemInfoFailure(const ScriptResult &result)
{
    m_refresh->setEnabled(m_service != nullptr);
    Motion::setBusy(m_refresh, false);
    m_systemAsked = false; // try again when the tab is opened next time
    m_systemStatus->setText(m_systemGrid->count() > 0
                                ? QStringLiteral("Reading failed, the values below are old: %1").arg(result.message)
                                : QStringLiteral("Reading failed: %1").arg(result.message));
}

QString UtilitiesPage::systemValue(const QString &key) const
{
    for (const QLabel *l : findChildren<QLabel *>(QStringLiteral("systemValue"))) {
        if (l->property("key").toString() == key)
            return l->text();
    }
    return {};
}
QString UtilitiesPage::systemStatus() const { return m_systemStatus->text(); }

// ---- Compare files ------------------------------------------------------------------------------

QWidget *UtilitiesPage::buildCompareTab()
{
    auto *tab = new QWidget;
    auto *l = new QVBoxLayout(tab);
    l->setContentsMargins(32, 18, 32, 18);
    l->setSpacing(8);
    auto *files = new QGridLayout;
    files->setHorizontalSpacing(8);
    files->setVerticalSpacing(8);
    files->setColumnStretch(1, 1);
    const auto fileRow = [&](int row, const QString &name) {
        auto *label = new QLabel(name, tab);
        label->setObjectName(QStringLiteral("legendText"));
        auto *edit = new QLineEdit(tab);
        edit->setPlaceholderText(QStringLiteral("Full path, for example C:\\Users\\you\\notes.txt"));
        edit->setAccessibleName(name);
        edit->setAcceptDrops(false); // the page takes dropped files, see dropEvent()
        label->setBuddy(edit);
        auto *browse = secondary(QStringLiteral("Choose\u2026"), tab);
        browse->setAccessibleName(QStringLiteral("Choose %1").arg(name));
        files->addWidget(label, row, 0);
        files->addWidget(edit, row, 1);
        files->addWidget(browse, row, 2);
        connect(browse, &QPushButton::clicked, this, [this, edit, name] {
            const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Choose %1").arg(name), edit->text());
            if (!file.isEmpty())
                edit->setText(QDir::toNativeSeparators(file));
        });
        connect(edit, &QLineEdit::returnPressed, this, &UtilitiesPage::compare);
        return edit;
    };
    m_fileA = fileRow(0, QStringLiteral("File A"));
    m_fileB = fileRow(1, QStringLiteral("File B"));
    l->addLayout(files);

    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    m_compare = new QPushButton(QStringLiteral("Compare"), tab);
    m_next = secondary(QStringLiteral("Next difference"), tab);
    m_next->setObjectName(QStringLiteral("nextDifference"));
    m_next->setEnabled(false);
    m_only = new ToggleSwitch(QStringLiteral("Only differences"), tab);
    row->addWidget(m_compare);
    row->addWidget(m_next);
    row->addWidget(m_only);
    row->addStretch(1);
    l->addLayout(row);
    m_compareStatus = new QLabel(QStringLiteral("Choose two files. They are only read, never changed."), tab);
    m_compareStatus->setObjectName(QStringLiteral("simResult"));
    m_compareStatus->setWordWrap(true);
    m_compareStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    l->addWidget(m_compareStatus);
    l->addWidget(note(QStringLiteral("~ modified     \u2212 removed (only in A)     + added (only in B)"), tab));

    m_model = new DiffModel(this);
    m_table = new QTableView(tab);
    m_table->setModel(m_model);
    m_table->setAccessibleName(QStringLiteral("File comparison"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    TableStyle::apply(m_table, 24);
    QHeaderView *h = m_table->horizontalHeader();
    h->setHighlightSections(false);
    h->setMinimumSectionSize(30);
    h->setSectionResizeMode(DiffModel::TextA, QHeaderView::Stretch);
    h->setSectionResizeMode(DiffModel::TextB, QHeaderView::Stretch);
    m_table->setColumnWidth(DiffModel::LineA, 66);
    m_table->setColumnWidth(DiffModel::Mark, 34);
    m_table->setColumnWidth(DiffModel::LineB, 66);
    l->addWidget(m_table, 1);

    connect(m_compare, &QPushButton::clicked, this, &UtilitiesPage::compare);
    connect(m_only, &QCheckBox::toggled, this, [this](bool on) { m_model->setOnlyDifferences(on); });
    connect(m_next, &QPushButton::clicked, this, [this] {
        const int row = m_model->nextDifference(m_table->currentIndex().row());
        if (row >= 0) {
            m_table->selectRow(row);
            m_table->scrollTo(m_model->index(row, 0), QAbstractItemView::PositionAtCenter);
        }
    });
    return tab;
}

void UtilitiesPage::setCompareStatus(const QString &text, bool isProblem)
{
    m_compareStatus->setText(text);
    m_compareStatus->setProperty("problem", isProblem);
    m_compareStatus->style()->unpolish(m_compareStatus);
    m_compareStatus->style()->polish(m_compareStatus);
}

void UtilitiesPage::compare()
{
    if (!m_service || !m_compare->isEnabled())
        return;
    // "Copy as path" in Windows Explorer puts quotation marks around the path.
    const auto clean = [](const QLineEdit *e) {
        QString t = e->text().trimmed();
        if (t.size() > 1 && t.startsWith(QLatin1Char('"')) && t.endsWith(QLatin1Char('"')))
            t = t.mid(1, t.size() - 2);
        return t;
    };
    const QString a = clean(m_fileA);
    const QString b = clean(m_fileB);
    m_model->setRows({}); // the old result belongs to other files
    m_next->setEnabled(false);
    if (a.isEmpty() || b.isEmpty()) {
        setCompareStatus(QStringLiteral("Choose both files first."), true);
        return;
    }
    m_compare->setEnabled(false);
    Motion::setBusy(m_compare, true);
    setCompareStatus(QStringLiteral("Comparing\u2026"), false);
    m_service->compare(a, b);
}

void UtilitiesPage::showComparison(const FileComparison &c)
{
    m_compare->setEnabled(m_service != nullptr);
    Motion::setBusy(m_compare, false);
    m_model->setRows(c.rows);
    m_next->setEnabled(c.modified + c.removed + c.added > 0);

    const QString sizes = QStringLiteral("A has %1 bytes, B has %2 bytes").arg(kEnglish.toString(c.sizeA), kEnglish.toString(c.sizeB));
    const QString first = c.firstDifferenceByte
                              ? QStringLiteral("the first difference is at byte %1").arg(kEnglish.toString(*c.firstDifferenceByte))
                              : QString();
    if (c.identical)
        setCompareStatus(QStringLiteral("The files are identical (%1 bytes).").arg(kEnglish.toString(c.sizeA)), false);
    else if (c.kind == FileComparison::Kind::Binary)
        setCompareStatus(QStringLiteral("The files differ: %1; %2. They are not text, so no lines are shown.").arg(first, sizes), false);
    else if (c.kind == FileComparison::Kind::TooLarge)
        setCompareStatus(QStringLiteral("The files differ: %1; %2. Lines are shown for files up to 2 MB.").arg(first, sizes), false);
    else if (c.onlyLineEndings)
        setCompareStatus(QStringLiteral("The text is the same. Only the line endings differ: Windows (CRLF) against Unix (LF)."), false);
    else if (c.modified + c.removed + c.added == 0)
        setCompareStatus(QStringLiteral("The lines are the same, but the files differ: %1. Usually one lacks the last line break.").arg(first), false);
    else
        setCompareStatus(QStringLiteral("%1 modified, %2 removed, %3 added; %4.").arg(c.modified).arg(c.removed).arg(c.added).arg(first), false);
}

void UtilitiesPage::showCompareFailure(const ScriptResult &result)
{
    m_compare->setEnabled(m_service != nullptr);
    Motion::setBusy(m_compare, false);
    setCompareStatus(QStringLiteral("The files were not compared: %1").arg(result.message), true);
}

QString UtilitiesPage::compareStatus() const { return m_compareStatus->text(); }
