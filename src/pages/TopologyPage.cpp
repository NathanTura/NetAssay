#include "pages/TopologyPage.h"

#include "app/PageRegistry.h"
#include "core/AppSettings.h"
#include "topology/TopologyView.h"
#include "ui/Motion.h"
#include "widgets/Celebration.h"
#include "widgets/ToggleSwitch.h"
#include "ui/Theme.h"
#include "widgets/PageHeader.h"

#include <algorithm>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDrag>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStyle>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

using namespace Topo;

namespace {

constexpr int kUndoLimit = 100;
constexpr int kDeviceRole = Qt::UserRole + 1;
const QString kFileFilter = QStringLiteral("NetAssay topology (*.assay.json);;All files (*)");

QPushButton *compact(const QString &text, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setProperty("variant", QStringLiteral("secondary"));
    b->setProperty("density", QStringLiteral("compact"));
    return b;
}

QLabel *note(const QString &text, QWidget *parent, const char *name = "methodText")
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QLatin1String(name));
    l->setWordWrap(true);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}

// Moves through Tab in Plain text boxes, and reports when editing ends.
class RoutesEdit : public QPlainTextEdit
{
public:
    using QPlainTextEdit::QPlainTextEdit;
    std::function<void()> finished;

protected:
    void focusOutEvent(QFocusEvent *event) override
    {
        QPlainTextEdit::focusOutEvent(event);
        if (finished)
            finished();
    }
};

} // namespace

// ---- Palette button ------------------------------------------------------------------

DeviceButton::DeviceButton(DeviceType type, QWidget *parent)
    : QPushButton(typeName(type), parent)
    , m_type(type)
{
    setProperty("variant", QStringLiteral("secondary"));
    setProperty("density", QStringLiteral("compact"));
    setToolTip(QStringLiteral("Click to add a %1, or drag it onto the workspace").arg(typeName(type).toLower().replace(QLatin1String("pc"), QLatin1String("PC"))));
}

void DeviceButton::mousePressEvent(QMouseEvent *event)
{
    m_pressed = event->position().toPoint();
    QPushButton::mousePressEvent(event);
}

void DeviceButton::mouseMoveEvent(QMouseEvent *event)
{
    if (!(event->buttons() & Qt::LeftButton)
        || (event->position().toPoint() - m_pressed).manhattanLength() < QApplication::startDragDistance())
        return;
    setDown(false);
    auto *mime = new QMimeData;
    mime->setData(QLatin1String(kDeviceMime), QByteArray::number(int(m_type)));
    QPixmap picture(QSize(72, 54) * devicePixelRatio());
    picture.setDevicePixelRatio(devicePixelRatio());
    picture.fill(Qt::transparent);
    {
        QPainter p(&picture);
        p.setRenderHint(QPainter::Antialiasing);
        paintDeviceSymbol(&p, m_type, QRectF(1, 1, 70, 52));
    }
    auto *drag = new QDrag(this);
    drag->setMimeData(mime);
    drag->setPixmap(picture);
    drag->setHotSpot({36, 27});
    drag->exec(Qt::CopyAction);
}

// ---- Page ------------------------------------------------------------------------------

