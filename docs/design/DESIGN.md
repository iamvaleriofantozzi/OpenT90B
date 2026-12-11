# DESIGN.md — OpenT90B visual system

Contract between the interactive preview and the firmware renderer. The preview
at `docs/design/ui-themes.html` (canvas 160×40, RGB565-quantized, 4× zoom) is the
visual source of truth. Anything drawn on the device must exist identically in
the preview first; anything the preview cannot render honestly (antialiasing,
alpha, gradients) does not ship.

## Product

Open-source firmware for the ALIENTEK T90B USB-C soldering iron. Display:
160×40 px SPI TFT, RGB565 16-bit color, no antialiasing, no alpha, no per-pixel
blending. Every UI pixel is hand-placed integer geometry. Viewed at arm's
length while holding a hot iron — icon silhouettes must read at native scale,
never as fine detail.

## Mode

**Operate.** Low density, high contrast, restrained motion (lab springs map to
eased integer steps on device). The UI is an instrument, not a landing page.

## Icon system — the contract

### Format

- Exactly **12×12**, 1-bit, row-major, top-left origin. Canonical form: 12
  strings of 12 chars, `'0'`/`'1'` (binary rows below are canonical).
- `1` = plot the pixel in the icon's **single accent color**. `0` =
  **transparent** — the background under the icon shows through. NEVER bake a
  background color (black or otherwise) into a mask. The flame's hollow base,
  the moon's crescent cutout and the gear's hub are all `0`-bits: the firmware
  must skip these pixels, not draw them dark.
- One solid color per icon. No gradients, no partial alpha — the panel cannot
  render either.
- Minimum identity feature: **2 px in both dimensions** — teeth, horns, tips,
  stroke width and the gaps between shapes. 1-px features are **banned
  everywhere**: hardware verification on the GC9D01 glass confirmed they smear
  (see Assumptions). Icons must be judged at **native 12×12**, never at zoom
  alone — on glass the lab render must look chunky-bold, not fine-detailed.

### Centering

`drawIcon(type, cx, cy, color)` blits the grid with top-left at
**(cx − 6, cy − 6)**. Both renderers round to integer device pixels before
plotting (dock pill centers are spring-animated floats in the lab; they snap
per-frame exactly like the device will).

### Accent map

| Category | Icon  | Accent hex | RGB565 (truncate) | Dim tint (bg under active icon) |
|----------|-------|------------|-------------------|---------------------------------|
| Thermal  | flame | `#FF9F0A`  | `0xFCE1`          | `#3B2808`                        |
| Sleep    | moon  | `#7D7AFF`  | `0x7BDF`          | `#212042`                        |
| Power    | bolt  | `#30D158`  | `0x368B`          | `#0F331B`                        |
| System   | gear  | `#0A84FF`  | `0x0C3F`          | `#0C2847`                        |

Inactive dock icons: gray `#636366` (`0x630C`). RGB565 conversion must
**truncate, not round** (lab quantizes by masking `R&0xF8`, `G&0xFC`, `B&0xF8`
in `blit()`); keep the firmware macro identical or hues shift.

### The grids

`#` = 1 (accent), `.` = 0 (transparent). Binary rows after each are canonical.

#### flame — Thermal `#FF9F0A`

Teardrop silhouette, tip leaning right, 2×2 hollow base at cols 5–6 / rows
8–9. Every wall around the hollow is ≥2 px (hollow sits one row higher than
v1 so the bottom wall is 2 rows, not 1).

```
....##......
....##......
.....##.....
.....###....
....####....
...#####....
...######...
..########..
.####..####.
.####..####.
..########..
..########..
```
```text
000011000000
000011000000
000001100000
000001110000
000011110000
000111110000
000111111000
001111111100
011110011110
011110011110
001111111100
001111111100
```

#### moon — Sleep `#7D7AFF`

Bold crescent = disc minus offset disc (cutout open to the right edge, by design:
it is a crescent, not an annulus — do not "close" it). Stroke 3–4 px, horn
caps 4 wide × 2 tall so the tips survive glass smear.

```
....####....
....####....
..######....
.#####......
.####.......
####........
####........
.####.......
.#####......
..######....
....####....
....####....
```
```text
000011110000
000011110000
001111110000
011111000000
011110000000
111100000000
111100000000
011110000000
011111000000
001111110000
000011110000
000011110000
```

#### bolt — Power `#30D158`

Classic zigzag: 5–6-px beam descends left with a 2-row cap at the top-right,
kink arm at rows 5–6 juts right to x=9 (2 rows thick), converges to a 3×2 tip
block at cols 2–4 / rows 10–11.

