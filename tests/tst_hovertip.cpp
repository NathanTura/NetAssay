// The hover cards: what is explained, where, and that nothing wrong is said.

#include <QFile>
#include <QHeaderView>
#include <QHelpEvent>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QTableView>
#include <QtTest>

#include "app/MainWindow.h"
#include "app/PageRegistry.h"
#include "pages/ConnectionsPage.h"
#include "pages/DashboardPage.h"
#include "pages/DiagnosticsPage.h"
#include "pages/NetworkPage.h"
#include "pages/TopologyPage.h"
#include "topology/TopologyView.h"
#include "ui/HoverTip.h"
#include "ui/Theme.h"
#include "widgets/Overview.h"
#include "widgets/Rail.h"

namespace {

QJsonObject fixture(const char *name)
{
    QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/") + QString::fromLatin1(name));
    if (!f.open(QIODevice::ReadOnly))
        qFatal("missing fixture");
    return QJsonDocument::fromJson(f.readAll()).object();
}

void rest(QWidget *w, const QPoint &pos)
{
    QHelpEvent event(QEvent::ToolTip, pos, w->mapToGlobal(pos));
    QApplication::sendEvent(w, &event);
}

// Every place of a widget that says something, found by walking over it.
QList<Tip> walk(QWidget *w, int step = 12)
{
    QList<Tip> all;
    for (int y = 2; y < w->height(); y += step) {
        for (int x = 2; x < w->width(); x += step) {
            QWidget *at = w->childAt(x, y) ? w->childAt(x, y) : w;
            const Tip t = HoverTip::find(at, at->mapFrom(w, QPoint(x, y)));
            if (!t.isEmpty() && std::none_of(all.begin(), all.end(), [&](const Tip &o) { return o.title == t.title && o.body == t.body; }))
                all << t;
        }
    }
    return all;
}

bool has(const QList<Tip> &tips, const QString &title, const QString &part)
{
    return std::any_of(tips.begin(), tips.end(), [&](const Tip &t) { return t.title == title && t.body.contains(part); });
}

} // namespace

