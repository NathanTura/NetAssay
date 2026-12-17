#include "app/MainWindow.h"

#include "core/InputValidator.h"

#include "core/AppSettings.h"

#include "app/SettingsDialog.h"

#include "app/QuickJump.h"
#include "ui_MainWindow.h"

#include "app/PageRegistry.h"
#include "core/AppInfo.h"
#include "pages/DashboardPage.h"
#include "pages/DiagnosticsPage.h"
#include "pages/MonitorPage.h"
#include "pages/ConnectionsPage.h"
#include "pages/SpeedTestPage.h"
#include "pages/PacketPage.h"
#include "assistant/AssayPanel.h"
#include "assistant/ContextCollector.h"
#include "pages/TopologyPage.h"
#include "topology/Simulations.h"
#include "pages/UtilitiesPage.h"
#include "models/MeasurementRecordModel.h"
#include "pages/ReportsPage.h"
#include "pages/NetworkPage.h"
#include "services/BackendContext.h"
#include "services/EnvironmentService.h"
#include "services/NetworkService.h"
#include "services/MonitorService.h"
#include "services/SessionRecord.h"
#include "services/DiagnosticsService.h"
#include "services/ConnectionsService.h"
#include "services/SpeedTestService.h"
#include "services/PacketService.h"
#include "core/WslRunner.h"
#include "ui/Motion.h"
#include "ui/Theme.h"
#include "widgets/Overview.h"
#include "widgets/WebsiteCheck.h"
#include "widgets/Rail.h"

#include <QPushButton>
#include <QLabel>
#include <QStatusBar>
#include <QLineEdit>
#include <QShortcut>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QSpinBox>
#include <QVBoxLayout>

MainWindow::MainWindow(BackendContext *backend, QWidget *parent)
    : QMainWindow(parent)
    , ui(std::make_unique<Ui::MainWindow>())
    , m_backend(backend)
{
    ui->setupUi(this);
    setWindowTitle(AppInfo::windowTitle());

    // Rail inside the sidebar host.
    auto *hostLayout = new QVBoxLayout(ui->sidebarHost);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    m_rail = new Rail(ui->sidebarHost);
    hostLayout->addWidget(m_rail);
    if (!m_backend)
        m_rail->setBackendStatus(QStringLiteral("wsl.exe -d Ubuntu"), QStringLiteral("No backend in this window"));

    buildNavigationAndPages();
    installShortcuts();

    // Sidebar keeps its width when the window grows; the page area takes the rest.
    ui->mainSplitter->setStretchFactor(0, 0);
    ui->mainSplitter->setStretchFactor(1, 1);
    ui->mainSplitter->setHandleWidth(1);
    ui->mainSplitter->setSizes({Rail::kDefaultWidth, width() - Rail::kDefaultWidth});

    // The status bar is for transient messages and the version;
    // the backend state lives in one place, the foot of the rail.
    auto *versionLabel = new QLabel(QStringLiteral("v%1").arg(AppInfo::version()), this);
    versionLabel->setObjectName(QStringLiteral("versionLabel"));
    statusBar()->setSizeGripEnabled(false);
    statusBar()->addPermanentWidget(versionLabel);

    m_assay = new AssayPanel([this](const QString &id) { return contextOf(id); }, ui->centralWidget);
    m_assay->hide();
    giveAssaySimulations();
    m_assayButton = new AssayButton(ui->centralWidget);
    const auto keepPlace = [this] {
        if (m_remember)
            AppSettings::setAssayPlace(m_assayPlace);
    };
    connect(m_assayButton, &AssayButton::dragged, this, &MainWindow::moveAssay);
    connect(m_assayButton, &AssayButton::dropped, this, keepPlace);
    connect(m_assay, &AssayPanel::dragStarted, this, [this] { m_assayHeldAt = m_assayButton->circle().topLeft(); });
    connect(m_assay, &AssayPanel::dragged, this, [this](const QPoint &by) { moveAssay(m_assayHeldAt + by); });
    connect(m_assay, &AssayPanel::dropped, this, keepPlace);
    connect(m_assay, &AssayPanel::sizeWanted, this, &MainWindow::placeAssay);
    connect(m_assay, &AssayPanel::sizeChosen, this, [this] {
        if (m_remember)
            AppSettings::setAssaySize(m_assay->wantedSize());
    });
    connect(m_assay, &AssayPanel::closeRequested, this, [this] { setAssayOpen(false); });
    connect(m_assayButton, &AssayButton::clicked, this, [this] { setAssayOpen(!isAssayOpen()); });
    connect(new QShortcut(QKeySequence(Qt::Key_F1), this), &QShortcut::activated, this, [this] { setAssayOpen(!isAssayOpen()); });
    connect(ui->pageStack, &QStackedWidget::currentChanged, m_assay, [this] {
        if (isAssayOpen())
            m_assay->refreshQuestions();
    });

    showPage(0);
    m_rail->navList()->setFocus(); // otherwise the first button would look chosen
    connectBackend();
}

