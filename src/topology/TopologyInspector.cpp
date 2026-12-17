#include "topology/TopologyInspector.h"

#include "topology/TopologyView.h"
#include "ui/Theme.h"
#include "widgets/ToggleSwitch.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace Topo {

namespace {

constexpr int kLabelWidth = 96;
constexpr int kFieldHeight = 28;
constexpr int kNarrow = 250; // below this the labels go above their fields

void setRule(QWidget *w, const char *name, const QVariant &value)
{
    if (w->property(name) == value)
        return;
    w->setProperty(name, value);
    w->style()->unpolish(w);
    w->style()->polish(w);
}

// Reports when editing ends; Tab leaves it like any other field.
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

// One line that ends in dots when there is no room.
class ElidedLabel : public QLabel
{
public:
    using QLabel::QLabel;
    QSize minimumSizeHint() const override { return {20, QLabel::minimumSizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setPen(palette().color(foregroundRole()));
        const QRect room = contentsRect();
        p.drawText(room, Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(text(), Qt::ElideRight, room.width()));
    }
};

// Words that lead somewhere: another device or a cable.
class TextLink : public QAbstractButton
{
public:
    TextLink(const QString &text, bool mono, QWidget *parent)
        : QAbstractButton(parent)
        , m_font(mono ? Theme::monoFont(12) : Theme::uiFont(13))
    {
        setText(text);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override { return {QFontMetrics(m_font).horizontalAdvance(text()) + 3, 22}; }
    QSize minimumSizeHint() const override { return {24, 22}; }

protected:
    void enterEvent(QEnterEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }
    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::editorPalette();
        QPainter p(this);
        QFont f = m_font;
        f.setUnderline(underMouse() || hasFocus());
        p.setFont(f);
        p.setPen(isDown() ? c.accentPressed : underMouse() ? c.accentHover : c.accent);
        p.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f).elidedText(text(), Qt::ElideRight, width()));
    }

private:
    QFont m_font;
};

// The state of a port: a filled dot, a ring or a dash, and the word.
class PortState : public QWidget
{
public:
    enum State { Free, Off, Up };
    explicit PortState(QWidget *parent)
        : QWidget(parent)
    {
        setFixedSize(44, 22);
    }
    void set(State state)
    {
        m_state = state;
        setAccessibleName(word());
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme::Palette &c = Theme::editorPalette();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor colour = m_state == Up ? c.ok : m_state == Off ? c.failed : c.muted;
        const QPointF at(4.5, height() / 2.0);
        p.setPen(QPen(colour, 1.5));
        if (m_state == Free) {
            p.drawLine(at - QPointF(3, 0), at + QPointF(3, 0));
        } else {
            p.setBrush(m_state == Up ? QBrush(colour) : QBrush(Qt::NoBrush));
            p.drawEllipse(at, 3, 3);
        }
        p.setPen(m_state == Free ? c.muted : c.ink2);
        p.setFont(Theme::uiFont(12));
        p.drawText(rect().adjusted(14, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, word());
    }

private:
    QString word() const { return m_state == Up ? QStringLiteral("Up") : m_state == Off ? QStringLiteral("Off") : QStringLiteral("Free"); }
    State m_state = Free;
};

class Symbol : public QWidget
{
public:
    explicit Symbol(QWidget *parent)
        : QWidget(parent)
    {
        setFixedSize(36, 27);
    }
    void set(DeviceType type)
    {
        m_type = type;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        paintDeviceSymbol(&p, m_type, QRectF(0.5, 0.5, 35, 26));
    }

private:
    DeviceType m_type = DeviceType::Pc;
};

// A label and what belongs to it: side by side, or one above the other when it is narrow.
class FieldRow : public QWidget
{
public:
    FieldRow(const QString &label, QWidget *field, QWidget *parent)
        : QWidget(parent)
        , m_box(new QBoxLayout(QBoxLayout::LeftToRight, this))
        , m_label(new QLabel(label, this))
    {
        m_box->setContentsMargins(0, 0, 0, 0);
        m_label->setObjectName(QStringLiteral("inspectorLabel"));
        m_label->setBuddy(field);
        m_box->addWidget(m_label);
        m_box->addWidget(field, 1);
        setNarrow(false);
    }
    void setNarrow(bool narrow)
    {
        m_box->setDirection(narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        m_box->setSpacing(narrow ? 1 : 8);
        m_label->setMinimumWidth(narrow ? 0 : kLabelWidth);
        m_label->setMaximumWidth(narrow ? QWIDGETSIZE_MAX : kLabelWidth);
        updateGeometry();
    }

private:
    QBoxLayout *m_box;
    QLabel *m_label;
};

QString address(const std::optional<Ip> &ip) { return ip ? ipText(*ip) : QString(); }

// Reads an address into target; an empty text clears it.
QString readAddress(const QString &text, std::optional<Ip> &target)
{
    if (text.isEmpty()) {
        target.reset();
        return {};
    }
    const auto ip = parseIp(text);
    if (!ip)
        return QStringLiteral("“%1” is not an IPv4 address like 192.168.1.10.").arg(text.left(40));
    target = ip;
    return {};
}

QString plural(int n, const char *one, const char *many) { return QStringLiteral("%1 %2").arg(n).arg(QLatin1String(n == 1 ? one : many)); }

QString typesText(const Network &net)
{
    QStringList parts;
    for (const auto &[type, one, many] : {std::tuple{DeviceType::Pc, "PC", "PCs"}, std::tuple{DeviceType::Laptop, "laptop", "laptops"},
                                          std::tuple{DeviceType::Server, "server", "servers"}, std::tuple{DeviceType::Switch, "switch", "switches"},
                                          std::tuple{DeviceType::Router, "router", "routers"}}) {
        int n = 0;
        for (const Device &d : net.devices())
            n += d.type == type;
        if (n)
            parts << plural(n, one, many);
    }
    return parts.join(QStringLiteral(", "));
}

} // namespace

// ---- One build of the fields ----------------------------------------------------------------

struct TopologyInspector::Parts
{
    struct Field
    {
        QPointer<QLineEdit> edit;
        QPointer<QLabel> error;
        QString last; // the value that is really set
    };
    using Fields = std::shared_ptr<QList<Field>>;

