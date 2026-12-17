#include "pages/TopologyPage.h"

#include "app/PageRegistry.h"
#include "core/AppSettings.h"
#include "topology/ExecutionPanel.h"
#include "topology/TopologyInspector.h"
#include "topology/TopologyToolBar.h"
#include "topology/TopologyView.h"
#include "ui/Motion.h"
#include "widgets/Celebration.h"
#include "ui/Theme.h"
#include "widgets/PageHeader.h"

#include <algorithm>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QPalette>
#include <QPushButton>
#include <QMenu>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStyle>
#include <QTabBar>
#include <QTextDocument>
#include <QPlainTextEdit>
#include <QListWidget>
#include <QTimer>
#include <QVBoxLayout>

using namespace Topo;

namespace {

constexpr int kUndoLimit = 100;
const QString kFileFilter = QStringLiteral("NetAssay topology (*.assay.json);;All files (*)");

QPushButton *compact(const QString &text, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setProperty("variant", QStringLiteral("secondary"));
    b->setProperty("density", QStringLiteral("compact"));
    return b;
}

QPalette editorColours()
{
    const Theme::Palette &c = Theme::editorPalette();
    QPalette p;
    p.setColor(QPalette::Window, c.surface);
    p.setColor(QPalette::WindowText, c.ink);
    p.setColor(QPalette::Base, c.surface);
    p.setColor(QPalette::AlternateBase, c.sheet);
    p.setColor(QPalette::Text, c.ink);
    p.setColor(QPalette::Button, c.surface);
    p.setColor(QPalette::ButtonText, c.ink);
    p.setColor(QPalette::Highlight, c.accent);
    p.setColor(QPalette::HighlightedText, c.onAccent);
    p.setColor(QPalette::PlaceholderText, c.muted);
    return p;
}

} // namespace

class TopologyPage::Host : public InspectorHost
{
public:
    explicit Host(TopologyPage *page) : m_page(page) {}
    const Network &network() const override { return m_page->m_network; }
    const Simulator &simulator() const override { return m_page->m_simulator; }
    bool inChallenge() const override { return m_page->m_challenge && !m_page->challengeIsOver(); }
    QString edit(const std::function<QString(Network &)> &change) override { return m_page->edit(change); }

private:
    TopologyPage *m_page;
};

// ---- Page ------------------------------------------------------------------------------

