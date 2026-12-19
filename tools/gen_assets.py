#!/usr/bin/env python3
"""Bakes Marble Mayhem's art into build/assets.bin + build/assets.h.

The art comes from the approved mockup script (tools/mockup_art.py, the drawing
functions of mockups/src/mockup_q2_v7.py), so the game looks like the mockup.
Every sprite is stored as w*h little-endian uint32 0xAARRGGBB (A 0 = clear).
"""
import os, struct, sys, math
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "build")
os.makedirs(OUT, exist_ok=True)

ns = {"__file__": os.path.join(HERE, "mockup_art.py"), "__name__": "mockup_art"}
exec(open(os.path.join(HERE, "mockup_art.py")).read(), ns)
Image_ = ns["Image"]
W, H = ns["W"], ns["H"]
img, d, marble, panel, text = ns["img"], ns["d"], ns["marble"], ns["panel"], ns["text"]
RAD, clamp, px = ns["RAD"], ns["clamp"], ns["px"]
FONT = ns["FONT"]

# ---- layout (must match src/layout.h) ----
CX0, CX1, CY0, CY1 = 124, 302, 46, 313
DL = 74

sprites = []  # (name, PIL RGBA image)

def add(name, im):
    sprites.append((name, im.convert("RGBA")))

# ---- static background: everything that never moves ----
def label_panel(y, label, lc, fill=(28, 24, 80)):
    panel(8, y, 116, y + 42, fill)
    text(14, y + 5, label, lc)

label_panel(84, "SCORE", (255, 200, 60))
label_panel(130, "BEST", (120, 220, 255))
label_panel(176, "CHAIN", (255, 120, 220), fill=(70, 20, 80))
panel(12, 222, 116, 294)
text(14, 227, "SHAKE", (140, 255, 140))

# the jar's glass: the background seen through it, dimmed
for y in range(CY0, CY1):
    for x in range(CX0, CX1):
        c = px[x, y]
        px[x, y] = tuple(clamp(v * 0.55 + 10) for v in c)
for x in range(CX0, CX1, 6):
    d.line([(x, DL), (x + 3, DL)], fill=(255, 50, 70))
# frame
d.rectangle([CX0 - 4, CY0, CX0 - 1, CY1 + 3], fill=(90, 120, 255))
d.rectangle([CX1, CY0, CX1 + 3, CY1 + 3], fill=(90, 120, 255))
d.rectangle([CX0 - 4, CY1, CX1 + 3, CY1 + 3], fill=(90, 120, 255))
d.line([(CX0 - 4, CY0), (CX0 - 4, CY1 + 3)], fill=(190, 210, 255))
d.line([(CX1 + 3, CY0), (CX1 + 3, CY1 + 3)], fill=(30, 40, 140))
d.line([(CX0 - 4, CY1 + 3), (CX1 + 3, CY1 + 3)], fill=(30, 40, 140))
d.rectangle([CX0 - 6, CY0 - 3, CX0 - 1, CY0], fill=(255, 200, 60))
d.rectangle([CX1, CY0 - 3, CX1 + 5, CY0], fill=(255, 200, 60))
d.line([(CX0 + 3, CY0 + 10), (CX0 + 3, CY0 + 40)], fill=(150, 170, 255))
# right column: NEXT and the marble ladder
text(309, 49, "NEXT", (255, 200, 60))
panel(310, 96, 362, 296)
y = 100
for t in range(11):
    r = 3 + int(t * 0.75)
    y += r
    marble(336, y, t, r=r)
    y += r
    if t < 10:
        d.polygon([(333, y + 1), (339, y + 1), (336, y + 4)], fill=(140, 150, 255))
        y += 5
add("bg", img)