MainWindow::~MainWindow() = default;

QStackedWidget *MainWindow::pageStack() const
{
    return ui->pageStack;
}

void MainWindow::buildNavigationAndPages()
{
    const QList<PageInfo> &pages = PageRegistry::pages();
    QString currentGroup;
    for (int i = 0; i < pages.size(); ++i) {
        const PageInfo &info = pages.at(i);
        if (info.group != currentGroup) {
            m_rail->addGroup(info.group);
            currentGroup = info.group;
        }
        const int row = m_rail->addPage(info.title, i, info.simulated, info.id); // icons are named after the page
        m_rail->navList()->item(row)->setToolTip(info.description);

        QWidget *page = nullptr;
        if (info.id == QLatin1String("dashboard")) {
            m_dashboard = new DashboardPage(ui->pageStack);
            page = m_dashboard;
        } else if (info.id == QLatin1String("network")) {
            m_network = new NetworkPage(m_backend ? m_backend->network() : nullptr, ui->pageStack);
            page = m_network;
        } else if (info.id == QLatin1String("connections")) {
            m_connections = new ConnectionsPage(m_backend ? m_backend->connections() : nullptr, ui->pageStack);
            page = m_connections;
        } else if (info.id == QLatin1String("speedtest")) {
            m_speedTest = new SpeedTestPage(m_backend ? m_backend->speedTest() : nullptr, ui->pageStack);
            page = m_speedTest;
        } else if (info.id == QLatin1String("packets")) {
            m_packets = new PacketPage(m_backend ? m_backend->packets() : nullptr, ui->pageStack);
            page = m_packets;
        } else if (info.id == QLatin1String("topology")) {
            m_topology = new TopologyPage(ui->pageStack); // simulated: gets no backend
            page = m_topology;
        } else if (info.id == QLatin1String("utilities")) {
            m_utilities = new UtilitiesPage(m_backend ? m_backend->utilities() : nullptr, ui->pageStack);
            page = m_utilities;
        } else if (info.id == QLatin1String("reports")) {
            page = new ReportsPage(m_backend, ui->pageStack);
        } else if (info.id == QLatin1String("monitor")) {
            m_monitor = new MonitorPage(m_backend ? m_backend->monitor() : nullptr, ui->pageStack);
            page = m_monitor;
        } else if (info.id == QLatin1String("diagnostics")) {
            m_diagnostics = new DiagnosticsPage(m_backend ? m_backend->diagnostics() : nullptr, ui->pageStack);
            page = m_diagnostics;
        } else {
            qFatal("No page for %s", qPrintable(info.id)); // the list and this function belong together
        }
        page->setAccessibleName(info.title);
        ui->pageStack->addWidget(page);
    }

    // Number boxes ignore the stylesheet's padding for their text.
    for (QSpinBox *box : ui->pageStack->findChildren<QSpinBox *>()) {
        if (auto *text = box->findChild<QLineEdit *>())
            text->setTextMargins(7, 0, 0, 0);
    }

    connect(m_rail, &Rail::settingsRequested, this, &MainWindow::openSettings);
    connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma), this), &QShortcut::activated, this, &MainWindow::openSettings);
    connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_K), this), &QShortcut::activated, this, [this] { openQuickJump(); });
    connect(m_rail, &Rail::pageRequested, this, [this](int index) {
        ui->pageStack->setCurrentIndex(index);
    });
}

