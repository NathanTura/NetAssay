// Assay, the assistant: built-in explanations from recorded real results.
// No WSL, no internet and no AI is used here.

#include <QClipboard>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableView>
#include <QListWidget>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "app/MainWindow.h"
#include "app/PageRegistry.h"
#include "assistant/AssayPanel.h"
#include "assistant/ContextCollector.h"
#include "models/PacketModel.h"
#include "models/SocketModel.h"
#include "pages/ConnectionsPage.h"
#include "pages/DashboardPage.h"
#include "pages/DiagnosticsPage.h"
#include "pages/NetworkPage.h"
#include "pages/PacketPage.h"
#include "pages/ReportsPage.h"
#include "pages/SpeedTestPage.h"
#include "pages/TopologyPage.h"
#include "pages/UtilitiesPage.h"
#include "services/SessionRecord.h"
#include "topology/TopologyView.h"
#include "ui/Motion.h"
#include "widgets/SubnetPanel.h"
#include "widgets/TrafficGraph.h"

namespace {

QByteArray read(const QString &name)
{
    QFile f(QStringLiteral(NETMAN_TEST_FIXTURES "/") + name);
    if (!f.open(QIODevice::ReadOnly))
        qFatal("missing fixture %s", qPrintable(name));
    return f.readAll();
}

ScriptResult good(const char *script, const char *fixture)
{
    ScriptResult r;
    r.outcome = ScriptResult::Outcome::Ok;
    r.exitCode = 0;
    r.script = QString::fromLatin1(script);
    r.envelope = QJsonDocument::fromJson(read(QString::fromLatin1(fixture))).object();
    r.finishedAt = QDateTime::fromString(r.envelope.value(QStringLiteral("collected_at")).toString(), Qt::ISODate);
    return r;
}

ScriptResult bad(const QString &message, ScriptResult::Outcome outcome = ScriptResult::Outcome::ScriptError)
{
    ScriptResult r;
    r.outcome = outcome;
    r.exitCode = 4;
    r.script = QStringLiteral("diagnostics/ping.sh");
    r.message = message;
    r.finishedAt = QDateTime::currentDateTimeUtc();
    return r;
}

std::optional<SpeedTestResult> recordedSpeed()
{
    for (const QByteArray &line : read(QStringLiteral("speedtest_recorded.ndjson")).split('\n')) {
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.value(QStringLiteral("type")).toString() == QLatin1String("finished"))
            return SpeedTestResult::fromJson(o, nullptr);
    }
    return std::nullopt;
}

// Every page filled with recorded real results, as after a session.
void fill(MainWindow &w)
{
    const ScriptResult net = good("network/interfaces.sh", "interfaces_recorded.json");
    const NetworkSnapshot snapshot = *NetworkSnapshot::fromEnvelope(net.envelope, nullptr);
    w.networkPage()->setNetworkingMode(QStringLiteral("nat"));
    w.networkPage()->applySnapshot(snapshot, net);
    w.dashboard()->applyNetwork(snapshot);
    const ScriptResult sockets = good("connections/sockets.sh", "sockets_recorded.json");
    const SocketSnapshot list = *SocketSnapshot::fromEnvelope(sockets.envelope, nullptr);
    w.connectionsPage()->applySnapshot(list, sockets);
    w.dashboard()->applySockets(list);
    const ScriptResult ping = good("diagnostics/ping.sh", "ping_ok_recorded.json");
    w.dashboard()->applyPing(*PingResult::fromEnvelope(ping.envelope, nullptr));
    w.diagnosticsPage()->pingTab()->showFinished(ping);
    w.diagnosticsPage()->tracerouteTab()->showFinished(good("diagnostics/traceroute.sh", "traceroute_recorded.json"));
    w.diagnosticsPage()->dnsTab()->showFinished(good("diagnostics/dns_lookup.sh", "dns_forward_recorded.json"));
    w.dashboard()->applySpeedTest(*recordedSpeed());
    w.speedTestPage()->showResult(*recordedSpeed());
    QString error;
    const auto packets = PacketList::fromEnvelope(good("packet_analysis/list.sh", "packets_recorded.json").envelope, &error);
    if (!packets)
        qFatal("packets: %s", qPrintable(error));
    w.packetPage()->showPackets(*packets);
    w.topologyPage()->loadExample(0);
    w.utilitiesPage()->showSystemInfo(*SystemInfo::fromEnvelope(good("utilities/system_info.sh", "system_info_recorded.json").envelope, nullptr));
    SessionRecord record;
    record.add(net);
    record.add(sockets);
    record.add(ping);
    w.findChild<ReportsPage *>()->showReport(Report::build(record, QDateTime::currentDateTimeUtc()));
}

// Addresses and values with a unit. Each one must have been on the page.
QStringList claims(const QString &text)
{
    static const QRegularExpression claim(QStringLiteral("\\d+\\.\\d+\\.\\d+\\.\\d+|[0-9a-f]{1,4}(?::[0-9a-f]{0,4}){3,}|\\d+(?:\\.\\d+)? (?:ms|Mbps)|\\d+(?:\\.\\d+)?%"));
    QStringList list;
    for (auto it = claim.globalMatch(text); it.hasNext();)
        list << it.next().captured();
    return list;
}

