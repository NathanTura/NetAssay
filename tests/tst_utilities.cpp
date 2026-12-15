// Phase 12 tests: system information (recorded real output), file comparison,
// calendar and clock. Function only; the look is reviewed in the visual pass.

#include <QCalendarWidget>
#include <QCheckBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QTextCharFormat>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include "models/DiffModel.h"
#include "pages/UtilitiesPage.h"
#include "widgets/SubnetPanel.h"

namespace {

QJsonObject systemEnvelope()
{
    QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/system_info_recorded.json"));
    if (!f.open(QIODevice::ReadOnly))
        qFatal("missing fixture");
    return QJsonDocument::fromJson(f.readAll()).object();
}

FileComparison comparison(const QStringList &lines, const QJsonObject &more = {})
{
    QJsonObject data{{QStringLiteral("identical"), false}, {QStringLiteral("kind"), QStringLiteral("text")},
                     {QStringLiteral("size_a"), 10}, {QStringLiteral("size_b"), 12},
                     {QStringLiteral("first_difference_byte"), 5}, {QStringLiteral("only_line_endings"), false},
                     {QStringLiteral("lines"), QJsonArray::fromStringList(lines)}};
    for (auto it = more.begin(); it != more.end(); ++it)
        data.insert(it.key(), it.value());
    return *FileComparison::fromEnvelope({{QStringLiteral("script"), QStringLiteral("utilities/compare")},
                                          {QStringLiteral("data"), data}}, nullptr);
}

const QStringList kLines{QStringLiteral("=one"), QStringLiteral("-two"), QStringLiteral("-gone"), QStringLiteral("+TWO"),
                         QStringLiteral("=three"), QStringLiteral("+five")};

} // namespace

class TestUtilities : public QObject
{
    Q_OBJECT

private slots:
    void systemInfoIsParsedAndShown()
    {
        const auto info = SystemInfo::fromEnvelope(systemEnvelope(), nullptr);
        QVERIFY(info);
        QVERIFY(info->os.startsWith(QStringLiteral("Ubuntu")));
        QVERIFY(info->kernel.contains(QStringLiteral("WSL2")));
        QVERIFY(*info->memoryTotal > *info->memoryUsed);
        UtilitiesPage page(nullptr);
        page.showSystemInfo(*info);
        QCOMPARE(page.systemValue(QStringLiteral("Operating system")), info->os);
        QVERIFY(page.systemValue(QStringLiteral("Memory")).contains(QStringLiteral("GiB")));
        QVERIFY(page.systemValue(QStringLiteral("Uptime")).contains(info->upSince));
        page.showSystemInfo(*info); // reading again replaces the rows
        QCOMPARE(page.findChildren<QLabel *>(QStringLiteral("systemValue")).size(), 10);
    }

    void missingValuesAreUnavailableNotZero()
    {
        QJsonObject e = systemEnvelope();
        QJsonObject d = e.value(QStringLiteral("data")).toObject();
        for (const char *key : {"cpu", "memory", "uptime_s", "hostname"})
            d.insert(QLatin1String(key), QJsonValue());
        d.insert(QStringLiteral("disks"), QJsonArray());
        e.insert(QStringLiteral("data"), d);
        UtilitiesPage page(nullptr);
        page.showSystemInfo(*SystemInfo::fromEnvelope(e, nullptr));
        for (const char *key : {"Hostname", "Processor", "Processor details", "Memory", "Swap", "Disk", "Uptime"})
            QCOMPARE(page.systemValue(QString::fromLatin1(key)), QStringLiteral("Unavailable"));
        QVERIFY(!SystemInfo::fromEnvelope({}, nullptr));
    }

    void failureMarksOldValues()
    {
        UtilitiesPage page(nullptr);
        ScriptResult r;
        r.message = QStringLiteral("WSL is not running");
        page.showSystemInfoFailure(r);
        QCOMPARE(page.systemStatus(), QStringLiteral("Reading failed: WSL is not running"));
        page.showSystemInfo(*SystemInfo::fromEnvelope(systemEnvelope(), nullptr));
        page.showSystemInfoFailure(r);
        QVERIFY(page.systemStatus().contains(QStringLiteral("old")));
    }

