# Phase 6 — Diagnostics Report

Date: 2026-12-15
Version: 0.6.0
Status: **Passed.**
- 76 of 76 Bash checks pass.
- 8 of 8 QtTest suites pass: 46 diagnostics tests, plus 23 integration tests against the real Ubuntu.
- The build has 0 warnings.

## 1. What was built

| Part | What it does |
|---|---|
| `backend/lib/common.sh` validators | `nm_is_ipv4`, `nm_is_ipv6`, `nm_is_hostname` (RFC 1123; it can't start with `-`, and the last label can't be all digits), `nm_is_target` and `nm_is_int_in`. |
| `backend/diagnostics/ping.sh <target> <count>` | Runs `ping -c N -W 2 -n`. It reports the address used, sent/received, loss %, min/avg/max/mdev, each reply (sequence, TTL, time) and ICMP error messages. **No reply** is a result: `reachable:false`, 100 % loss, no round-trip time. **An unresolvable name** is an error (exit 5) with ping's own message. |
| `backend/diagnostics/traceroute.sh <target> [hops]` | Runs `traceroute -n -w 2 -q 1 -m N`, falling back to `tracepath`. It reports each hop with its address and time. A `*` hop is reported as a **timeout** and never filled in. It also says whether the destination was reached. |
| `backend/diagnostics/dns_lookup.sh forward\|reverse <q>` | Runs `dig` for A and AAAA (or `-x` for a PTR record), reporting the status (NOERROR / NXDOMAIN), the server, the query time and the records with TTLs. Forward lookups also ask `getent ahosts`, which is what programs really use. |
| `src/core/InputValidator.*` | The same rules in C++, with plain-language reasons ("'256.1.1.1' is not a valid IPv4 address…"). Bad input never reaches WSL. |
| `src/services/DiagnosticsService.*` | Validates, runs the scripts, and parses `PingResult`, `TraceResult` and `DnsResult`. |
| `src/pages/DiagnosticsPage.*` | Three tabs: **Ping** (packet count 1–20), **Traceroute** (max hops 1–30) and **DNS lookup** (forward or reverse). Each tab has Run (or Enter) and Stop, a **live preview of the exact command**, inline validation, loading and error states, results tables and a provenance line. |
| Dashboard | Rows 04 (reachability), 05 (average latency) and 06 (packet loss) come from a real `ping -c 4 1.1.1.1` at start-up and on Refresh. "No" is a measured value. Latency with no replies is **Unavailable**, never 0. |

## 2. Real results seen

- **Ping 1.1.1.1:** 4 of 4 replies, average 47.8 ms (and 38.1 ms on the Dashboard run).
- **Ping 192.0.2.1** (TEST-NET-1, reserved and unrouted): 0 of 2 replies, 100 % loss, no time. That is the correct result.
- **Traceroute to 1.1.1.1:** 10 hops; 5 routers answered and 5 stayed silent.
- **DNS:** example.com returned 2 A and 2 AAAA records from 10.255.255.254, WSL's DNS address. `no-such-host.invalid` gave NXDOMAIN. 1.1.1.1 resolved in reverse to `one.one.one.one.`

## 3. Bugs the tests caught

1. **Validator:** `1.2.3` and `256.1.1.1` passed as hostnames, because labels may be all digits. `ping 1.2.3` silently pings **1.2.0.3** through the old `inet_aton` shorthand. Fixed in Bash and C++: the last label may not be all digits (RFC 3696).
2. **Test harness:** the library was passed as `$0`, so its "refuse to run directly" guard fired. The fix was in the test; the guard itself was right.
3. **Wrong ping timeout expression:** it mixed seconds and milliseconds. It is now (count × 3 + 15) s.
4. **An unverified label:** traceroute's first hop was labelled "the WSL virtual switch". That's true only in NAT mode, so the label was removed.
5. **Screenshot timing:** Dashboard screenshots now wait until every backend run has finished.

## 4. Tests

- **Bash (76):** 23 validator vectors, including `-c`, `$(whoami)`, `1.2.3`, `256.1.1.1` and 254-character names. Ping 127.0.0.1; ping with no reply; an unknown host; 5 rejected argument sets. Traceroute to 127.0.0.1 and a hop-limit rejection. DNS NXDOMAIN, A+AAAA and server, and mode/argument rejections.
- **tst_diagnostics (46):** validator vectors (including IPv6 edge cases); parsing the 5 recorded real outputs; refusing envelopes from other scripts; rejected input never starts a process; the tab shows the validation message; the command preview follows the inputs; a page with no backend; Dashboard rows for reachable, unreachable and failed pings.
- **tst_wslrunner (+1):** real ping, DNS and traceroute through the service.

## 5. Known limitations

- **Traceroute uses UDP probes**, which need no sudo. Some networks drop them; ICMP mode (`-I`) needs root and isn't used.
- **Dashboard reachability uses 1.1.1.1.** It isn't configurable in the UI yet; a settings page comes later.
- **One unexplained glitch** with the developer `--screenshot` option: one run reported a successful save, but the old PNG stayed in place. Writing to a new file name worked. This doesn't affect the app.
- **The visual style is not final** (see TODO: a visual pass after the functional phases).
