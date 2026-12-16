// Tests for movement in the interface (ui/Motion and the controls that use it):
//  - an action never waits for its movement,
//  - with animations switched off everything is at its end state at once,
//  - what moves comes to rest, and leaves nothing behind.

#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QtTest>

#include "ui/Motion.h"
#include "ui/Theme.h"
#include "widgets/HoldButton.h"
#include "widgets/Skeleton.h"
#include "widgets/ToggleSwitch.h"

namespace {

QWidget *part(const QWidget *of, const char *name)
{
    return of->findChild<QWidget *>(QLatin1String(name), Qt::FindDirectChildrenOnly);
}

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