    QWidget *panel;
    QVBoxLayout *layout;
    bool first = true;
    Fields fields = std::make_shared<QList<Field>>();

    void section(const QString &title)
    {
        if (!first) {
            layout->addSpacing(8);
            auto *line = new QFrame(panel);
            line->setObjectName(QStringLiteral("inspectorLine"));
            line->setFixedHeight(1);
            layout->addWidget(line);
            layout->addSpacing(6);
        }
        first = false;
        auto *head = new QLabel(title, panel);
        head->setIndent(0);
        head->setObjectName(QStringLiteral("inspectorSection"));
        layout->addWidget(head);
    }
    QLabel *text(const QString &words, const char *name = "inspectorNote")
    {
        auto *l = new QLabel(words, panel);
        l->setObjectName(QLatin1String(name));
        l->setIndent(0);
        l->setWordWrap(true);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(l);
        return l;
    }
    QLabel *value(const QString &label, const QString &words, bool mono = false)
    {
        auto *l = new QLabel(words, panel);
        l->setObjectName(mono ? QStringLiteral("inspectorMono") : QStringLiteral("inspectorValue"));
        l->setWordWrap(!mono);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        l->setMinimumHeight(22);
        l->setAccessibleName(label);
        layout->addWidget(new FieldRow(label, l, panel));
        return l;
    }
    QLabel *errorLabel()
    {
        auto *l = text({}, "validationText");
        l->hide();
        return l;
    }
    // Hides every message and puts rejected texts back to what is really set.
    static void settle(const Fields &fields, qsizetype except = -1)
    {
        for (qsizetype i = 0; i < fields->size(); ++i) {
            const Field &f = fields->at(i);
            if (f.error)
                f.error->hide();
            if (f.edit && i != except && f.edit->property("wrong").toBool()) {
                f.edit->setText(f.last);
                setRule(f.edit, "wrong", false);
            }
        }
    }
};

TopologyInspector::TopologyInspector(InspectorHost *host, QWidget *parent)
    : QWidget(parent)
    , m_host(host)
{
    setObjectName(QStringLiteral("topologyInspector"));
    setAttribute(Qt::WA_StyledBackground);
    setAccessibleName(QStringLiteral("Settings of the selected device or cable"));
    setMinimumWidth(220);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 0, 0, 0); // the line at the left edge
    layout->setSpacing(0);

