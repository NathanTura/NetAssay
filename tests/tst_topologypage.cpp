// Tests: the simulator page, used the way a person uses it.

#include <QCheckBox>
#include <QComboBox>
#include <QDropEvent>
#include <QMenu>
#include <QContextMenuEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "pages/TopologyPage.h"
#include "topology/ExecutionPanel.h"
#include "topology/TopologyInspector.h"
#include "topology/TopologyToolBar.h"
#include "topology/TopologyView.h"
#include "ui/Theme.h"

using namespace Topo;

namespace {

int idOf(const TopologyPage &p, const char *name) { return p.network().deviceByName(QString::fromLatin1(name))->id; }

QPoint viewPos(const TopologyPage &p, int device)
{
    return p.view()->mapFromScene(p.network().device(device)->pos);
}

void edit(TopologyPage &p, const char *field, const QString &text)
{
    auto *e = p.inspector()->findChild<QLineEdit *>(QLatin1String(field));
    QVERIFY2(e, field);
    e->setText(text);
    emit e->editingFinished();
}

QString fieldProblem(const TopologyPage &p)
{
    for (const QLabel *l : p.inspector()->findChildren<QLabel *>(QStringLiteral("validationText"))) {
        if (!l->isHidden())
            return l->text();
    }
    return {};
}

void choose(TopologyPage &p, const char *from, const QString &to)
{
    p.fromBox()->setCurrentIndex(p.fromBox()->findText(QString::fromLatin1(from)));
    p.chooseTarget(to);
}

} // namespace

