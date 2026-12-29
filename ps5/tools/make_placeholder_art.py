#!/usr/bin/env python3
"""Generate the original, game-free placeholder art for the PS5 SSX 3 port.

Outputs:
  icon0.png    512x512 home-screen icon
  pic0.png     3840x2160 home-screen background (encoded to pic0.dds BC7)
  sidebar.png  512x320 transparent in-game menu side-bar art

Everything is drawn from scratch with Pillow; no game textures, logos or
extracted artwork are used. Needs Pillow and DejaVu Sans Bold.
"""
import math
import random
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONT_BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def vgrad(w, h, stops):
    """Vertical gradient; stops = [(pos0..1, (r,g,b)), ...]."""
    img = Image.new("RGB", (1, h))
    px = img.load()
    for y in range(h):
        t = y / max(1, h - 1)
        for i in range(len(stops) - 1):
            p0, c0 = stops[i]
            p1, c1 = stops[i + 1]
            if p0 <= t <= p1:
                f = (t - p0) / max(1e-9, p1 - p0)
                px[0, y] = tuple(int(c0[k] + (c1[k] - c0[k]) * f) for k in range(3))
                break
        else:
            px[0, y] = stops[-1][1]
    return img.resize((w, h))


def glow(size, center, radius, color, alpha=150, blur=120):
    layer = Image.new("RGBA", size, (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    cx, cy = center
    d.ellipse((cx - radius, cy - radius, cx + radius, cy + radius), fill=color + (alpha,))
    return layer.filter(ImageFilter.GaussianBlur(blur))


def stars(w, h, n, seed=7, max_y=None, color=(220, 240, 255)):
    rng = random.Random(seed)
    layer = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    max_y = max_y or h
    for _ in range(n):
        x = rng.uniform(0, w)
        y = rng.uniform(0, max_y) ** 1.0
        r = rng.choice([0.7, 0.9, 1.2, 1.5, 2.0])
        a = int(rng.uniform(60, 210))
        d.ellipse((x - r, y - r, x + r, y + r), fill=color + (a,))
    return layer


def snow_spray(d, pts, rng, color=(255, 255, 255), n=90, spread=70):
    for _ in range(n):
        x0, y0 = rng.choice(pts)
        ang = rng.uniform(-math.pi, 0.3)
        dist = rng.uniform(0, spread) ** 1.4 / (spread ** 0.4)
        x = x0 + math.cos(ang) * dist + rng.uniform(-25, 25)
        y = y0 + math.sin(ang) * dist * 0.55 + rng.uniform(-20, 20)
        r = rng.uniform(1.2, 5.8)
        a = int(rng.uniform(55, 220))
        d.ellipse((x - r, y - r, x + r, y + r), fill=color + (a,))


def snowboarder(d, x, y, s, color=(8, 20, 34, 255)):
    """Small original side-view snowboarder crouching into a carve."""
    b1 = (x - s * 1.00, y + s * 0.58)
    b2 = (x + s * 0.95, y + s * 0.32)
    bw = max(4, int(s * 0.32))
    d.line((b1, b2), fill=color, width=bw)
    for bx, by in (b1, b2):
        r = bw // 2
        d.ellipse((bx - r, by - r, bx + r, by + r), fill=color)
    lw = max(4, int(s * 0.25))
    knee = (x - s * 0.30, y + s * 0.15)
    hip = (x - s * 0.08, y - s * 0.48)
    foot = (x - s * 0.10, y + s * 0.41)
    d.line((foot, knee, hip), fill=color, width=lw, joint="curve")
    shoulder = (x + s * 0.42, y - s * 1.28)
    d.line((hip, shoulder), fill=color, width=max(5, int(s * 0.38)))
    aw = max(3, int(s * 0.16))
    d.line((shoulder, (x - s * 0.42, y - s * 0.98)), fill=color, width=aw)
    d.line((shoulder, (x + s * 0.95, y - s * 0.92)), fill=color, width=aw)
    hx, hy, hr = x + s * 0.62, y - s * 1.62, s * 0.30
    d.ellipse((hx - hr, hy - hr, hx + hr, hy + hr), fill=color)
    d.line((hx - hr * 0.30, hy - hr * 0.05, hx + hr * 0.70, hy - hr * 0.20),
           fill=(120, 220, 255, 255), width=max(2, int(s * 0.09)))


def make_icon(out):
    S = 1024
    img = vgrad(S, S, [(0.0, (5, 13, 30)), (0.45, (11, 42, 74)), (0.78, (22, 82, 118)), (1.0, (9, 28, 52))]).convert("RGBA")
    img.alpha_composite(glow((S, S), (735, 270), 190, (86, 190, 255), 150, 140))
    img.alpha_composite(glow((S, S), (250, 360), 220, (40, 120, 190), 90, 160))
    img.alpha_composite(stars(S, S, 150, seed=11, max_y=560))

    d = ImageDraw.Draw(img)
    d.polygon([(-20, 690), (120, 540), (210, 605), (330, 455), (445, 590), (560, 505), (670, 620),
               (790, 500), (890, 585), (1024, 470), (1024, 1024), (-20, 1024)], fill=(14, 45, 76, 255))
    d.polygon([(330, 455), (285, 522), (318, 512), (342, 535), (374, 505)], fill=(96, 150, 184, 255))
    d.polygon([(790, 500), (742, 570), (778, 558), (808, 584), (842, 548)], fill=(92, 146, 181, 255))
    d.polygon([(-20, 760), (90, 650), (210, 730), (350, 590), (470, 720), (600, 640), (760, 760),
               (880, 650), (1024, 730), (1024, 1024), (-20, 1024)], fill=(8, 29, 52, 255))
    d.polygon([(160, 1024), (500, 395), (610, 520), (735, 670), (850, 1024)], fill=(12, 38, 65, 255))
    d.polygon([(500, 395), (580, 500), (520, 560), (480, 655), (430, 560), (458, 500)], fill=(234, 244, 252, 255))
    d.polygon([(500, 395), (458, 500), (430, 560), (495, 735), (522, 610), (555, 520)], fill=(174, 209, 231, 255))
    d.polygon([(580, 500), (650, 600), (585, 720), (560, 610), (555, 520)], fill=(204, 227, 242, 255))
    d.polygon([(-20, 860), (210, 815), (460, 842), (700, 800), (900, 850), (1044, 825), (1044, 1044), (-20, 1044)],
              fill=(232, 243, 251, 255))
    d.polygon([(-20, 900), (240, 865), (500, 900), (760, 870), (1024, 910), (1024, 1044), (-20, 1044)],
              fill=(202, 224, 240, 255))
    d.polygon([(-20, 965), (300, 935), (650, 975), (1024, 945), (1024, 1044), (-20, 1044)],
              fill=(173, 207, 229, 255))
    trail = [(120, 930), (260, 905), (390, 918), (530, 895), (650, 880)]
    d.line(trail, fill=(150, 192, 218, 255), width=9, joint="curve")
    for i in range(len(trail) - 1):
        x0, y0 = trail[i]
        x1, y1 = trail[i + 1]
        d.line((x0, y0 + 7, x1, y1 + 7), fill=(250, 253, 255, 255), width=5)
    snowboarder(d, 690, 862, 47, color=(7, 20, 36, 255))
    rng = random.Random(21)
    snow_spray(d, [(655, 880), (700, 876), (740, 885)], rng, n=80, spread=95)

    font = ImageFont.truetype(FONT_BOLD, 128)
    title = "SSX 3"
    widths = [d.textlength(ch, font=font) for ch in title]
    gap = 4
    total = sum(widths) + gap * (len(title) - 1)
    x = (S - total) / 2
    y = 120
    shadow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    sd = ImageDraw.Draw(shadow)
    xx = x
    for ch, w in zip(title, widths):
        sd.text((xx + 4, y + 6), ch, font=font, fill=(0, 0, 0, 160))
        xx += w + gap
    img.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(6)))
    d = ImageDraw.Draw(img)
    xx = x
    for ch, w in zip(title, widths):
        d.text((xx, y), ch, font=font, fill=(244, 250, 255, 255))
        xx += w + gap
    d.rounded_rectangle((x + 56, y + 154, x + total - 56, y + 162), radius=4, fill=(112, 208, 255, 255))

    img.convert("RGB").resize((512, 512), Image.LANCZOS).save(out)


