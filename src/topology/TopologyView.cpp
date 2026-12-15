#include "topology/TopologyView.h"

#include "ui/Theme.h"

#include <QDragEnterEvent>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include <QStyleOptionGraphicsItem>
#include <QVariantAnimation>

#include <functional>

namespace Topo {

namespace {

constexpr int kHopMs = 420;
constexpr int kPauseMs = 520;
const QRectF kWorkspace(-900, -600, 1800, 1200);
enum ItemKind { DeviceKind = QGraphicsItem::UserType + 1, LinkKind, PacketKind };

QPointF inside(const QPointF &p)
{
    return {qBound(kWorkspace.left() + 60, p.x(), kWorkspace.right() - 60),
            qBound(kWorkspace.top() + 40, p.y(), kWorkspace.bottom() - 70)};
}

} // namespace

// ---- Items ----------------------------------------------------------------------

class LinkItem : public QGraphicsItem
{
public:
    LinkItem(const Link &link, const QString &portA, const QString &portB)
        : m_link(link), m_portA(portA), m_portB(portB)
    {
        setFlag(ItemIsSelectable);
        setZValue(-1);
        setCursor(Qt::PointingHandCursor);
    }
    int type() const override { return LinkKind; }
    int id() const { return m_link.id; }
    void setEnds(const QPointF &a, const QPointF &b)
    {
        prepareGeometryChange();
        m_line = QLineF(a, b);
    }
    void setLit(bool lit)
    {
        m_lit = lit;
        update();
    }
    QRectF boundingRect() const override { return QRectF(m_line.p1(), m_line.p2()).normalized().adjusted(-40, -20, 40, 20); }
    QPainterPath shape() const override
    {
        QPainterPath path;
        path.moveTo(m_line.p1());
        path.lineTo(m_line.p2());
        QPainterPathStroker stroker;
        stroker.setWidth(14);
        return stroker.createStroke(path);
    }
    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const Theme::Palette &c = Theme::colors();
        p->setRenderHint(QPainter::Antialiasing);
        const bool strong = m_lit || isSelected();
        p->setPen(QPen(strong ? c.accent : m_link.up ? c.ink2 : c.muted, strong ? 3 : 1.5,
                       m_link.up ? Qt::SolidLine : Qt::DashLine));
        p->drawLine(m_line);
        const qreal length = m_line.length();
        if (length < 120)
            return;
        // Link state at both ends (shape as well as colour), and the port names.
        const QPointF unit = (m_line.p2() - m_line.p1()) / length;
        const QColor state = m_link.up ? c.ok : c.failed;
        p->setFont(Theme::monoFont(11));
        for (const bool first : {true, false}) {
            const QPointF at = first ? m_line.p1() + unit * 46 : m_line.p2() - unit * 46;
            p->setPen(QPen(state, 1.5));
            p->setBrush(m_link.up ? QBrush(state) : QBrush(c.sheet));
            p->drawEllipse(at, 3.5, 3.5);
            const QString name = first ? m_portA : m_portB;
            const QPointF label = at + QPointF(-unit.y(), unit.x()) * (qAbs(unit.x()) > 0.5 ? (unit.x() > 0 ? -11 : 11) : 22);
            const QRectF box(label - QPointF(20, 8), QSizeF(40, 16));
            p->setPen(c.ink2);
            p->drawText(box, Qt::AlignCenter, name);
        }
    }

private:
    Link m_link;
    QString m_portA, m_portB;
    QLineF m_line;
    bool m_lit = false;
};

