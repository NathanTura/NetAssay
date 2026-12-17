# QtTest unit tests. Each test is a small console program registered with CTest.
# Build and run them with:
#   cmake --build --preset mingw-debug --target all_tests
#   ctest --preset mingw-debug
# They are not part of a normal build: each one links the whole app, so building
# them every time made "Run" in Qt Creator take minutes instead of seconds.
# (The test preset sets QT_QPA_PLATFORM=offscreen so no windows pop up.)

add_custom_target(all_tests)

function(netman_add_test name)
    qt_add_executable(${name} ${name}.cpp)
    set_target_properties(${name} PROPERTIES EXCLUDE_FROM_ALL TRUE)
    add_dependencies(all_tests ${name})
    target_link_libraries(${name} PRIVATE netman_core Qt6::Test)
    target_compile_definitions(${name} PRIVATE NETMAN_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    add_test(NAME ${name} COMMAND ${name})
    # No windows on screen, and above all not the real clipboard: a test must not
    # overwrite what the user copied, nor fail because they copied something.
    set_tests_properties(${name} PROPERTIES TIMEOUT 180 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

# UI and design system (no WSL needed)
netman_add_test(tst_mainwindow)
# The page-width check again, with the real Windows fonts (overrides the preset's offscreen platform).
add_test(NAME tst_page_widths COMMAND tst_mainwindow everyPageFitsBesideTheRailAtMinimumWidth
                                        railFitsTheMinimumWindowWithoutScrolling)
set_tests_properties(tst_page_widths PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=windows")
netman_add_test(tst_design_system)
netman_add_test(tst_motion)
netman_add_test(tst_hovertip)     # hover cards and the glossary
netman_add_test(tst_dashboard)
add_test(NAME tst_dashboard_widths COMMAND tst_dashboard narrowPageHidesUnitAndCollectedAndFoldsUnits)
set_tests_properties(tst_dashboard_widths PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=windows")

# Backend communication
netman_add_test(tst_wslpaths)     # unit, no WSL needed
netman_add_test(tst_environment)  # unit, recorded real output, no WSL needed
netman_add_test(tst_wslrunner)    # integration: runs real scripts in Ubuntu (skips if WSL is unavailable)

# Network information (Phase 5)
netman_add_test(tst_network)      # unit + widgets, recorded real output, no WSL needed

# Diagnostics (Phase 6)
netman_add_test(tst_diagnostics)  # unit + widgets, recorded real output, no WSL needed

# Host monitoring (Phase 7)
netman_add_test(tst_monitor)      # unit + widgets, recorded real stream, no WSL needed

# Connections and listening ports (Phase 8)
netman_add_test(tst_connections)  # unit + widgets, recorded real output, no WSL needed

# Speed test (Phase 9)
netman_add_test(tst_speedtest)    # unit + widgets, replays a recorded real run; uses no internet data

# Packet analysis (Phase 10)
netman_add_test(tst_packets)      # unit + widgets, recorded own loopback traffic, no WSL needed

# Topology simulator (Phase 11)
netman_add_test(tst_topology)     # the simulation engine, pure C++
netman_add_test(tst_topologypage) # the page, used with mouse and keyboard

# Utilities (Phase 12)
netman_add_test(tst_utilities)    # unit + widgets, recorded real output, no WSL needed

# Reports (Phase 13)
netman_add_test(tst_reports)      # recorded real results, no WSL needed

# Assay, the assistant
netman_add_test(tst_assay)        # explanations from recorded real results, no WSL and no AI

# Settings, appearance, quick jump
netman_add_test(tst_settings)

# The whole application (Phase 14)
netman_add_test(tst_integration)  # real window and real Ubuntu (skips that part if WSL is unavailable)
set_tests_properties(tst_integration PROPERTIES TIMEOUT 300)
