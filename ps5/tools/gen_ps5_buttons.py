#!/usr/bin/env python3
"""Draw the DualSense button prompts over SSX 3's menu atlases.

Reads the player's own extracted frontend/setup atlases (fe_1_12_art_.png and
su_1_1_art_.png) and draws the DualSense symbols over the Xbox button prompts,
matching the PlayStation 2 layout:
  Cross = jump, Square = boost + tweak, Circle = handplant,
  Triangle = cancel/tweak, L1/L2 = left grab, R1/R2 = right grab.

Usage: python3 gen_ps5_buttons.py [ATLAS_DIR] [OUT_DIR]

ATLAS_DIR defaults to the current directory and must contain the player's own
fe_1_12_art_.png and su_1_1_art_.png. OUT_DIR defaults to ATLAS_DIR. The
outputs (fe_art_ps5.png, su_art_ps5.png) are 1024x1024 (4x the 256x256 input).
Needs Pillow.

Button positions (original 256x256), measured from the game's atlases:
  Y=(11,239) X=(32,239) A=(53,239) B=(73,239)      face buttons
  Black=(94,239) White=(115,239)                     handplants
  L=(65,200) R=(156,200)  (round trigger glyphs)    -> L2 / R2
  L=(141,236) R=(172,236) (square trigger glyphs)   -> L2 / R2
"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

SCALE = 4
SYMBOL_COLOR = (255, 255, 255, 255)
LW = 2 * SCALE

FONTS = ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",)


def font(px):
    for p in FONTS:
        try:
            return ImageFont.truetype(p, px)
        except Exception:
            pass
    return ImageFont.load_default()


FACE = [
    (11, 239, "triangle"),   # Y -> Triangle
    (32, 239, "square"),     # X -> Square
    (53, 239, "cross"),      # A -> Cross
    (73, 239, "square"),     # B -> Square
    (94, 239, "circle"),     # Black -> Circle (handplant)
    (115, 239, "circle"),    # White -> Circle (handplant)
]
ROUND_TRIG = [
    (65, 200, "L2"),
    (156, 200, "R2"),
]
SQUARE_TRIG = [
    (141, 236, "L2"),
    (172, 236, "R2"),
]


def draw_symbol(d, cx, cy, kind):
    s = 7 * SCALE
    if kind == "triangle":
        d.polygon([(cx, cy - s), (cx - s, cy + int(s * 0.7)), (cx + s, cy + int(s * 0.7))],
                  outline=SYMBOL_COLOR, width=LW)
    elif kind == "square":
        d.rectangle([cx - s, cy - s, cx + s, cy + s], outline=SYMBOL_COLOR, width=LW)
    elif kind == "cross":
        d.line([cx - s, cy - s, cx + s, cy + s], fill=SYMBOL_COLOR, width=LW)
        d.line([cx - s, cy + s, cx + s, cy - s], fill=SYMBOL_COLOR, width=LW)
    elif kind == "circle":
        d.ellipse([cx - s, cy - s, cx + s, cy + s], outline=SYMBOL_COLOR, width=LW)


def draw_label(d, cx, cy, label, px_size):
    ft = font(px_size)
    b = d.textbbox((0, 0), label, font=ft)
    w = b[2] - b[0]
    h = b[3] - b[1]
    d.text((cx - w / 2 - b[0], cy - h / 2 - b[1]), label, font=ft, fill=SYMBOL_COLOR)


def clear(px, cx, cy, r, square=False):
    for dy in range(-r - 1, r + 2):
        for dx in range(-r - 1, r + 2):
            inside = (abs(dx) <= r and abs(dy) <= r) if square else (dx * dx + dy * dy <= (r + 1) * (r + 1))
            if inside:
                x, y = cx + dx, cy + dy
                if 0 <= x < 1024 and 0 <= y < 1024:
                    px[x, y] = (0, 0, 0, 0)


def process(src, dst):
    im = Image.open(src).convert("RGBA").resize((1024, 1024), Image.LANCZOS)
    px = im.load()
    for cx, cy, _ in FACE:
        clear(px, cx * SCALE, cy * SCALE, 10 * SCALE)
    for cx, cy, _ in ROUND_TRIG:
        clear(px, cx * SCALE, cy * SCALE, 16 * SCALE)
    for cx, cy, _ in SQUARE_TRIG:
        clear(px, cx * SCALE, cy * SCALE, 16 * SCALE, square=True)
    d = ImageDraw.Draw(im)
    for cx, cy, kind in FACE:
        draw_symbol(d, cx * SCALE, cy * SCALE, kind)
    for cx, cy, label in ROUND_TRIG:
        draw_label(d, cx * SCALE, cy * SCALE, label, 12 * SCALE)
    for cx, cy, label in SQUARE_TRIG:
        draw_label(d, cx * SCALE, cy * SCALE, label, 12 * SCALE)
    im.save(dst)
    print("generated:", dst, im.size)


def main():
    atlas = sys.argv[1] if len(sys.argv) > 1 else "."
    out = sys.argv[2] if len(sys.argv) > 2 else atlas
    process(os.path.join(atlas, "fe_1_12_art_.png"), os.path.join(out, "fe_art_ps5.png"))
    process(os.path.join(atlas, "su_1_1_art_.png"), os.path.join(out, "su_art_ps5.png"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
