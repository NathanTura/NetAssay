#include "widgets/SubnetPanel.h"

#include "ui/Theme.h"
#include "widgets/MonoLabel.h"
#include "widgets/ReadingWidth.h"

#include <QGridLayout>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QVBoxLayout>

// ---- Calculation ----------------------------------------------------------------------

qint64 Subnet::hosts() const
{
    const qint64 all = qint64(1) << (32 - prefix);
    return prefix >= 31 ? all : all - 2;
}

QString Subnet::kind() const
{
    const auto in = [this](const char *net, int p) { return Topo::sameNetwork(address, *Topo::parseIp(QString::fromLatin1(net)), p); };
    if (in("10.0.0.0", 8) || in("172.16.0.0", 12) || in("192.168.0.0", 16))
        return QStringLiteral("Private, not reachable from the internet");
    if (in("127.0.0.0", 8))
        return QStringLiteral("Loopback, the computer itself");
    if (in("169.254.0.0", 16))
        return QStringLiteral("Link-local, chosen when no DHCP server answers");
    if (in("100.64.0.0", 10))
        return QStringLiteral("Shared by internet providers (CGNAT)");
    if (in("192.0.2.0", 24) || in("198.51.100.0", 24) || in("203.0.113.0", 24))
        return QStringLiteral("Reserved for documentation");
    if (in("224.0.0.0", 4))
        return QStringLiteral("Multicast");
    if (in("240.0.0.0", 4) || in("0.0.0.0", 8))
        return QStringLiteral("Reserved");
    return QStringLiteral("Public");
}

std::optional<Subnet> Subnet::parse(const QString &text, QString *error)
{
    static const QRegularExpression parts(QStringLiteral("^\\s*([^\\s/]+)\\s*(?:/|\\s)?\\s*(\\S*)\\s*$"));
    const QRegularExpressionMatch m = parts.match(text);
    Subnet s;
    const auto ip = Topo::parseIp(m.captured(1));
    if (!m.hasMatch() || !ip) {
        *error = QStringLiteral("Enter an IPv4 address, for example 192.168.1.10/24.");
        return std::nullopt;
    }
    s.address = *ip;
    if (!m.captured(2).isEmpty()) {
        const auto prefix = Topo::parseMask(m.captured(2));
        if (!prefix) {
            *error = QStringLiteral("“%1” is not a subnet mask. Use /24 or 255.255.255.0.").arg(m.captured(2).left(30));
            return std::nullopt;
        }
        s.prefix = *prefix;
    }
    return s;
}

// ---- Bits ----------------------------------------------------------------------------------

BitRow::BitRow(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName(QStringLiteral("Bits of the address"));
    setToolTip(QStringLiteral("Click to move the border between network and host"));
    setCursor(Qt::PointingHandCursor);
}

void BitRow::setSubnet(const std::optional<Subnet> &subnet)
{
    m_subnet = subnet;
    if (subnet)
        setAccessibleDescription(QStringLiteral("%1 bits name the network, %2 bits the device").arg(subnet->prefix).arg(32 - subnet->prefix));
    update();
}

double BitRow::bitWidth() const { return qMin(22.0, (width() - 3 * 10.0) / 32); }
double BitRow::xOf(int bit) const { return bit * bitWidth() + (bit / 8) * 10; }

void BitRow::paintEvent(QPaintEvent *)
{
    if (!m_subnet)
        return;
    const Theme::Palette &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const double w = bitWidth();
    p.setFont(Theme::monoFont(12, QFont::DemiBold));
    for (int bit = 0; bit < 32; ++bit) {
        const bool network = bit < m_subnet->prefix;
        const QRectF box(xOf(bit) + 1, 1, w - 2, 26);
        p.setPen(network ? QPen(Qt::NoPen) : QPen(c.rule, 1));
        p.setBrush(network ? QBrush(c.accent) : QBrush(Qt::NoBrush));
        p.drawRoundedRect(box, 3, 3);
        p.setPen(network ? c.onAccent : c.ink2);
        p.drawText(box, Qt::AlignCenter, (m_subnet->address >> (31 - bit)) & 1 ? QStringLiteral("1") : QStringLiteral("0"));
    }
    p.setPen(c.muted);
    p.setFont(Theme::uiFont(12));
    for (int octet = 0; octet < 4; ++octet)
        p.drawText(QRectF(xOf(octet * 8), 30, w * 8, 16), Qt::AlignCenter, QString::number((m_subnet->address >> (24 - 8 * octet)) & 255));
    p.drawText(QRectF(0, 47, width(), 16), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("Filled: %1 bits for the network. Open: %2 bits for the device.").arg(m_subnet->prefix).arg(32 - m_subnet->prefix));
}