TopologyPage::TopologyPage(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);
    const PageInfo &info = PageRegistry::pages().at(PageRegistry::indexOf(QStringLiteral("topology")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *header = new PageHeader(info.title, info.description, this);
    header->setSimulated(true);
    layout->addWidget(header);

    auto *body = new QVBoxLayout;
    body->setContentsMargins(32, 10, 32, 12);
    body->setSpacing(8);
    layout->addLayout(body, 1);

    // Tools.
    auto *tools = new QHBoxLayout;
    tools->setSpacing(6);
    for (const DeviceType type : {DeviceType::Pc, DeviceType::Laptop, DeviceType::Server, DeviceType::Switch, DeviceType::Router}) {
        auto *b = new DeviceButton(type, this);
        b->setObjectName(QStringLiteral("add%1").arg(typeName(type)));
        connect(b, &QPushButton::clicked, this, [this, type] { addDevice(type, m_view->freeSpot()); });
        tools->addWidget(b);
    }
    tools->addSpacing(8);
    m_connect = compact(QStringLiteral("Connect"), this);
    m_connect->setCheckable(true);
    m_connect->setToolTip(QStringLiteral("Click two devices one after the other, or drag from one to the other. Esc ends it"));
    tools->addWidget(m_connect);
    tools->addStretch(1);
    m_undoButton = compact(QStringLiteral("Undo"), this);
    m_undoButton->setToolTip(QStringLiteral("Undo the last change (Ctrl+Z)"));
    tools->addWidget(m_undoButton);
    m_menuButton = compact(QStringLiteral("Menu"), this);
    auto *menu = new QMenu(m_menuButton);
    m_redoAction = menu->addAction(QStringLiteral("Redo\tCtrl+Y"), this, &TopologyPage::redo);
    menu->addAction(QStringLiteral("Show everything"), this, [this] { m_view->fitAll(); });
    menu->addSeparator();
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
    m_menuButton->setProperty("hasMenu", true);
    m_menuButton->setMenu(menu);
    tools->addWidget(m_menuButton);
    body->addLayout(tools);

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

    // Workspace and inspector.
    auto *vertical = new QSplitter(Qt::Vertical, this);
    vertical->setObjectName(QStringLiteral("contentSplitter"));
    vertical->setChildrenCollapsible(false);
    auto *top = new QSplitter(Qt::Horizontal, vertical);
    top->setObjectName(QStringLiteral("contentSplitter"));
    top->setChildrenCollapsible(false);
    m_view = new TopologyView(top);
    m_view->setMinimumSize(240, 130);
    m_view->setNetwork(&m_network);
    m_inspectorScroll = new QScrollArea(top);
    m_inspectorScroll->setWidgetResizable(true);
    m_inspectorScroll->setFrameShape(QFrame::NoFrame);
    m_inspectorScroll->setMinimumWidth(205);
    m_inspectorScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    top->setStretchFactor(0, 1);
    top->setStretchFactor(1, 0);
    top->setSizes({900, 290});
    m_top = top;

    // Ping.
    auto *lower = new QWidget(vertical);
    auto *lowerLayout = new QVBoxLayout(lower);
    lowerLayout->setContentsMargins(0, 8, 0, 0);
    lowerLayout->setSpacing(6);
    auto *pingRow = new QHBoxLayout;
    pingRow->setSpacing(6);
    auto *fromLabel = new QLabel(QStringLiteral("Ping from"), lower);
    fromLabel->setObjectName(QStringLiteral("legendText"));
    m_from = new QComboBox(lower);
    m_from->setMinimumWidth(90);
    m_from->setAccessibleName(QStringLiteral("Ping from device"));
    auto *toLabel = new QLabel(QStringLiteral("to"), lower);
    toLabel->setObjectName(QStringLiteral("legendText"));
    m_to = new QComboBox(lower);
    m_to->setEditable(true);
    m_to->setInsertPolicy(QComboBox::NoInsert);
    m_to->setMinimumWidth(130);
    m_to->setAccessibleName(QStringLiteral("Ping to address or name"));
    m_to->setToolTip(QStringLiteral("Choose a device, or type an address. A typed name is looked up with the sender's DNS server"));
    auto *send = new QPushButton(QStringLiteral("Send simulated ping"), lower);
    send->setProperty("density", QStringLiteral("compact"));
    send->setObjectName(QStringLiteral("sendPing"));
    m_replay = compact(QStringLiteral("Replay"), lower);
    m_replay->setEnabled(false);
    pingRow->addWidget(fromLabel);
    pingRow->addWidget(m_from, 1);
    pingRow->addWidget(toLabel);
    pingRow->addWidget(m_to, 2);
    pingRow->addWidget(send);
    pingRow->addWidget(m_replay);
    lowerLayout->addLayout(pingRow);
    m_message = new QLabel(lower);
    m_message->setObjectName(QStringLiteral("simResult"));
    m_message->setWordWrap(true);
    m_message->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lowerLayout->addWidget(m_message);

    m_tabs = new QTabWidget(lower);
    m_tabs->setObjectName(QStringLiteral("simTabs"));
    m_tabs->setDocumentMode(true);
    m_steps = new QListWidget(m_tabs);
    m_problems = new QListWidget(m_tabs);
    for (QListWidget *list : {m_steps, m_problems}) {
        list->setObjectName(QStringLiteral("simList"));
        list->setWordWrap(true);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    }
    m_steps->setAccessibleName(QStringLiteral("Steps of the simulated packet"));
    m_problems->setAccessibleName(QStringLiteral("Problems found in the simulated network"));
    m_tabs->addTab(m_steps, QStringLiteral("Packet steps"));
    m_tabs->addTab(m_problems, QStringLiteral("Problems"));
    lowerLayout->addWidget(m_tabs, 1);
    lower->setMinimumHeight(150);
    vertical->setStretchFactor(0, 3);
    vertical->setStretchFactor(1, 2);
    vertical->setSizes({430, 260});
    body->addWidget(vertical, 1);

    // Behaviour.
    connect(m_connect, &QPushButton::toggled, this, [this](bool on) {
        m_view->setConnectMode(on);
        if (on) {
            m_view->setFocus();
            setMessage(QStringLiteral("Connecting: click two devices, or drag from one to the other."), false);
        } else {
            setMessage({}, false);
        }
    });
    connect(m_view, &TopologyView::connectModeEnded, this, [this] { m_connect->setChecked(false); });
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
    connect(m_undoButton, &QPushButton::clicked, this, &TopologyPage::undo);
    for (const auto &[keys, slot] : {std::pair{QKeySequence(QKeySequence::Undo), &TopologyPage::undo},
                                     std::pair{QKeySequence(Qt::CTRL | Qt::Key_Y), &TopologyPage::redo}}) {
        auto *shortcut = new QShortcut(keys, this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, this, slot);
    }
    connect(send, &QPushButton::clicked, this, &TopologyPage::sendPing);
    connect(m_to->lineEdit(), &QLineEdit::returnPressed, this, &TopologyPage::sendPing);
    connect(m_replay, &QPushButton::clicked, this, [this] {
        if (m_view->isPlaying())
            m_view->stopPlaying();
        else
            m_view->play(m_result.steps);
        m_replay->setText(m_view->isPlaying() ? QStringLiteral("Stop") : QStringLiteral("Replay"));
    });
    connect(m_view, &TopologyView::playingFinished, this, [this] { m_replay->setText(QStringLiteral("Replay")); });
    connect(m_view, &TopologyView::stepShown, this, [this](int index) {
        const QSignalBlocker block(m_steps);
        m_steps->setCurrentRow(index);
    });
    connect(m_steps, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0 || row >= m_result.steps.size())
            return;
        m_view->stopPlaying();
        m_view->showStep(m_result.steps.at(row), false); // chosen by hand: show just this step
    });
    connect(m_problems, &QListWidget::itemClicked, this, [this](const QListWidgetItem *item) {
        if (const int id = item->data(kDeviceRole).toInt())
            m_view->selectDevice(id);
    });

    changed(true);
    rebuildInspector();
}