```
......#####.
.....######.
....#####...
...#####....
..#####.....
..########..
..########..
.########...
.#######....
.######.....
.####.......
..###.......
```
```text
000000111110
000001111110
000011111000
000111110000
001111100000
001111111100
001111111100
011111111000
011111110000
011111100000
011110000000
001110000000
```

#### gear — System `#0A84FF`

6 rectangular teeth (N/S caps 4×2 at cols 4–7, four corner nubs 2×2), 2-px
ring, 4×4 transparent hub at cols 4–7 / rows 4–7. Notches between teeth are
2×2 minimum. Tooth count is 6, not 8: eight teeth at 12×12 force 1-px
notches, which smear into neighbors on glass and read as a blob.

```
....####....
##..####..##
############
..########..
..##....##..
..##....##..
..##....##..
..##....##..
..########..
############
##..####..##
....####....
```
```text
000011110000
110011110011
111111111111
001111111100
001100001100
001100001100
001100001100
001100001100
001111111100
111111111111
110011110011
000011110000
```

### Sync rule

`ICON_GRIDS` in `docs/design/ui-themes.html` and the icon arrays in the firmware C
renderer must stay **byte-identical** (same rows, same order, same
orientation). Change protocol: edit the grid here and in DESIGN.md → port to
both renderers in the same commit → re-verify in the lab at native scale.
The C renderer draws each `1` pixel in the category accent color via the
existing pixel plotter; `0` is a no-op, never a black pixel.

### Call sites (lab reference)

| Context | Center | Fits |
|---|---|---|
| Dock active pill | `cx = x + 13`, `cy = y + h/2` — inside the 16×20 dim rounded rect (2 px side, 4 px top/bottom margins) | ✓ |
| Dock inactive card | `cx = x + w/2`, `cy = y + h/2` (20×28 card) | ✓ |
| Stack list row | `cx = cardX + 10`, `cy` = row center; label starts `cardX + 20` (4 px gap) | ✓ |
| Sleep screen | moon at `(15, 20)` inside the `#212042` pill; `ZZZ` text at x=24 | ✓ |

## Palette (observed, unchanged)

- Canvas/page background `#000`; cards `#111113`, `#1C1C1E`; track `#242426`.
- Text ramp on device surfaces: `#FFFFFF` / `#EBEBF5` (primary), `#8E8E93`
  (secondary), `#636366` (tertiary/inactive).
- Accents per category (table above); fault red `#FF453A` on `#2C0B0E`.
- Type in the lab is `-apple-system` at 6.5–23 px as a stand-in for the
  firmware bitmap font — sizes are device-px, the face is NOT the device face;
  never treat the lab's font smoothing as representative.

## Anti-references

- No bezier/antialiased icon geometry — it garbles to 1-bit noise on device
  (this exact failure motivated the mask system).
- No gradients, glows, alpha, or baked backgrounds inside any 1-bit asset.
- No emoji/Unicode glyphs standing in for drawn icons.
- No sub-pixel geometry: every icon stroke lands on integer device pixels.
- No per-icon second color: category identity is exactly one accent.

## Assumptions

- 12×12 chosen as the largest cell that fits the dock's 16×20 dim square with
  even margins, keeps 4 distinct silhouettes, and ports cleanly to a
  `uint16_t[12]`-style C array.
- Icons may touch their own 12×12 cell edges (moon, gear do); call sites
  guarantee ≥2 px margin around the cell.
- Flame tip leans right for character; moon opens right (☾ convention).
- Hardware-confirmed rule (GC9D01 glass, vision-verified against the lab
  render): the minimum identity feature is **2 px in both dimensions; 1-px
  features are banned everywhere**. On glass, 1-px notches/tips smear into
  neighbors: the v1 gear (8 teeth, 1-px notches) read as a blob (3/5), moon
  horn tips rounded (4/5), bolt tip blurred (4/5); flame passed (5/5) and
  only needed its 1-row-tall hollow bottom wall bumped to 2. This whole-grid
  revision (v2) applies the rule retroactively to all four icons.
- Gear tooth count: 6 rectangular teeth chosen over 8 (8 teeth at 12×12
  cannot keep 2-px notches crisp on glass) and over 4 (vision-verified to
  read as a chip/package, not a gear). 6 teeth with 2-px notches keep all
  teeth individually resolvable at native scale.

## Open

- ~~Firmware C arrays not yet ported~~ — ported verbatim (`k_cat_icon_grids`
  in `firmware/src/board.c`), driver name reconciled to GC9D01 (matches the
  init sequence extracted from the stock binary).
- ~~Physical-hardware confirmation of 1-px features still pending~~ — DONE:
  hardware verification on glass drove the v2 grid revision (2-px rule,
  gear re-toothed 8→6). `k_cat_icon_grids` in `firmware/src/board.c` still
  holds the v1 grids and **must be re-ported verbatim** from this file.
