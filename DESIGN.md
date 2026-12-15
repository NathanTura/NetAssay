---
name: Assay
description: Network Utility Manager. Every value issued like a calibration result, stamped with its verdict.
colors:
  rail: "#1E3B36"
  rail-hover: "#274A43"
  rail-rule: "#2F524B"
  rail-line: "#BFD8D0"
  rail-text: "#DCE7E3"
  rail-muted: "#A9C2BA"
  sheet: "#F4F6F3"
  surface: "#FBFCFA"
  rule: "#CDD6D2"
  rule-soft: "#E1E7E4"
  ink: "#17201E"
  ink-2: "#34433F"
  muted: "#56655F"
  code-bg: "#17201E"
  code-text: "#E6ECE9"
  stamp: "#3A3F9E"
  stamp-hover: "#2E3285"
  selection: "#E4E6F4"
  ok: "#2F7A4D"
  stale: "#86580C"
  failed: "#B5301F"
typography:
  display:
    fontFamily: "Segoe UI Variable Display, Segoe UI Variable Text, Segoe UI"
    fontSize: "26px"
    fontWeight: 600
  headline:
    fontFamily: "Segoe UI Variable Display, Segoe UI Variable Text, Segoe UI"
    fontSize: "20px"
    fontWeight: 600
  body:
    fontFamily: "Segoe UI Variable Text, Segoe UI Variable, Segoe UI"
    fontSize: "14px"
    fontWeight: 400
  body-small:
    fontFamily: "Segoe UI Variable Text, Segoe UI Variable, Segoe UI"
    fontSize: "13px"
    fontWeight: 400
  label:
    fontFamily: "Segoe UI Variable Text, Segoe UI Variable, Segoe UI"
    fontSize: "12px"
    fontWeight: 700
    letterSpacing: "1px"
  nav-heading:
    fontFamily: "Segoe UI Variable Text, Segoe UI Variable, Segoe UI"
    fontSize: "13px"
    fontWeight: 600
    letterSpacing: "1.2px"
  figure:
    fontFamily: "Cascadia Mono, Consolas"
    fontSize: "13px"
    fontWeight: 400
  stamp:
    fontFamily: "Cascadia Mono, Consolas"
    fontSize: "12px"
    fontWeight: 700
    letterSpacing: "0.6px"
rounded:
  none: "0px"
  control: "2px"
spacing:
  hairline-gap: "2px"
  xs: "4px"
  sm: "8px"
  md: "12px"
  lg: "20px"
  xl: "24px"
  page: "36px"
components:
  button-primary:
    backgroundColor: "{colors.stamp}"
    textColor: "#FFFFFF"
    rounded: "{rounded.control}"
    padding: "7px 16px"
    typography: "{typography.body}"
  button-primary-hover:
    backgroundColor: "{colors.stamp-hover}"
  button-primary-disabled:
    backgroundColor: "{colors.rule-soft}"
    textColor: "{colors.muted}"
  button-secondary:
    backgroundColor: "{colors.surface}"
    textColor: "{colors.ink}"
    rounded: "{rounded.control}"
    padding: "7px 16px"
  input-text:
    backgroundColor: "{colors.surface}"
    textColor: "{colors.ink}"
    rounded: "{rounded.control}"
    padding: "6px 8px"
  nav-row:
    backgroundColor: "{colors.rail}"
    textColor: "{colors.rail-text}"
    height: "36px"
    padding: "0 12px 0 20px"
  nav-row-hover:
    backgroundColor: "{colors.rail-hover}"
  nav-row-selected:
    backgroundColor: "{colors.sheet}"
    textColor: "{colors.ink}"
  record-table:
    backgroundColor: "{colors.surface}"
    textColor: "{colors.ink}"
    rounded: "{rounded.none}"
    height: "40px"
  record-table-header:
    backgroundColor: "{colors.sheet}"
    textColor: "{colors.ink-2}"
    typography: "{typography.label}"
    padding: "8px 10px"
  method-command:
    backgroundColor: "{colors.code-bg}"
    textColor: "{colors.code-text}"
    typography: "{typography.figure}"
    rounded: "{rounded.none}"
    padding: "10px 12px"
  status-stamp:
    typography: "{typography.stamp}"
    rounded: "{rounded.none}"
    padding: "3px 7px"
---

# Design System: Assay

## Overview

**Creative North Star: "The Calibration Certificate"**