    auto *header = new QWidget(this);
    header->setObjectName(QStringLiteral("inspectorHeader"));
    header->setAttribute(Qt::WA_StyledBackground);
    header->setFixedHeight(50);
    auto *row = new QHBoxLayout(header);
    row->setContentsMargins(14, 0, 8, 0);
    row->setSpacing(10);
    m_symbol = new Symbol(header);
    row->addWidget(m_symbol);
    auto *words = new QVBoxLayout;
    words->setSpacing(0);
    m_title = new ElidedLabel(header);
    m_title->setObjectName(QStringLiteral("inspectorTitle"));
    m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_kind = new ElidedLabel(header);
    m_kind->setObjectName(QStringLiteral("inspectorKind"));
    m_kind->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    words->addStretch(1);
    words->addWidget(m_title);
    words->addWidget(m_kind);
    words->addStretch(1);
    row->addLayout(words, 1);
    auto *collapse = new QPushButton(header);
    collapse->setObjectName(QStringLiteral("iconButton"));
    collapse->setIcon(Theme::editorIcon(QStringLiteral("topo-collapse-right"), &Theme::Palette::ink2));
    collapse->setIconSize({16, 16});
    collapse->setAccessibleName(QStringLiteral("Hide the inspector"));
    collapse->setToolTip(QStringLiteral("Hide the inspector"));
    connect(collapse, &QPushButton::clicked, this, &TopologyInspector::collapseRequested);
    row->addWidget(collapse);
    layout->addWidget(header);

    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("inspectorScroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(m_scroll, 1);
    show({}, 0);
}

TopologyInspector::~TopologyInspector()
{
    dropContent(); // fields can still report "focus lost" while they are destroyed
}

// The sender of the signal that brought us here may be one of the old fields, so they
// live until the event loop runs again; but nobody finds or hears them any more.
void TopologyInspector::dropContent()
{
    m_live.clear();
    QWidget *old = m_scroll->takeWidget();
    m_content = nullptr;
    if (!old)
        return;
    for (QObject *child : old->findChildren<QObject *>())
        child->blockSignals(true);
    for (QPlainTextEdit *edit : old->findChildren<QPlainTextEdit *>(QStringLiteral("routes")))
        static_cast<RoutesEdit *>(edit)->finished = nullptr;
    old->hide();
    old->setParent(nullptr);
    old->deleteLater();
}

void TopologyInspector::show(const QList<int> &devices, int link)
{
    const bool same = devices == m_devices && link == m_link && m_content;
    m_devices = devices;
    m_link = link;

    // A rebuild of the same thing keeps the cursor and the scroll position.
    QString focused;
    int cursor = 0;
    const int scrolled = same ? m_scroll->verticalScrollBar()->value() : 0;
    if (QWidget *w = same ? focusWidget() : nullptr; w && w->hasFocus() && m_content->isAncestorOf(w)) {
        focused = w->objectName();
        if (const auto *edit = qobject_cast<QLineEdit *>(w))
            cursor = edit->cursorPosition();
    }

    dropContent();
    m_content = new QWidget;
    m_content->setObjectName(QStringLiteral("inspectorContent"));
    auto *layout = new QVBoxLayout(m_content);
    layout->setContentsMargins(14, 10, 14, 14);
    layout->setSpacing(6);
    Parts parts{m_content, layout};
    const Network &net = m_host->network();
    QList<int> known;
    for (const int id : std::as_const(m_devices)) {
        if (net.device(id))
            known << id;
    }
    if (known.size() > 1)
        fillSeveral(parts);
    else if (const Device *d = known.isEmpty() ? nullptr : net.device(known.first()))
        fillDevice(parts, *d);
    else if (const Link *l = net.link(link))
        fillLink(parts, *l);
    else
        fillOverview(parts);
    layout->addStretch(1);
    updateNarrow();
    m_scroll->setWidget(m_content);

    if (auto *w = focused.isEmpty() ? nullptr : m_content->findChild<QWidget *>(focused)) {
        w->setFocus(Qt::OtherFocusReason);
        if (auto *edit = qobject_cast<QLineEdit *>(w))
            edit->setCursorPosition(cursor);
    }
    if (scrolled) {
        layout->activate();
        m_scroll->verticalScrollBar()->setValue(scrolled);
    }
}

void TopologyInspector::refresh() { show(QList<int>(m_devices), m_link); }

void TopologyInspector::focusName()
{
    if (auto *name = m_content->findChild<QLineEdit *>(QStringLiteral("deviceName"))) {
        m_scroll->ensureWidgetVisible(name);
        name->setFocus(Qt::OtherFocusReason);
        name->selectAll();
    }
}

void TopologyInspector::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if ((width() < kNarrow) != m_narrow)
        updateNarrow();
}