void MainWindow::restoreWindow()
{
    m_remember = true;
    m_assay->setWantedSize(AppSettings::assaySize());
    m_assayPlace = AppSettings::assayPlace();
    m_dashboard->overview()->setShares(AppSettings::dashboardShares());
    connect(m_dashboard->overview(), &Overview::sharesChanged, this, [this] { AppSettings::setDashboardShares(m_dashboard->overview()->shares()); });
    if (const QByteArray geometry = AppSettings::windowGeometry(); !geometry.isEmpty())
        restoreGeometry(geometry); // Qt moves it back onto a screen if that one is gone
    if (const QByteArray splitter = AppSettings::splitterState(); !splitter.isEmpty())
        ui->mainSplitter->restoreState(splitter);
    if (const int page = PageRegistry::indexOf(AppSettings::lastPage()); page >= 0)
        showPage(page);
}

PageContext MainWindow::contextOf(const QString &pageId) const
{
    const int index = pageId.isEmpty() ? ui->pageStack->currentIndex() : PageRegistry::indexOf(pageId);
    return ContextCollector::collect(PageRegistry::pages().at(index).id, ui->pageStack->widget(index));
}

// On the Topology page Assay can try things out. Everything is worked out on a copy;
// the drawing changes only when the user wants to see it there, and Undo brings it back.
void MainWindow::giveAssaySimulations()
{
    const QString prefix = QStringLiteral("simulate:"), example = QStringLiteral("example");
    AssayPanel::Simulations s;
    s.offered = [this, prefix, example] {
        QList<AssayQuestion> list;
        if (ui->pageStack->currentWidget() != m_topology)
            return list;
        if (m_topology->inChallenge() && !m_topology->challengeIsOver() && m_topology->hintsUsed() < int(m_topology->challenge()->hints.size()))
            list << AssayQuestion{prefix + QStringLiteral("hint"), QStringLiteral("Give me a hint")};
        if (m_topology->inChallenge() && !m_topology->challengeIsOver())
            return list << AssayQuestion{prefix + QStringLiteral("giveup"), QStringLiteral("I give up")};
        const AssayQuestion challenge{prefix + QStringLiteral("challenge"), QStringLiteral("Challenge me")};
        if (m_topology->network().devices().isEmpty()) {
            list << challenge;
            const QList<Topo::Example> all = Topo::examples();
            for (int i = 0; i < all.size(); ++i)
                list << AssayQuestion{prefix + example + QString::number(i), all.at(i).title};
            return list;
        }
        for (const Topo::Simulation &one : Topo::simulationsFor(m_topology->network()))
            list << AssayQuestion{prefix + one.id, one.title};
        return list << challenge << AssayQuestion{prefix + example, QStringLiteral("Another network")};
    };
    s.run = [this, prefix, example](const AssayQuestion &q) {
        AssayAnswer a;
        a.question = q.text;
        a.basis = QStringLiteral("Topology, simulated, not a real network");
        const QString id = q.id.mid(prefix.size());
        if (id == QLatin1String("challenge")) {
            m_topology->startChallenge(m_topology->suggestedLevel());
            const Topo::Challenge &c = *m_topology->challenge();
            a.text = QStringLiteral("%1 I built this simulated network and hid %2 in it. The clock is running.\n\nClick the devices, compare their settings and send pings. "
                                    "It is repaired when everyone reaches everyone, by address and by name. Your own drawing is safe and comes back afterwards.")
                         .arg(c.complaint, c.solution.size() > 1 ? QStringLiteral("%1 mistakes").arg(c.solution.size()) : QStringLiteral("a mistake"));
            return a;
        }
        if (id == QLatin1String("hint")) {
            const QString hint = m_topology->nextHint();
            a.text = hint.isEmpty() ? QStringLiteral("I have no more hints.") : hint;
            return a;
        }
        if (id == QLatin1String("giveup")) {
            a.text = QStringLiteral("No problem. This is what was wrong:\n%1\n\nI repaired it, so you can look at how it should be. Undo shows the broken one again.")
                         .arg(QStringLiteral("\u2022 ") + m_topology->giveUp().join(QStringLiteral("\n\u2022 ")));
            return a;
        }
        if (id.startsWith(example)) {
            // Without a number: the one after the last that was loaded.
            const QString number = id.mid(example.size());
            m_nextExample = (number.isEmpty() ? m_nextExample : number.toInt()) % int(Topo::examples().size());
            const QString title = Topo::examples().at(m_nextExample).title;
            m_topology->loadExample(m_nextExample++);
            a.text = QStringLiteral("I drew \u201c%1\u201d for you. Undo takes it away again.\n\nNow you can let me simulate something in it, such as a broken cable. All of it is simulated and touches no real network.").arg(title);
            return a;
        }
        const Topo::Network &drawn = m_topology->network();
        const auto result = Topo::simulate(id, drawn);
        if (!result) {
            a.text = QStringLiteral("This drawing does not have what this simulation needs, for example two end devices that reach each other. All of this is simulated.");
            return a;
        }
        a.text = result->text;
        a.technical = result->technical;
        if (result->from || result->changed) {
            a.actionText = QStringLiteral("Show it on the drawing");
            a.action = [this, r = *result, asked = drawn.toJson()] {
                if (m_topology->network().toJson() != asked)
                    return false; // edited since: the answer is about another network
                showPage(PageRegistry::indexOf(QStringLiteral("topology")));
                m_topology->showSimulation(r.changed, r.from, r.target);
                return true;
            };
        }
        return a;
    };
    s.heading = [this] { return m_topology->network().devices().isEmpty() ? QStringLiteral("Start with a ready-made network") : QStringLiteral("Simulate"); };
    s.only = [this] {
        const bool open = ui->pageStack->currentWidget() == m_topology && m_topology->inChallenge() && !m_topology->challengeIsOver();
        return open ? QStringLiteral("Challenge") : QString(); // the other answers would give it away
    };
    m_assay->setSimulations(s);
    connect(m_topology, &TopologyPage::challengeChanged, m_assay, [this] {
        if (isAssayOpen())
            m_assay->refreshQuestions();
    });
    connect(m_topology, &TopologyPage::challengeSolved, m_assay, [this](bool best) {
        if (!isAssayOpen())
            return;
        AssayAnswer a;
        a.basis = QStringLiteral("Topology, simulated, not a real network");
        const int hints = m_topology->hintsUsed();
        a.text = QStringLiteral("Found it! Repaired in %1%2.%3\n\n%4\n\nEveryone reaches everyone again.")
                     .arg(m_topology->challengeTime(), hints == 0 ? QStringLiteral(", without a single hint") : hints == 1 ? QStringLiteral(", with 1 hint") : QStringLiteral(", with %1 hints").arg(hints),
                          best ? QStringLiteral(" That is your best time.") : QString(), m_topology->challenge()->solution.join(QLatin1Char('\n')));
        m_assay->say(a);
    });
}

