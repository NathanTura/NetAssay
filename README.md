# AssayNet

A network utility manager for Windows 11, written in C++ with Qt 6. The measuring is done by standard Unix tools running in Ubuntu on WSL 2, and every result is shown with the command that produced it.

## Features

| Page | What it does | Tools |
|---|---|---|
| Dashboard | Graphical overview of the connection, and ten key measurements with value, command, time and status | all of the below |
| Network | Interfaces, addresses, gateway, DNS, routes, traffic counters | `ip`, `/etc/resolv.conf` |
| Connections | Listening ports and active sockets, with filter and search | `ss` |
| Host monitor | Watches a list of hosts: online state, latency, availability | `ping` |
| Diagnostics | Ping, traceroute, forward and reverse DNS lookup | `ping`, `traceroute`, `dig` |
| Speed test | Download, upload and latency, with a data limit you set | `curl` |
| Packet analysis | Captures traffic, opens PCAP files, filters and decodes packets | `dumpcap`, `tshark` |
| Topology | A network **simulator**: build a network and follow a ping through it | none, pure C++ |
| Reports | Saves the session's measurements as TXT, JSON or HTML | none |
| Utilities | Calendar, clock, system information, file comparison | `lscpu`, `free`, `df`, `diff`, `cmp` |

Nothing is estimated. A value that was not measured says "Not tested" or "Unavailable", and a failed command shows its real error.

## Requirements

- Windows 11 with WSL 2 and a distribution named `Ubuntu`
- Qt 6.10 or newer with the MinGW 64-bit kit (developed with Qt 6.12)
- CMake 3.25 or newer, and Ninja

Install the tools in Ubuntu:

```bash
sudo apt install jq iproute2 iputils-ping traceroute bind9-dnsutils curl tshark
sudo usermod -aG wireshark $USER
```

Answer **Yes** when asked whether non-superusers may capture packets, then run `wsl --terminate Ubuntu` in PowerShell so the new group takes effect. The app itself never uses `sudo`.

## Build and run

`CMakePresets.json` expects Qt in `C:\Qt\6.12.0\mingw_64`. Change the paths there if yours differ.

**Qt Creator:** open `CMakeLists.txt`, choose the preset "Qt 6.12 MinGW 64 - Debug", then build and run.

**PowerShell:**

```powershell
cmake --preset mingw-debug
cmake --build --preset mingw-debug
$env:PATH = "C:\Qt\6.12.0\mingw_64\bin;$env:PATH"
.\build\mingw-debug\netman.exe
```

Qt's `bin` folder must come first on `PATH`.

## Tests

```powershell
ctest --preset mingw-debug
```

The Bash scripts have their own checks. Run them inside Ubuntu, from the project folder:

```bash
bash backend/tests/run_all.sh
```

## How it works

The app starts a script with `QProcess`, passing the arguments as a list and never as a shell command line:

```
wsl.exe -d Ubuntu --exec /usr/bin/timeout … bash backend/<script>.sh <arguments>
```

Each script checks its input, runs the Unix tool and prints JSON, which the app parses and displays. Every script has a time limit and runs in the background, so the window never freezes.

```
src/core/       running scripts, logging, input checks
src/services/   one service per feature: starts scripts, parses results
src/models/     table models
src/pages/      the pages
src/topology/   the network simulator
src/widgets/    shared interface parts
backend/        the Bash scripts and their tests
tests/          Qt tests
docs/           design notes and test reports
```

## Limitations

- WSL has its own virtual network card. Interfaces, ports and packet captures are those of Ubuntu, not of Windows programs.
- Capturing packets needs membership of the `wireshark` group. Opening a capture file does not.
- The speed test uses one connection to one server, so very fast lines can measure below their full speed.

Only capture traffic on networks you own or are allowed to analyse.