void TopologyInspector::updateNarrow()
{
    m_narrow = width() < kNarrow;
    for (QObject *o : m_content->children()) {
        if (auto *row = dynamic_cast<FieldRow *>(o))
            row->setNarrow(m_narrow);
    }
    if (QLayout *layout = m_content->layout())
        layout->invalidate();
    m_content->updateGeometry(); // the scroll area asks again how high it is
}

void TopologyInspector::setHeader(const Device *device, const QString &title, const QString &kind)
{
    m_symbol->setVisible(device != nullptr);
    if (device)
        static_cast<Symbol *>(m_symbol)->set(device->type);
    m_title->setText(title);
    m_title->setToolTip(title.size() > 18 ? title : QString());
    m_kind->setText(kind);
    m_title->update();
}

QString TopologyInspector::edit(const std::function<QString(Network &)> &change)
{
    const QPointer<QWidget> here = m_content;
    const QString problem = m_host->edit(change);
    if (here && here == m_content && problem.isEmpty())
        updateLive();
    return problem;
}

void TopologyInspector::updateLive()
{
    const QList<std::function<void()>> all = m_live;
    for (const auto &line : all)
        line();
}

// ---- Device -----------------------------------------------------------------------------------

// Name, state and the other end of one port; routers and computers also get a sentence.
void TopologyInspector::portRow(Parts &parts, int device, int port, bool withSentence)
{
    auto *line = new QWidget(parts.panel);
    auto *row = new QHBoxLayout(line);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);
    const Device *d = m_host->network().device(device);
    auto *name = new QLabel(d->ports.at(port).name, line);
    name->setObjectName(QStringLiteral("inspectorPort"));
    name->setFixedWidth(34);
    auto *state = new PortState(line);
    row->addWidget(name);
    row->addWidget(state);
    const Link *l = m_host->network().linkAt(device, port);
    const Device *o = l ? m_host->network().device(l->other(device)) : nullptr;
    if (o) {
        const int other = o->id, cable = l->id;
        auto *to = new TextLink(o->name, false, line);
        to->setToolTip(QStringLiteral("Select %1").arg(o->name));
        connect(to, &QAbstractButton::clicked, this, [this, other] { emit deviceChosen(other); });
        auto *at = new TextLink(o->ports.at(l->portOf(other)).name, true, line);
        at->setToolTip(QStringLiteral("Select the cable"));
        at->setAccessibleName(QStringLiteral("Cable at %1 of %2").arg(at->text(), o->name));
        connect(at, &QAbstractButton::clicked, this, [this, cable] { emit linkChosen(cable); });
        row->addWidget(to);
        row->addWidget(at);
    } else {
        auto *none = new QLabel(QStringLiteral("not connected"), line);
        none->setObjectName(QStringLiteral("inspectorNote"));
        row->addWidget(none);
    }
    row->addStretch(1);
    parts.layout->addWidget(line);

    QLabel *sentence = withSentence ? parts.value(QStringLiteral("Link"), {}) : nullptr;
    const auto update = [this, state, sentence, device, port] {
        const Link *now = m_host->network().linkAt(device, port);
        const Device *far = now ? m_host->network().device(now->other(device)) : nullptr;
        state->set(!now ? PortState::Free : now->up ? PortState::Up : PortState::Off);
        if (sentence)
            sentence->setText(!far      ? QStringLiteral("No cable plugged in")
                              : now->up ? QStringLiteral("Cable to %1 works").arg(far->name)
                                        : QStringLiteral("Cable to %1 is off").arg(far->name));
    };
    update();
    m_live << update;
}