class DeviceItem : public QGraphicsItem
{
public:
    explicit DeviceItem(const Device &d)
        : m_id(d.id), m_type(d.type), m_name(d.name)
    {
        setFlags(ItemIsSelectable | ItemIsMovable | ItemSendsGeometryChanges);
        setCursor(Qt::OpenHandCursor);
        setPos(inside(d.pos));
        if (d.isHost()) {
            m_address = d.ports.first().ip ? QStringLiteral("%1/%2").arg(ipText(*d.ports.first().ip)).arg(d.ports.first().prefix)
                                           : QStringLiteral("no address");
        } else if (d.type == DeviceType::Router) {
            int n = 0;
            for (const Interface &i : d.ports)
                n += i.ip.has_value();
            m_address = n == 1 ? QStringLiteral("1 address") : QStringLiteral("%1 addresses").arg(n);
        }
    }
    int type() const override { return DeviceKind; }
    int id() const { return m_id; }
    QList<LinkItem *> links;
    std::function<void()> onMoved;

    enum Mark { None, Active, Failed, Source };
    void setMark(Mark mark)
    {
        m_mark = mark;
        update();
    }
    QRectF boundingRect() const override { return {-75, -34, 150, 88}; }
    QPainterPath shape() const override
    {
        QPainterPath path;
        path.addRect(-34, -28, 68, 76);
        return path;
    }
    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const Theme::Palette &c = Theme::colors();
        p->setRenderHint(QPainter::Antialiasing);
        const QRectF box(-34, -28, 68, 52);
        p->fillRect(box, c.sheet); // hides the cable behind the symbol
        if (isSelected() || m_mark != None) {
            p->fillRect(box, c.selection);
            p->setPen(QPen(m_mark == Failed ? c.failed : c.accent, 2, m_mark == Source ? Qt::DashLine : Qt::SolidLine));
            p->setBrush(Qt::NoBrush);
            p->drawRect(box);
        }
        paintDeviceSymbol(p, m_type, QRectF(-24, -20, 48, 36), c.ink, c.surface);
        p->setPen(c.ink);
        p->setFont(Theme::uiFont(13, QFont::DemiBold));
        p->drawText(QRectF(-75, 24, 150, 17), Qt::AlignCenter, m_name);
        p->setPen(c.ink2);
        p->setFont(Theme::monoFont(11));
        p->drawText(QRectF(-75, 40, 150, 14), Qt::AlignCenter, m_address);
    }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override
    {
        if (change == ItemPositionChange)
            return inside(value.toPointF());
        if (change == ItemPositionHasChanged && onMoved)
            onMoved();
        return QGraphicsItem::itemChange(change, value);
    }

private:
    int m_id;
    DeviceType m_type;
    QString m_name, m_address;
    Mark m_mark = None;
};

namespace {

// The travelling packet: an envelope. Filled on the way there, outlined on the way back.
class PacketItem : public QGraphicsItem
{
public:
    PacketItem() { setZValue(10); }
    int type() const override { return PacketKind; }
    bool returning = false;
    QRectF boundingRect() const override { return {-12, -9, 24, 18}; }
    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const Theme::Palette &c = Theme::colors();
        p->setRenderHint(QPainter::Antialiasing);
        const QRectF r(-10, -7, 20, 14);
        p->setBrush(returning ? c.surface : c.accent);
        p->setPen(QPen(c.accent, 1.5));
        p->drawRect(r);
        p->setPen(QPen(returning ? c.accent : c.surface, 1.5));
        p->drawPolyline(QPolygonF({r.topLeft(), QPointF(0, 2), r.topRight()}));
    }
};

} // namespace