TopologyPage::TopologyPage(QWidget *parent)
    : QWidget(parent)
    , m_host(std::make_unique<Host>(this))
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);
    setProperty(Theme::kEditorProperty, true);
    setPalette(editorColours());
    setStyleSheet(Theme::editorStyleSheet());
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
        setPalette(editorColours());
        setStyleSheet(Theme::editorStyleSheet());
        m_panel->recolour();
        rebuildInspector();
        m_view->viewport()->update();
    });
    const PageInfo &info = PageRegistry::pages().at(PageRegistry::indexOf(QStringLiteral("topology")));

    auto *body = new QVBoxLayout(this);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);
    auto *header = new PageHeader(info.title, info.description, this);
    header->setSimulated(true);
    header->layout()->setContentsMargins(16, 9, 16, 8); // one slim row: the drawing needs the room
    if (auto *words = header->findChild<QLabel *>(QStringLiteral("pageDescription")))
        words->hide();
    header->setToolTip(info.description);
    body->addWidget(header);

    m_tools = new TopologyToolBar(this);
    m_from = m_tools->fromBox();
    m_to = m_tools->toBox();
    QMenu *menu = m_tools->menu();
    menu->addAction(QStringLiteral("New (empty workspace)"), this, [this] { setNetwork({}); });
    menu->addAction(QStringLiteral("Open…"), this, &TopologyPage::openFile);
    menu->addAction(QStringLiteral("Save a copy…"), this, &TopologyPage::saveFile);
    menu->addAction(QStringLiteral("Save as picture…"), this, &TopologyPage::savePicture);
    menu->addSeparator();
    QMenu *exampleMenu = menu->addMenu(QStringLiteral("Examples"));
    const QList<Example> all = examples();
    for (int i = 0; i < all.size(); ++i)
        exampleMenu->addAction(all.at(i).title, this, [this, i] { loadExample(i); });
    QMenu *challengeMenu = menu->addMenu(QStringLiteral("Challenge: find the mistake"));
    for (const ChallengeLevel level : {ChallengeLevel::Easy, ChallengeLevel::Medium, ChallengeLevel::Hard})
        challengeMenu->addAction(levelName(level), this, [this, level] { startChallenge(level); });
    menu->addSeparator();
    QAction *showInspector = menu->addAction(QStringLiteral("Inspector"), this, [this](bool on) { setInspectorVisible(on); });
    QAction *showPanel = menu->addAction(QStringLiteral("Steps, problems and output"), this, [this](bool on) { setPanelCollapsed(!on); });
    showInspector->setCheckable(true);
    showPanel->setCheckable(true);
    connect(menu, &QMenu::aboutToShow, this, [this, showInspector, showPanel] {
        showInspector->setChecked(isInspectorVisible());
        showPanel->setChecked(!m_panel->isCollapsed());
    });
    body->addWidget(m_tools);

    // The challenge, while there is one.
    m_challengeBar = new QFrame(this);
    m_challengeBar->setObjectName(QStringLiteral("challengeBar"));
    auto *bar = new QHBoxLayout(m_challengeBar);
    bar->setContentsMargins(14, 8, 8, 8);
    bar->setSpacing(8);
    m_challengeText = new QLabel(m_challengeBar);
    m_challengeText->setObjectName(QStringLiteral("challengeText"));
    m_challengeText->setWordWrap(true);
    m_challengeTimeLabel = new QLabel(m_challengeBar);
    m_challengeTimeLabel->setObjectName(QStringLiteral("challengeTime"));
    m_hintButton = compact(QStringLiteral("Hint"), m_challengeBar);
    m_giveUpButton = compact(QStringLiteral("Give up"), m_challengeBar);
    m_againButton = compact(QStringLiteral("Next challenge"), m_challengeBar);
    m_backButton = compact(QStringLiteral("My drawing"), m_challengeBar);
    m_backButton->setToolTip(QStringLiteral("End the challenge and bring your own drawing back"));
    bar->addWidget(m_challengeText, 1);
    for (QWidget *w : std::initializer_list<QWidget *>{m_challengeTimeLabel, m_hintButton, m_giveUpButton, m_againButton, m_backButton})
        bar->addWidget(w);
    m_challengeBar->hide();
    body->addWidget(m_challengeBar);
    m_challengeTick = new QTimer(this);
    m_challengeTick->setInterval(250);
    connect(m_challengeTick, &QTimer::timeout, this, [this] { m_challengeTimeLabel->setText(challengeTime()); });
    connect(m_hintButton, &QPushButton::clicked, this, [this] { nextHint(); });
    connect(m_giveUpButton, &QPushButton::clicked, this, [this] { giveUp(); });
    connect(m_againButton, &QPushButton::clicked, this, [this] { startChallenge(m_nextLevel); });
    connect(m_backButton, &QPushButton::clicked, this, &TopologyPage::endChallenge);

    // Tools, canvas and inspector; below them the results.
    m_rows = new QSplitter(Qt::Vertical, this);
    m_rows->setObjectName(QStringLiteral("editorSplitter"));
    m_rows->setChildrenCollapsible(false);
    m_rows->setHandleWidth(1); // a thin line; the mouse still catches it a few pixels beside
    auto *workspace = new QWidget(m_rows);
    auto *across = new QHBoxLayout(workspace);
    across->setContentsMargins(0, 0, 0, 0);
    across->setSpacing(0);
    connect(m_tools, &TopologyToolBar::deviceRequested, this, [this](DeviceType type) { addDevice(type, m_view->freeSpot()); });
    across->addWidget(m_tools->strip());
    m_columns = new QSplitter(Qt::Horizontal, workspace);
    m_columns->setObjectName(QStringLiteral("editorSplitter"));
    m_columns->setChildrenCollapsible(false);
    m_columns->setHandleWidth(1); // a thin line; the mouse still catches it a few pixels beside
    m_view = new TopologyView(m_columns);
    m_view->setMinimumSize(240, 130);
    m_view->setNetwork(&m_network);
    m_inspector = new TopologyInspector(m_host.get(), m_columns);
    m_inspector->setMinimumWidth(220);
    m_columns->setStretchFactor(0, 1);
    m_columns->setStretchFactor(1, 0);
    across->addWidget(m_columns, 1);
    m_showInspector = new QPushButton(workspace);
    m_showInspector->setObjectName(QStringLiteral("inspectorStrip"));
    m_showInspector->setIcon(Theme::editorIcon(QStringLiteral("topo-collapse-left"), &Theme::Palette::ink2));
    m_showInspector->setIconSize({16, 16});
    m_showInspector->setFixedWidth(26);
    m_showInspector->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    m_showInspector->setToolTip(QStringLiteral("Show the inspector"));
    m_showInspector->setAccessibleName(QStringLiteral("Show the inspector"));
    m_showInspector->hide();
    across->addWidget(m_showInspector);
    m_panel = new ExecutionPanel(m_rows);
    connect(m_panel->findChild<QTabBar *>(), &QTabBar::currentChanged, this, &TopologyPage::arrange);
    makeStartCard();
    m_rows->setStretchFactor(0, 1);
    m_rows->setStretchFactor(1, 0);
    body->addWidget(m_rows, 1);

    // Behaviour.
    connect(m_tools, &TopologyToolBar::toolChosen, this, &TopologyPage::useTool);
    connect(m_tools, &TopologyToolBar::deleteRequested, this, &TopologyPage::deleteSelected);
    connect(m_tools, &TopologyToolBar::undoRequested, this, &TopologyPage::undo);
    connect(m_tools, &TopologyToolBar::redoRequested, this, &TopologyPage::redo);
    connect(m_tools, &TopologyToolBar::fitRequested, m_view, &TopologyView::fitAll);
    connect(m_tools, &TopologyToolBar::zoomRequested, m_view, &TopologyView::setZoom);
    connect(m_view, &TopologyView::zoomChanged, m_tools, &TopologyToolBar::setZoom);
    connect(m_tools, &TopologyToolBar::runRequested, this, &TopologyPage::sendPing);
    connect(m_tools, &TopologyToolBar::stopRequested, m_view, &TopologyView::stopPlaying);
    connect(m_tools, &TopologyToolBar::replayRequested, this, [this] {
        m_view->play(m_result.steps);
        m_tools->setPlaying(m_view->isPlaying());
    });
    connect(m_view, &TopologyView::playingFinished, this, [this] { m_tools->setPlaying(false); });
    connect(m_view, &TopologyView::connectModeEnded, this, [this] { useTool(TopologyView::Tool::Select); });
    connect(m_view, &TopologyView::connectRequested, this, &TopologyPage::connectDevices);
    connect(m_view, &TopologyView::deviceDropped, this, &TopologyPage::addDevice);
    connect(m_view, &TopologyView::menuRequested, this, &TopologyPage::showMenu);
    connect(m_view, &TopologyView::editRequested, this, &TopologyPage::editDevice);
    connect(m_view, &TopologyView::cableHanging, this,
            [this] { setMessage(QStringLiteral("Now click the device the cable goes to. Esc drops it."), false); });
    connect(m_view, &TopologyView::cableDropped, this, [this] { setMessage({}, false); });
    connect(m_view, &TopologyView::deleteRequested, this, &TopologyPage::deleteSelected);
    connect(m_view, &TopologyView::selectionChanged, this, &TopologyPage::rebuildInspector);
    connect(m_view, &TopologyView::devicesMoved, this, [this](const QHash<int, QPointF> &positions) {
        remember();
        for (auto it = positions.cbegin(); it != positions.cend(); ++it) {
            if (Device *d = m_network.device(it.key()))
                d->pos = it.value();
        }
        changed(false);
    });
    connect(m_inspector, &TopologyInspector::deleteRequested, this, &TopologyPage::deleteSelected);
    connect(m_inspector, &TopologyInspector::deviceChosen, m_view, &TopologyView::selectDevice, Qt::QueuedConnection);
    connect(m_inspector, &TopologyInspector::linkChosen, m_view, &TopologyView::selectLink, Qt::QueuedConnection);
    connect(m_inspector, &TopologyInspector::collapseRequested, this, [this] { setInspectorVisible(false); });
    connect(m_showInspector, &QPushButton::clicked, this, [this] { setInspectorVisible(true); });
    connect(m_panel, &ExecutionPanel::collapseToggled, this, &TopologyPage::setPanelCollapsed);
    connect(m_panel, &ExecutionPanel::problemChosen, this, [this](int id) {
        if (id)
            m_view->selectDevice(id);
    });
    connect(m_view, &TopologyView::stepShown, m_panel, &ExecutionPanel::setCurrentStep);
    connect(m_panel, &ExecutionPanel::stepChosen, this, [this](int row) {
        if (row < 0 || row >= m_result.steps.size())
            return;
        m_view->stopPlaying();
        m_view->showStep(m_result.steps.at(row), false); // chosen by hand: show just this step
    });
    // Another device was chosen: at its usual address again.
    connect(m_to, &QComboBox::currentIndexChanged, this, [this] { m_target.clear(); });
    connect(m_columns, &QSplitter::splitterMoved, this, [this] { m_inspectorWidth = m_inspector->width(); });
    connect(m_rows, &QSplitter::splitterMoved, this, [this] { m_panelHeight = m_panel->height(); });

    const auto shortcut = [this](const QKeySequence &keys, QWidget *where, Qt::ShortcutContext context, const std::function<void()> &action) {
        connect(new QShortcut(keys, where, nullptr, nullptr, context), &QShortcut::activated, this, action);
    };
    // Single letters only while the canvas has the keyboard, so they never disturb typing.
    shortcut(Qt::Key_V, m_view, Qt::WidgetShortcut, [this] { useTool(TopologyView::Tool::Select); });
    shortcut(Qt::Key_C, m_view, Qt::WidgetShortcut, [this] { useTool(TopologyView::Tool::Connect); });
    shortcut(Qt::Key_M, m_view, Qt::WidgetShortcut, [this] { useTool(TopologyView::Tool::Move); });
    shortcut(Qt::Key_F, m_view, Qt::WidgetShortcut, [this] { m_view->fitAll(); });
    const auto everywhere = Qt::WidgetWithChildrenShortcut;
    shortcut(QKeySequence::Undo, this, everywhere, [this] { undo(); });
    shortcut(Qt::CTRL | Qt::Key_Y, this, everywhere, [this] { redo(); });
    shortcut(Qt::CTRL | Qt::SHIFT | Qt::Key_Z, this, everywhere, [this] { redo(); });
    shortcut(Qt::CTRL | Qt::Key_Plus, this, everywhere, [this] { m_view->setZoom(m_view->zoom() * 1.15); });
    shortcut(Qt::CTRL | Qt::Key_Equal, this, everywhere, [this] { m_view->setZoom(m_view->zoom() * 1.15); });
    shortcut(Qt::CTRL | Qt::Key_Minus, this, everywhere, [this] { m_view->setZoom(m_view->zoom() / 1.15); });
    shortcut(Qt::Key_F5, this, everywhere, [this] { sendPing(); });

    changed(true);
    rebuildInspector();
}