void TopologyInspector::fillDevice(Parts &parts, const Device &d)
{
    QWidget *panel = parts.panel;
    QVBoxLayout *layout = parts.layout;
    const int id = d.id;
    const Parts::Fields fields = parts.fields;

    const auto header = [this, id] {
        if (const Device *now = m_host->network().device(id))
            setHeader(now, now->name, typeName(now->type));
    };
    header();
    m_live << header;

    // What is wrong with this device, above everything else.
    auto *wrong = new QWidget(panel);
    auto *wrongLayout = new QVBoxLayout(wrong);
    wrongLayout->setContentsMargins(0, 0, 0, 6);
    wrongLayout->setSpacing(4);
    layout->addWidget(wrong);
    const auto problems = [this, wrong, wrongLayout, id] {
        for (QLabel *old : wrong->findChildren<QLabel *>(Qt::FindDirectChildrenOnly)) {
            wrongLayout->removeWidget(old);
            old->setParent(nullptr);
            old->deleteLater();
        }
        int shown = 0;
        if (!m_host->inChallenge()) {
            for (const Problem &p : Simulator::check(m_host->network())) {
                if (p.device != id && p.other != id)
                    continue;
                auto *l = new QLabel(p.text, wrong);
                l->setObjectName(QStringLiteral("inspectorProblem"));
                l->setProperty("severity", p.severity == Problem::Severity::Error     ? QStringLiteral("error")
                                           : p.severity == Problem::Severity::Warning ? QStringLiteral("warning")
                                                                                      : QStringLiteral("note"));
                l->setWordWrap(true);
                l->setTextInteractionFlags(Qt::TextSelectableByMouse);
                wrongLayout->addWidget(l);
                l->show();
                ++shown;
            }
        }
        wrong->setVisible(shown > 0);
    };
    problems();
    m_live << problems;

    // One labelled field. apply() returns a problem, or empty when the value was taken.
    const auto field = [&](const QString &label, const QString &value, const QString &name, const QString &hint, bool mono,
                           const std::function<QString(Network &, const QString &)> &apply) {
        auto *edit = new QLineEdit(value, panel);
        edit->setObjectName(name);
        edit->setPlaceholderText(hint);
        edit->setAccessibleName(label);
        edit->setProperty("density", QStringLiteral("compact"));
        edit->setProperty("mono", mono);
        edit->setFixedHeight(kFieldHeight);
        layout->addWidget(new FieldRow(label, edit, panel));
        QLabel *error = parts.errorLabel();
        fields->append({edit, error, value});
        const qsizetype index = fields->size() - 1;
        connect(edit, &QLineEdit::editingFinished, this, [this, edit, error, apply, id, fields, index] {
            const QString text = edit->text().trimmed();
            if (!m_host->network().device(id))
                return;
            if (text == fields->at(index).last) {
                if (edit->property("wrong").toBool()) { // typed back by hand
                    error->hide();
                    setRule(edit, "wrong", false);
                }
                return;
            }
            const QPointer<QWidget> here = m_content;
            const QString problem = this->edit([&](Network &net) { return apply(net, text); });
            if (!here || here != m_content)
                return; // the page has rebuilt the panel meanwhile
            Parts::settle(fields, index);
            error->setText(problem);
            error->setVisible(!problem.isEmpty());
            setRule(edit, "wrong", !problem.isEmpty());
            if (problem.isEmpty())
                (*fields)[index].last = text;
        });
    };
    const auto portFields = [&](int port, const QString &suffix) {
        field(QStringLiteral("IP address"), address(d.ports.at(port).ip), QStringLiteral("ip%1").arg(suffix), QStringLiteral("not set"), true,
              [id, port](Network &net, const QString &t) { return readAddress(t, net.device(id)->ports[port].ip); });
        field(QStringLiteral("Subnet mask"), maskText(d.ports.at(port).prefix), QStringLiteral("mask%1").arg(suffix),
              QStringLiteral("255.255.255.0 or /24"), true, [id, port](Network &net, const QString &t) {
                  const auto prefix = parseMask(t);
                  if (!prefix)
                      return QStringLiteral("“%1” is not a subnet mask. Use 255.255.255.0 or /24.").arg(t.left(40));
                  net.device(id)->ports[port].prefix = *prefix;
                  return QString();
              });
    };

    parts.section(QStringLiteral("General"));
    field(QStringLiteral("Name"), d.name, QStringLiteral("deviceName"), {}, false,
          [id](Network &net, const QString &t) { return net.rename(id, t); });
    parts.value(QStringLiteral("Type"), typeName(d.type));
    if (d.isHost()) {
        portFields(0, {});
        field(QStringLiteral("Default gateway"), address(d.gateway), QStringLiteral("gateway"), QStringLiteral("not set"), true,
              [id](Network &net, const QString &t) { return readAddress(t, net.device(id)->gateway); });
        field(QStringLiteral("DNS server"), address(d.dns), QStringLiteral("dns"), QStringLiteral("not set"), true,
              [id](Network &net, const QString &t) { return readAddress(t, net.device(id)->dns); });
        parts.value(QStringLiteral("MAC address"), d.ports.first().mac, true);
    }

    parts.section(QStringLiteral("Interfaces"));
    if (d.type == DeviceType::Router) {
        for (int p = 0; p < d.ports.size(); ++p) {
            if (p)
                layout->addSpacing(10);
            portRow(parts, id, p, true);
            portFields(p, QString::number(p));
            parts.value(QStringLiteral("MAC address"), d.ports.at(p).mac, true);
        }
    } else if (d.type == DeviceType::Switch) {
        int used = 0;
        for (const Link &l : m_host->network().links())
            used += l.touches(id);
        parts.text(QStringLiteral("%1 of %2 ports in use.").arg(used).arg(d.ports.size()));
        auto *ports = new QWidget(panel); // closer together than fields
        auto *list = new QVBoxLayout(ports);
        list->setContentsMargins(0, 0, 0, 0);
        list->setSpacing(0);
        layout->addWidget(ports);
        Parts inner{ports, list};
        for (int p = 0; p < d.ports.size(); ++p)
            portRow(inner, id, p, false);
    } else {
        for (int p = 0; p < d.ports.size(); ++p)
            portRow(parts, id, p, true);
    }

    if (d.type == DeviceType::Router) {
        parts.section(QStringLiteral("Static routes"));
        auto *routes = new RoutesEdit(routesText(d.routes), panel);
        routes->setObjectName(QStringLiteral("routes"));
        routes->setAccessibleName(QStringLiteral("Static routes, one per line"));
        routes->setPlaceholderText(QStringLiteral("10.0.2.0/24 via 10.0.1.2\ndefault via 10.0.1.1"));
        routes->setFont(Theme::monoFont(12));
        routes->setTabChangesFocus(true);
        routes->setLineWrapMode(QPlainTextEdit::NoWrap);
        routes->setFixedHeight(76);
        layout->addWidget(routes);
        QLabel *error = parts.errorLabel();
        fields->append({nullptr, error, {}});
        routes->finished = [this, routes, error, id, fields] {
            const Device *now = m_host->network().device(id);
            if (!now)
                return;
            QString problem;
            const auto parsed = parseRoutes(routes->toPlainText(), &problem);
            if (parsed && routesText(*parsed) == routesText(now->routes)) {
                error->hide();
                return;
            }
            const QPointer<QWidget> here = m_content;
            if (parsed) {
                edit([&](Network &net) {
                    net.device(id)->routes = *parsed;
                    return QString();
                });
            }
            if (!here || here != m_content)
                return;
            Parts::settle(fields);
            error->setText(problem);
            error->setVisible(!parsed);
        };
        parts.text(QStringLiteral("The networks of its own ports need no route."));
    } else if (d.type == DeviceType::Switch) {
        parts.section(QStringLiteral("MAC table"));
        const QString empty = QStringLiteral("Empty. It fills when devices send.");
        QStringList lines;
        const QMap<QString, int> table = m_host->simulator().macTable(id);
        for (auto it = table.cbegin(); it != table.cend(); ++it)
            lines << QStringLiteral("%1  %2").arg(it.key(), d.ports.at(it.value()).name);
        QLabel *mac = parts.text(lines.isEmpty() ? empty : lines.join(QLatin1Char('\n')), lines.isEmpty() ? "inspectorNote" : "inspectorMono");
        mac->setProperty("role", QStringLiteral("macTable"));
        m_live << [this, mac, id, empty] { // a change makes the switch forget
            if (m_host->simulator().macTable(id).isEmpty())
                mac->setText(empty);
        };
        parts.text(QStringLiteral("A switch passes frames on by MAC address. It needs no IP address."));
    }

    parts.section(QStringLiteral("Settings"));
    if (d.type == DeviceType::Server) {
        auto *dns = new ToggleSwitch(QStringLiteral("Runs a DNS service"), panel);
        dns->setObjectName(QStringLiteral("dnsService"));
        dns->setToolTip(QStringLiteral("Answers with the address of any device in this workspace, by its name"));
        dns->setChecked(d.dnsServer);
        layout->addWidget(dns);
        connect(dns, &QCheckBox::toggled, this, [this, id](bool on) {
            if (!m_host->network().device(id))
                return;
            edit([&](Network &net) {
                net.device(id)->dnsServer = on;
                return QString();
            });
        });
    }
    addDelete(parts, QStringLiteral("Delete %1").arg(d.type == DeviceType::Pc ? typeName(d.type) : typeName(d.type).toLower()));
}