bool MainWindow::isAssayOpen() const
{
    return m_assay->isOpen();
}

void MainWindow::setAssayOpen(bool open)
{
    m_assayButton->setChecked(open);
    if (open == isAssayOpen())
        return;
    const bool hadFocus = focusWidget() == m_assay || m_assay->isAncestorOf(focusWidget());
    if (!open && hadFocus)
        m_assayButton->setFocus(Qt::OtherFocusReason); // before it hides: Qt would pass the focus on as if by Tab
    placeAssay();
    m_assay->setOpen(open, m_assayButton->circle().center());
    m_assayButton->raise(); // above the shadow of the card
    if (open)
        m_assay->setFocus(Qt::OtherFocusReason); // Esc closes, Tab goes to the questions
}

// The circle keeps a small distance to the edges; within that she can be anywhere.
QRect MainWindow::assayRange() const
{
    constexpr int kEdge = 16;
    const QSize room = ui->centralWidget->size() - QSize(AssayButton::kCircle + 2 * kEdge, AssayButton::kCircle + 2 * kEdge);
    return {QPoint(kEdge, kEdge), room.expandedTo({1, 1})};
}

void MainWindow::moveAssay(const QPoint &circle)
{
    const QRect range = assayRange();
    m_assayPlace = {qBound(0.0, double(circle.x() - range.x()) / range.width(), 1.0), qBound(0.0, double(circle.y() - range.y()) / range.height(), 1.0)};
    placeAssay();
}