TopologyPage::~TopologyPage()
{
    // Child widgets are destroyed after this destructor and can still report
    // "selection changed" or "focus lost" then; nobody is left to listen.
    for (QObject *child : findChildren<QObject *>())
        child->blockSignals(true);
    delete m_inspector; // while the host it asks still exists
}

// In the middle of an empty canvas: what to do first.
void TopologyPage::makeStartCard()
{
    m_start = new QWidget(m_view);
    m_start->setObjectName(QStringLiteral("topoStart"));
    auto *column = new QVBoxLayout(m_start);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(6);
    auto *title = new QLabel(QStringLiteral("Build a network"), m_start);
    title->setObjectName(QStringLiteral("topoStartTitle"));
    auto *words = new QLabel(QStringLiteral("Click a device above, or drag it here.\nThen pull a cable from its plus to the next device."), m_start);
    words->setObjectName(QStringLiteral("topoStartText"));
    auto *example = new QPushButton(QStringLiteral("Open an example"), m_start);
    example->setObjectName(QStringLiteral("topoStartExample"));
    auto *find = compact(QStringLiteral("Find a hidden mistake"), m_start);
    connect(example, &QPushButton::clicked, this, [this] { loadExample(0); });
    connect(find, &QPushButton::clicked, this, [this] { startChallenge(ChallengeLevel::Easy); });
    for (QLabel *l : {title, words}) {
        l->setAlignment(Qt::AlignCenter);
        column->addWidget(l);
    }
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    row->addStretch(1);
    row->addWidget(example);
    row->addWidget(find);
    row->addStretch(1);
    column->addSpacing(8);
    column->addLayout(row);
    m_view->installEventFilter(this);
}