Assay presents every network measurement the way a calibration laboratory issues a result: quantity, value, unit, method, time and a stamped verdict on one ruled line. The world is security print on cool paper. A deep security-green rail carries the navigation and a single band of faint guilloche line-work; the content is a cool white sheet ruled in grey-green, written in green-black ink; a violet-blue stamp ink marks what the user has selected, what has focus, and what is pending. Status is never a coloured dot or a tile: it is a double-ruled rubber stamp in the colour of its verdict.

Density is that of a printed record, not a dashboard: 40 px table rows, hairline rules between them, a heavy 2 px ink rule under the column headings and again above the provenance line that closes the record. Type carries the interface. Rank comes from weight, case and rule, not from boxes, tints or shadows. Absence is stated in words ("Not tested", "Never") in muted ink and never filled with a placeholder figure.

This is a native Qt 6 Widgets application on Windows 11. Colours live once, in `Theme::Palette` (`src/ui/Theme.cpp`), and are substituted into `resources/theme/assay.qss` through `{{token}}` placeholders. Signature pieces (stamp, rail, guilloche, progress rule) are painted in C++. The world explicitly refuses the dark stat-tile network dashboard.

**Key Characteristics:**
- Security-green rail with one guilloche band; cool paper sheet; green-black ink.
- One accent ink (stamp violet-blue) for selection, focus and pending, nothing else.
- Double-ruled status stamps in monospace capitals carry every verdict.
- Monospace only for commands, addresses and figures; Segoe UI Variable for everything else.
- Flat, square, ruled: no shadows, no cards, no rounded panels.
- Every record closes with a provenance line under a 2 px ink rule.

## Colors

A restrained security-print palette: green-tinted neutrals for paper and ink, one violet-blue stamp ink, and three verdict inks.

### Primary
- **Stamp Violet** (stamp): the only accent. Table focus border, keyboard focus ring on the selected nav tab, splitter handle hover, the PENDING stamp, the moving segment of the progress rule, primary buttons, text-input focus and selection, links and the palette Highlight. Hover/pressed deepens to **Stamp Violet Deep** (stamp-hover).
- **Stamp Wash** (selection): the pale violet behind a selected table row; text on it stays ink.

### Secondary
- **Security Green** (rail): the rail ground and the app icon cartouche. **Rail Hover** (rail-hover) is the hovered nav row; **Rail Rule** (rail-rule) divides the backend footer and colours the rail scrollbar handle.
- **Guilloche Line** (rail-line): drawn only at alpha 34/255, 0.8 px, as engraving on the rail.
- **Rail Text** (rail-text) for nav labels and the backend command; **Rail Muted** (rail-muted) for group headings, the brand subtitle and the footer.

### Tertiary (verdict inks)
- **Verdict Green** (ok): OK stamp.
- **Verdict Amber** (stale): STALE stamp.
- **Verdict Vermilion** (failed): FAILED stamp, and the Value cell text of a failed row.
- UNAVAILABLE and NOT TESTED use **Muted Ink**; UNAVAILABLE adds rule-soft hatching inside the stamp.

### Neutral
- **Cool Paper** (sheet): window, page and header ground; header sections; the selected nav row (it reads as a tab of the sheet).
- **Bright Paper** (surface): tables, the method panel, inputs, status bar.
- **Rule** (rule) for frames, the header bottom border and splitter handles; **Soft Rule** (rule-soft) for row hairlines, command separators and stamp hatching.
- **Ink** (ink) for primary text and the heavy 2 px rules; **Ink 2** (ink-2) for secondary prose and header captions; **Muted Ink** (muted) for keys, row numbers and stated absence.
- **Console** (code-bg / code-text): the dark command block in the method panel only.

### Named Rules
**The One Stamp Ink Rule.** Stamp violet means "selected, focused or pending". Never use it for decoration, headings or verdicts.

**The Verdict Ink Rule.** Green, amber and vermilion appear only as stamp ink (and vermilion on a failed value). They are never fills, row tints or backgrounds.

**The Single Source Rule.** Every colour is a `Theme::Palette` member and enters QSS through a `{{token}}` placeholder. Do not hard-code a hex in QSS or a widget, except `#ffffff` text on stamp and ink grounds.

## Typography

**Display Font:** Segoe UI Variable Display (falls back to the text family)
**Body Font:** Segoe UI Variable Text (with Segoe UI Variable, Segoe UI)
**Label/Mono Font:** Cascadia Mono (with Consolas)

