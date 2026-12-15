#include "services/BackendContext.h"

#include "core/WslRunner.h"
#include "services/EnvironmentService.h"
#include "services/NetworkService.h"
#include "services/DiagnosticsService.h"
#include "services/MonitorService.h"
#include "services/ConnectionsService.h"
#include "services/SpeedTestService.h"
#include "services/PacketService.h"
#include "services/UtilitiesService.h"
#include "services/SessionRecord.h"

BackendContext::BackendContext(const BackendConfig &config, QObject *parent)
    : QObject(parent)
    , m_runner(new WslRunner(config, this))
    , m_environment(new EnvironmentService(m_runner, this))
    , m_network(new NetworkService(m_runner, this))
    , m_diagnostics(new DiagnosticsService(m_runner, this))
    , m_monitor(new MonitorService(m_runner, this))
    , m_connections(new ConnectionsService(m_runner, this))
    , m_speedTest(new SpeedTestService(m_runner, this))
    , m_packets(new PacketService(m_runner, this))
    , m_utilities(new UtilitiesService(m_runner, this))
    , m_record(new SessionRecord(this))
{
    m_record->listenTo(m_runner, m_monitor, m_speedTest);
}

BackendContext::~BackendContext()
{
    // Services may still stop their scripts while they are destroyed, so the
    // runner has to outlive them. Qt would delete it first, as the oldest child.
    const QObjectList all = children();
    for (QObject *service : all) {
        if (service != m_runner)
            delete service;
    }
    delete m_runner;
}
