# Phase 2 — Project Initialization Report

Date: 2026-12-15
Status: **Passed** (builds with zero warnings; 4 of 4 test functions pass; app launches)

## Features implemented
- CMake project with presets that pin Qt's own toolchain (Ninja + MinGW 13.1 + Qt 6.12.0).
- Code split into the `netman_core` static library and the `netman` GUI executable.
- `MainWindow` designed in a `.ui` file (Qt Designer): a horizontal `QSplitter` holding a sidebar host and a `QStackedWidget` page area, plus a status bar with the build version.
- Window title, version and organisation come from one place (`AppInfo`), with the version taken from CMake's `project(VERSION 0.2.0)`.
- Timestamped log format (`qSetMessagePattern`).
- QtTest + CTest infrastructure that runs headless (`QT_QPA_PLATFORM=offscreen`).
- Git repository initialised (nothing committed). `.gitattributes` forces LF on `*.sh`, and `.gitignore` excludes build output.

No networking features exist yet. The page area says so in plain words.

## Files created
| File | Purpose |
|---|---|
| `CMakeLists.txt` | Top-level project, C++17, warnings, Qt packages, subdirectories |
| `CMakePresets.json` | `mingw-debug` / `mingw-release` configure, build and test presets |
| `.gitattributes`, `.gitignore` | Line endings, ignored files |
| `README.md` | Build, run and layout instructions |
| `src/CMakeLists.txt` | `netman_core` library + `netman` executable |
| `src/main.cpp` | Entry point |
| `src/core/AppInfo.h` | Application name, organisation and version |
| `src/app/MainWindow.h/.cpp/.ui` | Main window shell |
| `tests/CMakeLists.txt`, `tests/tst_mainwindow.cpp` | Smoke tests |
| `docs/PHASE2_REPORT.md` | This report |

## Files modified
- `TODO.md`: Phase 2 ticked, folder decision recorded.

## Commands used and real results
```
cmake --preset mingw-debug            -> Build files have been written to .../build/mingw-debug
cmake --build --preset mingw-debug    -> exit 0, 0 warnings (also after --clean-first)
ctest --preset mingw-debug            -> 100% tests passed, 0 tests failed out of 1
tst_mainwindow.exe -o file,txt        -> Totals: 6 passed, 0 failed  (4 tests + init/cleanup)
Start-Process netman.exe              -> running=True title='Network Utility Manager'
git init -b main                      -> Initialized empty Git repository
```

## Tests performed
| Test | Checks |
|---|---|
| `titleIsApplicationName` | Window title comes from `AppInfo` |
| `usableWithoutFullscreen` | Minimum size ≤ 1024×640; the window can be shown and resized to 1000×640 |
| `splitterHasSidebarAndPages` | Splitter exists, has 2 panes, panes cannot be collapsed to 0, the right pane is a `QStackedWidget` |
| `statusBarShowsBuildVersion` | Status bar shows `v0.2.0`, taken from CMake |

## Findings during this phase
1. **Executables land in `build/mingw-debug/`**, not in `build/mingw-debug/src/`. `qt_standard_project_setup()` does this on Windows so programs and DLLs sit together.
2. **Compiler/runtime version mismatch.** Qt 6.12.0 reports it was built with **GCC 15.1.0**, but the only MinGW installed is **13.1**. It works because Qt ships its own GCC 15 `libstdc++-6.dll` and newer runtimes are backward compatible. That only holds if **Qt's `bin` is first on PATH at run time**, so the presets now put it first. Optional clean-up: install the MinGW version that matches Qt 6.12 from the Qt Maintenance Tool.
3. The test log shows `QFontDatabase: Cannot find font directory`. That only happens on the headless `offscreen` platform used for tests. The real Windows platform uses system fonts.

## Known limitations
- The sidebar is an empty placeholder until Phase 3.
- `netman.exe` can't be double-clicked from Explorer yet, because the Qt DLLs aren't deployed next to it. Deployment (`windeployqt`) belongs to Phase 15.

## Remaining work carried from Phase 1
- Install `tshark`, `iputils-tracepath`, `iperf3` and join the `wireshark` group (needs your sudo password). These are needed by Phase 6 (tracepath) and Phase 10 (TShark).
