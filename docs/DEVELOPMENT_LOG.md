# Development log

How NetAssay was built, step by step, and the faults found on the way. The numbers
are those of the day; current results are in the README.

## Use of AI

NetAssay was built with the help of an AI assistant (Claude). The author chose the
features, tested the program and directed the design.

## 1. Checking the environment

- Qt 6.12 with MinGW, CMake and Ninja; WSL 2 with Ubuntu 26.04.1 LTS.
- A probe showed that `QProcess` can call a Bash script through `wsl.exe`: arguments arrive
  literally (`x; rm -rf ~` stays one argument) and the exit status is kept.
- A call takes about 0.1 s when Ubuntu is awake and a few seconds after a pause.

## 2. Program frame and look

- CMake project with one library for the program and its tests.
- Sidebar with grouped pages, page headers, status signs, and states for empty, loading,
  error and unavailable. A value that was not measured shows words and never a number.

## 3. Connection to Ubuntu

- `backend/lib/common.sh`: one JSON envelope for every script, error codes, validators.
- `WslRunner`: argument lists only, scripts only from `backend/`, a time limit in Linux and a second one in Qt.

| Fault | Cause | Correction |
|---|---|---|
| The environment check took 5.8 s | One `jq` process per tool, 22 in total | One `jq` call for all: about 1 s |
| Messages of `wsl.exe` were unreadable | It prints UTF-16 | `WSL_UTF8=1` |

## 4. Network

- `ip` as JSON, subnet arithmetic in `jq`, rates from two real samples.
- The page says that these are the interfaces of Ubuntu, not those of Windows.

## 5. Diagnostics

- Ping, traceroute and DNS lookup; later a port check with Bash's `/dev/tcp`.

| Fault | Cause | Correction |
|---|---|---|
| `1.2.3` was accepted as a host name | `ping` reads it as 1.2.0.3 | The last part of a name may not be only digits |
| Errors of `dig` were lost | That part ran in a subshell | Errors are collected outside it |

## 6. Host monitor

- One long-lived script prints a line of JSON per check; hosts are checked in parallel.
- It stops itself after an hour and is started again, so nothing can run forever.

| Fault | Cause | Correction |
|---|---|---|
| Monitoring never started | It asked for a longer time than the runner allowed | Streams may last up to two hours; a refusal stops the monitor and is shown |

## 7. Connections

- `ss -H -tunap` with filters and search. Processes of other users are marked as hidden.

| Fault | Cause | Correction |
|---|---|---|
| TIME-WAIT was shown as "other user" | Such sockets have no process at all | Shown as closed, with no owner |

## 8. Speed test

- Real transfers with `curl`, sized by a short first transfer and never above the data limit.
- No figure for an upload that did not finish, because part of it may only be in a buffer.
- The server refuses most sizes between 10 and 20 MB, so the test then uses 10 MB.

## 9. Packet analysis

- `dumpcap` captures, `tshark` decodes. Files can be read without the right to capture.

| Fault | Cause | Correction |
|---|---|---|
| Long packet lists failed | Linux limits one argument to 128 KB | Results go through standard input |

## 10. Topology simulator

- Addressing, ARP, switching, routing and the way back, in plain C++. No times are shown,
  because a simulation has none to measure.

## 11. Utilities and reports

- Calendar, system information, file comparison, subnet calculator.
- Reports as text, JSON, HTML and PDF. They contain only what was really measured.

## 12. The whole program

| Fault | What happened | Correction |
|---|---|---|
| Crash on closing | The runner was destroyed too early while the monitor ran | It now ends after everything that uses it |
| Start-up race | Opening another page at once left values at "Not tested" | Each first value is requested on its own |
| Pings after a crash | The monitor kept running in Ubuntu for up to an hour | Windows ends the scripts together with the program |

## 13. New look, Assay and more

- New colours, icons and tables, a dark appearance, settings and quick jump (Ctrl+K).
- Assay, the assistant with built-in explanations; simulated faults, challenges and more example networks.
- Hover cards with a glossary, a map of captured packets, an adjustable Dashboard.
- A setup program for PCs without Qt.
- The Topology page rebuilt as a network editor: device strip, toolbar, inspector and a panel with steps, problems and output.

## Still open

- Click through the Open and Save windows, and try "Open in Wireshark".
- Try the setup program on a second PC.
- Speed test over several connections.