**Character:** A quiet Windows-native humanist sans does the reading; a monospace does the measuring. The split is semantic, not decorative.

### Hierarchy
- **Display** (600, 26px): page title (`QLabel#pageTitle`), one per page.
- **Headline** (600, 20px): method panel heading (`#methodTitle`, the quantity name itself), state panel title (`#stateTitle`); the brand name uses the same size in white.
- **Body** (400, 14px): app default (`Theme::uiFont(14)`), page description, table cells, buttons, inputs, nav rows. Quantity names in the record are 14px DemiBold.
- **Body small** (400, 13px): meta values, method keys/values/explanation, legend text, provenance line, status bar, tooltips.
- **Label** (700, 12px, 1px tracking, upper case): table column headings and section captions (`#sectionTitle`, via `Theme::trackCaps`). Header meta keys are 13px/600 upper case.
- **Nav heading** (600, 13px, 1.2px tracking, upper case, rail muted): rail group headings.
- **Figure** (Cascadia Mono 400, 13px): record numbers, values, commands, timestamps, error detail.
- **Stamp** (Cascadia Mono 700, 12px, 0.6px tracking, capitals): status stamps only; the SIMULATED tag uses mono 11–12px/600.

### Named Rules
**The Mono Means Measured Rule.** Monospace is reserved for commands, addresses, figures and timestamps. A value cell that holds a word ("Not tested") reverts to the sans in muted ink.

**The Rank By Rule Rule.** Hierarchy comes from weight, case and ruling, not size jumps. The ramp has four sizes (26/20/14/13 plus 12 for caps); do not add intermediate sizes.

## Layout

The window is a QSplitter of rail (244 px default, 200 px minimum) and page. Minimum window 900x580.

**Page structure.** `PageHeader` (margins 36/24/36/18, title and description left, meta key/value columns bottom-right at 28 px spacing, 1 px rule beneath). Below it the Dashboard is a horizontal `contentSplitter` (1 px rule handle): the record sheet (margins 36/22/24/22) and a 290 px method panel (margins 24/22/24/22, 1 px left rule).

**Record sheet order.** Section caption, 10 px, table (exactly as tall as its rows, no empty well), 14 px, status legend, 16 px, provenance line, then stretch. Table rows are 40 px; columns are #48, Quantity to content, Value 170, Unit 64, Method stretches, Collected 90, Status 112. Live values update in these fixed cells; nothing reflows.

**Responsive rules (shipped).**
- Dashboard page width < 1150 px: the method panel moves below the table (vertical split 3/4 : 1/4) and re-flows to two columns (title, command, explanation left 3; details right 2).
- Page width < 880 px: Unit, Method and Collected columns hide; Value stretches; units fold into the value only for ms, % and Mbps (never CIDR, IPv4, count); legend drops from 3 to 2 per row.
- Rail height < 700 px: nav rows 29 px and group headings 28 px (otherwise 36 and 38), so all four groups fit a 900x580 window without scrolling.
- The guilloche band draws only in empty rail between the last nav row and the backend line (12 px clearance each side, 48 px band); it is skipped when there is no room.

**Spacing rhythm.** 36 px page inset; 24 px panel inset; 20 px rail inset; 12 px grid gaps in panels; 6–8 px key/value rows; 10 px between legend stamps and labels.

## Elevation & Depth

Fully flat. There are no shadows anywhere. Depth is conveyed by paper tone (rail green, sheet, brighter surface), by 1 px rules, and by the heavy 2 px ink rule that opens the table and closes the record. The selected nav row "lifts" only by taking the sheet colour, so it reads as a tab joined to the page.

### Named Rules
**The Printed Matter Rule.** Nothing floats. If an element needs separation, give it a rule or a paper tone, never a shadow or glow.

## Shapes

Square. Panels, tables, stamps, the command block, the SIMULATED tag, nav rows and focus rings have 0 px corners. Only push buttons and text inputs carry a 2 px corner (`rounded.control`), the smallest concession to a pressable control. The status stamp is the signature silhouette: two 1 px rectangles 2 px apart, unfilled, in verdict ink. The brand mark is an octagonal hallmark cartouche around a two-hop trace path (`resources/brand/assay-mark.svg`, white on the rail; `assay-icon.svg`, filled security green for the window icon).

## Components

