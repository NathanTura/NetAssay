# netman_core: everything except main().
# Keeping the application code in a library lets the tests in tests/ link
# exactly the same classes the real program uses. An object library goes to the
# linker as it is: packing 130 MB of debug code into one file first took longer
# than compiling a change.
qt_add_library(netman_core OBJECT
    core/AppInfo.h
    core/Measurement.h
    core/Measurement.cpp
    core/BackendConfig.h
    core/BackendConfig.cpp
    core/WslRunner.h
    core/WslRunner.cpp
    core/Logger.h
    core/Logger.cpp
    core/AppSettings.h
    core/AppSettings.cpp
    core/InputValidator.h
    core/InputValidator.cpp

    services/BackendContext.h
    services/BackendContext.cpp
    services/EnvironmentService.h
    services/EnvironmentService.cpp
    services/NetworkService.h
    services/NetworkService.cpp
    services/DiagnosticsService.h
    services/DiagnosticsService.cpp
    services/MonitorService.h
    services/MonitorService.cpp
    services/ConnectionsService.h
    services/ConnectionsService.cpp
    services/SpeedTestService.h
    services/SpeedTestService.cpp
    services/PacketService.h
    services/PacketService.cpp
    services/UtilitiesService.h
    services/UtilitiesService.cpp
    services/SessionRecord.h
    services/SessionRecord.cpp
    services/Report.h
    services/Report.cpp

    topology/Network.h
    topology/Network.cpp
    topology/Simulator.h
    topology/Simulator.cpp
    topology/Challenge.h
    topology/Challenge.cpp
    topology/Simulations.h
    topology/Simulations.cpp
    topology/TopologyView.h
    topology/TopologyView.cpp
    topology/TopologyToolBar.h
    topology/TopologyToolBar.cpp
    topology/TopologyInspector.h
    topology/TopologyInspector.cpp
    topology/ExecutionPanel.h
    topology/ExecutionPanel.cpp

    ui/Theme.h
    ui/Theme.cpp
    ui/HoverTip.h
    ui/HoverTip.cpp
    ui/Glossary.cpp
    ui/Motion.h
    ui/Motion.cpp

    widgets/MonoLabel.h
    widgets/ReadingWidth.h
    widgets/WebsiteCheck.h
    widgets/WebsiteCheck.cpp
    widgets/Celebration.h
    widgets/Celebration.cpp
    widgets/ToggleSwitch.h
    widgets/ToggleSwitch.cpp
    widgets/HoldButton.h
    widgets/HoldButton.cpp
    widgets/Skeleton.h
    widgets/Skeleton.cpp
    widgets/TableStyle.h
    widgets/TableStyle.cpp
    widgets/TableTextSelection.h
    widgets/TableTextSelection.cpp
    widgets/StatusStamp.h
    widgets/StatusStamp.cpp
    widgets/StatusLegend.h
    widgets/StatusLegend.cpp
    widgets/PageHeader.h
    widgets/PageHeader.cpp
    widgets/StatePanel.h
    widgets/StatePanel.cpp
    widgets/Rail.h
    widgets/Rail.cpp
    widgets/LatencyChart.h
    widgets/SubnetPanel.h
    widgets/SubnetPanel.cpp
    widgets/TracePath.h
    widgets/TracePath.cpp
    widgets/TrafficGraph.h
    widgets/TrafficGraph.cpp
    widgets/PacketTimeline.h
    widgets/PacketTimeline.cpp
    widgets/TrafficMap.h
    widgets/TrafficMap.cpp
    widgets/Overview.h
    widgets/Overview.cpp
    widgets/SpeedHistory.h
    widgets/SpeedHistory.cpp
    widgets/SpeedDial.h
    widgets/SpeedDial.cpp
    widgets/LatencyChart.cpp

    models/MeasurementRecordModel.h
    models/MeasurementRecordModel.cpp
    models/InterfaceModel.h
    models/InterfaceModel.cpp
    models/HostMonitorModel.h
    models/HostMonitorModel.cpp
    models/SocketModel.h
    models/SocketModel.cpp
    models/PacketModel.h
    models/PacketModel.cpp
    models/DiffModel.h
    models/DiffModel.cpp

    pages/DashboardPage.h
    pages/DashboardPage.cpp
    pages/MethodPanel.h
    pages/MethodPanel.cpp
    pages/NetworkPage.h
    pages/NetworkPage.cpp
    pages/DiagnosticsPage.h
    pages/DiagnosticsPage.cpp
    pages/MonitorPage.h
    pages/MonitorPage.cpp
    pages/ConnectionsPage.h
    pages/ConnectionsPage.cpp
    pages/SpeedTestPage.h
    pages/SpeedTestPage.cpp
    pages/PacketPage.h
    pages/PacketPage.cpp
    pages/TopologyPage.h
    pages/TopologyPage.cpp
    pages/UtilitiesPage.h
    pages/UtilitiesPage.cpp
    pages/ReportsPage.h
    pages/ReportsPage.cpp

    assistant/PageContext.h
    assistant/PageContext.cpp
    assistant/ContextCollector.h
    assistant/ContextCollector.cpp
    assistant/Explainer.h
    assistant/Explainer.cpp
    assistant/AssayPanel.h
    assistant/AssayPanel.cpp

    app/PageRegistry.h
    app/PageRegistry.cpp
    app/SettingsDialog.h
    app/SettingsDialog.cpp
    app/QuickJump.h
    app/QuickJump.cpp
    app/MainWindow.h
    app/MainWindow.cpp
    app/MainWindow.ui
)

