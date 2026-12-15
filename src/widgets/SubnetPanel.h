#pragma once

#include "topology/Network.h"

#include <QWidget>
#include <optional>

class QGridLayout;
class QLabel;
class QLineEdit;

// Everything that follows from an IPv4 address and its prefix. Calculated, not
// measured: nothing here asks a network.
struct Subnet
{
    Topo::Ip address = 0;
    int prefix = 24;

    Topo::Ip network() const { return address & Topo::maskOf(prefix); }
    Topo::Ip broadcast() const { return address | ~Topo::maskOf(prefix); }
    Topo::Ip firstHost() const { return prefix >= 31 ? network() : network() + 1; }
    Topo::Ip lastHost() const { return prefix >= 31 ? broadcast() : broadcast() - 1; }
    qint64 hosts() const; // usable addresses; /31 has 2 (RFC 3021), /32 has 1
    QString kind() const; // "Private (RFC 1918)", "Loopback", "Public" ...

    // "192.168.1.10/24", "192.168.1.10 255.255.255.0" or an address alone (/24).
    static std::optional<Subnet> parse(const QString &text, QString *error);
};

// The 32 bits of an address: the network part filled, the host part open.
class BitRow : public QWidget
{
    Q_OBJECT

public:
    explicit BitRow(QWidget *parent = nullptr);
    void setSubnet(const std::optional<Subnet> &subnet);
    QSize sizeHint() const override { return {600, 64}; }
    QSize minimumSizeHint() const override { return {420, 64}; }

signals:
    void prefixChosen(int prefix); // a click between two bits moves the border

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    double bitWidth() const;
    double xOf(int bit) const;
    std::optional<Subnet> m_subnet;
};

// The calculator tab of the Utilities page.
class SubnetPanel : public QWidget
{
    Q_OBJECT

public:
    explicit SubnetPanel(QWidget *parent = nullptr);
    QLineEdit *input() const { return m_input; }
    BitRow *bits() const { return m_bits; }
    QString value(const QString &key) const;
    QString problemText() const;

private:
    void calculate();

    QLineEdit *m_input = nullptr;
    QLabel *m_problem = nullptr;
    BitRow *m_bits = nullptr;
    QGridLayout *m_grid = nullptr;
    QList<std::pair<QString, QLabel *>> m_values;
};
