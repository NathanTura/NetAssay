#include "topology/TopologyToolBar.h"

#include "ui/Theme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDrag>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QVBoxLayout>

#include <cmath>

namespace Topo {

namespace {

constexpr int kHeight = 68;
constexpr int kStripWidth = 76; // also the free corner above the strip
constexpr int kLeastWidth = 520;
constexpr int kMostLevel = 4;

// An icon with or without its word. The word stays known to screen readers.
QPushButton *tool(const QString &name, const QString &icon, const QString &word, const QString &tip, QWidget *parent)
{
    auto *b = new QPushButton(parent);
    b->setObjectName(name);
    b->setProperty("topo", QStringLiteral("tool"));
    b->setProperty("word", word);
    b->setProperty("wordless", true);
    b->setIcon(Theme::editorIcon(icon, &Theme::Palette::ink2));
    b->setIconSize({20, 20});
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

// A tool of the strip: the symbol, and its word below while the strip is high enough.
class StripButton : public QPushButton
{
public:
    StripButton(const QString &name, const QString &icon, const QString &word, const QString &tip, QWidget *parent)
        : QPushButton(word, parent)
        , m_icon(icon)
    {
        setObjectName(name);
        setAccessibleName(word);
        setToolTip(tip);
        setFixedSize(kStripWidth - 12, 54);
        setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::editorPalette();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (isChecked() || hasFocus() || (isEnabled() && (isDown() || underMouse()))) {
            p.setPen(hasFocus() ? QPen(c.accentPressed, 1) : QPen(Qt::NoPen));
            p.setBrush(isChecked() ? c.selection : isDown() ? c.railHover : underMouse() ? c.hover : c.surface);
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        }
        const QColor colour = !isEnabled() ? c.rule : isChecked() ? c.accent : underMouse() ? c.ink : c.ink2;
        const bool worded = height() >= 46;
        const int top = worded ? 7 : (height() - kIcon) / 2;
        p.drawPixmap(QPoint((width() - kIcon) / 2, top), Theme::iconPixmap(m_icon, colour, kIcon, devicePixelRatioF()));
        if (!worded)
            return;
        p.setFont(Theme::uiFont(12));
        p.setPen(colour);
        p.drawText(QRectF(0, 32, width(), 16), Qt::AlignCenter, text());
    }

private:
    static constexpr int kIcon = 22;
    QString m_icon;
};

// Left of the canvas. Drops the words when it is low.
class Strip : public QWidget
{
public:
    explicit Strip(QWidget *parent)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("topoStrip"));
        setAttribute(Qt::WA_StyledBackground);
        setAccessibleName(QStringLiteral("Tools"));
        setFixedWidth(kStripWidth);
    }
    QList<StripButton *> tools;

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        for (StripButton *b : std::as_const(tools))
            b->setFixedHeight(height() >= 390 ? 54 : 34);
    }
};

} // namespace

// ---- Devices ---------------------------------------------------------------------------

DeviceButton::DeviceButton(DeviceType type, QWidget *parent)
    : QPushButton(typeName(type), parent)
    , m_type(type)
{
    setObjectName(QStringLiteral("add%1").arg(typeName(type)));
    setAccessibleName(QStringLiteral("Add %1").arg(typeName(type)));
    setFixedSize(64, 58);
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
    // The name only where there is room for it.
    const bool named = width() >= 56;
    const QSizeF symbol = named ? QSizeF(44, 33) : QSizeF(36, 27);
    const double top = named ? 4 : (height() - symbol.height()) / 2.0;
    paintDeviceSymbol(&p, m_type, QRectF(QPointF((width() - symbol.width()) / 2.0, top), symbol));
    if (!named)
        return;
    p.setFont(Theme::uiFont(12));
    p.setPen(underMouse() ? c.ink : c.ink2);
    p.drawText(QRectF(0, top + symbol.height() + 2, width(), 16), Qt::AlignCenter, text());
}

