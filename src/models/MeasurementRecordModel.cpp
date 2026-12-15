#include "models/MeasurementRecordModel.h"

#include "ui/Theme.h"

#include <QFont>

MeasurementRecordModel::MeasurementRecordModel(QList<QuantitySpec> specs, QObject *parent)
    : QAbstractTableModel(parent)
    , m_specs(std::move(specs))
{
    // Every row starts as NotTested: nothing has been measured yet.
    m_measurements.resize(m_specs.size());
    for (int i = 0; i < m_specs.size(); ++i)
        m_measurements[i].unit = m_specs.at(i).unit;
}

int MeasurementRecordModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_specs.size());
}

int MeasurementRecordModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant MeasurementRecordModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_specs.size())
        return {};

    const QuantitySpec &s = m_specs.at(index.row());
    const Measurement &m = m_measurements.at(index.row());
    const bool hasValue = m.state == MeasurementState::Ok || m.state == MeasurementState::Stale;

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case Number:   return s.number;
        case Quantity: return s.quantity;
        case Value: {
            QString text = MeasurementText::valueText(m);
            // Fold only true measurement units; "CIDR", "IPv4" and "count"
            // describe the value's form, and repeating them reads badly.
            static const QStringList foldable{QStringLiteral("ms"), QStringLiteral("%"),
                                              QStringLiteral("Mbps")};
            if (hasValue && m_unitInValue && foldable.contains(s.unit))
                text += (s.unit == QStringLiteral("%") ? QString() : QStringLiteral(" ")) + s.unit;
            return text;
        }
        case Unit:      return s.unit;
        case Method:    return s.command;
        case Collected: return MeasurementText::collectedText(m);
        case Status:    return QVariant(); // drawn by StampDelegate
        }
        break;

    case Qt::AccessibleTextRole:
        if (index.column() == Status)
            return MeasurementText::stateLabel(m.state);
        return data(index, Qt::DisplayRole);

    case StateRole:
        return int(m.state);

    case Qt::ToolTipRole:
        if (index.column() == Status)
            return MeasurementText::stateMeaning(m.state);
        if (index.column() == Value && !m.error.isEmpty())
            return m.error;
        if (index.column() == Method)
            return s.command;
        if (index.column() == Collected)
            return MeasurementText::collectedFull(m);
        break;

    case Qt::FontRole:
        // Monospace only for commands, addresses and figures.
        if (index.column() == Quantity)
            return Theme::uiFont(13, QFont::Medium);
        if (index.column() == Number || index.column() == Method
            || (index.column() == Collected && m.collectedAt.isValid())
            || (index.column() == Value && hasValue))
            return Theme::monoFont(index.column() == Value ? 13 : 12);
        break;

    case Qt::ForegroundRole:
        if (index.column() == Number || index.column() == Unit)
            return Theme::colors().muted;
        if (index.column() == Method || (index.column() == Collected && m.collectedAt.isValid()))
            return Theme::colors().ink2;
        if (index.column() == Value) {
            if (m.state == MeasurementState::Failed)
                return Theme::colors().failed;
            if (!hasValue)
                return Theme::colors().muted;
        }
        if (index.column() == Collected && !m.collectedAt.isValid())
            return Theme::colors().muted;
        break;

    case Qt::TextAlignmentRole:
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    }
    return {};
}

QVariant MeasurementRecordModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal)
        return {};
    if (role == Qt::DisplayRole) {
        switch (section) {
        case Number:    return QStringLiteral("#");
        case Quantity:  return QStringLiteral("Quantity");
        case Value:     return QStringLiteral("Value");
        case Unit:      return QStringLiteral("Unit");
        case Method:    return QStringLiteral("Method");
        case Collected: return QStringLiteral("Collected");
        case Status:    return QStringLiteral("Status");
        }
    }
    if (role == Qt::TextAlignmentRole)
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    return {};
}

void MeasurementRecordModel::setMeasurement(int row, const Measurement &measurement)
{
    if (row < 0 || row >= m_measurements.size())
        return;
    m_measurements[row] = measurement;
    emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
    emit summaryChanged();
}

int MeasurementRecordModel::measuredCount() const
{
    int n = 0;
    for (const Measurement &m : m_measurements) {
        if (m.state == MeasurementState::Ok || m.state == MeasurementState::Stale)
            ++n;
    }
    return n;
}

int MeasurementRecordModel::markStale(const QDateTime &nowUtc)
{
    int changed = 0;
    for (int row = 0; row < m_measurements.size(); ++row) {
        Measurement &m = m_measurements[row];
        if (m.state == MeasurementState::Ok && m.collectedAt.isValid()
            && m.collectedAt.secsTo(nowUtc) > m_specs.at(row).staleAfterSeconds) {
            m.state = MeasurementState::Stale;
            emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
            ++changed;
        }
    }
    if (changed)
        emit summaryChanged();
    return changed;
}

void MeasurementRecordModel::setUnitInValue(bool on)
{
    if (m_unitInValue == on)
        return;
    m_unitInValue = on;
    if (!m_specs.isEmpty())
        emit dataChanged(index(0, Value), index(rowCount() - 1, Value), {Qt::DisplayRole});
}

void MeasurementRecordModel::setSpecs(const QList<QuantitySpec> &specs)
{
    if (specs.size() != m_specs.size())
        return;
    m_specs = specs;
    emit dataChanged(index(0, 0), index(rowCount() - 1, ColumnCount - 1));
}

