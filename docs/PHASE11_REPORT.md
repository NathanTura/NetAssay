# Phase 11 — Topology Simulator Report

Date: 2026-12-15
Version: 0.11.0
Status: **Passed.** 15 of 15 CTest entries. No Bash scripts were added or changed.

**Everything on this page is SIMULATED.** It uses neither WSL nor the real network, and the page, the workspace and every ping result say so.

## 1. What it does

- PCs, laptops, servers, switches and routers: click to add, or drag onto the workspace.
- **Connect** two devices by clicking both, or by dragging from one to the other.
- Select a device or cable to change it: name, IP address, subnet mask, gateway, DNS server, router ports, static routes, cable on or off.
- **Send simulated ping:** lists every step and shows the packet travelling. Click a step to see just that one; **Replay** plays it again.
- **Problems** tab: checks the settings all the time. Clicking a problem selects the device.
- Undo and redo, open and save, and automatic keeping of the workspace between runs.
- Three examples: two networks with a router, two routers with static routes, and one with a fault to find.

## 2. What the engine simulates

| Topic | How |
|---|---|
| Addressing | Own network or not, by address and mask. Network and broadcast addresses are refused. |
| ARP | Broadcast to everyone on the segment, answer from the owner, remembered afterwards |
| Switching | Switches learn MAC address and port; the table is shown when a switch is selected |
| Routing | Most specific route wins; connected networks, static routes, default route |
| The way back | Calculated separately, so a missing return route gives "Request timed out" |
| DNS | A typed name is looked up at the sender's DNS server |
| Faults | Missing gateway, wrong mask, duplicate address, loose cable, routing loop and others, each with its reason |

**No times are shown.** A simulation has no latency to measure, so none is invented.

Left out on purpose: IPv6, VLANs, NAT, firewalls, DHCP, routing protocols and the spanning tree protocol.

## 3. Files

- `src/topology/Network.*`: devices, cables, file format, examples
- `src/topology/Simulator.*`: ping and the settings check
- `src/topology/TopologyView.*`: the workspace
- `src/pages/TopologyPage.*`: the page
- `tests/tst_topology.cpp`, `tests/tst_topologypage.cpp`

The engine has no user interface code, so it can be extended on its own. The workspace is kept in `%LOCALAPPDATA%\NetmanQT\Assay\topology.assay.json`. A file that cannot be read is never overwritten.

## 4. Problems found by the tests and fixed

- A loop of switches was not reported when the check started inside the loop.
- Closing the window with a device selected crashed the app.
- The page was too wide for the smallest window.

## 5. Not checked

- **The look of the page was not reviewed on screen.** This was the user's decision, because the visual pass will redo the interface.
- The Open and Save file windows were not clicked through; loading and saving themselves are tested.