bool TopologyPage::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_view && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
        m_start->adjustSize();
        m_start->move((m_view->width() - m_start->width()) / 2, (m_view->height() - m_start->height()) / 2);
    }
    return QWidget::eventFilter(object, event);
}

// ---- Sizes -----------------------------------------------------------------------------------

// The canvas gets what the other areas do not need. Sizes chosen by hand stay as far as they fit.
void TopologyPage::arrange()
{
    const int across = m_columns->width();
    if (isInspectorVisible() && across > 0) {
        const int usual = width() >= 1300 ? 320 : width() >= 900 ? 280 : 230;
        const int inspector = qBound(220, m_inspectorWidth ? m_inspectorWidth : usual, qMax(220, across / 2));
        m_columns->setSizes({across - inspector - m_columns->handleWidth(), inspector});
    }
    const int down = m_rows->height();
    if (down > 0) {
        // Small while there is nothing to read in it.
        const auto tab = m_panel->currentTab();
        const bool little = tab == ExecutionPanel::Steps      ? m_result.steps.isEmpty()
                            : tab == ExecutionPanel::Problems ? m_panel->problemList()->count() <= 2
                                                              : m_panel->output()->document()->blockCount() <= 2;
        const int usual = little ? 92 : qBound(150, down * 28 / 100, 216);
        const int panel = m_panel->isCollapsed() ? m_panel->collapsedHeight() : qBound(90, m_panelHeight ? m_panelHeight : usual, qMax(110, down * 2 / 3));
        m_rows->setSizes({down - panel - m_rows->handleWidth(), panel});
    }
}

void TopologyPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    layout()->activate();
    arrange();
}

void TopologyPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    layout()->activate();
    arrange();
}

void TopologyPage::setInspectorVisible(bool visible)
{
    m_inspector->setVisible(visible);
    m_showInspector->setVisible(!visible);
    m_columns->parentWidget()->layout()->activate();
    arrange();
}

bool TopologyPage::isInspectorVisible() const { return !m_inspector->isHidden(); }

void TopologyPage::setPanelCollapsed(bool collapsed)
{
    m_panel->setCollapsed(collapsed);
    m_panel->setMaximumHeight(collapsed ? m_panel->collapsedHeight() : QWIDGETSIZE_MAX);
    m_panel->setMinimumHeight(collapsed ? m_panel->collapsedHeight() : 90);
    arrange();
}

void TopologyPage::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    m_view->stopPlaying(); // no animation while nobody looks
}

// ---- Changes ------------------------------------------------------------------------------

void TopologyPage::remember()
{
    m_undo << m_network.toJson();
    if (m_undo.size() > kUndoLimit)
        m_undo.removeFirst();
    m_redo.clear();
}

void TopologyPage::changed(bool rebuildView)
{
    m_simulator.reset();
    if (rebuildView)
        m_view->refresh();
    if (m_view->connectMode())
        m_view->setConnectMode(true); // the new items need its cursor, too
    updateTargets();
    updateProblems();
    m_start->setVisible(m_network.devices().isEmpty());

    // An old result says nothing about the changed network.
    if (rebuildView && !m_result.summary.isEmpty()) {
        m_result = {};
        m_panel->clearResult();
        setMessage(QStringLiteral("The network has changed. Run the simulation again."), false);
    }
    arrange();
    updateTools();
    if (!m_storage.isEmpty() && !m_challenge) // a challenge never replaces the own drawing
        saveTo(m_storage);
    checkChallenge();
}

void TopologyPage::updateTools()
{
    m_tools->setCan(!m_undo.isEmpty(), !m_redo.isEmpty(), !m_view->selectedDevices().isEmpty() || m_view->selectedLink(),
                    m_from->count() > 0, !m_result.steps.isEmpty());
    m_tools->setPlaying(m_view->isPlaying());
}

