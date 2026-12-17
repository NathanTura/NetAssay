# NetAssay user guide

NetAssay measures a network with Unix tools that run in Ubuntu on WSL 2. To install and start it, see the [README](../README.md).

## Read this first

- **The values belong to Ubuntu.** WSL has its own virtual network card, so addresses, ports and captured packets are those of Ubuntu, not of Windows programs.
- **Nothing is estimated.** Each result has one of six states:

| State | Meaning |
|---|---|
| OK | Measured |
| Pending | Being measured now |
| Stale | Measured earlier, too old to count as current |
| Failed | The command ran and reported a problem, which is shown |
| Unavailable | The value cannot be had here |
| Not tested | Nobody has measured it yet |

## Keyboard

| Keys | Action |
|---|---|
| Ctrl+1 to Ctrl+9, Ctrl+0 | Open a page |
| Ctrl+K | Quick jump: type part of a page name, or a host to ping, trace or look up |
| Ctrl+, | Settings |
| F1 | Open or close Assay; Esc closes her too |
| Ctrl+Z, Ctrl+Y | Undo and redo in Topology |

## Assay, the assistant

Click the round button, or press F1. Drag the button to any place in the window, with her window open or closed; it follows, and she is there again at the next start. Assay offers the questions that fit the open page, such as "What is my gateway?", "Is this result recent?" or "Find configuration mistakes". Select a row, a packet or a device first and she offers to explain it.

- She stays open while you change pages, and the earlier answers stay until you press **Clear** or close the app.
- Drag an edge of her window to resize it (the edges away from the button), or the title to move her. A double-click on an edge brings the normal size back.
- **Technical details** under an answer shows the values with their status, time and command. **Copy** takes all of it.
- Every answer names the page and the time of its values. She says when something is old, simulated or was never tested.
- She starts no real test. On the Topology page she can simulate (see there); everything else she only explains.
- The explanations are built in. She uses no AI and no internet, so you choose questions and do not type your own.

## Hover for an explanation

Rest the mouse on something you do not know, and a card explains it: the headings and states of a table, a port, the names in front of values, the parts of the Dashboard, a device or cable in the drawing. Where there are values, the card uses them, for example the reading of the traffic chart at that moment.

## Pages

### Dashboard

The first view fills the window and adapts to its size:

- **Connection:** internet, gateway and this PC with their addresses, and how long an answer from the internet takes. A green line means an answer came through. Addresses can be selected and copied.
- **Network activity:** what Ubuntu received and sent over the last five minutes, and its counters since it started. Windows programs do not appear here. Where nothing was measured, the line has a gap.
- **Check a website:** type a name and press **Check**. Three tests run: is the name known, does it answer a ping, does its page open. Many websites ignore pings and are up all the same. Open a website by its name, not by the address found: one server often holds many websites, and its bare address can show "404 Not Found".
- **Recent activity:** results of your tests, and hosts of the Host monitor page that missed three checks in a row or came back.

You can drag the lines between the parts (connection, network activity, website check, recent activity) to change their sizes. A double-click on a line brings the normal size back. The sizes are remembered.

While the connection works, small packets keep passing on its line: violet for sent, blue for received. The more traffic is measured, the more of them pass.

**All values** lists ten measurements; click one to see its command, tool and unit. **Refresh** measures everything again except the speed.

Your address on the internet is asked from Cloudflare at start-up and with **Refresh**. It is shown here only and never goes into a report.

### Network

Each interface with its addresses and live traffic. **Show all details** adds routes, counters and MAC addresses.

### Connections

Listening ports and active connections. Filter them, or search for a port or address. Programs of other users stay hidden, because showing them needs administrator rights, which the app never uses.

### Host monitor

Type a name or address and press **Add**, then **Start**. The bars show the last checks of each host, and the graph shows the selected one. **Notify me when a host goes offline** shows a Windows notification. The list is remembered.

### Diagnostics

| Tab | Question it answers |
|---|---|
| Ping | Does the host answer, and how fast? |
| Traceroute | Which routers lie on the way? "No reply" is normal for many of them |
| DNS lookup | Which addresses belong to a name, or the other way round? |
| Port check | Does one port of a host accept connections? |

To copy a result, drag over the text as on a web page and press **Ctrl+C**. Double-click takes one whole address, and dragging down a column takes several. Right-click offers **Copy** and **Copy row**. This works in every table.

The command is shown before you run it. **Stop** ends it.

### Speed test

Set the data limit, then press **Go**. The test really transfers that much in each direction, so choose a low limit on mobile data.

### Packet analysis

