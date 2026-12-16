#include "app/QuickJump.h"
#include "app/SettingsDialog.h"
#include "app/Tour.h"

#include "app/MainWindow.h"
#include "app/PageRegistry.h"
#include "core/WslRunner.h"
#include "assistant/AssayPanel.h"
#include "pages/DashboardPage.h"
#include "pages/DiagnosticsPage.h"
#include "pages/NetworkPage.h"
#include "pages/PacketPage.h"
#include "pages/ReportsPage.h"
#include "pages/TopologyPage.h"
#include "pages/UtilitiesPage.h"
#include "services/BackendContext.h"
#include "services/MonitorService.h"
#include "services/PacketService.h"
#include "services/SessionRecord.h"
#include "widgets/WebsiteCheck.h"
#include "widgets/Overview.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTimer>

#include <functional>

void runTour(MainWindow &window, BackendContext &backend, const QString &folder, const QString &captureFile)
{
    const QDir dir(folder);
    dir.mkpath(QStringLiteral("."));
    const auto pause = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    const auto until = [&pause](const std::function<bool()> &done, int limitMs) {
        QElapsedTimer t;
        t.start();
        while (!done() && t.elapsed() < limitMs)
            pause(100);
    };
    const auto shoot = [&](const QString &name, int settleMs = 350) {
        pause(settleMs);
        window.grab().save(dir.filePath(name + QStringLiteral(".png")));
    };
    // Assay beside the page that is open, answering the question on button `index`.
    const auto ask = [&](const QString &name, int index, bool details = false) {
        window.setAssayOpen(true);
        pause(300);
        const QList<QPushButton *> questions = window.assay()->questionButtons();
        if (index < questions.size())
            questions.at(index)->click();
        for (QPushButton *b : window.assay()->findChildren<QPushButton *>()) {
            if (details && b->text() == QLatin1String("Technical details"))
                b->click();
        }
        shoot(name, 500);
        window.assay()->clear();
        window.setAssayOpen(false);
    };
    const auto show = [&window](const char *id) { window.showPage(PageRegistry::indexOf(QString::fromLatin1(id))); };

    window.dashboard()->hideExternalAddress(); // these pictures are published
    backend.monitor()->setHosts({QStringLiteral("1.1.1.1"), QStringLiteral("example.com"), QStringLiteral("127.0.0.1"), QStringLiteral("192.0.2.1")});
    backend.monitor()->setIntervalSeconds(2);
    until([&] { return backend.record()->latest(QStringLiteral("network/interfaces.sh")).good.has_value(); }, 40000);
    backend.monitor()->start();

    show("diagnostics");
    DiagnosticsPage *diagnostics = window.diagnosticsPage();
    auto *tools = diagnostics->findChild<QTabWidget *>();
    const auto run = [&](DiagnosticTab *tab, int index, const QString &target, const QString &name) {
        tools->setCurrentIndex(index);
        tab->input()->setText(target);
        tab->run();
        until([tab] { return !tab->isRunning(); }, 90000);
        shoot(name);
    };
    run(diagnostics->pingTab(), 0, QStringLiteral("1.1.1.1"), QStringLiteral("diagnostics-ping"));
    run(diagnostics->tracerouteTab(), 1, QStringLiteral("1.1.1.1"), QStringLiteral("diagnostics-traceroute"));
    run(diagnostics->dnsTab(), 2, QStringLiteral("example.com"), QStringLiteral("diagnostics-dns"));
    run(diagnostics->dnsTab(), 2, QStringLiteral("no-such-name.invalid"), QStringLiteral("diagnostics-dns-missing"));
    ask(QStringLiteral("assay-dns-missing"), 0);

    tools->setCurrentIndex(3);
    run(diagnostics->portTab(), 3, QStringLiteral("example.com"), QStringLiteral("diagnostics-port"));

    show("network");
    shoot(QStringLiteral("network"), 6000);
    window.networkPage()->detailsButton()->click();
    shoot(QStringLiteral("network-details"));
    show("connections");
    shoot(QStringLiteral("connections"), 2500);
    ask(QStringLiteral("assay-connections"), 0);
    show("monitor");
    until([&] { return backend.monitor()->stats(QStringLiteral("1.1.1.1")) && backend.monitor()->stats(QStringLiteral("1.1.1.1"))->checks > 15; }, 60000);
    shoot(QStringLiteral("monitor"));
    ask(QStringLiteral("assay-monitor"), 0);
    show("speedtest");
    shoot(QStringLiteral("speedtest"));

    if (!captureFile.isEmpty()) {
        show("packets");
        backend.packets()->openFile(captureFile);
        shoot(QStringLiteral("packets"), 4000);
        ask(QStringLiteral("assay-packet"), 0);
    }
    show("topology");
    TopologyPage *topology = window.topologyPage();
    topology->loadExample(0);
    topology->fromBox()->setCurrentIndex(0);
    topology->toBox()->setCurrentIndex(topology->toBox()->findText(QStringLiteral("PC2"), Qt::MatchStartsWith));
    topology->sendPing();
    shoot(QStringLiteral("topology"), 5200);
    ask(QStringLiteral("assay-topology"), 1);

    show("utilities");
    UtilitiesPage *utilities = window.utilitiesPage();
    shoot(QStringLiteral("utilities-calendar"));
    utilities->tabs()->setCurrentIndex(1);
    shoot(QStringLiteral("utilities-system"), 3000);
    const auto write = [&dir](const QString &name, const QByteArray &text) {
        QFile f(dir.filePath(name));
        if (f.open(QIODevice::WriteOnly))
            f.write(text);
        return f.fileName();
    };
    utilities->tabs()->setCurrentIndex(2);
    utilities->fileA()->setText(write(QStringLiteral("a.txt"), "# Settings\nhost = 1.1.1.1\ninterval = 5\ntimeout = 2\nlog = on\n"));
    utilities->fileB()->setText(write(QStringLiteral("b.txt"), "# Settings\nhost = 1.1.1.1\ninterval = 10\nlog = on\ncolour = teal\n"));
    utilities->compareButton()->click();
    shoot(QStringLiteral("utilities-compare"), 2500);

    utilities->tabs()->setCurrentIndex(3);
    shoot(QStringLiteral("utilities-subnet"));

    show("dashboard");
    window.dashboard()->overview()->websiteCheck()->input()->setText(QStringLiteral("example.com"));
    window.dashboard()->overview()->websiteCheck()->button()->click();
    shoot(QStringLiteral("dashboard"), 7000);
    ask(QStringLiteral("assay-dashboard"), 0);
    ask(QStringLiteral("assay-details"), 1, true);
    window.dashboard()->showRecord();
    shoot(QStringLiteral("dashboard-measurements"), 600);
    show("reports");
    shoot(QStringLiteral("reports"), 800);
    ask(QStringLiteral("assay-report"), 1);
    if (auto *reports = window.findChild<ReportsPage *>()) {
        reports->saveTo(dir.filePath(QStringLiteral("report.html")), ReportsPage::Format::Html);
        reports->saveTo(dir.filePath(QStringLiteral("report.pdf")), ReportsPage::Format::Pdf);
        reports->saveTo(dir.filePath(QStringLiteral("report.json")), ReportsPage::Format::Json);
    }
    {
        SettingsDialog settings(&window);
        settings.show();
        settings.grab().save(dir.filePath(QStringLiteral("settings.png")));
        window.openQuickJump();
        if (auto *jump = window.findChild<QuickJump *>()) {
            jump->grab().save(dir.filePath(QStringLiteral("jump.png")));
            jump->input()->setText(QStringLiteral("example.com"));
            jump->grab().save(dir.filePath(QStringLiteral("jump-host.png")));
            jump->close();
        }
    }
    backend.monitor()->stop();
}
