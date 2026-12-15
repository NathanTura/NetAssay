# Phase 3 — UI Foundation Report

Date: 2026-12-15
Version: 0.3.0
Status: **Passed.** The build has zero warnings, all 3 test suites pass, and the independent finish review returned **ship** (see section 6).

## 1. What was built and why

| Part | What it is | Why |
|---|---|---|
| Product record | `PRODUCT.md`: users (students and Linux learners), purpose, principles | Design decisions need a stated audience. This one is learners, on laptops and projectors. |
| Visual world | "Certificate of Measurement", product name **Assay**, chosen by you from three sketched options | An assay is an official test of what something contains, and every value here is issued with its method, time and verdict, the way a calibration certificate does it. That suits the no-fake-data rule. |
| Design tokens | `src/ui/Theme.cpp`: one palette, fonts, brand rendering | Colours live in one place. The QSS gets them through `{{token}}` placeholders, and custom-painted widgets read the same values. |
| Stylesheet | `resources/theme/assay.qss` | All widget styling, in Qt's CSS dialect, compiled into the binary as a resource. |
| Brand | `resources/brand/assay-mark.svg`, `assay-icon.svg` | An authored mark: a hallmark-style octagon around a two-hop trace path. It is also the window and taskbar icon. |
| Measurement model | `src/core/Measurement.*`: 6 states (Not tested, Pending, OK, Failed, Unavailable, Stale) | The data-integrity model from the plan. Only OK and Stale ever display a number. |
| Status stamp | `src/widgets/StatusStamp.*`: double-ruled box, state in capitals, hatched when unavailable | Status is never shown by colour alone, so it stays readable on a projector and for colour-blind users. |
| Rail | `src/widgets/Rail.*`: brand, grouped navigation, backend status | Navigation works with arrow keys (group headings are skipped), Ctrl+1 … Ctrl+0, and the mouse. Rows shrink when the window is short. The focus ring appears only for keyboard users. |
| Page header | `src/widgets/PageHeader.*` | The same header on every page: title, description, SIMULATED tag, meta values. |
| State panel | `src/widgets/StatePanel.*` | One widget for empty, loading, error (real error text), unavailable and not-built-yet states. |
| Page registry | `src/app/PageRegistry.*` | One list drives both the navigation and the pages, so the two cannot drift apart. It records each page's phase and the real commands it will run. |
| Dashboard | `src/pages/DashboardPage.*`, `MethodPanel.*`, `src/models/MeasurementRecordModel.*` | The measurement record has 10 quantities. Every row is **Not tested** because there is no backend yet. Selecting a row explains its command, tool, sudo need and meaning. |
| Planned pages | `src/pages/PlannedPage.*` | Nine pages say "Not built yet", name their phase and list the real commands they will run. None of them shows placeholder data. |

## 2. How the pieces connect

```
main.cpp ── Theme::apply(app) ── loads assay.qss (tokens replaced), fonts, icon
   └── MainWindow (MainWindow.ui: QSplitter[sidebarHost | pageStack] + status bar)
         ├── Rail ── NavList + NavDelegate ── emits pageRequested(index)
         └── pageStack ── one page per PageRegistry entry
               ├── DashboardPage ── QTableView(MeasurementRecordModel) + StatusLegend + provenance line
               │                    └── MethodPanel (beside the table, or below it when narrow)
               └── PlannedPage × 9 ── PageHeader + StatePanel(Planned)
```

Responsive rules:
- **Dashboard page narrower than 1150 px:** the method panel moves below the table.
- **Narrower than 880 px:** the Unit, Method and Collected columns hide, so the status stamps stay visible. ms, % and Mbps units move into the value cell. The full command stays in the method panel.
- **Rail shorter than 700 px:** navigation rows shrink, so all 10 pages fit at 900×580 without scrolling.

## 3. Files

Created:
- `PRODUCT.md`
- `resources/theme/assay.qss`, `resources/brand/assay-mark.svg`, `resources/brand/assay-icon.svg`
- `src/core/Measurement.h/.cpp`, `src/ui/Theme.h/.cpp`
- `src/widgets/StatusStamp.h/.cpp`, `StatusLegend.h/.cpp`, `PageHeader.h/.cpp`, `StatePanel.h/.cpp`, `Rail.h/.cpp`
- `src/models/MeasurementRecordModel.h/.cpp`
- `src/pages/DashboardPage.h/.cpp`, `MethodPanel.h/.cpp`, `PlannedPage.h/.cpp`
- `src/app/PageRegistry.h/.cpp`
- `tests/tst_design_system.cpp`, `tests/tst_dashboard.cpp`

