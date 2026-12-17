#include "topology/TopologyToolBar.h"

#include "ui/Theme.h"

#include <QApplication>
#include <QComboBox>
#include <QDrag>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QTimer>

#include <cmath>

namespace Topo {

namespace {

constexpr int kHeight = 44;
constexpr int kLeastWidth = 520;
constexpr int kMostLevel = 5;

// An icon with or without its word. The word stays known to screen readers.
QPushButton *tool(const QString &name, const QString &icon, const QString &word, const QString &tip, QWidget *parent)
{
    auto *b = new QPushButton(parent);
    b->setObjectName(name);
    b->setProperty("topo", QStringLiteral("tool"));
    b->setProperty("word", word);
    b->setProperty("wordless", true);
    b->setIcon(Theme::editorIcon(icon, &Theme::Palette::ink2));
    b->setIconSize({18, 18});
    b->setAccessibleName(word);
    b->setToolTip(tip);
    QObject::connect(b, &QPushButton::toggled, b, [b, icon](bool on) {
        b->setIcon(Theme::editorIcon(icon, on ? &Theme::Palette::accent : &Theme::Palette::ink2));
    });
    return b;
}

void repolish(QWidget *w)
{
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->updateGeometry();
}

void showWord(QPushButton *b, bool on)
{
    const QString text = on ? b->property("word").toString() : QString();
    if (b->text() == text && b->property("wordless").toBool() != on)
        return;
    b->setText(text);
    b->setProperty("wordless", !on);
    repolish(b);
}

QFrame *separator(QWidget *parent)
{
    auto *line = new QFrame(parent);
    line->setObjectName(QStringLiteral("topoSeparator"));
    line->setFixedSize(1, 20);
    return line;
}

QString shortName(DeviceType type) { return typeName(type); }

} // namespace

// ---- Device strip ----------------------------------------------------------------------

DeviceButton::DeviceButton(DeviceType type, QWidget *parent)
    : QPushButton(shortName(type), parent)
    , m_type(type)
{
    setObjectName(QStringLiteral("add%1").arg(typeName(type)));
    setAccessibleName(QStringLiteral("Add %1").arg(typeName(type)));
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    setFixedWidth(60);
    setMinimumHeight(34);
    setMaximumHeight(56);
    setAttribute(Qt::WA_Hover);
    const QString name = type == DeviceType::Pc ? typeName(type) : typeName(type).toLower();
    setToolTip(QStringLiteral("Click to add a %1, or drag it onto the workspace").arg(name));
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

void DeviceButton::paintEvent(QPaintEvent *)
{
    const Theme::Palette &c = Theme::colors(this);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (isDown() || underMouse() || hasFocus()) {
        p.setPen(hasFocus() ? QPen(c.accentPressed, 1) : QPen(Qt::NoPen));
        p.setBrush(isDown() ? c.railHover : underMouse() ? c.hover : c.surface);
        p.drawRoundedRect(box, 4, 4);
    }
    // The name only where there is room for both.
    const bool named = height() >= 48;
    const QSizeF symbol(36, 27);
    const double top = named ? (height() - symbol.height() - 16) / 2.0 : (height() - symbol.height()) / 2.0;
    paintDeviceSymbol(&p, m_type, QRectF(QPointF((width() - symbol.width()) / 2.0, top), symbol));
    if (!named)
        return;
    p.setFont(Theme::uiFont(11));
    p.setPen(underMouse() ? c.ink : c.ink2);
    p.drawText(QRectF(0, top + symbol.height() + 1, width(), 15), Qt::AlignCenter, text());
}

DevicePalette::DevicePalette(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("topoPalette"));
    setAttribute(Qt::WA_StyledBackground);
    setAccessibleName(QStringLiteral("Devices to add"));
    setFixedWidth(72);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(2);
    for (const DeviceType type : {DeviceType::Pc, DeviceType::Laptop, DeviceType::Server, DeviceType::Switch, DeviceType::Router}) {
        auto *b = new DeviceButton(type, this);
        connect(b, &QPushButton::clicked, this, [this, type] { emit deviceRequested(type); });
        layout->addWidget(b, 56);
    }
    layout->addStretch(1);
}

// ---- Toolbar -------------------------------------------------------------------------------

TopologyToolBar::TopologyToolBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("topoToolBar"));
    setAttribute(Qt::WA_StyledBackground);
    setFixedHeight(kHeight);

    m_select = tool(QStringLiteral("topoSelect"), QStringLiteral("topo-select"), QStringLiteral("Select"),
                    QStringLiteral("Select and drag devices. Drag over empty canvas to select several (V)"), this);
    m_connect = tool(QStringLiteral("topoConnect"), QStringLiteral("topo-connect"), QStringLiteral("Connect"),
                     QStringLiteral("Click two devices one after the other, or drag from one to the other. Esc ends it (C)"), this);
    m_move = tool(QStringLiteral("topoMove"), QStringLiteral("topo-move"), QStringLiteral("Move"),
                  QStringLiteral("Drag devices, or drag empty canvas to move the view (M)"), this);
    for (QPushButton *b : {m_select, m_connect, m_move})
        b->setCheckable(true);
    m_delete = tool(QStringLiteral("topoDelete"), QStringLiteral("topo-delete"), QStringLiteral("Delete"),
                    QStringLiteral("Delete the selected devices or the selected cable (Del)"), this);
    m_undo = tool(QStringLiteral("topoUndo"), QStringLiteral("topo-undo"), QStringLiteral("Undo"), QStringLiteral("Undo the last change (Ctrl+Z)"), this);
    m_redo = tool(QStringLiteral("topoRedo"), QStringLiteral("topo-redo"), QStringLiteral("Redo"), QStringLiteral("Redo what was undone (Ctrl+Y)"), this);
    m_zoomOut = tool(QStringLiteral("topoZoomOut"), QStringLiteral("topo-zoom-out"), QStringLiteral("Zoom out"), QStringLiteral("Zoom out (Ctrl+−)"), this);
    m_zoomLabel = new QPushButton(QStringLiteral("100 %"), this);
    m_zoomLabel->setObjectName(QStringLiteral("topoZoomLabel"));
    m_zoomLabel->setProperty("topo", QStringLiteral("tool"));
    m_zoomLabel->setToolTip(QStringLiteral("The zoom. Click for 100 %"));
    m_zoomIn = tool(QStringLiteral("topoZoomIn"), QStringLiteral("topo-zoom-in"), QStringLiteral("Zoom in"), QStringLiteral("Zoom in (Ctrl++)"), this);
    m_fit = tool(QStringLiteral("topoFit"), QStringLiteral("topo-fit"), QStringLiteral("Fit view"), QStringLiteral("Show the whole network (F)"), this);

    m_fromLabel = new QLabel(QStringLiteral("From"), this);
    m_toLabel = new QLabel(QStringLiteral("to"), this);
    for (QLabel *l : {m_fromLabel, m_toLabel})
        l->setObjectName(QStringLiteral("topoToolLabel"));
    m_from = new QComboBox(this);
    m_from->setAccessibleName(QStringLiteral("Ping from device"));
    m_from->setToolTip(QStringLiteral("The device that sends the simulated ping"));
    m_to = new QComboBox(this);
    m_to->setEditable(true);
    m_to->setInsertPolicy(QComboBox::NoInsert);
    m_to->setAccessibleName(QStringLiteral("Ping to address or name"));
    m_to->setToolTip(QStringLiteral("Choose a device, or type an address. A typed name is looked up with the sender's DNS server"));
    for (QComboBox *box : {m_from, m_to}) {
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(1);
        box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    m_run = new QPushButton(this);
    m_run->setObjectName(QStringLiteral("sendPing"));
    m_run->setIconSize({16, 16});
    m_replay = tool(QStringLiteral("topoReplay"), QStringLiteral("topo-replay"), QStringLiteral("Replay"), QStringLiteral("Show the last packet again"), this);
    m_menuButton = tool(QStringLiteral("topoMenu"), QStringLiteral("topo-menu"), QStringLiteral("Menu"), QStringLiteral("Files, examples and challenges"), this);
    m_menu = new QMenu(m_menuButton);
    m_menuButton->setMenu(m_menu);

    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(8, 0, 8, 0);
    row->setSpacing(2);
    const auto group = [&](std::initializer_list<QWidget *> widgets, bool line = true) {
        for (QWidget *w : widgets)
            row->addWidget(w, 0, Qt::AlignVCenter);
        if (line) {
            row->addSpacing(3);
            row->addWidget(separator(this), 0, Qt::AlignVCenter);
            row->addSpacing(3);
        }
    };
    group({m_select, m_connect, m_move});
    group({m_delete});
    group({m_undo, m_redo});
    group({m_zoomOut, m_zoomLabel, m_zoomIn, m_fit}, false);
    row->addStretch(1);
    row->addSpacing(6);
    row->addWidget(m_fromLabel);
    row->addSpacing(2);
    row->addWidget(m_from, 2);
    row->addSpacing(2);
    row->addWidget(m_toLabel);
    row->addSpacing(2);
    row->addWidget(m_to, 3);
    row->addSpacing(4);
    row->addWidget(m_run);
    row->addWidget(m_replay);
    row->addSpacing(3);
    row->addWidget(separator(this), 0, Qt::AlignVCenter);
    row->addSpacing(3);
    row->addWidget(m_menuButton);

    connect(m_select, &QPushButton::clicked, this, [this] { choose(TopologyView::Tool::Select); });
    // Clicked a second time they give the pointer back.
    connect(m_connect, &QPushButton::clicked, this, [this](bool on) { choose(on ? TopologyView::Tool::Connect : TopologyView::Tool::Select); });
    connect(m_move, &QPushButton::clicked, this, [this](bool on) { choose(on ? TopologyView::Tool::Move : TopologyView::Tool::Select); });
    connect(m_delete, &QPushButton::clicked, this, &TopologyToolBar::deleteRequested);
    connect(m_undo, &QPushButton::clicked, this, &TopologyToolBar::undoRequested);
    connect(m_redo, &QPushButton::clicked, this, &TopologyToolBar::redoRequested);
    connect(m_fit, &QPushButton::clicked, this, &TopologyToolBar::fitRequested);
    connect(m_zoomOut, &QPushButton::clicked, this, [this] { step(-1); });
    connect(m_zoomIn, &QPushButton::clicked, this, [this] { step(1); });
    connect(m_zoomLabel, &QPushButton::clicked, this, [this] { emit zoomRequested(1.0); });
    connect(m_replay, &QPushButton::clicked, this, &TopologyToolBar::replayRequested);
    connect(m_run, &QPushButton::clicked, this, [this] {
        if (m_playing)
            emit stopRequested();
        else
            emit runRequested();
    });
    // A long entry shows its beginning, the name of the device.
    connect(m_to->lineEdit(), &QLineEdit::textChanged, this, [this] {
        if (!m_to->lineEdit()->hasFocus())
            QMetaObject::invokeMethod(m_to->lineEdit(), [edit = m_to->lineEdit()] { edit->home(false); }, Qt::QueuedConnection);
    });
    // An editable list reports one Enter twice; both arrive before the timer does.
    auto *enter = new QTimer(this);
    enter->setSingleShot(true);
    enter->setInterval(0);
    connect(m_to->lineEdit(), &QLineEdit::returnPressed, enter, qOverload<>(&QTimer::start));
    connect(enter, &QTimer::timeout, this, [this] {
        if (m_canRun)
            emit runRequested();
    });

    setTool(TopologyView::Tool::Select);
    setZoom(1);
    applyLevel(0);
    setCan(false, false, false, false, false);
}