void paintDeviceSymbol(QPainter *p, DeviceType type, const QRectF &box, const QColor &ink, const QColor &fill)
{
    p->save();
    p->translate(box.topLeft());
    p->scale(box.width() / 48.0, box.height() / 36.0);
    p->setPen(QPen(ink, 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p->setBrush(fill);
    switch (type) {
    case DeviceType::Pc:
        p->drawRect(QRectF(6, 2, 36, 24));
        p->drawLine(QPointF(24, 26), QPointF(24, 33));
        p->drawLine(QPointF(15, 34), QPointF(33, 34));
        break;
    case DeviceType::Laptop:
        p->drawRect(QRectF(9, 4, 30, 21));
        p->drawPolygon(QPolygonF({{9, 25}, {39, 25}, {45, 33}, {3, 33}}));
        break;
    case DeviceType::Server:
        p->drawRect(QRectF(12, 1, 24, 34));
        for (const qreal y : {9.0, 16.0, 23.0})
            p->drawLine(QPointF(17, y), QPointF(31, y));
        break;
    case DeviceType::Switch:
        p->drawRect(QRectF(2, 10, 44, 17));
        p->setBrush(ink);
        p->setPen(Qt::NoPen);
        for (int i = 0; i < 5; ++i)
            p->drawRect(QRectF(8 + i * 7, 16, 4, 5));
        break;
    case DeviceType::Router:
        p->drawPolygon(QPolygonF({{14, 1}, {34, 1}, {45, 11}, {45, 25}, {34, 35}, {14, 35}, {3, 25}, {3, 11}}));
        p->drawLine(QPointF(12, 13), QPointF(35, 13));
        p->drawPolyline(QPolygonF({{30, 8}, {36, 13}, {30, 18}}));
        p->drawLine(QPointF(13, 24), QPointF(36, 24));
        p->drawPolyline(QPolygonF({{18, 19}, {12, 24}, {18, 29}}));
        break;
    }
    p->restore();
}

// ---- View -------------------------------------------------------------------------

TopologyView::TopologyView(QWidget *parent)
    : QGraphicsView(new QGraphicsScene(parent), parent)
    , m_animation(new QVariantAnimation(this))
{
    scene()->setParent(this);
    scene()->setSceneRect(kWorkspace);
    setBackgroundBrush(Theme::colors().sheet);
    setAcceptDrops(true);
    setMouseTracking(true);
    setTransformationAnchor(AnchorUnderMouse);
    setViewportUpdateMode(FullViewportUpdate); // the corner caption must not smear while scrolling
    setObjectName(QStringLiteral("topologyView"));
    setAccessibleName(QStringLiteral("Simulated network workspace"));
    setToolTip({});
    m_animation->setStartValue(0.0);
    m_animation->setEndValue(1.0);
    connect(scene(), &QGraphicsScene::selectionChanged, this, [this] {
        if (!m_rebuilding)
            emit selectionChanged();
    });
}

void TopologyView::setNetwork(const Network *network)
{
    m_network = network;
    refresh();
}

void TopologyView::refresh()
{
    stopPlaying();
    const int device = selectedDevice();
    const int link = selectedLink();
    m_rebuilding = true;
    m_rubber = nullptr;
    m_connectFrom = 0;
    m_devices.clear();
    m_links.clear();
    scene()->clear();
    if (m_network) {
        for (const Device &d : m_network->devices()) {
            auto *item = new DeviceItem(d);
            m_devices.insert(d.id, item);
            scene()->addItem(item);
            if (m_connectMode)
                item->setCursor(Qt::CrossCursor);
        }
        for (const Link &l : m_network->links()) {
            DeviceItem *a = m_devices.value(l.a);
            DeviceItem *b = m_devices.value(l.b);
            auto *item = new LinkItem(l, m_network->device(l.a)->ports.at(l.portA).name,
                                      m_network->device(l.b)->ports.at(l.portB).name);
            m_links.insert(l.id, item);
            scene()->addItem(item);
            item->setEnds(a->pos(), b->pos());
            a->links << item;
            b->links << item;
        }
        // Moving a device takes its cables along.
        for (DeviceItem *d : std::as_const(m_devices)) {
            d->onMoved = [this, d] {
                for (LinkItem *cable : std::as_const(d->links)) {
                    if (const Link *l = m_network->link(cable->id()))
                        cable->setEnds(m_devices.value(l->a)->pos(), m_devices.value(l->b)->pos());
                }
            };
        }
        if (m_devices.contains(device))
            m_devices.value(device)->setSelected(true);
        if (m_links.contains(link))
            m_links.value(link)->setSelected(true);
    }
    m_rebuilding = false;
}

int TopologyView::selectedDevice() const
{
    for (QGraphicsItem *i : scene()->selectedItems()) {
        if (i->type() == DeviceKind)
            return static_cast<DeviceItem *>(i)->id();
    }
    return 0;
}

int TopologyView::selectedLink() const
{
    for (QGraphicsItem *i : scene()->selectedItems()) {
        if (i->type() == LinkKind)
            return static_cast<LinkItem *>(i)->id();
    }
    return 0;
}

void TopologyView::selectDevice(int id)
{
    m_rebuilding = true;
    scene()->clearSelection();
    if (DeviceItem *d = m_devices.value(id)) {
        d->setSelected(true);
        ensureVisible(d, 10, 10);
    }
    m_rebuilding = false;
    emit selectionChanged();
}

void TopologyView::selectLink(int id)
{
    m_rebuilding = true;
    scene()->clearSelection();
    if (LinkItem *l = m_links.value(id))
        l->setSelected(true);
    m_rebuilding = false;
    emit selectionChanged();
}

void TopologyView::fitAll()
{
    m_userZoomed = false;
    QRectF all;
    for (const DeviceItem *d : std::as_const(m_devices))
        all |= d->sceneBoundingRect();
    resetTransform();
    if (all.isEmpty()) {
        centerOn(0, 0);
        return;
    }
    all.adjust(-10, -10, 10, 26);
    const QSizeF room = viewport()->size();
    const qreal factor = qMin(1.0, qMin(room.width() / all.width(), room.height() / all.height()));
    if (factor > 0)
        scale(factor, factor);
    centerOn(all.center());
}

QPointF TopologyView::freeSpot() const
{
    const QPointF centre = mapToScene(viewport()->rect().center());
    for (int ring = 0; ring < 8; ++ring) {
        for (int step = 0; step < qMax(1, ring * 6); ++step) {
            const QPointF p = inside(centre + QLineF::fromPolar(ring * 95.0, ring ? step * 60.0 / ring : 0).p2());
            bool free = true;
            for (const DeviceItem *d : m_devices)
                free = free && (qAbs(d->pos().x() - p.x()) > 85 || qAbs(d->pos().y() - p.y()) > 85);
            if (free)
                return p;
        }
    }
    return centre;
}

// ---- Connecting -------------------------------------------------------------------

void TopologyView::setConnectMode(bool on)
{
    m_connectMode = on;
    setConnectSource(0);
    viewport()->setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    for (DeviceItem *d : std::as_const(m_devices))
        d->setCursor(on ? Qt::CrossCursor : Qt::OpenHandCursor);
}

void TopologyView::setConnectSource(int id)
{
    if (DeviceItem *old = m_devices.value(m_connectFrom))
        old->setMark(DeviceItem::None);
    delete m_rubber;
    m_rubber = nullptr;
    m_connectFrom = id;
    if (DeviceItem *d = m_devices.value(id)) {
        d->setMark(DeviceItem::Source);
        m_rubber = scene()->addLine(QLineF(d->pos(), d->pos()), QPen(Theme::colors().accent, 2, Qt::DashLine));
        m_rubber->setZValue(-2);
    }
}

int TopologyView::deviceAt(const QPoint &viewPos) const
{
    for (QGraphicsItem *i : items(viewPos)) {
        if (i->type() == DeviceKind)
            return static_cast<DeviceItem *>(i)->id();
    }
    return 0;
}

void TopologyView::mousePressEvent(QMouseEvent *event)
{
    if (!m_connectMode || event->button() != Qt::LeftButton) {
        QGraphicsView::mousePressEvent(event);
        return;
    }
    const int id = deviceAt(event->position().toPoint());
    if (!id) {
        setConnectSource(0);
    } else if (m_connectFrom && m_connectFrom != id) {
        const int from = m_connectFrom;
        setConnectSource(0);
        emit connectRequested(from, id); // the second click
    } else {
        setConnectSource(id);
    }
}

void TopologyView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_connectMode && m_rubber) {
        m_rubber->setLine(QLineF(m_rubber->line().p1(), mapToScene(event->position().toPoint())));
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void TopologyView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_connectMode) {
        // Dragging from one device to another works as well as two clicks.
        const int id = deviceAt(event->position().toPoint());
        if (m_connectFrom && id && id != m_connectFrom) {
            const int from = m_connectFrom;
            setConnectSource(0);
            emit connectRequested(from, id);
        }
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
    reportMoves();
}

void TopologyView::reportMoves()
{
    QHash<int, QPointF> moved;
    for (const DeviceItem *d : std::as_const(m_devices)) {
        const Device *known = m_network->device(d->id());
        if (known && d->isSelected() && QLineF(known->pos, d->pos()).length() > 0.5)
            moved.insert(d->id(), d->pos());
    }
    if (!moved.isEmpty())
        emit devicesMoved(moved);
}

void TopologyView::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        emit deleteRequested();
        return;
    case Qt::Key_Escape:
        if (m_connectMode) {
            emit connectModeEnded();
            return;
        }
        scene()->clearSelection();
        return;
    case Qt::Key_Space: {
        // Goes through the devices, so the workspace can be used without a mouse.
        if (!m_network || m_network->devices().isEmpty())
            return;
        const QList<Device> &all = m_network->devices();
        int next = 0;
        for (int i = 0; i < all.size(); ++i) {
            if (all.at(i).id == selectedDevice())
                next = int((i + 1) % all.size());
        }
        selectDevice(all.at(next).id);
        return;
    }
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (m_connectMode && selectedDevice()) {
            if (m_connectFrom && m_connectFrom != selectedDevice()) {
                const int from = m_connectFrom;
                const int to = selectedDevice();
                setConnectSource(0);
                emit connectRequested(from, to);
            } else {
                setConnectSource(selectedDevice());
            }
            return;
        }
        break;
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down:
        if (DeviceItem *d = m_devices.value(selectedDevice())) {
            const int k = event->key();
            d->moveBy(k == Qt::Key_Left ? -10 : k == Qt::Key_Right ? 10 : 0,
                      k == Qt::Key_Up ? -10 : k == Qt::Key_Down ? 10 : 0);
            reportMoves();
            return;
        }
        break;
    }
    QGraphicsView::keyPressEvent(event);
}

