// Phase 14: the whole application, with its real window and backend.
// Uses real Ubuntu where it is available. Runs no speed test and captures nothing.

#include <QAbstractButton>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMutex>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableView>
#include <QToolButton>
#include <QButtonGroup>
#include <QtTest>

#include "app/MainWindow.h"
#include "app/PageRegistry.h"
#include "models/MeasurementRecordModel.h"
#include "pages/ReportsPage.h"
#include "pages/UtilitiesPage.h"
#include "services/BackendContext.h"
#include "services/EnvironmentService.h"
#include "services/MonitorService.h"
#include "services/Report.h"
#include "services/SessionRecord.h"
#include "services/SpeedTestService.h"

namespace {

QStringList g_warnings;
QMutex g_lock;
void collectWarnings(QtMsgType type, const QMessageLogContext &, const QString &text)
{
    // Messages of the test platform itself, not of the application.
    static const QStringList ignored{QStringLiteral("propagateSizeHints"), QStringLiteral("font directory"),
                                     QStringLiteral("Qt no longer ships fonts"), QStringLiteral("does not support raise")};
    if (qEnvironmentVariableIsSet("ASSAY_TRACE"))
        fprintf(stderr, "%s\n", qPrintable(QTime::currentTime().toString(QStringLiteral("mm:ss.zzz ")) + text.left(170)));
    if (type == QtDebugMsg || type == QtInfoMsg)
        return;
    for (const QString &i : ignored) {
        if (text.contains(i))
            return;
    }
    const QMutexLocker lock(&g_lock);
    g_warnings << text;
}

// QObject::receivers() is protected; this only opens it for reading.
struct Peek : QObject
{
    static int count(const QObject *o, const char *signal) { return (static_cast<const Peek *>(o)->*&Peek::receivers)(signal); }
};

struct GroupPeek : QButtonGroup
{
    static int count(const QButtonGroup *g, const char *signal) { return static_cast<const GroupPeek *>(g)->receivers(signal); }
};

bool doesSomething(const QAbstractButton *b)
{
    for (const char *signal : {SIGNAL(clicked()), SIGNAL(clicked(bool)), SIGNAL(toggled(bool)), SIGNAL(pressed()), SIGNAL(released())}) {
        if (Peek::count(b, signal) > 0)
            return true;
    }
    if (b->group() && (GroupPeek::count(b->group(), SIGNAL(idClicked(int))) > 0 || GroupPeek::count(b->group(), SIGNAL(buttonClicked(QAbstractButton*))) > 0 || GroupPeek::count(b->group(), SIGNAL(idToggled(int,bool))) > 0))
        return true;
    // Of buttons that exclude each other, the one that goes up does the work of the other.
    if (const QButtonGroup *group = b->group(); group && group->exclusive()) {
        for (const QAbstractButton *other : group->buttons()) {
            if (other != b && Peek::count(other, SIGNAL(toggled(bool))) > 0)
                return true;
        }
    }
    if (const auto *p = qobject_cast<const QPushButton *>(b); p && p->menu())
        return true;
    if (const auto *t = qobject_cast<const QToolButton *>(b); t && (t->menu() || t->defaultAction()))
        return true;
    return false;
}

bool isIdle(const BackendContext &b) { return b.runner()->activeCount() == 0 && b.runner()->queuedCount() == 0; }

} // namespace

