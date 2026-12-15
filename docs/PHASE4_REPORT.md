# Phase 4 — WSL Communication Report

Date: 2026-12-15
Version: 0.4.0
Status: **Passed.**
- 20 of 20 Bash checks pass.
- 6 of 6 QtTest suites pass, including 20 integration tests against the real Ubuntu, with 0 skipped.
- The build has 0 warnings.

## 1. What was built

```
Qt GUI thread                                   Ubuntu (WSL 2)
─────────────                                   ──────────────
EnvironmentService.check()
  └─ WslRunner.run({"system/env_check.sh"})     
       validate (allow-listed path, args, timeout)
       QProcess: wsl.exe -d Ubuntu --exec  ───▶ /usr/bin/timeout --kill-after=2 30
                 (WSL_UTF8=1)                     /usr/bin/bash /mnt/c/…/backend/system/env_check.sh
       readyRead → buffer  ◀── stdout: ONE JSON envelope     (built by lib/common.sh with jq)
                           ◀── stderr: diagnostics
       finished → classify(exit code, envelope)
  ◀─ callback(ScriptResult) → EnvironmentInfo → Rail, Dashboard, status bar
```

| File | Role |
|---|---|
| `backend/lib/common.sh` | Envelope helpers: `nm_init`, `nm_add_source`, `nm_add_error`, `nm_require_tool`, `nm_emit`, `nm_fail`, plus exit-code constants. All JSON is built with `jq --arg`, never by hand. If `jq` is missing, the library prints a fixed error envelope and exits with code 3. |
| `backend/system/env_check.sh` | The first real script. It reports the distro (`/etc/os-release`), kernel and host (`uname`), user and groups (`id`), WSL detection (`/proc/sys/kernel/osrelease`), networking mode (`wslinfo --networking-mode`), the init process (`/proc/1/comm`), 22 tools (`command -v`), ping capability (`getcap`, `ping_group_range`), and TShark with its capture permission (`tshark --version`, `getcap dumpcap`, `-x` test). It never needs sudo and runs in about 1 s. |
| `backend/tests/run_all.sh` | 20 Bash checks. |
| `backend/tests/fixtures/*.sh` | Test-only scripts: echo arguments, fail with a given exit code, print invalid JSON, sleep. |
| `src/core/BackendConfig.*` | The distro (always named explicitly, never the WSL default), backend folder discovery, and Windows → WSL path conversion. |
| `src/core/WslRunner.*` | The asynchronous QProcess runner. It validates requests, enforces a timeout on both sides, queues runs (4 at most at once), caps output at 16 MB, cancels on request, kills all children on exit, and classifies every result. |
| `src/core/Logger.*` | The file log `%LOCALAPPDATA%\NetmanQT\Assay\logs\assay.log`, rotated at 1 MB. It records every command run and its outcome. |
| `src/services/EnvironmentService.*` | Runs `env_check` and parses the envelope into `EnvironmentInfo`. |
| `src/services/BackendContext.*` | Owns the runner and services. It is created in `main()`; tests can build a window without it. |
| UI | The rail footer shows the real backend state plus a **Check again** button. The Dashboard header shows the verified distro and the last check time. Dashboard row 10 (TShark) is now a real measurement. The status bar reports how long the check took and which tools are missing. |

## 2. Result classification (`ScriptResult::Outcome`)

| Outcome | When | Example from the tests |
|---|---|---|
| `ok` | Exit code 0 and a valid envelope (status `ok` or `partial`) | `env_check`: `partial`, because 3 Wireshark tools are missing |
| `script-error` | The script exited non-zero; the message comes from the envelope's `errors` | `fixture asked to fail with code 5` |
| `timeout` | `timeout(1)` exited 124 or 137, or the Qt watchdog killed `wsl.exe` | A `sleep 37` script with a 2 s limit |
| `invalid-output` | stdout is not an envelope (or is over 16 MB) | `script output is not a JSON envelope: this is not json {` |
| `wsl-unavailable` | `wsl.exe` exited with -1, or printed a `Wsl/…` error code | `There is no distribution with the supplied name. Error code: Wsl/Service/WSL_E_DISTRO_NOT_FOUND` |
| `start-failed` | `wsl.exe` itself could not be started | `Process failed to start: The system cannot find the file specified.` |
| `rejected` | Refused before anything ran: a path outside `backend/`, shell syntax in the name, a missing file, control characters in an argument, a timeout under 1 s or over 600 s | `script name '/etc/passwd' is not an allowed backend path` |
| `cancelled` | `cancel(id)` was called | A `sleep 31` script cancelled after 0.5 s |

## 3. Security decisions

