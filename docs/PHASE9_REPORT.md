# Phase 9 — Speed Test Report

Date: 2026-12-15
Version: 0.9.0
Status: **Passed.** 117 of 117 Bash checks, 12 of 12 CTest entries, 0 compiler warnings, and two real tests.

## 1. How it measures

`backend/speedtest/speedtest.sh <max_mb> <seconds>` uses `curl` against `speed.cloudflare.com`.

1. **Latency:** 5 TCP connections; the median connection time is reported.
2. **Download:** a 0.5 MB transfer estimates the speed. Then one transfer is sized to last about the chosen time, never above the data limit.
3. **Upload:** the same, starting with 0.25 MB.

**Mbps = bytes × 8 ÷ seconds ÷ 1,000,000.** These are mega*bits*: 8 Mbps is 1 MB/s. Seconds run from the request being sent to the last byte (download) or the server's answer (upload), so connection set-up is not counted. `curl -w` supplies bytes and times; `/proc/<pid>/io` supplies live progress. No sudo.

### When no figure is given

- **Upload not finished in time:** none, because part of it may only have reached a local buffer.
- **Server refuses (for example HTTP 429) or cannot be reached:** none; the real reason is shown.
- **Download cut off by the time limit:** a figure is given and marked, because every counted byte arrived.

## 2. Internet data

- The test never runs automatically. Dashboard Refresh does not start it either.
- The limit is 2 to 90 MB each way (default 25). The page states the total before you run. Protocol overhead adds a few percent on top.
- The test suite uses a local server and a recorded run, so it costs no internet data.

## 3. In the app

- **Speed test page:** data limit, target time, Run / Stop, live progress in real bytes, result with bytes and seconds, saved history (up to 200), and an explanation of the method and its limits.
- **Dashboard rows 07 and 08** show the last test with its real time, and turn STALE after one hour.
- History is stored in `%LOCALAPPDATA%\NetmanQT\Assay\speedtest_history.json`.

## 4. Real results on this machine

| Limit each way | Download | Upload | Latency | Data used |
|---|---|---|---|---|
| 8 MB | 28.8 Mbps (7.5 MB in 2.08 s) | 21.7 Mbps (6.9 MB in 2.54 s) | 23.6 ms | 15.2 MB |
| 3 MB, through the app | 19.9 Mbps (2.5 MB in 1.01 s) | 17.7 Mbps (2.2 MB in 0.99 s) | 28.3 ms | 5.4 MB |

The second run is lower. A shorter transfer is one likely reason, and the line also varies from minute to minute. Transfers under 3 s are therefore marked as a rough figure.

## 5. Known limitations

- One connection: very fast lines can measure below their full speed.
- One server: the result describes the path to it at that moment. Other devices on the connection lower it.
- `iperf3`, optional in the plan, is not used: it needs a server of your own and is not installed.
- No run has been compared with another speed test tool.