// Constants of the texts themselves: rules of thumb and the address of the standard test.
const QStringList kGeneral{QStringLiteral("150 ms"), QStringLiteral("25 Mbps"), QStringLiteral("5 Mbps"), QStringLiteral("1.1.1.1")};

QString json(const PageContext &c) { return QString::fromUtf8(QJsonDocument(c.toJson()).toJson()); }

AssayAnswer reply(MainWindow &w, const char *id)
{
    return Explainer::answer({QString::fromLatin1(id), QString::fromLatin1(id)}, w.contextOf(), w.contextOf(QStringLiteral("dashboard")));
}

} // namespace

class TestAssay : public QObject
{
    Q_OBJECT

private slots:
    void everyPageHasQuestionsAndAnswersWithoutAnyData()
    {
        MainWindow w;
        for (const PageInfo &page : PageRegistry::pages()) {
            w.showPage(PageRegistry::indexOf(page.id));
            const PageContext c = w.contextOf();
            QCOMPARE(c.page, page.id);
            QVERIFY(!Explainer::questions(c).isEmpty());
            for (const AssayQuestion &q : Explainer::questions(c)) {
                const AssayAnswer a = Explainer::answer(q, c, w.contextOf(QStringLiteral("dashboard")));
                QVERIFY2(a.text.size() > 20, qPrintable(page.id + QLatin1Char(' ') + q.id));
                QVERIFY(!a.basis.isEmpty());
                if (c.origin != PageContext::Origin::Ubuntu)
                    continue;
                for (const QString &claim : claims(a.text))
                    QVERIFY2(kGeneral.contains(claim), qPrintable(page.id + QStringLiteral(" invents ") + claim));
            }
        }
    }

    void everyValueInAnAnswerWasOnThePage()
    {
        MainWindow w;
        fill(w);
        const bool print = qEnvironmentVariableIsSet("ASSAY_PRINT");
        const auto check = [&](const QString &where) {
            const PageContext c = w.contextOf(), d = w.contextOf(QStringLiteral("dashboard"));
            const QString seen = json(c) + json(d);
            for (const AssayQuestion &q : Explainer::questions(c)) {
                const AssayAnswer a = Explainer::answer(q, c, d);
                if (print)
                    qInfo().noquote() << "\n########" << where << "\n" << AssayPanel::plainText(a);
                for (const QString &claim : claims(a.text + a.technical))
                    QVERIFY2(seen.contains(claim) || kGeneral.contains(claim), qPrintable(where + QStringLiteral(" invents ") + claim));
                QVERIFY2(!a.text.contains(QRegularExpression(QStringLiteral("%\\d"))), qPrintable(where + q.id)); // unfilled placeholder
            }
        };
        for (const PageInfo &page : PageRegistry::pages()) {
            w.showPage(PageRegistry::indexOf(page.id));
            if (page.id == QLatin1String("network")) {
                for (int i = 0; i < w.networkPage()->interfaceList()->count(); ++i) {
                    w.networkPage()->interfaceList()->setCurrent(i);
                    check(page.id);
                }
            } else if (page.id == QLatin1String("connections")) {
                for (int i = 0; i < w.connectionsPage()->filter()->rowCount(); ++i) {
                    w.connectionsPage()->table()->selectRow(i);
                    check(page.id);
                }
            } else if (page.id == QLatin1String("diagnostics") || page.id == QLatin1String("utilities")) {
                auto *tabs = page.id == QLatin1String("utilities") ? w.utilitiesPage()->tabs() : w.diagnosticsPage()->tabs();
                for (int i = 0; i < tabs->count(); ++i) {
                    tabs->setCurrentIndex(i);
                    check(page.id + QStringLiteral(" tab"));
                }
            } else if (page.id == QLatin1String("packets")) {
                for (int i = 0; i < w.packetPage()->model()->rowCount(); ++i) {
                    w.packetPage()->table()->selectRow(i);
                    check(page.id);
                }
            } else if (page.id == QLatin1String("topology")) {
                for (const Topo::Device &d : w.topologyPage()->network().devices()) {
                    w.topologyPage()->view()->selectDevice(d.id);
                    check(page.id);
                }
            } else {
                check(page.id);
            }
        }
    }

    void oldValuesAreCalledOld()
    {
        MainWindow w;
        fill(w); // recorded days ago
        const AssayAnswer a = reply(w, "page");
        QVERIFY(a.text.contains(QStringLiteral("may no longer be true")));
        QVERIFY(a.text.contains(QStringLiteral("worked when it was last tested")));
        QVERIFY(!a.text.contains(QStringLiteral("connection works"))); // only true for a fresh result
        PingResult fresh = *PingResult::fromEnvelope(good("diagnostics/ping.sh", "ping_ok_recorded.json").envelope, nullptr);
        fresh.collectedAt = QDateTime::currentDateTimeUtc();
        w.dashboard()->applyPing(fresh);
        QVERIFY(reply(w, "page").text.contains(QStringLiteral("connection works")));
        w.showPage(PageRegistry::indexOf(QStringLiteral("speedtest")));
        QVERIFY(reply(w, "recent").text.startsWith(QStringLiteral("No.")));
        SpeedTestResult now = *recordedSpeed();
        now.time = QDateTime::currentDateTimeUtc().addSecs(-120);
        w.speedTestPage()->showResult(now);
        QVERIFY(reply(w, "recent").text.startsWith(QStringLiteral("Yes.")));
        QVERIFY(reply(w, "recent").text.contains(QStringLiteral("2 minutes ago")));
    }