void TopologyPage::useTool(TopologyView::Tool tool)
{
    const bool wasConnecting = m_view->connectMode();
    m_view->setTool(tool);
    m_tools->setTool(tool);
    if (tool == TopologyView::Tool::Connect) {
        m_view->setFocus();
        setMessage(QStringLiteral("Connecting: click two devices, or drag from one to the other. Esc ends it."), false);
    } else if (wasConnecting) {
        setMessage({}, false);
    }
}

void TopologyPage::setMessage(const QString &text, bool isProblem) { m_panel->setMessage(text, isProblem); }

QString TopologyPage::resultText() const { return m_panel->message(); }
bool TopologyPage::resultIsFailure() const { return m_panel->messageIsProblem(); }
QListWidget *TopologyPage::stepList() const { return m_panel->stepList(); }
QListWidget *TopologyPage::problemList() const { return m_panel->problemList(); }
QWidget *TopologyPage::inspector() const { return m_inspector->content(); }

// One change from the inspector: all or nothing, and one step for Undo.
QString TopologyPage::edit(const std::function<QString(Network &)> &change)
{
    Network next = m_network;
    const QString problem = change(next);
    if (!problem.isEmpty())
        return problem;
    const QJsonObject before = m_network.toJson();
    if (next.toJson() == before)
        return {};
    remember();
    m_network = next;
    changed(true);
    return {};
}

void TopologyPage::toggleLink(int link, bool on)
{
    if (!m_network.link(link))
        return;
    remember();
    m_network.setLinkUp(link, on);
    changed(true);
    rebuildInspector();
}

void TopologyPage::setNetwork(const Network &network, bool undoable)
{
    if (undoable && m_challenge)
        endChallenge(); // something else was opened
    if (undoable)
        remember();
    m_network = network;
    useTool(TopologyView::Tool::Select);
    m_view->selectDevice(0); // ids of the old drawing mean nothing in the new one
    changed(true);
    m_panel->clearResult(true);
    setMessage({}, false);
    rebuildInspector();
    m_view->fitAll();
}

void TopologyPage::loadExample(int index)
{
    const QList<Example> all = examples();
    if (index >= 0 && index < all.size())
        setNetwork(all.at(index).network);
}

void TopologyPage::undo()
{
    if (m_undo.isEmpty())
        return;
    m_redo << m_network.toJson();
    m_network = Network::fromJson(m_undo.takeLast(), nullptr).value_or(Network{});
    changed(true);
    rebuildInspector();
}

void TopologyPage::redo()
{
    if (m_redo.isEmpty())
        return;
    m_undo << m_network.toJson();
    m_network = Network::fromJson(m_redo.takeLast(), nullptr).value_or(Network{});
    changed(true);
    rebuildInspector();
}

void TopologyPage::addDevice(DeviceType type, const QPointF &pos)
{
    if (m_network.devices().size() >= Network::kMaxDevices) {
        setMessage(QStringLiteral("The workspace is full (%1 devices).").arg(Network::kMaxDevices), true);
        return;
    }
    remember();
    const int id = m_network.addDevice(type, pos);
    changed(true);
    m_view->selectDevice(id);
}

void TopologyPage::connectDevices(int a, int b)
{
    const QJsonObject before = m_network.toJson();
    const QString problem = m_network.connectDevices(a, b);
    if (!problem.isEmpty()) {
        // Say what occupies the port, and show it.
        QString where;
        for (const int id : {a, b}) {
            const Device *d = m_network.device(id);
            if (!d || !where.isEmpty())
                continue;
            int taken = 0;
            for (int p = 0; p < d->ports.size(); ++p)
                taken += m_network.linkAt(id, p) != nullptr;
            const Link *l = m_network.linkAt(id, 0);
            if (taken < d->ports.size() || !l || d->ports.size() > 1)
                continue;
            const Device *other = m_network.device(l->other(id));
            where = QStringLiteral("%1 %2 is already in use: the marked cable goes to %3 %4. Delete it, or connect %1 through a switch.")
                        .arg(d->name, d->ports.at(0).name, other->name, other->ports.at(l->portOf(other->id)).name);
            m_view->pointOutLink(l->id);
        }
        setMessage(where.isEmpty() ? problem : where, true);
        return;
    }
    m_undo << before;
    m_redo.clear();
    changed(true);
    setMessage(QStringLiteral("Connected %1 and %2.").arg(m_network.device(a)->name, m_network.device(b)->name), false);
    rebuildInspector();
}

void TopologyPage::deleteSelected()
{
    const QList<int> devices = m_view->selectedDevices();
    const int link = m_view->selectedLink();
    if (devices.isEmpty() && !link)
        return;
    remember();
    for (const int id : devices)
        m_network.removeDevice(id);
    if (devices.isEmpty())
        m_network.removeLink(link);
    changed(true);
    rebuildInspector();
}

void TopologyPage::removeCables(int device)
{
    QList<int> cables;
    for (const Link &l : m_network.links()) {
        if (l.touches(device))
            cables << l.id;
    }
    if (cables.isEmpty())
        return;
    remember();
    for (const int id : std::as_const(cables))
        m_network.removeLink(id);
    changed(true);
    rebuildInspector();
}