    void linesArePairedSideBySide()
    {
        using K = DiffRow::Kind;
        const FileComparison c = comparison(kLines);
        QCOMPARE(c.rows.size(), 5);
        const QList<K> kinds{K::Same, K::Modified, K::Removed, K::Same, K::Added};
        for (int i = 0; i < kinds.size(); ++i)
            QCOMPARE(c.rows.at(i).kind, kinds.at(i));
        QCOMPARE(c.rows.at(1).a, QStringLiteral("two"));
        QCOMPARE(c.rows.at(1).b, QStringLiteral("TWO"));
        QCOMPARE(c.rows.at(3).lineA, 4); // "three" is line 4 in A and line 3 in B
        QCOMPARE(c.rows.at(3).lineB, 3);
        QCOMPARE(c.rows.at(4).lineA, 0);
        QCOMPARE(c.modified, 1);
        QCOMPARE(c.removed, 1);
        QCOMPARE(c.added, 1);
    }

    void pageShowsFiltersAndJumps()
    {
        UtilitiesPage page(nullptr);
        page.showComparison(comparison(kLines));
        QVERIFY(page.compareStatus().startsWith(QStringLiteral("1 modified, 1 removed, 1 added")));
        QCOMPARE(page.diffModel()->rowCount(), 5);
        auto *next = page.findChild<QPushButton *>(QStringLiteral("nextDifference"));
        next->click();
        QCOMPARE(page.diffTable()->currentIndex().row(), 1);
        next->click();
        QCOMPARE(page.diffTable()->currentIndex().row(), 4);
        next->click(); // starts again
        QCOMPARE(page.diffTable()->currentIndex().row(), 1);
        page.onlyDifferences()->setChecked(true);
        QCOMPARE(page.diffModel()->rowCount(), 3);
        QVERIFY(page.diffModel()->index(0, DiffModel::TextA).data(Qt::BackgroundRole).isValid());
    }

    void specialResultsAreExplained()
    {
        UtilitiesPage page(nullptr);
        page.showComparison(comparison({QStringLiteral("=a")}, {{QStringLiteral("identical"), true}, {QStringLiteral("first_difference_byte"), QJsonValue()}}));
        QVERIFY(page.compareStatus().contains(QStringLiteral("identical")));
        page.showComparison(comparison({}, {{QStringLiteral("kind"), QStringLiteral("binary")}}));
        QVERIFY(page.compareStatus().contains(QStringLiteral("byte 5")) && page.compareStatus().contains(QStringLiteral("not text")));
        page.showComparison(comparison({QStringLiteral("-a"), QStringLiteral("+a\r")}, {{QStringLiteral("only_line_endings"), true}}));
        QVERIFY(page.compareStatus().contains(QStringLiteral("line endings")));
        page.showComparison(comparison({QStringLiteral("=a")}));
        QVERIFY(page.compareStatus().contains(QStringLiteral("last line break")));
    }

    void subnetsAreCalculated()
    {
        SubnetPanel panel;
        const auto value = [&panel](const char *key) { return panel.value(QString::fromLatin1(key)); };
        panel.input()->setText(QStringLiteral("172.18.151.254/20"));
        QCOMPARE(value("Network"), QStringLiteral("172.18.144.0/20"));
        QCOMPARE(value("Subnet mask"), QStringLiteral("255.255.240.0"));
        QCOMPARE(value("First device"), QStringLiteral("172.18.144.1"));
        QCOMPARE(value("Last device"), QStringLiteral("172.18.159.254"));
        QCOMPARE(value("Broadcast"), QStringLiteral("172.18.159.255"));
        QCOMPARE(value("Usable addresses"), QStringLiteral("4,094"));
        QCOMPARE(value("Wildcard mask"), QStringLiteral("0.0.15.255"));
        QVERIFY(value("Kind").startsWith(QStringLiteral("Private")));
        panel.input()->setText(QStringLiteral("8.8.8.8 255.255.255.252"));
        QCOMPARE(value("Usable addresses"), QStringLiteral("2"));
        QCOMPARE(value("Kind"), QStringLiteral("Public"));
        panel.input()->setText(QStringLiteral("10.0.0.0/31"));
        QCOMPARE(value("Usable addresses"), QStringLiteral("2"));
        QCOMPARE(value("Broadcast"), QStringLiteral("none"));
        panel.input()->setText(QStringLiteral("10.0.0.5/32"));
        QCOMPARE(value("Usable addresses"), QStringLiteral("1"));
        panel.input()->setText(QStringLiteral("1.2.3.4/0"));
        QCOMPARE(value("Usable addresses"), QStringLiteral("4,294,967,294"));
        for (const char *bad : {"", "300.1.1.1/24", "10.0.0.1/33", "10.0.0.1 255.0.255.0", "hello"}) {
            panel.input()->setText(QString::fromLatin1(bad));
            QVERIFY2(!panel.problemText().isEmpty() && value("Network").isEmpty(), bad);
        }
        panel.input()->setText(QStringLiteral("192.168.1.10"));
        QCOMPARE(value("Network"), QStringLiteral("192.168.1.0/24")); // the usual prefix
        panel.resize(900, 500);
        panel.grab();
        QTest::mouseClick(panel.bits(), Qt::LeftButton, {}, QPoint(2, 10));
        QVERIFY(panel.input()->text().endsWith(QStringLiteral("/0")));
    }

