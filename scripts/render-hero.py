#!/usr/bin/env python3
"""Capture the real <canvas id="lcd"> from docs/design/ui-themes.html and composite it onto t90b-base.png.

Usage:
  uv run --with playwright --with pillow python3 scripts/render-hero.py
"""

import argparse
import base64
import io
from pathlib import Path
from PIL import Image, ImageSequence

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_HTML = REPO_ROOT / "docs/design/ui-themes.html"
DEFAULT_BASE = REPO_ROOT / "docs/design/assets/t90b-base.png"
DEFAULT_LCD = REPO_ROOT / "docs/design/assets/lcd-screen.gif"
DEFAULT_OUT = REPO_ROOT / "docs/design/hero-banner.gif"

# Exact interior LCD rectangle (x0, y0, x1, y1) inside t90b-base.png (1344x756)
LCD_BOX = (969, 357, 1194, 414)  # 225 x 57 px (~4:1, matching 160x40 GC9D01)
BANNER_CROP_Y = (230, 530)       # 1344 x 300 px


def capture_from_html(html_path: Path, out_gif: Path) -> None:
    """Open ui-themes.html in headless Chrome and capture real 160x40 LCD frames."""
    from playwright.sync_api import sync_playwright

    frames: list[Image.Image] = []
    durations: list[int] = []

    def grab(page, ms: int) -> None:
        data_url = page.evaluate("() => document.getElementById('lcd').toDataURL('image/png')")
        raw = base64.b64decode(data_url.split(",", 1)[1])
        img = Image.open(io.BytesIO(raw)).convert("RGB")
        # Downscale 640x160 (4x zoom) cleanly back to native 160x40
        frames.append(img.resize((160, 40), Image.Resampling.NEAREST))
        durations.append(ms)

    with sync_playwright() as p:
        browser = p.chromium.launch(channel="chrome", headless=True)
        page = browser.new_page(viewport={"width": 1000, "height": 700})
        page.goto(html_path.resolve().as_uri(), wait_until="load")

        # Turn off the 160x40 grid overlay so we capture the pure device display
        if page.locator("#grid-toggle").is_checked():
            page.locator("#grid-toggle").uncheck()
        page.wait_for_timeout(300)

        # 1. Theme A · Watch Dock: cycle through the 4 categories
        grab(page, 700)                       # Thermal (flame)
        for _ in range(3):
            page.click("#act-b-short")
            page.wait_for_timeout(350)
            grab(page, 650)                   # Sleep, Power, System

        # 2. Cycle back to Thermal and open category list
        page.click("#act-b-short")
        page.wait_for_timeout(350)
        page.click("#act-b-long")
        page.wait_for_timeout(350)
        grab(page, 900)                       # Thermal list view

        # 3. Switch to Work / Heating screen (A+B) in Theme A
        page.click("#act-ab")
        page.wait_for_timeout(350)
        grab(page, 1000)                      # Theme A Standby / Work

        # 4. Toggle heating ON with A short
        page.click("#act-a-short")
        page.wait_for_timeout(450)
        grab(page, 1200)                      # Theme A Heating

        # 5. Switch to Theme B · Pro Stack
        page.click("#mode-stack")
        page.wait_for_timeout(450)
        grab(page, 1200)                      # Theme B Pro Stack

        browser.close()

    out_gif.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(out_gif, save_all=True, append_images=frames[1:], duration=durations, loop=0)
    print(f"Captured {len(frames)} real LCD frames from {html_path.name} -> {out_gif}")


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
    parser.add_argument("--html", type=Path, default=DEFAULT_HTML, help="Path to ui-themes.html")
    parser.add_argument("--base", type=Path, default=DEFAULT_BASE, help="Base T90B hardware PNG")
    parser.add_argument("--lcd", type=Path, default=DEFAULT_LCD, help="160x40 LCD PNG or animated GIF")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT, help="Output hero banner (.gif or .png)")
    parser.add_argument("--skip-capture", action="store_true", help="Reuse existing --lcd file without launching Chrome")
    parser.add_argument("--smooth", action="store_true", help="Use Lanczos instead of nearest-neighbor")
    args = parser.parse_args()

    if not args.skip_capture:
        capture_from_html(args.html, args.lcd)
    render_hero(args.base, args.lcd, args.out, smooth=args.smooth)


if __name__ == "__main__":
    main()
