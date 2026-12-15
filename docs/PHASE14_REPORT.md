# Phase 14 — Integration and Testing Report

Date: 2026-12-15
Version: 0.14.0
Status: **Passed.** 171 of 171 Bash checks, and 18 of 18 CTest entries in both the debug and the release build.

## 1. Faults found and fixed

| Fault | What you would have seen | Fix |
|---|---|---|
| **Crash on closing** | Closing the window while the host monitor was running crashed the app | The script runner is now destroyed after everything that uses it |
| **Start-up race** | Opening another page in the first second left Internet reachability, latency and packet loss at "Not tested" | Each first value is now requested on its own |
| **Pings after a crash** | If the app was killed (Task Manager), its monitor kept pinging in Ubuntu for up to an hour | Windows now ends the scripts together with the app |
| **Unclear message** | When WSL stopped, the reason was only "exit code 1" | The message now says that WSL may have been stopped |

## 2. New automatic tests

`tests/tst_integration.cpp` uses the real window and the real backend:

- Every button on every page is connected to something.
- A first session: all pages are opened while results still arrive, and the report then holds the eight sections that were measured.
- 20 quick refreshes in a row do not pile up work.
- A missing Ubuntu, and a missing `backend` folder: every section shows an error and none shows a value.
- The window is closed at four different moments of the start-up, with the monitor running.

`backend/tests/run_all.sh` now takes each Unix tool away in turn: `ip`, `ping`, `traceroute`, `ss`, `curl`, `tshark`, `dumpcap`, `capinfos`, `cmp`, `diff` and `jq`. Each script must end with exit code 3 and name the missing tool. Without `lscpu` and `dig`, the scripts must still give their other results and say what is missing.

## 3. Checks made by hand with the real program

| Check | Result |
|---|---|
| Close the window while monitoring two hosts | Exit code 0, no script left in Ubuntu |
| Kill the app | No script left in Ubuntu |
| Stop WSL while monitoring | The app keeps running and resumes monitoring by itself after its 10-second pause |

## 4. Running everything

```powershell
ctest --preset mingw-debug
```

```powershell
ctest --preset mingw-release
```

```powershell
wsl -d Ubuntu --exec bash /mnt/c/Users/user/Desktop/NetmanQT/backend/tests/run_all.sh
```

## 5. Known limitations

- The tests ran on one computer, with NAT networking. Mirrored networking was not tried.
- Very long sessions (many hours) were not tested.
- `tst_page_widths` opens a window for a moment, because it needs the real fonts.

## 6. Still not checked

- The look of the pages built since Phase 11 and of the HTML report (visual pass).
- The Open and Save file windows, clicked by a person.
- "Open in Wireshark": Wireshark for Windows is not installed.
- Running the app without the development tools on the PATH, and on another computer (Phase 15).
