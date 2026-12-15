// Phase 11 tests: the simulator page, used the way a person uses it.

#include <QCheckBox>
#include <QComboBox>
#include <QDropEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "pages/TopologyPage.h"
#include "topology/TopologyView.h"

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
    p.toBox()->setEditText(to);
}

} // namespace

class TestTopologyPage : public QObject
{
    Q_OBJECT

private slots:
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
        auto connectButton = [&] {
            for (QPushButton *x : page.findChildren<QPushButton *>()) {
                if (x->text() == QLatin1String("Connect"))
                    return x;
            }
            return static_cast<QPushButton *>(nullptr);
        }();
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
};

QTEST_MAIN(TestTopologyPage)
#include "tst_topologypage.moc"
