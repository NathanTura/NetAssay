# Project TODO

Legend: [x] done and tested · [~] in progress · [ ] not started · [!] blocked on user

## Phase 1 — Environment verification
- [x] Inspect existing project folder (only a skills zip, no code)
- [x] Verify Qt 6.12.0 MinGW 64 kit, Qt Creator 20.0.2, CMake, Ninja
- [x] Build a Qt test program with the Qt toolchain
- [x] Verify WSL 2.6.1 and Ubuntu 26.04.1 LTS
- [x] Inventory Unix utilities (missing: tshark, dumpcap, tracepath, iperf3)
- [x] Prove QProcess → wsl.exe → bash → JSON: arguments literal, exit code kept, stdout/stderr separate
- [x] Measure WSL call latency (cold ~2.8 s, warm ~100 ms)
- [x] Review wireshark/wireshark and bkerler/tshark (bkerler rejected: Android ARM64, 2017)
- [x] Decide project folder → **keep `C:\Users\user\Desktop\NetmanQT`** (2026-12-15)
- [x] Install tshark 4.6.4 and join the `wireshark` group (2026-12-15)
- [ ] (optional) Install iputils-tracepath and iperf3; nothing needs them today
- [ ] (optional) Install Windows Wireshark for "Open in Wireshark"

## Phase 2 — Project initialization  ✅ passed
- [x] .gitattributes (LF for *.sh), .gitignore, `git init` (nothing committed yet)
- [x] Top-level CMakeLists.txt + CMakePresets.json pinning Qt's toolchain
- [x] `netman_core` library + `netman` executable
- [x] MainWindow (.ui): splitter with sidebar host + page stack, version in status bar
- [x] QtTest/CTest smoke tests (4/4 pass, headless)
- [x] App launches with the correct title
- [ ] (optional) Install the MinGW that matches Qt 6.12 (GCC 15.1) via the Qt Maintenance Tool

