# AssayNet design

A quiet desktop tool for reading measurements. The interface steps back, the figures stand out, and everything drawn comes from a real result.

## Principles

1. **Say where a figure comes from.** Command, time and status are never more than one click away.
2. **Never invent.** Something that was not measured says so in words. It is not drawn as zero.
3. **Boxes only where they mean something:** things to press, to type in, or that stand apart from the page. Hairlines and space do the rest.
4. **Simulated is marked as simulated,** in the sidebar, on the page and in every result.

## Colour

Defined once, in `src/ui/Theme.cpp`. The stylesheet uses the same names as `{{tokens}}`.

| Role | Token | Value |
|---|---|---|
| Sidebar, page | `rail`, `sheet` | `#F3F4F1`, `#FDFDFC` |
| Text: primary, secondary, quiet | `ink`, `ink2`, `muted` | `#1A1F1D`, `#434A47`, `#636A67` |
| Accent | `accent` | `#0F6B5C` |
| Selected, under the mouse | `selection`, `hover` | `#E6F0ED`, `#F6F7F5` |
| Status | `ok`, `stale`, `failed` | `#1F7A46`, `#855700`, `#B02A20` |

There is one accent: primary action, selection, focus, and lines drawn from measurements. Status colours are used only for status. All text has a contrast of at least 4.5:1, which `tst_design_system` checks.

## Type

Segoe UI Variable for text, Cascadia Mono only for commands, addresses and figures. Sizes: 22 page title, 16 heading, 14 section, 13 text and tables, 12 details. Sentence case throughout.

## Status

Each state has its own shape, so it can be read without colour: tick (OK), moving ring (Pending), clock (Stale), cross (Failed), barred ring (Unavailable), empty ring (Not tested).

## Components

- **Sidebar:** icon and name; the open page has a tinted ground and a short accent bar. The connection to Ubuntu is at the foot.
- **Icons:** one set of line icons in `resources/icons`, 20 px grid, 1.5 px strokes.
- **Tables:** quiet header, hairlines, one continuous highlight per row (`TableStyle`).
- **Overview:** the network path as a line with stations; host checks as single marks; ports on a number line; speeds on one scale. Clicking a part opens its page (`Overview`).
- **Inspector:** beside the table in a wide window, below it in a narrow one, and closable (`MethodPanel`).
- **Speed dial:** a round button that becomes the dial while a test runs (`SpeedDial`).

## Motion

Only where something changes: the inspector slides, the dial follows the speed, a packet travels in the simulator. All of it respects the Windows setting for animations.

## Size

The smallest window is 900 x 580. Every page is checked to fit it, with the real fonts.
