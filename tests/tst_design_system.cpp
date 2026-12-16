// Tests for the design system and the data-integrity text rules:
//  - the stylesheet loads and every {{token}} is replaced,
//  - text colours meet WCAG AA contrast (projector legibility),
//  - every measurement state has its own wording, and no state other than
//    Ok/Stale ever displays a number,
//  - the state panel behaves for every kind.

#include <QtMath>
#include <QClipboard>
#include <QFile>
#include <QMenu>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QtTest>
#include <tuple>

#include "core/Measurement.h"
#include "ui/Theme.h"
#include "widgets/StatePanel.h"
#include "widgets/StatusStamp.h"
#include "widgets/TableStyle.h"
#include "widgets/TableTextSelection.h"

namespace {

// WCAG 2.x relative luminance and contrast ratio.
double channel(double c)
{
    c /= 255.0;
    return c <= 0.03928 ? c / 12.92 : qPow((c + 0.055) / 1.055, 2.4);
}

double luminance(const QColor &c)
{
    return 0.2126 * channel(c.red()) + 0.7152 * channel(c.green()) + 0.0722 * channel(c.blue());
}

double contrast(const QColor &a, const QColor &b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (qMax(la, lb) + 0.05) / (qMin(la, lb) + 0.05);
}

const QList<MeasurementState> kAllStates{MeasurementState::NotTested, MeasurementState::Pending,
                                          MeasurementState::Ok,        MeasurementState::Failed,
                                          MeasurementState::Unavailable, MeasurementState::Stale};

} // namespace

