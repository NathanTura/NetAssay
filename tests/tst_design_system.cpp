// Tests for the design system and the data-integrity text rules:
//  - the stylesheet loads and every {{token}} is replaced,
//  - text colours meet WCAG AA contrast (projector legibility),
//  - every measurement state has its own wording, and no state other than
//    Ok/Stale ever displays a number,
//  - the state panel behaves for every kind.

#include <QtMath>
#include <QFile>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QtTest>
#include <tuple>

#include "core/Measurement.h"
#include "ui/Theme.h"
#include "widgets/StatePanel.h"
#include "widgets/StatusStamp.h"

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
