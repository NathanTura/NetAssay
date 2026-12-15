# Phase 1 — Environment Verification Report

Date: 2026-12-15
Status: **Verified, with 3 open items that need your action** (see the end).

Everything below was measured on this machine. Nothing is assumed.

---

## 1. Existing project

| Item | Finding |
|---|---|
| `C:\Users\user\Desktop\Netman` | **Does not exist.** The brief names this folder; the session runs in `NetmanQT`. Needs your decision. |

## 2. Windows toolchain

| Component | Path | Version | Verdict |
|---|---|---|---|
| Qt | `C:\Qt\6.12.0\mingw_64` | 6.12.0 | OK |
| Qt modules | Core, Gui, Widgets, Network, Charts, Svg, Test, Concurrent, UiTools, LinguistTools | — | OK. Includes QtTest for automated tests and QtCharts for graphs. |
| Qt Creator | `C:\Qt\Tools\QtCreator\bin\qtcreator.exe` | 20.0.2 | OK (not on PATH, which is fine) |
| Compiler (Qt kit) | `C:\Qt\Tools\mingw1310_64\bin\g++.exe` | GCC 13.1.0, x86_64-w64-mingw32 | OK, **use this one** |
| CMake (Qt bundled) | `C:\Qt\Tools\CMake_64\bin\cmake.exe` | 3.30.5 | OK, **recommended** |
| Ninja (Qt bundled) | `C:\Qt\Tools\Ninja\ninja.exe` | 1.12.1 | OK |
| VS Code | on PATH | — | OK |
| Git | on PATH | — | OK |

### Toolchain hazards found

1. **`C:\MinGW\bin\g++.exe` is on PATH.** It is MinGW.org GCC **6.3.0, 32-bit** (`mingw32`). It cannot build Qt 6 (64-bit, needs C++17). If CMake picks it up you will see linker errors against Qt libraries. Qt Creator's kit avoids it automatically. On the command line, always pass `-DCMAKE_CXX_COMPILER=C:/Qt/Tools/mingw1310_64/bin/g++.exe` or put the Qt paths first in PATH.
2. **`cmake` on PATH is 4.4.0-rc1**, a release candidate. Prefer the Qt-bundled 3.30.5 for a stable assignment build.

### Build proof

A minimal Qt program (`tools/env-check/qprocess_probe/`) configured, compiled and linked with Qt's CMake + Ninja + MinGW 13.1:

```
[3/4] Building CXX object CMakeFiles/qprobe.dir/main.cpp.obj
[4/4] Linking CXX executable qprobe.exe
```

(The `Could NOT find WrapVulkanHeaders` message during configure is harmless: we do not use Vulkan.)

## 3. WSL 2 and Ubuntu

| Item | Finding |
|---|---|
| WSL | 2.6.1.0, kernel 6.6.87.2-microsoft-standard-WSL2, WSLg 1.0.66 |
| Distros | `docker-desktop` (**default**, `*`), `Ubuntu` (version 2) |
| Ubuntu | **26.04.1 LTS (Resolute Raccoon)** |
| User | `user`, member of `sudo`, `adm` |
| sudo | Requires a password, so Claude cannot run `sudo` for you |
| systemd | Enabled (`/etc/wsl.conf: systemd=true`), PID 1 = systemd |
| Networking mode | **NAT** (no `%USERPROFILE%\.wslconfig`) |

**Critical finding: the default distro is `docker-desktop`, not Ubuntu.** A bare `wsl bash …` would run in Docker's minimal VM. The application must always call `wsl.exe -d Ubuntu …`. The distro name will be a setting, not a hard-coded string.

### Unix utilities

| Present | Missing |
|---|---|
| bash, ip, ss, ping, traceroute, dig, nslookup, getent, lsof, curl, wget, **jq**, diff, cmp, lscpu, free, df, uptime, hostnamectl, timeout, nproc, awk, sed, python3, setcap, getcap | **tshark, dumpcap, capinfos, editcap** (Wireshark CLI), tracepath, iperf3, speedtest-cli |

Package availability (checked with `apt-cache policy`, no install performed):

| Package | Candidate |
|---|---|
| `tshark` | 4.6.4-1 (universe) |
| `wireshark-common` | 4.6.4-1 |
| `iperf3` | 3.20-2 |

### Permissions that matter

| Capability | Finding | Consequence |
|---|---|---|
| `ping` | `cap_net_raw=ep`, `ping_group_range=0 2147483647` | Ping works **without sudo** |
| `traceroute` | default UDP mode | Works without sudo. `-I` (ICMP) and `-T` (TCP) need root. |
| `ss -p` | — | Shows process names only for your own processes unless run as root |
| `dumpcap` | not installed | Live capture needs `cap_net_raw,cap_net_admin` on dumpcap (the Ubuntu package can set this for the `wireshark` group) |

### Current network view from inside WSL (real output)

```
lo    UNKNOWN  127.0.0.1/8 10.255.255.254/32 ::1/128
eth0  UP       172.18.151.254/20 fe80::215:5dff:fec2:765d/64
default via 172.18.144.1 dev eth0 proto kernel
nameserver 10.255.255.254
```

