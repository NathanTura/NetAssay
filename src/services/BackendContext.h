#pragma once

#include "core/BackendConfig.h"

#include <QObject>

class ConnectionsService;
class DiagnosticsService;
class EnvironmentService;
class MonitorService;
class PacketService;
class UtilitiesService;
class SessionRecord;
class SpeedTestService;
class NetworkService;
class WslRunner;

// Owns the backend objects the UI talks to. Created once in main() and handed
// to MainWindow. Tests can build a MainWindow without one (no WSL calls).
class BackendContext : public QObject
{
    Q_OBJECT

public:
    explicit BackendContext(const BackendConfig &config, QObject *parent = nullptr);
    ~BackendContext() override;

    WslRunner *runner() const { return m_runner; }
    EnvironmentService *environment() const { return m_environment; }
    NetworkService *network() const { return m_network; }
    DiagnosticsService *diagnostics() const { return m_diagnostics; }
    MonitorService *monitor() const { return m_monitor; }
    ConnectionsService *connections() const { return m_connections; }
    SpeedTestService *speedTest() const { return m_speedTest; }
    PacketService *packets() const { return m_packets; }
    UtilitiesService *utilities() const { return m_utilities; }
    SessionRecord *record() const { return m_record; }

private:
    WslRunner *m_runner = nullptr;
    EnvironmentService *m_environment = nullptr;
    NetworkService *m_network = nullptr;
    DiagnosticsService *m_diagnostics = nullptr;
    MonitorService *m_monitor = nullptr;
    ConnectionsService *m_connections = nullptr;
    SpeedTestService *m_speedTest = nullptr;
    PacketService *m_packets = nullptr;
    UtilitiesService *m_utilities = nullptr;
    SessionRecord *m_record = nullptr;
};