def make_background(out):
    W, H = 1920, 1080
    img = vgrad(W, H, [(0.0, (4, 10, 26)), (0.30, (10, 35, 66)), (0.56, (31, 86, 124)),
                       (0.72, (120, 158, 170)), (0.84, (238, 178, 126)), (1.0, (18, 39, 62))]).convert("RGBA")
    img.alpha_composite(glow((W, H), (1420, 655), 260, (255, 184, 120), 185, 190))
    img.alpha_composite(glow((W, H), (1420, 655), 78, (255, 232, 196), 235, 28))
    img.alpha_composite(glow((W, H), (360, 300), 360, (35, 115, 175), 90, 220))
    img.alpha_composite(stars(W, H, 260, seed=31, max_y=520))

    d = ImageDraw.Draw(img)
    cloud = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    cd = ImageDraw.Draw(cloud)
    rng = random.Random(5)
    for _ in range(22):
        cx = rng.uniform(-100, W + 100)
        cy = rng.uniform(300, 630)
        cw = rng.uniform(180, 520)
        ch = rng.uniform(8, 24)
        cd.ellipse((cx - cw, cy - ch, cx + cw, cy + ch), fill=(226, 222, 214, rng.randint(15, 48)))
    img.alpha_composite(cloud.filter(ImageFilter.GaussianBlur(10)))
    d = ImageDraw.Draw(img)

    d.polygon([(-40, 760), (140, 610), (300, 690), (520, 520), (690, 680), (890, 560), (1080, 700),
               (1280, 545), (1480, 690), (1700, 565), (1960, 690), (1960, 1120), (-40, 1120)],
              fill=(24, 55, 84, 255))
    for peak, l, r in [((520, 520), 488, 558), ((890, 560), 850, 930), ((1280, 545), 1235, 1328), ((1700, 565), 1655, 1742)]:
        px, py = peak
        d.polygon([(px, py), (l, py + 92), (px - 12, py + 76), (px + 14, py + 96), (r, py + 76)],
                  fill=(120, 158, 182, 255))
    d.polygon([(-40, 850), (170, 700), (350, 790), (560, 630), (760, 790), (940, 700), (1160, 830),
               (1380, 680), (1580, 800), (1780, 690), (1960, 790), (1960, 1120), (-40, 1120)],
              fill=(13, 38, 63, 255))
    d.polygon([(560, 630), (468, 760), (545, 720), (596, 765), (642, 706)], fill=(214, 229, 240, 255))
    d.polygon([(1380, 680), (1290, 790), (1368, 755), (1420, 795), (1470, 742)], fill=(220, 235, 244, 255))
    d.polygon([(170, 700), (96, 790), (160, 768), (196, 800), (236, 762)], fill=(190, 214, 231, 255))
    d.polygon([(900, 1120), (1250, 535), (1370, 660), (1555, 880), (1810, 1120)], fill=(9, 28, 48, 255))
    d.polygon([(1250, 535), (1340, 650), (1280, 720), (1230, 830), (1168, 720), (1200, 640)], fill=(244, 249, 253, 255))
    d.polygon([(1250, 535), (1200, 640), (1168, 720), (1248, 920), (1288, 770), (1318, 670)], fill=(183, 211, 229, 255))
    d.polygon([(1340, 650), (1430, 770), (1352, 910), (1318, 790), (1318, 670)], fill=(208, 228, 241, 255))

    d.polygon([(-40, 880), (260, 825), (520, 850), (760, 800), (1010, 835), (1260, 790), (1540, 850),
               (1800, 815), (1960, 840), (1960, 1120), (-40, 1120)], fill=(227, 240, 249, 255))
    d.polygon([(-40, 940), (280, 900), (580, 930), (860, 890), (1160, 935), (1470, 900), (1760, 945),
               (1960, 920), (1960, 1120), (-40, 1120)], fill=(193, 218, 235, 255))
    d.polygon([(-40, 1015), (360, 985), (760, 1025), (1180, 990), (1580, 1030), (1960, 1000), (1960, 1120), (-40, 1120)],
              fill=(158, 195, 220, 255))

    trail = [(330, 1040), (470, 1005), (610, 1020), (760, 975), (905, 940), (1035, 890)]
    d.line(trail, fill=(135, 180, 208, 255), width=17, joint="curve")
    for i in range(len(trail) - 1):
        x0, y0 = trail[i]
        x1, y1 = trail[i + 1]
        d.line((x0, y0 + 13, x1, y1 + 13), fill=(252, 254, 255, 255), width=9)
    snowboarder(d, 1085, 878, 56, color=(6, 18, 33, 255))
    rng = random.Random(17)
    snow_spray(d, [(1040, 900), (1090, 885), (1145, 892)], rng, n=150, spread=160)

    d = ImageDraw.Draw(img)
    rng = random.Random(91)
    for _ in range(110):
        x = rng.uniform(0, W)
        y = rng.uniform(0, H)
        r = rng.uniform(0.8, 2.8)
        d.ellipse((x - r, y - r, x + r, y + r), fill=(235, 246, 255, rng.randint(25, 110)))

    final = img.convert("RGB").resize((3840, 2160), Image.LANCZOS)
    final.save(out)