    void statesAreNeverMixedUp()
    {
        MainWindow w;
        // Not tested is no error and no bad connection.
        QVERIFY(reply(w, "page").text.contains(QStringLiteral("not been tested yet")));
        QVERIFY(!reply(w, "problems").text.contains(QStringLiteral("stands out")));
        // A test that could not run says nothing about the internet.
        w.dashboard()->applyPingFailure(bad(QStringLiteral("ping: 1.1.1.1: Temporary failure in name resolution")));
        QVERIFY(reply(w, "page").text.contains(QStringLiteral("unknown whether the internet works")));
        QVERIFY(reply(w, "error").text.contains(QStringLiteral("DNS server")));
        // No answer is a result, but no proof.
        PingResult silent = *PingResult::fromEnvelope(good("diagnostics/ping.sh", "ping_noreply_recorded.json").envelope, nullptr);
        silent.collectedAt = QDateTime::currentDateTimeUtc();
        w.dashboard()->applyPing(silent);
        const QString text = reply(w, "page").text;
        QVERIFY(text.contains(QStringLiteral("did not answer")));
        QVERIFY(!text.contains(QStringLiteral("connection works")));
        QVERIFY(reply(w, "problems").text.contains(QStringLiteral("Possible reasons")));
    }

    void theNextTestFollowsFromTheResult()
    {
        MainWindow w;
        QVERIFY(reply(w, "next").text.contains(QStringLiteral("press Refresh")));
        fill(w);
        w.showPage(PageRegistry::indexOf(QStringLiteral("diagnostics")));
        w.diagnosticsPage()->pingTab()->showFinished(good("diagnostics/ping.sh", "ping_noreply_recorded.json"));
        QVERIFY(reply(w, "next").text.contains(QStringLiteral("Ping 1.1.1.1 next")));
        w.diagnosticsPage()->pingTab()->showFinished(good("diagnostics/ping.sh", "ping_ok_recorded.json"));
        QVERIFY(reply(w, "next").text.contains(QStringLiteral("Port check")) || reply(w, "next").text.contains(QStringLiteral("20 packets")));
    }

    void failuresAreExplainedOrLeftOpen()
    {
        QVERIFY(Explainer::explainError(QStringLiteral("ping: nope.invalid: Name or service not known")).contains(QStringLiteral("misspelled")));
        QVERIFY(Explainer::explainError(QStringLiteral("connect: Network is unreachable")).contains(QStringLiteral("gateway")));
        QVERIFY(Explainer::explainError(QStringLiteral("From 10.0.0.1 icmp_seq=1 Destination Host Unreachable")).contains(QStringLiteral("cannot deliver")));
        QVERIFY(Explainer::explainError(QStringLiteral("stopped by timeout after 20 s")).contains(QStringLiteral("too long")));
        QVERIFY(Explainer::explainError(QStringLiteral("something nobody has seen before")).isEmpty());
        MainWindow w;
        w.showPage(PageRegistry::indexOf(QStringLiteral("diagnostics")));
        w.diagnosticsPage()->pingTab()->showFinished(bad(QStringLiteral("something nobody has seen before")));
        QVERIFY(reply(w, "error").text.contains(QStringLiteral("rather not guess")));
        QVERIFY(reply(w, "error").text.contains(QStringLiteral("something nobody has seen before")));
    }

    void everyPortNamedInTheTableIsKnown()
    {
        for (int port : {20, 21, 22, 23, 25, 53, 67, 68, 80, 110, 123, 143, 323, 443, 445, 546, 631, 853, 3306, 3389, 4460, 5353, 5432, 6379, 8080})
            QVERIFY2(!Explainer::portUse(port, QStringLiteral("TCP")).isEmpty(), qPrintable(QString::number(port)));
        QVERIFY(Explainer::portUse(18080, QStringLiteral("TCP")).isEmpty());
    }

    void filtersArePutIntoWordsOnlyWhenUnderstood()
    {
        QVERIFY(Explainer::explainFilter(QStringLiteral("dns")).contains(QStringLiteral("of the kind DNS")));
        QVERIFY(Explainer::explainFilter(QStringLiteral("tcp.port == 443")).contains(QStringLiteral("secure websites")));
        QVERIFY(Explainer::explainFilter(QStringLiteral("ip.addr==1.1.1.1 && !dns")).contains(QStringLiteral("from or to the address 1.1.1.1, and also not of the kind DNS")));
        QVERIFY(Explainer::explainFilter(QStringLiteral("dns or icmp")).contains(QStringLiteral(", or ")));
        for (const char *hard : {"tcp.flags.syn == 1", "dns and tcp or udp", "(dns)", "frame contains \"x\"", "tcp.len > 0"})
            QVERIFY2(Explainer::explainFilter(QString::fromLatin1(hard)).contains(QStringLiteral("more complex")), hard);
    }

