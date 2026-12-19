import sys, math
from PIL import Image, ImageDraw, ImageFilter, ImageFont
OUT = sys.argv[1]
H = 1086
SHAPES = {"square": 1086, "standard": 1448, "wide": 1931}
FR = [0.1464, 0.2970, 0.4447, 0.6490, 0.8540]   # button centres, fraction of width
SS = 2

def lerp(a, b, t): return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))
def vgrad(w, h, top, bot):
    im = Image.new("RGBA", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        d.line([(0, y), (w, y)], fill=lerp(top, bot, y / max(1, h - 1)))
    return im

def background(w, bar_y=None, pairs=((2, 3), (3, 4))):
    im = vgrad(w, H, (108, 115, 146, 255), (66, 71, 96, 255))
    glow = Image.new("RGBA", (w, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(glow)
    d.ellipse([-w * 0.2, -H * 0.25, w * 0.55, H * 0.45], fill=(150, 158, 196, 150))
    d.ellipse([w * 0.55, H * 0.35, w * 1.2, H * 1.0], fill=(40, 44, 66, 120))
    glow = glow.filter(ImageFilter.GaussianBlur(120))
    im = Image.alpha_composite(im, glow)
    if bar_y is not None:
        im = add_bar(im, w, bar_y, pairs)
    return im

def add_bar(im, w, y, pairs=((2, 3), (3, 4))):
    bh = 152
    big = Image.new("RGBA", (w * SS, bh * SS), (0, 0, 0, 0))
    m = Image.new("L", (w * SS, bh * SS), 0)
    ImageDraw.Draw(m).rounded_rectangle([-120 * SS, 0, (w + 120) * SS, bh * SS + 200 * SS], radius=78 * SS, fill=255)
    body = vgrad(w * SS, bh * SS, (206, 212, 230, 255), (124, 132, 160, 255))
    # soft highlight band near the top
    hl = Image.new("RGBA", body.size, (0, 0, 0, 0))
    ImageDraw.Draw(hl).rounded_rectangle([-120 * SS, 4 * SS, (w + 120) * SS, 60 * SS], radius=60 * SS, fill=(255, 255, 255, 60))
    body = Image.alpha_composite(body, hl)
    big.paste(body, (0, 0), m)
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([-120 * SS, 0, (w + 120) * SS, bh * SS + 200 * SS], radius=78 * SS, outline=(238, 242, 252, 255), width=3 * SS)
    for a, b in pairs:
        x = int((FR[a] + FR[b]) / 2 * w) * SS
        d.line([(x, 34 * SS), (x, (bh - 30) * SS)], fill=(88, 96, 128, 200), width=2 * SS)
    small = big.resize((w, bh), Image.LANCZOS)
    sh = Image.new("RGBA", (w, bh + 40), (0, 0, 0, 0))
    im.alpha_composite(small, (0, y))
    return im

def save(im, name): im.save(f"{OUT}/{name}", optimize=True)

for shape, w in SHAPES.items():
    save(background(w), f"bg-{shape}.png")
    save(background(w, 828), f"bg-np-{shape}.png")
    save(background(w, 922), f"bg-np-nohelp-{shape}.png")
    # Playlist and Equalizer: four buttons (no Folders), one divider before the last
    save(background(w, 828, ((2, 4),)), f"bg-np4-{shape}.png")
    save(background(w, 922, ((2, 4),)), f"bg-np4-nohelp-{shape}.png")

# header: light brushed strip
hw = 1448
hd = vgrad(hw, 88, (226, 230, 242, 255), (176, 184, 208, 255))
ImageDraw.Draw(hd).line([(0, 86), (hw, 86)], fill=(120, 128, 156, 255), width=3)
ImageDraw.Draw(hd).line([(0, 0), (hw, 0)], fill=(246, 248, 255, 255), width=2)
save(hd, "header.png")
ft = vgrad(hw, 100, (190, 197, 220, 255), (162, 170, 198, 255))
ImageDraw.Draw(ft).line([(0, 1), (hw, 1)], fill=(236, 240, 252, 255), width=3)
save(ft, "footer.png")

# panel (9-slice, slice 44)
S = 4; pw = 160
big = Image.new("RGBA", (pw * S, pw * S), (0, 0, 0, 0))
d = ImageDraw.Draw(big)
d.rounded_rectangle([0, 0, pw * S - 1, pw * S - 1], radius=28 * S, fill=(120, 128, 156, 255))
d.rounded_rectangle([2 * S, 2 * S, pw * S - 1 - 2 * S, pw * S - 1 - 2 * S], radius=26 * S, fill=(58, 63, 82, 255))
save(big.resize((pw, pw), Image.LANCZOS), "panel.png")

# buttons: circle 208 px inside a 256 px image (room for the glow)
def button(focus):
    N = 256; c = N / 2; R = 104
    big = Image.new("RGBA", (N * SS, N * SS), (0, 0, 0, 0))
    if focus:
        g = Image.new("RGBA", big.size, (0, 0, 0, 0))
        ImageDraw.Draw(g).ellipse([(c - R - 16) * SS, (c - R - 16) * SS, (c + R + 16) * SS, (c + R + 16) * SS], fill=(70, 160, 255, 255))
        g = g.filter(ImageFilter.GaussianBlur(10 * SS))
        big = Image.alpha_composite(big, g)
    d = ImageDraw.Draw(big)
    ring = (74, 163, 255, 255) if focus else (150, 156, 176, 255)
    d.ellipse([(c - R) * SS, (c - R) * SS, (c + R) * SS, (c + R) * SS], fill=ring)
    rw = 8 if focus else 5
    body = vgrad(N * SS, N * SS, (86, 90, 104, 255), (36, 39, 50, 255))
    m = Image.new("L", big.size, 0)
    ImageDraw.Draw(m).ellipse([(c - R + rw) * SS, (c - R + rw) * SS, (c + R - rw) * SS, (c + R - rw) * SS], fill=255)
    big.paste(body, (0, 0), m)
    hl = Image.new("RGBA", big.size, (0, 0, 0, 0))
    ImageDraw.Draw(hl).ellipse([(c - R + 14) * SS, (c - R + 8) * SS, (c + R - 14) * SS, (c - 6) * SS], fill=(255, 255, 255, 34))
    big = Image.alpha_composite(big, hl)
    return big.resize((N, N), Image.LANCZOS)
save(button(False), "button.png")
save(button(True), "button_focus.png")

# footer glyphs (Y = star, X = shuffle) and the Menu gear
def star():
    N = 128; big = Image.new("RGBA", (N * SS, N * SS), (0, 0, 0, 0)); d = ImageDraw.Draw(big)
    pts = []
    for i in range(10):
        r = 60 if i % 2 == 0 else 26
        a = -math.pi / 2 + i * math.pi / 5
        pts.append(((64 + r * math.cos(a)) * SS, (68 + r * math.sin(a)) * SS))
    d.polygon(pts, fill=(52, 140, 246, 255))
    return big.resize((N, N), Image.LANCZOS)
def shuffle():
    N = 128; big = Image.new("RGBA", (N * SS, N * SS), (0, 0, 0, 0)); d = ImageDraw.Draw(big)
    col = (52, 140, 246, 255); w = 11 * SS
    def line(pts): d.line([(x * SS, y * SS) for x, y in pts], fill=col, width=w, joint="curve")
    line([(14, 40), (44, 40), (84, 88), (104, 88)]); line([(14, 88), (44, 88), (60, 70)]); line([(70, 58), (84, 40), (104, 40)])
    d.polygon([(100 * SS, 24 * SS), (122 * SS, 40 * SS), (100 * SS, 56 * SS)], fill=col)
    d.polygon([(100 * SS, 72 * SS), (122 * SS, 88 * SS), (100 * SS, 104 * SS)], fill=col)
    return big.resize((N, N), Image.LANCZOS)
def gear():
    W, Hh = 240, 88; big = Image.new("RGBA", (W * SS, Hh * SS), (0, 0, 0, 0)); d = ImageDraw.Draw(big)
    cx, cy = 120 * SS, 44 * SS; col = (60, 64, 78, 255)
    for i in range(8):
        a = i * math.pi / 4
        x, y = cx + math.cos(a) * 34 * SS, cy + math.sin(a) * 34 * SS
        d.ellipse([x - 10 * SS, y - 10 * SS, x + 10 * SS, y + 10 * SS], fill=col)
    d.ellipse([cx - 31 * SS, cy - 31 * SS, cx + 31 * SS, cy + 31 * SS], fill=col)
    d.ellipse([cx - 13 * SS, cy - 13 * SS, cx + 13 * SS, cy + 13 * SS], fill=(0, 0, 0, 0))
    return big.resize((W, Hh), Image.LANCZOS)
save(star(), "glyph_y.png"); save(shuffle(), "glyph_x.png"); save(gear(), "start_pill.png")