class TestHoverTip : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { Theme::apply(*qApp); }
    void cleanup() { HoverTip::hide(); }

    void glossaryIsCleanAndShort()
    {
        QSet<QString> seen;
        for (const QString &word : Glossary::words()) {
            const Tip t = Glossary::explain(word);
            QVERIFY2(!t.title.isEmpty() && !t.body.isEmpty(), qPrintable(word));
            QVERIFY2(t.body.size() < 190, qPrintable(word));                  // a card, not an article
            QVERIFY2(t.body.endsWith(QLatin1Char('.')) || t.body.endsWith(QLatin1Char('?')), qPrintable(word));
            QVERIFY2(!seen.contains(word), qPrintable(word));                // one word, one meaning
            seen << word;
        }
        QVERIFY(Glossary::explain(QStringLiteral("something else")).isEmpty());
        QVERIFY(Glossary::explain(QStringLiteral("a")).isEmpty()); // not every "a" is a DNS record
        QCOMPARE(Glossary::explain(QStringLiteral("MTU:")).title, QStringLiteral("MTU"));
    }

    void cardAppearsAndGoesAway()
    {
        QWidget w;
        w.resize(300, 200);
        auto *b = new QPushButton(QStringLiteral("Go"), &w);
        b->setGeometry(10, 10, 100, 30);
        b->setToolTip(QStringLiteral("Starts it"));
        w.show();
        QVERIFY(!HoverTip::shown());
        rest(b, {5, 5});
        QVERIFY(HoverTip::shown());
        QCOMPARE(HoverTip::shown()->accessibleDescription(), QStringLiteral("Starts it"));
        QVERIFY(HoverTip::shown()->testAttribute(Qt::WA_TransparentForMouseEvents));
        QTest::mousePress(b, Qt::LeftButton);
        QVERIFY(!HoverTip::shown());
        rest(b, {5, 5});
        QTest::mouseMove(&w, {250, 180}); // off the button
        QVERIFY(!HoverTip::shown());
        rest(&w, {250, 180}); // there is nothing to say
        QVERIFY(!HoverTip::shown());
    }

    void tablesExplainHeadingsAndCells()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        w.showPage(PageRegistry::indexOf(QStringLiteral("connections")));
        ScriptResult r;
        r.outcome = ScriptResult::Outcome::Ok;
        r.envelope = fixture("sockets_recorded.json");
        w.connectionsPage()->applySnapshot(*SocketSnapshot::fromEnvelope(r.envelope, nullptr), r);
        QTest::qWait(20);
        QTableView *table = w.connectionsPage()->table();
        const QList<Tip> head = walk(table->horizontalHeader()->viewport());
        QVERIFY(has(head, QStringLiteral("Port"), QStringLiteral("flat numbers")));
        QVERIFY(has(head, QStringLiteral("Protocol"), QStringLiteral("language")));
        const QList<Tip> cells = walk(table->viewport());
        QVERIFY(has(cells, QStringLiteral("Port 53"), QStringLiteral("look-up of names")));
        QVERIFY(std::any_of(cells.begin(), cells.end(), [](const Tip &t) { return t.title == QLatin1String("Listening"); }));
        QVERIFY(has(cells, QStringLiteral("UDP"), QStringLiteral("postcards")));
    }

    void dashboardShowsItsOwnValues()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        Overview *o = w.dashboard()->overview();
        QVERIFY(has(walk(o), QStringLiteral("The way to the internet"), QStringLiteral("Not tested yet"))); // no claim without a test
        w.dashboard()->applyNetwork(*NetworkSnapshot::fromEnvelope(fixture("interfaces_recorded.json"), nullptr));
        PingResult p = *PingResult::fromEnvelope(fixture("ping_ok_recorded.json"), nullptr);
        p.collectedAt = QDateTime::currentDateTimeUtc();
        w.dashboard()->applyPing(p);
        QTest::qWait(250);
        const QList<Tip> all = walk(o);
        QVERIFY(has(all, QStringLiteral("Gateway"), QStringLiteral("172.18.144.1")));
        QVERIFY(has(all, QStringLiteral("This PC"), QStringLiteral("172.18.151.254/20")));
        QVERIFY(has(all, QStringLiteral("The way to the internet"), QStringLiteral("1.1.1.1 answered in 28 ms")));
        QVERIFY(has(all, QStringLiteral("Internet"), QStringLiteral("Everything outside"))); // its address is not known
        p = *PingResult::fromEnvelope(fixture("ping_noreply_recorded.json"), nullptr);
        p.collectedAt = QDateTime::currentDateTimeUtc();
        w.dashboard()->applyPing(p);
        QTest::qWait(250);
        QVERIFY(has(walk(o), QStringLiteral("The way to the internet"), QStringLiteral("did not answer")));
    }

    void devicesTellTheirSettingsButNotTheMistake()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        w.showPage(PageRegistry::indexOf(QStringLiteral("topology")));
        TopologyPage *t = w.topologyPage();
        t->loadExample(0);
        QTest::qWait(20);
        const QList<Tip> all = walk(t->view()->viewport(), 8);
        QVERIFY(has(all, QStringLiteral("PC1 (PC, simulated)"), QStringLiteral("Gateway: 192.168.1.1")));
        QVERIFY(has(all, QStringLiteral("SW1 (Switch, simulated)"), QStringLiteral("joins the devices")));
        QVERIFY(has(all, QStringLiteral("Cable (simulated)"), QStringLiteral("switched on")));
        t->startChallenge(Topo::ChallengeLevel::Easy);
        for (const Tip &tip : walk(t->view()->viewport(), 8)) {
            for (const char *leak : {"wrong", "mistake", "instead"})
                QVERIFY2(!tip.body.contains(QLatin1String(leak)), qPrintable(tip.body));
        }
    }

    void labelsTabsAndPagesAreExplained()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        const QList<Tip> pages = walk(w.rail()->navList()->viewport(), 10);
        QVERIFY(pages.size() >= 10);
        w.showPage(PageRegistry::indexOf(QStringLiteral("diagnostics")));
        QTest::qWait(10);
        const QList<Tip> tabs = walk(w.diagnosticsPage()->tabs()->tabBar(), 8);
        QVERIFY(has(tabs, QStringLiteral("Ping"), QStringLiteral("echo")));
        QVERIFY(has(tabs, QStringLiteral("Traceroute"), QStringLiteral("stations")));
    }
};

QTEST_MAIN(TestHoverTip)
#include "tst_hovertip.moc"
