#!/usr/bin/env python3
"""Composite a 160x40 OpenT90B LCD image or animated GIF onto the HD T90B hardware base."""

import argparse
from pathlib import Path
from PIL import Image, ImageDraw, ImageSequence

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_BASE = REPO_ROOT / "docs/design/assets/t90b-base.png"
DEFAULT_LCD = REPO_ROOT / "docs/design/assets/lcd-screen.gif"
DEFAULT_OUT = REPO_ROOT / "docs/design/hero-banner.gif"

# Exact interior LCD rectangle (x0, y0, x1, y1) inside t90b-base.png (1344x756)
LCD_BOX = (969, 357, 1194, 414)  # 225 x 57 px (~4:1, matching 160x40 GC9D01)
BANNER_CROP_Y = (230, 530)       # 1344 x 300 px

# Palette matching firmware/src/board.c & docs/design/DESIGN.md
COL_BLACK    = (0x00, 0x00, 0x00)
COL_WHITE    = (0xFF, 0xFF, 0xFF)
COL_CARD     = (0x1C, 0x1C, 0x1E)
COL_CARD_DK  = (0x12, 0x12, 0x14)
COL_TRACK    = (0x2C, 0x2C, 0x2E)
COL_MUTED    = (0x8E, 0x8E, 0x93)
COL_INACTIVE = (0x63, 0x63, 0x66)
COL_AMBER    = (0xFF, 0x9F, 0x0A)
COL_AMBER_D  = (0x3B, 0x28, 0x08)
COL_INDIGO   = (0x7D, 0x7A, 0xFF)
COL_INDIGO_D = (0x21, 0x20, 0x42)
COL_GREEN    = (0x30, 0xD1, 0x58)
COL_GREEN_D  = (0x0F, 0x33, 0x1B)
COL_BLUE     = (0x0A, 0x84, 0xFF)
COL_BLUE_D   = (0x0C, 0x28, 0x47)

# Canonical 12x12 icons from docs/design/DESIGN.md
ICONS = {
    "flame": (
        COL_AMBER, COL_AMBER_D,
        [
            "....##......", "....##......", ".....##.....", ".....###....",
            "....####....", "...#####....", "...######...", "..########..",
            ".####..####.", ".####..####.", "..########..", "..########..",
        ],
    ),
    "moon": (
        COL_INDIGO, COL_INDIGO_D,
        [
            "....####....", "....####....", "..######....", ".#####......",
            ".####.......", "####........", "####........", ".####.......",
            ".#####......", "..######....", "....####....", "....####....",
        ],
    ),
    "bolt": (
        COL_GREEN, COL_GREEN_D,
        [
            "......#####.", ".....######.", "....#####...", "...#####....",
            "..#####.....", "..########..", "..########..", ".########...",
            ".#######....", ".######.....", ".####.......", "..###.......",
        ],
    ),
    "gear": (
        COL_BLUE, COL_BLUE_D,
        [
            "....####....", "##..####..##", "############", "..########..",
            "..##....##..", "..##....##..", "..##....##..", "..##....##..",
            "..########..", "############", "##..####..##", "....####....",
        ],
    ),
}

# Compact 5x7 bitmap font matching board.c glyphs
FONT = {
    "0": ["01110", "10001", "10011", "10101", "11001", "10001", "01110"],
    "1": ["00100", "01100", "00100", "00100", "00100", "00100", "01110"],
    "2": ["01110", "10001", "00001", "00110", "01000", "10000", "11111"],
    "3": ["11110", "00001", "00001", "01110", "00001", "00001", "11110"],
    "4": ["00010", "00110", "01010", "10010", "11111", "00010", "00010"],
    "5": ["11111", "10000", "11110", "00001", "00001", "10001", "01110"],
    "6": ["01110", "10000", "11110", "10001", "10001", "10001", "01110"],
    "7": ["11111", "00001", "00010", "00100", "01000", "01000", "01000"],
    "8": ["01110", "10001", "10001", "01110", "10001", "10001", "01110"],
    "9": ["01110", "10001", "10001", "01111", "00001", "00001", "01110"],
    "A": ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
    "B": ["11110", "10001", "10001", "11110", "10001", "10001", "11110"],
    "C": ["01110", "10001", "10000", "10000", "10000", "10001", "01110"],
    "D": ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
    "E": ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    "F": ["11111", "10000", "10000", "11110", "10000", "10000", "10000"],
    "H": ["10001", "10001", "10001", "11111", "10001", "10001", "10001"],
    "N": ["10001", "11001", "10101", "10011", "10001", "10001", "10001"],
    "O": ["01110", "10001", "10001", "10001", "10001", "10001", "01110"],
    "P": ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    "R": ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
    "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    "V": ["10001", "10001", "10001", "10001", "10001", "01010", "00100"],
    "Y": ["10001", "10001", "01010", "00100", "00100", "00100", "00100"],
    "Z": ["11111", "00001", "00010", "00100", "01000", "10000", "11111"],
    ":": ["00000", "00100", "00100", "00000", "00100", "00100", "00000"],
    "%": ["11001", "11010", "00100", "00100", "01011", "10011", "00000"],
    "*": ["01100", "10010", "01100", "00000", "00000", "00000", "00000"],
    " ": ["00000", "00000", "00000", "00000", "00000", "00000", "00000"],
}