The app must explain this honestly:
- `172.18.144.1` is the **Hyper-V virtual switch on your Windows host**, not your home router.
- `10.255.255.254` is **WSL's DNS-tunneling proxy**, not your real DNS server.
- `eth0` is a **virtual NIC**. Its MAC (`00:15:5d:…`) is a Hyper-V MAC, not your Wi-Fi card's.

## 4. Windows ↔ WSL communication (the core of the architecture)

### Test

`qprobe.exe` is a real Qt program. It used `QProcess` to start
`wsl.exe -d Ubuntu --exec /usr/bin/bash <script> <args…>` with deliberately hostile arguments.

### Real result

```
elapsed_ms=2762 exitStatus=0 exitCode=7
stdout={"argc":6,"args":["plain","two words","x; rm -rf ~","$(whoami)","\"quoted\"","back\\slash"]}
stderr=this goes to stderr
json_ok=1 argc=6
```

What this proves:
1. **No shell injection.** `x; rm -rf ~` and `$(whoami)` arrived as plain text. `--exec` bypasses the login shell's command-line parsing, so each `QStringList` item becomes exactly one `$1`, `$2`, ….
2. **The exit code survives** the Windows/Linux boundary (the script exited 7, Qt saw 7).
3. **stdout and stderr stay separate.** JSON goes on stdout, diagnostics on stderr.
4. **UTF-8 JSON from Bash parses** in `QJsonDocument`.

### Counter-example (why `--exec` matters)

Passing the same idea as one inline string through PowerShell → `wsl.exe` failed:
`/bin/bash: -c: line 1: syntax error near unexpected token '('`.
That is the string-concatenation trap the app avoids by design.

### Latency

| Call | Time |
|---|---|
| Cold start (VM was stopped) | ~2,760 ms |
| Warm `wsl -d Ubuntu --exec true` (4 runs) | 117, 96, 103, 101 ms |

Consequence: one-shot calls are fine for user actions. The host monitor must **not** spawn `wsl.exe` per host per second. It will run one long-lived Bash loop that streams one JSON line per result (NDJSON).

### Noise to tolerate

On a cold start `wsl.exe` printed `Failed to start the systemd user session for 'user'` to stderr, and `ps` printed `your 131072x1 screen size is bogus`. Neither was an error of our script. Rule for the app: **success is decided by exit code + valid JSON on stdout, never by "stderr is empty".**

## 5. Repository review

### wireshark/wireshark
- A read-only GitHub mirror of the official GitLab repository. GPL-2.0. Active (last push 2026-12-14).
- Useful here as **documentation and the source of truth**. We do not compile it: Ubuntu ships TShark 4.6.4 as a package.
- Licensing: our app will **run** `tshark` as a separate program and read its output (`-T json`, `-T fields`, `-T pdml`). We do not link to Wireshark libraries (libwireshark) and do not redistribute its binaries. That keeps our code independent of the GPL. If we ever linked libwireshark or bundled its binaries, GPL-2.0 obligations would apply.

### bkerler/tshark
- **What it really is:** build instructions and sources for cross-compiling **Wireshark 2.0.12 TShark for Android ARM64** with Android NDK r10e. Last push: **2017-04-18**. Its README even tells you to clone a different fork (`hasanbulat/tshark`).
- **It is not** the official TShark distribution, and not a TShark wrapper or library.
- **Does it apply to x86-64 WSL? No.** Its binaries target `aarch64-linux-android`, which cannot run on x86-64 Linux. Rebuilding it for x86-64 would give us a 2016 Wireshark, about 10 years old and missing many security fixes.
- **Verdict: not used.** We use Ubuntu's `tshark` 4.6.4 package. It is cited in the report as evaluated and rejected, with the reasons above.

### Npcap on Windows
`C:\Windows\System32\Npcap` exists, but the Windows Wireshark app is **not** installed. That matters for "Open in Wireshark" (see the plan, section 6).

## 6. Open items that need your action

1. **Folder decision:** build the project in `C:\Users\user\Desktop\NetmanQT` (where it is now) or in `...\Desktop\Netman` (named in the brief).
2. **Install the missing Linux packages** (needs your sudo password):
   ```bash
   sudo apt update
   sudo apt install -y tshark iputils-tracepath iperf3
   ```
   When the TShark installer asks *"Should non-superusers be able to capture packets?"*, choose **Yes**. Then:
   ```bash
   sudo usermod -aG wireshark "$USER"
   ```
   and in PowerShell: `wsl --terminate Ubuntu` so the group membership takes effect.
3. **Optional:** install Wireshark for Windows (from wireshark.org) if you want the "Open in Wireshark" button to open the Windows desktop app. Without it, we fall back to Linux Wireshark through WSLg (`sudo apt install wireshark`) or show "Wireshark not installed".

Verification commands to run after item 2 (expected output in brackets):
```bash
tshark --version | head -1          # [TShark (Wireshark) 4.6.4 ...]
id -nG | grep -o wireshark          # [wireshark]
getcap /usr/bin/dumpcap             # [/usr/bin/dumpcap cap_net_admin,cap_net_raw=eip]
tshark -D                           # [1. eth0 ... and lo, any, etc.]
```