TopologyPage::~TopologyPage()
{
    // Child widgets are destroyed after this destructor and can still report
    // "selection changed" or "focus lost" then; nobody is left to listen.
    if (auto *routes = m_inspector->findChild<QPlainTextEdit *>())
        static_cast<RoutesEdit *>(routes)->finished = nullptr;
    for (QObject *child : findChildren<QObject *>())
        child->blockSignals(true);
}

void TopologyPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const bool wide = width() > 800;
    if (wide == m_wide)
        return; // a width chosen by hand stays
    m_wide = wide;
    const int inspector = wide ? 280 : 205;
    m_top->setSizes({qMax(1, width() - 64 - inspector), inspector});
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
    if (m_connect->isChecked())
        m_view->setConnectMode(true);
    updateTargets();
    updateProblems();
    m_undoButton->setEnabled(!m_undo.isEmpty());
    m_redoAction->setEnabled(!m_redo.isEmpty());

    // An old result says nothing about the changed network.
    if (rebuildView && !m_result.summary.isEmpty()) {
        m_result = {};
        m_steps->clear();
        m_replay->setEnabled(false);
        setMessage(QStringLiteral("The network has changed. Send the ping again."), false);
    }
    if (!m_storage.isEmpty() && !m_challenge) // a challenge never replaces the own drawing
        saveTo(m_storage);
    checkChallenge();
}

