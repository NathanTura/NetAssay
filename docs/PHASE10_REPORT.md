# Phase 10 — Packet Analysis Report

Date: 2026-12-15
Version: 0.10.0
Status: **Passed.** 138 of 138 Bash checks, 13 of 13 CTest entries, and real captures on `lo` and `eth0`.

## 1. What it does

- Lists the interfaces that can be captured and captures on one of them, with a time limit (1–300 s), a packet limit and an optional capture filter.
- Shows the packet count, time and size while capturing. **Stop** ends early and keeps what was captured.
- Saves each capture as PCAPNG in `Documents\Assay captures`. An existing file is never overwritten.
- Opens PCAP and PCAPNG files made elsewhere.
- Lists packets: time, source and destination with ports, protocol, length, TCP flags, DNS name, HTTP request or status, TLS server name, and TShark's description.
- Filters with Wireshark display-filter syntax. A wrong filter shows TShark's own error and leaves the list as it was.
- Shows the protocol tree and raw bytes of the selected packet.
- Saves a copy of the capture, or opens it in Wireshark for Windows if that is installed.

## 2. How it works

| Script | Commands | Purpose |
|---|---|---|
| `interfaces.sh` | `tshark -D` | Real interfaces only. TShark's extra entries are left out, including `randpkt`, which generates random packets. |
| `capture.sh` | `dumpcap -i … -f … -a duration:… -c … -w …` | Capture to a file, with NDJSON progress |
| `read.sh` | `capinfos`, `tshark -r … -Y … -T fields` | Packet list |
| `details.sh` | `tshark -r … -T pdml`, `tshark -r … -x` | Protocol tree and raw bytes of one packet |

All are in `backend/packet_analysis/`. In the app: `PacketService`, `PacketModel`, `PacketPage`.

**Stop** works by creating a small `<capture>.stop` file. The script sees it and ends `dumpcap` politely, so the packets are kept.

### Capture filter and display filter

| | Capture filter | Display filter |
|---|---|---|
| Decides | what is **saved** | what is **shown** |
| Afterwards | left-out packets are gone | can be changed at any time |
| Syntax (BPF / Wireshark) | `tcp port 443` | `tcp.port == 443` |

### Permission

Capturing needs the Linux capabilities `cap_net_raw` and `cap_net_admin`. Ubuntu's package gives them to `dumpcap` for members of the `wireshark` group. The app never uses sudo. Reading a file needs no capture permission.

### Errors that are kept apart

Missing tool, no permission, unknown interface, wrong capture filter, wrong display filter, and unreadable file each have their own code and message.

## 3. Real results

| Check | Result |
|---|---|
| `lo`, started with the button in the app, 6 s, filter `icmp` | 22 packets, none dropped |
| `eth0`, 3 pings to 1.1.1.1 | 6 packets (3 requests, 3 replies), none dropped |
| Own HTTP request and DNS lookup | Decoded as `GET /index.html`, status 200, `example.com` |
| Display filter `tcp.port ==` | "Unexpected end of filter expression." |
| Unprivileged user (`nobody`) | Capture refused with the fix explained; opening a file still works |

The recorded test file `tests/fixtures/loopback_recorded.pcapng` holds only traffic made for the test.

## 4. Commands

```bash
wsl -d Ubuntu --exec bash /mnt/c/Users/user/Desktop/NetmanQT/backend/tests/run_all.sh
```

```powershell
ctest --preset mingw-debug
```

## 5. Known limitations

**Corrected in Phase 12:** in 0.10.0 and 0.11.0, captures with more than a few hundred packets could not be listed. See [PHASE12_REPORT.md](PHASE12_REPORT.md).

- **Only Ubuntu's traffic is visible.** WSL has its own virtual network card, so Windows programs such as the browser do not appear.
- The list shows at most 2,000 packets. The page says so when there are more; a display filter narrows it.
- Encrypted content stays encrypted. For HTTPS, only details such as the server name can appear.
- "Save a copy" saves the whole file, not only the filtered packets.

## 6. Not tested

- The Open and Save file windows were not clicked through; the code that loads a file was tested directly.
- "Open in Wireshark" could not be tried, because Wireshark for Windows is not installed. The page says so when the button is pressed.