def draw_icon(img: Image.Image, name: str, cx: int, cy: int, active: bool = True, draw_pill: bool = True) -> None:
    accent, tint, grid = ICONS[name]
    d = ImageDraw.Draw(img)
    if active and draw_pill:
        d.rounded_rectangle([cx - 10, cy - 10, cx + 9, cy + 9], radius=4, fill=tint)
    col = accent if active else COL_INACTIVE
    x0, y0 = cx - 6, cy - 6
    for r, row in enumerate(grid):
        for c, ch in enumerate(row):
            if ch == "#":
                img.putpixel((x0 + c, y0 + r), col)


def draw_text(d: ImageDraw.ImageDraw, txt: str, x: int, y: int, s: int, color: tuple[int, int, int]) -> int:
    cx = x
    for ch in txt:
        glyph = FONT.get(ch, FONT[" "])
        for r, row in enumerate(glyph):
            for c, bit in enumerate(row):
                if bit == "1":
                    d.rectangle([cx + c * s, y + r * s, cx + (c + 1) * s - 1, y + (r + 1) * s - 1], fill=color)
        cx += 6 * s
    return cx - x


def make_boot_frame() -> Image.Image:
    """Exact UI_SCREEN_BOOT_LOGO from firmware/src/board.c."""
    ui = Image.new("RGB", (160, 40), COL_BLACK)
    d = ImageDraw.Draw(ui)
    d.rounded_rectangle([6, 5, 153, 34], radius=8, fill=COL_CARD, outline=COL_BLUE)
    draw_text(d, "T90B", 26, 12, 2, COL_WHITE)
    draw_text(d, "OPEN", 86, 16, 1, COL_AMBER)
    return ui