void TopologyPage::setMessage(const QString &text, bool isProblem)
{
    m_message->setText(text);
    m_message->setProperty("problem", isProblem);
    m_message->style()->unpolish(m_message);
    m_message->style()->polish(m_message);
    m_message->setVisible(!text.isEmpty());
}

QString TopologyPage::resultText() const { return m_message->text(); }
bool TopologyPage::resultIsFailure() const { return m_message->property("problem").toBool(); }

void TopologyPage::setNetwork(const Network &network, bool undoable)
{
    if (undoable && m_challenge)
        endChallenge(); // something else was opened
    if (undoable)
        remember();
    m_network = network;
    m_connect->setChecked(false);
    changed(true);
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
        setMessage(problem, true);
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
    if (auto *name = m_inspector->findChild<QLineEdit *>(QStringLiteral("deviceName"))) {
        name->setFocus(Qt::OtherFocusReason);
        name->selectAll();
    }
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
        if (d->type != DeviceType::Switch)
            menu->addAction(QStringLiteral("Ping from here"), this, [this, device] { m_from->setCurrentIndex(m_from->findData(device)); });
        menu->addSeparator();
        const bool wired = std::any_of(m_network.links().cbegin(), m_network.links().cend(), [device](const Link &l) { return l.touches(device); });
        menu->addAction(QStringLiteral("Remove its cables"), this, [this, device] { removeCables(device); })->setEnabled(wired);
        menu->addAction(QStringLiteral("Delete\tDel"), this, &TopologyPage::deleteSelected);
    } else if (const Link *l = m_network.link(link)) {
        menu->addAction(l->up ? QStringLiteral("Switch the cable off") : QStringLiteral("Switch the cable on"), this, [this, link, on = !l->up] {
            if (!m_network.link(link))
                return;
            remember();
            m_network.setLinkUp(link, on);
            changed(true);
            rebuildInspector();
        });
        menu->addSeparator();
        menu->addAction(QStringLiteral("Delete the cable\tDel"), this, &TopologyPage::deleteSelected);
    } else {
        for (const DeviceType type : {DeviceType::Pc, DeviceType::Laptop, DeviceType::Server, DeviceType::Switch, DeviceType::Router})
            menu->addAction(QStringLiteral("Add %1 here").arg(typeName(type).toLower().replace(QLatin1String("pc"), QLatin1String("PC"))), this,
                            [this, type, scenePos] { addDevice(type, scenePos); });
        menu->addSeparator();
        menu->addAction(QStringLiteral("Undo\tCtrl+Z"), this, &TopologyPage::undo)->setEnabled(!m_undo.isEmpty());
        menu->addAction(QStringLiteral("Show everything"), this, [this] { m_view->fitAll(); });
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
    const QString file = QFileDialog::getSaveFileName(this, QStringLiteral("Save as picture"), QStringLiteral("network.png"),
                                                      QStringLiteral("PNG picture (*.png)"));
    if (file.isEmpty())
        return;
    const bool ok = image.save(file);
    if (ok)
        Motion::confirm(m_menuButton);
    setMessage(ok ? QStringLiteral("Saved to %1").arg(QDir::toNativeSeparators(file)) : QStringLiteral("The picture could not be saved."), !ok);
}