Modified:
- `CMakeLists.txt`: version 0.3.0, Qt Svg module.
- `src/CMakeLists.txt`: new sources and the resource bundle.
- `src/core/AppInfo.h`: product name Assay and window title.
- `src/app/MainWindow.h/.cpp/.ui`: rail, pages and shortcuts.
- `src/main.cpp`: theme, plus a `--screenshot` developer option.
- `tests/CMakeLists.txt`, `tests/tst_mainwindow.cpp`
- `TODO.md`

## 4. Commands used

```powershell
C:\Qt\Tools\CMake_64\bin\cmake.exe --preset mingw-debug
C:\Qt\Tools\CMake_64\bin\cmake.exe --build --preset mingw-debug
C:\Qt\Tools\CMake_64\bin\ctest.exe --preset mingw-debug
$env:PATH = "C:\Qt\6.12.0\mingw_64\bin;$env:PATH"
.\build\mingw-debug\netman.exe --screenshot shot.png --page 1 --size 1440x900
```

## 5. Tests and real results

`ctest`: **3/3 suites passed**. The build has **0 warnings** under `-Wall -Wextra -Wpedantic`.

| Suite | What it checks |
|---|---|
| `tst_mainwindow` | Title. Minimum size of 900×580 or less. Splitter structure. Version label. Every registry page has a nav row and a page. Selecting a row shows its page. Group headings can't be selected, and arrow keys skip them. Ctrl+digit shortcuts work. Only Topology is SIMULATED. Planned pages say "Not built yet" and list their commands (or explain why they run none). The rail fits 900×580 without scrolling. The Dashboard stacks its panel and switches the panel to compact when narrow. |
| `tst_design_system` | The stylesheet loads and every token is replaced. The SVG brand renders. **WCAG AA contrast of at least 4.5:1** for 16 text/background pairs, including every stamp colour. Every state has its own label, meaning and short text. Only OK and Stale show a value. Not tested / Unavailable use words, never 0. Failed shows the real error. OK without a value is reported. Times display in local time. Stamp and state-panel behaviour. |
| `tst_dashboard` | All 10 rows start Not tested and Never. Every quantity documents its command, tool, sudo need, meaning and phase. Throughput is Mbps with the ×8 formula. Updating one row changes only that row (no layout change). The table is exactly as tall as its rows. The Method column shows the full command. The legend has 6 stamps and the provenance count updates. Narrow width hides columns and keeps the Status column inside the visible table. Units fold only for ms, % and Mbps. Selecting a row updates the method panel, and the keyboard moves through rows. |

Problems the tests caught during the phase (both fixed):
- A comment in the stylesheet contained a literal `{{token}}`.
- The upload row didn't state the Mbps formula.


## 6. Independent finish review

A separate reviewer agent judged the build against the direction contract. Its first verdict was **fix**, with 8 material fixes:
1. Move the legend under the table.
2. Stop the empty stretch at wide widths.
3. Keep the stamps visible at the minimum window.
4. Remove an eyebrow label.
5. Make the rail fit 900×580.
6. Cite the group name.
7. Correct copy that presented "Ubuntu" as verified.
8. Typography details.

All 8 were applied in one batch. One deviation: at narrow widths the Method column is hidden rather than elided, because the selected row's full command is directly below in the method panel.

Verdict pass on the fixes: **ship**. All 8 material fixes were scored *resolved* against fresh screenshots. The reviewer also noted two minor regressions, both fixed and recaptured afterwards:
- the guilloche band now draws only in empty rail space and is skipped when there is no room;
- the "Backend:" colon was restored.

The design system is recorded in `DESIGN.md`, written from the shipped code.

## 7. Known limitations

- **No backend yet.** No measurement can be taken, and the app says so on the Dashboard, the planned pages and the rail. This is by design until Phase 4.
- **"Configured distro: Ubuntu" is a setting, not a check.** Phase 4 verifies it.
- **Fonts:** Segoe UI Variable and Cascadia Mono ship with Windows 11. On other systems the app falls back to Segoe UI and Consolas.
- **No double-click deployment yet.** `netman.exe` needs Qt's `bin` folder on PATH or `windeployqt`, which belongs to Phase 15.
- **Window size and the rail width are not remembered between runs.** That will use QSettings later.

## 8. Remaining work

- Phase 4: `WslRunner` (QProcess), the JSON envelope, `backend/lib/common.sh`, timeouts and tests.
- Carried over from Phase 1: install `tshark`, `iputils-tracepath` and `iperf3`, and join the `wireshark` group (needs your sudo password).
