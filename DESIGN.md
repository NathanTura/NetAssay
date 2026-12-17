# NetAssay design

A quiet desktop tool for reading measurements. The interface steps back, the figures stand out, and everything drawn comes from a real result.

## Principles

1. **Say where a figure comes from.** Command, time and status are never more than one click away.
2. **Never invent.** Something that was not measured says so in words. It is not drawn as zero.
3. **Boxes only where they mean something:** things to press, to type in, or that stand apart from the page. Hairlines and space do the rest.
4. **Simulated is marked as simulated,** in the sidebar, on the page and in every result.

## Colour

Defined once, in `src/ui/Theme.cpp`. The stylesheet uses the same names as `{{tokens}}`.

| Role | Token | Light | Dark |
|---|---|---|---|
| Sidebar, page | `rail`, `sheet` | `#EFF2F7`, `#F6F8FB` | `#1A202B`, `#131821` |
| Text: primary, secondary, quiet | `ink`, `ink2`, `muted` | `#141B26`, `#3C4757`, `#5A6577` | `#F1F4F9`, `#C8D0DD`, `#9DA8B9` |
| Accent | `accent` | `#1763D6` | `#4AA0FF` |
| Selected, under the mouse | `selection`, `hover` | `#E3EDFC`, `#F0F4FA` | `#1D3553`, `#222A37` |
| Status | `ok`, `stale`, `failed` | `#16743F`, `#855700`, `#B3261E` | `#3DD273`, `#E8B84F`, `#FF8078` |

There is one accent: primary action, selection, focus, and lines drawn from measurements. Violet (`upload`) is only ever data that was sent, next to data received. Status colours are used only for status. All text has a contrast of at least 4.5:1 in both appearances, which `tst_design_system` checks.

The appearance follows Windows or the settings and changes at once. Painted parts read the palette each time they draw, icons draw themselves in the current colour (`Theme::icon`), and anything that keeps a colour listens to `Theme::notifier()`.

## Type

Segoe UI Variable for text, Cascadia Mono only for commands, addresses and figures. Sizes: 22 page title, 16 heading, 14 section, 13 text and tables, 12 details. Sentence case throughout.

## Status

Each state has its own shape, so it can be read without colour: tick (OK), moving ring (Pending), clock (Stale), cross (Failed), barred ring (Unavailable), empty ring (Not tested).

## Components

- **Sidebar:** icon and name; the open page has a tinted ground and a short accent bar. The connection to Ubuntu is at the foot.
- **Icons:** one set of line icons in `resources/icons`, 20 px grid, 1.5 px strokes.
- **Tables:** quiet header, hairlines, one continuous highlight per row (`TableStyle`).
- **Overview:** fills the window. The connection is the centre of it: internet, gateway and this PC, large, across the full width. Below it the network activity on the page itself, and one side surface (340 to 450 px) for short lines of text. Hairlines separate the parts; there are no cards. The hairlines can be dragged and take the accent colour under the mouse; a double-click restores the normal size. The icons grow with the height. Below 880 px the side surface moves underneath (`Overview`).
- **Inspector:** beside the table in a wide window, below it in a narrow one, and closable (`MethodPanel`).
- **Assay:** a round 52 px button, the only thing that floats over the pages, and her window of 380 x 600 px. The button can be dragged anywhere; the window opens on the side with more room, follows, and glides when it has to change sides. Its edges can be dragged and show that only by the mouse pointer. It stays while pages change (`AssayPanel`).
- **Hover card:** explains what is under the mouse: a title and one or two plain sentences, 320 px wide, after 0.4 s (`HoverTip`). The words come from the widget, its tooltip, or the glossary (`Glossary.cpp`).
- **Traffic map:** addresses as circles, packets as dots in the colour of their protocol (`TrafficMap`). Here amber and red name a protocol (UDP, ICMP), not a status.
- **Speed dial:** a round button that becomes the dial while a test runs (`SpeedDial`).

## Motion

One place decides how things move: `src/ui/Motion`. Movement explains a change that really happened, lasts 120 to 420 ms, and nothing waits for it: the page, switch or tab has already changed when it starts. The ping on the Dashboard takes longer, because a real ping does. With animations off (in the settings or in Windows) everything jumps to its end state and shows the same information.

| Movement | Where | What it says |
|---|---|---|
| Mark glides | Sidebar, line under tabs | where you went |
| Knob stretches | Switches (`ToggleSwitch`) | on or off |
| Ring in the button | Refresh, Run, Check, capture, reports | this work is running |
| Tick with one pulse | Copy, saved files | it succeeded; never shown before that |
| Hold to fill | Clear history (`HoldButton`) | it cannot be undone; a click asks instead |
| Grey rows, then uncovered | First load of Network, Connections, Diagnostics | a list will appear here |
| Grows from its origin | Menus, lists, Assay | what opened it |
| Confetti, once | Topology | a challenge was really solved |
| Symbol turns into a cross | Assay button | the same button closes her |
| Dimmed window | Settings, search | where to look |
| Packets leave This PC, pass the gateway, reach the internet | Dashboard | a ping is on its way right now; nothing comes back while no answer is known |
| A packet travels back, draws the line, the time counts up | Dashboard | the answer arrived; amber when some were lost |
| Small packets keep passing, violet out and blue in | Dashboard | the connection works; more of them when more is sent or received |
| The packet fades beyond the gateway, the line breaks, the globe shakes once | Dashboard | no answer arrived |
| Address appears from left to right | Dashboard | it just became known or changed |
| Leans to the mouse | Go button of the speed test | it can be pressed |

Left out on purpose: rubber-band scrolling (Windows does not scroll like that), liquid fills (there is nothing to like), effects by speed, and a search field that hides in the Connections page, where it is used all the time.

## Size

The smallest window is 900 x 580. Every page is checked to fit it, with the real fonts.

## The network editor (Topology)

- Follows the light or dark appearance, with its own shades (`Theme::editorPalette()`): the canvas is set off from the areas around it.
- Areas stand edge to edge with one thin line between them. No cards, shadows or gradients.
- The accent marks the chosen tool, the selection and the way of the packet. Green, amber and red are used for status only.
- The canvas gets the space. The inspector and the panel below can be resized and folded away.