### Buttons
Stamp-ink and decisive; not yet exercised on the Dashboard.
- **Shape:** near-square (2px).
- **Primary:** stamp ground, white 14px/600 text, 7px 16px padding, 1 px border in the same ink.
- **Hover / Focus:** hover deepens to stamp-hover; focus is a 2 px ink border.
- **Secondary** (`variant="secondary"` property): surface ground, ink text, 1 px rule border that darkens to ink-2 on hover.
- **Disabled:** rule-soft ground, rule border, muted text.

### Inputs / Fields
- **Style:** `QLineEdit`, `QSpinBox`, `QComboBox` on surface, 1 px rule border, 2px corner, 6px 8px padding, 14px text.
- **Focus:** border turns stamp violet; selected text is white on stamp.

### Navigation (Rail + NavList + NavDelegate)
Engraved and quiet. Brand mark (30 px) with name and descriptive subtitle; grouped list (Observe, Test, Model, Tools) painted by `NavDelegate`; backend line at the foot (`#railFooter`: "Backend:" then the command in mono rail-text, status below, rail-rule top border).
- **Default:** rail-text 14px at 20 px inset. **Hover:** rail-hover fill. **Selected:** sheet fill, ink 14px DemiBold (a tab of the page).
- **Focus:** keyboard focus only (not mouse) draws a 1.5 px ring inset 4.5 px; stamp ink on the selected tab, rail-text elsewhere.
- **SIMULATED tag:** right-aligned 1 px outlined box, mono 11px/600, rail-muted (ink-2 when selected).

### Measurement record (QTableView + MeasurementRecordModel)
- Surface ground, 1 px rule frame (stamp when focused), soft-rule row hairlines, no grid.
- Header: sheet ground, ink-2 label caps, 2 px ink rule beneath.
- Number muted mono; Quantity 14px DemiBold sans; Value, Method, Collected mono 13px when measured, sans muted when absent; failed values in vermilion. Selected row: stamp wash, ink text.

### Status Stamp (StatusStamp + StampDelegate)
The signature. Double 1 px rule (2 px gap), no fill, mono 12px bold capitals in the verdict colour, padding 3px 7px inside the inner rule. OK green, PENDING stamp violet, STALE amber, FAILED vermilion, NOT TESTED muted, UNAVAILABLE muted with soft-rule 45-degree hatching. Tooltip carries the meaning; accessible name carries the label. In tables it sits 10 px from the cell's left edge.

### Status Legend (StatusLegend)
All six stamps with a short meaning, in a grid of 3 (2 when narrow), directly under the table. It is the record's key, not a separate panel.

### Method Panel (MethodPanel)
Surface panel. The quantity name is the heading (no label above it); then the command in a dark console block (mono 13px, 10px 12px padding, selectable); then a key/value grid (muted keys, ink-2 values, 13px); then a plain-language explanation.

### Provenance Line (`#recordFoot`)
ink-2 13px under a 2 px ink rule with 8 px top padding: "Issued by Assay {version} · n of m quantities measured · no value on this page is estimated". Closes every record.

### State Panel + Progress Rule (StatePanel)
Empty, loading, error, unavailable and planned states share one form, max 820 px wide: optional stamp (NOT TESTED, PENDING, FAILED, UNAVAILABLE), 20px display title, 14px body, optional mono detail box (surface, 1 px rule), then "commands this page will run" as command / purpose / hairline triplets. Loading shows the Progress Rule: a 1 px soft-rule line with a stamp-violet 3 px segment (at least 48 px or a quarter width) sweeping in 1400 ms InOutCubic loops, running only while visible.

## Do's and Don'ts

### Do:
- **Do** issue every value with its unit, method, time and a stamp, on one row of fixed cells.
- **Do** state absence in words in muted ink ("Not tested", "Never") and mark unavailability with the hatched stamp.
- **Do** take every colour from `Theme::Palette` through a `{{token}}` placeholder.
- **Do** separate with 1 px rules and paper tone; use the 2 px ink rule to open a table and close a record.
- **Do** keep monospace for commands, addresses, figures and timestamps only.
- **Do** show keyboard focus visibly (stamp border or ring) and never draw it for mouse focus on the rail.

### Don't:
- **Don't** build a dark stat-tile network dashboard: no big-number tiles, gauges or card grids.
- **Don't** use stamp violet for anything but selection, focus and pending.
- **Don't** fill status as dots, pills or tinted rows; status is the double-ruled stamp.
- **Don't** add shadows, glows or rounded panels.
- **Don't** spread guilloche beyond the single rail band, or let it run under text.
- **Don't** put a small caps label above a heading that already names its content (the method panel title stands alone).