## Phase 3 — UI foundation  ✅ passed (finish review: ship)
- [x] PRODUCT.md (users, purpose, constraints); visual direction chosen by user: "Certificate of Measurement", product name **Assay**
- [x] Design tokens in one place (src/ui/Theme.cpp) → QSS placeholders (resources/theme/assay.qss)
- [x] Fonts: Segoe UI Variable (text), Cascadia Mono (commands, addresses, figures)
- [x] Brand: authored SVG mark + app icon
- [x] Rail: grouped, keyboard-accessible navigation; SIMULATED tag; backend status
- [x] Shared widgets: PageHeader, StatusStamp (+ table delegate), StatePanel (empty/loading/error/unavailable/planned), ProgressRule
- [x] Measurement data model (6 states) and display rules (no number unless Ok/Stale)
- [x] Dashboard: measurement record table + method panel + status vocabulary; responsive (panel moves below table under 1150 px)
- [x] Nine honest "Not built yet" pages listing the real commands each will run
- [x] Tests: navigation, keyboard, shortcuts, resizing, contrast (WCAG AA), data-integrity text rules
- [x] Independent finish review: fix → 8 fixes applied → ship
- [x] DESIGN.md recorded from the shipped build
- [x] Window size, sidebar width and last page are remembered
## Phase 4 — WSL communication layer  ✅ passed
- [x] backend/lib/common.sh: JSON envelope helpers (jq), error codes, require_tool
- [x] backend/system/env_check.sh: distro, kernel, tools, networking mode, ping and capture permission (~1 s)
- [x] WslRunner (QProcess, argument list, allow-listed scripts, timeout inside Linux + Qt watchdog, queue, cancel, UTF-8 wsl.exe errors)
- [x] File logger (%LOCALAPPDATA%\NetmanQT\Assay\logs\assay.log)
- [x] Rail backend line + Check again, Dashboard distro/last check, row 10 (TShark) measured for real
- [x] Tests: 20 bash checks; tst_wslpaths, tst_environment (recorded real output), tst_wslrunner (20 integration tests, real Ubuntu)
- [x] Distribution can be set in the settings
## Phase 5 — Network information  ✅ passed
- [x] backend/lib/ipv4.jq (netmask/network/broadcast) + backend/network/interfaces.sh
- [x] NetworkService: snapshot parsing, rates from two real samples
- [x] Network page: interfaces, details, gateway/DNS with WSL notes, routes, auto-refresh while visible, STALE on failure
- [x] Dashboard rows 01-03 real; 5-minute STALE rule; Refresh button
- [x] Tests: 38 bash checks, tst_network (21), +2 integration
## Phase 6 — Diagnostics  ✅ passed
- [x] Validators in common.sh + InputValidator (C++), same vectors
- [x] ping.sh, traceroute.sh (tracepath fallback), dns_lookup.sh (dig + getent)
- [x] Diagnostics page: Ping / Traceroute / DNS tabs, command preview, Stop, validation, states
- [x] Dashboard rows 04-06 from a real ping
- [x] Tests: 76 bash checks, tst_diagnostics (46), +1 integration
- [x] Dashboard ping target can be set in the settings
## Phase 7 — Live host monitoring  ✅ passed
- [x] monitor.sh: one long-lived NDJSON stream, parallel checks, self-limiting sessions
- [x] WslRunner::runStream (line-by-line JSON, 2 h session cap)
- [x] MonitorService (restart per session, stop/restart on changes, stats from real checks)
- [x] Host monitor page: add/remove/interval/start-stop, live table, latency chart, remembered settings
- [x] Tests: 90 bash checks, tst_monitor (11), +3 integration (no process left behind)
## Phase 8 — Connections and listening ports  ✅ passed
- [x] sockets.sh (ss -H -tunap), hidden processes explained, TIME-WAIT has no owner
- [x] Connections page: filters, search, numeric sorting, states; Dashboard row 09
- [x] Page headers stack when narrow; every page checked at 900 px with real fonts
- [x] Tests: 99 bash checks, tst_connections, +1 integration
## Phase 9 — Speed test  ✅ passed
- [x] speedtest.sh (curl, data limit, no figure for unfinished uploads) with a local test server
- [x] Speed test page: limit, progress, result, saved history; Dashboard rows 07-08
- [x] Tests: 117 bash checks, tst_speedtest (no internet data)
## Phase 10 — Packet analysis (TShark)  ✅ passed
- [x] interfaces.sh, capture.sh (dumpcap, early stop keeps packets), read.sh, details.sh
- [x] Packet analysis page: capture, live count, open file, display filter, packet list, protocol tree, raw bytes, save a copy
- [x] Permission, interface, filter and file errors kept apart; reading files works without capture permission
- [x] Tests: 138 bash checks, tst_packets, +1 integration (real capture)
- [ ] Click through the Open / Save windows; try "Open in Wireshark" once Wireshark for Windows is installed
## Phase 11 — Topology simulator  ✅ passed
- [x] Engine: addressing, ARP, switching, routing, return path, DNS, settings check (no invented times)
- [x] Page: add, drag, connect, configure, ping with steps and animation, problems, undo, files, examples
- [x] Tests: tst_topology, tst_topologypage
- [x] Page reviewed on screen
## Phase 12 — Utilities  ✅ passed
- [x] system_info.sh, compare.sh; calendar, live clock, system information, side-by-side file comparison
- [x] Fixed: results over 128 KB (long packet lists) failed in the shared script helper
- [x] Tests: 154 bash checks, tst_utilities, +1 integration
- [x] Page reviewed on screen
## Phase 13 — Reports  ✅ passed
- [x] SessionRecord: keeps only what scripts really returned
- [x] Report with ten sections as TXT, JSON and HTML; untested sections say so
- [x] Reports page: preview, measure again, save, open
- [x] Tests: tst_reports, +1 integration
- [x] Page, HTML report and PDF reviewed on screen
## Phase 14 — Integration and testing  ✅ passed
- [x] tst_integration: real window and backend, missing Ubuntu, missing backend, closing during work
- [x] Every script checked without its tool; crash on closing, start-up race and leftover pings fixed
## Phase 15 — Documentation and demo  ✅ done
- [x] User guide, demo guide, README with pictures, DESIGN.md for both appearances
- [x] Port check, subnet calculator, PDF report, report without MAC addresses and hostname, dropped files
- Not wanted: a version that runs without Qt

## Visual redesign  ✅ done
- [x] New colours, type, icons, controls, sidebar, page headers and tables on every page
- [x] Dashboard: graphical overview from real results, measurement table with a collapsible inspector
- [x] Speed test: round Go button that becomes a live dial
- [x] Speed test fix: the server refuses most sizes between 10 and 20 MB; the test then uses 10 MB
- [x] Renamed to AssayNet, then to NetAssay (the data folder keeps its old name)
- [x] Dark appearance, settings, quick jump (Ctrl+K)
- [ ] (later) speed test over several connections