void TopologyPage::updateTargets()
{
    const int from = m_from->currentData().toInt();
    const QString to = m_to->currentText();
    const QString toData = m_to->currentData().toString();
    const QSignalBlocker b1(m_from), b2(m_to);
    m_from->clear();
    m_to->clear();
    for (const Device &d : m_network.devices()) {
        if (d.type == DeviceType::Switch)
            continue;
        m_from->addItem(d.name, d.id);
        for (const Interface &i : d.ports) {
            if (i.usable())
                m_to->addItem(QStringLiteral("%1 (%2)").arg(d.name, ipText(*i.ip)), ipText(*i.ip));
        }
    }
    m_from->setCurrentIndex(qMax(0, m_from->findData(from)));
    const int same = m_to->findData(toData);
    if (same >= 0 && !toData.isEmpty())
        m_to->setCurrentIndex(same);
    else if (!to.isEmpty() && toData.isEmpty())
        m_to->setEditText(to); // typed by hand
    else
        m_to->setCurrentIndex(m_to->count() > 1 ? 1 : 0);
}

void TopologyPage::updateProblems()
{
    m_problems->clear();
    if (m_challenge && !challengeIsOver()) { // that would be too easy
        new QListWidgetItem(QStringLiteral("Hidden during the challenge. Look at the settings and send pings."), m_problems);
        m_tabs->setTabText(1, QStringLiteral("Problems"));
        return;
    }
    const QList<Problem> list = Simulator::check(m_network);
    for (const Problem &p : list) {
        const QString kind = p.severity == Problem::Severity::Error     ? QStringLiteral("Error")
                             : p.severity == Problem::Severity::Warning ? QStringLiteral("Check")
                                                                        : QStringLiteral("Note");
        auto *item = new QListWidgetItem(QStringLiteral("%1   %2").arg(kind, p.text), m_problems);
        item->setData(kDeviceRole, p.device);
        if (p.severity == Problem::Severity::Error)
            item->setForeground(Theme::colors().failed);
    }
    if (list.isEmpty())
        new QListWidgetItem(m_network.devices().isEmpty() ? QStringLiteral("The workspace is empty.")
                                                          : QStringLiteral("No problems found in the settings."), m_problems);
    m_tabs->setTabText(1, list.isEmpty() ? QStringLiteral("Problems") : QStringLiteral("Problems (%1)").arg(list.size()));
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
    const int known = m_to->findData(challenge.target);
    if (known >= 0)
        m_to->setCurrentIndex(known);
    else
        m_to->setEditText(challenge.target);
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
    const int known = m_to->findData(target);
    if (known >= 0)
        m_to->setCurrentIndex(known);
    else
        m_to->setEditText(target); // a name, or an address nobody has now
    sendPing();
}

void TopologyPage::sendPing()
{
    m_connect->setChecked(false);
    const int chosen = m_to->findText(m_to->currentText());
    const QString target = chosen >= 0 ? m_to->itemData(chosen).toString() : m_to->currentText();
    m_result = m_simulator.ping(m_network, m_from->currentData().toInt(), target);
    {
        const QSignalBlocker block(m_steps);
        m_steps->clear();
        for (int i = 0; i < m_result.steps.size(); ++i) {
            const Step &s = m_result.steps.at(i);
            auto *item = new QListWidgetItem(QStringLiteral("%1.  %2").arg(i + 1).arg(s.text), m_steps);
            if (s.kind == Step::Kind::Failure)
                item->setForeground(Theme::colors().failed);
        }
    }
    setMessage(QStringLiteral("Simulated: %1").arg(m_result.summary), !m_result.ok);
    m_tabs->setCurrentIndex(0);
    m_replay->setEnabled(!m_result.steps.isEmpty());
    m_view->play(m_result.steps);
    m_replay->setText(m_view->isPlaying() ? QStringLiteral("Stop") : QStringLiteral("Replay"));
    if (const Device *d = m_network.device(m_view->selectedDevice()); d && d->type == DeviceType::Switch)
        rebuildInspector(); // its MAC table may have grown
}

// ---- Inspector ------------------------------------------------------------------------------

