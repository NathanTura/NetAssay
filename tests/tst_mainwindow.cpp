// Tests for the application shell: title, resizing, navigation (mouse,
// keyboard and shortcuts), page registry consistency, and responsive layout.

#include <QLabel>
#include <QListWidget>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QtTest>

#include "app/MainWindow.h"
#include "app/PageRegistry.h"
#include "core/AppInfo.h"
#include "pages/DashboardPage.h"
#include "pages/MethodPanel.h"
#include "pages/PlannedPage.h"
#include "widgets/PageHeader.h"
#include "widgets/Rail.h"
#include "widgets/StatePanel.h"
#include "ui/Theme.h"

namespace {

PageHeader *headerOf(QWidget *page)
{
    return page ? page->findChild<PageHeader *>() : nullptr;
}

int selectableRowCount(QListWidget *nav)
{
    int n = 0;
    for (int row = 0; row < nav->count(); ++row) {
        if (!nav->item(row)->data(NavRole::IsHeader).toBool())
            ++n;
    }
    return n;
}

} // namespace

class TestMainWindow : public QObject
{
    Q_OBJECT

private slots:
    void titleIsApplicationName()
    {
        MainWindow w;
        QCOMPARE(w.windowTitle(), AppInfo::windowTitle());
        QVERIFY(w.windowTitle().contains(QStringLiteral("Network Utility Manager")));
    }

    void usableWithoutFullscreen()
    {
        MainWindow w;
        QVERIFY(w.minimumWidth() <= 1024);
        QVERIFY(w.minimumHeight() <= 640);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.resize(1000, 640);
        QCOMPARE(w.size(), QSize(1000, 640));
    }

    void splitterHasSidebarAndPages()
    {
        MainWindow w;
        auto *splitter = w.findChild<QSplitter *>(QStringLiteral("mainSplitter"));
        QVERIFY(splitter);
        QCOMPARE(splitter->count(), 2);
        QVERIFY(!splitter->childrenCollapsible());
        QVERIFY(qobject_cast<QStackedWidget *>(splitter->widget(1)));
    }

    void statusBarShowsBuildVersion()
    {
        MainWindow w;
        auto *label = w.findChild<QLabel *>(QStringLiteral("versionLabel"));
        QVERIFY(label);
        QCOMPARE(label->text(), QStringLiteral("v") + QStringLiteral(NETMAN_VERSION));
    }

    void everyRegisteredPageHasNavigationAndAPage()
    {
        MainWindow w;
        const auto &pages = PageRegistry::pages();
        QCOMPARE(pages.size(), 10);
        QCOMPARE(selectableRowCount(w.rail()->navList()), int(pages.size()));
        QCOMPARE(w.pageStack()->count(), int(pages.size()));
        for (int i = 0; i < pages.size(); ++i) {
            PageHeader *header = headerOf(w.pageStack()->widget(i));
            QVERIFY2(header, qPrintable(pages.at(i).id));
            QCOMPARE(header->title(), pages.at(i).title);
        }
    }

    void selectingANavRowShowsThatPage()
    {
        MainWindow w;
        QListWidget *nav = w.rail()->navList();
        for (int row = 0; row < nav->count(); ++row) {
            QListWidgetItem *item = nav->item(row);
            if (item->data(NavRole::IsHeader).toBool())
                continue;
            nav->setCurrentItem(item);
            const int page = item->data(NavRole::PageIndex).toInt();
            QCOMPARE(w.pageStack()->currentIndex(), page);
            QCOMPARE(headerOf(w.pageStack()->currentWidget())->title(), item->text());
        }
    }

    void groupHeadingsCannotBeSelected()
    {
        MainWindow w;
        QListWidget *nav = w.rail()->navList();
        int headings = 0;
        for (int row = 0; row < nav->count(); ++row) {
            QListWidgetItem *item = nav->item(row);
            if (item->data(NavRole::IsHeader).toBool()) {
                ++headings;
                QVERIFY(!(item->flags() & Qt::ItemIsSelectable));
                QVERIFY(!(item->flags() & Qt::ItemIsEnabled));
            }
        }
        QCOMPARE(headings, 4); // Observe, Test, Model, Tools
    }

    void arrowKeysMovePastGroupHeadings()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QListWidget *nav = w.rail()->navList();
        nav->setFocus();

        // "Host monitor" is the last row of the Observe group; Down must land on
        // "Diagnostics" (first row of Test), skipping the "Test" heading.
        w.showPage(PageRegistry::indexOf(QStringLiteral("monitor")));
        QTest::keyClick(nav, Qt::Key_Down);
        QCOMPARE(w.pageStack()->currentIndex(), PageRegistry::indexOf(QStringLiteral("diagnostics")));

