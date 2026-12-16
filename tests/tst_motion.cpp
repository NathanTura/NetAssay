// Tests for movement in the interface (ui/Motion and the controls that use it):
//  - an action never waits for its movement,
//  - with animations switched off everything is at its end state at once,
//  - what moves comes to rest, and leaves nothing behind.

#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QtTest>

#include "pages/DashboardPage.h"
#include "services/DiagnosticsService.h"
#include "ui/Motion.h"
#include "ui/Theme.h"
#include "widgets/HoldButton.h"
#include "widgets/Overview.h"
#include "widgets/Skeleton.h"
#include "widgets/ToggleSwitch.h"

namespace {

QWidget *part(const QWidget *of, const char *name)
{
    return of->findChild<QWidget *>(QLatin1String(name), Qt::FindDirectChildrenOnly);
}

// A ping as it was recorded, finished just now.
PingResult ping(const char *fixture)
{
    QFile file(QStringLiteral(NETMAN_TEST_FIXTURES "/") + QLatin1String(fixture));
    if (!file.open(QIODevice::ReadOnly))
        qFatal("no fixture");
    auto result = PingResult::fromEnvelope(QJsonDocument::fromJson(file.readAll()).object(), nullptr);
    result->collectedAt = QDateTime::currentDateTimeUtc();
    return *result;
}

// The Dashboard, and everything its connection showed while something moved.
struct PingWatch
{
    DashboardPage page;
    QSet<QString> movements;
    QStringList captions;

    PingWatch()
    {
        page.resize(1100, 700);
        page.show();
    }
    QString now(const char *part) const { return page.overview()->words(QLatin1String(part)); }
    void finish(const PingResult &result)
    {
        page.pingEnded();
        page.applyPing(result);
    }
    bool watchUntilStill()
    {
        QElapsedTimer time;
        time.start();
        bool moved = false;
        while (time.elapsed() < 6000) {
            QTest::qWait(8);
            movements << now("movement");
            if (captions.isEmpty() || captions.last() != now("caption"))
                captions << now("caption");
            moved = moved || now("movement") == QLatin1String("back") || now("movement") == QLatin1String("lost");
            if (moved && now("movement") == QLatin1String("still"))
                return true;
        }
        return false;
    }
};

} // namespace