void TopologyInspector::addDelete(Parts &parts, const QString &text)
{
    auto *remove = new QPushButton(Theme::editorIcon(QStringLiteral("topo-delete"), &Theme::Palette::failed), text, parts.panel);
    remove->setObjectName(QStringLiteral("deleteItem"));
    remove->setIconSize({16, 16});
    connect(remove, &QPushButton::clicked, this, &TopologyInspector::deleteRequested);
    parts.layout->addWidget(remove, 0, Qt::AlignLeft);
}

// ---- Cable -------------------------------------------------------------------------------------

void TopologyInspector::fillLink(Parts &parts, const Link &l)
{
    QWidget *panel = parts.panel;
    const Network &net = m_host->network();
    const int id = l.id;
    setHeader(nullptr, QStringLiteral("%1 – %2").arg(net.device(l.a)->name, net.device(l.b)->name), QStringLiteral("Cable"));

    const Interface &a = net.device(l.a)->ports.at(l.portA), &b = net.device(l.b)->ports.at(l.portB);
    if (!m_host->inChallenge() && a.ip && b.ip && networkText(*a.ip, a.prefix) != networkText(*b.ip, b.prefix)) {
        parts.text(QStringLiteral("The two ends are in different networks, so they cannot reach each other directly."), "inspectorProblem")
            ->setProperty("severity", QStringLiteral("warning"));
        parts.layout->addSpacing(4);
    }

    parts.section(QStringLiteral("General"));
    QLabel *status = parts.value(QStringLiteral("Status"), {});
    auto *up = new ToggleSwitch(QStringLiteral("Switched on"), panel);
    up->setObjectName(QStringLiteral("linkUp"));
    up->setChecked(l.up);
    up->setToolTip(QStringLiteral("Switch a cable off to see how the network copes without it"));
    parts.layout->addWidget(up);
    connect(up, &QCheckBox::toggled, this, [this, id](bool on) {
        edit([&](Network &n) {
            n.setLinkUp(id, on);
            return QString();
        });
    });
    const auto state = [this, status, id] {
        const Link *now = m_host->network().link(id);
        const bool works = now && now->up;
        status->setText(works ? QStringLiteral("Up, data can pass") : QStringLiteral("Off, nothing passes"));
        setRule(status, "state", works ? QStringLiteral("up") : QStringLiteral("off"));
    };
    state();
    m_live << state;

    for (const bool first : {true, false}) {
        const int device = first ? l.a : l.b;
        const Device *d = net.device(device);
        const Interface &i = first ? a : b;
        parts.section(first ? QStringLiteral("One end") : QStringLiteral("Other end"));
        auto *line = new QWidget(panel);
        auto *row = new QHBoxLayout(line);
        row->setContentsMargins(0, 0, 0, 0);
        auto *to = new TextLink(d->name, false, line);
        to->setToolTip(QStringLiteral("Select %1").arg(d->name));
        connect(to, &QAbstractButton::clicked, this, [this, device] { emit deviceChosen(device); });
        row->addWidget(to);
        row->addStretch(1);
        parts.layout->addWidget(new FieldRow(QStringLiteral("Device"), line, panel));
        parts.value(QStringLiteral("Port"), i.name, true);
        if (d->type == DeviceType::Switch) {
            parts.value(QStringLiteral("IP address"), QStringLiteral("a switch needs none"));
        } else {
            parts.value(QStringLiteral("IP address"), i.ip ? ipText(*i.ip) : QStringLiteral("not set"), i.ip.has_value());
            if (i.ip)
                parts.value(QStringLiteral("Network"), networkText(*i.ip, i.prefix), true);
        }
    }

    parts.section(QStringLiteral("Settings"));
    addDelete(parts, QStringLiteral("Delete cable"));
}