# ---- the title: built by the mockup's title(), sheared and tilted as approved ----
ns["title"](0, 0)
tl = ns["TITLE"]
tl = tl.resize((tl.width * 4, tl.height * 4), Image_.NEAREST)
k = 0.14
tw, th = tl.size
tl2 = Image_.new("RGBA", (tw + int(k * th) + 2, th), (0, 0, 0, 0))
tl2.paste(tl, (0, 0))
tl2 = tl2.transform(tl2.size, Image_.AFFINE, (1, k, -k * th, 0, 1, 0), resample=Image_.NEAREST)
tl2 = tl2.rotate(4, resample=Image_.NEAREST, expand=True)
tl2 = tl2.transform((tl2.width // 4, tl2.height // 4), Image_.AFFINE, (4, 0, 2, 0, 4, 2), resample=Image_.NEAREST)
tl2.putalpha(tl2.getchannel("A").point(lambda v: 255 if v > 100 else 0))
tl2 = tl2.crop(tl2.getbbox())
add("title", tl2)

# ---- the title screen: the reference's starburst, with the logo and marbles ----
import random as _r
src = open(os.path.join(HERE, "mockup_art.py")).read()
src = src[src.index("def title(x0, y0):"):src.index("# ---------------- UI helpers")]
for a, b in [("def title(", "def title_big("), ("size = 32", "size = 46"), ("LW, LH = 160, 78", "LW, LH = 232, 112"),
             ("adv = 24", "adv = 35"), ("ox = 3 if li == 0 else 8", "ox = 4 if li == 0 else 11"),
             ("-4 + li * 35", "-6 + li * 50"), ("range(1, 3)", "range(1, 4)"), ("PAD = 8", "PAD = 12"),
             ("2.5 * math.sin(xi * 0.5 + ph)", "3.5 * math.sin(xi * 0.35 + ph)"),
             ("TITLE = tl", "TITLE_BIG = tl"), ("global TITLE", "global TITLE_BIG")]:
    assert a in src, a
    src = src.replace(a, b)
src = src.replace("[((255, 80, 200), 11), ((255, 170, 30), 21), ((90, 220, 255), 45), ((180, 80, 255), 57)]", "[]")
import re as _re
src = _re.sub(r"\n    marble\(PAD.*", "", src)
exec(src, ns)
ns["title_big"](0, 0)
big = ns["TITLE_BIG"]
big = big.resize((big.width * 4, big.height * 4), Image_.NEAREST)
tw, th = big.size
b2 = Image_.new("RGBA", (tw + int(k * th) + 2, th), (0, 0, 0, 0))
b2.paste(big, (0, 0))
b2 = b2.transform(b2.size, Image_.AFFINE, (1, k, -k * th, 0, 1, 0), resample=Image_.NEAREST)
b2 = b2.rotate(4, resample=Image_.NEAREST, expand=True)
b2 = b2.transform((b2.width // 4, b2.height // 4), Image_.AFFINE, (4, 0, 2, 0, 4, 2), resample=Image_.NEAREST)
b2.putalpha(b2.getchannel("A").point(lambda v: 255 if v > 100 else 0))
big = b2.crop(b2.getbbox())

ts = Image_.new("RGB", (W, H))
tp = ts.load()
for y in range(H):  # black sky into deep purple, with scanlines
    t = max(0, (y - 90) / (H - 90))
    c = (int(8 + 40 * t), int(4 + 10 * t), int(16 + 110 * t))
    if y > 150 and y % 18 == 0: c = (60, 40, 170)
    for x in range(W): tp[x, y] = c
td = ImageDraw.Draw(ts)
cx, cy = W // 2, 132
rnd = _r.Random(5)
cols = [(255, 60, 140), (60, 220, 255), (255, 220, 40), (255, 90, 60), (120, 160, 255), (255, 140, 220), (255, 255, 255)]
for i in range(150):  # streaks flying out of the middle
    a = rnd.uniform(0, 2 * math.pi)
    r0 = rnd.uniform(40, 120); r1 = r0 + rnd.uniform(6, 26)
    w = rnd.choice([1, 2, 2, 3])
    x0, y0 = cx + math.cos(a) * r0 * 1.35, cy + math.sin(a) * r0
    x1, y1 = cx + math.cos(a) * r1 * 1.35, cy + math.sin(a) * r1
    td.line([(round(x0), round(y0)), (round(x1), round(y1))], fill=rnd.choice(cols), width=w)
for i in range(70):  # pixel confetti
    a = rnd.uniform(0, 2 * math.pi); r = rnd.uniform(50, 150)
    x, y = cx + math.cos(a) * r * 1.3, cy + math.sin(a) * r
    s = rnd.choice([1, 2, 2, 3])
    td.rectangle([x, y, x + s, y + s], fill=rnd.choice(cols))
pts = []  # the yellow starburst
for i in range(32):
    a = i * math.pi / 16
    r = (84 if i % 2 == 0 else 46) * (0.85 + 0.3 * rnd.random())
    pts.append((cx + math.cos(a) * r * 1.5, cy + math.sin(a) * r))
td.polygon(pts, fill=(255, 150, 20))
td.polygon([(cx + (x - cx) * 0.78, cy + (y - cy) * 0.78) for x, y in pts], fill=(255, 220, 40))
td.polygon([(cx + (x - cx) * 0.45, cy + (y - cy) * 0.45) for x, y in pts], fill=(255, 250, 150))
tsa = ts.convert("RGBA")
tsa.alpha_composite(big, (cx - big.width // 2, cy - big.height // 2 - 4))
ts = tsa.convert("RGB")
ns_img, ns_px = ns["img"], ns["px"]
for t, (mx, my) in [(0, (66, 58)), (1, (312, 62)), (2, (92, 214)), (3, (286, 214)), (5, (40, 136)),
                    (4, (338, 138)), (7, (44, 196)), (6, (332, 194)), (9, (62, 264)), (8, (316, 266)), (10, (188, 36))]:
    m = Image_.new("RGBA", (80, 80), (0, 0, 0, 0))
    marble(40, 40, t, target=m)
    ts.paste(m, (mx - 40, my - 40), m)
add("title_screen", ts)

# ---- marbles, one per tier ----
for t in range(11):
    r = RAD[t]
    s = 2 * r + 2
    m = Image_.new("RGBA", (s, s), (0, 0, 0, 0))
    marble(r + 1, r + 1, t, target=m)
    add(f"m{t}", m)

# ---- Shake bolts, lit and spent ----
for name, col in (("bolt_on", (255, 220, 60)), ("bolt_off", (70, 70, 130))):
    b = Image_.new("RGBA", (20, 40), (0, 0, 0, 0))
    bd = ImageDraw.Draw(b)
    cx = 8
    bolt = [(cx + 4, 1), (cx - 8, 21), (cx, 21), (cx - 4, 39), (cx + 10, 15), (cx + 2, 15), (cx + 6, 1)]
    bd.polygon(bolt, fill=col + (255,), outline=(20, 10, 40, 255))
    add(name, b)

# ---- font: Press Start 2P at 16 px, ASCII 32..95, white with alpha ----
f16 = ImageFont.truetype(FONT + "PressStart2P-Regular.ttf", 16)
for c in range(32, 96):
    g = Image_.new("RGBA", (16, 16), (0, 0, 0, 0))
    ImageDraw.Draw(g).text((0, 0), chr(c), font=f16, fill=(255, 255, 255, 255))
    g.putalpha(g.getchannel("A").point(lambda v: 255 if v > 127 else 0))
    add(f"g{c}", g)

# ---- write ----
blob = bytearray()
hdr = ["/* generated by tools/gen_assets.py: do not edit */", "#pragma once"]
names = []
for name, im in sprites:
    off = len(blob) // 4
    for (r, g, b, a) in im.getdata():
        blob += struct.pack("<I", (a << 24) | (r << 16) | (g << 8) | b if a else 0)
    names.append((name, off, im.width, im.height))
hdr.append("enum {")
for i, (name, *_ ) in enumerate(names):
    hdr.append(f"    SPR_{name.upper()} = {i},")
hdr.append(f"    SPR_COUNT = {len(names)}")
hdr.append("};")
hdr.append("static const struct { unsigned off; unsigned short w, h; } spr_info[SPR_COUNT] = {")
for name, off, w, h in names:
    hdr.append(f"    {{ {off}u, {w}, {h} }}, /* {name} */")
hdr.append("};")
open(os.path.join(OUT, "assets.bin"), "wb").write(blob)
open(os.path.join(OUT, "assets.h"), "w").write("\n".join(hdr) + "\n")
print(f"{len(names)} sprites, {len(blob)} bytes")