class TestTopologyPage : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { Theme::apply(*qApp); } // sizes as in the real program

    void buttonsAddDevices()
    {
        TopologyPage page;
        page.resize(1100, 760);
        page.show();
        for (const char *name : {"addPC", "addLaptop", "addServer", "addSwitch", "addRouter", "addPC"})
            page.findChild<QPushButton *>(QLatin1String(name))->click();
        QCOMPARE(page.network().devices().size(), 6);
        QCOMPARE(page.view()->selectedDevice(), idOf(page, "PC2")); // the newest is selected
        // None lies on top of another one.
        for (const Device &a : page.network().devices()) {
            for (const Device &b : page.network().devices())
                QVERIFY(a.id == b.id || QLineF(a.pos, b.pos).length() > 80);
        }
    }

    void aDeviceCanBeDroppedOnTheWorkspace()
    {
        TopologyPage page;
        page.resize(1100, 760);
        page.show();
        QMimeData mime;
        mime.setData(QLatin1String(kDeviceMime), QByteArray::number(int(DeviceType::Router)));
        const QPoint at(150, 100);
        QDragEnterEvent enter(QPointF(at), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page.view()->viewport(), &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page.view()->viewport(), &drop);
        QCOMPARE(page.network().devices().size(), 1);
        QCOMPARE(page.network().devices().first().type, DeviceType::Router);
        QVERIFY(QLineF(page.network().devices().first().pos, page.view()->mapToScene(at)).length() < TopologyView::kGrid); // on the nearest dot
    }

    void connectingWithTheMouse()
    {
        TopologyPage page;
        page.resize(1100, 760);
        page.show();
        page.addDevice(DeviceType::Pc, {-150, 0});
        page.addDevice(DeviceType::Laptop, {150, 0});
        page.addDevice(DeviceType::Pc, {0, 120});
        const int a = idOf(page, "PC1"), b = idOf(page, "Laptop1"), c = idOf(page, "PC2");
        QPushButton *connectButton = page.toolBar()->connectButton();
        connectButton->click();
        QVERIFY(page.view()->connectMode());
        QTest::mouseClick(page.view()->viewport(), Qt::LeftButton, {}, viewPos(page, a));
        QTest::mouseClick(page.view()->viewport(), Qt::LeftButton, {}, viewPos(page, b));
        QCOMPARE(page.network().links().size(), 1);

        // The only port of PC1 is taken: refused, with the reason.
        QTest::mouseClick(page.view()->viewport(), Qt::LeftButton, {}, viewPos(page, a));
        QTest::mouseClick(page.view()->viewport(), Qt::LeftButton, {}, viewPos(page, c));
        QCOMPARE(page.network().links().size(), 1);
        QVERIFY(page.resultIsFailure());
        QVERIFY(page.resultText().contains(QStringLiteral("already in use")));

        QTest::keyClick(page.view(), Qt::Key_Escape);
        QVERIFY(!page.view()->connectMode());
        QVERIFY(!connectButton->isChecked());
    }

    void aCableIsPulledFromADevice()
    {
        TopologyPage page;
        page.resize(1100, 760);
        page.show();
        page.addDevice(DeviceType::Switch, {-160, 0});
        page.addDevice(DeviceType::Pc, {160, 0});
        page.addDevice(DeviceType::Pc, {0, 140});
        const int sw = idOf(page, "SW1"), a = idOf(page, "PC1"), b = idOf(page, "PC2");
        QVERIFY(sw && a && b);
        QWidget *port = page.view()->viewport();
        const QPointF before = page.network().device(sw)->pos;

        // Drag from the handle to a device.
        QTest::mousePress(port, Qt::LeftButton, {}, page.view()->handleOf(sw));
        QVERIFY(page.view()->isPullingCable());
        QTest::mouseMove(port, viewPos(page, a));
        QTest::mouseRelease(port, Qt::LeftButton, {}, viewPos(page, a));
        QCOMPARE(page.network().links().size(), 1);
        QVERIFY(page.network().links().first().touches(sw) && page.network().links().first().touches(a));
        QVERIFY(!page.view()->isPullingCable());
        QCOMPARE(page.network().device(sw)->pos, before); // the device stayed where it was

        // Click the handle, then the device.
        QTest::mouseClick(port, Qt::LeftButton, {}, page.view()->handleOf(sw));
        QVERIFY(page.view()->isPullingCable());
        QVERIFY(page.resultText().contains(QStringLiteral("click the device")));
        QTest::mouseClick(port, Qt::LeftButton, {}, viewPos(page, b));
        QCOMPARE(page.network().links().size(), 2);

        // Dropped on empty canvas or with Esc: nothing happens.
        QTest::mousePress(port, Qt::LeftButton, {}, page.view()->handleOf(sw));
        QTest::mouseRelease(port, Qt::LeftButton, {}, QPoint(15, port->height() - 15));
        QVERIFY(!page.view()->isPullingCable());
        page.view()->pullCable(sw);
        QTest::keyClick(page.view(), Qt::Key_Escape);
        QVERIFY(!page.view()->isPullingCable());
        QCOMPARE(page.network().links().size(), 2);

        // A taken port is refused with the reason, as with the Connect button.
        page.view()->pullCable(a);
        QTest::mouseClick(port, Qt::LeftButton, {}, viewPos(page, b));
        QCOMPARE(page.network().links().size(), 2);
        QVERIFY(page.resultIsFailure());
        page.undo();
        QCOMPARE(page.network().links().size(), 1);
    }

    void theRightClickMenuWorksOnWhatIsUnderTheMouse()
    {
        TopologyPage page;
        page.resize(1100, 760);
        page.show();
        page.addDevice(DeviceType::Switch, {-160, 0});
        page.addDevice(DeviceType::Pc, {160, 0});
        page.connectDevices(idOf(page, "SW1"), idOf(page, "PC1"));
        QWidget *port = page.view()->viewport();
        // Opens the menu at this place and chooses the action that starts with these words.
        const auto choose = [&](const QPoint &at, const QString &words) {
            QTest::mousePress(port, Qt::RightButton, {}, at);
            QContextMenuEvent ask(QContextMenuEvent::Mouse, at, port->mapToGlobal(at));
            QCoreApplication::sendEvent(port, &ask);
            QTest::mouseRelease(port, Qt::RightButton, {}, at);
            auto *menu = page.findChild<QMenu *>(QStringLiteral("topologyMenu"));
            if (!menu)
                return false;
            bool found = false;
            for (QAction *a : menu->actions()) {
                if (!found && a->isEnabled() && a->text().startsWith(words)) {
                    found = true;
                    a->trigger();
                }
            }
            delete menu;
            return found;
        };

        const QPoint pc = viewPos(page, idOf(page, "PC1"));
        QVERIFY(choose(pc, QStringLiteral("Edit PC1")));
        QCOMPARE(page.view()->selectedDevice(), idOf(page, "PC1"));
        auto *name = page.inspector()->findChild<QLineEdit *>(QStringLiteral("deviceName"));
        QVERIFY(name);
        QCOMPARE(name->selectedText(), QStringLiteral("PC1")); // ready to type over

        const QPoint cable = page.view()->mapFromScene(QPointF(0, 0));
        QVERIFY(choose(cable, QStringLiteral("Switch the cable off")));
        QVERIFY(!page.network().links().first().up);
        QVERIFY(choose(cable, QStringLiteral("Switch the cable on")));
        QVERIFY(page.network().links().first().up);
        QVERIFY(choose(cable, QStringLiteral("Delete the cable")));
        QVERIFY(page.network().links().isEmpty());
        QCOMPARE(page.network().devices().size(), 2);
        page.undo();

        QVERIFY(choose(viewPos(page, idOf(page, "SW1")), QStringLiteral("Remove its cables")));
        QVERIFY(page.network().links().isEmpty());
        QVERIFY(!choose(viewPos(page, idOf(page, "SW1")), QStringLiteral("Remove its cables"))); // none left: greyed out
        QVERIFY(choose(viewPos(page, idOf(page, "SW1")), QStringLiteral("Connect a cable")));
        QVERIFY(page.view()->isPullingCable());
        QTest::mouseClick(port, Qt::LeftButton, {}, viewPos(page, idOf(page, "PC1")));
        QCOMPARE(page.network().links().size(), 1);

        QVERIFY(choose(viewPos(page, idOf(page, "PC1")), QStringLiteral("Delete")));
        QCOMPARE(page.network().devices().size(), 1);
        QVERIFY(choose(QPoint(60, port->height() - 60), QStringLiteral("Add router here")));
        QCOMPARE(page.network().devices().last().type, DeviceType::Router);

        QTest::mouseDClick(port, Qt::LeftButton, {}, viewPos(page, idOf(page, "SW1")));
        QCOMPARE(page.view()->selectedDevice(), idOf(page, "SW1"));
    }

    void draggingMovesADeviceAndUndoBringsItBack()
    {
        TopologyPage page;
        page.resize(1100, 760);
        page.show();
        page.addDevice(DeviceType::Pc, {0, 0});
        const int id = idOf(page, "PC1");
        const QPoint from = viewPos(page, id);
        QWidget *port = page.view()->viewport();
        QTest::mousePress(port, Qt::LeftButton, {}, from);
        QTest::mouseMove(port, from + QPoint(40, 30));
        QTest::mouseMove(port, from + QPoint(90, 60));
        QTest::mouseRelease(port, Qt::LeftButton, {}, from + QPoint(90, 60));
        QVERIFY(page.network().device(id)->pos.x() > 50);
        page.undo();
        QCOMPARE(page.network().device(id)->pos, QPointF(0, 0));
        page.redo();
        QVERIFY(page.network().device(id)->pos.x() > 50);
    }

    void aNetworkBuiltByHandWorks()
    {
        TopologyPage page;
        page.addDevice(DeviceType::Pc, {-150, 0});
        edit(page, "ip", QStringLiteral("10.0.0.1"));
        page.addDevice(DeviceType::Pc, {150, 0});
        edit(page, "ip", QStringLiteral("10.0.0.2"));
        edit(page, "mask", QStringLiteral("/24"));
        page.connectDevices(idOf(page, "PC1"), idOf(page, "PC2"));
        choose(page, "PC1", QStringLiteral("10.0.0.2"));
        page.sendPing();
        QVERIFY2(!page.resultIsFailure(), qPrintable(page.resultText()));
        QVERIFY(page.resultText().startsWith(QStringLiteral("Simulated:")));
        QVERIFY(page.stepList()->count() > 4);
        QVERIFY(page.view()->isPlaying());

        // A change makes the old result void.
        page.view()->selectDevice(idOf(page, "PC2"));
        edit(page, "ip", QStringLiteral("10.0.0.3"));
        QCOMPARE(page.stepList()->count(), 0);
        QVERIFY(!page.view()->isPlaying());
        QVERIFY(page.resultText().contains(QStringLiteral("changed")));
    }

    void wrongSettingsAreExplainedAndNotTaken()
    {
        TopologyPage page;
        page.loadExample(0);
        const int pc1 = idOf(page, "PC1");
        page.view()->selectDevice(pc1);
        const QJsonObject before = page.network().toJson();
        edit(page, "ip", QStringLiteral("192.168.1.999"));
        QVERIFY(fieldProblem(page).contains(QStringLiteral("not an IPv4 address")));
        edit(page, "mask", QStringLiteral("255.0.255.0"));
        QVERIFY(fieldProblem(page).contains(QStringLiteral("not a subnet mask")));
        edit(page, "deviceName", QStringLiteral("PC2"));
        QVERIFY(fieldProblem(page).contains(QStringLiteral("already called")));
        QCOMPARE(page.network().toJson(), before);
        edit(page, "gateway", QString()); // clearing is allowed
        QVERIFY(fieldProblem(page).isEmpty());
        QVERIFY(!page.network().device(pc1)->gateway);
        page.undo();
        QCOMPARE(page.network().toJson(), before);
    }

    void routerRoutesAndCableSwitch()
    {
        TopologyPage page;
        page.loadExample(1);
        const int r1 = idOf(page, "R1");
        page.view()->selectDevice(r1);
        auto *routes = page.inspector()->findChild<QPlainTextEdit *>(QStringLiteral("routes"));
        QVERIFY(routes);
        QCOMPARE(routes->toPlainText(), QStringLiteral("10.0.2.0/24 via 10.0.12.2"));
        const auto leave = [](QWidget *w) {
            QFocusEvent out(QEvent::FocusOut);
            QApplication::sendEvent(w, &out);
        };
        routes->setPlainText(QStringLiteral("nonsense"));
        leave(routes);
        QVERIFY(fieldProblem(page).contains(QStringLiteral("Route line 1")));
        QCOMPARE(page.network().device(r1)->routes.size(), 1);
        routes->setPlainText(QString());
        leave(routes);
        QCOMPARE(page.network().device(r1)->routes.size(), 0);
        choose(page, "PC1", QStringLiteral("10.0.2.10"));
        page.sendPing();
        QVERIFY(page.resultText().contains(QStringLiteral("R1 has no route")));
        page.undo();
        choose(page, "PC1", QStringLiteral("10.0.2.10"));
        page.sendPing();
        QVERIFY2(!page.resultIsFailure(), qPrintable(page.resultText()));

        page.view()->selectLink(page.network().links().first().id);
        page.inspector()->findChild<QCheckBox *>(QStringLiteral("linkUp"))->click();
        QVERIFY(!page.network().links().first().up);
        page.sendPing();
        QVERIFY(page.resultText().contains(QStringLiteral("no working cable")));
    }

    void switchShowsItsMacTable()
    {
        TopologyPage page;
        page.loadExample(0);
        page.view()->selectDevice(idOf(page, "SW1"));
        const auto table = [&page] {
            for (const QLabel *l : page.inspector()->findChildren<QLabel *>()) {
                if (l->property("role") == QLatin1String("macTable"))
                    return l->text();
            }
            return QString();
        };
        QVERIFY(table().startsWith(QStringLiteral("Empty")));
        choose(page, "PC1", QStringLiteral("192.168.1.11"));
        page.sendPing();
        QCOMPARE(table().count(QStringLiteral("02:00:00")), 2);
    }

    void problemsAreListedAndLeadToTheDevice()
    {
        TopologyPage page;
        page.loadExample(0);
        QCOMPARE(page.problemList()->item(0)->text(), QStringLiteral("No problems found in the settings."));
        page.loadExample(2);
        QCOMPARE(page.problemList()->count(), 1);
        QListWidgetItem *item = page.problemList()->item(0);
        QVERIFY(item->text().startsWith(QStringLiteral("Error")));
        emit page.problemList()->itemClicked(item);
        QCOMPARE(page.view()->selectedDevice(), idOf(page, "PC2"));
    }

    void deletingIsUndoable()
    {
        TopologyPage page;
        page.loadExample(0);
        const QJsonObject before = page.network().toJson();
        page.view()->selectDevice(idOf(page, "R1"));
        QTest::keyClick(page.view(), Qt::Key_Delete);
        QCOMPARE(page.network().devices().size(), 6);
        QCOMPARE(page.network().links().size(), 4);
        page.undo();
        QCOMPARE(page.network().toJson(), before);
    }

    void severalDevicesAreSelectedMovedAndDeletedTogether()
    {
        TopologyPage page;
        page.resize(1200, 800);
        page.show();
        page.addDevice(DeviceType::Pc, {-100, 0});
        page.addDevice(DeviceType::Pc, {100, 0});
        page.addDevice(DeviceType::Switch, {0, 300});
        page.view()->fitAll();
        QWidget *port = page.view()->viewport();
        const QPoint a = viewPos(page, idOf(page, "PC1")) - QPoint(60, 50);
        const QPoint b = viewPos(page, idOf(page, "PC2")) + QPoint(60, 60);
        QTest::mousePress(port, Qt::LeftButton, {}, a);
        QTest::mouseMove(port, (a + b) / 2);
        QTest::mouseMove(port, b);
        QTest::mouseRelease(port, Qt::LeftButton, {}, b);
        QCOMPARE(page.view()->selectedDevices().size(), 2);
        QVERIFY(!page.view()->picture().isNull());
        QCOMPARE(page.view()->selectedDevices().size(), 2); // the picture left it alone
        page.deleteSelected();
        QCOMPARE(page.network().devices().size(), 1);
        page.undo();
        QCOMPARE(page.network().devices().size(), 3);
        QVERIFY(TopologyPage().view()->picture().isNull());
    }

    void keyboardAloneIsEnough()
    {
        TopologyPage page;
        page.loadExample(0);
        page.view()->selectDevice(idOf(page, "PC1"));
        const qreal x = page.network().device(idOf(page, "PC1"))->pos.x();
        QTest::keyClick(page.view(), Qt::Key_Right);
        QCOMPARE(page.network().device(idOf(page, "PC1"))->pos.x(), x + TopologyView::kGrid);
        QTest::keyClick(page.view(), Qt::Key_Space);
        QCOMPARE(page.view()->selectedDevice(), idOf(page, "Laptop1"));
    }

    void theAnimationPlaysToTheEnd()
    {
        TopologyPage page;
        page.show();
        page.loadExample(1);
        page.view()->setFocus();
        QSignalSpy shown(page.view(), &TopologyView::stepShown);
        QSignalSpy done(page.view(), &TopologyView::playingFinished);
        choose(page, "PC1", QStringLiteral("10.0.1.1"));
        page.sendPing();
        const int steps = page.stepList()->count();
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 20000);
        QCOMPARE(shown.count(), steps);
        QCOMPARE(page.stepList()->currentRow(), steps - 1);
        // Changing the network in the middle of an animation is safe.
        page.sendPing();
        QTest::qWait(700);
        page.setNetwork({});
        QTest::qWait(600);
        QVERIFY(!page.view()->isPlaying());
    }

    void theWorkspaceIsKeptAndDamagedFilesAreNotOverwritten()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("sub/workspace.json"));
        {
            TopologyPage page;
            QVERIFY(page.setStorage(file).isEmpty());
            page.loadExample(1);
        }
        {
            TopologyPage page;
            QVERIFY(page.setStorage(file).isEmpty());
            QCOMPARE(page.network().toJson(), examples().at(1).network.toJson());
        }
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("damaged");
        f.close();
        TopologyPage page;
        QVERIFY(!page.setStorage(file).isEmpty());
        QVERIFY(page.resultIsFailure());
        page.loadExample(0);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("damaged"));
    }

    void anOccupiedPortIsExplainedAndShown()
    {
        TopologyPage page;
        page.loadExample(0);
        const int pc1 = idOf(page, "PC1");
        const int cable = page.network().linkAt(pc1, 0)->id;
        const QJsonObject before = page.network().toJson();
        page.connectDevices(pc1, idOf(page, "PC2"));
        QVERIFY(page.resultIsFailure());
        QVERIFY(page.resultText().contains(QStringLiteral("already in use")));
        QVERIFY2(page.resultText().startsWith(QStringLiteral("PC1 eth0 is")) && page.resultText().contains(QStringLiteral("SW1 f0/")), qPrintable(page.resultText()));
        QCOMPARE(page.view()->pointedOutLink(), cable);
        QCOMPARE(page.network().toJson(), before);
        page.view()->selectLink(cable);
        page.deleteSelected();
        QCOMPARE(page.view()->pointedOutLink(), 0);
        page.connectDevices(pc1, idOf(page, "PC2")); // still refused: PC2 is taken as well
        QVERIFY(page.resultText().contains(QStringLiteral("PC2 eth0")));
    }

    void theToolbarDoesWhatItSays()
    {
        TopologyPage page;
        page.resize(1100, 760);
        page.show();
        TopologyToolBar *bar = page.toolBar();
        page.loadExample(0);
        emit bar->toolChosen(TopologyView::Tool::Move);
        QCOMPARE(page.view()->tool(), TopologyView::Tool::Move);
        bar->connectButton()->click();
        QVERIFY(page.view()->connectMode());
        bar->connectButton()->click();
        QCOMPARE(page.view()->tool(), TopologyView::Tool::Select);
        page.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&page));
        page.view()->setFocus();
        QTest::keyClick(page.view(), Qt::Key_C);
        QTRY_VERIFY(page.view()->connectMode());
        QTest::keyClick(page.view(), Qt::Key_V);
        QTRY_VERIFY(!page.view()->connectMode());

        emit bar->zoomRequested(2.0);
        QVERIFY(qAbs(page.view()->zoom() - 2.0) < 0.01);
        emit bar->zoomRequested(50);
        QVERIFY(page.view()->zoom() <= TopologyView::kMaxZoom + 0.01);
        emit bar->fitRequested();
        QVERIFY(page.view()->zoom() <= 1.41);
        const QRect seen = page.view()->viewport()->rect();
        for (const Device &d : page.network().devices())
            QVERIFY2(seen.contains(page.view()->mapFromScene(d.pos)), qPrintable(d.name));

        page.view()->selectDevice(idOf(page, "PC1"));
        emit bar->deleteRequested();
        QVERIFY(!page.network().deviceByName(QStringLiteral("PC1")));
        emit bar->undoRequested();
        QVERIFY(page.network().deviceByName(QStringLiteral("PC1")));
        emit bar->redoRequested();
        QVERIFY(!page.network().deviceByName(QStringLiteral("PC1")));
        emit bar->undoRequested();

        choose(page, "PC1", QStringLiteral("192.168.1.11"));
        auto *run = page.findChild<QPushButton *>(QStringLiteral("sendPing"));
        run->click();
        QVERIFY(page.view()->isPlaying());
        QVERIFY(!page.resultIsFailure());
        run->click(); // now it says Stop
        QVERIFY(!page.view()->isPlaying());
        QVERIFY(page.stepList()->count() > 3);
        QVERIFY(page.execution()->output()->toPlainText().contains(QStringLiteral("PC1")));
    }

    void bothListsAreTheSame()
    {
        TopologyPage page;
        page.resize(1300, 800);
        page.show();
        QVERIFY(!page.toBox()->isEnabled()); // nothing drawn yet
        page.loadExample(0);
        QComboBox *from = page.fromBox(), *to = page.toBox();
        const auto names = [](const QComboBox *box) {
            QStringList all;
            for (int i = 0; i < box->count(); ++i)
                all << box->itemText(i);
            return all;
        };
        QCOMPARE(names(from), names(to));
        QVERIFY(names(to).contains(QStringLiteral("PC2")));
        for (const int wide : {1695, 1300, 1055, 820, 675}) {
            page.resize(wide, 700);
            QCOMPARE(from->size(), to->size());
            page.toolBar()->setPlaying(true); // Stop instead of Run: nothing else changes its size
            const QSize before = from->size();
            page.toolBar()->setPlaying(false);
            QCOMPARE(from->size(), before);
        }
        QVERIFY(!to->isEditable());

        // The chosen device stays chosen when it gets another address, and is pinged there.
        to->setCurrentIndex(to->findText(QStringLiteral("PC2")));
        page.view()->selectDevice(idOf(page, "PC2"));
        edit(page, "ip", QStringLiteral("192.168.2.77"));
        QCOMPARE(to->currentText(), QStringLiteral("PC2"));
        page.sendPing();
        QVERIFY2(!page.resultIsFailure(), qPrintable(page.resultText()));
        QVERIFY(page.execution()->output()->toPlainText().contains(QStringLiteral("192.168.2.77")));

        // By name: the list shows the device, the sender asks the DNS server.
        choose(page, "PC1", QStringLiteral("PC2"));
        QCOMPARE(to->currentText(), QStringLiteral("PC2"));
        page.sendPing();
        QVERIFY2(!page.resultIsFailure(), qPrintable(page.resultText()));
        QVERIFY(page.stepList()->item(0)->text().contains(QStringLiteral("DNS")) || page.execution()->output()->toPlainText().contains(QStringLiteral("DNS")));

        // An address nobody has, as simulations use it.
        choose(page, "PC1", QStringLiteral("192.168.2.99"));
        page.sendPing();
        QVERIFY(page.resultIsFailure());

        // A device without an address says so.
        page.addDevice(DeviceType::Laptop, {0, 300});
        to->setCurrentIndex(to->findText(QStringLiteral("Laptop2")));
        page.sendPing();
        QVERIFY(page.resultText().contains(QStringLiteral("Laptop2 has no address")));
    }

    void anEmptyCanvasOffersAStart()
    {
        TopologyPage page;
        page.resize(1100, 760);
        page.show();
        auto *example = page.findChild<QPushButton *>(QStringLiteral("topoStartExample"));
        QVERIFY(example && example->isVisible());
        const int low = page.execution()->height();
        example->click();
        QVERIFY(!example->isVisible());
        QVERIFY(!page.network().devices().isEmpty());
        page.sendPing();
        QVERIFY(page.execution()->height() > low + 40); // room for the steps
        page.setNetwork({});
        QVERIFY(example->isVisible());
    }

    void theMoveToolMovesTheView()
    {
        TopologyPage page;
        page.resize(1100, 760);
        page.show();
        page.loadExample(0);
        const QJsonObject before = page.network().toJson();
        page.view()->setTool(TopologyView::Tool::Move);
        QWidget *port = page.view()->viewport();
        const QPoint empty(12, port->height() - 12);
        const QPointF middle = page.view()->mapToScene(port->rect().center());
        QTest::mousePress(port, Qt::LeftButton, {}, empty);
        QTest::mouseMove(port, empty + QPoint(40, -30));
        QTest::mouseMove(port, empty + QPoint(80, -60));
        QTest::mouseRelease(port, Qt::LeftButton, {}, empty + QPoint(80, -60));
        QVERIFY(QLineF(middle, page.view()->mapToScene(port->rect().center())).length() > 30);
        QCOMPARE(page.network().toJson(), before);
    }

    void areasFoldAwayAndComeBack()
    {
        TopologyPage page;
        page.resize(1100, 700);
        page.show();
        page.loadExample(0);
        page.sendPing();
        const int wide = page.view()->width(), high = page.view()->height();
        page.setInspectorVisible(false);
        QVERIFY(page.view()->width() > wide + 150);
        page.editDevice(idOf(page, "PC1")); // needs it, so it opens
        QVERIFY(page.isInspectorVisible());
        QCOMPARE(page.view()->width(), wide);
        page.setPanelCollapsed(true);
        QVERIFY(page.view()->height() > high + 80);
        QCOMPARE(page.execution()->height(), page.execution()->collapsedHeight());
        page.setPanelCollapsed(false);
        QCOMPARE(page.view()->height(), high);
    }

    void everythingFitsAtCommonSizes_data()
    {
        QTest::addColumn<QSize>("window");
        QTest::newRow("1280x720") << QSize(1280, 720);
        QTest::newRow("1366x768") << QSize(1366, 768);
        QTest::newRow("1600x900") << QSize(1600, 900);
        QTest::newRow("1920x1080") << QSize(1920, 1080);
        QTest::newRow("smallest") << QSize(900, 580);
    }
    void everythingFitsAtCommonSizes()
    {
        QFETCH(QSize, window);
        TopologyPage page;
        page.resize(window.width() - 225, window.height() - 24); // beside the sidebar, above the status bar
        page.show();
        page.loadExample(0);
        page.view()->selectDevice(idOf(page, "R1"));
        QTest::qWait(30);
        QVERIFY2(page.minimumSizeHint().width() <= 675, qPrintable(QString::number(page.minimumSizeHint().width())));
        const QWidget *canvas = page.view(), *inspector = page.findChild<TopologyInspector *>();
        if (window.width() >= 1280)
            QVERIFY(canvas->width() > page.width() * 0.55 && canvas->height() > page.height() * 0.5);
        QVERIFY(inspector->width() >= 220 && inspector->width() <= page.width() * 0.4);
        // The parts stand beside each other, inside the page.
        const auto at = [&page](const QWidget *w) { return QRect(w->mapTo(&page, QPoint()), w->size()); };
        QVERIFY(!at(canvas).intersects(at(inspector)));
        QVERIFY(!at(canvas).intersects(at(page.execution())) && !at(canvas).intersects(at(page.toolBar())));
        for (const QWidget *w : {canvas, inspector, static_cast<const QWidget *>(page.execution()), static_cast<const QWidget *>(page.toolBar())})
            QVERIFY(page.rect().contains(at(w)));
        // No button of the toolbar is cut off or on top of another one.
        QList<QRect> taken;
        for (const QWidget *w : page.toolBar()->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
            if (w->isHidden() || w->isWindow())
                continue;
            QVERIFY2(page.toolBar()->rect().contains(w->geometry()), qPrintable(w->objectName()));
            for (const QRect &r : std::as_const(taken))
                QVERIFY2(!r.intersects(w->geometry()), qPrintable(w->objectName()));
            taken << w->geometry();
            if (const auto *b = qobject_cast<const QPushButton *>(w); b && !qobject_cast<const DeviceButton *>(w)) // those draw a smaller label
                QVERIFY2(b->width() >= b->fontMetrics().horizontalAdvance(b->text()), qPrintable(b->text()));
        }
    }

    void theEditorFollowsTheAppearance()
    {
        TopologyPage page;
        page.resize(1200, 800);
        page.show();
        page.loadExample(0);
        page.view()->selectDevice(idOf(page, "PC1"));
        page.sendPing();
        page.view()->stopPlaying();
        const int steps = page.stepList()->count();
        QWidget other;
        QVERIFY(&Theme::colors(&other) == &Theme::colors());
        // The share of dark pixels says which look is really painted.
        const auto darkness = [&page] {
            const QImage image = page.grab().toImage();
            int dark = 0, all = 0;
            for (int y = 0; y < image.height(); y += 7) {
                for (int x = 0; x < image.width(); x += 7, ++all)
                    dark += image.pixelColor(x, y).lightness() < 110;
            }
            return double(dark) / all;
        };
        QVERIFY2(darkness() < 0.15, qPrintable(QString::number(darkness())));
        Theme::setAppearance(AppSettings::Appearance::Dark);
        const double dark = darkness();
        Theme::setAppearance(AppSettings::Appearance::Light);
        QVERIFY2(dark > 0.85, qPrintable(QString::number(dark)));
        QVERIFY2(darkness() < 0.15, qPrintable(QString::number(darkness()))); // and back
        QCOMPARE(page.stepList()->count(), steps); // nothing was lost
    }

    void aChallengeGivesNothingAway()
    {
        TopologyPage page;
        page.startChallenge(ChallengeLevel::Easy);
        QVERIFY(page.problemList()->item(0)->text().startsWith(QStringLiteral("Hidden")));
        for (const Device &d : page.network().devices()) {
            page.view()->selectDevice(d.id);
            for (const Problem &p : Simulator::check(page.network())) {
                for (const QLabel *l : page.inspector()->findChildren<QLabel *>())
                    QVERIFY2(!l->text().contains(p.text), qPrintable(p.text));
            }
        }
    }
};

QTEST_MAIN(TestTopologyPage)
#include "tst_topologypage.moc"