void BitRow::mousePressEvent(QMouseEvent *event)
{
    int prefix = 0;
    while (prefix < 32 && event->position().x() > xOf(prefix) + bitWidth() / 2)
        ++prefix;
    emit prefixChosen(prefix);
}

// ---- Panel -----------------------------------------------------------------------------------

SubnetPanel::SubnetPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(32, 18, 32, 18);
    l->setSpacing(8);
    m_input = new QLineEdit(QStringLiteral("192.168.1.10/24"), this);
    m_input->setMaximumWidth(320);
    m_input->setPlaceholderText(QStringLiteral("192.168.1.10/24"));
    m_input->setAccessibleName(QStringLiteral("Address and prefix or mask"));
    l->addWidget(m_input);
    m_problem = new QLabel(this);
    m_problem->setObjectName(QStringLiteral("validationText"));
    m_problem->hide();
    l->addWidget(m_problem);
    l->addSpacing(8);
    m_bits = new BitRow(this);
    l->addWidget(m_bits);
    l->addSpacing(8);
    m_grid = new QGridLayout;
    m_grid->setHorizontalSpacing(24);
    m_grid->setVerticalSpacing(7);
    m_grid->setColumnStretch(1, 1);
    for (const char *key : {"Network", "Subnet mask", "First device", "Last device", "Broadcast", "Usable addresses", "Wildcard mask", "Kind"}) {
        auto *name = new QLabel(QString::fromLatin1(key), this);
        name->setObjectName(QStringLiteral("methodKey"));
        auto *value = new MonoLabel(this);
        value->setObjectName(QStringLiteral("methodValue"));
        const int row = int(m_values.size());
        m_grid->addWidget(name, row, 0);
        m_grid->addWidget(value, row, 1);
        m_values << std::pair{QString::fromLatin1(key), value};
    }
    l->addLayout(m_grid);
    l->addSpacing(8);
    auto *note = new QLabel(QStringLiteral("Calculated, not measured. The network address names the network itself and the broadcast address "
                                           "reaches every device in it, so neither can be given to a device."), this);
    note->setObjectName(QStringLiteral("sectionNote"));
    note->setWordWrap(true);
    addWithReadingWidth(l, note);
    l->addStretch(1);

    connect(m_input, &QLineEdit::textChanged, this, &SubnetPanel::calculate);
    connect(m_bits, &BitRow::prefixChosen, this, [this](int prefix) {
        QString error;
        if (const auto s = Subnet::parse(m_input->text(), &error))
            m_input->setText(QStringLiteral("%1/%2").arg(Topo::ipText(s->address)).arg(prefix));
    });
    calculate();
}

void SubnetPanel::calculate()
{
    QString error;
    const auto s = Subnet::parse(m_input->text(), &error);
    m_problem->setText(error);
    m_problem->setVisible(!s);
    m_bits->setSubnet(s);
    QStringList values(8);
    if (s) {
        const QLocale english(QLocale::English, QLocale::UnitedKingdom);
        values = {Topo::networkText(s->address, s->prefix), Topo::maskText(s->prefix), Topo::ipText(s->firstHost()), Topo::ipText(s->lastHost()),
                  s->prefix >= 31 ? QStringLiteral("none") : Topo::ipText(s->broadcast()), english.toString(s->hosts()),
                  Topo::ipText(~Topo::maskOf(s->prefix)), s->kind()};
    }
    for (int i = 0; i < m_values.size(); ++i)
        m_values.at(i).second->setText(values.at(i));
}

QString SubnetPanel::value(const QString &key) const
{
    for (const auto &[name, label] : m_values) {
        if (name == key)
            return label->text();
    }
    return {};
}

QString SubnetPanel::problemText() const { return m_problem->isHidden() ? QString() : m_problem->text(); }