    void simulationIsAlwaysCalledSimulated()
    {
        MainWindow w;
        w.showPage(PageRegistry::indexOf(QStringLiteral("topology")));
        w.topologyPage()->loadExample(0);
        for (const AssayQuestion &q : Explainer::questions(w.contextOf())) {
            QVERIFY(reply(w, qPrintable(q.id)).text.contains(QStringLiteral("simulated")));
            QVERIFY(reply(w, qPrintable(q.id)).basis.contains(QStringLiteral("simulated")));
            QVERIFY(q.id != QLatin1String("next") && q.id != QLatin1String("summary"));
        }
    }

    void topologySimulationsAreShownOnlyOnRequestAndCanBeUndone()
    {
        MainWindow w;
        w.resize(1280, 800);
        w.show();
        w.setAssayOpen(true);
        AssayPanel *a = w.assay();
        QVERIFY(a->simulationButtons().isEmpty()); // only on the Topology page
        w.showPage(PageRegistry::indexOf(QStringLiteral("topology")));
        QCOMPARE(a->simulationButtons().size(), Topo::examples().size() + 1); // an empty drawing: a challenge or the examples
        a->simulationButtons().at(1)->click();
        QCOMPARE(w.topologyPage()->network().devices().size(), 7);
        a->refreshQuestions();
        QCOMPARE(a->simulationButtons().size(), 9);

        const QJsonObject drawn = w.topologyPage()->network().toJson();
        const auto newestAction = [a] {
            QPushButton *found = nullptr;
            for (QPushButton *b : a->findChildren<QPushButton *>()) {
                if (b->text() == QLatin1String("Show it on the drawing"))
                    found = b;
            }
            return found;
        };
        for (int i = 0; i + 2 < a->simulationButtons().size(); ++i) { // without the challenge and the next network
            a->simulationButtons().at(i)->click();
            QVERIFY(a->answers().last().text.contains(QStringLiteral("simulated")));
            QVERIFY(a->answers().last().basis.contains(QStringLiteral("simulated")));
            QCOMPARE(w.topologyPage()->network().toJson(), drawn); // asking changes nothing
        }
        // "Break a cable": shown on request, as one step to undo.
        a->clear();
        QTest::qWait(10);
        a->simulationButtons().at(2)->click();
        QPushButton *show = newestAction();
        QVERIFY(show);
        show->click();
        QVERIFY(!show->isEnabled());
        QVERIFY(w.topologyPage()->network().toJson() != drawn);
        QVERIFY(w.topologyPage()->resultIsFailure());
        w.topologyPage()->undo();
        QCOMPARE(w.topologyPage()->network().toJson(), drawn);

        // An answer about a drawing that was edited since is not forced onto it.
        a->simulationButtons().at(3)->click();
        show = newestAction();
        w.topologyPage()->addDevice(Topo::DeviceType::Pc, {0, 300});
        const QJsonObject edited = w.topologyPage()->network().toJson();
        show->click();
        QCOMPARE(show->text(), QStringLiteral("The drawing has changed"));
        QCOMPARE(w.topologyPage()->network().toJson(), edited);
        w.showPage(0);
        QVERIFY(a->simulationButtons().isEmpty());
    }

    void personalValuesCanBeLeftOut()
    {
        MainWindow w;
        fill(w);
        w.showPage(PageRegistry::indexOf(QStringLiteral("network")));
        w.networkPage()->interfaceList()->setCurrent(1);
        const PageContext c = w.contextOf();
        const ContextFact *mac = c.selected(QStringLiteral("mac"));
        QVERIFY(mac && mac->known());
        QVERIFY(json(c).contains(mac->text()));
        QVERIFY(!json(c.withoutPersonal()).contains(mac->text()));
        w.showPage(PageRegistry::indexOf(QStringLiteral("utilities")));
        w.utilitiesPage()->tabs()->setCurrentIndex(1);
        const QString host = w.contextOf().text(QStringLiteral("host"));
        QVERIFY(!host.isEmpty());
        QVERIFY(!w.contextOf().withoutPersonal().fact(QStringLiteral("host")));
    }

    void missingValuesHaveNoNumberInTheData()
    {
        MainWindow w;
        const QJsonArray facts = w.contextOf().toJson().value(QStringLiteral("facts")).toArray();
        QVERIFY(facts.size() >= 10);
        for (const QJsonValue &v : facts) {
            if (v.toObject().value(QStringLiteral("status")).toString() != QLatin1String("OK"))
                QVERIFY(!v.toObject().contains(QStringLiteral("value")));
        }
    }