void TopologyView::wheelEvent(QWheelEvent *event)
{
    if (!(event->modifiers() & Qt::ControlModifier)) {
        QGraphicsView::wheelEvent(event);
        return;
    }
    const qreal factor = event->angleDelta().y() > 0 ? 1.15 : 1 / 1.15;
    const qreal now = transform().m11() * factor;
    if (now > 0.3 && now < 2.5) {
        scale(factor, factor);
        m_userZoomed = true;
    }
}

void TopologyView::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
    if (!m_userZoomed)
        fitAll();
}

void TopologyView::drawForeground(QPainter *painter, const QRectF &)
{
    painter->save();
    painter->resetTransform();
    const Theme::Palette &c = Theme::colors();
    painter->setFont(Theme::uiFont(12));
    painter->setPen(c.muted);
    painter->drawText(viewport()->rect().adjusted(10, 8, -10, -8), Qt::AlignLeft | Qt::AlignTop,
                      QStringLiteral("Simulated — not your real network"));
    if (m_network && m_network->devices().isEmpty()) {
        painter->setFont(Theme::uiFont(15));
        painter->setPen(c.ink2);
        painter->drawText(viewport()->rect().adjusted(30, 30, -30, -30), Qt::AlignCenter | Qt::TextWordWrap,
                          QStringLiteral("Drag a device here, or click one above.\nMenu → Examples has ready-made networks."));
    }
    painter->restore();
}

