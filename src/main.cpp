#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QSpinBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QCommandLineParser>
#include <QLoggingCategory>
#include <QStandardPaths>
#include <QTimer>

#include "app/MainWindow.h"
#include "app/Tour.h"
#include "pages/DiagnosticsPage.h"
#include "pages/DashboardPage.h"
#include "pages/SpeedTestPage.h"
#include "widgets/SpeedDial.h"
#include "pages/PacketPage.h"
#include "pages/TopologyPage.h"
#include "topology/TopologyView.h"
#include "core/AppInfo.h"
#include "core/AppSettings.h"
#include "core/BackendConfig.h"
#include "core/Logger.h"
#include "core/WslRunner.h"
#include "services/BackendContext.h"
#include "services/EnvironmentService.h"
#include "services/NetworkService.h"
#include "services/MonitorService.h"
#include "services/PacketService.h"
#include "ui/Theme.h"

Q_LOGGING_CATEGORY(lcApp, "assay.app")

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(AppInfo::storageName());
    QApplication::setApplicationDisplayName(AppInfo::displayName());
    QApplication::setApplicationVersion(AppInfo::version());
    QApplication::setOrganizationName(AppInfo::organization());

    // File log: %LOCALAPPDATA%\NetmanQT\Assay\logs\assay.log
    const QString logFile = Logger::install();

    // Developer option: save a screenshot of a page and exit. Used to check the
    // real rendering (fonts, sizes) and for the documentation. The screenshot
    // is taken after the start-up environment check has finished.
    QCommandLineParser parser;
    parser.setApplicationDescription(AppInfo::windowTitle());
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption screenshotOpt(QStringLiteral("screenshot"),
                                           QStringLiteral("Save a PNG of the window to <file> and exit."),
                                           QStringLiteral("file"));
    const QCommandLineOption pageOpt(QStringLiteral("page"),
                                     QStringLiteral("Page number to show, starting at 1."),
                                     QStringLiteral("n"), QStringLiteral("1"));
    const QCommandLineOption sizeOpt(QStringLiteral("size"),
                                     QStringLiteral("Window size as WIDTHxHEIGHT."),
                                     QStringLiteral("WxH"));
    const QCommandLineOption distroOpt(QStringLiteral("distro"),
                                       QStringLiteral("WSL distribution to use (default Ubuntu)."),
                                       QStringLiteral("name"), QStringLiteral("Ubuntu"));
    const QCommandLineOption pingOpt(QStringLiteral("ping"),
                                     QStringLiteral("Developer: run the Diagnostics ping tab against <target> at start-up."),
                                     QStringLiteral("target"));
    const QCommandLineOption monitorOpt(QStringLiteral("monitor"),
                                        QStringLiteral("Developer: monitor these comma-separated hosts at start-up "
                                                       "(with --screenshot: shoot after <monitor-seconds>)."),
                                        QStringLiteral("hosts"));
    const QCommandLineOption monitorSecondsOpt(QStringLiteral("monitor-seconds"),
                                               QStringLiteral("Developer: seconds to monitor before the screenshot."),
                                               QStringLiteral("n"), QStringLiteral("20"));
    const QCommandLineOption speedOpt(QStringLiteral("speedtest"),
                                      QStringLiteral("Developer: press Run on the Speed test page with a limit of <mb> "
                                                     "each way (uses internet data)."),
                                      QStringLiteral("mb"));
    const QCommandLineOption openOpt(QStringLiteral("open"),
                                     QStringLiteral("Open this PCAP or PCAPNG file on the Packet analysis page."),
                                     QStringLiteral("file"));
    const QCommandLineOption filterOpt(QStringLiteral("filter"),
                                       QStringLiteral("Display filter to use with --open."), QStringLiteral("filter"));
    const QCommandLineOption captureOpt(QStringLiteral("capture"),
                                        QStringLiteral("Developer: press Start capture for this interface (ICMP only, "
                                                       "6 s, saved in the temporary folder)."),
                                        QStringLiteral("interface"));
    const QCommandLineOption topologyOpt(QStringLiteral("topology"),
                                         QStringLiteral("Developer: show topology example <n> (1-3) and ping from PC1 to "
                                                        "PC2. The saved workspace is not used."),
                                         QStringLiteral("n"));
    const QCommandLineOption recordOpt(QStringLiteral("record"), QStringLiteral("Developer: open the Dashboard on its list of all values."));
    const QCommandLineOption tourOpt(QStringLiteral("tour"), QStringLiteral("Developer: visit every page with real results and save "
                                                                           "pictures into <folder>. Runs no speed test."), QStringLiteral("folder"));
    const QCommandLineOption darkOpt(QStringLiteral("dark"), QStringLiteral("Use the dark appearance for this run."));
    parser.addOptions({screenshotOpt, pageOpt, sizeOpt, distroOpt, pingOpt, monitorOpt, monitorSecondsOpt, speedOpt, openOpt, filterOpt, captureOpt, topologyOpt, recordOpt, tourOpt, darkOpt});
    parser.process(app);


    // These developer options use Qt's separate test settings folder, so they never
    // touch the user's own host list or speed test history.
    if (parser.isSet(monitorOpt) || parser.isSet(speedOpt) || parser.isSet(pingOpt) || parser.isSet(tourOpt))
        QStandardPaths::setTestModeEnabled(true);

    const bool developer = parser.isSet(screenshotOpt) || parser.isSet(tourOpt); // same look on every PC
    Theme::setAnimations(developer ? AppSettings::Animations::Off : AppSettings::animations()); // pictures show the end state
    Theme::apply(app, parser.isSet(darkOpt) ? AppSettings::Appearance::Dark : developer ? AppSettings::Appearance::Light : AppSettings::appearance());

    BackendConfig config = BackendConfig::defaults();
    config.distro = parser.isSet(distroOpt) ? parser.value(distroOpt) : AppSettings::distro();
    qCInfo(lcApp).noquote() << AppInfo::windowTitle() << AppInfo::version() << "starting; log" << logFile
                            << "; backend" << (config.backendDir.isEmpty() ? QStringLiteral("(not found)") : config.backendDir)
                            << "; distro" << config.distro;
    BackendContext backend(config);

    MainWindow window(&backend);
    if (parser.isSet(sizeOpt)) {
        const QStringList wh = parser.value(sizeOpt).split(QLatin1Char('x'));
        if (wh.size() == 2)
            window.resize(wh.at(0).toInt(), wh.at(1).toInt());
    }
    if (!developer)
        window.restoreWindow();
    if (parser.isSet(pageOpt) || developer)
        window.showPage(parser.value(pageOpt).toInt() - 1);
    window.show();

    if (parser.isSet(screenshotOpt)) {
        const QString file = parser.value(screenshotOpt);
        auto shoot = [&window, file] {
            const bool ok = window.grab().save(file);
            QApplication::exit(ok ? 0 : 1);
        };
        // Start-up order: environment check, then network refresh. Shoot when
        // the network result (or an environment failure) has arrived.
        // After the network result, wait until every queued backend run (the
        // Dashboard ping too) has finished, so the shot shows final values.
        QObject::connect(backend.network(), &NetworkService::refreshed, &window, [shoot, &backend, &window] {
            auto *idle = new QTimer(&window);
            QObject::connect(idle, &QTimer::timeout, &window, [idle, shoot, &backend] {
                if (backend.runner()->activeCount() == 0 && backend.runner()->queuedCount() == 0) {
                    idle->stop();
                    QTimer::singleShot(400, shoot);
                }
            });
            idle->start(200);
        });
        QObject::connect(backend.network(), &NetworkService::refreshFailed, &window,
                         [shoot] { QTimer::singleShot(500, shoot); });
        QObject::connect(backend.environment(), &EnvironmentService::checkFailed, &window,
                         [shoot] { QTimer::singleShot(500, shoot); });
        QTimer::singleShot(40000, &window, shoot); // never hang
    }

    if (parser.isSet(monitorOpt)) {
        backend.monitor()->setHosts(parser.value(monitorOpt).split(QLatin1Char(','), Qt::SkipEmptyParts));
        backend.monitor()->start();
        if (parser.isSet(screenshotOpt)) {
            QObject::disconnect(backend.network(), nullptr, &window, nullptr);
            QObject::disconnect(backend.environment(), &EnvironmentService::checkFailed, &window, nullptr);
            const QString file = parser.value(screenshotOpt);
            QTimer::singleShot(parser.value(monitorSecondsOpt).toInt() * 1000, &window, [&window, &backend, file] {
                const bool ok = window.grab().save(file);
                backend.monitor()->stop();
                QApplication::exit(ok ? 0 : 1);
            });
        }
    }

    if (parser.isSet(recordOpt))
        window.dashboard()->showRecord();

    if (parser.isSet(topologyOpt)) {
        TopologyPage *page = window.topologyPage();
        page->loadExample(parser.value(topologyOpt).toInt() - 1);
        page->fromBox()->setCurrentIndex(0);
        page->toBox()->setCurrentIndex(page->toBox()->findText(QStringLiteral("PC2"), Qt::MatchStartsWith));
        page->sendPing();
        if (const Topo::Device *d = page->network().deviceByName(QStringLiteral("PC2")))
            page->view()->selectDevice(d->id);
    } else if (!parser.isSet(screenshotOpt) && !parser.isSet(tourOpt)) {
        window.topologyPage()->setStorage(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                                          + QStringLiteral("/topology.assay.json"));
    }

    if (parser.isSet(openOpt) && !parser.isSet(tourOpt)) {
        window.packetPage()->displayFilter()->setText(parser.value(filterOpt));
        backend.packets()->openFile(QFileInfo(parser.value(openOpt)).absoluteFilePath(), parser.value(filterOpt));
    }

    if (parser.isSet(captureOpt)) {
        PacketPage *page = window.packetPage();
        backend.packets()->setCapturesDir(QDir::tempPath() + QStringLiteral("/assay-captures"));
        const QString iface = parser.value(captureOpt);
        QObject::connect(backend.packets(), &PacketService::interfacesListed, page, [page, iface] {
            page->interfaceBox()->setCurrentIndex(page->interfaceBox()->findData(iface));
            page->secondsBox()->setValue(6);
            page->captureFilter()->setText(QStringLiteral("icmp"));
            page->captureButton()->click();
        });
        if (parser.isSet(screenshotOpt)) {
            QObject::disconnect(backend.network(), nullptr, &window, nullptr);
            const QString file = parser.value(screenshotOpt);
            QTimer::singleShot(4500, &window, [&window, file] { window.grab().save(file + QStringLiteral(".running.png")); });
            auto shootLater = [&window, file] {
                QTimer::singleShot(1500, &window, [&window, file] {
                    QApplication::exit(window.grab().save(file) ? 0 : 1);
                });
            };
            QObject::connect(backend.packets(), &PacketService::packetsLoaded, &window, shootLater);
            QObject::connect(backend.packets(), &PacketService::captureFailed, &window, shootLater);
        }
    }

    if (parser.isSet(speedOpt)) {
        SpeedTestPage *page = window.speedTestPage();
        page->limitBox()->setValue(parser.value(speedOpt).toInt());
        QTimer::singleShot(0, page, [page] { page->runButton()->click(); });
        if (parser.isSet(screenshotOpt)) {
            QObject::disconnect(backend.network(), nullptr, &window, nullptr);
            QObject::disconnect(backend.environment(), &EnvironmentService::checkFailed, &window, nullptr);
            const QString file = parser.value(screenshotOpt);
            auto shootLater = [&window, file] {
                QTimer::singleShot(500, &window, [&window, file] {
                    QApplication::exit(window.grab().save(file) ? 0 : 1);
                });
            };
            QObject::connect(backend.speedTest(), &SpeedTestService::finished, &window, shootLater);
            QObject::connect(backend.speedTest(), &SpeedTestService::failed, &window, shootLater);
        }
    }

    if (parser.isSet(pingOpt)) {
        PingTab *tab = window.diagnosticsPage()->pingTab();
        tab->input()->setText(parser.value(pingOpt));
        QTimer::singleShot(0, tab, [tab] { tab->run(); });
        if (parser.isSet(screenshotOpt)) {
            // Shoot when the ping result is on screen instead of after the network refresh.
            QObject::disconnect(backend.network(), nullptr, &window, nullptr);
            QObject::disconnect(backend.environment(), &EnvironmentService::checkFailed, &window, nullptr);
            const QString file = parser.value(screenshotOpt);
            auto *poll = new QTimer(&window);
            QObject::connect(poll, &QTimer::timeout, &window, [poll, tab, &window, file] {
                if (tab->isRunning())
                    return;
                poll->stop();
                QTimer::singleShot(400, &window, [&window, file] {
                    QApplication::exit(window.grab().save(file) ? 0 : 1);
                });
            });
            QTimer::singleShot(1000, poll, [poll] { poll->start(200); });
        }
    }

    // First environment check once the window is on screen.
    QTimer::singleShot(0, &window, &MainWindow::checkEnvironment);

    if (parser.isSet(tourOpt)) {
        QTimer::singleShot(500, &window, [&] {
            const QString capture = parser.isSet(openOpt) ? QFileInfo(parser.value(openOpt)).absoluteFilePath() : QString();
            runTour(window, backend, parser.value(tourOpt), capture);
            QApplication::quit();
        });
    }

    return app.exec();
}
