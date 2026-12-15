# Product


## Platform

desktop

(Native Qt 6 Widgets application on Windows 11. Not web, iOS or Android. UI is built with QSS, QLayouts, QSplitter, QStackedWidget, QTableView/QAbstractTableModel, delegates and QGraphicsView. React, HTML and Tailwind are explicitly excluded as the front end.)

## Stack

C++17, Qt 6.12 Widgets, CMake + Ninja, MinGW 64. Backend: Bash scripts and native Unix networking tools in Ubuntu 26.04 on WSL 2, invoked through QProcess (`wsl.exe -d Ubuntu --exec bash <script> <args>`), returning JSON.

## Users

Primary: **students and Linux learners** who use the app to understand networking and the Unix tools behind each result (ip, ss, ping, traceroute, dig, tshark). They are competent computer users but not network engineers.
Secondary: the author, who builds the app for a Unix/Linux course assignment and demonstrates it to an instructor.

## Product Purpose

One desktop tool that runs real Linux networking utilities and presents their results clearly: interface info, diagnostics, host monitoring, sockets, speed tests, packet analysis with TShark, a clearly-labelled topology simulator, utilities and reports. Success means every figure on screen is real, traceable to the command that produced it, and understandable to a learner.

## Positioning

A teaching instrument, not a dashboard: every measurement carries its source command, timestamp, unit and status, so a learner can see *which Unix tool* produced *which number*. Real data and simulated data (topology) are always visibly separated.

## Operating Context

- Used on a laptop at normal distance, and presented on projectors or screen shares. Text and status must stay legible at distance and on low-contrast projectors.
- Windows are often not maximised; the app must work from ~900×580 up.
- WSL runs in NAT mode: WSL's gateway and DNS are virtual (Hyper-V switch, WSL DNS proxy) and must be labelled as such.
- Some features depend on tools or permissions that may be missing (tshark, dumpcap capabilities, root for process names); these states are normal, not edge cases.

## Capabilities and Constraints

- Absolute no-fake-data policy: values show "Unavailable", "Not tested", or the real error rather than invented or zero placeholders.
- States per measurement: Not tested, Pending, OK, Failed, Unavailable, Stale.
- Keyboard accessible navigation; resizable sidebar and panels; no fullscreen requirement.
- Security: no arbitrary shell commands; validated inputs passed as argument lists.

## Brand Commitments

- Descriptive title for the assignment: "Network Utility Manager".
- Product name, logo mark and colour identity: **delegated to the designer** (user asked for an original look that does not read as generic AI output).

## Evidence on Hand

No screenshots, users, testimonials or benchmarks exist. Phase 1 measurements (docs/PHASE1_ENVIRONMENT_REPORT.md) are the only real data so far. Nothing may be fabricated to fill screens.

## Product Principles

1. Provenance over polish: a number without its source and time is not shown as current.
2. Honest absence: missing tools, permissions and untested states are first-class, explained states.
3. Teach the command: each feature exposes the Unix command it ran.
4. Real and simulated never blur.
5. Calm under density: tables and logs stay readable on a projector.

## Accessibility & Inclusion

Projector legibility (contrast, minimum text size), full keyboard navigation, and status never conveyed by colour alone.