void MainWindow::placeAssay()
{
    const QRect range = assayRange();
    const QPoint circle(range.x() + qRound(m_assayPlace.x() * range.width()), range.y() + qRound(m_assayPlace.y() * range.height()));
    m_assayButton->move(circle - QPoint(AssayButton::kAir, AssayButton::kAir));
    m_assay->placeBeside(m_assayButton->circle(), ui->centralWidget->rect().adjusted(12, 12, -12, -12));
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (m_assay)
        placeAssay();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_remember)
        AppSettings::setWindow(saveGeometry(), ui->mainSplitter->saveState(), PageRegistry::pages().at(ui->pageStack->currentIndex()).id);
    QMainWindow::closeEvent(event);
}

void MainWindow::openSettings()
{
    SettingsDialog dialog(this);
    connect(&dialog, &SettingsDialog::pingTargetChanged, this, [this] {
        m_dashboard->pingTargetChanged();
        if (m_backend)
            runDashboardPing();
    });
    Theme::tintTitleBar(&dialog);
    Motion::stage(this, &dialog);
    dialog.exec();
}

void MainWindow::openQuickJump()
{
    QList<QuickJump::Entry> entries;
    const QList<PageInfo> &pages = PageRegistry::pages();
    for (int i = 0; i < pages.size(); ++i)
        entries << QuickJump::Entry{pages.at(i).title, i < 9 ? QStringLiteral("Ctrl+%1").arg(i + 1) : QStringLiteral("Ctrl+0"), [this, i] { showPage(i); }};
    entries << QuickJump::Entry{QStringLiteral("Measure again"), QStringLiteral("Dashboard"), [this] {
                                    showPage(0);
                                    refreshDashboard();
                                }};
    entries << QuickJump::Entry{QStringLiteral("Ask Assay about this page"), QStringLiteral("F1"), [this] { setAssayOpen(true); }};
    entries << QuickJump::Entry{QStringLiteral("Settings"), QStringLiteral("Ctrl+,"), [this] { openSettings(); }};
    entries << QuickJump::Entry{Theme::isDark() ? QStringLiteral("Light appearance") : QStringLiteral("Dark appearance"), {}, [] {
                                    const auto wanted = Theme::isDark() ? AppSettings::Appearance::Light : AppSettings::Appearance::Dark;
                                    AppSettings::setAppearance(wanted);
                                    Theme::setAppearance(wanted);
                                }};
    const auto forHost = [this](const QString &host) {
        QList<QuickJump::Entry> list;
        // A single word may be a page name typed wrongly: only clear hosts are offered.
        if (!InputValidator::isTarget(host) || (!host.contains(QLatin1Char('.')) && !host.contains(QLatin1Char(':')) && host != QLatin1String("localhost")))
            return list;
        const auto start = [this, host](DiagnosticTab *tab, int index) {
            showPage(PageRegistry::indexOf(QStringLiteral("diagnostics")));
            m_diagnostics->tabs()->setCurrentIndex(index);
            tab->input()->setText(host);
            tab->run();
        };
        list << QuickJump::Entry{QStringLiteral("Ping %1").arg(host), {}, [start, this] { start(m_diagnostics->pingTab(), 0); }};
        list << QuickJump::Entry{QStringLiteral("Trace the path to %1").arg(host), {}, [start, this] { start(m_diagnostics->tracerouteTab(), 1); }};
        if (InputValidator::isHostname(host))
            list << QuickJump::Entry{QStringLiteral("Look up %1").arg(host), {}, [start, this] { start(m_diagnostics->dnsTab(), 2); }};
        return list;
    };
    auto *jump = new QuickJump(entries, forHost, this);
    jump->setAttribute(Qt::WA_DeleteOnClose);
    jump->move(mapToGlobal(QPoint((width() - jump->width()) / 2, 90)));
    Motion::stage(this, jump);
    jump->show();
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    Theme::tintTitleBar(this);
}