class TestDesignSystem : public QObject
{
    Q_OBJECT

private slots:
    void tableTextIsSelectedByDraggingAndCopied()
    {
        QTableWidget table(3, 2);
        const QStringList addresses{QStringLiteral("142.251.209.78"), QStringLiteral("2a00:1450:4006:815::200e"), QStringLiteral("1.1.1.1")};
        for (int r = 0; r < 3; ++r) {
            table.setItem(r, 0, new QTableWidgetItem(QStringLiteral("A")));
            table.setItem(r, 1, new QTableWidgetItem(addresses.at(r)));
        }
        table.setEditTriggers(QAbstractItemView::NoEditTriggers);
        table.setSelectionBehavior(QAbstractItemView::SelectRows);
        table.setSelectionMode(QAbstractItemView::SingleSelection);
        TableStyle::apply(&table);
        table.setColumnWidth(1, 400);
        table.resize(600, 300);
        table.show();
        QClipboard *clipboard = QGuiApplication::clipboard();
        const TableTextSelection *selection = TableTextSelection::of(&table);
        QVERIFY(selection);

        const auto at = [&](int row, int x) {
            const QRect cell = table.visualRect(table.model()->index(row, 1));
            return QPoint(cell.left() + x, cell.center().y());
        };
        const auto drag = [&](QPoint from, QPoint to) {
            QWidget *view = table.viewport();
            QTest::mousePress(view, Qt::LeftButton, {}, from);
            QMouseEvent move(QEvent::MouseMove, QPointF(to), QPointF(view->mapToGlobal(to)), Qt::NoButton, Qt::LeftButton, {});
            QCoreApplication::sendEvent(view, &move);
            QTest::mouseRelease(view, Qt::LeftButton, {}, to);
        };

        drag(at(0, 1), at(0, 390)); // over the whole address
        QCOMPARE(selection->selectedText(), addresses.at(0));
        QTest::keyClick(&table, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(clipboard->text(), addresses.at(0));
        QCOMPARE(table.currentRow(), 0); // the row is selected as before

        const int half = TableStyle::kPadding + QFontMetrics(table.font()).horizontalAdvance(QStringLiteral("142.251"));
        drag(at(0, half), at(0, 1)); // backwards, over a part of it
        QCOMPARE(selection->selectedText(), QStringLiteral("142.251"));

        drag(at(0, 1), at(1, 390)); // over two rows: one address per line
        QCOMPARE(selection->selectedText(), addresses.at(0) + QLatin1Char('\n') + addresses.at(1));
        QCOMPARE(table.currentRow(), 0);
        table.grab();

        QTest::mouseClick(table.viewport(), Qt::LeftButton, {}, at(2, 20)); // a click alone selects no text
        QVERIFY(!selection->hasSelection());
        QCOMPARE(table.currentRow(), 2);
        QTest::mouseDClick(table.viewport(), Qt::LeftButton, {}, at(2, 20));
        QCOMPARE(selection->selectedText(), addresses.at(2));

        // Right-click: the value under the mouse, or its row.
        const QPoint p = at(1, 20);
        QContextMenuEvent ask(QContextMenuEvent::Mouse, p, table.viewport()->mapToGlobal(p));
        QCoreApplication::sendEvent(table.viewport(), &ask);
        auto *menu = table.findChild<QMenu *>(QStringLiteral("tableCopyMenu"));
        QVERIFY(menu);
        menu->actions().at(0)->trigger();
        QCOMPARE(clipboard->text(), addresses.at(1));
        menu->actions().at(1)->trigger();
        QCOMPARE(clipboard->text(), QStringLiteral("A\t") + addresses.at(1));
        menu->close();

        // A column too narrow for the address still copies all of it.
        table.setColumnWidth(1, 70);
        drag(at(1, 1), at(1, 69));
        QCOMPARE(selection->selectedText(), addresses.at(1));
        table.setRowCount(0); // nothing left to copy, and no crash
        QVERIFY(!selection->hasSelection());
    }

    void stylesheetLoadsWithAllTokensReplaced()
    {
        const QString qss = Theme::styleSheet();
        QVERIFY2(!qss.isEmpty(), "resource :/theme/assay.qss missing");
        QVERIFY2(!qss.contains(QStringLiteral("{{")), "unreplaced {{token}} in stylesheet");
        QVERIFY(qss.contains(Theme::colors().rail.name()));
    }

    void theAppearanceChangesEverywhereAndBack()
    {
        Theme::apply(*qApp);
        QTableWidget table(1, 1);
        auto *cell = new QTableWidgetItem(QStringLiteral("Failed"));
        cell->setForeground(Theme::colors().failed);
        table.setItem(0, 0, cell);
        QPushButton button;
        button.setIcon(Theme::icon(QStringLiteral("refresh"), &Theme::Palette::ink));
        const QImage light = button.icon().pixmap(18, 18).toImage();
        QSignalSpy changed(Theme::notifier(), &Theme::Notifier::changed);

        Theme::setAppearance(AppSettings::Appearance::Dark);
        QVERIFY(Theme::isDark());
        QCOMPARE(changed.count(), 1);
        QCOMPARE(cell->foreground().color(), Theme::darkPalette().failed);
        QVERIFY(button.icon().pixmap(18, 18).toImage() != light); // icons follow by themselves
        QVERIFY(!Theme::styleSheet().contains(QStringLiteral("{{")));
        QVERIFY(Theme::styleSheet().contains(QStringLiteral(":/icons/dark-down.svg")));
        for (const char *name : {"down", "up", "check", "radio", "clear", "branch-open", "branch-closed"}) {
            QVERIFY2(QFile::exists(QStringLiteral(":/icons/dark-%1.svg").arg(QLatin1String(name))), name);
            QVERIFY2(QFile::exists(QStringLiteral(":/icons/qss-%1.svg").arg(QLatin1String(name))), name);
        }
        Theme::setAppearance(AppSettings::Appearance::Light);
        QCOMPARE(cell->foreground().color(), Theme::lightPalette().failed);
        QCOMPARE(changed.count(), 2);
    }

    void brandArtworkRenders()
    {
        const QPixmap mark = Theme::brandMark(30, 1.0);
        QCOMPARE(mark.size(), QSize(30, 30));
        // Something was actually drawn (the SVG resource exists and parsed).
        const QImage img = mark.toImage();
        bool anyInk = false;
        for (int y = 0; y < img.height() && !anyInk; ++y)
            for (int x = 0; x < img.width() && !anyInk; ++x)
                anyInk = qAlpha(img.pixel(x, y)) > 0;
        QVERIFY(anyInk);
        QVERIFY(!Theme::appIcon().isNull());
    }

    void textColoursMeetContrastOnTheirGrounds_data()
    {
        QTest::addColumn<QColor>("fg");
        QTest::addColumn<QColor>("bg");
        for (const bool dark : {false, true}) {
            const Theme::Palette &c = dark ? Theme::darkPalette() : Theme::lightPalette();
            const auto row = [dark](const char *name) -> QTestData & { return QTest::newRow((QByteArray(dark ? "dark: " : "light: ") + name).constData()); };
            row("ink on sheet") << c.ink << c.sheet;
            row("ink2 on sheet") << c.ink2 << c.sheet;
            row("muted on sheet") << c.muted << c.sheet;
            row("muted on surface") << c.muted << c.surface;
            row("muted on selection") << c.muted << c.selection;
            row("ink on selection") << c.ink << c.selection;
            row("ink on hover") << c.ink << c.hover;
            row("railText on rail") << c.railText << c.rail;
            row("railMuted on rail") << c.railMuted << c.rail;
            row("railText on railHover") << c.railText << c.railHover;
            row("ink on railSelected") << c.ink << c.railSelected;
            row("codeText on codeBg") << c.codeText << c.codeBg;
            row("onAccent on accent") << c.onAccent << c.accent;
            row("onAccent on accentHover") << c.onAccent << c.accentHover;
            row("onFill on fill") << c.onFill << c.fill;
            row("onFill on fillHover") << c.onFill << c.fillHover;
            row("upload on surface") << c.upload << c.surface;
            row("accent on surface") << c.accent << c.surface;
            row("ok on surface") << c.ok << c.surface;
            row("failed on surface") << c.failed << c.surface;
            row("accent on sheet") << c.accent << c.sheet;
            row("accent on selection") << c.accent << c.selection;
            for (const auto &[fg, tint, name] : {std::tuple{c.ok, c.okTint, "ok"}, std::tuple{c.stale, c.staleTint, "stale"}, std::tuple{c.failed, c.failedTint, "failed"}}) {
                row((QByteArray(name) + " on sheet").constData()) << fg << c.sheet;
                row((QByteArray(name) + " on its tint").constData()) << fg << tint;
            }
            row("muted on neutralTint") << c.muted << c.neutralTint;
        }
    }

    void textColoursMeetContrastOnTheirGrounds()
    {
        QFETCH(QColor, fg);
        QFETCH(QColor, bg);
        const double ratio = contrast(fg, bg);
        QVERIFY2(ratio >= 4.5, qPrintable(QStringLiteral("contrast %1:1 is below 4.5:1").arg(ratio, 0, 'f', 2)));
    }

    void statusStatesHaveDistinctLabels()
    {
        QSet<QString> labels;
        for (MeasurementState s : kAllStates) {
            labels.insert(MeasurementText::stateLabel(s));
            QVERIFY(!MeasurementText::stateMeaning(s).isEmpty());
            QVERIFY(!MeasurementText::stateShort(s).isEmpty());
        }
        QCOMPARE(labels.size(), int(kAllStates.size()));
    }

    void onlyOkAndStaleShowAValue()
    {
        for (MeasurementState s : kAllStates) {
            Measurement m;
            m.state = s;
            m.value = 42.5; // a value is present, but must only show for Ok/Stale
            const QString shown = MeasurementText::valueText(m);
            const bool showsValue = shown.contains(QStringLiteral("42.5"));
            const bool mayShow = s == MeasurementState::Ok || s == MeasurementState::Stale;
            QCOMPARE(showsValue, mayShow);
        }
    }

    void notTestedAndUnavailableUseWordsNotZero()
    {
        Measurement m;
        QCOMPARE(MeasurementText::valueText(m), QStringLiteral("Not tested"));
        QCOMPARE(MeasurementText::collectedText(m), QStringLiteral("Never"));

        m.state = MeasurementState::Unavailable;
        m.error = QStringLiteral("tshark: command not found");
        QCOMPARE(MeasurementText::valueText(m), QStringLiteral("Unavailable"));
        QVERIFY(!MeasurementText::valueText(m).contains(QLatin1Char('0')));
    }

    void failedShowsTheRealError()
    {
        Measurement m;
        m.state = MeasurementState::Failed;
        m.error = QStringLiteral("ping: unknown host example.invalid");
        QCOMPARE(MeasurementText::valueText(m), m.error);
    }

    void okWithoutValueIsReportedNotHidden()
    {
        Measurement m;
        m.state = MeasurementState::Ok;
        QCOMPARE(MeasurementText::valueText(m), QStringLiteral("(no value recorded)"));
    }

    void collectedTimeIsShownInLocalTime()
    {
        Measurement m;
        m.state = MeasurementState::Ok;
        m.value = 1;

        // Collected today: time only.
        m.collectedAt = QDateTime::currentDateTimeUtc();
        QCOMPARE(MeasurementText::collectedText(m),
                 m.collectedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss")));

        // Collected on an earlier day: date only; the full time is in collectedFull().
        m.collectedAt = QDateTime(QDate(2020, 1, 2), QTime(10, 21, 4), QTimeZone::UTC);
        QCOMPARE(MeasurementText::collectedText(m),
                 m.collectedAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd")));
        QVERIFY(MeasurementText::collectedFull(m).startsWith(
            m.collectedAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
    }

    void stampWidgetFollowsItsState()
    {
        StatusStamp stamp;
        QCOMPARE(stamp.accessibleName(), QStringLiteral("NOT TESTED"));
        const QSize notTested = stamp.sizeHint();
        stamp.setState(MeasurementState::Ok);
        QCOMPARE(stamp.accessibleName(), QStringLiteral("OK"));
        QVERIFY(stamp.sizeHint().width() < notTested.width()); // "OK" is shorter
        QCOMPARE(stamp.toolTip(), MeasurementText::stateMeaning(MeasurementState::Ok));
    }

    void statePanelKinds()
    {
        StatePanel panel(StatePanel::Kind::Planned);
        QCOMPARE(panel.commandCount(), 0);
        panel.addCommand(QStringLiteral("ip -j addr"), QStringLiteral("Interfaces"));
        panel.addCommand(QStringLiteral("ip -j route"), QStringLiteral("Routes"));
        QCOMPARE(panel.commandCount(), 2);
        panel.clearCommands();
        QCOMPARE(panel.commandCount(), 0);

        panel.setKind(StatePanel::Kind::Error);
        panel.setDetail(QStringLiteral("bash: line 1: ss: command not found"));
        QCOMPARE(panel.kind(), StatePanel::Kind::Error);
        QCOMPARE(panel.detail(), QStringLiteral("bash: line 1: ss: command not found"));

        auto *stamp = panel.findChild<StatusStamp *>();
        QVERIFY(stamp);
        QCOMPARE(stamp->state(), MeasurementState::Failed);
        panel.setKind(StatePanel::Kind::Unavailable);
        QCOMPARE(stamp->state(), MeasurementState::Unavailable);
        panel.setKind(StatePanel::Kind::Loading);
        QCOMPARE(stamp->state(), MeasurementState::Pending);
        auto *rule = panel.findChild<ProgressRule *>();
        QVERIFY(rule);
        QVERIFY(rule->isActive());
        panel.setKind(StatePanel::Kind::Empty);
        QVERIFY(!rule->isActive());
    }
};

QTEST_MAIN(TestDesignSystem)
#include "tst_design_system.moc"