        QTest::keyClick(nav, Qt::Key_Up);
        QCOMPARE(w.pageStack()->currentIndex(), PageRegistry::indexOf(QStringLiteral("monitor")));
    }

    void ctrlDigitShortcutsJumpToPages()
    {
        MainWindow w;
        w.show();
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));

        QTest::keyClick(&w, Qt::Key_3, Qt::ControlModifier);
        QCOMPARE(w.pageStack()->currentIndex(), 2);
        QCOMPARE(w.rail()->currentPage(), 2);

        QTest::keyClick(&w, Qt::Key_0, Qt::ControlModifier); // tenth page
        QCOMPARE(w.pageStack()->currentIndex(), 9);

        QTest::keyClick(&w, Qt::Key_1, Qt::ControlModifier);
        QCOMPARE(w.pageStack()->currentIndex(), 0);
    }

    void onlyTopologyIsMarkedSimulated()
    {
        MainWindow w;
        const auto &pages = PageRegistry::pages();
        for (int i = 0; i < pages.size(); ++i) {
            PageHeader *header = headerOf(w.pageStack()->widget(i));
            QCOMPARE(header->isSimulated(), pages.at(i).id == QLatin1String("topology"));
        }
    }

    void plannedPagesSayWhenTheyAreBuiltAndShowNoData()
    {
        MainWindow w;
        const auto &pages = PageRegistry::pages();
        for (int i = 0; i < pages.size(); ++i) {
            auto *planned = qobject_cast<PlannedPage *>(w.pageStack()->widget(i));
            if (!planned) {
                // Pages that are built for real (grows phase by phase).
                const QStringList built{QStringLiteral("dashboard"), QStringLiteral("network"), QStringLiteral("diagnostics"), QStringLiteral("monitor"), QStringLiteral("connections"), QStringLiteral("speedtest"), QStringLiteral("packets"), QStringLiteral("topology"), QStringLiteral("utilities"), QStringLiteral("reports")};
                QVERIFY2(built.contains(pages.at(i).id), qPrintable(pages.at(i).id));
                continue;
            }
            StatePanel *state = planned->statePanel();
            QCOMPARE(state->kind(), StatePanel::Kind::Planned);
            QCOMPARE(state->title(), QStringLiteral("Not built yet"));
            QCOMPARE(state->commandCount(), int(pages.at(i).commands.size()));
            // A page that runs no commands must explain why.
            if (pages.at(i).commands.isEmpty())
                QVERIFY(!pages.at(i).note.isEmpty());
        }
    }

    void railFitsTheMinimumWindowWithoutScrolling()
    {
        MainWindow w;
        // The footer as it looks with a live backend: status text and button.
        w.rail()->setBackendStatus(QStringLiteral("wsl.exe -d Ubuntu"),
                                   QStringLiteral("Connected \u00b7 Ubuntu 26.04.1 LTS \u00b7 NAT networking"));
        w.rail()->setCheckAvailable(true, true);
        w.resize(900, 580);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTRY_COMPARE(w.rail()->navList()->verticalScrollBar()->maximum(), 0);
    }

    void everyPageFitsBesideTheRailAtMinimumWidth()
    {
        // Widths only mean something with the real fonts and stylesheet. CTest
        // runs this function a second time on the Windows platform (tst_page_widths).
        if (QGuiApplication::platformName() == QLatin1String("offscreen"))
            QSKIP("needs real fonts; covered by tst_page_widths");
        Theme::apply(*qApp);
        MainWindow w;
        const int available = w.minimumWidth() - Rail::kDefaultWidth - 1; // sidebar and separator
        for (int i = 0; i < w.pageStack()->count(); ++i) {
            const int needed = w.pageStack()->widget(i)->minimumSizeHint().width();
            QVERIFY2(needed <= available, qPrintable(QStringLiteral("%1 needs %2 px, %3 available")
                         .arg(PageRegistry::pages().at(i).id).arg(needed).arg(available)));
        }
    }

    void dashboardStacksMethodPanelWhenNarrow()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto *dash = qobject_cast<DashboardPage *>(w.pageStack()->widget(0));
        QVERIFY(dash);

        w.resize(1440, 900);
        QTRY_COMPARE(dash->contentSplitter()->orientation(), Qt::Horizontal);

        QVERIFY(!dash->methodPanel()->isCompact());

        w.resize(900, 600);
        QTRY_COMPARE(dash->contentSplitter()->orientation(), Qt::Vertical);
        QVERIFY(dash->methodPanel()->isCompact());

        w.resize(1440, 900);
        QTRY_COMPARE(dash->contentSplitter()->orientation(), Qt::Horizontal);
    }
};

QTEST_MAIN(TestMainWindow)
#include "tst_mainwindow.moc"