void MainWindow::installShortcuts()
{
    const int count = int(PageRegistry::pages().size());
    for (int i = 0; i < qMin(count, 10); ++i) {
        const int digit = (i + 1) % 10; // pages 1..9, then 0 for the tenth
        auto *shortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_0 + digit)), this);
        connect(shortcut, &QShortcut::activated, this, [this, i] { showPage(i); });
    }
}

void MainWindow::showPage(int pageIndex)
{
    if (pageIndex < 0 || pageIndex >= ui->pageStack->count())
        return;
    m_rail->selectPage(pageIndex); // emits pageRequested → stack follows
    ui->pageStack->setCurrentIndex(pageIndex);
}

void MainWindow::connectBackend()
{
    if (!m_backend)
        return;
    const QString command = QStringLiteral("wsl.exe -d %1").arg(m_backend->runner()->config().distro);
    m_rail->setBackendStatus(command, QStringLiteral("Not checked yet"));
    m_rail->setCheckAvailable(true, true);

    m_dashboard->setRecord(m_backend->record());
    // The icon beside the clock exists only while there is something to say.
    connect(m_monitor, &MonitorPage::notify, this, [this](const QString &title, const QString &text) {
        if (!QSystemTrayIcon::isSystemTrayAvailable())
            return;
        if (!m_tray) {
            m_tray = new QSystemTrayIcon(Theme::appIcon(), this);
            m_tray->setToolTip(AppInfo::displayName());
            connect(m_tray, &QSystemTrayIcon::messageClicked, this, [this] {
                showNormal();
                activateWindow();
                showPage(PageRegistry::indexOf(QStringLiteral("monitor")));
            });
        }
        m_tray->show();
        m_tray->showMessage(title, text, Theme::appIcon(), 8000);
        QTimer::singleShot(15000, m_tray, &QSystemTrayIcon::hide);
    });
    // Every check of a monitored host updates its marks on the overview.
    connect(m_backend->monitor(), &MonitorService::hostUpdated, m_backend->record(), &SessionRecord::changed);
    connect(m_backend->monitor(), &MonitorService::hostsChanged, m_backend->record(), &SessionRecord::changed);
    connect(m_dashboard, &DashboardPage::pageRequested, this, [this](const QString &id) {
        showPage(PageRegistry::indexOf(id));
    });
    // "Check a website": the name first; then, with an address, a ping and the page itself.
    WebsiteCheck *check = m_dashboard->overview()->websiteCheck();
    connect(check, &WebsiteCheck::checkRequested, this, [this, check](const QString &host, bool isAddress) {
        const auto reach = [this, check, host] {
            m_backend->diagnostics()->ping(host, 3, [check](const ScriptResult &r) { check->applyPing(r); });
            m_backend->diagnostics()->checkWebsite(host, [check](const ScriptResult &r) { check->applyWeb(r); });
        };
        if (isAddress) {
            reach();
            return;
        }
        m_backend->diagnostics()->dnsLookup(false, host, [check, reach](const ScriptResult &r) {
            check->applyName(r);
            if (check->nameIsKnown())
                reach();
        });
    });
    EnvironmentService *env = m_backend->environment();
    connect(m_rail, &Rail::checkRequested, this, &MainWindow::checkEnvironment);
    connect(env, &EnvironmentService::checkStarted, this, [this, command] {
        m_rail->setBackendStatus(command, QStringLiteral("Checking Ubuntu\u2026"), MeasurementState::Pending);
        m_rail->setCheckAvailable(true, false);
        m_dashboard->setEnvironmentChecking();
    });
    connect(env, &EnvironmentService::checked, this, &MainWindow::onEnvironmentChecked);
    connect(env, &EnvironmentService::checkFailed, this, &MainWindow::onEnvironmentFailed);

    // Network results feed the Dashboard rows too, whichever page asked for them.
    NetworkService *net = m_backend->network();
    connect(net, &NetworkService::refreshStarted, m_dashboard, [this] {
        m_dashboard->markRunning({DashboardPage::kAddressRow, DashboardPage::kGatewayRow, DashboardPage::kDnsRow});
    });
    connect(net, &NetworkService::refreshed, m_dashboard,
            [this](const NetworkSnapshot &snapshot) { m_dashboard->applyNetwork(snapshot); });
    connect(net, &NetworkService::refreshFailed, m_dashboard, &DashboardPage::applyNetworkFailure);
    connect(net, &NetworkService::externalAddressStarted, m_dashboard, &DashboardPage::setExternalChecking);
    connect(net, &NetworkService::externalAddressKnown, m_dashboard, &DashboardPage::applyExternalAddress);
    connect(net, &NetworkService::externalAddressFailed, m_dashboard, &DashboardPage::applyExternalFailure);
    // Traffic is read for as long as the window is open, so that its history has
    // no holes: often while the Dashboard is looked at, seldom otherwise. After a
    // failure it pauses, so that a stopped WSL is not asked again and again.
    m_live = new QTimer(this);
    connect(net, &NetworkService::refreshed, m_live, [this, net] {
        m_dashboard->setTraffic(net->traffic().value(QStringLiteral("eth0")));
        m_live->start(m_dashboard->isOverviewVisible() ? kLiveMs : kBackgroundMs);
    });
    connect(net, &NetworkService::refreshFailed, m_live, &QTimer::stop);
    connect(m_live, &QTimer::timeout, this, [this, net] {
        if (isVisible() && !isMinimized() && !net->isRefreshing())
            net->refresh();
    });
    // The state at the top stays current while it is looked at.
    auto *again = new QTimer(this);
    connect(again, &QTimer::timeout, this, [this] {
        if (!m_firstValuesRequested || !m_dashboard->isOverviewVisible())
            return;
        runDashboardPing();
        if (!m_live->isActive())
            m_backend->network()->refresh(); // it paused after a failure
    });
    again->start(kPingAgainMs);
    // Back on the Dashboard after a while: do not wait for the next round.
    connect(ui->pageStack, &QStackedWidget::currentChanged, again, [this, again] {
        const QDateTime at = m_dashboard->model()->measurement(DashboardPage::kReachRow).collectedAt;
        if (m_firstValuesRequested && m_dashboard->isOverviewVisible() && at.isValid() && at.msecsTo(QDateTime::currentDateTimeUtc()) > kPingAgainMs) {
            runDashboardPing();
            again->start(kPingAgainMs);
        }
    });
    // When a watched host stops answering, the connection itself may be gone:
    // look at once instead of showing "Online" until the next round.
    connect(m_backend->monitor(), &MonitorService::hostUpdated, again, [this, again](const QString &host) {
        const HostStats *s = m_backend->monitor()->stats(host);
        const qsizetype n = s ? s->history.size() : 0;
        const bool justLost = n >= 3 && !s->history.at(n - 1).online && !s->history.at(n - 2).online && s->history.at(n - 3).online;
        if (justLost && m_firstValuesRequested && m_dashboard->isOverviewVisible() && again->remainingTime() < kPingAgainMs - 10000) {
            runDashboardPing();
            again->start(kPingAgainMs);
        }
    });
    ConnectionsService *sockets = m_backend->connections();
    connect(sockets, &ConnectionsService::refreshStarted, m_dashboard,
            [this] { m_dashboard->markRunning({DashboardPage::kListeningRow}); });
    connect(sockets, &ConnectionsService::refreshed, m_dashboard,
            [this](const SocketSnapshot &snapshot) { m_dashboard->applySockets(snapshot); });
    connect(sockets, &ConnectionsService::refreshFailed, m_dashboard, &DashboardPage::applySocketsFailure);
    // Speed test rows change only when the user runs a test; Refresh never
    // spends internet data. The last saved result is shown with its real time.
    SpeedTestService *speed = m_backend->speedTest();
    connect(speed, &SpeedTestService::finished, m_dashboard, &DashboardPage::applySpeedTest);
    connect(speed, &SpeedTestService::failed, m_dashboard, &DashboardPage::applySpeedTestFailure);
    if (!speed->history().isEmpty())
        m_dashboard->applySpeedTest(speed->history().first());
    connect(m_dashboard, &DashboardPage::refreshRequested, this, &MainWindow::refreshDashboard);
}

