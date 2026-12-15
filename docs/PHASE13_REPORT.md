# Phase 13 — Reports Report

Date: 2026-12-15
Version: 0.13.0
Status: **Passed.** 17 of 17 CTest entries. No Bash scripts were changed; their 154 checks last passed in Phase 12.

## 1. What it does

- Shows a live preview of everything measured since the app was started.
- Saves it as **TXT**, **JSON** or **HTML**, and opens the saved file.
- **Measure again** reads the system, network and ports, and pings 1.1.1.1. It never runs a speed test, because that uses internet data.

The ten sections, always in this order: system information, network interfaces, IP configuration, gateway, DNS configuration, connectivity tests, host monitoring, listening ports, network statistics, speed test.

## 2. How it keeps to real data

- `SessionRecord` listens to the script runner. A value can only reach a report if a script returned it.
- Each section names its status, time and commands.
- A section that was never measured stays in the report as **NOT TESTED**.
- A failed measurement shows its real error. If older values exist, they are kept and marked **STALE**.
- Values older than 5 minutes are STALE; for the speed test the limit is one hour.
- The simulated Topology page is never included, and the report says so.

## 3. The formats

| Format | For | Contains |
|---|---|---|
| TXT | reading, e-mail | aligned tables |
| JSON | other programs | the same sections, plus the unchanged script results |
| HTML | browser, printing | one file, without scripts and without anything loaded from the internet |

## 4. Files

`src/services/SessionRecord.*`, `src/services/Report.*`, `src/pages/ReportsPage.*`, `tests/tst_reports.cpp`, and one test in `tst_wslrunner` that builds a report from real measurements in Ubuntu.

## 5. Found by reading a real report, and fixed

- A ping of 0.04 ms was printed as "0.0 ms". Times below 1 ms now keep three digits.
- Each network section listed all five commands. Each now names only its own.

## 6. Known limitations

- Connectivity tests: the last 50 of the session.
- Monitoring covers hosts that are still in the list. Removing a host removes its results.
- The last speed test is included even when it comes from an earlier session; the report then says so.
- Packet captures and file comparisons are not part of the report. The brief does not ask for them.
- A report contains addresses, MAC addresses, the hostname and program names. The page says to check it before sharing.

## 7. Not checked

- The look of the page and of the HTML report was not reviewed on screen; that belongs to the visual pass.
- The Save window and "Open saved" were not clicked through. Writing all three files is tested.