1. Choose an interface and press **Start capture**. **Options** sets when it stops. Packets appear while it runs, up to the first 2000; the saved file has all of them. Ubuntu is often silent: press **Send test traffic** for real pings, a name lookup and two web requests.
2. Or press **Open file…** to read a PCAP or PCAPNG file.
3. Type a display filter such as `ip.addr == 1.1.1.1`, or press DNS, HTTP, TLS or TCP problems.
4. Click a packet to see its protocol layers and bytes.

Capture only on networks you own or are allowed to analyse.

**Map.** With packets in the list, switch from **List** to **Map**. Every address is a circle, and the captured packets fly between them, live during a capture.

- The ring of a circle shows the kinds of traffic, the number inside counts the packets. Click an entry of the legend to see only that kind.
- **Play** repeats a capture like a video. **Fit** plays it in about 12 seconds and says how much faster that is and which pauses it shortened.
- A name appears under an address only when the packets themselves tie it to that address.
- Click a circle to list its packets. Rest the mouse on it for its data and times.
- How long a packet flies is chosen for the eye, it is not measured. Like the capture, the map shows only the traffic of Ubuntu.

### Topology (simulated)

A model that never touches a real network.

1. Add devices with the buttons at the top: click one, or drag it onto the canvas. The tools are on the left. To join two, pull a cable from the small plus beside one device to the other, or use **Connect**. If a port is taken, the cable in it is marked.
2. Click a device or a cable to see and change it in the inspector on the right, for example to set its address, mask and gateway. Right-click a device, a cable or the empty canvas to edit, connect, switch off, delete or add.
3. Choose **From** and **To** at the top and press **Run simulation**. With a DNS server in the drawing, right-click a device and choose **Ping to here by name (DNS)**. Below the canvas, **Packet steps** explains each step, **Problems** lists wrong settings, and **Output** keeps a log.

The inspector and the area below can be resized, or folded away with their small arrows. The page is dark in both appearances.

| Key | On the canvas |
|---|---|
| V, C, M | Select, connect, move the view |
| F | Fit the whole network into the view |
| Ctrl + wheel, Ctrl++, Ctrl+- | Zoom |
| Middle mouse button | Move the view with any tool |
| Space, arrow keys, Del | Next device, move it, delete it |
| F5 | Run the simulation |

**Menu → Examples** has six ready-made networks. One contains a fault to find.

On this page Assay offers simulations. Each is worked out on a copy of the drawing, so nothing changes until you ask.

| Simulation | What it shows |
|---|---|
| Ping across | The steps of a ping between the two end devices that are furthest apart |
| Who reaches whom? | A ping from every end device to every other one, and which fail |
| Break a cable | Each cable unplugged once, and which one matters most |
| Router fails | A router switched off, and who can no longer talk |
| Wrong gateway | A gateway nobody has: near devices answer, far ones do not |
| Same address twice | Two devices with one address, and why that fails by chance |
| DNS server off | A ping by name and by address with the DNS server disconnected |

- **Show it on the drawing** applies the change to the real drawing as one step. **Undo** takes it back.
- Only simulations that fit the drawing are offered. A drawing without a router gets no "Router fails".
- With an empty drawing Assay offers the examples first.

**Challenge: find the mistake.** Choose **Challenge me** in Assay, or Menu, Challenge. The app builds a network that worked and hides a typical typing mistake in it: a wrong gateway, address, mask, route or DNS server. Medium adds a second router, Hard hides two mistakes.

- The bar above the drawing says who cannot reach whom, and the time runs. Compare the settings and send pings.
- It is repaired when everyone reaches everyone, by address and by name. Any repair counts, deleting devices does not.
- Hints get plainer one by one. Best times are kept per level, without hints only.
- The Problems list is hidden meanwhile. Your own drawing is kept and comes back with **My drawing**.

### Reports

Shows what this session measured and saves it as TXT, JSON, HTML or PDF. Tick **Leave out MAC addresses and hostname** before you share one. IP addresses and program names stay in it.

### Utilities

Calendar and clock, system information, comparison of two files (choose them or drag them onto the page), and a subnet calculator.

## Settings

The gear beside the name opens the settings: light or dark appearance, animations (by default as in Windows), the address the Dashboard pings, and the name of the Ubuntu distribution, which takes effect at the next start.

## When something fails

| What you see | What to do |
|---|---|
| "Ubuntu not reachable" | Run `wsl -l -v`. The name must match the one in the settings |
| A tool is missing | Install it with the command from the README |
| No permission to capture | Join the `wireshark` group as the README describes, then run `wsl --terminate Ubuntu` |
| All pings fail, but web pages open | The network may block ping. Try **Port check** with port 443 |
| A value says Stale | Press **Refresh** |

The log is in `%LOCALAPPDATA%\NetmanQT\Assay\logs`.