QList<QuantitySpec> dashboardQuantities(const QString &pingTarget)
{
    const QString noSudo = QStringLiteral("No");
    const QString pingSudo = QStringLiteral("No (ping has the cap_net_raw capability)");
    const QString ping = QStringLiteral("ping -c 4 -W 2 ") + pingTarget;
    const QString dash = QStringLiteral("—");
    return {
        {QStringLiteral("01"), QStringLiteral("eth0 IPv4 address"), QStringLiteral("CIDR"),
         QStringLiteral("ip -j addr"), QStringLiteral("ip (iproute2), run by backend/network/interfaces.sh"), noSudo,
         QStringLiteral("addr_info entries with family \"inet\": local + prefixlen"),
         QStringLiteral("The IPv4 address of WSL's virtual network card and its prefix length "
                        "(for example /20). Under WSL in NAT mode this is a private address "
                        "inside the virtual network, not your PC's Wi-Fi address."),
         QStringLiteral("Phase 5")},
        {QStringLiteral("02"), QStringLiteral("Default gateway"), QStringLiteral("IPv4"),
         QStringLiteral("ip -j route"), QStringLiteral("ip (iproute2), run by backend/network/interfaces.sh"), noSudo,
         QStringLiteral("the \"gateway\" field of the default route"),
         QStringLiteral("Where packets for other networks are sent first. Under WSL in NAT mode "
                        "this is the Hyper-V virtual switch on your Windows PC, not your home router."),
         QStringLiteral("Phase 5")},
        {QStringLiteral("03"), QStringLiteral("DNS resolver"), QStringLiteral("IPv4"),
         QStringLiteral("cat /etc/resolv.conf"), QStringLiteral("awk over the file, run by backend/network/interfaces.sh"), noSudo,
         QStringLiteral("\"nameserver\" lines"),
         QStringLiteral("The DNS server programs inside WSL ask to turn names into addresses. "
                        "WSL usually generates this file and points it at its own DNS proxy."),
         QStringLiteral("Phase 5")},
        {QStringLiteral("04"), QStringLiteral("Internet reachability"), dash, ping,
         QStringLiteral("ping (iputils)"), pingSudo,
         QStringLiteral("the \"packets transmitted, received\" line"),
         QStringLiteral("Reachable when at least one of four echo requests gets a reply. "
                        "The target is 1.1.1.1, a public DNS service, unless you choose "
                        "another one in the settings."),
         QStringLiteral("Phase 6 (diagnostics/ping.sh)")},
        {QStringLiteral("05"), QStringLiteral("Average latency"), QStringLiteral("ms"), ping,
         QStringLiteral("ping (iputils)"), pingSudo,
         QStringLiteral("the avg field of the \"rtt min/avg/max/mdev\" line"),
         QStringLiteral("How long a packet takes to reach the target and come back, averaged over "
                        "the replies that arrived. Lost packets are not averaged; they are counted "
                        "in row 06. Measured from inside WSL, so the path starts at the virtual switch."),
         QStringLiteral("Phase 6 (diagnostics/ping.sh)")},
        {QStringLiteral("06"), QStringLiteral("Packet loss"), QStringLiteral("%"), ping,
         QStringLiteral("ping (iputils)"), pingSudo, QStringLiteral("the \"% packet loss\" field"),
         QStringLiteral("The share of echo requests that got no reply in time. With four packets, "
                        "each lost packet is 25%."),
         QStringLiteral("Phase 6 (diagnostics/ping.sh)")},
        {QStringLiteral("07"), QStringLiteral("Download throughput"), QStringLiteral("Mbps"),
         QStringLiteral("curl -o /dev/null -w '%{size_download} %{time_total}' <url>"),
         QStringLiteral("curl"), noSudo, QStringLiteral("bytes received and seconds elapsed"),
         QStringLiteral("Megabits per second = bytes × 8 ÷ seconds ÷ 1,000,000. "
                        "Not MB/s: one megabyte per second is eight megabits per second. "
                        "Measured when you run the Speed test page; server speed.cloudflare.com."),
         QStringLiteral("Phase 9 (speedtest/speedtest.sh)"), 3600},
        {QStringLiteral("08"), QStringLiteral("Upload throughput"), QStringLiteral("Mbps"),
         QStringLiteral("curl -X POST -T <file> -w '%{size_upload} %{time_total}' <url>"),
         QStringLiteral("curl"), noSudo, QStringLiteral("bytes sent and seconds elapsed"),
         QStringLiteral("Data sent from WSL, in megabits per second = bytes × 8 ÷ seconds ÷ 1,000,000 "
                        "(the same calculation as row 07)."),
         QStringLiteral("Phase 9 (speedtest/speedtest.sh)"), 3600},
        {QStringLiteral("09"), QStringLiteral("Listening TCP sockets"), QStringLiteral("count"),
         QStringLiteral("ss -H -tunap"), QStringLiteral("ss (iproute2), run by backend/connections/sockets.sh"),
         QStringLiteral("No for the count; other users' process names need root"),
         QStringLiteral("TCP sockets in state LISTEN"),
         QStringLiteral("How many TCP sockets inside WSL are waiting for incoming connections. "
                        "These are WSL's sockets, not the ports of Windows programs."),
         QStringLiteral("Phase 8 (connections/sockets.sh)")},
        {QStringLiteral("10"), QStringLiteral("TShark available"), dash,
         QStringLiteral("tshark --version"), QStringLiteral("tshark (Wireshark)"), noSudo,
         QStringLiteral("the first line (version)"),
         QStringLiteral("Whether Wireshark's command-line analyser is installed in Ubuntu, and its "
                        "version. Packet analysis needs it; live capture also needs capture permission. "
                        "Measured by the environment check (backend/system/env_check.sh) at start-up."),
         QStringLiteral("Phase 4 (environment check)")},
    };
}
