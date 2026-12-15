# Phase 12 — Utilities Report

Date: 2026-12-15
Version: 0.12.0
Status: **Passed.** 154 of 154 Bash checks and 16 of 16 CTest entries.

## 1. What it does

| Tab | Content | Source |
|---|---|---|
| Calendar and clock | Month calendar with today highlighted and ISO week numbers; live clock, time zone and UTC | Qt, this PC's clock |
| System information | Operating system, kernel, hostname, processor, memory, swap, disks, uptime | `/etc/os-release`, `uname -srm`, `hostname`, `lscpu -J`, `free -b`, `df -B1`, `uptime -s` |
| Compare files | Side by side, with modified, removed and added lines marked by sign and colour; "Only differences" and "Next difference" | `cmp`, `diff` |

None of the commands needs sudo. Files are only read, never changed.

## 2. How file comparison works

- `cmp` compares byte by byte and gives the position of the first difference.
- `diff` marks each line as in both files, only in A, or only in B. The app pairs a removed line with the added line that replaces it and calls that **modified**.
- Special cases are named: identical, only the line endings differ (Windows CRLF, Unix LF), a missing last line break, binary files, and text files over 2 MB (compared, but not shown line by line).

## 3. A Phase 10 fault found and fixed

**Captures with more than a few hundred packets could not be listed.** The shared script helper passed results to `jq` as one command-line argument, and Linux limits an argument to 128 KB. Phase 10's tests used small captures, so they missed it. Results now go through standard input. Two new checks cover lists above that size, and lists that are cut at the row limit.

The same helper serves every page, so long results elsewhere are covered too.

## 4. Files

- `backend/utilities/system_info.sh`, `backend/utilities/compare.sh`
- `src/services/UtilitiesService.*`, `src/models/DiffModel.*`, `src/pages/UtilitiesPage.*`
- `tests/tst_utilities.cpp`, and one test in `tst_wslrunner` that runs both scripts in Ubuntu

## 5. Known limitations

- System information describes **Ubuntu in WSL**, not Windows: its memory is WSL's share, and its uptime starts with WSL.
- Files must be on a Windows drive or in Ubuntu. Network shares are refused with an explanation.
- Pairing of modified lines goes by position within a change. Text inside a line is not marked.

## 6. Not checked

- The look of the page was not reviewed on screen; that belongs to the visual pass.
- The "Choose…" file window was not clicked through. Typed and pasted paths use the same code.