void TopologyPage::rebuildInspector()
{
    auto *panel = new QWidget;
    panel->setObjectName(QStringLiteral("methodPanel"));
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(16, 12, 14, 12);
    layout->setSpacing(5);
    if (const Device *d = m_network.device(m_view->selectedDevice()))
        fillDevice(layout, *d);
    else if (const Link *l = m_network.link(m_view->selectedLink()))
        fillLink(layout, *l);
    else {
        auto *title = new QLabel(QStringLiteral("Nothing selected"), panel);
        title->setObjectName(QStringLiteral("methodTitle"));
        layout->addWidget(title);
        layout->addWidget(note(QStringLiteral("Click a device or a cable to see and change its settings. Right-click it for more.\n\n"
                                              "Pull a cable from the round plus beside a device to another device.\n\n"
                                              "Drag devices to move them, or drag over empty canvas to select several. Ctrl and the mouse wheel zoom.\n\n"
                                              "Keyboard: Space goes to the next device, the arrow keys move it, Delete "
                                              "removes it."), panel));
    }
    layout->addStretch(1);

    // The old panel may be the sender of the signal that brought us here.
    if (QWidget *old = m_inspectorScroll->takeWidget()) {
        for (QObject *child : old->findChildren<QObject *>())
            child->blockSignals(true);
        for (QPlainTextEdit *edit : old->findChildren<QPlainTextEdit *>())
            static_cast<RoutesEdit *>(edit)->finished = nullptr;
        old->hide();
        old->deleteLater();
    }
    m_inspector = panel;
    m_inspectorScroll->setWidget(panel);
}

