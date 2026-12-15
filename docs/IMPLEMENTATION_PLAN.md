# Network Utility Manager — Technical Implementation Plan

Companion to `PHASE1_ENVIRONMENT_REPORT.md`. Every decision below rests on something measured in Phase 1.

---

## 1. Big picture

```
┌──────────────────────── Windows 11 ────────────────────────┐      ┌──────── Ubuntu 26.04 (WSL 2) ────────┐
│                                                            │      │                                      │
│  Qt 6 Widgets UI  ──signals──▶  Feature services           │      │  backend/<feature>/*.sh              │
│  (pages, models,    ◀─results─  (NetworkInfoService, …)    │      │    sources lib/common.sh             │
│   delegates, QSS)                    │                     │      │    runs: ip -j, ss, ping, dig,       │
│                                      ▼                     │      │          traceroute, curl, tshark…   │
│                              WslRunner (QProcess)  ────────┼─────▶│    prints ONE JSON envelope (stdout) │
│                              • argument list only          │ exec │    or NDJSON stream (long tasks)     │
│                              • timeout + kill              │◀─────┤    exit code = status                │
│                              • exit code + JSON parse      │stdout│    diagnostics → stderr              │
└────────────────────────────────────────────────────────────┘      └──────────────────────────────────────┘
```

**Rule:** the C++ side never builds a shell command string. It picks a script from a fixed allow-list and passes validated values as separate arguments:

```
wsl.exe -d <distro> --exec /usr/bin/bash /mnt/c/.../backend/diagnostics/ping.sh <host> <count>
```

Phase 1 proved this is injection-safe: `x; rm -rf ~` arrived as one literal argument.

## 2. Proposed project structure (refined from the brief)

```
NetmanQT/
├── CMakeLists.txt
├── .gitattributes              # forces LF on *.sh (CRLF breaks bash)
├── README.md   TODO.md
├── docs/
├── src/
│   ├── main.cpp
│   ├── app/                    # MainWindow, navigation, theme loader
│   ├── core/                   # WslRunner, ScriptRegistry, Measurement, JsonEnvelope, InputValidator, Logger
│   ├── services/               # one per feature: talks to WslRunner, emits typed results
│   ├── models/                 # QAbstractTableModel subclasses
│   ├── pages/                  # one QWidget (+ .ui where useful) per page
│   ├── widgets/                # shared: PageHeader, StatusPill, EmptyState, Sparkline…
│   └── topology/               # simulator engine (pure C++, no WSL) + QGraphicsView scene
├── backend/
│   ├── lib/common.sh           # json envelope helpers, require_tool, error codes
│   ├── system/  network/  diagnostics/  monitoring/  connections/
│   ├── speedtest/  packet_analysis/  utilities/  reports/
│   └── tests/                  # bash tests run inside WSL
├── resources/                  # qss, icons, fonts (.qrc)
└── tests/                      # QtTest: parsers, validator, runner, simulator
```

Why it differs from the brief:
- **`core/` and `services/` are split from `frontend/`.** The brief puts UI and backend talk together under `frontend/`. Separating them lets us unit-test parsing and process handling with QtTest without opening a window.
- **`topology/` has no `backend/` counterpart.** The simulator is explicitly *simulated*. Running it in Bash would add latency and pretend it is a real network operation. It stays pure C++ and is clearly labelled "Simulated".
- **`backend/lib/common.sh`.** One place builds JSON with `jq`, so no script hand-builds JSON with `printf` (which breaks on quotes in hostnames or error text).

## 3. The backend contract (JSON envelope)

Every one-shot script prints exactly one JSON object on stdout:

```json
{
  "schema": 1,
  "script": "network/interfaces",
  "status": "ok",                     // ok | partial | error
  "collected_at": "2026-12-15T10:21:04Z",
  "sources": ["ip -j addr", "ip -j -s link"],
  "data": { ... },
  "errors": [ { "code": "MISSING_TOOL", "tool": "tracepath", "message": "..." } ]
}
```

Exit codes: `0` ok, `2` invalid input, `3` missing tool, `4` permission denied, `5` target unreachable / remote failure, `124` timeout (from `timeout(1)`).

Long-running tasks (host monitor, live capture, speed-test progress) print **NDJSON**: one JSON object per line, flushed immediately. Qt reads line by line with `readyReadStandardOutput`.

Where a tool already outputs JSON we use it directly. iproute2 does this with `ip -j`, which avoids fragile text parsing.

## 4. Data-integrity model (no-fake-data policy, in code)

```cpp
enum class MeasurementState { NotTested, Pending, Ok, Failed, Unavailable, Stale };

struct Measurement {
    QVariant          value;        // empty unless state == Ok (or Stale)
    QString           unit;         // "ms", "Mbps", "bytes", "%"
    QString           source;       // "ping -c 4 1.1.1.1"
    QDateTime         collectedAt;  // UTC
    MeasurementState  state;
    QString           error;        // real stderr / reason
    std::chrono::seconds ttl;       // after this, Ok → Stale (displayed as stale)
};
```

Display rules: `NotTested` → "Not tested", `Unavailable` → "Unavailable" plus the reason in a tooltip, `Failed` → the real error, `Stale` → the value greyed out with "as of 10:21:04". A value of **0 is only shown if 0 was measured**. Every value shows its source and timestamp on hover.