void TopologyPage::editDevice(int id)
{
    m_view->selectDevice(id);
    setInspectorVisible(true);
    m_inspector->focusName();
}

// Only actions that work on the thing under the mouse.
void TopologyPage::showMenu(int device, int link, const QPointF &scenePos, const QPoint &globalPos)
{
    auto *menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("topologyMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const int chosen = int(m_view->selectedDevices().size());
    if (device && chosen > 1) {
        menu->addAction(QStringLiteral("Delete %1 devices\tDel").arg(chosen), this, &TopologyPage::deleteSelected);
    } else if (const Device *d = m_network.device(device)) {
        menu->addAction(QStringLiteral("Edit %1").arg(d->name), this, [this, device] { editDevice(device); });
        menu->addAction(QStringLiteral("Connect a cable"), this, [this, device] {
            m_view->pullCable(device);
            setMessage(QStringLiteral("Now click the device the cable goes to. Esc drops it."), false);
        });
        if (d->type != DeviceType::Switch) {
            menu->addAction(QStringLiteral("Ping from here"), this, [this, device] { m_from->setCurrentIndex(m_from->findData(device)); });
            menu->addAction(QStringLiteral("Ping to here"), this, [this, device] { m_to->setCurrentIndex(m_to->findData(device)); });
            const auto &all = m_network.devices();
            if (std::any_of(all.cbegin(), all.cend(), [](const Device &x) { return x.dnsServer; })) // the sender then asks for the address first
                menu->addAction(QStringLiteral("Ping to here by name (DNS)"), this, [this, device, name = d->name] {
                    chooseTarget(name, device);
                    sendPing();
                });
        }
        menu->addSeparator();
        const bool wired = std::any_of(m_network.links().cbegin(), m_network.links().cend(), [device](const Link &l) { return l.touches(device); });
        menu->addAction(QStringLiteral("Remove its cables"), this, [this, device] { removeCables(device); })->setEnabled(wired);
        menu->addAction(QStringLiteral("Delete\tDel"), this, &TopologyPage::deleteSelected);
    } else if (const Link *l = m_network.link(link)) {
        menu->addAction(l->up ? QStringLiteral("Switch the cable off") : QStringLiteral("Switch the cable on"), this,
                        [this, link, on = !l->up] { toggleLink(link, on); });
        menu->addSeparator();
        menu->addAction(QStringLiteral("Delete the cable\tDel"), this, &TopologyPage::deleteSelected);
    } else {
        for (const DeviceType type : {DeviceType::Pc, DeviceType::Laptop, DeviceType::Server, DeviceType::Switch, DeviceType::Router})
            menu->addAction(QStringLiteral("Add %1 here").arg(typeName(type).toLower().replace(QLatin1String("pc"), QLatin1String("PC"))), this,
                            [this, type, scenePos] { addDevice(type, scenePos); });
        menu->addSeparator();
        menu->addAction(QStringLiteral("Undo\tCtrl+Z"), this, &TopologyPage::undo)->setEnabled(!m_undo.isEmpty());
        menu->addAction(QStringLiteral("Fit view\tF"), this, [this] { m_view->fitAll(); });
    }
    menu->popup(globalPos);
}

void TopologyPage::savePicture()
{
    const QImage image = m_view->picture();
    if (image.isNull()) {
        setMessage(QStringLiteral("The workspace is empty, so there is nothing to draw."), true);
        return;
    }
    const QString file = QFileDialog::getSaveFileName(window(), QStringLiteral("Save as picture"), QStringLiteral("network.png"),
                                                      QStringLiteral("PNG picture (*.png)"));
    if (file.isEmpty())
        return;
    const bool ok = image.save(file);
    if (ok)
        Motion::confirm(m_tools->menuButton());
    setMessage(ok ? QStringLiteral("Saved to %1").arg(QDir::toNativeSeparators(file)) : QStringLiteral("The picture could not be saved."), !ok);
}

// The address a device is pinged at: of a port with a cable, if there is one.
QString TopologyPage::addressOf(int device) const
{
    const Device *d = m_network.device(device);
    QString address;
    for (int p = 0; d && p < d->ports.size(); ++p) {
        if (!d->ports.at(p).usable())
            continue;
        if (m_network.linkAt(device, p))
            return ipText(*d->ports.at(p).ip);
        if (address.isEmpty())
            address = ipText(*d->ports.at(p).ip);
    }
    return address;
}

// Both lists hold the same: every device that can send and answer, by its name.
void TopologyPage::updateTargets()
{
    for (QComboBox *box : {m_from, m_to}) {
        const int before = box->currentData().toInt();
        const bool empty = box->count() == 0;
        const QSignalBlocker block(box);
        box->clear();
        for (const Device &d : m_network.devices()) {
            if (d.type != DeviceType::Switch)
                box->addItem(d.name, d.id);
        }
        const int again = empty ? -1 : box->findData(before);
        const bool lone = box == m_to && !empty && !before && !m_target.isEmpty(); // an address without a device
        box->setCurrentIndex(again >= 0 ? again : lone ? -1 : box == m_to && box->count() > 1 ? 1 : 0);
        if (again < 0 && !lone && box == m_to)
            m_target.clear();
        box->setPlaceholderText(lone ? m_target : box->count() ? QString() : QStringLiteral("No device"));
        box->setEnabled(box->count() > 0);
    }
}

// Chooses whom to ping: an address or a name. The list shows the device; what is not
// its usual address (its name, another port, an address nobody has) is remembered.
void TopologyPage::chooseTarget(const QString &target, int device)
{
    const auto wanted = parseIp(target);
    for (const Device &d : m_network.devices()) {
        if (device)
            break;
        if (d.name.compare(target, Qt::CaseInsensitive) == 0
            || (wanted && std::any_of(d.ports.cbegin(), d.ports.cend(), [&wanted](const Interface &i) { return i.ip == wanted; })))
            device = d.id;
    }
    m_to->setPlaceholderText(target);
    m_to->setCurrentIndex(device ? m_to->findData(device) : -1);
    m_target = device && target == addressOf(device) ? QString() : target;
}

void TopologyPage::updateProblems()
{
    const bool hidden = m_challenge && !challengeIsOver(); // that would be too easy
    const QList<Problem> list = hidden ? QList<Problem>() : Simulator::check(m_network);
    m_panel->setProblems(m_network, list, hidden);
    m_view->setProblems(list, !hidden);
}

// ---- Challenge -------------------------------------------------------------------------------------

void TopologyPage::startChallenge(ChallengeLevel level)
{
    startChallenge(makeChallenge(level, *QRandomGenerator::global()));
}

void TopologyPage::startChallenge(const Challenge &challenge)
{
    if (!m_challenge) {
        m_mine = m_network.toJson();
        m_mineUndo = m_undo;
    }
    m_challenge = challenge;
    m_solved = false;
    m_hints = 0;
    m_challengeMs = 0;
    m_undo.clear(); // nothing before this belongs to the challenge
    m_redo.clear();
    m_challengeClock.start();
    m_challengeTick->start();
    setNetwork(challenge.broken, false);
    // The ping that should work is ready to be sent.
    m_from->setCurrentIndex(m_from->findData(challenge.from));
    chooseTarget(challenge.target, challenge.to);
    showChallenge();
    emit challengeChanged();
}

QString TopologyPage::challengeTime() const
{
    const qint64 s = (m_challengeTick->isActive() ? m_challengeClock.elapsed() : m_challengeMs) / 1000;
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

void TopologyPage::showChallenge()
{
    m_challengeBar->setVisible(m_challenge.has_value());
    if (!m_challenge)
        return;
    const bool over = !m_challengeTick->isActive();
    QString text;
    if (m_solved)
        text = QStringLiteral("Repaired in %1%2. %3").arg(challengeTime(), m_hints == 0 ? QStringLiteral(" without a hint") : m_hints == 1 ? QStringLiteral(" with 1 hint") : QStringLiteral(" with %1 hints").arg(m_hints), m_challenge->solution.join(QLatin1Char(' ')));
    else if (over)
        text = m_challenge->solution.join(QLatin1Char(' '));
    else
        text = QStringLiteral("%1 %2 Find the %3 and repair it.").arg(levelName(m_challenge->level) + QLatin1Char('.'), m_challenge->complaint, m_challenge->solution.size() > 1 ? QStringLiteral("%1 mistakes").arg(m_challenge->solution.size()) : QStringLiteral("mistake"));
    if (!over && m_hints > 0)
        text += QStringLiteral("\nHint: %1").arg(m_challenge->hints.at(m_hints - 1));
    m_challengeText->setText(text);
    m_challengeTimeLabel->setText(challengeTime());
    m_hintButton->setVisible(!over);
    m_hintButton->setEnabled(m_hints < m_challenge->hints.size());
    m_giveUpButton->setVisible(!over);
    m_againButton->setVisible(over);
    if (m_challengeBar->property("solved").toBool() != m_solved) {
        m_challengeBar->setProperty("solved", m_solved);
        for (QWidget *w : std::initializer_list<QWidget *>{m_challengeBar, m_challengeText, m_challengeTimeLabel}) {
            w->setProperty("solved", m_solved);
            w->style()->unpolish(w);
            w->style()->polish(w);
        }
    }
}

QString TopologyPage::nextHint()
{
    if (!m_challenge || !m_challengeTick->isActive() || m_hints >= m_challenge->hints.size())
        return {};
    ++m_hints;
    showChallenge();
    emit challengeChanged();
    return m_challenge->hints.at(m_hints - 1);
}

QStringList TopologyPage::giveUp()
{
    if (!m_challenge || !m_challengeTick->isActive())
        return {};
    m_challengeMs = qMax<qint64>(1, m_challengeClock.elapsed());
    m_challengeTick->stop();
    remember(); // Undo shows the broken one again
    m_network = m_challenge->healthy;
    changed(true);
    rebuildInspector();
    m_view->selectDevice(m_challenge->suspect);
    showChallenge();
    emit challengeChanged();
    return m_challenge->solution;
}

void TopologyPage::endChallenge()
{
    if (!m_challenge)
        return;
    m_challengeTick->stop();
    m_challenge.reset();
    m_solved = false;
    m_undo = m_mineUndo;
    m_redo.clear();
    setNetwork(Network::fromJson(m_mine, nullptr).value_or(Network{}), false);
    showChallenge();
    emit challengeChanged();
}

// After every change: does everyone reach everyone again?
void TopologyPage::checkChallenge()
{
    if (!m_challenge || m_solved || !m_challengeTick->isActive() || !isRepaired(m_network, m_challenge->healthy))
        return;
    m_challengeMs = qMax<qint64>(1, m_challengeClock.elapsed());
    m_challengeTick->stop();
    m_solved = true;
    m_nextLevel = m_challenge->level == ChallengeLevel::Easy ? ChallengeLevel::Medium : ChallengeLevel::Hard;
    // Best times are kept only where the drawing is kept, so not in tests. Hints cost the record.
    bool best = false;
    if (!m_storage.isEmpty() && m_hints == 0) {
        const qint64 before = AppSettings::bestChallenge(int(m_challenge->level));
        best = before <= 0 || m_challengeMs < before;
        if (best)
            AppSettings::setBestChallenge(int(m_challenge->level), m_challengeMs);
    }
    updateProblems();
    showChallenge();
    // Not from inside the change that is still being worked on.
    QTimer::singleShot(0, this, [this, best] {
        if (!m_solved)
            return;
        Celebration::over(m_view);
        const Device *to = m_network.device(m_challenge->to); // its address may be another one now
        showSimulation(std::nullopt, m_challenge->from, m_challenge->byName ? to->name : ipText(*to->ports.first().ip));
        emit challengeSolved(best);
        emit challengeChanged();
    });
}

void TopologyPage::showSimulation(const std::optional<Network> &changed, int from, const QString &target)
{
    if (changed)
        setNetwork(*changed);
    if (!from)
        return;
    m_from->setCurrentIndex(m_from->findData(from));
    chooseTarget(target);
    sendPing();
}

void TopologyPage::sendPing()
{
    if (m_view->tool() == TopologyView::Tool::Connect)
        useTool(TopologyView::Tool::Select);
    const int device = m_to->currentData().toInt();
    const QString target = m_target.isEmpty() ? addressOf(device) : m_target;
    if (target.isEmpty()) {
        if (const Device *d = m_network.device(device)) {
            m_view->selectDevice(device);
            setMessage(QStringLiteral("%1 has no address yet, so it cannot be pinged. Give it one in the inspector.").arg(d->name), true);
        }
        return;
    }
    m_result = m_simulator.ping(m_network, m_from->currentData().toInt(), target);
    m_panel->setResult(m_network, m_result, m_from->currentText(), target);
    setMessage(QStringLiteral("Simulated: %1").arg(m_result.summary), !m_result.ok);
    m_view->play(m_result.steps);
    updateTools();
    arrange(); // the steps need room
    if (const Device *d = m_network.device(m_view->selectedDevice()); d && d->type == DeviceType::Switch)
        rebuildInspector(); // its MAC table may have grown
}

// ---- Inspector ------------------------------------------------------------------------------

void TopologyPage::rebuildInspector()
{
    m_inspector->show(m_view->selectedDevices(), m_view->selectedLink());
    updateTools();
}

// ---- Files ----------------------------------------------------------------------------------

QString TopologyPage::saveTo(const QString &file) const
{
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile out(file); // replaces the file only when everything was written
    const QByteArray bytes = QJsonDocument(m_network.toJson()).toJson();
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit())
        return QStringLiteral("The file could not be saved: %1").arg(out.errorString());
    return {};
}

QString TopologyPage::loadFrom(const QString &file)
{
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly))
        return QStringLiteral("The file could not be opened: %1").arg(in.errorString());
    if (in.size() > 5 * 1024 * 1024)
        return QStringLiteral("The file is too large to be a NetAssay topology.");
    QString error;
    const auto net = Network::fromJson(QJsonDocument::fromJson(in.readAll()).object(), &error);
    if (!net)
        return error;
    setNetwork(*net);
    return {};
}