void TopologyPage::fillDevice(QVBoxLayout *layout, const Device &d)
{
    QWidget *panel = layout->parentWidget();
    const int id = d.id;

    auto *kind = new QLabel(typeName(d.type), panel);
    kind->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(kind);

    auto *problem = new QLabel(panel);
    problem->setObjectName(QStringLiteral("validationText"));
    problem->setWordWrap(true);
    problem->hide();
    const auto tell = [problem](const QString &text) {
        problem->setText(text);
        problem->setVisible(!text.isEmpty());
    };

    // One labelled field. apply() returns a problem, or empty when the value was taken.
    const auto field = [&](const QString &label, const QString &value, const QString &name, const QString &hint,
                           const std::function<QString(const QString &)> &apply) {
        auto *caption = new QLabel(label, panel);
        caption->setObjectName(QStringLiteral("methodKey"));
        auto *edit = new QLineEdit(value, panel);
        edit->setObjectName(name);
        edit->setPlaceholderText(hint);
        edit->setAccessibleName(label);
        edit->setProperty("density", QStringLiteral("compact"));
        caption->setBuddy(edit);
        layout->addWidget(caption);
        layout->addWidget(edit);
        connect(edit, &QLineEdit::editingFinished, this, [this, edit, apply, tell, id, last = value]() mutable {
            const QString text = edit->text().trimmed();
            if (text == last || !m_network.device(id))
                return;
            const QJsonObject before = m_network.toJson();
            const QString wrong = apply(text);
            tell(wrong);
            if (!wrong.isEmpty())
                return;
            last = text;
            if (m_network.toJson() == before)
                return;
            m_undo << before;
            m_redo.clear();
            changed(true);
        });
        return edit;
    };
    const auto address = [](const std::optional<Ip> &ip) { return ip ? ipText(*ip) : QString(); };
    // Reads an address into *target; an empty text clears it.
    const auto readAddress = [](const QString &text, std::optional<Ip> &target) {
        if (text.isEmpty()) {
            target.reset();
            return QString();
        }
        const auto ip = parseIp(text);
        if (!ip)
            return QStringLiteral("“%1” is not an IPv4 address like 192.168.1.10.").arg(text.left(40));
        target = ip;
        return QString();
    };
    const auto portFields = [&](int port, const QString &suffix) {
        field(QStringLiteral("IP address"), address(d.ports.at(port).ip), QStringLiteral("ip%1").arg(suffix),
              QStringLiteral("not set"), [this, id, port, readAddress](const QString &t) {
                  return readAddress(t, m_network.device(id)->ports[port].ip);
              });
        field(QStringLiteral("Subnet mask"), maskText(d.ports.at(port).prefix), QStringLiteral("mask%1").arg(suffix),
              QStringLiteral("255.255.255.0 or /24"), [this, id, port](const QString &t) {
                  const auto prefix = parseMask(t);
                  if (!prefix)
                      return QStringLiteral("“%1” is not a subnet mask. Use 255.255.255.0 or /24.").arg(t.left(40));
                  m_network.device(id)->ports[port].prefix = *prefix;
                  return QString();
              });
    };
    const auto connectedTo = [this, id](int port) {
        const Link *l = m_network.linkAt(id, port);
        if (!l)
            return QStringLiteral("not connected");
        const Device *o = m_network.device(l->other(id));
        return QStringLiteral("%1 %2%3").arg(o->name, o->ports.at(l->portOf(o->id)).name,
                                             l->up ? QString() : QStringLiteral(", switched off"));
    };

    field(QStringLiteral("Name"), d.name, QStringLiteral("deviceName"), {},
          [this, id](const QString &t) { return m_network.rename(id, t); });

    if (d.isHost()) {
        portFields(0, {});
        field(QStringLiteral("Default gateway"), address(d.gateway), QStringLiteral("gateway"), QStringLiteral("not set"),
              [this, id, readAddress](const QString &t) { return readAddress(t, m_network.device(id)->gateway); });
        field(QStringLiteral("DNS server"), address(d.dns), QStringLiteral("dns"), QStringLiteral("not set"),
              [this, id, readAddress](const QString &t) { return readAddress(t, m_network.device(id)->dns); });
        if (d.type == DeviceType::Server) {
            auto *dns = new ToggleSwitch(QStringLiteral("Runs a DNS service"), panel);
            dns->setObjectName(QStringLiteral("dnsService"));
            dns->setToolTip(QStringLiteral("Answers with the address of any device in this workspace, by its name"));
            dns->setChecked(d.dnsServer);
            layout->addWidget(dns);
            connect(dns, &QCheckBox::toggled, this, [this, id](bool on) {
                if (!m_network.device(id))
                    return;
                remember();
                m_network.device(id)->dnsServer = on;
                changed(true);
            });
        }
        layout->addWidget(problem);
        layout->addWidget(note(QStringLiteral("%1: %2\nMAC %3").arg(d.ports.first().name, connectedTo(0), d.ports.first().mac), panel));
    } else if (d.type == DeviceType::Router) {
        layout->addWidget(problem);
        for (int p = 0; p < d.ports.size(); ++p) {
            layout->addSpacing(6);
            auto *title = new QLabel(QStringLiteral("%1: %2").arg(d.ports.at(p).name, connectedTo(p)), panel);
            title->setObjectName(QStringLiteral("sectionTitle"));
            title->setWordWrap(true);
            layout->addWidget(title);
            portFields(p, QString::number(p));
        }
        layout->addSpacing(6);
        auto *title = new QLabel(QStringLiteral("Static routes"), panel);
        title->setObjectName(QStringLiteral("sectionTitle"));
        layout->addWidget(title);
        auto *routes = new RoutesEdit(routesText(d.routes), panel);
        routes->setObjectName(QStringLiteral("routes"));
        routes->setAccessibleName(QStringLiteral("Static routes, one per line"));
        routes->setPlaceholderText(QStringLiteral("10.0.2.0/24 via 10.0.1.2\ndefault via 10.0.1.1"));
        routes->setFont(Theme::monoFont(12));
        routes->setTabChangesFocus(true);
        routes->setFixedHeight(76);
        layout->addWidget(routes);
        auto *routeProblem = new QLabel(panel);
        routeProblem->setObjectName(QStringLiteral("validationText"));
        routeProblem->setWordWrap(true);
        routeProblem->hide();
        layout->addWidget(routeProblem);
        routes->finished = [this, routes, routeProblem, id] {
            if (!m_network.device(id))
                return;
            QString error;
            const auto parsed = parseRoutes(routes->toPlainText(), &error);
            routeProblem->setText(error);
            routeProblem->setVisible(!parsed);
            if (!parsed || routesText(*parsed) == routesText(m_network.device(id)->routes))
                return;
            remember();
            m_network.device(id)->routes = *parsed;
            changed(true);
        };
        layout->addWidget(note(QStringLiteral("The networks of its own ports need no route."), panel));
    } else {
        layout->addWidget(problem);
        layout->addWidget(note(QStringLiteral("A switch passes frames on by MAC address. It needs no IP address."), panel));
        auto *portsTitle = new QLabel(QStringLiteral("Ports"), panel);
        portsTitle->setObjectName(QStringLiteral("sectionTitle"));
        layout->addSpacing(6);
        layout->addWidget(portsTitle);
        QStringList lines;
        for (int p = 0; p < d.ports.size(); ++p)
            lines << QStringLiteral("%1: %2").arg(d.ports.at(p).name, connectedTo(p));
        layout->addWidget(note(lines.join(QLatin1Char('\n')), panel));
        auto *macTitle = new QLabel(QStringLiteral("MAC table"), panel);
        macTitle->setObjectName(QStringLiteral("sectionTitle"));
        layout->addSpacing(6);
        layout->addWidget(macTitle);
        lines.clear();
        const QMap<QString, int> table = m_simulator.macTable(id);
        for (auto it = table.cbegin(); it != table.cend(); ++it)
            lines << QStringLiteral("%1  %2").arg(it.key(), d.ports.at(it.value()).name);
        auto *mac = note(lines.isEmpty() ? QStringLiteral("Empty. It fills when devices send.") : lines.join(QLatin1Char('\n')), panel);
        if (!lines.isEmpty())
            mac->setFont(Theme::monoFont(12));
        mac->setProperty("role", QStringLiteral("macTable"));
        layout->addWidget(mac);
    }

    layout->addSpacing(8);
    auto *remove = compact(QStringLiteral("Delete %1").arg(typeName(d.type)), panel);
    remove->setObjectName(QStringLiteral("deleteItem"));
    connect(remove, &QPushButton::clicked, this, &TopologyPage::deleteSelected);
    layout->addWidget(remove, 0, Qt::AlignLeft);
}