// ---- Toolbar -------------------------------------------------------------------------------

TopologyToolBar::TopologyToolBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("topoToolBar"));
    setAttribute(Qt::WA_StyledBackground);
    setFixedHeight(kHeight);
    auto *strip = new Strip(this);
    m_strip = strip;

    m_select = new StripButton(QStringLiteral("topoSelect"), QStringLiteral("topo-select"), QStringLiteral("Select"),
                    QStringLiteral("Select and drag devices. Drag over empty canvas to select several (V)"), strip);
    m_connect = new StripButton(QStringLiteral("topoConnect"), QStringLiteral("topo-connect"), QStringLiteral("Connect"),
                     QStringLiteral("Click two devices one after the other, or drag from one to the other. Esc ends it (C)"), strip);
    m_move = new StripButton(QStringLiteral("topoMove"), QStringLiteral("topo-move"), QStringLiteral("Move"),
                  QStringLiteral("Drag devices, or drag empty canvas to move the view (M)"), strip);
    for (QPushButton *b : {m_select, m_connect, m_move})
        b->setCheckable(true);
    m_delete = new StripButton(QStringLiteral("topoDelete"), QStringLiteral("topo-delete"), QStringLiteral("Delete"),
                    QStringLiteral("Delete the selected devices or the selected cable (Del)"), strip);
    m_undo = tool(QStringLiteral("topoUndo"), QStringLiteral("topo-undo"), QStringLiteral("Undo"), QStringLiteral("Undo the last change (Ctrl+Z)"), this);
    m_redo = tool(QStringLiteral("topoRedo"), QStringLiteral("topo-redo"), QStringLiteral("Redo"), QStringLiteral("Redo what was undone (Ctrl+Y)"), this);
    m_zoomOut = tool(QStringLiteral("topoZoomOut"), QStringLiteral("topo-zoom-out"), QStringLiteral("Zoom out"), QStringLiteral("Zoom out (Ctrl+−)"), strip);
    m_zoomLabel = new QPushButton(QStringLiteral("100 %"), strip);
    m_zoomLabel->setObjectName(QStringLiteral("topoZoomLabel"));
    m_zoomLabel->setProperty("topo", QStringLiteral("tool"));
    m_zoomLabel->setToolTip(QStringLiteral("The zoom. Click for 100 %"));
    m_zoomIn = tool(QStringLiteral("topoZoomIn"), QStringLiteral("topo-zoom-in"), QStringLiteral("Zoom in"), QStringLiteral("Zoom in (Ctrl++)"), strip);
    m_fit = tool(QStringLiteral("topoFit"), QStringLiteral("topo-fit"), QStringLiteral("Fit view"), QStringLiteral("Show the whole network (F)"), strip);

    m_fromLabel = new QLabel(QStringLiteral("From"), this);
    m_toLabel = new QLabel(QStringLiteral("To"), this);
    for (QLabel *l : {m_fromLabel, m_toLabel})
        l->setObjectName(QStringLiteral("topoToolLabel"));
    m_from = new QComboBox(this);
    m_from->setAccessibleName(QStringLiteral("Ping from device"));
    m_from->setToolTip(QStringLiteral("The device that sends the simulated ping"));
    m_to = new QComboBox(this);
    m_to->setAccessibleName(QStringLiteral("Ping to device"));
    m_to->setToolTip(QStringLiteral("The device that should answer"));
    m_to->view()->setTextElideMode(Qt::ElideRight);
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
    row->setContentsMargins(0, 0, 10, 0);
    row->setSpacing(2);
    // A free corner: the devices begin where the canvas begins.
    auto *corner = new QWidget(this);
    corner->setObjectName(QStringLiteral("topoCorner"));
    corner->setAttribute(Qt::WA_StyledBackground);
    corner->setFixedWidth(kStripWidth);
    row->addWidget(corner);
    row->addSpacing(8);
    const auto group = [&](std::initializer_list<QWidget *> widgets, bool line = true) {
        for (QWidget *w : widgets)
            row->addWidget(w, 0, Qt::AlignVCenter);
        if (line) {
            row->addSpacing(3);
            row->addWidget(separator(this), 0, Qt::AlignVCenter);
            row->addSpacing(3);
        }
    };
    for (const DeviceType type : {DeviceType::Pc, DeviceType::Laptop, DeviceType::Server, DeviceType::Switch, DeviceType::Router}) {
        auto *b = new DeviceButton(type, this);
        connect(b, &QPushButton::clicked, this, [this, type] { emit deviceRequested(type); });
        m_devices << b;
        row->addWidget(b, 0, Qt::AlignVCenter);
    }
    group({});
    group({m_undo, m_redo}, false);
    row->addStretch(0); // only what the lists do not take
    row->addSpacing(6);
    row->addWidget(m_fromLabel);
    row->addSpacing(2);
    row->addWidget(m_from, 1);
    row->addSpacing(2);
    row->addWidget(m_toLabel);
    row->addSpacing(2);
    row->addWidget(m_to, 1);
    row->addSpacing(4);
    row->addWidget(m_run);
    row->addWidget(m_replay);
    row->addSpacing(3);
    row->addWidget(separator(this), 0, Qt::AlignVCenter);
    row->addSpacing(3);
    row->addWidget(m_menuButton);

    // The strip: tools, then the view.
    auto *column = new QVBoxLayout(strip);
    column->setContentsMargins(6, 8, 6, 8);
    column->setSpacing(2);
    for (QPushButton *b : {m_select, m_connect, m_move, m_delete}) {
        strip->tools << static_cast<StripButton *>(b);
        column->addWidget(b);
    }
    auto *line = separator(strip);
    line->setFixedSize(kStripWidth - 22, 1);
    column->addSpacing(5);
    column->addWidget(line, 0, Qt::AlignHCenter);
    column->addSpacing(5);
    auto *zooms = new QHBoxLayout;
    zooms->setSpacing(0);
    zooms->addWidget(m_zoomOut);
    zooms->addWidget(m_zoomIn);
    column->addLayout(zooms);
    column->addWidget(m_zoomLabel, 0, Qt::AlignHCenter);
    column->addWidget(m_fit, 0, Qt::AlignHCenter);
    column->addStretch(1);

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
    arrange();
}

