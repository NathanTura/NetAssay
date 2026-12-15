# Phase 15 — Documentation and Demo Report

Date: 2026-12-15
Version: 1.0.0
Status: **Passed.** 183 of 183 Bash checks, and 20 of 20 CTest entries in both the debug and the release build.

## 1. Added since Phase 14

| Area | New |
|---|---|
| Whole app | Dark appearance that can follow Windows, settings, quick jump (Ctrl+K), remembered window |
| Dashboard, Network | Live traffic |
| Host monitor | A small graph for every host, Windows notifications |
| Diagnostics | Traceroute drawn as a path, port check, recent targets |
| Packet analysis | One row of controls, ready-made filters, packets over time |
| Topology | Easier symbols, grid, several devices at once, save as picture |
| Reports | PDF, and an option to leave out MAC addresses and the hostname |
| Utilities | Subnet calculator, memory and disk bars, dropped files |
| Documents | User guide, demo guide, pictures in the README |

## 2. Fault found and fixed

A DNS lookup named only one of its commands and lost the errors of `dig`, because that part of the script ran in a subshell. Two new Bash checks cover it.

## 3. Checked on screen

Every page was photographed with real results in the light and the dark appearance, as were the settings and the quick jump. The HTML and PDF reports were viewed too.

## 4. Observed: occasional ping loss

The first ping after the start got only 2 of 4 replies in four of seven runs of the app. Repeating that sequence of overlapping pings by script gave the same loss in one of three tries, but a longer series of 60 overlapping pings lost nothing, and one ping that ran alone lost a packet. The cause was not found. The app shows what `ping` reports.

## 5. Not tested

- The Open and Save windows, clicked by a person.
- "Open in Wireshark": Wireshark for Windows is not installed.
- Another computer, and screen scaling other than that of this PC.

A version that runs without Qt was left out on request.