void TopologyPage::fillLink(QVBoxLayout *layout, const Link &l)
{
    QWidget *panel = layout->parentWidget();
    const Device *a = m_network.device(l.a);
    const Device *b = m_network.device(l.b);
    auto *kind = new QLabel(QStringLiteral("Cable"), panel);
    kind->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(kind);
    layout->addWidget(note(QStringLiteral("%1 %2\nto\n%3 %4").arg(a->name, a->ports.at(l.portA).name, b->name,
                                                                  b->ports.at(l.portB).name), panel));
    auto *up = new ToggleSwitch(QStringLiteral("Switched on"), panel);
    up->setObjectName(QStringLiteral("linkUp"));
    up->setChecked(l.up);
    up->setToolTip(QStringLiteral("Switch a cable off to see how the network copes without it"));
    layout->addWidget(up);
    connect(up, &QCheckBox::toggled, this, [this, id = l.id](bool on) {
        remember();
        m_network.setLinkUp(id, on);
        changed(true);
    });
    layout->addSpacing(8);
    auto *remove = compact(QStringLiteral("Delete cable"), panel);
    remove->setObjectName(QStringLiteral("deleteItem"));
    connect(remove, &QPushButton::clicked, this, &TopologyPage::deleteSelected);
    layout->addWidget(remove, 0, Qt::AlignLeft);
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
        m_undoButton->setEnabled(false);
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
    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Open a topology"), {}, kFileFilter);
    if (file.isEmpty())
        return;
    if (const QString problem = loadFrom(file); !problem.isEmpty())
        setMessage(problem, true);
}

void TopologyPage::saveFile()
{
    const QString file = QFileDialog::getSaveFileName(this, QStringLiteral("Save a copy of the topology"),
                                                      QStringLiteral("network.assay.json"), kFileFilter);
    if (file.isEmpty())
        return;
    const QString problem = saveTo(file);
    if (problem.isEmpty())
        Motion::confirm(m_menuButton);
    setMessage(problem.isEmpty() ? QStringLiteral("Saved to %1").arg(QDir::toNativeSeparators(file)) : problem, !problem.isEmpty());
}
