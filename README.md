# NetAssay

A network utility manager for Windows 11, written in C++ with Qt 6. The measuring is done by standard Unix tools running in Ubuntu on WSL 2, and every result is shown with the command that produced it.

![Dashboard](docs/images/dashboard.png)

## Features

| Page | What it does | Tools |
|---|---|---|
| Dashboard | The connection from the internet to this PC, network activity, a website check and recent results at a glance; ten key measurements with value, command, time and status behind one button | all of the below |
| Network | Interfaces, addresses, gateway, DNS, routes, traffic counters | `ip`, `/etc/resolv.conf` |
| Connections | Listening ports and active sockets, with filter and search | `ss` |
| Host monitor | Watches a list of hosts: online state, latency, availability | `ping` |
| Diagnostics | Ping, traceroute, forward and reverse DNS lookup, check of one port | `ping`, `traceroute`, `dig`, Bash `/dev/tcp` |
| Speed test | Download, upload and latency, with a data limit you set | `curl` |
| Packet analysis | Captures traffic, opens PCAP files, filters and decodes packets, and shows them flying on a map | `dumpcap`, `tshark` |
| Topology | A network **simulator**: build a network, follow a ping through it, or find a hidden mistake against the clock | none, pure C++ |
| Reports | Saves the session's measurements as TXT, JSON, HTML or PDF | none |
| Utilities | Calendar, clock, system information, file comparison, subnet calculator | `lscpu`, `free`, `df`, `diff`, `cmp` |

**Assay**, the assistant, is the round button on every page; drag her wherever she is not in the way. She explains in everyday words what the page shows, what the selected row means, what a message means and what to test next. Her answers are built in and use only the values on the page: no AI, and nothing leaves the PC. On the Topology page she can also simulate a broken cable, a failed router or a wrong gateway on a copy of your drawing.

![Assay explains the Dashboard](docs/images/assay.png)

Nothing is estimated. A value that was not measured says "Not tested" or "Unavailable", and a failed command shows its real error.

The app has a light and a dark appearance and can follow the Windows setting. Press Ctrl+K to jump to a page or test a host.

| Packet analysis | Topology (simulated) | Dark appearance |
|---|---|---|
| ![Packet analysis](docs/images/packet-analysis.png) | ![Topology](docs/images/topology.png) | ![Dark Dashboard](docs/images/dashboard-dark.png) |

**Guides:** [user guide](docs/USER_GUIDE.md) and [demo guide](docs/DEMO_GUIDE.md).

## Requirements

- Windows 11 with WSL 2 and Ubuntu (the app looks for the name `Ubuntu`; the settings can change it)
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

A normal build leaves the tests out, so that it stays quick. Build them first:

```powershell
cmake --build --preset mingw-debug --target all_tests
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
src/assistant/  Assay: what a page shows as data, and the explanations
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

## Setup program for PCs without Qt

```
python packaging/package.py "<output folder>"
```

This builds `NetAssay-Setup-<version>.exe`. It contains Qt, installs for the current
user without administrator rights, and adds an uninstaller. Ubuntu in WSL 2 is still
needed for measuring: **Prepare Ubuntu**, offered at the end of the setup and in the
Start menu, installs Ubuntu if it is missing, and the tools. The script needs Python
with Pillow, the Qt kit from `CMakePresets.json` and the C# compiler that is part of Windows.

## Use of AI

NetAssay was built with the help of an AI assistant (Claude). The author chose the
features, tested the program and directed the design. How it was built is described in
[docs/DEVELOPMENT_LOG.md](docs/DEVELOPMENT_LOG.md).