void TopologyToolBar::choose(TopologyView::Tool tool)
{
    setTool(tool);
    emit toolChosen(tool);
}

void TopologyToolBar::setTool(TopologyView::Tool tool)
{
    m_select->setChecked(tool == TopologyView::Tool::Select);
    m_connect->setChecked(tool == TopologyView::Tool::Connect);
    m_move->setChecked(tool == TopologyView::Tool::Move);
}

void TopologyToolBar::setZoom(qreal zoom)
{
    m_zoom = zoom;
    const QString text = QStringLiteral("%1 %").arg(qRound(zoom * 100));
    m_zoomLabel->setText(text);
    m_zoomLabel->setAccessibleName(QStringLiteral("Zoom %1").arg(text));
    m_zoomOut->setEnabled(zoom > TopologyView::kMinZoom + 0.005);
    m_zoomIn->setEnabled(zoom < TopologyView::kMaxZoom - 0.005);
}

// To the next round value: tens below 100 %, quarters above.
void TopologyToolBar::step(int direction)
{
    const bool tens = m_zoom < 1 - 0.005 || (direction < 0 && m_zoom < 1 + 0.005);
    const double size = tens ? 0.1 : 0.25;
    const double at = m_zoom / size;
    const double next = direction > 0 ? std::floor(at + 0.05) + 1 : std::ceil(at - 0.05) - 1;
    emit zoomRequested(qBound(TopologyView::kMinZoom, next * size, TopologyView::kMaxZoom));
}