void MainWindow::refreshDashboard()
{
    if (!m_backend)
        return;
    m_firstValuesRequested = true;
    m_dashboard->setRefreshing(true);
    m_backend->environment()->check();
    m_backend->network()->refresh();
    m_backend->connections()->refresh();
    m_backend->network()->checkExternalAddress();
    runDashboardPing();
}

void MainWindow::runDashboardPing()
{
    m_dashboard->markRunning({DashboardPage::kReachRow, DashboardPage::kLatencyRow, DashboardPage::kLossRow});
    m_dashboard->pingStarted();
    const QString target = DashboardPage::pingTarget();
    m_backend->diagnostics()->ping(target, DashboardPage::kPingCount,
                                   [this, target](const ScriptResult &result) {
                                       m_dashboard->pingEnded();
                                       if (target != DashboardPage::pingTarget())
                                           return; // changed in the settings meanwhile: not an answer of the new one
                                       if (!result.ok()) {
                                           m_dashboard->applyPingFailure(result);
                                           return;
                                       }
                                       QString error;
                                       if (const auto ping = PingResult::fromEnvelope(result.envelope, &error)) {
                                           m_dashboard->applyPing(*ping);
                                       } else {
                                           ScriptResult bad = result;
                                           bad.message = error;
                                           m_dashboard->applyPingFailure(bad);
                                       }
                                   });
}

