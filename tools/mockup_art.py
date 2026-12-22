"""Drawing functions from the approved mockup (mockups/src/mockup_q2_v7.py)."""
import math, random
from PIL import Image, ImageDraw, ImageFont, ImageFilter, ImageChops

W, H, S = 375, 320, 3
random.seed(7)
img = Image.new("RGB", (W, H), (14, 16, 44))
px = img.load()
import os
FONT = os.path.join(os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else "tools", "fonts") + "/"
pix8 = ImageFont.truetype(FONT + "PressStart2P-Regular.ttf", 16)
pix_s = ImageFont.truetype(FONT + "PressStart2P-Regular.ttf", 8)

def clamp(v): return max(0, min(255, int(v)))
def mix(a, b, t): return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))
def hsh(x, y, s=0):
    n = (x * 374761393 + y * 668265263 + s * 2147483647) & 0xffffffff
    n = (n ^ (n >> 13)) * 1274126177 & 0xffffffff
    return (n & 0xffff) / 65535.0

# ---------------- background ----------------
for y in range(H):
    for x in range(W):
        t = y / H
        c = mix((22, 14, 58), (10, 30, 70), t)
        if ((x + y) // 6) % 2 == 0: c = mix(c, (30, 30, 90), 0.25)
        px[x, y] = tuple(clamp(v) for v in c)
for i in range(90):
    x, y = random.randrange(W), random.randrange(H)
    px[x, y] = random.choice([(255, 255, 255), (120, 200, 255), (255, 200, 90), (230, 120, 255)])
d = ImageDraw.Draw(img)

# ---------------- marble tiers ----------------
RAD = [8, 11, 14, 18, 21, 24, 29, 34, 38, 45, 51]
NAMES = ["Jellyfish", "Lemon", "Fire Fighter", "Blue Tang", "Troll", "Koi",
         "Mermaid", "Neptune", "Earth", "Galaxy", "Sunset"]

def swirl(nx, ny, a, b, c, k):
    return math.sin(a * nx + b * ny + c * math.sin(k * ny + 1.3 * nx))

def pattern(t, nx, ny, ix, iy):
    if t == 0:   # jellyfish: pale pink w/ white wisps
        s = swirl(nx, ny, 5, 3, 2.0, 3)
        return (255, 255, 255) if s > 0.75 else (250, 160, 190)
    if t == 1:   # lemon solid
        return (224, 236, 40)
    if t == 2:   # fire fighter: deep red w/ white swirl
        s = swirl(nx, ny, 3, 4, 2.4, 2.5)
        return (250, 240, 235) if abs(s) < 0.4 else (196, 18, 30)
    if t == 3:   # blue tang: yellow w/ thick blue swirl
        s = swirl(nx, ny, 2.5, -3, 2.0, 3)
        return (30, 50, 200) if s > 0.35 else (250, 220, 40)
    if t == 4:   # troll: mint green w/ dark brown stripes
        s = swirl(nx, ny, 6, 2, 2.5, 3)
        return (60, 25, 20) if abs(s) < 0.18 else (150, 235, 120)
    if t == 5:   # koi: orange-red w/ white blotches
        s = swirl(nx, ny, 2, 2.5, 2.8, 2)
        return (255, 245, 235) if s > 0.55 else (240, 70, 30)
    if t == 6:   # mermaid: aqua w/ brown + green stripes
        s = swirl(nx, ny, 5, 2, 2.0, 2.5)
        if abs(s) < 0.16: return (120, 70, 30)
        if abs(s - 0.6) < 0.14: return (90, 200, 60)
        return (70, 180, 230)
    if t == 7:   # neptune: deep blue w/ white curls
        s = swirl(nx, ny, 4, -3, 3.0, 3)
        return (235, 240, 255) if abs(s) < 0.15 else (20, 40, 170)
    if t == 8:   # earth: blue w/ green speckle
        n = hsh(ix // 2, iy // 2, 8) * 0.6 + hsh(ix, iy, 9) * 0.4
        return (40, 150, 60) if n > 0.62 else (30, 60, 200)
    if t == 9:   # galaxy: black w/ blue + white sparkles
        n = hsh(ix, iy, 10)
        if n > 0.93: return (240, 240, 255)
        if n > 0.78: return (50, 80, 230)
        return (16, 16, 40)
    if t == 10:  # sunset: clear-ish w/ orange / red / blue bands
        s = swirl(nx, ny, 3, 3, 1.5, 2)
        if s > 0.6: return (255, 140, 30)
        if s > 0.25: return (230, 40, 60)
        if s < -0.55: return (30, 70, 220)
        return (200, 215, 235)
    return (255, 0, 255)

LIGHT = (-0.45, -0.6, 0.66)
def marble(cx, cy, t, r=None, target=None):
    target = target or img
    p0 = target.load()
    rgba = target.mode == 'RGBA'
    class P:
        def __setitem__(self, k, v): p0[k] = tuple(v) + ((255,) if rgba else ())
    p = P()
    r = r or RAD[t]
    for iy in range(-r, r + 1):
        for ix in range(-r, r + 1):
            dd = math.hypot(ix + 0.5, iy + 0.5) - 0.0
            x, y = int(cx + ix), int(cy + iy)
            if not (0 <= x < target.width and 0 <= y < target.height): continue
            if dd > r: continue
            if dd > r - 1:
                p[x, y] = (12, 10, 34); continue
            nx, ny = (ix + 0.5) / r, (iy + 0.5) / r
            z = math.sqrt(max(0.0, 1 - nx * nx - ny * ny))
            # bend pattern coords a bit for roundness
            base = pattern(t, nx * (1.2 - 0.2 * z), ny * (1.2 - 0.2 * z), ix, iy)
            l = nx * LIGHT[0] + ny * LIGHT[1] + z * LIGHT[2]
            b = 0.35 + 0.8 * max(0, l)
            b = round(b * 4) / 4
            c = tuple(clamp(v * b) for v in base)
            # rim reflection bottom-right
            if dd > r - 2.2 and nx + ny > 0.6:
                c = mix(c, (255, 255, 255), 0.25)
            p[x, y] = tuple(clamp(v) for v in c)
    # specular
    hx, hy = cx - r * 0.42, cy - r * 0.45
    hr = max(1, r // 7)
    for iy in range(-hr, hr + 1):
        for ix in range(-hr, hr + 1):
            if ix * ix + iy * iy <= hr * hr:
                p[int(hx + ix), int(hy + iy)] = (255, 255, 255)
    if r >= 10:
        p[int(cx + r * 0.1), int(cy - r * 0.62)] = (255, 255, 255)

# ---------------- title (logo) ----------------
def title(x0, y0):
    size = 32
    f = ImageFont.truetype(FONT + "Bungee-Regular.ttf", size)
    lines = [("MARBLE", [("w", (40, 110, 255)), ("s", (255, 170, 20)), ("w2", (30, 130, 255)), ("w", (220, 170, 60)), ("s", (90, 210, 30)), ("s", (180, 60, 230))]),
             ("MAYHEM", [("s", (230, 30, 40)), ("w", (40, 180, 60)), ("s", (255, 170, 20)), ("s", (20, 140, 245)), ("w", (170, 60, 230)), ("s", (90, 210, 30))])]
    LW, LH = 160, 78
    layer = Image.new("RGBA", (LW, LH), (0, 0, 0, 0))
    allmask = Image.new("L", (LW, LH), 0)
    letters = []
    for li, (word, styles) in enumerate(lines):
        adv = 24
        ox = 3 if li == 0 else 8
        for i, ch in enumerate(word):
            m = Image.new("L", (LW, LH), 0)
            ImageDraw.Draw(m).text((ox + i * adv, -4 + li * 35), ch, font=f, fill=255)
            m = m.point(lambda v: 255 if v > 110 else 0)
            letters.append((m, styles[i]))
            allmask = ImageChops.lighter(allmask, m)
    # extrusion (3D depth) + outline
    ext = Image.new("L", (LW, LH), 0)
    for k in range(1, 3):
        ext = ImageChops.lighter(ext, ImageChops.offset(allmask, k, k))
    body = ImageChops.lighter(allmask, ext)
    outline = body.filter(ImageFilter.MaxFilter(3))
    glow = outline.filter(ImageFilter.MaxFilter(3))
    # stroke layer around the letters only (not the streaks or flanking marbles)
    _sc, _sw = "ffd23c", 1  # thin gold
    stroke = outline
    for _ in range(_sw): stroke = stroke.filter(ImageFilter.MaxFilter(3))
    stroke_col = tuple(int(_sc[i:i + 2], 16) for i in (0, 2, 4)) + (255,)
    sm = stroke.load()
    lp = layer.load()
    om, em, gm, am = outline.load(), ext.load(), glow.load(), allmask.load()
    for y in range(LH):
        for x in range(LW):
            if gm[x, y] and not om[x, y]:
                lp[x, y] = (50, 90, 240, 110)
            if _sw and sm[x, y] and not om[x, y]:
                lp[x, y] = stroke_col
            if om[x, y]: lp[x, y] = (12, 18, 70, 255)
            if em[x, y] and not am[x, y]:
                lp[x, y] = (30, 60, 190, 255)
    for idx, (m, (st, col)) in enumerate(letters):
        mm = m.load()
        bbox = m.getbbox()
        vein = Image.new("L", (LW, LH), 0)
        vd = ImageDraw.Draw(vein)
        rnd = random.Random(idx * 31 + 5)
        for k in range(2):
            pts = []
            y0v = bbox[1] + (k + 0.5) * (bbox[3] - bbox[1]) / 2
            ph = rnd.uniform(0, 6)
            sl = rnd.uniform(-0.4, 0.6)
            for xi in range(bbox[0] - 2, bbox[2] + 3):
                pts.append((xi, y0v + 2.5 * math.sin(xi * 0.5 + ph) + (xi - bbox[0]) * sl))
            vd.line(pts, fill=255, width=1)
        vm = vein.load()
        for y in range(bbox[1], bbox[3]):
            for x in range(bbox[0], bbox[2]):
                if not mm[x, y]: continue
                ty = (y - bbox[1]) / max(1, bbox[3] - bbox[1])
                edge_top = not mm[x, y - 1] or not mm[x - 1, y]
                edge_bot = not mm[x, y + 1] or not mm[x + 1, y]
                if st == "s":
                    c = mix(mix(col, (255, 255, 255), 0.35), mix(col, (0, 0, 0), 0.25), ty)
                    c = tuple(round(v / 24) * 24 for v in c)
                elif st == "w2":  # blue liquid marble
                    c = (150, 220, 255) if vm[x, y] else (col if (x // 3 + y // 4) % 3 else (20, 90, 230))
                else:  # white marble with coloured veins
                    c = col if vm[x, y] else mix((246, 246, 250), (196, 200, 214), ty)
                if edge_top: c = mix(c, (255, 255, 255), 0.55)
                elif edge_bot: c = mix(c, (0, 0, 40), 0.35)
                lp[x, y] = tuple(clamp(v) for v in c) + (255,)
    PAD = 8
    tl = Image.new("RGBA", (LW + PAD * 2, LH + PAD * 2), (0, 0, 0, 0))
    sd = ImageDraw.Draw(tl)
    for i, (cc, yy) in enumerate([((255, 80, 200), 11), ((255, 170, 30), 21), ((90, 220, 255), 45), ((180, 80, 255), 57)]):
        sd.line([(PAD - 8, PAD + yy), (PAD + LW + 6, PAD + yy)], fill=cc + (255,), width=1)
    tl.alpha_composite(layer, (PAD, PAD))
    marble(PAD + 0, PAD + 8, 7, r=4, target=tl); marble(PAD + 1, PAD + 48, 4, r=4, target=tl)
    marble(PAD + LW - 2, PAD + 10, 9, r=4, target=tl); marble(PAD + LW - 1, PAD + 54, 2, r=4, target=tl)
    global TITLE
    TITLE = tl

# ---------------- UI helpers ----------------
def panel(x0, y0, x1, y1, fill=(28, 24, 80)):
    d.rectangle([x0, y0, x1, y1], fill=(8, 8, 30))
    d.rectangle([x0 + 1, y0 + 1, x1 - 1, y1 - 1], fill=(90, 120, 255))
    d.rectangle([x0 + 2, y0 + 2, x1 - 1, y1 - 1], fill=(30, 40, 140))
    d.rectangle([x0 + 2, y0 + 2, x1 - 2, y1 - 2], fill=fill)

def text(x, y, s, col=(255, 255, 255), shadow=(10, 10, 30)):
    d.text((x + 1, y + 1), s, font=pix8, fill=shadow)
    d.text((x, y), s, font=pix8, fill=col)