QString TopologyPage::setStorage(const QString &file)
{
    QString problem;
    if (QFileInfo::exists(file)) {
        problem = loadFrom(file);
        m_undo.clear();
        updateTools();
        if (!problem.isEmpty()) {
            // Never overwrite a file we could not read.
            setMessage(QStringLiteral("Your last workspace could not be loaded and is left untouched. %1").arg(problem), true);
            return problem;
        }
    }
    m_storage = file;
    return {};
}

void TopologyPage::openFile()
{
    const QString file = QFileDialog::getOpenFileName(window(), QStringLiteral("Open a topology"), {}, kFileFilter);
    if (file.isEmpty())
        return;
    if (const QString problem = loadFrom(file); !problem.isEmpty())
        setMessage(problem, true);
}

void TopologyPage::saveFile()
{
    const QString file = QFileDialog::getSaveFileName(window(), QStringLiteral("Save a copy of the topology"),
                                                      QStringLiteral("network.assay.json"), kFileFilter);
    if (file.isEmpty())
        return;
    const QString problem = saveTo(file);
    if (problem.isEmpty())
        Motion::confirm(m_tools->menuButton());
    setMessage(problem.isEmpty() ? QStringLiteral("Saved to %1").arg(QDir::toNativeSeparators(file)) : problem, !problem.isEmpty());
}