- **Argument lists only.** The C++ side never builds a command string. The test passed these 12 arguments and every one came back byte for byte: `x; rm -rf ~`, `$(whoami)`, `` `id` ``, both kinds of quote, `back\slash`, `trailing\`, `*`, `--help`, `Grüße ✓`, and an empty string.
- **An allow-list for script names.** The pattern is `^[a-z0-9_]+(/[a-z0-9_]+)*\.sh$`, and the file must exist inside `backend/`.
- **No control characters in arguments.** A newline could break the Windows → WSL command line, so it is rejected.
- **Two timeouts.** `timeout --kill-after=2` stops the script inside Linux, and a Qt watchdog (the limit + 5 s) kills `wsl.exe` if that ever fails. The test confirmed **no process is left running** in Ubuntu after a timeout or a cancel.
- **The distro is always explicit (`-d Ubuntu`).** The default WSL distro on this machine is `docker-desktop`.

## 4. Problems found and fixed during the phase

| Problem | Cause | Fix |
|---|---|---|
| `env_check` took 5.8 s | It started one `jq` process per tool (22 in total) | One `jq` call over tab-separated rows, which cut it to about 1 s |
| Bash test 2 failed | The test put hostile text into *code* (`bash -c`), so the test shell expanded `$(whoami)` itself | The hostile text is now passed as *data*, through an environment variable |
| An empty argument disappeared | PowerShell 5.1 drops empty arguments to native programs | Not an app bug. QProcess passes them correctly, and the integration test proves it |
| Unreadable `wsl.exe` errors | `wsl.exe` prints its own messages in UTF-16 | The runner sets `WSL_UTF8=1` |
| A QtTest compile error | `QTRY_VERIFY` only works inside functions that return `void` | An explicit wait loop with `QTest::qWait` |
| The UNAVAILABLE stamp was clipped | The Status column was sized for "NOT TESTED" | The width is now computed from the widest stamp |
| A WSL error spilled onto two lines in a cell | The message contained a newline | Messages are reduced to one line with `simplified()` |
| The rail ornament overlapped a tall footer | The band was only redrawn on resize | It is redrawn whenever the footer text changes |

## 5. Tests and real results

**Bash** (`bash backend/tests/run_all.sh` inside Ubuntu): `All 20 checks passed.`

**QtTest** (`ctest --preset mingw-debug`): `100% tests passed, 0 tests failed out of 6`, taking 14.2 s in total.

| Suite | Count | Checks |
|---|---|---|
| tst_mainwindow | 15 | Shell and navigation (unchanged) |
| tst_design_system | 16 + 16 contrast rows | Design system (unchanged) |
| tst_dashboard | 11 | Dashboard (unchanged) |
| **tst_wslpaths** | 9 path cases + 3 | `C:\…` → `/mnt/c/…`, `\\wsl.localhost\…` → `/…`, network shares refused, backend folder found, distro is never the default |
| **tst_environment** | 9 | The recorded real `env_check` output is parsed correctly. Missing tools match the errors. Missing TShark becomes **Unavailable**, never 0. Present TShark gives its version. Untrustworthy envelopes are rejected. A failed check marks the row **Failed** with the real message. |
| **tst_wslrunner** | 20 | A real Ubuntu run, hostile arguments, non-zero exit, invalid JSON, timeout (with no leftover process), unknown distro, missing `wsl.exe`, 8 rejected request types, the GUI stays responsive (at least 20 timer ticks during a 2 s script), 6 parallel runs, cancel |

- **Normal start:** the rail reads "Connected · Ubuntu 26.04.1 LTS · NAT networking"; the Dashboard shows "Ubuntu 26.04.1 LTS · verified"; row 10 is **UNAVAILABLE**, because TShark is not installed; the status bar reads "Environment check finished in 1.0 s: missing tshark, dumpcap, capinfos."
- **`--distro NoSuchDistro`:** the rail reads "Failed (wsl-unavailable): There is no distribution with the supplied name."; row 10 is **FAILED** with the real message; this took 86 ms.

## 6. Known limitations

- **`wsl.exe` is slow on a cold start.** The first call after WSL has been idle takes about 3–5 s; later calls take about 0.1 s plus the script's own time. The environment check timeout is 30 s for this reason.
- **The backend folder is located through the source tree during development.** A deployed app needs `backend/` next to the executable, which is part of Phase 15.
- **The distro can be changed only on the command line (`--distro`).** A settings page would need QSettings, which is planned later.

## 7. How to run it yourself

```powershell
wsl -d Ubuntu --exec bash /mnt/c/Users/user/Desktop/NetmanQT/backend/tests/run_all.sh
```
```powershell
wsl -d Ubuntu --exec bash /mnt/c/Users/user/Desktop/NetmanQT/backend/system/env_check.sh
```
```powershell
C:\Qt\Tools\CMake_64\bin\ctest.exe --preset mingw-debug
```