# Stylesheet and brand artwork, compiled into the binary (":/theme/...", ":/brand/...").
qt_add_resources(netman_core "assay_resources"
    PREFIX "/"
    BASE "${PROJECT_SOURCE_DIR}/resources"
    FILES
        "${PROJECT_SOURCE_DIR}/resources/theme/assay.qss"
        "${PROJECT_SOURCE_DIR}/resources/theme/topology-page.qss"
        "${PROJECT_SOURCE_DIR}/resources/theme/topology-toolbar.qss"
        "${PROJECT_SOURCE_DIR}/resources/theme/topology-inspector.qss"
        "${PROJECT_SOURCE_DIR}/resources/theme/topology-panel.qss"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-collapse-down.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-collapse-left.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-collapse-right.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-collapse-up.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-connect.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-delete.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-fit.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-menu.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-move.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-redo.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-replay.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-run.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-select.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-stop.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-undo.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-zoom-in.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topo-zoom-out.svg"
        "${PROJECT_SOURCE_DIR}/resources/brand/assay-mark.svg"
        "${PROJECT_SOURCE_DIR}/resources/brand/assay-icon.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/assay.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/close.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/computer-large.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/gateway-large.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/arrow-down.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/arrow-up.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/connections.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/copy.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/dashboard.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/diagnostics.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/left.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/right.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/qss-clear.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/dark-clear.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/monitor.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/settings.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/network.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/network-large.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/packets.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/panel.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/qss-branch-closed.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/dark-branch-closed.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/qss-branch-open.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/dark-branch-open.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/qss-check.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/dark-check.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/qss-down.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/dark-down.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/qss-radio.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/dark-radio.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/qss-up.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/dark-up.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/refresh.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/reports.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/speedtest.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/topology.svg"
        "${PROJECT_SOURCE_DIR}/resources/icons/utilities.svg"
)

# Lets other code write #include "app/MainWindow.h" / "core/AppInfo.h".
target_include_directories(netman_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(netman_core PUBLIC Qt6::Widgets Qt6::Svg)

# The large Qt headers are read once for all files instead of once per file.
target_precompile_headers(netman_core PRIVATE
    <QtWidgets> <QHash> <QJsonArray> <QJsonDocument> <QJsonObject> <QRegularExpression> <QSettings> <QStandardPaths>
    <algorithm> <cmath> <functional> <optional>)
if(WIN32)
    target_link_libraries(netman_core PRIVATE dwmapi) # title bar colour
endif()

# Single source of truth for the version: project(VERSION ...) in the top-level CMakeLists.txt.
target_compile_definitions(netman_core PUBLIC NETMAN_VERSION="${PROJECT_VERSION}")

# Development fallback for locating backend/ (see BackendConfig::locateBackendDir).
# A packaged app (packaging/package.py) finds backend/ next to the executable and
# must not know the folder of the developer.
option(NETASSAY_PACKAGE "Build for packaging: no path of this source folder in the program" OFF)
if(NETASSAY_PACKAGE)
    target_compile_options(netman_core PRIVATE -ffile-prefix-map=${PROJECT_SOURCE_DIR}/=)
else()
    target_compile_definitions(netman_core PRIVATE NETMAN_BACKEND_SOURCE_DIR="${PROJECT_SOURCE_DIR}/backend")
endif()

# The executable itself is only main.cpp.
# WIN32 = Windows GUI subsystem (no extra console window opens with the app).
qt_add_executable(netman WIN32 main.cpp app/Tour.h app/Tour.cpp)
target_link_libraries(netman PRIVATE netman_core)
if(WIN32)
    target_sources(netman PRIVATE "${PROJECT_SOURCE_DIR}/resources/brand/netassay.rc") # icon of the .exe file
endif()