class TestMotion : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { Theme::apply(*qApp); }
    void init() { Motion::overrideForTests(true); }
    void cleanup() { Motion::overrideForTests(std::nullopt); }

    void withoutAnimationsEverythingIsThereAtOnce()
    {
        Motion::overrideForTests(false);
        QObject owner;
        QList<double> steps;
        bool done = false;
        Motion::run(&owner, "x", 5000, [&](double t) { steps << t; }, [&] { done = true; });
        QCOMPARE(steps, QList<double>{1.0});
        QVERIFY(done);

        ToggleSwitch toggle(QStringLiteral("Live"));
        toggle.show();
        toggle.click();
        QCOMPARE(toggle.knobPosition(), 1.0);
        QCOMPARE(toggle.knobStretch(), 0.0);

        Skeleton skeleton(4);
        skeleton.show();
        QVERIFY(!skeleton.isMoving()); // the grey rows are there, nothing passes over them

        QWidget content;
        content.resize(200, 200);
        content.show();
        Motion::reveal(&content);
        QVERIFY(!part(&content, "curtain"));
    }

    void aNewMovementReplacesTheOldOne()
    {
        QObject owner;
        int first = 0;
        double second = 0;
        bool firstDone = false;
        Motion::run(&owner, "x", 60, [&](double) { ++first; }, [&] { firstDone = true; });
        Motion::run(&owner, "x", 60, [&](double t) { second = t; });
        const int before = first;
        QTRY_COMPARE(second, 1.0);
        QCOMPARE(first, before);
        QVERIFY(!firstDone);
        QTRY_VERIFY(owner.children().isEmpty()); // nothing is left behind
    }

    void aSwitchActsAtOnceAndItsKnobFollows()
    {
        ToggleSwitch toggle(QStringLiteral("Live"));
        toggle.show();
        QVERIFY(QTest::qWaitForWindowExposed(&toggle));
        QSignalSpy toggled(&toggle, &QCheckBox::toggled);
        QTest::mouseClick(&toggle, Qt::LeftButton, {}, QPoint(toggle.width() - 5, toggle.height() / 2)); // also on the words
        QCOMPARE(toggled.count(), 1);
        QVERIFY(toggle.isChecked()); // long before the knob arrives
        QVERIFY(toggle.knobPosition() < 1);
        QTRY_VERIFY(toggle.knobStretch() > 0.3); // squashed on the way
        QTRY_COMPARE(toggle.knobPosition(), 1.0);
        QCOMPARE(toggle.knobStretch(), 0.0); // and round again
        QTest::keyClick(&toggle, Qt::Key_Space);
        QVERIFY(!toggle.isChecked());
        toggle.grab();
    }

    void holdingConfirmsLettingGoCancelsAndAClickAsks()
    {
        HoldButton button(QStringLiteral("Clear history"));
        button.show();
        QVERIFY(QTest::qWaitForWindowExposed(&button));
        QSignalSpy held(&button, &HoldButton::held);
        QSignalSpy asked(&button, &HoldButton::questionNeeded);

        QTest::mousePress(&button, Qt::LeftButton);
        QTest::qWait(HoldButton::kHoldMs / 2);
        QVERIFY(button.progress() > 0.1);
        button.grab();
        QTest::mouseRelease(&button, Qt::LeftButton);
        QCOMPARE(held.count(), 0);
        QCOMPARE(asked.count(), 0); // begun and stopped: neither of the two
        QTRY_COMPARE(button.progress(), 0.0);

        QTest::mouseClick(&button, Qt::LeftButton);
        QCOMPARE(asked.count(), 1);
        QTest::keyClick(&button, Qt::Key_Space); // usable without a mouse
        QCOMPARE(asked.count(), 2);
        QCOMPARE(held.count(), 0);

        QTest::mousePress(&button, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(held.count(), 1, HoldButton::kHoldMs + 1000);
        QTest::mouseRelease(&button, Qt::LeftButton);
        QCOMPARE(held.count(), 1);
        QCOMPARE(asked.count(), 2);
    }

    void aBusyButtonShowsItsWorkButDoesNotDecideAnything()
    {
        QPushButton button(QStringLiteral("Run"));
        button.resize(90, 32);
        button.show();
        QVERIFY(QTest::qWaitForWindowExposed(&button));
        Motion::setBusy(&button, true);
        QVERIFY(Motion::isBusy(&button));
        QVERIFY(button.isEnabled()); // enabling stays with the page
        QCOMPARE(button.text(), QStringLiteral("Run"));
        QVERIFY(part(&button, "buttonCover")->isVisible());
        button.grab();

        Motion::setBusy(&button, false);
        QVERIFY(!Motion::isBusy(&button));
        QSignalSpy clicked(&button, &QPushButton::clicked);
        QTest::mouseClick(&button, Qt::LeftButton); // works at once, even while the ring fades
        QCOMPARE(clicked.count(), 1);
        QTRY_VERIFY(!part(&button, "buttonCover")->isVisible());

        Motion::confirm(&button);
        QVERIFY(part(&button, "buttonCover")->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(!part(&button, "buttonCover")->isVisible(), 3000);
        Motion::setBusy(&button, true); // new work right after a tick
        Motion::confirm(&button);
        Motion::setBusy(&button, true);
        QVERIFY(Motion::isBusy(&button));
    }

    void anIconComesBackAfterTheTick()
    {
        QPushButton copy;
        copy.setIcon(Theme::icon(QStringLiteral("copy"), &Theme::Palette::ink));
        copy.setIconSize({16, 16});
        copy.show();
        const QImage before = copy.icon().pixmap(16, 16).toImage();
        Motion::confirm(&copy);
        QTest::qWait(400);
        QVERIFY(copy.icon().pixmap(16, 16).toImage() != before);
        Motion::confirm(&copy); // twice in a row must not keep the tick as the icon
        QTRY_VERIFY_WITH_TIMEOUT(copy.icon().pixmap(16, 16).toImage() == before, 4000);
    }

    void theLineUnderTheTabsTravelsButTheTabIsOpenAtOnce()
    {
        QTabWidget tabs;
        tabs.addTab(new QLabel(QStringLiteral("one")), QStringLiteral("Ping"));
        auto *second = new QLabel(QStringLiteral("two"));
        tabs.addTab(second, QStringLiteral("Traceroute"));
        tabs.show();
        QVERIFY(QTest::qWaitForWindowExposed(&tabs));
        QWidget *line = part(tabs.tabBar(), "tabLine");
        QVERIFY(line); // every tab bar gets one by itself
        QTRY_VERIFY(line->width() == tabs.tabBar()->width());
        const QPoint at = tabs.tabBar()->tabRect(1).center();
        QTest::mouseClick(tabs.tabBar(), Qt::LeftButton, {}, at); // through the line
        QCOMPARE(tabs.currentIndex(), 1);
        QVERIFY(second->isVisible());
        tabs.grab();
    }

    void newContentCanBeUsedWhileItIsUncovered()
    {
        QWidget content;
        auto *layout = new QVBoxLayout(&content);
        auto *button = new QPushButton(QStringLiteral("Use me"));
        layout->addWidget(button);
        content.resize(200, 120);
        content.show();
        QVERIFY(QTest::qWaitForWindowExposed(&content));
        Motion::reveal(&content);
        QVERIFY(part(&content, "curtain"));
        QVERIFY(part(&content, "curtain")->testAttribute(Qt::WA_TransparentForMouseEvents));
        QSignalSpy clicked(button, &QPushButton::clicked);
        QTest::mouseClick(button, Qt::LeftButton);
        QCOMPARE(clicked.count(), 1);
        QTRY_VERIFY(!part(&content, "curtain"));
    }

    void aPingWithoutAnimationsShowsItsResultAtOnce()
    {
        Motion::overrideForTests(false);
        PingWatch w;
        w.page.pingStarted();
        QCOMPARE(w.now("movement"), QStringLiteral("still"));
        w.finish(ping("ping_ok_recorded.json"));
        QTRY_COMPARE(w.now("caption"), QStringLiteral("28 ms"));
        QCOMPARE(w.now("movement"), QStringLiteral("still"));
        w.page.pingStarted();
        w.finish(ping("ping_noreply_recorded.json"));
        QTRY_COMPARE(w.now("caption"), QStringLiteral("No answer"));
        QCOMPARE(w.now("movement"), QStringLiteral("still"));
    }

    void anAnswerComesBackOnlyAfterItArrivedAndCountsToTheRealTime()
    {
        PingWatch w;
        w.page.pingStarted();
        for (int i = 0; i < 24; ++i) { // longer than one packet needs
            QTest::qWait(50);
            QCOMPARE(w.now("movement"), QStringLiteral("out"));
            QCOMPARE(w.now("caption"), QString());
        }
        w.finish(ping("ping_ok_recorded.json"));
        QVERIFY(w.watchUntilStill());
        QVERIFY(w.movements.contains(QStringLiteral("back")));
        QVERIFY(!w.movements.contains(QStringLiteral("lost")));
        QVERIFY(w.captions.size() > 3); // it counted
        double last = -1;
        for (const QString &s : std::as_const(w.captions)) {
            if (s.isEmpty())
                continue;
            const double ms = s.chopped(3).toDouble();
            QVERIFY2(ms > last && ms <= 28, qPrintable(s));
            last = ms;
        }
        QCOMPARE(w.captions.last(), QStringLiteral("28 ms"));
    }

    void aLostPingBringsNothingBackAndNoNumber()
    {
        PingWatch w;
        w.page.pingStarted();
        QTest::qWait(100);
        w.finish(ping("ping_noreply_recorded.json"));
        QVERIFY(w.watchUntilStill());
        QVERIFY(w.movements.contains(QStringLiteral("lost")));
        QVERIFY(!w.movements.contains(QStringLiteral("back")));
        QVERIFY(!w.movements.contains(QStringLiteral("fill")));
        QCOMPARE(w.captions, (QStringList{QString(), QStringLiteral("No answer")}));
    }

    // The script itself failed: the older value stays on the page, but it is no new answer.
    void withoutAPingAnswerButAWorkingWebNoTimeIsShown()
    {
        Overview overview;
        overview.resize(1000, 700);
        overview.show();
        overview.setPinging(true);
        QTest::qWait(100);
        OverviewData d;
        d.reach.state = MeasurementState::Ok;
        d.reach.value = QStringLiteral("No (0/4 replies)");
        d.target = QStringLiteral("1.1.1.1");
        d.webOnly = true;
        overview.setPinging(false);
        overview.setData(d);
        QStringList movements;
        QTRY_VERIFY((movements << overview.words(QStringLiteral("movement"))).last() == QLatin1String("still"));
        QVERIFY(!movements.contains(QStringLiteral("back"))); // no ping came back
        QTRY_COMPARE(overview.words(QStringLiteral("caption")), QStringLiteral("Web works"));
    }

    void packetsKeepPassingOnlyWhileTheConnectionWorks()
    {
        const auto flow = [](const PingWatch &w) { return w.page.overview()->words(QStringLiteral("flow")); };
        PingWatch w;
        QCOMPARE(flow(w), QStringLiteral("none")); // nothing is known yet
        w.finish(ping("ping_ok_recorded.json"));
        QTRY_COMPARE(flow(w), QStringLiteral("flowing"));
        QTest::qWait(300);
        QCOMPARE(flow(w), QStringLiteral("flowing")); // it does not end by itself
        w.page.hide();
        QCOMPARE(flow(w), QStringLiteral("none"));
        w.page.show();
        QTRY_COMPARE(flow(w), QStringLiteral("flowing"));
        ScriptResult broken; // the script fails: the old answer is kept, but it is old
        broken.outcome = ScriptResult::Outcome::ScriptError;
        broken.message = QStringLiteral("no answer within 20 s");
        w.page.applyPingFailure(broken);
        QTRY_COMPARE(flow(w), QStringLiteral("none"));
        QTRY_VERIFY(w.page.overview()->words(QStringLiteral("status")).contains(QStringLiteral("refresh for the current state")));
        w.finish(ping("ping_noreply_recorded.json"));
        QTRY_COMPARE(flow(w), QStringLiteral("none"));
    }

    void anOlderValueIsNotShownAsANewAnswer()
    {
        PingWatch w;
        w.page.pingStarted();
        w.finish(ping("ping_ok_recorded.json"));
        QVERIFY(w.watchUntilStill());
        w.movements.clear();
        w.page.pingStarted();
        ScriptResult failed;
        failed.message = QStringLiteral("timed out");
        w.page.pingEnded();
        w.page.applyPingFailure(failed);
        QVERIFY(w.watchUntilStill());
        QVERIFY(!w.movements.contains(QStringLiteral("back")));
        QCOMPARE(w.now("caption"), QStringLiteral("28 ms"));
    }

    void aPingStopsMovingWhenThePageIsHiddenAndCanBeInterrupted()
    {
        PingWatch w;
        w.page.pingStarted();
        QCOMPARE(w.now("movement"), QStringLiteral("out"));
        w.page.hide();
        QCOMPARE(w.now("movement"), QStringLiteral("still"));
        w.page.show(); // it is still running
        QCOMPARE(w.now("movement"), QStringLiteral("out"));
        w.finish(ping("ping_ok_recorded.json"));
        QTRY_COMPARE(w.now("movement"), QStringLiteral("back"));
        w.page.pingStarted();
        QCOMPARE(w.now("movement"), QStringLiteral("out"));
        QCOMPARE(w.now("caption"), QStringLiteral("28 ms")); // the result that was there, whole
        w.page.hide();
        w.finish(ping("ping_noreply_recorded.json"));
        QTRY_COMPARE(w.now("caption"), QStringLiteral("No answer"));
        QCOMPARE(w.now("movement"), QStringLiteral("still"));
    }

    void theWindowIsDimmedOnlyWhileADialogIsOpen()
    {
        QWidget window;
        window.resize(300, 200);
        window.show();
        {
            QDialog dialog(&window);
            Motion::stage(&window, &dialog);
            QVERIFY(part(&window, "stageDim"));
            dialog.show();
            window.grab();
            dialog.accept();
            QTRY_VERIFY(!part(&window, "stageDim"));
        }
        Motion::overrideForTests(false);
        QDialog quick(&window);
        Motion::stage(&window, &quick); // dimming is information, so it stays without animations
        QVERIFY(part(&window, "stageDim"));
        quick.show();
        quick.reject();
        QTRY_VERIFY(!part(&window, "stageDim"));
    }
};

QTEST_MAIN(TestMotion)
#include "tst_motion.moc"
