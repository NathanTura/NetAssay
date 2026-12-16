// Settings, the settings window and the quick jump.

#include <QComboBox>
#include <QFile>
#include <QLineEdit>
#include <QListWidget>
#include <QSettings>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QtTest>

#include "app/MainWindow.h"
#include "app/QuickJump.h"
#include "app/SettingsDialog.h"
#include "core/AppSettings.h"
#include "models/MeasurementRecordModel.h"
#include "pages/DashboardPage.h"
#include "ui/Theme.h"

class TestSettings : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true); // never the user's own settings
        Theme::apply(*qApp);
    }
    void init() { QFile::remove(AppSettings::path()); }
    void cleanupTestCase() { QFile::remove(AppSettings::path()); }

    void valuesAreKeptAndBadOnesAreNotUsed()
    {
        QCOMPARE(AppSettings::pingTarget(), QStringLiteral("1.1.1.1"));
        QCOMPARE(AppSettings::distro(), QStringLiteral("Ubuntu"));
        QCOMPARE(AppSettings::appearance(), AppSettings::Appearance::System);
        AppSettings::setPingTarget(QStringLiteral("9.9.9.9"));
        AppSettings::setAppearance(AppSettings::Appearance::Dark);
        QCOMPARE(AppSettings::pingTarget(), QStringLiteral("9.9.9.9"));
        QCOMPARE(AppSettings::appearance(), AppSettings::Appearance::Dark);
        // Somebody edits the file by hand.
        QSettings file(AppSettings::path(), QSettings::IniFormat);
        file.setValue(QStringLiteral("app/pingTarget"), QStringLiteral("x; rm -rf /"));
        file.setValue(QStringLiteral("app/distro"), QStringLiteral("--exec evil"));
        file.sync();
        QCOMPARE(AppSettings::pingTarget(), QStringLiteral("1.1.1.1"));
        QCOMPARE(AppSettings::distro(), QStringLiteral("Ubuntu"));
    }

    void theDialogChecksSavesAndCancels()
    {
        {
            SettingsDialog d;
            QSignalSpy changed(&d, &SettingsDialog::pingTargetChanged);
            d.targetEdit()->setText(QStringLiteral("not a host!"));
            d.accept();
            QVERIFY(!d.problemText().isEmpty());
            QCOMPARE(AppSettings::pingTarget(), QStringLiteral("1.1.1.1"));
            d.targetEdit()->setText(QStringLiteral("example.com"));
            d.appearanceBox()->setCurrentIndex(int(AppSettings::Appearance::Dark));
            QVERIFY(Theme::isDark()); // visible at once
            d.accept();
            QCOMPARE(changed.count(), 1);
            QCOMPARE(AppSettings::pingTarget(), QStringLiteral("example.com"));
            QCOMPARE(d.result(), int(QDialog::Accepted));
        }
        SettingsDialog d;
        d.appearanceBox()->setCurrentIndex(int(AppSettings::Appearance::Light));
        QVERIFY(!Theme::isDark());
        d.reject();
        QVERIFY(Theme::isDark()); // as it was
        Theme::setAppearance(AppSettings::Appearance::Light);
    }

    void animationsCanBeChosenIndependentlyOfWindows()
    {
        QCOMPARE(AppSettings::animations(), AppSettings::Animations::System); // the default respects Windows
        {
            SettingsDialog d;
            d.animationsBox()->setCurrentIndex(int(AppSettings::Animations::Off));
            QVERIFY(!Theme::animationsEnabled()); // at once
            d.animationsBox()->setCurrentIndex(int(AppSettings::Animations::On));
            QVERIFY(Theme::animationsEnabled());
            d.accept();
        }
        QCOMPARE(AppSettings::animations(), AppSettings::Animations::On);
        {
            SettingsDialog d;
            d.animationsBox()->setCurrentIndex(int(AppSettings::Animations::Off));
            d.reject();
        }
        QVERIFY(Theme::animationsEnabled()); // cancelled: as before
        QCOMPARE(AppSettings::animations(), AppSettings::Animations::On);
        Theme::setAnimations(AppSettings::Animations::System);
    }

    void theDashboardFollowsTheTarget()
    {
        DashboardPage page;
        QVERIFY(page.model()->spec(DashboardPage::kReachRow).command.endsWith(QStringLiteral(" 1.1.1.1")));
        Measurement m;
        m.state = MeasurementState::Ok;
        m.value = QStringLiteral("Yes (4/4 replies)");
        page.model()->setMeasurement(DashboardPage::kReachRow, m);
        AppSettings::setPingTarget(QStringLiteral("example.com"));
        page.pingTargetChanged();
        QVERIFY(page.model()->spec(DashboardPage::kReachRow).command.endsWith(QStringLiteral(" example.com")));
        QCOMPARE(page.model()->measurement(DashboardPage::kReachRow).state, MeasurementState::NotTested); // the old result is not about it
    }

    void quickJumpFindsPagesAndOffersHosts()
    {
        QString ran;
        const QList<QuickJump::Entry> entries{{QStringLiteral("Network"), {}, [&ran] { ran = QStringLiteral("network"); }},
                                              {QStringLiteral("Connections"), {}, [&ran] { ran = QStringLiteral("connections"); }}};
        const auto hosts = [&ran](const QString &h) {
            return h.contains(QLatin1Char('.')) ? QList<QuickJump::Entry>{{QStringLiteral("Ping %1").arg(h), {}, [&ran, h] { ran = h; }}} : QList<QuickJump::Entry>{};
        };
        {
            QuickJump jump(entries, hosts);
            QCOMPARE(jump.list()->count(), 2);
            QTest::keyClicks(jump.input(), QStringLiteral("ne"));
            QCOMPARE(jump.list()->count(), 2); // "Network" starts with it, "Connections" contains it
            QVERIFY(jump.list()->item(0)->text().startsWith(QStringLiteral("Network")));
            QTest::keyClick(jump.input(), Qt::Key_Down);
            QTest::keyClick(jump.input(), Qt::Key_Return);
            QCOMPARE(ran, QStringLiteral("connections"));
        }
        QuickJump jump(entries, hosts);
        QTest::keyClicks(jump.input(), QStringLiteral("1.1.1.1"));
        QCOMPARE(jump.list()->count(), 1);
        jump.runCurrent();
        QCOMPARE(ran, QStringLiteral("1.1.1.1"));
    }

    void theWindowRemembersItsPage()
    {
        {
            MainWindow w;
            w.restoreWindow();
            w.show();
            w.showPage(4);
            w.close();
        }
        MainWindow w;
        w.restoreWindow();
        QCOMPARE(w.pageStack()->currentIndex(), 4);
        MainWindow plain; // without restoring: the Dashboard
        QCOMPARE(plain.pageStack()->currentIndex(), 0);
    }
};

QTEST_MAIN(TestSettings)
#include "tst_settings.moc"