void MainWindow::checkEnvironment()
{
    if (m_backend)
        m_backend->environment()->check();
}

void MainWindow::onEnvironmentChecked(const EnvironmentInfo &info, const ScriptResult &result)
{
    const QString command = QStringLiteral("wsl.exe -d %1").arg(m_backend->runner()->config().distro);
    m_rail->setBackendStatus(command, QStringLiteral("%1\n%2 networking")
                                          .arg(info.distroPretty, info.networkingMode.toUpper()), MeasurementState::Ok);
    m_rail->setCheckAvailable(true, true);
    m_dashboard->applyEnvironment(info);
    m_network->setNetworkingMode(info.networkingMode);
    if (!m_firstValuesRequested) {
        // First Dashboard values right after start-up. A page opened meanwhile may
        // already have asked for some of them, so each one is looked at separately.
        m_firstValuesRequested = true;
        if (!m_backend->network()->last() && !m_backend->network()->isRefreshing())
            m_backend->network()->refresh();
        if (!m_backend->connections()->last() && !m_backend->connections()->isRefreshing())
            m_backend->connections()->refresh();
        runDashboardPing();
        m_backend->network()->checkExternalAddress();
    }

    const QStringList missing = info.missingRequiredTools();
    statusBar()->showMessage(
        missing.isEmpty()
            ? QStringLiteral("Environment check finished in %1 s: all required tools present.")
                  .arg(result.elapsedMs / 1000.0, 0, 'f', 1)
            : QStringLiteral("Environment check finished in %1 s: missing %2.")
                  .arg(result.elapsedMs / 1000.0, 0, 'f', 1)
                  .arg(missing.join(QStringLiteral(", "))),
        15000);
}

void MainWindow::onEnvironmentFailed(const ScriptResult &result)
{
    const QString command = QStringLiteral("wsl.exe -d %1").arg(m_backend->runner()->config().distro);
    // Rail: short form. Status bar and the Dashboard tooltip carry the full message.
    QString shortMessage = result.message;
    const int cut = shortMessage.indexOf(QStringLiteral(" Error code:"));
    if (cut > 0)
        shortMessage = shortMessage.left(cut);
    m_rail->setBackendStatus(command, QStringLiteral("Ubuntu not reachable (%1). %2")
                                          .arg(ScriptResult::outcomeName(result.outcome), shortMessage), MeasurementState::Failed);
    m_rail->setCheckAvailable(true, true);
    m_dashboard->applyEnvironmentFailure(result);
    statusBar()->showMessage(QStringLiteral("Environment check failed: %1").arg(result.message), 15000);
}
