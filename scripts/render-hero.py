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
# Tight vertical crop of the 1344x756 base so the GitHub banner has clean proportions
BANNER_CROP_Y = (230, 530)       # 1344 x 300 px

# Canonical 12x12 icons & colors from docs/design/DESIGN.md
ICONS = {
    "flame": (
        (0xFF, 0x9F, 0x0A), (0x3B, 0x28, 0x08),
        [
            "....##......", "....##......", ".....##.....", ".....###....",
            "....####....", "...#####....", "...######...", "..########..",
            ".####..####.", ".####..####.", "..########..", "..########..",
        ],
    ),
    "moon": (
        (0x7D, 0x7A, 0xFF), (0x21, 0x20, 0x42),
        [
            "....####....", "....####....", "..######....", ".#####......",
            ".####.......", "####........", "####........", ".####.......",
            ".#####......", "..######....", "....####....", "....####....",
        ],
    ),
    "bolt": (
        (0x30, 0xD1, 0x58), (0x0F, 0x33, 0x1B),
        [
            "......#####.", ".....######.", "....#####...", "...#####....",
            "..#####.....", "..########..", "..########..", ".########...",
            ".#######....", ".######.....", ".####.......", "..###.......",
        ],
    ),
    "gear": (
        (0x0A, 0x84, 0xFF), (0x0C, 0x28, 0x47),
        [
            "....####....", "##..####..##", "############", "..########..",
            "..##....##..", "..##....##..", "..##....##..", "..##....##..",
            "..########..", "############", "##..####..##", "....####....",
        ],
    ),
}
INACTIVE_GRAY = (0x63, 0x63, 0x66)

DIGITS = {
    "0": ["01110", "10001", "10011", "10101", "11001", "10001", "01110"],
    "2": ["01110", "10001", "00001", "00110", "01000", "10000", "11111"],
    "3": ["11110", "00001", "00001", "01110", "00001", "00001", "11110"],
    "4": ["00010", "00110", "01010", "10010", "11111", "00010", "00010"],
    "5": ["11111", "10000", "11110", "00001", "00001", "10001", "01110"],
    "C": ["01110", "10001", "10000", "10000", "10000", "10001", "01110"],
    "V": ["10001", "10001", "10001", "10001", "10001", "01010", "00100"],
}


def draw_icon(img: Image.Image, name: str, cx: int, cy: int, active: bool = True) -> None:
    accent, tint, grid = ICONS[name]
    d = ImageDraw.Draw(img)
    if active:
        d.rounded_rectangle([cx - 10, cy - 10, cx + 9, cy + 9], radius=4, fill=tint)
    col = accent if active else INACTIVE_GRAY
    x0, y0 = cx - 6, cy - 6
    for r, row in enumerate(grid):
        for c, ch in enumerate(row):
            if ch == "#":
                img.putpixel((x0 + c, y0 + r), col)


def draw_text(d: ImageDraw.ImageDraw, txt: str, x: int, y: int, s: int, color: tuple[int, int, int]) -> None:
    cx = x
    for ch in txt:
        for r, row in enumerate(DIGITS[ch]):
            for c, bit in enumerate(row):
                if bit == "1":
                    d.rectangle([cx + c * s, y + r * s, cx + (c + 1) * s - 1, y + (r + 1) * s - 1], fill=color)
        cx += 6 * s


def make_heat_frame(temp_str: str, bars: int) -> Image.Image:
    ui = Image.new("RGB", (160, 40), (0, 0, 0))
    d = ImageDraw.Draw(ui)
    draw_icon(ui, "flame", 16, 20, active=True)
    draw_text(d, temp_str, 34, 9, 3, (255, 255, 255))
    d.rectangle([90, 9, 93, 12], outline=(0xFF, 0x9F, 0x0A))
    draw_text(d, "C", 96, 9, 2, (0xFF, 0x9F, 0x0A))
    draw_text(d, "20V", 118, 8, 2, (0x0A, 0x84, 0xFF))
    for i in range(6):
        bx = 116 + i * 6
        col = (0x30, 0xD1, 0x58) if i < bars else (0x24, 0x24, 0x26)
        d.rectangle([bx, 25, bx + 3, 32], fill=col)
    return ui


def make_dock_frame(active_idx: int) -> Image.Image:
    ui = Image.new("RGB", (160, 40), (0, 0, 0))
    order = ["flame", "moon", "bolt", "gear"]
    centers = [24, 61, 99, 136]
    for i, name in enumerate(order):
        draw_icon(ui, name, centers[i], 20, active=(i == active_idx))
    return ui


def generate_demo_lcd_gif(out_path: Path) -> None:
    frames = [
        make_heat_frame("320", 6),
        make_heat_frame("345", 5),
        make_heat_frame("350", 3),
        make_heat_frame("350", 2),
        make_dock_frame(0),
        make_dock_frame(1),
        make_dock_frame(2),
        make_dock_frame(3),
    ]
    durations = [500, 500, 900, 900, 650, 650, 650, 650]
    out_path.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(out_path, save_all=True, append_images=frames[1:], duration=durations, loop=0)
    print(f"Generated standalone animated LCD GIF: {out_path} ({len(frames)} frames)")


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
