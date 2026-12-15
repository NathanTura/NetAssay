# Phase 7 — Live Host Monitoring Report

Date: 2026-12-15
Version: 0.7.0
Status: **Passed.**
- 90 of 90 Bash checks pass.
- 9 of 9 QtTest suites pass: 11 monitor tests, plus 26 integration tests against the real Ubuntu.
- The build has 0 warnings.

## 1. Design

Monitoring must not freeze the UI or start `wsl.exe` once per check (about 0.1–3 s each). So:

```
MonitorService ── runStream ──▶ wsl.exe … monitor.sh <interval> <timeout> 3600 host1 host2 …
       ▲                              │ every round: ping -c 1 -W t -n <host>   (all hosts in parallel)
       │ one JSON line per event      ▼
       └──────────── {"type":"check","host":"1.1.1.1","online":true,"rtt_ms":28.1,…}
```

- **One long-lived Bash process** for all hosts. Every check is printed as one JSON line (NDJSON) the moment it completes.
- **`WslRunner::runStream()`** (new): splits stdout into lines and calls back for each complete line straight away. The final outcome is classified like any other run. It caps line length (1 MB), and a stream session may last at most 2 hours.
- **Nothing runs forever.** `monitor.sh` stops itself after 3,600 s and the service starts a new session seamlessly. Stopping, removing a host, changing the interval and closing the app all kill the process. The integration test confirms none is left running in Ubuntu.
- **Safe limits:** the interval is 2–300 s; the timeout per reply is 1–2 s and always below the interval; there are at most 20 hosts; every host is validated in both C++ and Bash.

## 2. What the user can do

- **Manage hosts:** add a host (name or IP, validated with a reason when refused), remove the selected one, and set the interval.
- **Start and stop.** Monitoring keeps running while other pages are open.
- **Read the table:** HOST, STATUS (PENDING / ONLINE / OFFLINE / UNRESOLVED), LATENCY of the last check, AVAILABILITY %, ANSWERED (successes / checks), LAST CHECK, LAST SUCCESS, MIN / AVG / MAX ms.
- **Inspect the selected host:** a latency chart of its last 120 checks, drawn only from real replies. A lost check is a red tick and an unresolved one is an amber tick; no line is drawn where there's no data. Plus the state, address, last error, availability, last success and average reply.
- **Keep the list.** Hosts, interval and running state are remembered in `%LOCALAPPDATA%\NetmanQT\Assay\assay.ini`.

## 3. Real results (screenshot after 22 s)

| Host | Status | Latency | Availability | Notes |
|---|---|---|---|---|
| 1.1.1.1 | ONLINE | 70.0 ms | 100 % (5/5) | min/avg/max 22.6 / 58.4 / 97.7 ms |
| 127.0.0.1 | ONLINE | 0.02 ms | 100 % (5/5) | |
| 192.0.2.1 | OFFLINE | No reply | 0 % (0/4) | last success "Never". Its 5th check was still waiting out its 2 s timeout |
| no-such-host.invalid | UNRESOLVED | No reply | 0 % (0/5) | "Name or service not known" |

## 4. Bugs found and fixed

1. **The integration test found that monitoring could never start.** The session asked for a 3,660 s limit, but the runner refused anything over 600 s, so every start was *rejected*, and the service then **retried every 10 s forever**. Fixed: streams may last up to 2 hours, and a *rejected* result now stops monitoring and shows the reason, because retrying can't help.
2. **`slots` is a Qt keyword** (a macro), so it can't be used as a variable name. Renamed.
3. **Missing-initializer warnings** from `HostStats{h}`. It now has a proper constructor.
4. **Localhost's range read "0.0 / 0.0 / 0.0".** Values under 10 ms now show two decimals.

## 5. Tests

- **Bash (+14):**
  - the stream ends with exit code 0 after its duration;
  - every line is a typed JSON object, starting with `started` and ending with `finished`;
  - localhost is online with a time; TEST-NET is offline and resolved, with no time;
  - an unknown name is unresolved, with ping's message;
  - every host is checked in every round;
  - 6 bad argument sets and more than 20 hosts are rejected.
- **tst_monitor (11):**
  - statistics from the recorded real stream (100 % / 0 % / unresolved, min ≤ avg ≤ max, no invented latency);
  - host-list validation (duplicates, `x;id`, `1.2.3`, the 20-host limit, removal);
  - lines for unknown hosts are ignored; the timeout stays below the interval; Start without hosts does nothing;
  - the table reads "Not tested" before the first check and shows OFFLINE / "No reply" / 0 % / "Never" after;
  - the chart draws only real checks;
  - the page remembers its settings (in a test-mode settings folder) and is disabled without a backend.
- **tst_wslrunner (+3):**
  - stream lines arrive *before* the end;
  - bad stream input returns the script's own message;
  - MonitorService really runs, gets 2 or more checks, stops, and leaves no process in Ubuntu.

## 6. Known limitations

- **Statistics cover the current session only.** They restart when the app restarts; a history database is out of scope.
- **Checks use ICMP ping.** A host that blocks ping shows as OFFLINE even if its web server works; the tooltip explains this.
- **One quirk seen:** a check timestamp from WSL was once a few hundred milliseconds earlier than the preceding `started` line, probably the WSL clock being adjusted. The app uses the script's timestamps as sent and doesn't assume they're in order.
