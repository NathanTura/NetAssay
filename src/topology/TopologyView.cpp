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
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyleOptionGraphicsItem>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace Topo {

namespace {

constexpr int kHopMs = 420;
constexpr int kPauseMs = 520;
constexpr QPointF kHandle(36, -32); // the cable handle: the upper right corner, where no cable or text is
constexpr double kHandleRadius = 6.5;
constexpr double kFitZoom = 1.4;
const QRectF kWorkspace(-900, -600, 1800, 1200);   // devices stay in here
const QRectF kSceneRect(-3200, -2400, 6400, 4800); // the view can be moved further
enum ItemKind { DeviceKind = QGraphicsItem::UserType + 1, LinkKind, PacketKind, PortNamesKind };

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

// ---- Colours and measures ----------------------------------------------------------

const Theme::Palette &look() { return Theme::editorPalette(); }

QColor mixed(const QColor &a, const QColor &b, double t)
{
    return QColor(int(a.red() + (b.red() - a.red()) * t), int(a.green() + (b.green() - a.green()) * t), int(a.blue() + (b.blue() - a.blue()) * t));
}

const QRectF kSymbol(-30, -28, 60, 45); // where the symbol is drawn
const QRectF kBody(-36, -32, 72, 53);   // symbol with its frame
constexpr double kTextTop = 24;         // the name starts here

// The symbol itself with a little air: where cables end.
QRectF drawnPart(DeviceType type)
{
    switch (type) {
    case DeviceType::Pc:     return {-30, -25, 61, 41};
    case DeviceType::Laptop: return {-30, -25, 60, 41};
    case DeviceType::Server: return {-25, -29, 50, 46};
    case DeviceType::Switch: return {-33, -20, 66, 30};
    case DeviceType::Router: break;
    }
    return {-30, -28, 60, 45};
}

// Text grows against the zoom, so names and addresses stay readable in a large drawing.
double textScaleFor(double zoom) { return zoom <= 0 ? 1 : qBound(1.0, 0.9 / zoom, 1.5); }

// The point where the line leaves these boxes for the last time, seen from its first point.
QPointF leaves(const QLineF &line, const QList<QRectF> &boxes)
{
    double last = 0;
    const QPointF d = line.p2() - line.p1();
    for (const QRectF &r : boxes) {
        double in = 0, out = 1;
        const auto clip = [&in, &out](double p, double q, double low, double high) {
            if (qFuzzyIsNull(q)) {
                if (p < low || p > high)
                    out = -1;
                return;
            }
            const double a = (low - p) / q, b = (high - p) / q;
            in = qMax(in, qMin(a, b));
            out = qMin(out, qMax(a, b));
        };
        clip(line.x1(), d.x(), r.left(), r.right());
        clip(line.y1(), d.y(), r.top(), r.bottom());
        if (out > in && out < 1)
            last = qMax(last, out);
    }
    return line.pointAt(last);
}

bool crosses(const QLineF &line, const QRectF &r)
{
    if (r.contains(line.p1()) || r.contains(line.p2()))
        return true;
    for (const QLineF &diagonal : {QLineF(r.topLeft(), r.bottomRight()), QLineF(r.topRight(), r.bottomLeft())}) {
        if (line.intersects(diagonal, nullptr) == QLineF::BoundedIntersection)
            return true;
    }
    return false;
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

// How a cable looks, apart from being selected or lit.
enum class CableState { Up, Off, Invalid };

// The names of the ports at both ends. An item of its own, so that they lie above all cables.
class PortNames : public QGraphicsItem
{
public:
    PortNames() { setZValue(-0.5); }
    int type() const override { return PortNamesKind; }
    QPainterPath shape() const override { return {}; } // the mouse goes through
    QRectF boundingRect() const override { return (box[0] | box[1]).adjusted(-1, -1, 1, 1); }
    void set(const QRectF &a, const QRectF &b, double scale)
    {
        prepareGeometryChange();
        box[0] = a;
        box[1] = b;
        m_scale = scale;
    }
    static QFont font(double scale) { return Theme::monoFont(qRound(11 * scale)); }
    static QSizeF sizeOf(const QString &text, double scale)
    {
        const QFontMetricsF fm(font(scale));
        return {fm.horizontalAdvance(text) + 6, fm.height() + 1};
    }
    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const Theme::Palette &c = look();
        p->setRenderHint(QPainter::Antialiasing);
        QFont f = font(m_scale);
        if (strong)
            f.setWeight(QFont::DemiBold);
        p->setFont(f);
        for (const int i : {0, 1}) {
            if (box[i].isEmpty())
                continue;
            p->fillRect(box[i], c.sheet);
            p->setPen(strong ? c.stale : c.muted);
            p->drawText(box[i], Qt::AlignCenter, text[i]);
        }
    }
    QString text[2];
    QRectF box[2]; // empty: no room
    bool strong = false;

private:
    double m_scale = 1;
};

class LinkItem : public QGraphicsItem
{
public:
    LinkItem(const Link &link, CableState state, PortNames *names)
        : names(names), m_link(link), m_state(state)
    {
        setFlag(ItemIsSelectable);
        setZValue(-1);
        setCursor(Qt::PointingHandCursor);
        setAcceptHoverEvents(true);
    }
    int type() const override { return LinkKind; }
    int id() const { return m_link.id; }
    const Link &link() const { return m_link; }
    PortNames *const names;

    QLineF line() const { return m_line; }
    void setLine(const QLineF &line)
    {
        prepareGeometryChange();
        m_line = line;
    }
    void setState(CableState state)
    {
        m_state = state;
        update();
    }
    void setLit(bool lit)
    {
        m_lit = lit;
        setZValue(lit ? -0.8 : -1);
        update();
    }
    void setPointedOut(bool on)
    {
        m_pointedOut = on;
        names->strong = on;
        names->update();
        update();
    }
    QRectF boundingRect() const override { return QRectF(m_line.p1(), m_line.p2()).normalized().adjusted(-12, -12, 12, 12); }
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
        const Theme::Palette &c = look();
        p->setRenderHint(QPainter::Antialiasing);
        const QColor calm = mixed(c.muted, c.rule, m_hover ? 0.0 : 0.35);
        QPen pen(m_state == CableState::Invalid ? c.stale : calm, 1.5);
        if (m_state == CableState::Off) {
            pen.setColor(mixed(c.muted, c.rule, m_hover ? 0.2 : 0.6));
            pen.setDashPattern({4, 3.5});
        }
        if (m_pointedOut)
            pen = QPen(c.stale, 2.5);
        else if (m_lit)
            pen = QPen(c.accent, 2.5);
        else if (isSelected())
            pen = QPen(c.accent, 2, m_state == CableState::Off ? Qt::DashLine : Qt::SolidLine);
        p->setPen(pen);
        p->drawLine(m_line);
        if (m_state == CableState::Off) {
            const QPointF m = m_line.center();
            p->setPen(Qt::NoPen);
            p->setBrush(c.sheet);
            p->drawEllipse(m, 8, 8);
            p->setPen(QPen(c.failed, 1.6, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(m + QPointF(-3.5, -3.5), m + QPointF(3.5, 3.5));
            p->drawLine(m + QPointF(-3.5, 3.5), m + QPointF(3.5, -3.5));
            return;
        }
        p->setPen(Qt::NoPen);
        p->setBrush(m_state == CableState::Invalid ? c.stale : c.ok);
        p->drawEllipse(m_line.p1(), 2.6, 2.6);
        p->drawEllipse(m_line.p2(), 2.6, 2.6);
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

private:
    Link m_link;
    CableState m_state;
    QLineF m_line;
    bool m_lit = false;
    bool m_pointedOut = false;
    bool m_hover = false;
};

class DeviceItem : public QGraphicsItem
{
public:
    explicit DeviceItem(const Device &d)
        : m_id(d.id), m_type(d.type), m_name(d.name)
    {
        setFlags(ItemIsSelectable | ItemIsMovable | ItemSendsGeometryChanges);
        setAcceptHoverEvents(true);
        setPos(inside(d.pos)); // where the file says, also off the grid
        for (const Interface &i : d.ports) {
            if (i.ip)
                m_addresses << QStringLiteral("%1/%2").arg(ipText(*i.ip)).arg(i.prefix);
        }
        if (m_addresses.isEmpty() && d.type != DeviceType::Switch)
            m_addresses << QStringLiteral("no address");
        else if (m_addresses.size() > 2)
            m_addresses = {QStringLiteral("%1 addresses").arg(m_addresses.size())};
        setTextScale(1);
    }
    int type() const override { return DeviceKind; }
    int id() const { return m_id; }
    std::function<void()> onMoved;

    enum Mark { None, Active, Failed, Source };
    void setMark(Mark mark)
    {
        m_mark = mark;
        update();
    }
    enum Badge { NoBadge, WarningBadge, ErrorBadge };
    void setBadge(Badge badge)
    {
        m_badge = badge;
        update();
    }
    void setTextScale(double scale)
    {
        prepareGeometryChange();
        m_nameFont = Theme::uiFont(qRound(13 * scale), QFont::DemiBold);
        m_addressFont = Theme::monoFont(qRound(12 * scale));
        const QFontMetricsF name(m_nameFont), address(m_addressFont);
        m_nameHeight = name.height();
        m_addressHeight = address.height();
        double w = name.horizontalAdvance(m_name);
        for (const QString &a : std::as_const(m_addresses))
            w = qMax(w, address.horizontalAdvance(a));
        m_text = QRectF(-w / 2 - 5, kTextTop, w + 10, m_nameHeight + m_addresses.size() * m_addressHeight + 2);
        // A short name leaves room beside it, so a cable can pass closer to the symbol.
        const double n = name.horizontalAdvance(m_name) + 10;
        m_rows = {QRectF(-n / 2, m_text.top(), n, m_nameHeight)};
        if (!m_addresses.isEmpty())
            m_rows << QRectF(m_text.left(), m_text.top() + m_nameHeight, m_text.width(), m_text.height() - m_nameHeight);
    }
    // What nothing else may cover: the symbol and the text below it, in scene coordinates.
    QList<QRectF> ground() const
    {
        QList<QRectF> all{drawnPart(m_type).translated(pos())};
        for (const QRectF &row : m_rows)
            all << row.translated(pos());
        return all;
    }
    QRectF extent() const { return (kBody | m_text).translated(pos()); }

    QRectF boundingRect() const override { return (kBody | m_text).adjusted(-14, -8, 16, 4); }
    QPainterPath shape() const override
    {
        QPainterPath path;
        path.setFillRule(Qt::WindingFill);
        path.addRect(kBody);
        path.addRect(m_text);
        path.addEllipse(kHandle, kHandleRadius + 3, kHandleRadius + 3);
        return path;
    }
    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const Theme::Palette &c = look();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(c.sheet); // cables of other devices pass behind it
        p->drawRect(drawnPart(m_type).adjusted(3, 3, -3, -3));
        if (isSelected() || m_mark != None) {
            p->setPen(QPen(m_mark == Failed ? c.failed : c.accent, 1.25, m_mark == Source ? Qt::DashLine : Qt::SolidLine));
            p->setBrush(m_mark == Failed ? c.failedTint : mixed(c.sheet, c.selection, 0.75));
            p->drawRoundedRect(kBody, 4, 4);
        }
        paintDeviceSymbol(p, m_type, kSymbol);
        for (const QRectF &row : std::as_const(m_rows))
            p->fillRect(row, c.sheet);
        p->setPen(c.ink);
        p->setFont(m_nameFont);
        p->drawText(QRectF(m_text.left(), m_text.top(), m_text.width(), m_nameHeight), Qt::AlignCenter, m_name);
        p->setPen(c.ink2);
        p->setFont(m_addressFont);
        for (int i = 0; i < m_addresses.size(); ++i)
            p->drawText(QRectF(m_text.left(), m_text.top() + m_nameHeight + i * m_addressHeight, m_text.width(), m_addressHeight), Qt::AlignCenter, m_addresses.at(i));
        if (m_badge != NoBadge) {
            const QPointF at(kBody.left() + 5, kBody.top() + 5);
            p->setPen(QPen(c.sheet, 1.5));
            p->setBrush(m_badge == ErrorBadge ? c.failed : c.stale);
            p->drawEllipse(at, 7, 7);
            p->setPen(QPen(c.sheet, 1.7, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(at + QPointF(0, -3.4), at + QPointF(0, 0.6));
            p->drawPoint(at + QPointF(0, 3.5));
        }
        if (!m_hover && !isSelected())
            return;
        // The handle a cable is pulled from: a plug with a plus.
        p->setPen(QPen(c.accent, 1.25));
        p->setBrush(c.surface);
        p->drawEllipse(kHandle, kHandleRadius, kHandleRadius);
        p->setPen(QPen(c.accent, 1.5, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(kHandle - QPointF(3, 0), kHandle + QPointF(3, 0));
        p->drawLine(kHandle - QPointF(0, 3), kHandle + QPointF(0, 3));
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
    QString m_name;
    QStringList m_addresses;
    QFont m_nameFont, m_addressFont;
    double m_nameHeight = 0, m_addressHeight = 0;
    QRectF m_text; // name and addresses
    QList<QRectF> m_rows; // the name, and the addresses, each as wide as it is
    Mark m_mark = None;
    Badge m_badge = NoBadge;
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
    QRectF boundingRect() const override { return {-11, -8, 22, 16}; }
    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const Theme::Palette &c = look();
        p->setRenderHint(QPainter::Antialiasing);
        const QRectF r(-9, -6, 18, 12);
        p->setBrush(returning ? c.surface : c.accent);
        p->setPen(QPen(c.accent, 1.5));
        p->drawRect(r);
        p->setPen(QPen(returning ? c.accent : c.sheet, 1.4));
        p->drawPolyline(QPolygonF({r.topLeft(), QPointF(0, 1.5), r.topRight()}));
    }
};

// Why this cable cannot work with the addresses at its ends is listed under Problems.
CableState stateOf(const Network &net, const Link &l, bool judge)
{
    if (!l.up)
        return CableState::Off;
    if (!judge)
        return CableState::Up;
    const Interface &a = net.device(l.a)->ports.at(l.portA), &b = net.device(l.b)->ports.at(l.portB);
    if ((a.ip && !a.usable()) || (b.ip && !b.usable()))
        return CableState::Invalid;
    if (a.usable() && b.usable() && (!sameNetwork(*a.ip, *b.ip, a.prefix) || !sameNetwork(*a.ip, *b.ip, b.prefix)))
        return CableState::Invalid;
    return CableState::Up;
}

} // namespace

// One style for all: a thin outline, flat muted fills, and one small light in the accent.
void paintDeviceSymbol(QPainter *p, DeviceType type, const QRectF &box)
{
    const Theme::Palette &c = look();
    const double s = box.width() / 72.0;
    p->save();
    p->translate(box.topLeft());
    p->scale(s, box.height() / 54.0);
    const auto pen = [s](const QColor &colour, double width) { return QPen(colour, width / s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin); };
    const QPen outline = pen(c.ink2, 1.6);
    const QPen fine = pen(c.muted, 1.2);
    const QColor body = mixed(c.hover, c.rule, 0.35);
    const auto light = [&](double x, double y) {
        p->setPen(Qt::NoPen);
        p->setBrush(c.accent);
        p->drawEllipse(QPointF(x, y), 2, 2);
    };
    p->setPen(outline);
    p->setBrush(body);
    switch (type) {
    case DeviceType::Pc:
        p->drawLine(QPointF(27, 38), QPointF(27, 46));
        p->drawLine(QPointF(17, 47), QPointF(37, 47));
        p->drawRoundedRect(QRectF(4, 8, 46, 30), 2.5, 2.5);
        p->drawRoundedRect(QRectF(55, 8, 14, 39), 2, 2);
        p->setPen(Qt::NoPen);
        p->setBrush(c.selection);
        p->drawRect(QRectF(8.5, 12.5, 37, 21));
        p->setPen(fine);
        p->drawLine(QPointF(59, 14), QPointF(65, 14));
        p->drawLine(QPointF(59, 19), QPointF(65, 19));
        light(62, 40);
        break;
    case DeviceType::Laptop:
        p->drawRoundedRect(QRectF(14, 8, 44, 30), 2.5, 2.5);
        p->setPen(Qt::NoPen);
        p->setBrush(c.selection);
        p->drawRect(QRectF(18.5, 12.5, 35, 21));
        p->setPen(outline);
        p->setBrush(body);
        p->drawPolygon(QPolygonF({{13, 38}, {59, 38}, {67, 47}, {5, 47}}));
        p->setPen(fine);
        p->drawLine(QPointF(30, 43), QPointF(42, 43));
        break;
    case DeviceType::Server:
        for (const double y : {3.0, 19.0, 35.0}) {
            p->setPen(outline);
            p->setBrush(body);
            p->drawRoundedRect(QRectF(11, y, 50, 14), 2, 2);
            p->setPen(fine);
            for (const double x : {31.0, 37.0, 43.0, 49.0, 55.0})
                p->drawLine(QPointF(x, y + 4.5), QPointF(x, y + 9.5));
            light(18, y + 7);
        }
        break;
    case DeviceType::Switch:
        p->drawRoundedRect(QRectF(2, 14, 68, 27), 2.5, 2.5);
        p->setPen(Qt::NoPen);
        p->setBrush(c.sheet);
        for (int i = 0; i < 6; ++i) {
            for (const double y : {19.0, 29.0})
                p->drawRect(QRectF(19 + i * 8, y, 5.6, 7));
        }
        light(10.5, 22.5);
        p->setBrush(c.muted);
        p->drawEllipse(QPointF(10.5, 32.5), 2, 2);
        break;
    case DeviceType::Router: {
        QPainterPath side;
        side.moveTo(5, 20);
        side.lineTo(5, 35);
        side.arcTo(QRectF(5, 21, 62, 28), 180, 180);
        side.lineTo(67, 20);
        p->drawPath(side);
        p->setBrush(mixed(body, c.rule, 0.45));
        p->drawEllipse(QRectF(5, 5, 62, 29));
        p->setPen(pen(c.accent, 1.5));
        p->setBrush(Qt::NoBrush);
        // Data comes in from the sides and leaves to the front and the back.
        const auto arrow = [p](const QPointF &from, const QPointF &to, const QPointF &h1, const QPointF &h2) {
            p->drawLine(from, to);
            p->drawPolyline(QPolygonF({to + h1, to, to + h2}));
        };
        arrow({13, 19.5}, {29, 19.5}, {-4.5, -3.2}, {-4.5, 3.2});
        arrow({59, 19.5}, {43, 19.5}, {4.5, -3.2}, {4.5, 3.2});
        arrow({36, 16.5}, {36, 8.5}, {-4, 3.2}, {4, 3.2});
        arrow({36, 22.5}, {36, 30.5}, {-4, -3.2}, {4, -3.2});
        break;
    }
    }
    p->restore();
}

// ---- View -------------------------------------------------------------------------

TopologyView::TopologyView(QWidget *parent)
    : QGraphicsView(new QGraphicsScene(parent), parent)
    , m_animation(new QVariantAnimation(this))
{
    scene()->setParent(this);
    scene()->setSceneRect(kSceneRect);
    setDragMode(RubberBandDrag); // a drag over empty canvas selects several devices
    setAcceptDrops(true);
    setMouseTracking(true);
    setTransformationAnchor(AnchorUnderMouse);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameShape(QFrame::NoFrame);
    setViewportUpdateMode(FullViewportUpdate); // the corner caption must not smear while scrolling
    setObjectName(QStringLiteral("topologyView"));
    setAccessibleName(QStringLiteral("Simulated network workspace"));
    setToolTip({});
    m_animation->setStartValue(0.0);
    m_animation->setEndValue(1.0);
    connect(scene(), &QGraphicsScene::selectionChanged, this, [this] {
        if (m_rebuilding)
            return;
        pointOutLink(0);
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
    m_pointedOut = 0;
    m_devices.clear();
    m_links.clear();
    scene()->clear();
    if (m_network) {
        for (const Device &d : m_network->devices()) {
            auto *item = new DeviceItem(d);
            item->setToolTip(explain(d));
            m_devices.insert(d.id, item);
            scene()->addItem(item);
            item->setCursor(deviceCursor());
            item->setBadge(DeviceItem::Badge(m_showProblems ? m_severity.value(d.id) : 0));
        }
        for (const Link &l : m_network->links()) {
            auto *names = new PortNames;
            names->text[0] = m_network->device(l.a)->ports.at(l.portA).name;
            names->text[1] = m_network->device(l.b)->ports.at(l.portB).name;
            auto *item = new LinkItem(l, stateOf(*m_network, l, m_showProblems), names);
            item->setToolTip(explain(l, *m_network));
            m_links.insert(l.id, item);
            scene()->addItem(item);
            scene()->addItem(names);
        }
        layOut();
        for (DeviceItem *d : std::as_const(m_devices))
            d->onMoved = [this] { layOut(); }; // the cables come along
        if (m_devices.contains(device))
            m_devices.value(device)->setSelected(true);
        if (m_links.contains(link))
            m_links.value(link)->setSelected(true);
    }
    m_rebuilding = false;
    if (dropped)
        emit cableDropped();
}

// Draws the cables from edge to edge and finds a free place for every port name.
void TopologyView::layOut()
{
    m_textScale = m_plainText ? 1 : textScaleFor(zoom());
    QList<QRectF> taken;
    for (DeviceItem *d : std::as_const(m_devices)) {
        d->setTextScale(m_textScale);
        taken << d->ground();
    }
    QList<LinkItem *> links = m_links.values();
    std::sort(links.begin(), links.end(), [](const LinkItem *a, const LinkItem *b) { return a->id() < b->id(); });
    // Cables between the same two devices run side by side.
    const auto pairOf = [](const Link &l) { return std::pair{qMin(l.a, l.b), qMax(l.a, l.b)}; };
    QHash<std::pair<int, int>, int> total, used;
    for (const LinkItem *l : std::as_const(links))
        ++total[pairOf(l->link())];
    QList<QLineF> lines;
    for (LinkItem *item : std::as_const(links)) {
        const DeviceItem *a = m_devices.value(item->link().a), *b = m_devices.value(item->link().b);
        const auto key = pairOf(item->link());
        const double shift = (used[key]++ - (total.value(key) - 1) / 2.0) * 20;
        QLineF whole(a->pos() + QPointF(0, -4), b->pos() + QPointF(0, -4));
        if (shift == 0) {
            // Where the name would be in the way, the cable leaves at the side of the symbol.
            const auto start = [](const DeviceItem *d, const QPointF &middle, const QPointF &to) {
                const QList<QRectF> boxes = d->ground();
                const QLineF way(middle, to);
                const QRectF symbol = boxes.first();
                if (qAbs(way.dx()) < symbol.width()
                    || std::none_of(boxes.cbegin() + 1, boxes.cend(), [&way](const QRectF &text) { return crosses(way, text); }))
                    return middle;
                return QPointF(way.dx() > 0 ? symbol.right() - 1 : symbol.left() + 1, middle.y());
            };
            const QPointF first = start(a, whole.p1(), whole.p2());
            whole = QLineF(first, start(b, whole.p2(), first));
        }
        if (shift != 0 && whole.length() > 0) {
            // The same side for both directions.
            const QPointF along = (whole.p2() - whole.p1()) / whole.length() * (item->link().a < item->link().b ? 1 : -1);
            whole.translate(QPointF(-along.y(), along.x()) * shift);
        }
        // Those on the outside pass the symbol, but still end beside it.
        const bool level = qAbs(whole.dx()) > qAbs(whole.dy());
        const auto edges = [&](const DeviceItem *d) {
            QList<QRectF> boxes = d->ground();
            boxes.first().adjust(level ? 0 : -qAbs(shift), level ? -qAbs(shift) : 0, level ? 0 : qAbs(shift), level ? qAbs(shift) : 0);
            return boxes;
        };
        const QPointF from = leaves(whole, edges(a));
        const QPointF to = leaves(QLineF(whole.p2(), whole.p1()), edges(b));
        // Devices that nearly touch: just the way between the middles.
        const bool clear = QPointF::dotProduct(to - from, whole.p2() - whole.p1()) > 0;
        QLineF visible = clear ? QLineF(from, to) : whole;
        if (visible.length() > 20) // the dots at the ends stay whole
            visible = QLineF(visible.pointAt(3 / visible.length()), visible.pointAt(1 - 3 / visible.length()));
        item->setLine(visible);
        lines << item->line();
    }
    for (int i = 0; i < links.size(); ++i) {
        const QLineF line = lines.at(i);
        const double length = line.length();
        QRectF place[2];
        for (const int end : {0, 1}) {
            if (length < 24)
                break;
            const QPointF start = end ? line.p2() : line.p1();
            const QPointF along = (end ? line.p1() - line.p2() : line.p2() - line.p1()) / length;
            const QPointF across(-along.y(), along.x());
            const QSizeF size = PortNames::sizeOf(links.at(i)->names->text[end], m_textScale);
            // Half the size of the box as seen along and across the cable.
            const double reach = (qAbs(along.x()) * size.width() + qAbs(along.y()) * size.height()) / 2;
            const double side = (qAbs(across.x()) * size.width() + qAbs(across.y()) * size.height()) / 2 + 3;
            double best = 1e9;
            for (int step = 0; step < 6; ++step) {
                const double at = reach + 5 + step * 14;
                if (at + reach > length - 4 || (step > 0 && at > length * 0.55))
                    break;
                for (const int s : {1, -1}) {
                    // Above a level cable rather than below it.
                    const double sign = s * (across.y() > 0.05 || (qAbs(across.y()) <= 0.05 && across.x() < 0) ? -1 : 1);
                    const QPointF middle = start + along * at + across * sign * side;
                    const QRectF box(middle - QPointF(size.width(), size.height()) / 2, size);
                    const QRectF room = box.adjusted(-2, -1, 2, 1);
                    if (std::any_of(taken.cbegin(), taken.cend(), [&room](const QRectF &t) { return t.intersects(room); }))
                        continue;
                    double cost = step * 3 + (s < 0 ? 1 : 0);
                    for (int k = 0; k < lines.size(); ++k)
                        cost += k != i && crosses(lines.at(k), room) ? 25 : 0;
                    if (cost < best) {
                        best = cost;
                        place[end] = box;
                    }
                }
            }
            if (!place[end].isEmpty())
                taken << place[end];
        }
        links.at(i)->names->set(place[0], place[1], m_textScale);
    }
}

QRectF TopologyView::drawnExtent() const
{
    QRectF all;
    for (const DeviceItem *d : m_devices)
        all |= d->extent();
    for (const LinkItem *l : m_links)
        all |= l->names->box[0] | l->names->box[1];
    return all;
}

void TopologyView::zoomHasChanged()
{
    if (textScaleFor(zoom()) != m_textScale)
        layOut();
    if (!qFuzzyCompare(zoom(), m_toldZoom)) {
        m_toldZoom = zoom();
        emit zoomChanged(m_toldZoom);
    }
}

void TopologyView::setZoom(qreal wanted)
{
    const qreal factor = qBound(kMinZoom, wanted, kMaxZoom) / zoom();
    const ViewportAnchor anchor = transformationAnchor();
    setTransformationAnchor(AnchorViewCenter);
    scale(factor, factor);
    setTransformationAnchor(anchor);
    m_userZoomed = true;
    zoomHasChanged();
}

void TopologyView::setProblems(const QList<Problem> &problems, bool visible)
{
    m_severity.clear();
    m_showProblems = visible;
    for (const Problem &p : problems) {
        const int level = p.severity == Problem::Severity::Error     ? DeviceItem::ErrorBadge
                          : p.severity == Problem::Severity::Warning ? DeviceItem::WarningBadge
                                                                     : DeviceItem::NoBadge;
        for (const int id : {p.device, p.other}) {
            if (id)
                m_severity[id] = qMax(m_severity.value(id), level);
        }
    }
    for (DeviceItem *d : std::as_const(m_devices))
        d->setBadge(DeviceItem::Badge(visible ? m_severity.value(d->id()) : 0));
    for (LinkItem *l : std::as_const(m_links)) {
        if (const Link *now = m_network ? m_network->link(l->id()) : nullptr)
            l->setState(stateOf(*m_network, *now, visible));
    }
}

void TopologyView::pointOutLink(int link)
{
    if (LinkItem *old = m_links.value(m_pointedOut))
        old->setPointedOut(false);
    LinkItem *item = m_links.value(link);
    m_pointedOut = item ? link : 0;
    if (item)
        item->setPointedOut(true);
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
    if (m_devices.isEmpty())
        return {};
    pointOutLink(0);
    m_plainText = true; // the normal size of text, whatever the zoom is now
    layOut();
    const QRectF all = drawnExtent().adjusted(-30, -30, 30, 50);
    const QList<QGraphicsItem *> selected = scene()->selectedItems();
    m_rebuilding = true; // the selection is put back: nobody needs to hear of it
    scene()->clearSelection();
    constexpr qreal kScale = 2;
    QImage image((all.size() * kScale).toSize(), QImage::Format_RGB32);
    image.fill(look().sheet);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    scene()->render(&p, image.rect(), all);
    p.setFont(Theme::uiFont(26));
    p.setPen(look().muted);
    p.drawText(image.rect().adjusted(30, 0, 0, -20), Qt::AlignLeft | Qt::AlignBottom, QStringLiteral("Simulated network"));
    p.end();
    for (QGraphicsItem *i : selected)
        i->setSelected(true);
    m_rebuilding = false;
    m_plainText = false;
    layOut();
    return image;
}

void TopologyView::drawBackground(QPainter *painter, const QRectF &rect)
{
    const Theme::Palette &c = look();
    painter->fillRect(rect, c.sheet);
    // The fine lines go when zoomed out, so the grid never turns into a grey veil.
    for (const auto &[step, strength] : {std::pair{kGrid, 0.32}, std::pair{5 * kGrid, 0.75}}) {
        if (step == kGrid && painter->worldTransform().m11() < 0.65)
            continue;
        QList<QLineF> lines;
        for (double x = std::floor(rect.left() / step) * step; x <= rect.right(); x += step)
            lines << QLineF(x, rect.top(), x, rect.bottom());
        for (double y = std::floor(rect.top() / step) * step; y <= rect.bottom(); y += step)
            lines << QLineF(rect.left(), y, rect.right(), y);
        painter->setPen(QPen(mixed(c.sheet, c.ruleSoft, strength), 0));
        painter->drawLines(lines);
    }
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
    pointOutLink(0);
    emit selectionChanged();
}

void TopologyView::selectLink(int id)
{
    m_rebuilding = true;
    scene()->clearSelection();
    if (LinkItem *l = m_links.value(id))
        l->setSelected(true);
    m_rebuilding = false;
    pointOutLink(0);
    emit selectionChanged();
}

void TopologyView::fitAll()
{
    m_userZoomed = false;
    qreal factor = 1;
    QRectF all;
    // Twice: the size of the text depends on the zoom, and the zoom on the size of the text.
    for (int round = 0; round < 2; ++round) {
        setTransform(QTransform::fromScale(factor, factor));
        layOut();
        all = drawnExtent();
        if (all.isEmpty())
            break;
        // Room for the caption above, and the same below so that the drawing is in the middle.
        const QSizeF room = viewport()->size() - QSize(48, 64);
        factor = qBound(0.15, qMin(room.width() / all.width(), room.height() / all.height()), kFitZoom);
    }
    setTransform(QTransform::fromScale(factor, factor));
    centerOn(all.isEmpty() ? QPointF(0, 0) : all.center());
    zoomHasChanged();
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

void TopologyView::setConnectMode(bool on) { setTool(on ? Tool::Connect : Tool::Select); }

void TopologyView::setTool(Tool tool)
{
    m_tool = tool;
    if (m_oneCable)
        finishCable(0);
    setConnectSource(0);
    setDragMode(tool == Tool::Select ? RubberBandDrag : NoDrag);
    viewport()->setCursor(canvasCursor());
    for (DeviceItem *d : std::as_const(m_devices))
        d->setCursor(deviceCursor());
}

Qt::CursorShape TopologyView::canvasCursor() const
{
    return m_tool == Tool::Connect || m_oneCable ? Qt::CrossCursor : m_tool == Tool::Move ? Qt::OpenHandCursor : Qt::ArrowCursor;
}

Qt::CursorShape TopologyView::deviceCursor() const
{
    return m_tool == Tool::Connect ? Qt::CrossCursor : m_tool == Tool::Move ? Qt::SizeAllCursor : Qt::OpenHandCursor;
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
        m_rubber = scene()->addLine(QLineF(d->pos(), d->pos()), QPen(look().accent, 1.75, Qt::DashLine));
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
    viewport()->setCursor(canvasCursor());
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
    if (event->button() == Qt::MiddleButton || (m_tool == Tool::Move && !m_oneCable && event->button() == Qt::LeftButton && !deviceAt(at))) {
        m_panning = event->button(); // the paper is moved, not a device
        m_panAt = at;
        viewport()->setCursor(Qt::ClosedHandCursor);
        return;
    }
    pointOutLink(0);
    if (m_oneCable) {
        finishCable(event->button() == Qt::LeftButton ? deviceAt(at) : 0);
        return;
    }
    if (event->button() == Qt::RightButton)
        return; // contextMenuEvent follows; the selection must not change before it
    if (!connectMode() && event->button() == Qt::LeftButton) {
        if (const int id = handleAt(at)) {
            m_pulledAt = at;
            pullCable(id);
            return;
        }
    }
    if (!connectMode() || event->button() != Qt::LeftButton) {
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
    if (m_panning != Qt::NoButton) {
        const QPoint at = event->position().toPoint();
        const QPoint by = at - std::exchange(m_panAt, at);
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - by.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - by.y());
        m_userZoomed = true; // a place chosen by hand stays
        return;
    }
    if (m_rubber) {
        setConnectTarget(deviceAt(event->position().toPoint()));
        const QPointF to = mapToScene(event->position().toPoint());
        const DeviceItem *from = m_devices.value(m_connectFrom);
        m_rubber->setLine(QLineF(leaves(QLineF(from->pos(), to), from->ground()), to));
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void TopologyView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_panning != Qt::NoButton) {
        if (event->button() == m_panning) {
            m_panning = Qt::NoButton;
            viewport()->setCursor(canvasCursor());
        }
        return;
    }
    if (m_oneCable) {
        const QPoint at = event->position().toPoint();
        if ((at - m_pulledAt).manhattanLength() < QApplication::startDragDistance())
            emit cableHanging(); // only clicked: the next click says where it goes
        else
            finishCable(deviceAt(at));
        return;
    }
    if (connectMode()) {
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
    const int id = connectMode() || m_oneCable || event->button() != Qt::LeftButton || handleAt(at) ? 0 : deviceAt(at);
    if (id)
        emit editRequested(id);
    else
        mousePressEvent(event); // two quick clicks are still two clicks
}

void TopologyView::contextMenuEvent(QContextMenuEvent *event)
{
    event->accept();
    if (connectMode() || m_oneCable)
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
        if (connectMode()) {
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
        if (connectMode() && selectedDevice()) {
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
    event->accept();
    if (!(event->modifiers() & Qt::ControlModifier)) {
        QPoint by = event->pixelDelta().isNull() ? event->angleDelta() / 2 : event->pixelDelta();
        if (event->modifiers() & Qt::ShiftModifier && by.x() == 0)
            by = {by.y(), 0};
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - by.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - by.y());
        m_userZoomed = true;
        return;
    }
    if (event->angleDelta().y() == 0)
        return;
    const qreal to = qBound(kMinZoom, zoom() * std::pow(1.15, event->angleDelta().y() / 120.0), kMaxZoom);
    const qreal factor = to / zoom();
    scale(factor, factor); // around the mouse
    m_userZoomed = true;
    zoomHasChanged();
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
    const Theme::Palette &c = look();
    painter->setFont(Theme::uiFont(12));
    painter->setPen(c.muted);
    painter->drawText(viewport()->rect().adjusted(10, 8, -10, -8), Qt::AlignLeft | Qt::AlignTop,
                      QStringLiteral("Simulated — not your real network"));
    if (m_network && m_network->devices().isEmpty()) {
        painter->setFont(Theme::uiFont(15));
        painter->setPen(c.ink2);
        painter->drawText(viewport()->rect().adjusted(30, 30, -30, -30), Qt::AlignCenter | Qt::TextWordWrap,
                          QStringLiteral("Add a device from the strip on the left, or drag one here.\nExamples are in the menu at the top right."));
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
    const Hop hop = step.hops.at(index);
    if (!m_links.contains(hop.link))
        return;
    const auto place = [this, hop](qreal t) {
        const LinkItem *cable = m_links.value(hop.link);
        if (cable && m_packet)
            m_packet->setPos(cable->line().pointAt(cable->link().a == hop.from ? t : 1 - t));
    };
    m_animation->setDuration(kHopMs);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [place](const QVariant &v) { place(v.toReal()); });
    connect(m_animation, &QVariantAnimation::finished, this,
            [this, step, index, run = m_run] {
                if (run == m_run) // not stopped or replaced meanwhile
                    runHop(step, index + 1);
            }, Qt::QueuedConnection);
    place(0);
    m_animation->start();
}

} // namespace Topo