    void filesCanBeDroppedOntoTheComparison()
    {
        QTemporaryDir dir;
        const auto make = [&dir](const char *name) {
            QFile f(dir.filePath(QString::fromLatin1(name)));
            return f.open(QIODevice::WriteOnly) ? QUrl::fromLocalFile(f.fileName()) : QUrl();
        };
        const QUrl a = make("a.txt"), b = make("b.txt");
        UtilitiesPage page(nullptr);
        const auto drop = [&page](const QList<QUrl> &urls) {
            QMimeData data;
            data.setUrls(urls);
            // As with a mouse: without an accepted "enter" there is no drop.
            QDragEnterEvent enter(QPointF(50, 50), Qt::CopyAction, &data, Qt::LeftButton, {});
            enter.ignore();
            QCoreApplication::sendEvent(&page, &enter);
            if (!enter.isAccepted())
                return;
            QDropEvent event(QPointF(50, 50), Qt::CopyAction, &data, Qt::LeftButton, {});
            QCoreApplication::sendEvent(&page, &event);
        };
        drop({a, b});
        QVERIFY(page.fileA()->text().isEmpty()); // another tab is open
        page.tabs()->setCurrentIndex(2);
        drop({QUrl(QStringLiteral("https://example.com/a.txt")), QUrl::fromLocalFile(dir.path())});
        QVERIFY(page.fileA()->text().isEmpty()); // neither a web address nor a folder
        drop({a});
        QVERIFY(page.fileA()->text().endsWith(QStringLiteral("a.txt")) && page.fileB()->text().isEmpty());
        drop({b});
        QVERIFY(page.fileB()->text().endsWith(QStringLiteral("b.txt")));
        drop({b, a});
        QVERIFY(page.fileA()->text().endsWith(QStringLiteral("b.txt")) && page.fileB()->text().endsWith(QStringLiteral("a.txt")));
    }

    void clockAndCalendar()
    {
        UtilitiesPage page(nullptr);
        page.showTime(QDateTime(QDate(2026, 12, 31), QTime(23, 59, 59)));
        QCOMPARE(page.timeText(), QStringLiteral("23:59:59"));
        QCOMPARE(page.calendar()->dateTextFormat(QDate(2026, 12, 31)).fontWeight(), int(QFont::Bold));
        page.showTime(QDateTime(QDate(2027, 1, 1), QTime(0, 0))); // midnight: the highlight moves
        QVERIFY(page.calendar()->dateTextFormat(QDate(2026, 12, 31)).isEmpty());
        QCOMPARE(page.calendar()->dateTextFormat(QDate(2027, 1, 1)).fontWeight(), int(QFont::Bold));

        page.calendar()->showNextMonth();
        page.findChild<QPushButton *>(QStringLiteral("goToday"))->click();
        QCOMPARE(page.calendar()->monthShown(), QDate::currentDate().month());

        page.show(); // the clock is live while the page is visible
        const QString before = page.timeText();
        QTRY_VERIFY_WITH_TIMEOUT(page.timeText() != before, 2500);
    }
};

QTEST_MAIN(TestUtilities)
#include "tst_utilities.moc"