def make_theme_a_frame(is_heat: bool, live_temp: int, target_c: int, duty_pct: int) -> Image.Image:
    """Exact Theme A (UI_THEME_DOCK) from render_standby_or_heat() in firmware/src/board.c."""
    ui = Image.new("RGB", (160, 40), COL_BLACK)
    d = ImageDraw.Draw(ui)
    acc = COL_AMBER if is_heat else COL_BLUE

    # Left Setpoint Card [2..42]
    d.rounded_rectangle([2, 3, 41, 36], radius=6, fill=COL_CARD)
    draw_text(d, "SET", 6, 6, 1, COL_MUTED)
    draw_text(d, str(target_c), 6, 16, 1, acc)
    d.rounded_rectangle([6, 29, 37, 31], radius=1, fill=COL_TRACK)
    bar_w = max(3, min(32, ((target_c - 100) * 32) // 350))
    d.rounded_rectangle([6, 29, 6 + bar_w - 1, 31], radius=1, fill=acc)

    # Center Hero Temp [46..112]
    t_str = str(live_temp)
    tw = draw_text(d, t_str, 47, 6, 3, COL_WHITE if is_heat else COL_MUTED)
    draw_text(d, "*C", 47 + tw, 7, 1, COL_MUTED)
    d.rounded_rectangle([47, 32, 108, 35], radius=2, fill=COL_CARD)
    if is_heat and duty_pct > 0:
        pw = max(3, (62 * duty_pct) // 100)
        d.rounded_rectangle([47, 32, 47 + pw - 1, 35], radius=2, fill=COL_GREEN)

    # Right Status Pill [115..158]
    d.rounded_rectangle([115, 3, 157, 36], radius=6, fill=COL_CARD_DK)
    draw_text(d, "HEAT" if is_heat else "READY", 119, 6, 1, COL_AMBER if is_heat else COL_GREEN)
    draw_text(d, f"{duty_pct}%" if is_heat else "20V", 119, 17, 1, COL_WHITE)
    draw_text(d, "A:OFF" if is_heat else "A:ON", 119, 27, 1, COL_MUTED)
    return ui


def make_dock_frame(active_idx: int) -> Image.Image:
    """Settings Dock with the 4 canonical 12x12 icons from DESIGN.md."""
    ui = Image.new("RGB", (160, 40), COL_BLACK)
    order = ["flame", "moon", "bolt", "gear"]
    centers = [24, 61, 99, 136]
    for i, name in enumerate(order):
        draw_icon(ui, name, centers[i], 20, active=(i == active_idx))
    return ui


def make_sleep_frame() -> Image.Image:
    """Exact UI_SCREEN_SLEEP from firmware/src/board.c."""
    ui = Image.new("RGB", (160, 40), COL_BLACK)
    d = ImageDraw.Draw(ui)
    d.rounded_rectangle([4, 6, 45, 33], radius=7, fill=COL_INDIGO_D)
    draw_icon(ui, "moon", 15, 20, active=True, draw_pill=False)
    draw_text(d, "ZZZ", 23, 17, 1, COL_INDIGO)
    draw_text(d, "HEATER OFF", 56, 16, 1, COL_MUTED)
    return ui


def generate_demo_lcd_gif(out_path: Path) -> None:
    frames = [
        make_boot_frame(),
        make_theme_a_frame(False, 28, 350, 0),
        make_theme_a_frame(True, 315, 350, 88),
        make_theme_a_frame(True, 350, 350, 24),
        make_dock_frame(0),
        make_dock_frame(1),
        make_dock_frame(2),
        make_dock_frame(3),
        make_sleep_frame(),
    ]
    durations = [900, 900, 700, 1100, 550, 550, 550, 550, 900]
    out_path.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(out_path, save_all=True, append_images=frames[1:], duration=durations, loop=0)
    print(f"Generated firmware-accurate LCD GIF: {out_path} ({len(frames)} frames)")


def render_hero(base_path: Path, lcd_path: Path, out_path: Path, smooth: bool = False) -> None:
    base_full = Image.open(base_path).convert("RGB")
    cy0, cy1 = BANNER_CROP_Y
    base = base_full.crop((0, cy0, base_full.width, cy1))

    x0, y0, x1, y1 = LCD_BOX
    y0 -= cy0
    y1 -= cy0
    target_size = (x1 - x0, y1 - y0)
    resample = Image.Resampling.LANCZOS if smooth else Image.Resampling.NEAREST

    lcd_img = Image.open(lcd_path)
    out_frames = []
    durations = []

    for frame in ImageSequence.Iterator(lcd_img):
        composed = base.copy()
        lcd_fit = frame.convert("RGB").resize(target_size, resample)
        composed.paste(lcd_fit, (x0, y0))
        out_frames.append(composed)
        durations.append(frame.info.get("duration", 600))

    out_path.parent.mkdir(parents=True, exist_ok=True)
    if out_path.suffix.lower() == ".gif" and len(out_frames) > 1:
        p_frames = [f.quantize(colors=256, method=Image.Quantize.MEDIANCUT) for f in out_frames]
        p_frames[0].save(
            out_path,
            save_all=True,
            append_images=p_frames[1:],
            duration=durations,
            loop=0,
            optimize=True,
        )
    else:
        out_frames[0].save(out_path, optimize=True)
    print(f"Rendered {out_path} ({base.size[0]}x{base.size[1]}, {len(out_frames)} frame(s))")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", type=Path, default=DEFAULT_BASE, help="Base T90B hardware PNG")
    parser.add_argument("--lcd", type=Path, default=DEFAULT_LCD, help="160x40 LCD PNG or animated GIF")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT, help="Output hero banner (.gif or .png)")
    parser.add_argument("--demo-gif", action="store_true", help="Regenerate docs/design/assets/lcd-screen.gif first")
    parser.add_argument("--smooth", action="store_true", help="Use Lanczos instead of nearest-neighbor")
    args = parser.parse_args()

    if args.demo_gif:
        generate_demo_lcd_gif(args.lcd)
    render_hero(args.base, args.lcd, args.out, smooth=args.smooth)


if __name__ == "__main__":
    main()
