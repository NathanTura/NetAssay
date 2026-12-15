# Phase 8 — Connections and Listening Ports Report

Date: 2026-12-15
Version: 0.8.0
Status: **Passed.** 99 of 99 Bash checks, 11 of 11 CTest entries, 0 compiler warnings.

## 1. What was built

| Part | What it does |
|---|---|
| `backend/connections/sockets.sh` | Runs `ss -H -tunap`: every TCP and UDP socket with its state, queues, addresses and ports, plus the owning process where Linux allows it. Handles `127.0.0.53%lo:53` (zone), `[::1]:323` (IPv6) and `*:18081` (any address). Never uses sudo. |
| `ConnectionsService`, `SocketModel` | Parsing, and a table that sorts ports as numbers. |
| `ConnectionsPage` | Show all / listening / established / other states; search by port, address or process; sortable columns; Refresh; loading, error and STALE states; a note on what is hidden and why. |
| Dashboard row 09 | Listening TCP sockets, from the same script. 7 of 10 rows are now real. |

### The command

`ss -H -tunap`: `-t` TCP, `-u` UDP, `-n` numbers instead of names, `-a` every state, `-p` process, `-H` no header. No sudo is needed to list sockets.

- **LISTEN** is a TCP socket waiting for connections. **UNCONN** is its UDP counterpart, because UDP has no connections.
- **ESTAB** is an open connection. **TIME-WAIT** is one that was closed recently.
- **Send-Q** on a listening TCP socket is the backlog limit, not queued data (the tooltip says so).

`lsof -i`, also named in the brief, is not used: without root it has the same restriction as `ss -p`, so it would add nothing.

## 2. Who owns a socket

| Shown | Meaning |
|---|---|
| a process name and PID | the socket belongs to your own user |
| Hidden (needs root) | it belongs to another user or the system; Linux reveals the process only to root |
| None (closed) | TIME-WAIT: the program is gone and only the kernel keeps the entry |

## 3. Problems found and fixed

1. **A false claim.** TIME-WAIT sockets were first labelled "Hidden (other user)". They have no process at all. Fixed in the script, the table, the note and the counts.
2. **Pages too wide for a 900 px window.** Connections and, since real data arrived, the Dashboard squeezed the sidebar. `PageHeader` now moves its values below the title when there is no room. A new test checks every page with the real Windows fonts.
3. **The sidebar needed a scrollbar at 900x580** since Phase 4 added "Check again". The old test missed it because its window had no backend footer. Rows are tighter, and the test now includes that footer.
4. **A Phase 7 side effect.** The developer `--monitor` screenshot option had saved its four test hosts in the user's real settings. That file was removed, and the option now uses a separate settings folder.
5. **Deprecated Qt calls** in the filter were replaced. The minimum Qt version is now 6.10.

## 4. Tests

- **Bash (+9):** the script is run against a listener, a UDP socket and an established connection that the test opens itself; counts add up; hidden processes are reported; TIME-WAIT has no owner; arguments are rejected.
- **`tst_connections`:** recorded real output, own and hidden processes, TIME-WAIT, numeric sorting, filters, page states, Dashboard row 09.
- **`tst_wslrunner` (+1):** the real script through the real runner.
- **`tst_page_widths` (new entry):** page widths and the sidebar at the minimum window size, with real fonts. It opens a window briefly.

## 5. Known limitations

- These are Ubuntu's sockets, not those of Windows programs.
- The list is a snapshot; it is read on opening the page and on Refresh. Very short connections can be missed.
- At 900 px the table scrolls sideways to reach the Process column.
