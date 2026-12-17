# Demo guide

A presentation of about ten minutes, followed by questions you may be asked.

## Before you start

- Start the app once a few minutes early. The first start of WSL takes some seconds.
- Check that the foot of the sidebar shows Ubuntu with a green tick.
- Run one speed test if your connection allows it. It uses real data.
- In Host monitor, add `1.1.1.1`, `example.com` and `192.0.2.1`, then press **Start**. The last address is reserved for documentation, so it is always offline.
- Have a capture file ready: `tests/fixtures/loopback_recorded.pcapng`.

## The demo

| Time | Page | Show | Say |
|---|---|---|---|
| 1 min | Dashboard | Check a website, then All values; click a row | Every value names the command that measured it |
| 1 min | Network | Live traffic of eth0 | The values come from `ip -j addr`. WSL has its own network card |
| 2 min | Diagnostics | Ping `1.1.1.1`, then trace it | The trace shows the routers on the way; silent ones are normal |
| 1 min | Diagnostics | Look up `no-such-name.invalid` | A failure shows its real reason |
| 1 min | Host monitor | The online hosts and the offline one | One script checks all hosts at the same time |
| 1 min | Packet analysis | Open the capture file, press **HTTP**, click a packet | TShark decodes; the app displays |
| 2 min | Topology | Menu → Examples → "Find the fault" and press Run simulation. Repair it and run it again | This part is simulated and says so |
| 1 min | Reports | Tick **Leave out MAC addresses and hostname**, save a PDF | Only measured values are in it |

**If the internet fails:** Network, Connections, Packet analysis with the file, Topology, Reports and Utilities work without it. The failed tests then show how the app reports errors.

## Questions you may be asked

**Why WSL and not Windows commands?**
The assignment is about Unix tools. The app runs them in a real Ubuntu and reads their output.

**How does Qt talk to Ubuntu?**
`QProcess` starts `wsl.exe` with a Bash script and a list of arguments. The script prints JSON, and C++ parses it. See `src/core/WslRunner.cpp` and `backend/`.

**Can a user inject a command?**
Input is checked in C++ and again in Bash. It travels as a separate argument and is never joined into a command line. For example, `1.1.1.1; ls` is refused as a host name.

**What if a command never ends?**
Each script has a time limit in Ubuntu, and the app has a second one. Closing the app ends its scripts.

**Why does the window not freeze?**
`QProcess` works asynchronously. The result arrives as a signal.

**Does it use sudo?**
No. Capturing works through membership of the `wireshark` group.

**Why does the app not show my Wi-Fi address?**
WSL uses NAT. Ubuntu has a private address behind a virtual switch in Windows.

**How was it tested?**
With Qt tests, including some against the real Ubuntu, and with checks of the Bash scripts. See `docs/DEVELOPMENT_LOG.md`.

**What are its limits?**
It sees the network of Ubuntu only, and the speed test uses one connection to one server.
