#!/usr/bin/env python3
"""Draws the console pictures for Pocket's library cards.

Each console is drawn from simple shapes in a tabletop three-quarter view:
a lit top face, a darker front face for thickness, a soft shadow, and the
real hardware's layout and colours (no logos or wordmarks). Drawn at 4x and
scaled down, so edges are smooth at the PSP's resolution.

    python3 make_console_art.py OUT_DIR      # PNGs, for looking at
    python3 make_console_art.py --c FILE.c   # embedded in the EBOOT
"""
import io
import sys
from PIL import Image, ImageDraw, ImageFilter, ImageChops

W, H = 120, 80          # size on the card
S = 4                   # supersampling
CW, CH = W * S, H * S


def C(h, a=255):
    h = h.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), a)


def mix(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(4))


def shade(c, k):
    """k < 1 darker, k > 1 lighter."""
    if k < 1:
        return mix(c, (0, 0, 0, c[3]), 1 - k)
    return mix(c, (255, 255, 255, c[3]), k - 1)


class Art:
    def __init__(self):
        self.img = Image.new("RGBA", (CW, CH), (0, 0, 0, 0))

    # --- masks -------------------------------------------------------------
    def mask(self, fn):
        m = Image.new("L", (CW, CH), 0)
        fn(ImageDraw.Draw(m))
        return m

    def rrect_mask(self, box, r):
        return self.mask(lambda d: d.rounded_rectangle([v * S for v in box], r * S, fill=255))

    def poly_mask(self, pts):
        return self.mask(lambda d: d.polygon([(x * S, y * S) for x, y in pts], fill=255))

    def ellipse_mask(self, box):
        return self.mask(lambda d: d.ellipse([v * S for v in box], fill=255))

    # --- painting ----------------------------------------------------------
    def fill(self, m, col):
        self.img.paste(Image.new("RGBA", (CW, CH), col), (0, 0), m)

    def gradient(self, m, top, bottom, horizontal=False):
        g = Image.new("RGBA", (CW, CH))
        px = g.load()
        n = CW if horizontal else CH
        cols = [mix(top, bottom, i / (n - 1)) for i in range(n)]
        bbox = m.getbbox()
        if not bbox:
            return
        x0, y0, x1, y1 = bbox
        span = max(1, (x1 - x0) if horizontal else (y1 - y0))
        for y in range(y0, y1):
            for x in range(x0, x1):
                t = ((x - x0) if horizontal else (y - y0)) / span
                px[x, y] = mix(top, bottom, t)
        self.img.paste(g, (0, 0), m)

    def shadow(self, box, strength=110):
        m = self.ellipse_mask(box).filter(ImageFilter.GaussianBlur(6 * S))
        sh = Image.new("RGBA", (CW, CH), (0, 0, 0, 0))
        sh.putalpha(m.point(lambda v: v * strength // 255))
        self.img = Image.alpha_composite(self.img, sh)

    def edge_light(self, m, amount=90, px=1):
        """A bright rim along the top edge of a face."""
        shifted = ImageChops.offset(m, 0, px * S)
        rim = ImageChops.subtract(m, shifted)
        self.fill(rim.point(lambda v: v * amount // 255), (255, 255, 255, 255))

    def solid(self, m, top_col, depth, side_col=None, light=True, side_dark=0.62):
        """A block: the face m extruded downwards by depth (thickness)."""
        side_col = side_col or shade(top_col, side_dark)
        if depth:
            ext = m.copy()
            for d in range(1, depth * S + 1):
                ext = ImageChops.lighter(ext, ImageChops.offset(m, 0, d))
            side = ImageChops.subtract(ext, m)
            self.gradient(side, shade(side_col, 1.08), shade(side_col, 0.8))
        self.gradient(m, shade(top_col, 1.12), shade(top_col, 0.92))
        if light:
            self.edge_light(m)
        return m

    def rect(self, box, col, r=1):
        self.fill(self.rrect_mask(box, r), col)

    def circle(self, cx, cy, r, col, ring=None):
        m = self.ellipse_mask([cx - r, cy - r, cx + r, cy + r])
        if ring:
            self.fill(self.ellipse_mask([cx - r - 0.6, cy - r - 0.6, cx + r + 0.6, cy + r + 0.6]), ring)
        self.gradient(m, shade(col, 1.25), shade(col, 0.85))

    def dpad(self, cx, cy, s, col=C("1c1c1e")):
        t = s / 3
        self.rect([cx - s / 2, cy - t / 2, cx + s / 2, cy + t / 2], col, 0.6)
        self.rect([cx - t / 2, cy - s / 2, cx + t / 2, cy + s / 2], col, 0.6)

    def screen(self, box, bezel, glass, r=2, inner=2):
        self.fill(self.rrect_mask(box, r), bezel)
        x0, y0, x1, y1 = box
        g = self.rrect_mask([x0 + inner, y0 + inner, x1 - inner, y1 - inner], 0.8)
        self.gradient(g, shade(glass, 1.25), shade(glass, 0.85))
        # a faint reflection
        refl = self.poly_mask([(x0 + inner, y0 + inner), (x0 + (x1 - x0) * 0.55, y0 + inner),
                               (x0 + (x1 - x0) * 0.30, y1 - inner), (x0 + inner, y1 - inner)])
        self.fill(ImageChops.multiply(refl, g).point(lambda v: v * 30 // 255), (255, 255, 255, 255))

    def ribs(self, x0, x1, y0, y1, n, col, vertical=True):
        for i in range(n):
            if vertical:
                x = x0 + (x1 - x0) * (i + 0.5) / n
                self.rect([x - 0.35, y0, x + 0.35, y1], col, 0)
            else:
                y = y0 + (y1 - y0) * (i + 0.5) / n
                self.rect([x0, y - 0.3, x1, y + 0.3], col, 0)

    def done(self):
        return self.img.resize((W, H), Image.LANCZOS)


# --- consoles ----------------------------------------------------------------
# Coordinates are in card pixels (120 x 80); the y axis is already foreshortened
# for the three-quarter view, and solid() adds the front face.

def psp():
    a = Art()
    a.shadow([10, 58, 110, 76])
    body = a.rrect_mask([8, 24, 112, 62], 17)
    a.solid(body, C("2a2a2e"), 4, side_dark=0.5)
    a.screen([33, 27, 87, 58], C("0d0d0f"), C("1b2440"), r=1.5, inner=1.6)
    a.dpad(20, 37, 9, C("3a3a40"))
    a.circle(19, 51, 3.4, C("4a4a50"), ring=C("151517"))             # analog nub
    for dx, dy in ((0, -5), (5, 0), (0, 5), (-5, 0)):
        a.circle(100 + dx, 42 + dy, 2.1, C("3a3a40"))
    a.rect([38, 59.3, 82, 60.6], C("4a4a50"), 0.5)                     # bottom buttons
    a.rect([14, 22.5, 28, 24.5], C("1c1c1e"), 1)                       # shoulders
    a.rect([92, 22.5, 106, 24.5], C("1c1c1e"), 1)
    return a.done()


def ps1():
    a = Art()
    a.shadow([6, 58, 114, 77])
    top = a.rrect_mask([10, 18, 110, 58], 4)
    a.solid(top, C("c8c8cc"), 9, side_col=C("a9a9ae"))
    a.fill(a.ellipse_mask([17, 20.5, 69, 55.5]), C("b4b4b9"))       # lid recess
    lid = a.ellipse_mask([19, 22, 67, 54])
    a.gradient(lid, C("d6d6da"), C("b8b8bc"))
    a.edge_light(lid, 120)
    a.circle(43, 38, 3.2, C("a0a0a6"))
    for i, col in enumerate((C("9a9aa0"), C("9a9aa0"), C("9a9aa0"))):
        a.circle(83 + i * 9, 36, 3.2, col, ring=C("8a8a90"))
    a.rect([79, 46, 102, 47], C("9e9ea4"), 0.3)                        # vents
    a.rect([79, 49, 102, 50], C("9e9ea4"), 0.3)
    for x in (30, 76):                                                 # controller ports on the front
        a.rect([x - 9, 59.5, x + 9, 65], C("6a6a70"), 1.2)
        a.rect([x - 7, 60.8, x + 7, 63.8], C("3a3a3e"), 0.8)
    return a.done()


def nes():
    a = Art()
    a.shadow([6, 58, 114, 77])
    top = a.rrect_mask([10, 18, 110, 56], 1.5)
    a.solid(top, C("c9c6c0"), 12, side_col=C("4a4a4c"), side_dark=1)
    a.rect([10, 38, 110, 56], C("4b4b4d"), 1)                          # dark lower top half
    lid = a.rrect_mask([24, 21, 96, 36], 1)
    a.gradient(lid, C("5a5a5c"), C("3d3d3f"))
    a.ribs(26, 94, 23, 34, 14, C("2c2c2e"))
    a.rect([14, 42, 50, 44], C("c9c6c0"), 0.4)                         # stripe
    a.rect([14, 46, 50, 47], C("b02222"), 0.3)
    a.rect([86, 44, 104, 50], C("bcb8b2"), 0.8)                        # power / reset
    a.rect([86, 44, 93, 50], C("a8a39c"), 0.8)
    a.rect([97, 44, 104, 50], C("a8a39c"), 0.8)
    a.circle(82, 47, 0.9, C("ff3b30"))                                 # power light
    for x in (28, 44):                                                 # controller ports
        a.rect([x - 6, 59, x + 6, 66], C("cfcac2"), 0.8)
        a.rect([x - 4, 60.5, x + 4, 64.5], C("232325"), 0.6)
    return a.done()


def snes():
    a = Art()
    a.shadow([6, 58, 114, 77])
    top = a.poly_mask([(14, 22), (106, 22), (110, 30), (110, 56), (10, 56), (10, 30)])
    a.solid(top, C("c5c3cc"), 10, side_col=C("b0aeb8"))
    a.rect([10, 41, 110, 43], C("8d8a99"), 0.3)                        # body line
    slot = a.rrect_mask([34, 25, 86, 36], 2)
    a.gradient(slot, C("aaa8b2"), C("8f8d99"))
    a.rect([40, 29, 80, 31.4], C("2a2a30"), 0.8)
    a.rect([20, 45, 30, 52], C("7d67b4"), 1.2)                         # power (purple slider)
    a.rect([90, 45, 100, 52], C("7d67b4"), 1.2)                        # reset
    a.rect([54, 45, 66, 51], C("5c4b8e"), 2.5)                         # eject
    a.circle(44, 48, 0.9, C("ff3b30"))
    for x in (40, 58):
        a.rect([x - 6, 59.5, x + 6, 64.5], C("9a98a3"), 1)
        a.rect([x - 4, 60.6, x + 4, 63.4], C("2a2a30"), 0.6)
    return a.done()


def n64():
    a = Art()
    a.shadow([8, 58, 112, 77])
    top = a.poly_mask([(22, 20), (98, 20), (110, 34), (108, 56), (12, 56), (10, 34)])
    a.solid(top, C("3a3b40"), 9, side_col=C("2e2f33"))
    hump = a.ellipse_mask([26, 18, 94, 46])
    a.solid(hump, C("45464c"), 2)
    a.rect([38, 26, 82, 31], C("1c1c1f"), 1.5)                         # cartridge slot
    a.rect([22, 44, 34, 50], C("26272b"), 2)                           # power / reset
    a.rect([86, 44, 98, 50], C("26272b"), 2)
    a.circle(60, 51, 1.1, C("ff3b30"))
    for i in range(4):                                                 # four ports
        x = 30 + i * 20
        a.rect([x - 6, 59, x + 6, 63.5], C("2b2c30"), 1.5)
        a.rect([x - 4, 60, x + 4, 62.6], C("111113"), 0.8)
    return a.done()


def gb():
    a = Art()
    a.shadow([30, 66, 90, 78])
    # upright body with the one big rounded corner, bottom right
    cut = ImageChops.subtract(a.rrect_mask([68, 58, 83, 73], 0), a.ellipse_mask([52, 44, 82, 74]))
    body = ImageChops.subtract(a.rrect_mask([38, 4, 82, 72], 3), cut)
    a.solid(body, C("c8c7c0"), 3, side_col=C("a7a69e"))
    a.screen([41, 8, 79, 38], C("5d5f6e"), C("8c9a3a"), r=1.5, inner=3.5)
    a.circle(44, 20, 0.6, C("ff3b30"))
    a.dpad(47, 48, 8)
    a.circle(70, 47, 2.6, C("9e2a5e"))
    a.circle(64, 50, 2.6, C("9e2a5e"))
    for x in (54, 62):
        a.rect([x - 2.4, 58, x + 2.4, 59.3], C("7c7b76"), 0.6)
    for i in range(5):                                                 # speaker slots
        a.rect([67 + i * 2, 63 - i * 0.6, 67.8 + i * 2, 69 - i * 0.6], C("8f8e88"), 0.3)
    return a.done()


def gbc():
    a = Art()
    a.shadow([32, 66, 88, 78])
    body = a.mask(lambda d: (d.rounded_rectangle([40 * S, 6 * S, 80 * S, 50 * S], 4 * S, fill=255),
                             d.rounded_rectangle([40 * S, 30 * S, 80 * S, 72 * S], 11 * S, fill=255)))
    a.solid(body, C("6a4fa8", 255), 3, side_col=C("4c3784"))
    a.screen([43, 10, 77, 38], C("2c2c34"), C("2b3f7a"), r=2, inner=3.2)
    a.circle(46, 22, 0.6, C("ff3b30"))
    a.dpad(49, 49, 8)
    a.circle(70, 47, 2.6, C("2a2a30"))
    a.circle(64, 51, 2.6, C("2a2a30"))
    for x in (55, 63):
        a.rect([x - 2.2, 60, x + 2.2, 61.2], C("3a2a60"), 0.6)
    for i in range(6):
        a.circle(68 + (i % 3) * 2.2, 64 + (i // 3) * 2.2, 0.55, C("3a2a60"))
    return a.done()


def gba():
    a = Art()
    a.shadow([8, 60, 112, 77])
    body = a.mask(lambda d: (d.rounded_rectangle([18 * S, 20 * S, 102 * S, 58 * S], 6 * S, fill=255),
                             d.ellipse([6 * S, 18 * S, 38 * S, 62 * S], fill=255),
                             d.ellipse([82 * S, 18 * S, 114 * S, 62 * S], fill=255)))
    a.solid(body, C("4b3b8f"), 4, side_col=C("33276a"))
    a.rect([12, 17, 28, 21], C("3c2f74"), 2)                           # L / R
    a.rect([92, 17, 108, 21], C("3c2f74"), 2)
    a.screen([36, 22, 84, 55], C("232327"), C("2d3a6e"), r=2, inner=3)
    a.dpad(22, 36, 10, C("2a2440"))
    a.circle(101, 34, 3, C("2a2440"))
    a.circle(94, 39, 3, C("2a2440"))
    for y in (47, 51):
        a.circle(24, y, 0.9, C("2a2440"))
    for i in range(6):
        a.circle(96 + (i % 3) * 2.4, 47 + (i // 3) * 2.4, 0.55, C("2a2050"))
    return a.done()


def genesis():
    a = Art()
    a.shadow([6, 58, 114, 77])
    top = a.rrect_mask([8, 20, 112, 56], 5)
    a.solid(top, C("2c2c2e"), 9, side_col=C("1c1c1e"))
    ring = a.ellipse_mask([30, 19, 90, 51])
    a.solid(ring, C("3a3a3d"), 2)
    a.fill(a.ellipse_mask([36, 22, 84, 47]), C("1e1e20"))
    a.rect([46, 30, 74, 34], C("0b0b0c"), 1)                           # cartridge slot
    a.ribs(14, 28, 26, 50, 6, C("1a1a1c"), vertical=False)             # vents
    a.ribs(92, 106, 26, 50, 6, C("1a1a1c"), vertical=False)
    a.rect([94, 51, 104, 54], C("b02a2a"), 0.8)                        # reset
    a.rect([14, 51, 22, 54], C("4a4a4d"), 0.8)                         # volume
    for x in (32, 48):
        a.rect([x - 6, 59.5, x + 6, 64.5], C("3a3a3d"), 1)
        a.rect([x - 4, 60.6, x + 4, 63.4], C("0b0b0c"), 0.6)
    return a.done()


def sms():
    a = Art()
    a.shadow([6, 58, 114, 77])
    top = a.poly_mask([(10, 20), (110, 20), (110, 56), (10, 56)])
    a.solid(top, C("1f1f22"), 10, side_col=C("161618"))
    a.fill(a.poly_mask([(60, 20), (110, 20), (110, 26), (66, 26)]), C("c62828"))
    a.rect([22, 28, 62, 34], C("0c0c0d"), 1)                           # cartridge slot
    a.ribs(70, 104, 30, 52, 9, C("2e2e32"))
    a.rect([16, 44, 28, 50], C("c62828"), 1)                           # pause
    a.rect([34, 44, 46, 50], C("3a3a3e"), 1)
    for x in (82, 98):
        a.rect([x - 6, 59.5, x + 6, 64.5], C("2c2c30"), 1)
        a.rect([x - 4, 60.6, x + 4, 63.4], C("0b0b0c"), 0.6)
    return a.done()


def gamegear():
    a = Art()
    a.shadow([6, 60, 114, 77])
    body = a.mask(lambda d: (d.rounded_rectangle([20 * S, 16 * S, 100 * S, 62 * S], 8 * S, fill=255),
                             d.ellipse([4 * S, 14 * S, 40 * S, 64 * S], fill=255),
                             d.ellipse([80 * S, 14 * S, 116 * S, 64 * S], fill=255)))
    a.solid(body, C("2a2a2d"), 4, side_col=C("1a1a1c"))
    a.screen([36, 19, 84, 57], C("121214"), C("27355e"), r=2, inner=4)
    a.dpad(21, 40, 11, C("1a1a1c"))
    a.circle(98, 42, 3.6, C("2a5bc0"))
    a.circle(106, 37, 3.6, C("2a5bc0"))
    a.circle(103, 27, 1.6, C("2a5bc0"))                                # start
    for i in range(3):
        a.rect([12 + i * 3, 53, 13 + i * 3, 58], C("1a1a1c"), 0.3)
    return a.done()


def pce():
    a = Art()
    a.shadow([6, 58, 114, 77])
    top = a.rrect_mask([8, 22, 112, 56], 2)
    a.solid(top, C("2a2a2c"), 9, side_col=C("1a1a1c"))
    a.rect([8, 22, 30, 56], C("ff7a1a"), 1.5)                          # orange expansion end
    a.edge_light(a.rrect_mask([8, 22, 30, 56], 1.5), 80)
    a.rect([42, 26, 96, 36], C("161618"), 1)                           # card slot
    a.rect([46, 29.5, 92, 32.5], C("0a0a0b"), 0.6)
    a.ribs(42, 104, 41, 52, 12, C("1c1c1e"))
    a.rect([100, 58, 108, 63], C("1c1c1e"), 1)
    a.circle(36, 49, 1, C("ff3b30"))
    return a.done()


def ngp():
    a = Art()
    a.shadow([8, 60, 112, 77])
    body = a.mask(lambda d: (d.rounded_rectangle([16 * S, 18 * S, 104 * S, 60 * S], 14 * S, fill=255),))
    a.solid(body, C("d9dbe0"), 4, side_col=C("b3b6bd"))
    a.screen([38, 21, 82, 56], C("3a3d46"), C("2e3e6a"), r=3, inner=3.4)
    a.circle(26, 38, 6, C("b8bcc4"), ring=C("9a9ea8"))                 # clicky stick
    a.circle(26, 38, 3.4, C("4a4e58"))
    a.circle(92, 41, 3.2, C("3a7bd5"))
    a.circle(100, 35, 3.2, C("3a7bd5"))
    return a.done()


def wonderswan():
    a = Art()
    a.shadow([18, 62, 102, 78])
    body = a.rrect_mask([18, 18, 102, 62], 9)
    a.solid(body, C("f0b429"), 4, side_col=C("c48f17"))
    a.screen([38, 22, 90, 57], C("2a2a2e"), C("2f3e5a"), r=2, inner=3)
    for cx, cy in ((27, 30), (27, 48)):                                # X and Y button diamonds
        for dx, dy in ((0, -4), (4, 0), (0, 4), (-4, 0)):
            a.circle(cx + dx, cy + dy, 1.7, C("3a3a40"))
    a.circle(96, 48, 2.6, C("3a3a40"))
    a.circle(96, 40, 2.6, C("3a3a40"))
    return a.done()


def a2600():
    a = Art()
    a.shadow([6, 58, 114, 77])
    top = a.poly_mask([(18, 18), (102, 18), (110, 36), (110, 56), (10, 56), (10, 36)])
    a.solid(top, C("1e1e20"), 11, side_col=C("5a3a20"))
    a.ribs(22, 98, 20, 34, 18, C("111113"))                            # ribbed top
    a.rect([42, 22, 78, 30], C("0c0c0d"), 0.8)                          # cartridge slot
    wood = a.rrect_mask([10, 40, 110, 56], 0.5)                        # woodgrain front panel
    a.gradient(wood, C("8a5a32"), C("5c3a1e"))
    for i in range(6):
        a.rect([12, 42 + i * 2.4, 108, 42.5 + i * 2.4], C("6b4424", 160), 0)
    for i, x in enumerate((20, 34, 86, 100)):                          # four switches
        a.rect([x - 3, 43, x + 3, 53], C("c0c0c4"), 1)
        a.rect([x - 1.6, 44 + (i % 2) * 4, x + 1.6, 48 + (i % 2) * 4], C("2a2a2c"), 0.6)
    return a.done()


def a7800():
    a = Art()
    a.shadow([6, 58, 114, 77])
    top = a.poly_mask([(16, 20), (104, 20), (110, 40), (110, 56), (10, 56), (10, 40)])
    a.solid(top, C("202022"), 10, side_col=C("141416"))
    a.rect([10, 40, 110, 42], C("c8c8cc"), 0)                          # silver band
    for i, col in enumerate((C("d33a2c"), C("e6762a"), C("d33a2c"))):  # stripes
        a.rect([10, 44 + i * 2.6, 110, 45.4 + i * 2.6], col, 0)
    a.rect([40, 24, 80, 32], C("0c0c0d"), 1)
    a.rect([20, 25, 32, 31], C("3a3a3e"), 1)
    a.rect([88, 25, 100, 31], C("3a3a3e"), 1)
    return a.done()


def lynx():
    a = Art()
    a.shadow([4, 60, 116, 77])
    body = a.mask(lambda d: (d.rounded_rectangle([4 * S, 20 * S, 116 * S, 60 * S], 10 * S, fill=255),))
    a.solid(body, C("2b2b2e"), 4, side_col=C("1a1a1c"))
    a.screen([36, 23, 84, 57], C("121214"), C("2b3b66"), r=2, inner=3.5)
    a.circle(20, 40, 8, C("232326"), ring=C("161618"))
    a.dpad(20, 40, 11, C("3a3a3e"))
    a.circle(100, 36, 3.3, C("3a3a3e"))
    a.circle(100, 46, 3.3, C("3a3a3e"))
    for i in range(4):
        a.rect([88 + i * 2.2, 28, 88.8 + i * 2.2, 33], C("1a1a1c"), 0.3)
    return a.done()


def arcade():
    a = Art()
    a.shadow([30, 66, 90, 78])
    side = a.poly_mask([(40, 4), (80, 4), (82, 30), (92, 44), (90, 74), (30, 74), (28, 44), (38, 30)])
    a.solid(side, C("27234a"), 0)
    a.fill(a.poly_mask([(80, 4), (84, 6), (86, 30), (96, 44), (94, 74), (90, 74), (92, 44), (82, 30)]), C("191630"))
    a.fill(a.rrect_mask([42, 6, 78, 14], 1), C("f5c242"))              # marquee
    a.fill(a.rrect_mask([44, 7.5, 76, 12.5], 0.5), C("ffe08a"))
    a.screen([41, 16, 79, 36], C("0e0e10"), C("23306a"), r=1, inner=2)
    panel = a.poly_mask([(36, 38), (84, 38), (90, 48), (30, 48)])
    a.gradient(panel, C("3a3570"), C("2a2655"))
    a.rect([44.6, 40.5, 45.8, 45], C("1c1c1e"), 0.3)                    # joystick
    a.circle(45.2, 40.5, 1.8, C("e53935"))
    for i, col in enumerate((C("e53935"), C("fdd835"), C("1e88e5"), C("43a047"))):
        a.circle(58 + i * 6, 43, 1.8, col)
    a.fill(a.rrect_mask([52, 56, 68, 62], 0.5), C("1a1830"))            # coin door
    a.rect([58.5, 57.5, 61.5, 60.5], C("e53935"), 0.4)
    return a.done()


def emus():
    a = Art()                                                          # a generic pad
    a.shadow([16, 60, 104, 77])
    body = a.mask(lambda d: (d.rounded_rectangle([26 * S, 26 * S, 94 * S, 50 * S], 10 * S, fill=255),
                             d.ellipse([12 * S, 24 * S, 46 * S, 64 * S], fill=255),
                             d.ellipse([74 * S, 24 * S, 108 * S, 64 * S], fill=255)))
    a.solid(body, C("e4e4e8"), 4, side_col=C("babac2"))
    a.dpad(29, 40, 12, C("3a3a40"))
    for dx, dy, col in ((0, -5, C("43a047")), (5, 0, C("e53935")), (0, 5, C("1e88e5")), (-5, 0, C("fdd835"))):
        a.circle(91 + dx, 40 + dy, 2.5, col)
    a.rect([52, 39, 58, 41], C("8a8a92"), 1)
    a.rect([62, 39, 68, 41], C("8a8a92"), 1)
    return a.done()


def apps():
    a = Art()
    a.shadow([28, 62, 92, 77])
    for i in range(9):
        x, y = 38 + (i % 3) * 15, 14 + (i // 3) * 15
        cols = (C("ff375f"), C("0a84ff"), C("30d158"), C("ff9f0a"), C("bf5af2"), C("64d2ff"), C("ffd60a"), C("ff453a"), C("8e8e93"))
        m = a.rrect_mask([x, y, x + 12, y + 12], 3)
        a.solid(m, cols[i], 2)
    return a.done()


CONSOLES = [  # order matches the Console enum in library.h
    ("PSP", psp), ("PS1", ps1), ("NES", nes), ("SNES", snes), ("N64", n64), ("GB", gb), ("GBC", gbc), ("GBA", gba),
    ("MD", genesis), ("SMS", sms), ("GG", gamegear), ("PCE", pce), ("NGP", ngp), ("WS", wonderswan),
    ("A2600", a2600), ("A7800", a7800), ("LYNX", lynx), ("ARCADE", arcade), ("EMUS", emus), ("APPS", apps),
]


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--c":
        out = ["/* Generated by tools/make_console_art.py. Do not edit. */",
               "#include \"console_art.h\"", ""]
        table = []
        for name, fn in CONSOLES:
            b = io.BytesIO()
            fn().save(b, "PNG", optimize=True)
            data = b.getvalue()
            out.append(f"static const unsigned char art_{name}[{len(data)}] = {{")
            for i in range(0, len(data), 20):
                out.append("    " + ", ".join(str(v) for v in data[i:i + 20]) + ",")
            out.append("};")
            table.append(f"    {{ art_{name}, {len(data)} }},")
        out.append("")
        out.append("const ConsoleArt CONSOLE_ART[CONSOLE_ART_COUNT] = {")
        out.extend(table)
        out.append("};")
        open(sys.argv[2], "w").write("\n".join(out) + "\n")
        return
    d = sys.argv[1] if len(sys.argv) > 1 else "."
    sheet = Image.new("RGBA", (W * 5 * 2, H * 4 * 2), (20, 24, 40, 255))
    for i, (name, fn) in enumerate(CONSOLES):
        im = fn()
        im.save(f"{d}/{name}.png")
        big = im.resize((W * 2, H * 2), Image.LANCZOS)
        sheet.alpha_composite(big, ((i % 5) * W * 2, (i // 5) * H * 2))
    sheet.save(f"{d}/_sheet.png")


if __name__ == "__main__":
    main()
