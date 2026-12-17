#!/usr/bin/env python3
"""Draws the Caesium mark and writes assets/caesium.ico and assets/caesium.png.

The mark: a dark rounded tile, an open ring in the house teal (the "C") and an
amber core. Run from the repository root:

    python scripts/make-icon.py

Needs Pillow. The .ico carries 16, 24, 32, 48, 64, 128 and 256 px frames so
the exe, the title bar, the taskbar and the Start Menu shortcut stay sharp.
"""
from pathlib import Path

from PIL import Image, ImageDraw

INK = (16, 20, 24, 255)
TILE = (27, 34, 41, 255)
TEAL = (53, 214, 192, 255)
TEAL_HI = (122, 236, 219, 255)
AMBER = (233, 180, 84, 255)

SIZES = [16, 24, 32, 48, 64, 128, 256]


def draw_mark(size: int) -> Image.Image:
    # Draw at 4x and downsample: thin rings stay smooth at 16 px.
    scale = 4
    big = size * scale
    image = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)

    margin = big * 0.04
    radius = big * 0.22
    draw.rounded_rectangle(
        [margin, margin, big - margin, big - margin], radius=radius, fill=INK
    )
    inset = big * 0.09
    draw.rounded_rectangle(
        [inset, inset, big - inset, big - inset],
        radius=radius * 0.8,
        fill=TILE,
        outline=TEAL,
        width=max(1, int(big * 0.025)),
    )

    # Open ring: a full teal ring, then the right wedge erased to read as "C".
    cx, cy = big * 0.5, big * 0.5
    ring_r = big * 0.255
    ring_w = max(2, int(big * 0.085))
    draw.ellipse(
        [cx - ring_r, cy - ring_r, cx + ring_r, cy + ring_r],
        outline=TEAL_HI,
        width=ring_w,
    )
    wedge = [cx + big * 0.035, cy - big * 0.16, cx + big * 0.36, cy + big * 0.16]
    draw.rounded_rectangle(wedge, radius=big * 0.03, fill=TILE)
    # Re-close the ring ends so the opening has clean square caps.
    cap = ring_w * 0.5
    draw.rectangle(
        [cx + big * 0.035 - cap, cy - big * 0.16 - ring_w * 0.1, cx + big * 0.035 + cap, cy - big * 0.16 + ring_w * 0.1],
        fill=TILE,
    )

    # Amber core.
    core = big * 0.075
    draw.ellipse([cx - core, cy - core, cx + core, cy + core], fill=AMBER)

    return image.resize((size, size), Image.LANCZOS)


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    assets = root / "assets"
    assets.mkdir(exist_ok=True)
    frames = [draw_mark(size) for size in SIZES]
    frames[-1].save(assets / "caesium.png")
    # Pillow builds the multi-frame ICO from the 256 px frame and writes one
    # entry per requested size.
    frames[-1].save(assets / "caesium.ico", format="ICO", sizes=[(size, size) for size in SIZES])
    print(f"wrote {assets / 'caesium.ico'} ({len(SIZES)} frames) and caesium.png")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