QSize TopologyToolBar::minimumSizeHint() const { return {kLeastWidth, kHeight}; }

// 0 every word. 1 Menu without its word. 2 "Run" alone. 3 narrower lists.
// 4 devices without names, and no words beside the lists.
void TopologyToolBar::applyLevel(int level)
{
    m_level = level;
    showWord(m_menuButton, level < 1);
    m_fromLabel->setVisible(level < 4);
    m_toLabel->setVisible(level < 4);
    for (DeviceButton *b : std::as_const(m_devices))
        b->setFixedWidth(level < 4 ? (level < 3 ? 64 : 58) : 40);
    m_replay->setVisible(level < 4); // F5 sends it again
    m_zoomLabel->setFixedWidth(kStripWidth - 10);

    const QString run = level < 2 ? QStringLiteral("Run simulation") : QStringLiteral("Run");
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

    // Both lists are the same, so they also look the same.
    static constexpr int kList[] = {140, 124, 110, 84, 66};
    for (QComboBox *box : {m_from, m_to})
        box->setFixedWidth(kList[level]);
}

void TopologyToolBar::arrange()
{
    for (int level = 0; level <= kMostLevel; ++level) {
        applyLevel(level); // also puts the lists back to their least width
        layout()->invalidate();
        if (layout()->minimumSize().width() <= width())
            break;
    }
    // What is left over goes to both lists alike.
    const int wider = qBound(0, (width() - layout()->minimumSize().width()) / 2, 180 - m_from->minimumWidth());
    for (QComboBox *box : {m_from, m_to})
        box->setFixedWidth(box->minimumWidth() + wider);
    layout()->activate();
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