void TopologyToolBar::setCan(bool undo, bool redo, bool remove, bool run, bool replay)
{
    m_undo->setEnabled(undo);
    m_redo->setEnabled(redo);
    m_delete->setEnabled(remove);
    m_canRun = run;
    m_run->setEnabled(run || m_playing);
    m_replay->setEnabled(replay);
}

void TopologyToolBar::setPlaying(bool playing)
{
    m_playing = playing;
    m_run->setEnabled(m_canRun || m_playing);
    applyLevel(qMax(0, m_level));
}

QSize TopologyToolBar::minimumSizeHint() const { return {kLeastWidth, kHeight}; }

// 0 every word. 1 no words beside Delete, Menu and the two lists. 2 tools without
// words. 3 "Run" alone. 4 without the zoom number. 5 without the zoom buttons
// (the mouse wheel and the keyboard still zoom).
void TopologyToolBar::applyLevel(int level)
{
    m_level = level;
    showWord(m_delete, level < 1);
    showWord(m_menuButton, level < 1);
    m_fromLabel->setVisible(level < 2);
    m_toLabel->setVisible(level < 2);
    for (QPushButton *b : {m_select, m_connect, m_move})
        showWord(b, level < 2);
    m_zoomLabel->setVisible(level < 4);
    m_zoomLabel->setFixedWidth(m_zoomLabel->fontMetrics().horizontalAdvance(QStringLiteral("250 %")) + 18);
    m_zoomOut->setVisible(level < 5);
    m_zoomIn->setVisible(level < 5);

    const QString run = level < 3 ? QStringLiteral("Run simulation") : QStringLiteral("Run");
    m_run->setProperty("running", m_playing);
    m_run->setIcon(Theme::editorIcon(m_playing ? QStringLiteral("topo-stop") : QStringLiteral("topo-run"), m_playing ? &Theme::Palette::ink : &Theme::Palette::onFill));
    m_run->setToolTip(m_playing ? QStringLiteral("Stop showing the packet (F5)") : QStringLiteral("Send a simulated ping and show every step (F5)"));
    // The button keeps its width when Run becomes Stop.
    m_run->setMinimumWidth(0);
    m_run->setMaximumWidth(QWIDGETSIZE_MAX);
    m_run->setText(run);
    repolish(m_run);
    int widest = m_run->sizeHint().width();
    m_run->setText(QStringLiteral("Stop"));
    widest = qMax(widest, m_run->sizeHint().width());
    if (!m_playing)
        m_run->setText(run);
    m_run->setFixedWidth(widest);

    static constexpr int kFrom[] = {96, 84, 96, 88, 76, 66};
    static constexpr int kTo[] = {170, 170, 140, 120, 100, 78};
    m_from->setMinimumWidth(kFrom[level]);
    m_to->setMinimumWidth(kTo[level]);
    m_from->setMaximumWidth(150);
    m_to->setMaximumWidth(230);
}

void TopologyToolBar::arrange()
{
    for (int level = 0; level <= kMostLevel; ++level) {
        if (level != m_level)
            applyLevel(level);
        layout()->invalidate();
        if (layout()->minimumSize().width() <= width())
            break;
    }
    layout()->activate();
    if (!m_to->lineEdit()->hasFocus())
        m_to->lineEdit()->home(false);
}

void TopologyToolBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    arrange();
}

bool TopologyToolBar::event(QEvent *event)
{
    const bool done = QWidget::event(event);
    // The widths of the words are known only with the final style.
    if (event->type() == QEvent::Show || event->type() == QEvent::StyleChange) {
        m_level = -1;
        arrange();
    }
    return done;
}

} // namespace Topo