// ---- Drag and drop from the palette ---------------------------------------------------

void TopologyView::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasFormat(QLatin1String(kDeviceMime)))
        event->acceptProposedAction();
}

void TopologyView::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasFormat(QLatin1String(kDeviceMime)))
        event->acceptProposedAction();
}

void TopologyView::dropEvent(QDropEvent *event)
{
    bool ok = false;
    const int type = event->mimeData()->data(QLatin1String(kDeviceMime)).toInt(&ok);
    if (!ok || type < int(DeviceType::Pc) || type > int(DeviceType::Router))
        return;
    event->acceptProposedAction();
    emit deviceDropped(DeviceType(type), inside(mapToScene(event->position().toPoint())));
}

// ---- Playing a ping -----------------------------------------------------------------------

void TopologyView::clearHighlights()
{
    for (DeviceItem *d : std::as_const(m_devices))
        d->setMark(d->id() == m_connectFrom ? DeviceItem::Source : DeviceItem::None);
    for (LinkItem *l : std::as_const(m_links))
        l->setLit(false);
    delete m_packet;
    m_packet = nullptr;
}

void TopologyView::stopPlaying()
{
    ++m_run;
    m_animation->stop();
    m_animation->disconnect(this);
    const bool was = m_playing;
    m_playing = false;
    clearHighlights();
    if (was)
        emit playingFinished();
}

