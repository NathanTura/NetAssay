#include "topology/TopologyView.h"

#include "ui/Theme.h"

#include <QApplication>
#include <QContextMenuEvent>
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

#include <cmath>
#include <functional>
#include <utility>

namespace Topo {

namespace {

constexpr int kHopMs = 420;
constexpr int kPauseMs = 520;
constexpr QPointF kHandle(46, -3); // the cable handle: middle of the right edge of a device
constexpr double kHandleRadius = 9;
const QRectF kWorkspace(-900, -600, 1800, 1200);
enum ItemKind { DeviceKind = QGraphicsItem::UserType + 1, LinkKind, PacketKind };

QPointF inside(const QPointF &p)
{
    return {qBound(kWorkspace.left() + 100, p.x(), kWorkspace.right() - 100),
            qBound(kWorkspace.top() + 60, p.y(), kWorkspace.bottom() - 100)};
}

// Devices sit on the dots of the canvas, so rows and columns line up by themselves.
QPointF snapped(const QPointF &p)
{
    return inside({std::round(p.x() / TopologyView::kGrid) * TopologyView::kGrid,
                   std::round(p.y() / TopologyView::kGrid) * TopologyView::kGrid});
}

} // namespace

// ---- Items ----------------------------------------------------------------------

// The hover card of a device: what it is for, and its settings as they are drawn.
QString explain(const Device &d)
{
    const QString what = d.type == DeviceType::Switch   ? QStringLiteral("A switch joins the devices plugged into it into one network. It needs no address for that.")
                         : d.type == DeviceType::Router ? QStringLiteral("A router passes data between different networks. Each of its ports has an address in one of them.")
                         : d.type == DeviceType::Server ? QStringLiteral("A server offers something to the others, such as names (DNS) or files.")
                                                        : QStringLiteral("An end device. It sends to its own network directly and to all others through its gateway.");
    QStringList lines{what};
    for (const Interface &i : d.ports) {
        if (i.ip)
            lines << QStringLiteral("%1: %2/%3").arg(i.name, ipText(*i.ip)).arg(i.prefix);
    }
    if (d.isHost() && !d.ports.first().ip)
        lines << QStringLiteral("It has no address yet.");
    if (d.gateway)
        lines << QStringLiteral("Gateway: %1").arg(ipText(*d.gateway));
    if (d.dns)
        lines << QStringLiteral("DNS server: %1").arg(ipText(*d.dns));
    if (d.dnsServer)
        lines << QStringLiteral("It runs a DNS service.");
    for (const Route &r : d.routes)
        lines << QStringLiteral("Route: %1 via %2").arg(networkText(r.network, r.prefix), ipText(r.nextHop));
    return QStringLiteral("%1 (%2, simulated)\n\n%3").arg(d.name, typeName(d.type), lines.join(QLatin1Char('\n')));
}

QString explain(const Link &l, const Network &net)
{
    const Device *a = net.device(l.a), *b = net.device(l.b);
    return QStringLiteral("Cable (simulated)\n\n%1 %2 to %3 %4\n%5")
        .arg(a->name, a->ports.at(l.portA).name, b->name, b->ports.at(l.portB).name,
             l.up ? QStringLiteral("It is switched on. Switch it off in its settings to see what a broken cable does.") : QStringLiteral("It is switched off, so nothing passes."));
}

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
        if (length < 160)
            return;
        // Link state at both ends (shape as well as colour), and the port names.
        const QPointF unit = (m_line.p2() - m_line.p1()) / length;
        const QColor state = m_link.up ? c.ok : c.failed;
        p->setFont(Theme::monoFont(12));
        for (const bool first : {true, false}) {
            const QPointF at = first ? m_line.p1() + unit * 64 : m_line.p2() - unit * 64;
            p->setPen(QPen(state, 1.5));
            p->setBrush(m_link.up ? QBrush(state) : QBrush(c.sheet));
            p->drawEllipse(at, 3.5, 3.5);
            const QString name = first ? m_portA : m_portB;
            const QPointF label = at + QPointF(-unit.y(), unit.x()) * (qAbs(unit.x()) > 0.5 ? (unit.x() > 0 ? -13 : 13) : 24);
            const QRectF box(label - QPointF(24, 9), QSizeF(48, 18));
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
        setAcceptHoverEvents(true);
        setPos(inside(d.pos)); // where the file says, also off the grid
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
    QRectF boundingRect() const override { return {-90, -40, 180, 114}; }
    QPainterPath shape() const override
    {
        QPainterPath path;
        path.setFillRule(Qt::WindingFill);
        path.addRect(-46, -36, 92, 106);
        path.addEllipse(kHandle, kHandleRadius + 3, kHandleRadius + 3);
        return path;
    }
    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const Theme::Palette &c = Theme::colors();
        p->setRenderHint(QPainter::Antialiasing);
        const QRectF box(-46, -36, 92, 66);
        p->setPen(Qt::NoPen);
        p->setBrush(c.sheet); // hides the cable behind the symbol
        p->drawRoundedRect(box, 8, 8);
        if (isSelected() || m_mark != None) {
            p->setPen(QPen(m_mark == Failed ? c.failed : c.accent, 2, m_mark == Source ? Qt::DashLine : Qt::SolidLine));
            p->setBrush(m_mark == Failed ? c.failedTint : c.selection);
            p->drawRoundedRect(box, 8, 8);
        }
        paintDeviceSymbol(p, m_type, QRectF(-36, -30, 72, 54));
        // Name and address on their own ground, so cables and dots never cross the text.
        const QFont nameFont = Theme::uiFont(14, QFont::DemiBold);
        const QFont addressFont = Theme::monoFont(12);
        const double w = qMax(QFontMetricsF(nameFont).horizontalAdvance(m_name), QFontMetricsF(addressFont).horizontalAdvance(m_address)) + 10;
        p->setPen(Qt::NoPen);
        p->setBrush(c.sheet);
        p->drawRect(QRectF(-w / 2, 32, w, m_address.isEmpty() ? 20 : 38));
        p->setPen(c.ink);
        p->setFont(nameFont);
        p->drawText(QRectF(-90, 32, 180, 20), Qt::AlignCenter, m_name);
        p->setPen(c.ink2);
        p->setFont(addressFont);
        p->drawText(QRectF(-90, 52, 180, 17), Qt::AlignCenter, m_address);
        if (!m_hover && !isSelected())
            return;
        // The handle a cable is pulled from: a plug with a plus.
        p->setPen(QPen(c.sheet, 2));
        p->setBrush(c.accent);
        p->drawEllipse(kHandle, kHandleRadius, kHandleRadius);
        p->setPen(QPen(c.onAccent, 1.8, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(kHandle - QPointF(4, 0), kHandle + QPointF(4, 0));
        p->drawLine(kHandle - QPointF(0, 4), kHandle + QPointF(0, 4));
    }

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent *) override
    {
        m_hover = true;
        update();
    }
    void hoverLeaveEvent(QGraphicsSceneHoverEvent *) override
    {
        m_hover = false;
        update();
    }
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override
    {
        if (change == ItemPositionChange)
            return snapped(value.toPointF());
        if (change == ItemPositionHasChanged && onMoved)
            onMoved();
        return QGraphicsItem::itemChange(change, value);
    }

private:
    int m_id;
    DeviceType m_type;
    QString m_name, m_address;
    Mark m_mark = None;
    bool m_hover = false;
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

void paintDeviceSymbol(QPainter *p, DeviceType type, const QRectF &box)
{
    // Computers are outlined, network devices are filled: the two kinds can be
    // told apart at a glance and from a distance.
    const Theme::Palette &c = Theme::colors();
    p->save();
    p->translate(box.topLeft());
    p->scale(box.width() / 72.0, box.height() / 54.0);
    const QPen outline(c.ink, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    const QPen onFill(c.onAccent, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p->setPen(outline);
    p->setBrush(c.surface);
    const auto screen = [&](const QRectF &r) {
        p->setPen(Qt::NoPen);
        p->setBrush(c.selection);
        p->drawRoundedRect(r, 1.5, 1.5);
        p->setPen(outline);
        p->setBrush(c.surface);
    };
    switch (type) {
    case DeviceType::Pc:
        p->drawLine(QPointF(36, 38), QPointF(36, 48));
        p->drawLine(QPointF(24, 49), QPointF(48, 49));
        p->drawRoundedRect(QRectF(9, 4, 54, 35), 3, 3);
        screen({13.5, 8.5, 45, 26});
        break;
    case DeviceType::Laptop:
        p->drawRoundedRect(QRectF(14, 6, 44, 31), 3, 3);
        screen({18.5, 10.5, 35, 22});
        p->drawPolygon(QPolygonF({{13, 37}, {59, 37}, {67, 48}, {5, 48}}));
        break;
    case DeviceType::Server:
        p->drawRoundedRect(QRectF(20, 2, 32, 50), 3, 3);
        for (const double y : {11.0, 19.0, 27.0})
            p->drawLine(QPointF(27, y), QPointF(45, y));
        p->setPen(Qt::NoPen);
        p->setBrush(c.accent);
        p->drawEllipse(QPointF(36, 42), 3, 3);
        break;
    case DeviceType::Switch:
        p->setPen(Qt::NoPen);
        p->setBrush(c.accent);
        p->drawRoundedRect(QRectF(2, 14, 68, 27), 4, 4);
        p->setBrush(c.onAccent);
        for (int i = 0; i < 6; ++i)
            p->drawRect(QRectF(10 + i * 9.2, 24, 6, 8));
        break;
    case DeviceType::Router:
        p->setPen(Qt::NoPen);
        p->setBrush(c.accent);
        p->drawPolygon(QPolygonF({{23, 1}, {49, 1}, {64, 15}, {64, 39}, {49, 53}, {23, 53}, {8, 39}, {8, 15}}));
        p->setPen(onFill);
        p->setBrush(Qt::NoBrush);
        p->drawLine(QPointF(19, 20), QPointF(52, 20));
        p->drawPolyline(QPolygonF({{45, 13}, {52, 20}, {45, 27}}));
        p->drawLine(QPointF(20, 35), QPointF(53, 35));
        p->drawPolyline(QPolygonF({{27, 28}, {20, 35}, {27, 42}}));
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
    setDragMode(RubberBandDrag); // a drag over empty canvas selects several devices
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
    m_connectOver = 0;
    const bool dropped = std::exchange(m_oneCable, false);
    m_devices.clear();
    m_links.clear();
    scene()->clear();
    if (m_network) {
        for (const Device &d : m_network->devices()) {
            auto *item = new DeviceItem(d);
            item->setToolTip(explain(d));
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
            item->setToolTip(explain(l, *m_network));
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
    if (dropped)
        emit cableDropped();
}

int TopologyView::selectedDevice() const
{
    for (QGraphicsItem *i : scene()->selectedItems()) {
        if (i->type() == DeviceKind)
            return static_cast<DeviceItem *>(i)->id();
    }
    return 0;
}

QList<int> TopologyView::selectedDevices() const
{
    QList<int> ids;
    for (QGraphicsItem *i : scene()->selectedItems()) {
        if (i->type() == DeviceKind)
            ids << static_cast<DeviceItem *>(i)->id();
    }
    return ids;
}

QImage TopologyView::picture()
{
    stopPlaying();
    QRectF all;
    for (const DeviceItem *d : std::as_const(m_devices))
        all |= d->sceneBoundingRect();
    if (all.isEmpty())
        return {};
    all.adjust(-30, -30, 30, 50);
    const QList<QGraphicsItem *> selected = scene()->selectedItems();
    m_rebuilding = true; // the selection is put back: nobody needs to hear of it
    scene()->clearSelection();
    constexpr qreal kScale = 2;
    QImage image((all.size() * kScale).toSize(), QImage::Format_RGB32);
    image.fill(Theme::colors().sheet);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    scene()->render(&p, image.rect(), all);
    p.setFont(Theme::uiFont(26));
    p.setPen(Theme::colors().muted);
    p.drawText(image.rect().adjusted(30, 0, 0, -20), Qt::AlignLeft | Qt::AlignBottom, QStringLiteral("Simulated network"));
    p.end();
    for (QGraphicsItem *i : selected)
        i->setSelected(true);
    m_rebuilding = false;
    return image;
}

void TopologyView::drawBackground(QPainter *painter, const QRectF &rect)
{
    const Theme::Palette &c = Theme::colors();
    painter->fillRect(rect, c.sheet);
    // Every second dot when zoomed out, so the grid never turns into a grey veil.
    const int step = transform().m11() < 0.65 ? 2 * kGrid : kGrid;
    QList<QPointF> dots;
    for (double x = std::floor(rect.left() / step) * step; x <= rect.right(); x += step) {
        for (double y = std::floor(rect.top() / step) * step; y <= rect.bottom(); y += step)
            dots << QPointF(x, y);
    }
    QPen pen(c.rule, 1.6, Qt::SolidLine, Qt::RoundCap);
    painter->setPen(pen);
    painter->drawPoints(dots.constData(), int(dots.size()));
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
            const QPointF p = snapped(centre + QLineF::fromPolar(ring * 130.0, ring ? step * 60.0 / ring : 0).p2());
            bool free = true;
            for (const DeviceItem *d : m_devices)
                free = free && (qAbs(d->pos().x() - p.x()) > 120 || qAbs(d->pos().y() - p.y()) > 115);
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
    if (m_oneCable)
        finishCable(0);
    setConnectSource(0);
    setDragMode(on ? NoDrag : RubberBandDrag);
    viewport()->setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    for (DeviceItem *d : std::as_const(m_devices))
        d->setCursor(on ? Qt::CrossCursor : Qt::OpenHandCursor);
}

void TopologyView::setConnectSource(int id)
{
    setConnectTarget(0);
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

void TopologyView::setConnectTarget(int id)
{
    if (id == m_connectFrom)
        id = 0;
    if (id == m_connectOver)
        return;
    if (DeviceItem *old = m_devices.value(m_connectOver))
        old->setMark(DeviceItem::None);
    m_connectOver = id;
    if (DeviceItem *d = m_devices.value(id))
        d->setMark(DeviceItem::Active); // the cable would go here
}

QPoint TopologyView::handleOf(int device) const
{
    const DeviceItem *d = m_devices.value(device);
    return d ? mapFromScene(d->pos() + kHandle) : QPoint();
}

int TopologyView::handleAt(const QPoint &viewPos) const
{
    const int id = deviceAt(viewPos);
    const DeviceItem *d = m_devices.value(id);
    return d && QLineF(mapToScene(viewPos), d->pos() + kHandle).length() <= kHandleRadius + 3 ? id : 0;
}

void TopologyView::pullCable(int device)
{
    if (!m_devices.contains(device))
        return;
    stopPlaying();
    setConnectSource(device);
    m_oneCable = true;
    viewport()->setCursor(Qt::CrossCursor);
    setFocus();
}

// Plugs the loose end in, or drops the cable when target is 0.
void TopologyView::finishCable(int target)
{
    const int from = m_connectFrom;
    m_oneCable = false;
    setConnectSource(0);
    viewport()->setCursor(Qt::ArrowCursor);
    emit cableDropped();
    if (target && target != from)
        emit connectRequested(from, target);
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
    const QPoint at = event->position().toPoint();
    if (m_oneCable) {
        finishCable(event->button() == Qt::LeftButton ? deviceAt(at) : 0);
        return;
    }
    if (event->button() == Qt::RightButton)
        return; // contextMenuEvent follows; the selection must not change before it
    if (!m_connectMode && event->button() == Qt::LeftButton) {
        if (const int id = handleAt(at)) {
            m_pulledAt = at;
            pullCable(id);
            return;
        }
    }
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
    if (m_rubber) {
        setConnectTarget(deviceAt(event->position().toPoint()));
        m_rubber->setLine(QLineF(m_rubber->line().p1(), mapToScene(event->position().toPoint())));
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void TopologyView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_oneCable) {
        const QPoint at = event->position().toPoint();
        if ((at - m_pulledAt).manhattanLength() < QApplication::startDragDistance())
            emit cableHanging(); // only clicked: the next click says where it goes
        else
            finishCable(deviceAt(at));
        return;
    }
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

void TopologyView::mouseDoubleClickEvent(QMouseEvent *event)
{
    const QPoint at = event->position().toPoint();
    const int id = m_connectMode || m_oneCable || event->button() != Qt::LeftButton || handleAt(at) ? 0 : deviceAt(at);
    if (id)
        emit editRequested(id);
    else
        mousePressEvent(event); // two quick clicks are still two clicks
}

void TopologyView::contextMenuEvent(QContextMenuEvent *event)
{
    event->accept();
    if (m_connectMode || m_oneCable)
        return;
    QPoint at = event->pos();
    int device = 0, link = 0;
    if (event->reason() == QContextMenuEvent::Keyboard) {
        device = selectedDevice();
        link = device ? 0 : selectedLink();
        at = device ? mapFromScene(m_devices.value(device)->pos()) : viewport()->rect().center();
    } else {
        device = deviceAt(at);
        for (QGraphicsItem *i : items(at)) {
            if (!device && !link && i->type() == LinkKind)
                link = static_cast<LinkItem *>(i)->id();
        }
    }
    // What was right-clicked becomes the selection, unless it is a part of one.
    if (device && !selectedDevices().contains(device))
        selectDevice(device);
    else if (link && (link != selectedLink() || !selectedDevices().isEmpty()))
        selectLink(link);
    emit menuRequested(device, link, snapped(mapToScene(at)), viewport()->mapToGlobal(at));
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
        if (m_oneCable) {
            finishCable(0);
            return;
        }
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
        if (m_oneCable) {
            finishCable(selectedDevice());
            return;
        }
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
            d->moveBy(k == Qt::Key_Left ? -kGrid : k == Qt::Key_Right ? kGrid : 0,
                      k == Qt::Key_Up ? -kGrid : k == Qt::Key_Down ? kGrid : 0);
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
    emit deviceDropped(DeviceType(type), snapped(mapToScene(event->position().toPoint())));
}

// ---- Playing a ping -----------------------------------------------------------------------

void TopologyView::clearHighlights()
{
    for (DeviceItem *d : std::as_const(m_devices))
        d->setMark(d->id() == m_connectFrom ? DeviceItem::Source : d->id() == m_connectOver ? DeviceItem::Active : DeviceItem::None);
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