## 5. Feature-by-feature approach

| Phase | Feature | Real data source | Notes / honest limits |
|---|---|---|---|
| 5 | Network info | `ip -j addr`, `ip -j -s link`, `ip -j route`, `/etc/resolv.conf`, `resolvectl` if present | Shows **WSL's** virtual NIC and NAT gateway. Labelled as such. |
| 6 | Ping | `ping -c N -W t` | Works without sudo (cap_net_raw verified) |
| 6 | Traceroute | `traceroute -n -w 2 -q 1` (UDP), `tracepath` fallback | First hop is the Hyper-V switch. `*` hops shown as timeouts, never filled in. |
| 6 | DNS | `dig +short A/AAAA`, `dig -x`, `getent ahosts` | Reports which resolver answered (`;; SERVER:`) |
| 7 | Host monitor | one long-lived `monitor.sh` loop → NDJSON | Avoids spawning `wsl.exe` per check. Interval ≥ 2 s, per-check timeout. |
| 8 | Connections | `ss -H -tulnp`, `ss -H -tunap` | WSL sockets only, not Windows sockets. Process column says "requires root" when hidden. |
| 9 | Speed test | `curl` with `-w '%{size_download} %{time_total} …'` against a public speed endpoint (candidate: Cloudflare speed endpoints, terms and availability to verify in Phase 9). iperf3 to a user-chosen server as an option. | Mbps = bytes × 8 / seconds / 10⁶. Measures WSL → Internet through Windows NAT. A single stream underestimates fast links. Shared with other traffic on the host. |
| 10 | Packet analysis | `tshark -D`, `dumpcap -i … -w file.pcapng`, `tshark -r file -T fields/-T json -Y filter`, `tshark -V`/`-T pdml` for details, `capinfos` | See section 6 |
| 11 | Topology | Pure C++ simulation engine + `QGraphicsView` | Labelled "Simulation" everywhere |
| 12 | Utilities | `uname`, `/etc/os-release`, `lscpu -J`, `free -b`, `df -B1 --output`, `uptime -s`, `diff -u`, `cmp` | Calendar and clock use Qt; system info comes from WSL |
| 13 | Reports | Aggregates the last real `Measurement`s with timestamps | Untested sections are written as "Not tested", never omitted silently |

## 6. Packet capture under WSL: limitations and plan

1. **What WSL can see.** In NAT mode, `eth0` inside WSL carries **only traffic of the WSL VM**, not Windows browsers or apps. Capturing there is real, but it is WSL's traffic. The UI will say so.
2. **Mirrored networking** (`networkingMode=mirrored` in `.wslconfig`) makes WSL share Windows' interfaces and addresses. It still does not give raw capture of all Windows traffic. It is optional and changes the Network Info results, so we do not enable it silently.
3. **Permissions.** `dumpcap` needs `cap_net_raw,cap_net_admin`. The Ubuntu package sets this for the `wireshark` group if you answer "Yes" during install. The app detects the three failure classes separately:
   - `MISSING_TOOL`: `tshark`/`dumpcap` not found.
   - `PERMISSION_DENIED`: dumpcap reports "You don't have permission to capture on that device".
   - `INTERFACE_ERROR`: no such device, or the interface is down.
4. **Capture filter vs display filter.** A capture filter (BPF, `-f "tcp port 443"`) decides what is **written to disk**. A display filter (`-Y "tcp.port == 443"`) decides what is **shown** from a file. Display filters are validated before use with `tshark -Y <filter> -r /dev/null`, whose error message we show verbatim.
5. **Opening in Wireshark.** Captures are saved under the project's Windows-visible folder, for example `/mnt/c/.../captures/`. Then:
   - (a) If Windows Wireshark is installed, open `C:\...\file.pcapng` with it.
   - (b) Otherwise, if Linux Wireshark is installed, launch it through WSLg.
   - (c) Otherwise, show "Wireshark not installed" with install instructions.
6. **Offline analysis always works** once `tshark` is installed, even when live capture is not permitted.
7. **Ethics.** The UI shows a reminder to capture only on networks you own or are authorised to analyse.

## 7. Threading and responsiveness

- `QProcess` is asynchronous. We never call `waitForFinished()` on the GUI thread in the app (the Phase 1 probe was a console test).
- Every run has a timeout: a `QTimer` sends `terminate()`, then `kill()`. Scripts also wrap network tools in `timeout(1)`, so no orphan keeps running inside WSL.
- Results reach pages through signals. Models update incrementally, so large tshark outputs are paged and streamed, not loaded into one string.

## 8. Testing strategy

| Layer | How |
|---|---|
| Bash scripts | Run directly in WSL. A `backend/tests/run_all.sh` checks: valid JSON (`jq -e`), correct exit codes, invalid input rejected, missing tool reported (simulated with a restricted `PATH`). |
| C++ parsing/validation | QtTest unit tests with **captured real outputs** stored as fixtures, labelled as recorded fixtures. Tests only, never shown in the UI. |
| Runner | QtTest: timeout kills the process, non-zero exit maps to error, malformed JSON maps to error, hostile arguments stay literal. |
| Integration | QtTest that calls real scripts through WSL (skipped with a clear message if WSL or Ubuntu is unavailable). |
| UI | Manual checklist per page: resizing, keyboard navigation, empty/loading/error states. |

## 9. Design direction (Qt translation)