void TopologyView::play(const QList<Step> &steps)
{
    stopPlaying();
    if (steps.isEmpty())
        return;
    m_steps = steps;
    m_stepIndex = 0;
    m_playing = true;
    nextStep();
}

void TopologyView::nextStep()
{
    if (m_stepIndex >= m_steps.size()) {
        m_playing = false;
        emit playingFinished(); // the last step stays marked
        return;
    }
    const int index = m_stepIndex++;
    emit stepShown(index);
    showStep(m_steps.at(index), true);
}

void TopologyView::showStep(const Step &step, bool animate)
{
    ++m_run;
    m_animation->stop();
    m_animation->disconnect(this);
    clearHighlights();
    if (DeviceItem *d = m_devices.value(step.device))
        d->setMark(step.kind == Step::Kind::Failure ? DeviceItem::Failed : DeviceItem::Active);
    for (const Hop &h : step.hops) {
        if (LinkItem *l = m_links.value(h.link))
            l->setLit(true);
    }
    if (!animate)
        return;
    if (step.kind == Step::Kind::Frame && !step.hops.isEmpty()) {
        auto *packet = new PacketItem;
        packet->returning = step.returning;
        m_packet = packet;
        scene()->addItem(packet);
        runHop(step, 0);
        return;
    }
    m_animation->setDuration(kPauseMs);
    connect(m_animation, &QVariantAnimation::finished, this, [this] {
        if (m_playing)
            nextStep();
    });
    m_animation->start();
}

void TopologyView::runHop(const Step &step, int index)
{
    m_animation->disconnect(this);
    if (index >= step.hops.size()) {
        if (m_playing)
            nextStep();
        return;
    }
    const DeviceItem *from = m_devices.value(step.hops.at(index).from);
    const DeviceItem *to = m_devices.value(step.hops.at(index).to);
    if (!from || !to)
        return;
    m_animation->setDuration(kHopMs);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [this, from, to](const QVariant &v) {
        if (m_packet)
            m_packet->setPos(QLineF(from->pos(), to->pos()).pointAt(v.toReal()));
    });
    connect(m_animation, &QVariantAnimation::finished, this,
            [this, step, index, run = m_run] {
                if (run == m_run) // not stopped or replaced meanwhile
                    runHop(step, index + 1);
            }, Qt::QueuedConnection);
    m_packet->setPos(from->pos());
    m_animation->start();
}

} // namespace Topo