// ---- Several devices, or nothing -----------------------------------------------------------------

void TopologyInspector::fillSeveral(Parts &parts)
{
    const int n = int(m_devices.size());
    setHeader(nullptr, QStringLiteral("%1 devices selected").arg(n), QStringLiteral("Drag one of them to move all"));
    parts.section(QStringLiteral("Devices"));
    for (const int id : std::as_const(m_devices)) {
        const Device *d = m_host->network().device(id);
        if (!d)
            continue;
        auto *line = new QWidget(parts.panel);
        auto *row = new QHBoxLayout(line);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(8);
        auto *to = new TextLink(d->name, false, line);
        to->setToolTip(QStringLiteral("Select only %1").arg(d->name));
        connect(to, &QAbstractButton::clicked, this, [this, id] { emit deviceChosen(id); });
        auto *kind = new QLabel(typeName(d->type), line);
        kind->setObjectName(QStringLiteral("inspectorNote"));
        row->addWidget(to);
        row->addStretch(1);
        row->addWidget(kind);
        parts.layout->addWidget(line);
    }
    parts.section(QStringLiteral("Settings"));
    addDelete(parts, QStringLiteral("Delete %1 devices").arg(n));
}

void TopologyInspector::fillOverview(Parts &parts)
{
    const Network &net = m_host->network();
    setHeader(nullptr, QStringLiteral("Overview"), QStringLiteral("Nothing selected"));
    if (net.devices().isEmpty()) {
        parts.section(QStringLiteral("How to begin"));
        parts.text(QStringLiteral("Click a device in the strip on the left, or drag it onto the canvas."));
        parts.text(QStringLiteral("Pull a cable from the plus beside one device to another."));
        parts.text(QStringLiteral("Or open a ready-made network: Menu, then Examples."));
        return;
    }

    parts.section(QStringLiteral("Drawing"));
    parts.value(QStringLiteral("Devices"), QString::number(net.devices().size()));
    parts.value(QStringLiteral("Types"), typesText(net));
    int off = 0;
    for (const Link &l : net.links())
        off += !l.up;
    parts.value(QStringLiteral("Cables"), off ? QStringLiteral("%1, %2 switched off").arg(net.links().size()).arg(off) : QString::number(net.links().size()));
    if (!m_host->inChallenge()) {
        int errors = 0, warnings = 0, notes = 0;
        for (const Problem &p : Simulator::check(net))
            ++(p.severity == Problem::Severity::Error ? errors : p.severity == Problem::Severity::Warning ? warnings : notes);
        QStringList found;
        if (errors)
            found << plural(errors, "error", "errors");
        if (warnings)
            found << QStringLiteral("%1 to check").arg(warnings);
        if (notes)
            found << plural(notes, "note", "notes");
        parts.value(QStringLiteral("Problems"), found.isEmpty() ? QStringLiteral("none found") : found.join(QStringLiteral(", ")))
            ->setProperty("state", errors ? QStringLiteral("off") : warnings ? QStringLiteral("check") : QString());
    }

    QMap<QPair<Ip, int>, QSet<int>> networks; // ordered by address
    for (const Device &d : net.devices()) {
        for (const Interface &i : d.ports) {
            if (i.usable())
                networks[{*i.ip & maskOf(i.prefix), i.prefix}].insert(d.id);
        }
    }
    parts.section(QStringLiteral("Networks in use"));
    if (networks.isEmpty())
        parts.text(QStringLiteral("None yet. Give a device an IP address."));
    for (auto it = networks.cbegin(); it != networks.cend(); ++it) {
        auto *line = new QWidget(parts.panel);
        auto *row = new QHBoxLayout(line);
        row->setContentsMargins(0, 0, 0, 0);
        auto *where = new QLabel(networkText(it.key().first, it.key().second), line);
        where->setObjectName(QStringLiteral("inspectorMono"));
        where->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto *count = new QLabel(plural(int(it.value().size()), "device", "devices"), line);
        count->setObjectName(QStringLiteral("inspectorNote"));
        row->addWidget(where);
        row->addStretch(1);
        row->addWidget(count);
        parts.layout->addWidget(line);
    }

    parts.section(QStringLiteral("Good to know"));
    for (const char *hint : {"Pull a cable from the plus beside a device.", "Double-click a device to edit it.",
                             "Drag over empty canvas to select several.", "Ctrl and the mouse wheel zoom."})
        parts.text(QLatin1String(hint));
}

} // namespace Topo