def make_sidebar(out):
    """Original placeholder art for the pillarbox bars in 4:3 menu screens."""
    K = 2
    W, H = 512, 320
    WS, HS = W * K, H * K

    def p(x, y):
        return (int(round(x * K)), int(round(y * K)))

    img = Image.new("RGBA", (WS, HS), (0, 0, 0, 0))
    haze = glow((WS, HS), p(256, 198), 230 * K, (70, 150, 220), 55, 60 * K)
    # Fade the haze out before the top and side edges so no box shows on the bars.
    hp = haze.load()
    fade = 18 * K
    for y in range(HS):
        fy = min(1.0, y / fade)
        for x in range(WS):
            r, g, b, a = hp[x, y]
            if a:
                f = fy * min(1.0, x / fade, (WS - 1 - x) / fade)
                hp[x, y] = (r, g, b, int(a * f))
    img.alpha_composite(haze)

    star_layer = Image.new("RGBA", (WS, HS), (0, 0, 0, 0))
    sd = ImageDraw.Draw(star_layer)
    rng = random.Random(44)
    for _ in range(34):
        x = rng.uniform(10, W - 10) * K
        y = rng.uniform(10, 175) * K
        r = rng.uniform(0.6, 1.5) * K
        sd.ellipse((x - r, y - r, x + r, y + r), fill=(225, 242, 255, rng.randint(70, 180)))
    img.alpha_composite(star_layer)

    d = ImageDraw.Draw(img)

    # Mountain range, drawn behind the title and foreground.
    d.polygon([p(-10, 255), p(55, 205), p(115, 235), p(175, 195), p(235, 238), p(300, 198),
               p(365, 232), p(430, 192), p(522, 240), p(522, 330), p(-10, 330)],
              fill=(36, 92, 140, 235))
    for peak, l, r in [((175, 195), 151, 201), ((300, 198), 276, 324), ((430, 192), 406, 454)]:
        px, py = peak
        d.polygon([p(px, py), p(l, py + 34), p(px - 5, py + 27), p(px + 7, py + 35), p(r, py + 27)],
                  fill=(152, 194, 224, 235))
    d.polygon([p(85, 285), p(205, 150), p(255, 200), p(315, 285)], fill=(10, 32, 56, 255))
    d.polygon([p(205, 150), p(232, 180), p(214, 196), p(200, 212), p(180, 184)], fill=(236, 246, 252, 255))
    d.polygon([p(205, 150), p(180, 184), p(200, 212), p(188, 244), p(223, 200), p(215, 184)], fill=(170, 206, 230, 255))
    d.polygon([p(232, 180), p(258, 216), p(234, 242), p(223, 200)], fill=(206, 228, 242, 255))
    d.polygon([p(280, 290), p(370, 185), p(430, 245), p(462, 290)], fill=(15, 46, 76, 255))
    d.polygon([p(370, 185), p(397, 219), p(380, 233), p(365, 223), p(348, 228)], fill=(232, 244, 252, 255))
    d.polygon([p(370, 185), p(348, 228), p(365, 223), p(360, 242), p(384, 224), p(377, 209)], fill=(168, 204, 228, 255))

    # Snowy foreground slope.
    d.polygon([p(-10, 262), p(70, 248), p(150, 258), p(230, 244), p(310, 255), p(390, 242),
               p(450, 252), p(522, 246), p(522, 330), p(-10, 330)], fill=(232, 244, 252, 255))
    d.polygon([p(-10, 288), p(110, 278), p(250, 292), p(390, 278), p(522, 286), p(522, 330), p(-10, 330)],
              fill=(190, 218, 236, 255))
    d.polygon([p(-10, 306), p(160, 298), p(330, 310), p(522, 300), p(522, 330), p(-10, 330)],
              fill=(160, 198, 222, 255))

    # Carve trail and rider.
    trail = [(188, 278), (242, 270), (296, 276), (354, 263), (390, 254)]
    d.line([p(*pt) for pt in trail], fill=(135, 180, 208, 255), width=4 * K, joint="curve")
    for i in range(len(trail) - 1):
        x0, y0 = trail[i]
        x1, y1 = trail[i + 1]
        d.line((*p(x0, y0 + 4), *p(x1, y1 + 4)), fill=(252, 254, 255, 255), width=2 * K)
    snowboarder(d, 372 * K, 251 * K, 24 * K, color=(7, 20, 36, 255))
    spray = Image.new("RGBA", (WS, HS), (0, 0, 0, 0))
    sp = ImageDraw.Draw(spray)
    snow_spray(sp, [(348 * K, 258 * K), (366 * K, 252 * K), (386 * K, 250 * K)], rng,
               n=52, spread=34 * K)
    img.alpha_composite(spray)
    d = ImageDraw.Draw(img)

    # Title text: plain typographic treatment, not the game logo.
    font = ImageFont.truetype(FONT_BOLD, 108 * K)
    title = "SSX 3"
    widths = [d.textlength(ch, font=font) for ch in title]
    gap = 3 * K
    total = sum(widths) + gap * (len(title) - 1)
    x = (WS - total) / 2
    y = 18 * K
    shadow = Image.new("RGBA", (WS, HS), (0, 0, 0, 0))
    shd = ImageDraw.Draw(shadow)
    xx = x
    for ch, w in zip(title, widths):
        shd.text((xx + 4 * K, y + 5 * K), ch, font=font, fill=(0, 0, 0, 170))
        xx += w + gap
    img.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(5 * K)))
    d = ImageDraw.Draw(img)
    xx = x
    for ch, w in zip(title, widths):
        d.text((xx, y), ch, font=font, fill=(244, 250, 255, 255))
        xx += w + gap
    bar_w = total * 0.46
    bx0 = (WS - bar_w) / 2
    d.rounded_rectangle((bx0, 147 * K, bx0 + bar_w, 155 * K), radius=4 * K, fill=(112, 208, 255, 255))

    img.resize((W, H), Image.LANCZOS).save(out)


def main():
    outdir = sys.argv[1] if len(sys.argv) > 1 else "."
    make_icon(outdir + "/icon0.png")
    make_background(outdir + "/pic0.png")
    make_sidebar(outdir + "/sidebar.png")
    print("wrote", outdir + "/icon0.png", outdir + "/pic0.png", outdir + "/sidebar.png")


if __name__ == "__main__":
    main()