class TestIntegration : public QObject
{
    Q_OBJECT

private:
    bool m_wsl = false;

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true); // never the user's own settings or history
        BackendContext backend(BackendConfig::defaults());
        QSignalSpy ok(backend.environment(), &EnvironmentService::checked);
        QSignalSpy failed(backend.environment(), &EnvironmentService::checkFailed);
        backend.environment()->check();
        QTRY_VERIFY_WITH_TIMEOUT(ok.count() + failed.count() > 0, 40000);
        m_wsl = ok.count() > 0;
    }

    void init()
    {
        g_warnings.clear();
        qInstallMessageHandler(collectWarnings);
    }
    void cleanup()
    {
        qInstallMessageHandler(nullptr);
        QVERIFY2(g_warnings.isEmpty(), qPrintable(g_warnings.join(QStringLiteral(" | "))));
    }

    void everyButtonIsConnectedToSomething()
    {
        BackendContext backend(BackendConfig::defaults());
        MainWindow w(&backend);
        int checked = 0;
        for (int i = 0; i < w.pageStack()->count(); ++i) {
            for (const QAbstractButton *b : w.pageStack()->widget(i)->findChildren<QAbstractButton *>()) {
                if (b->objectName().startsWith(QLatin1String("qt_")) || QString::fromLatin1(b->metaObject()->className()).startsWith(QLatin1String("QTable")))
                    continue; // parts of Qt's own widgets
                if (b->objectName() == QLatin1String("autoRefresh") || qobject_cast<const QRadioButton *>(b))
                    continue; // no signal needed: read by the 5-second timer, or when Run is pressed
                QVERIFY2(doesSomething(b), qPrintable(PageRegistry::pages().at(i).id + QStringLiteral(": ") + b->text()));
                ++checked;
            }
        }
        QVERIFY(checked > 40);
    }

    void theFirstMinuteOfARealSession()
    {
        if (!m_wsl)
            QSKIP("WSL/Ubuntu not available");
        BackendContext backend(BackendConfig::defaults());
        MainWindow w(&backend);
        w.show();
        w.checkEnvironment();
        // Go through every page twice while the first results are still arriving.
        for (int lap = 0; lap < 2; ++lap) {
            for (int i = 0; i < w.pageStack()->count(); ++i) {
                w.showPage(i);
                QTest::qWait(60);
            }
        }
        w.utilitiesPage()->tabs()->setCurrentIndex(1);
        w.showPage(PageRegistry::indexOf(QStringLiteral("utilities")));
        QTRY_VERIFY_WITH_TIMEOUT(backend.record()->latest(QStringLiteral("connections/sockets.sh")).good
                                     && backend.record()->latest(QStringLiteral("utilities/system_info.sh")).good
                                     && !backend.record()->tests().isEmpty() && isIdle(backend), 40000);

        // The report page shows what the other pages measured.
        w.showPage(PageRegistry::indexOf(QStringLiteral("reports")));
        auto *reports = w.findChild<ReportsPage *>();
        QTRY_VERIFY(reports->previewText().contains(QStringLiteral("eth0")));
        QVERIFY(reports->statusText().startsWith(QStringLiteral("8 of 10"))); // not monitored, no speed test

        // Refreshing many times in a row does not pile up work.
        for (int i = 0; i < 20; ++i)
            w.refreshDashboard();
        QVERIFY(backend.runner()->activeCount() + backend.runner()->queuedCount() <= 25);
        QTRY_VERIFY_WITH_TIMEOUT(isIdle(backend), 120000);
    }

    void aMissingUbuntuIsAnErrorEverywhereAndNeverAValue()
    {
        if (!m_wsl)
            QSKIP("WSL not available");
        BackendConfig config = BackendConfig::defaults();
        config.distro = QStringLiteral("NoSuchUbuntu");
        BackendContext backend(config);
        MainWindow w(&backend);
        w.show();
        w.refreshDashboard();
        for (int i = 0; i < w.pageStack()->count(); ++i) {
            w.showPage(i);
            QTest::qWait(30);
        }
        w.utilitiesPage()->tabs()->setCurrentIndex(1);
        QTRY_VERIFY_WITH_TIMEOUT(isIdle(backend), 90000);
        const Report r = Report::build(*backend.record(), QDateTime::currentDateTimeUtc());
        for (const char *id : {"interfaces", "ip", "gateway", "dns", "ports", "statistics", "connectivity"}) {
            const ReportSection *s = r.section(QString::fromLatin1(id));
            QVERIFY2(s->state == MeasurementState::Failed || s->state == MeasurementState::Unavailable, id);
            QVERIFY2(!s->message.isEmpty() && s->facts.isEmpty(), id);
        }
        QVERIFY(w.utilitiesPage()->systemStatus().contains(QStringLiteral("failed")));
        g_warnings.removeIf([](const QString &t) { return t.contains(QStringLiteral("NoSuchUbuntu")); });
    }

    void aMissingBackendFolderIsExplained()
    {
        BackendConfig config = BackendConfig::defaults();
        config.backendDir.clear();
        BackendContext backend(config);
        MainWindow w(&backend);
        w.show();
        QSignalSpy failed(backend.environment(), &EnvironmentService::checkFailed);
        w.refreshDashboard();
        for (int i = 0; i < w.pageStack()->count(); ++i)
            w.showPage(i);
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(failed.first().first().value<ScriptResult>().message.contains(QStringLiteral("backend folder not found")));
        QTRY_VERIFY(isIdle(backend));
        g_warnings.removeIf([](const QString &t) { return t.contains(QStringLiteral("backend folder not found")); });
    }

    void closingTheWindowDuringWorkIsSafe()
    {
        if (!m_wsl)
            QSKIP("WSL/Ubuntu not available");
        for (const int wait : {0, 150, 700, 1500}) { // different moments of the start-up
            auto backend = std::make_unique<BackendContext>(BackendConfig::defaults());
            auto w = std::make_unique<MainWindow>(backend.get());
            w->show();
            w->checkEnvironment();
            w->refreshDashboard();
            backend->monitor()->setHosts({QStringLiteral("127.0.0.1")});
            backend->monitor()->start();
            QTest::qWait(wait);
            w->close();
            w.reset(); // the same order as in main()
            backend.reset();
            QTest::qWait(50);
        }
    }
};

QTEST_MAIN(TestIntegration)
#include "tst_integration.moc"