    void roundButtonOpensTheWindowAboveIt()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        AssayButton *button = w.assayButton();
        for (const QSize &size : {QSize(1280, 800), QSize(900, 580), QSize(1920, 1000)}) {
            w.resize(size);
            QTRY_VERIFY(w.centralWidget()->width() - button->circle().right() < 20); // lower right corner
            QVERIFY(w.centralWidget()->height() - button->circle().bottom() < 20);
            QTest::mouseClick(button, Qt::LeftButton);
            QVERIFY(w.isAssayOpen() && w.assay()->isVisible() && button->isChecked());
            QVERIFY(w.centralWidget()->rect().contains(w.assay()->card()));
            QVERIFY(w.assay()->card().bottom() < button->circle().top());
            QCOMPARE(w.assay()->card().right(), button->circle().right());
            QVERIFY(w.assay()->card().height() > 400);
            QTest::mouseClick(button, Qt::LeftButton);
            QVERIFY(!w.isAssayOpen() && !w.assay()->isVisible() && !button->isChecked());
        }
        // The corner of the square around the circle is not the button.
        QTest::mouseClick(button, Qt::LeftButton, {}, QPoint(10, 10));
        QVERIFY(!w.isAssayOpen());
        w.setAssayOpen(true);
        QTest::keyClick(w.assay(), Qt::Key_Escape);
        QVERIFY(!w.isAssayOpen());
    }

    void draggingMovesHerAndIsNoClick()
    {
        MainWindow w;
        w.resize(1280, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        AssayButton *button = w.assayButton();
        const QRect all = w.centralWidget()->rect();
        const auto dragTo = [&](const QPoint &target) { // the middle of the circle
            const QPoint middle = button->rect().center();
            const QPoint way = w.centralWidget()->mapToGlobal(target) - button->mapToGlobal(middle);
            QTest::mousePress(button, Qt::LeftButton, {}, middle);
            QTest::mouseMove(button, middle + way / 2);
            QTest::mouseMove(button, button->mapFromGlobal(w.centralWidget()->mapToGlobal(target)));
            QTest::mouseRelease(button, Qt::LeftButton);
        };
        for (bool open : {false, true}) {
            w.setAssayOpen(open);
            for (const QPoint &target : {QPoint(60, 60), QPoint(1200, 80), QPoint(640, 390), QPoint(80, 700), QPoint(1180, 700), QPoint(300, 300)}) {
                dragTo(target);
                QCOMPARE(w.isAssayOpen(), open); // still as it was
                QVERIFY((button->circle().center() - target).manhattanLength() <= 4);
                if (open) {
                    QVERIFY2(all.contains(w.assay()->card()), qPrintable(QStringLiteral("%1,%2").arg(target.x()).arg(target.y())));
                    QVERIFY(!w.assay()->card().intersects(button->circle())); // beside her, never over her
                    QVERIFY(w.assay()->card().height() >= AssayPanel::kSmallest.height());
                }
            }
        }
        dragTo({-500, 5000}); // not out of the window
        QVERIFY(all.contains(button->circle()));
        QVERIFY(w.assay()->card().intersects(all));
        // A low window, half-way up: her window opens at the side.
        w.resize(900, 580);
        dragTo({850, 280});
        QVERIFY(w.assay()->card().right() < button->circle().left());
        QVERIFY(w.centralWidget()->rect().contains(w.assay()->card()));
        // Another size of the app keeps the relative place.
        dragTo({0, 0});
        w.resize(1600, 900);
        QTRY_VERIFY(button->circle().left() < 20 && button->circle().top() < 20);
    }

    void titleMovesHerToo()
    {
        MainWindow w;
        w.resize(1280, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.setAssayOpen(true);
        const QPoint was = w.assayButton()->circle().topLeft();
        const QPoint global = w.assay()->mapToGlobal(QPoint(AssayPanel::kShadow + 150, AssayPanel::kShadow + 12));
        QWidget *title = w.assay()->childAt(w.assay()->mapFromGlobal(global));
        QVERIFY(title);
        QTest::mousePress(title, Qt::LeftButton, {}, title->mapFromGlobal(global));
        QTest::mouseMove(title, title->mapFromGlobal(global - QPoint(200, 30)));
        QTest::mouseRelease(title, Qt::LeftButton);
        QCOMPARE(w.assayButton()->circle().topLeft(), was - QPoint(200, 30));
        QVERIFY(w.isAssayOpen());
    }

    void herWindowIsResizedAtItsFreeEdges()
    {
        MainWindow w;
        w.resize(1280, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.setAssayOpen(true);
        AssayPanel *a = w.assay();
        const QRect normal = a->card();
        QCOMPARE(normal.size(), QSize(AssayPanel::kWidth, AssayPanel::kHeight));
        const auto drag = [&](const QPoint &at, const QPoint &by) { // at: in the central widget
            const QPoint global = w.centralWidget()->mapToGlobal(at);
            QWidget *edge = w.centralWidget()->childAt(at);
            QVERIFY(edge);
            QTest::mousePress(edge, Qt::LeftButton, {}, edge->mapFromGlobal(global));
            QTest::mouseMove(edge, edge->mapFromGlobal(global + by));
            QTest::mouseRelease(edge, Qt::LeftButton);
        };
        drag({normal.left() - 2, normal.center().y()}, {-100, 40}); // left edge: only wider
        QCOMPARE(a->card().size(), normal.size() + QSize(100, 0));
        QCOMPARE(a->card().bottomRight(), normal.bottomRight());
        drag({normal.center().x(), normal.top() - 2}, {30, 120}); // top edge: only lower
        QCOMPARE(a->card().size(), normal.size() + QSize(100, -120));
        drag(a->card().topLeft(), {-50, -20}); // corner: both
        QCOMPARE(a->card().size(), normal.size() + QSize(150, -100));
        QCOMPARE(a->card().bottomRight(), normal.bottomRight());

        const QSize chosen = a->card().size();
        w.showPage(4);
        w.setAssayOpen(false);
        w.setAssayOpen(true);
        QCOMPARE(a->card().size(), chosen);

        drag(a->card().topLeft(), {2000, 2000}); // never too small, never out of the window
        QCOMPARE(a->card().size(), AssayPanel::kSmallest);
        drag(a->card().topLeft(), {-3000, -3000});
        QVERIFY(w.centralWidget()->rect().contains(a->card()));
        QWidget *corner = w.centralWidget()->childAt(a->card().topLeft());
        QTest::mouseDClick(corner, Qt::LeftButton);
        QCOMPARE(a->card(), normal);

        // At the upper left she opens downwards, and the other two edges are free.
        QTest::mousePress(w.assayButton(), Qt::LeftButton, {}, w.assayButton()->rect().center());
        QTest::mouseMove(w.assayButton(), QPoint(-3000, -3000));
        QTest::mouseRelease(w.assayButton(), Qt::LeftButton);
        QCOMPARE(a->freeEdges(), Qt::RightEdge | Qt::BottomEdge);
        const QRect there = a->card();
        drag(there.bottomRight(), {60, -80});
        QCOMPARE(a->card(), there.adjusted(0, 0, 60, -80));
    }

    void newAnswerComesIntoView()
    {
        MainWindow w;
        fill(w);
        w.resize(1280, 800);
        w.show();
        w.setAssayOpen(true);
        auto *scroll = w.assay()->findChild<QScrollArea *>(QStringLiteral("assayScroll"));
        for (int i = 0; i < w.assay()->questionButtons().size(); ++i) {
            w.assay()->questionButtons().at(i)->click();
            QWidget *last = scroll->widget()->findChildren<QWidget *>(QStringLiteral("assayEntry")).last();
            const auto top = [&] { return last->mapTo(scroll->viewport(), QPoint(0, 0)).y(); };
            QTRY_VERIFY(top() >= 0 && (top() <= 20 || scroll->verticalScrollBar()->value() == scroll->verticalScrollBar()->maximum()));
            QTest::qWait(60);
            QTRY_VERIFY(top() >= 0 && top() < scroll->viewport()->height() - 60);
        }
    }

    void answersAreNeverTakenAsMarkup()
    {
        const QString html = AssayPanel::richText(QStringLiteral("<b>x</b> & 10.0.0.1/24 took 23.4 ms\n\n\u2022 <img src=x>\n\u2022 50% lost"));
        QVERIFY(html.contains(QStringLiteral("&lt;b&gt;x&lt;/b&gt; &amp; <b>10.0.0.1/24</b> took <b>23.4 ms</b>")));
        QVERIFY(html.contains(QStringLiteral("&lt;img src=x&gt;")));
        QVERIFY(!html.contains(QStringLiteral("<img")));
        QVERIFY(html.contains(QStringLiteral("<b>50%</b>")));
    }

    void assayStaysOpenWhilePagesChange()
    {
        MainWindow w;
        fill(w);
        w.resize(1280, 800);
        w.show();
        w.setAssayOpen(true);
        int asked = 0;
        for (int i = 0; i < w.pageStack()->count(); ++i) {
            w.showPage(i);
            QVERIFY(w.isAssayOpen());
            QVERIFY(w.assay()->isVisible());
            w.assay()->questionButtons().first()->click();
            QCOMPARE(w.assay()->answers().size(), ++asked); // the earlier answers are still there
            QVERIFY(w.assay()->answers().last().basis.startsWith(PageRegistry::pages().at(i).title));
        }
        w.setAssayOpen(false);
        w.setAssayOpen(true);
        QCOMPARE(w.assay()->answers().size(), asked);
    }

    void openingCanBeTurnedAroundHalfWay()
    {
        Motion::overrideForTests(true);
        {
            MainWindow w;
            w.resize(1280, 800);
            w.show();
            w.setAssayOpen(true);
            QTest::qWait(60);
            w.setAssayOpen(false);
            QTest::qWait(30);
            w.setAssayOpen(true);
            QTRY_VERIFY(w.centralWidget()->rect().contains(w.assay()->geometry().center()));
            QVERIFY(w.assay()->isVisible());
            w.setAssayOpen(false);
            QTest::qWait(300);
            QVERIFY(!w.assay()->isVisible());
        }
        Motion::overrideForTests({});
    }

    void panelAsksCopiesAndClears()
    {
        MainWindow w;
        fill(w);
        w.resize(1400, 800);
        w.show();
        w.setAssayOpen(true);
        AssayPanel *panel = w.assay();
        QCOMPARE(panel->questionButtons().size(), Explainer::questions(w.contextOf()).size());
        for (QPushButton *b : panel->questionButtons())
            b->click();
        QCOMPARE(panel->answers().size(), panel->questionButtons().size());

        // The questions follow the page and the selection.
        w.showPage(PageRegistry::indexOf(QStringLiteral("network")));
        QCOMPARE(panel->questionButtons().last()->accessibleName(), QStringLiteral("Summarize my network status"));
        w.networkPage()->interfaceList()->setCurrent(1);
        QTRY_VERIFY(panel->questionButtons().first()->accessibleName().startsWith(QStringLiteral("Explain ")));
        panel->questionButtons().first()->click();

        QPushButton *copy = nullptr, *details = nullptr;
        for (QPushButton *b : panel->findChildren<QPushButton *>()) {
            if (b->text() == QLatin1String("Copy"))
                copy = b;
            if (b->text() == QLatin1String("Technical details"))
                details = b;
        }
        QVERIFY(copy && details);
        copy->click();
        QCOMPARE(QGuiApplication::clipboard()->text(), AssayPanel::plainText(panel->answers().last()));
        details->click();
        QCOMPARE(details->text(), QStringLiteral("Hide details"));

        panel->clearButton()->click();
        QVERIFY(panel->answers().isEmpty());
        QVERIFY(panel->clearButton()->isHidden());
    }

    void dnsWithoutAnAnswerIsNoMissingName()
    {
        MainWindow w;
        w.showPage(PageRegistry::indexOf(QStringLiteral("diagnostics")));
        w.diagnosticsPage()->tabs()->setCurrentIndex(2);
        ScriptResult r = good("diagnostics/dns_lookup.sh", "dns_forward_recorded.json");
        QJsonObject data = r.envelope.value(QStringLiteral("data")).toObject();
        QJsonArray queries = data.value(QStringLiteral("queries")).toArray();
        for (int i = 0; i < queries.size(); ++i) {
            QJsonObject q = queries.at(i).toObject();
            q[QStringLiteral("status")] = QStringLiteral("NO_ANSWER");
            q[QStringLiteral("answers")] = QJsonArray();
            queries[i] = q;
        }
        data[QStringLiteral("queries")] = queries;
        data[QStringLiteral("addresses")] = QJsonArray();
        data[QStringLiteral("found")] = false;
        data[QStringLiteral("nxdomain")] = false;
        r.envelope[QStringLiteral("data")] = data;
        w.diagnosticsPage()->dnsTab()->showFinished(r);
        QVERIFY2(reply(w, "page").text.contains(QStringLiteral("gave no usable answer")), qPrintable(reply(w, "page").text));
        // An address without a name is normal.
        w.diagnosticsPage()->dnsTab()->showFinished(good("diagnostics/dns_lookup.sh", "dns_reverse_recorded.json"));
        QVERIFY(!reply(w, "page").text.contains(QStringLiteral("misspelled")));
    }

    void mouseSlipsDoNotChangeAnything()
    {
        MainWindow w;
        w.resize(1280, 560); // low: her window gets less height than wanted
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.setAssayOpen(true);
        AssayPanel *a = w.assay();
        const QSize wanted = a->wantedSize();
        QVERIFY(a->card().height() < wanted.height());
        QWidget *edge = w.centralWidget()->childAt(QPoint(a->card().center().x(), a->card().top() - 2));
        QTest::mouseClick(edge, Qt::LeftButton);
        QCOMPARE(a->wantedSize(), wanted); // a click is no new size
        QTest::mouseDClick(edge, Qt::RightButton);
        QCOMPARE(a->wantedSize(), wanted);
        // A right click during a drag does not turn it into a click.
        AssayButton *b = w.assayButton();
        const QPoint middle = b->rect().center();
        QTest::mousePress(b, Qt::LeftButton, {}, middle);
        QTest::mouseMove(b, middle - QPoint(80, 40));
        QTest::mouseClick(b, Qt::RightButton, {}, middle);
        QTest::mouseRelease(b, Qt::LeftButton, {}, middle);
        QVERIFY(w.isAssayOpen());
    }

    void answersKeepRoomInASmallWindow()
    {
        MainWindow w;
        w.resize(900, 580);
        w.show();
        w.showPage(PageRegistry::indexOf(QStringLiteral("topology")));
        w.topologyPage()->loadExample(0);
        w.assay()->setWantedSize(AssayPanel::kSmallest);
        w.setAssayOpen(true);
        w.assay()->simulationButtons().first()->click();
        QTest::qWait(60);
        auto *conversation = w.assay()->findChildren<QScrollArea *>(QStringLiteral("assayScroll")).first();
        QVERIFY2(conversation->height() >= 90, qPrintable(QString::number(conversation->height())));
        QVERIFY(conversation->widget()->width() <= conversation->viewport()->width());
    }

    void challengeIsPlayedRepairedAndGivesTheDrawingBack()
    {
        MainWindow w;
        w.resize(1280, 800);
        w.show();
        w.showPage(PageRegistry::indexOf(QStringLiteral("topology")));
        TopologyPage *t = w.topologyPage();
        t->loadExample(1);
        const QJsonObject mine = t->network().toJson();
        w.setAssayOpen(true);
        AssayPanel *a = w.assay();
        QPushButton *go = a->simulationButtons().at(a->simulationButtons().size() - 2);
        QCOMPARE(go->accessibleName(), QStringLiteral("Challenge me"));
        go->click();
        QVERIFY(t->inChallenge());
        a->refreshQuestions();
        QVERIFY(a->questionButtons().isEmpty()); // nothing that gives it away
        QCOMPARE(a->simulationButtons().size(), 2);
        QCOMPARE(t->problemList()->count(), 1);
        QVERIFY(t->problemList()->item(0)->text().contains(QStringLiteral("Hidden")));

        a->simulationButtons().first()->click(); // a hint
        QCOMPARE(t->hintsUsed(), 1);
        QCOMPARE(a->answers().last().text, t->challenge()->hints.first());

        // Repairing it, here by the known solution, wins at once.
        QSignalSpy solved(t, &TopologyPage::challengeSolved);
        t->setNetwork(t->challenge()->healthy, false);
        QVERIFY(t->isChallengeSolved());
        QTRY_COMPARE(solved.size(), 1);
        QVERIFY(a->answers().last().text.contains(QStringLiteral("Found it!")));
        QVERIFY(!t->resultIsFailure());
        QCOMPARE(t->suggestedLevel(), Topo::ChallengeLevel::Medium);
        t->endChallenge();
        QCOMPARE(t->network().toJson(), mine);

        // Giving up shows the solution, and the drawing is still safe.
        t->startChallenge(Topo::ChallengeLevel::Hard);
        const QStringList solution = t->giveUp();
        QCOMPARE(solution.size(), 2);
        QVERIFY(t->challengeIsOver() && !t->isChallengeSolved());
        t->undo(); // back to the broken one, without a win
        QVERIFY(!t->isChallengeSolved());
        t->loadExample(0); // something else ends it
        QVERIFY(!t->inChallenge());
        t->undo();
        QCOMPARE(t->network().toJson(), mine);
    }

    void aChallengeNeverReplacesTheSavedDrawing()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("workspace.json"));
        TopologyPage t;
        QVERIFY(t.setStorage(file).isEmpty());
        t.loadExample(1);
        QFile saved(file);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QByteArray before = saved.readAll();
        saved.close();
        t.startChallenge(Topo::ChallengeLevel::Easy);
        t.addDevice(Topo::DeviceType::Pc, {0, 200});
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), before);
    }

    void everyButtonCanBeSeenAndReached()
    {
        MainWindow w;
        w.resize(1920, 1010);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.setAssayOpen(true);
        AssayPanel *a = w.assay();
        w.showPage(PageRegistry::indexOf(QStringLiteral("topology")));
        auto *area = a->findChildren<QScrollArea *>(QStringLiteral("assayScroll")).at(1);
        const auto check = [&](const QByteArray &where) {
            a->refreshQuestions();
            QTest::qWait(20);
            QVERIFY2(!a->simulationButtons().isEmpty(), where.constData());
            // The first simulation is there without scrolling, and no button is cut or hidden behind another.
            QWidget *first = a->simulationButtons().first();
            const QRect place(first->mapTo(area->viewport(), QPoint(0, 0)), first->size());
            QVERIFY2(area->viewport()->rect().contains(place) || a->card().height() < 500, where.constData());
            const QList<QPushButton *> all = a->questionButtons() + a->simulationButtons();
            for (QPushButton *b : all) {
                QVERIFY2(b->isVisible() && b->height() >= 20 && b->width() >= 40, where + ": " + b->accessibleName().toUtf8());
                QVERIFY2(b->parentWidget()->rect().contains(b->geometry()), where + ": " + b->accessibleName().toUtf8());
                area->ensureWidgetVisible(b, 0, 0);
                QVERIFY2(area->viewport()->rect().contains(QRect(b->mapTo(area->viewport(), QPoint(0, 0)), b->size())), where + ": " + b->accessibleName().toUtf8());
            }
            area->verticalScrollBar()->setValue(0);
        };
        for (const QSize &size : {QSize(380, 600), QSize(570, 600), QSize(300, 420), QSize(800, 900)}) {
            a->setWantedSize(size);
            emit a->sizeWanted();
            const QByteArray at = QByteArray::number(size.width()) + "x" + QByteArray::number(size.height());
            w.topologyPage()->setNetwork({});
            check("empty " + at);
            for (int i = 0; i < Topo::examples().size(); ++i) {
                w.topologyPage()->loadExample(i);
                check(at + " example " + QByteArray::number(i));
            }
            w.topologyPage()->startChallenge(Topo::ChallengeLevel::Easy);
            check("challenge " + at);
            w.topologyPage()->endChallenge();
        }
    }
};

QTEST_MAIN(TestAssay)
#include "tst_assay.moc"
