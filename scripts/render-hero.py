#!/usr/bin/env python3
"""Composite a 160x40 OpenT90B LCD screen image onto the HD T90B hardware base."""

import argparse
from pathlib import Path
from PIL import Image

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_BASE = REPO_ROOT / "docs/design/assets/t90b-base.png"
DEFAULT_LCD = REPO_ROOT / "docs/design/assets/lcd-screen.png"
DEFAULT_OUT = REPO_ROOT / "docs/design/hero-banner.png"

# Exact interior LCD rectangle (x0, y0, x1, y1) inside t90b-base.png (1344x756)
LCD_BOX = (969, 357, 1194, 414)  # 225 x 57 px (~4:1, matching 160x40 GC9D01)


def render_hero(base_path: Path, lcd_path: Path, out_path: Path, smooth: bool = False) -> None:
    base = Image.open(base_path).convert("RGB")
    lcd = Image.open(lcd_path).convert("RGB")

    x0, y0, x1, y1 = LCD_BOX
    target_size = (x1 - x0, y1 - y0)
    resample = Image.Resampling.LANCZOS if smooth else Image.Resampling.NEAREST
    lcd_fit = lcd.resize(target_size, resample)

    base.paste(lcd_fit, (x0, y0))
    out_path.parent.mkdir(parents=True, exist_ok=True)
    base.save(out_path, optimize=True)
    print(f"Rendered {out_path} ({base.size[0]}x{base.size[1]}) using {lcd_path.name}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", type=Path, default=DEFAULT_BASE, help="Base T90B hardware PNG")
    parser.add_argument("--lcd", type=Path, default=DEFAULT_LCD, help="160x40 LCD screen image")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT, help="Output hero banner PNG")
    parser.add_argument("--smooth", action="store_true", help="Use Lanczos instead of crisp nearest-neighbor")
    args = parser.parse_args()
    render_hero(args.base, args.lcd, args.out, smooth=args.smooth)


if __name__ == "__main__":
    main()
