#!/usr/bin/env python3
"""
make_textures.py - draws the front-face art for the extra cart designs (inspired by the reference photos):
    ace_front.png    gold chrome pod with a spade/leaf emblem + vertical "ACE ULTRA PREMIUM"
    fuego_front.png  purple dual-chamber disposable with flavour stickers + flame logo
Usage: python3 tools/make_textures.py <assets-folder>      (needs Pillow)
"""
import sys, os
from PIL import Image, ImageDraw, ImageFont, ImageFilter

BOLD = ["/usr/share/fonts/truetype/google-fonts/Poppins-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"]


def font(size):
    for p in BOLD:
        try: return ImageFont.truetype(p, size)
        except Exception: pass
    return ImageFont.load_default()


def vgrad(w, h, stops):
    img = Image.new("RGB", (w, h)); px = img.load()
    for y in range(h):
        t = y / (h - 1)
        for i in range(len(stops) - 1):
            t0, c0 = stops[i]; t1, c1 = stops[i + 1]
            if t0 <= t <= t1:
                k = (t - t0) / (t1 - t0 + 1e-9); c = tuple(int(c0[j] + (c1[j] - c0[j]) * k) for j in range(3)); break
        for x in range(w): px[x, y] = c
    return img


def rot_text(img, text, size, fill, angle, center, stroke=0, stroke_fill=None):
    f = font(size); tmp = Image.new("RGBA", (size * len(text) + 40, size * 2), (0, 0, 0, 0)); d = ImageDraw.Draw(tmp)
    d.text((20, size // 2), text, font=f, fill=fill, stroke_width=stroke, stroke_fill=stroke_fill)
    tmp = tmp.crop(tmp.getbbox()).rotate(angle, expand=True, resample=Image.BICUBIC)
    img.paste(tmp, (center[0] - tmp.width // 2, center[1] - tmp.height // 2), tmp)


def ace(path):
    W, H = 256, 512
    img = vgrad(W, H, [(0, (255, 236, 150)), (0.25, (214, 168, 52)), (0.5, (255, 226, 120)), (0.75, (176, 126, 30)), (1, (240, 200, 80))]).convert("RGBA")
    d = ImageDraw.Draw(img)
    # chrome edge lines
    for x, a in ((10, 120), (W - 11, 120)): d.line([(x, 8), (x, H - 8)], fill=(255, 250, 220, a), width=3)
    d.rounded_rectangle([6, 6, W - 7, H - 7], radius=28, outline=(120, 80, 10, 200), width=4)
    # spade with a leaf cut-out (emblem)
    cx, cy = W // 2, 330
    d.polygon([(cx, cy - 70), (cx - 52, cy + 8), (cx, cy + 40), (cx + 52, cy + 8)], fill=(20, 16, 8, 255))
    d.ellipse([cx - 52, cy - 26, cx - 2, cy + 36], fill=(20, 16, 8, 255)); d.ellipse([cx + 2, cy - 26, cx + 52, cy + 36], fill=(20, 16, 8, 255))
    d.polygon([(cx - 14, cy + 40), (cx + 14, cy + 40), (cx + 24, cy + 86), (cx - 24, cy + 86)], fill=(20, 16, 8, 255))
    for k in range(7):                                                     # little leaf fingers in gold
        ang = -70 + k * 23
        import math
        x2 = cx + 34 * math.sin(math.radians(ang)); y2 = cy + 6 - 34 * math.cos(math.radians(ang))
        d.line([(cx, cy + 16), (x2, y2)], fill=(235, 190, 60, 255), width=5)
    rot_text(img, "ACE ULTRA PREMIUM", 30, (30, 22, 8, 255), 90, (62, 170))
    # clear oil window (transparent) with a dark bezel, upper half of the pod
    d.rounded_rectangle([44, 70, 212, 282], radius=14, fill=(20, 16, 8, 255))
    d.rounded_rectangle([52, 78, 204, 274], radius=10, fill=(0, 0, 0, 0))
    img.save(path)


def fuego(path):
    W, H = 256, 512
    img = vgrad(W, H, [(0, (176, 160, 238)), (0.5, (160, 142, 228)), (1, (140, 122, 215))]).convert("RGBA")
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([5, 5, W - 6, H - 6], radius=30, outline=(235, 230, 255, 120), width=4)
    # clear-window area is drawn dark-ish translucent in game; here just a subtle recess
    d.rounded_rectangle([14, 84, W - 15, 196], radius=16, fill=(40, 30, 70, 255))       # bezel
    d.rounded_rectangle([20, 90, W - 21, 190], radius=12, fill=(0, 0, 0, 0))            # clear dual-chamber window
    d.line([(W // 2, 90), (W // 2, 190)], fill=(40, 30, 70, 255), width=6)
    # ZKITTLEZ rainbow sticker
    d.rounded_rectangle([26, 230, 140, 290], radius=10, fill=(250, 250, 250, 255), outline=(40, 20, 90, 255), width=3)
    for i, c in enumerate([(255, 60, 60), (255, 160, 30), (250, 220, 40), (70, 200, 90), (60, 140, 255)]):
        d.rectangle([32 + i * 21, 236, 32 + i * 21 + 20, 252], fill=c)
    rot_text(img, "ZKITTLEZ", 22, (200, 30, 40, 255), -4, (83, 273), stroke=1, stroke_fill=(255, 255, 255, 255))
    # BLUEBERRY DONUT sticker
    d.ellipse([140, 224, 238, 300], fill=(60, 130, 235, 255), outline=(255, 255, 255, 255), width=4)
    rot_text(img, "BLUEBERRY", 17, (255, 255, 255, 255), 8, (189, 256), stroke=1, stroke_fill=(20, 40, 120, 255))
    rot_text(img, "DONUT", 18, (255, 255, 255, 255), 8, (190, 278), stroke=1, stroke_fill=(20, 40, 120, 255))
    # FUEGO flame logo
    d.rounded_rectangle([34, 360, W - 35, 430], radius=12, fill=(120, 20, 20, 255))
    rot_text(img, "FUEGO", 52, (255, 175, 30, 255), 0, (W // 2, 396), stroke=3, stroke_fill=(190, 20, 10, 255))
    for fx in (60, 100, 150, 196):
        d.polygon([(fx, 356), (fx - 9, 340), (fx - 2, 346), (fx, 328), (fx + 3, 346), (fx + 10, 338)], fill=(255, 120, 20, 255))
    d.text((W // 2 - 62, 450), "2G  LIVE RESIN", font=font(18), fill=(255, 255, 255, 230))
    img.save(path)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "assets"
    os.makedirs(out, exist_ok=True)
    ace(os.path.join(out, "ace_front.png")); fuego(os.path.join(out, "fuego_front.png"))
    print("wrote ace_front.png, fuego_front.png")
