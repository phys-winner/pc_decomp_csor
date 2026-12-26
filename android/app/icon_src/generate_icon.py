#!/usr/bin/env python3
"""Cryostasis' launcher icon: an icebreaker seen from the front, breaking out of the ice under a polar night sky.
Own drawing, no game art (rules: launcher base, docs/ICONS.md). Writes the vector layers to android/app/res.
Usage: python android/app/icon_src/generate_icon.py [folder for previews]"""
import math
import sys
from pathlib import Path

RES = Path(__file__).resolve().parents[1] / "res"
SKY = ((0, "#071226"), (.36, "#123A5C"), (.60, "#4F9DB5"))      # stops over the height of the canvas
ICE = ((.60, "#CFE6EE"), (1, "#7FAEC2"))
SPLIT = .60 * 108


def both(points):
    """A shape and its mirror image at the middle line."""
    return [points, [(108 - x, y) for x, y in points]]


def disc(cx, cy, r, n=28):
    return [(round(cx + math.cos(i * math.tau / n) * r, 2), round(cy + math.sin(i * math.tau / n) * r, 2)) for i in range(n)]


def box(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


HULL = [(30, 47), (54, 50), (78, 47), (74, 60), (66, 72), (57, 81), (54, 83), (51, 81), (42, 72), (34, 60)]
LEFT = [(30, 47), (54, 50), (54, 83), (51, 81), (42, 72), (34, 60)]
HOUSE = [(41, 38), (67, 38), (70, 48), (54, 50), (38, 48)]
BRIDGE = [(35, 31), (73, 31), (71, 38.5), (37, 38.5)]
WINDOWS = [box(39.5, 33, 45, 36.5), box(46.8, 33, 52.3, 36.5), box(55.7, 33, 61.2, 36.5), box(63, 33, 68.5, 36.5)]
MAST = [(52.8, 24), (55.2, 24), (56, 31.2), (52, 31.2)]
YARD = box(47, 26.2, 61, 28)
LAMP = disc(54, 24, 2.6)
WATER = [(28, 64.8), (54, 60), (80, 64.8), (75, 73), (66, 81.5), (54, 86.6), (42, 81.5), (33, 73)]
# Frost on the edge of the deck, with icicles: the ship is frozen in.
FROST = [(30, 47), (54, 50), (78, 47), (77.2, 49.8), (75, 50), (73.6, 55.5), (72, 50.4), (69.6, 50.7), (68, 58.5), (65.8, 51.1), (63.6, 51.4), (62.4, 55.6), (60.8, 51.8),
         (57.6, 52.2), (56, 59), (54, 52.6), (51.4, 52.3), (50, 56.4), (48.2, 51.9), (45, 51.5), (43.2, 60), (41, 51), (38.4, 50.7), (36.8, 56), (35.2, 50.2), (30.8, 49.8)]
FLOE = [(25.5, 68), (33, 63.5), (40, 70), (44.5, 77.5), (39, 81), (30.5, 77)]
FLOE_SHADE = [(30.5, 77), (39, 81), (44.5, 77.5), (40, 75.5), (34, 74)]

FOREGROUND = [(WATER, "#123247")] + [
    (HULL, "#0D1820"), (LEFT, "#223746"), (FROST, "#EAF6FA"),
    (MAST, "#0D1820"), (YARD, "#0D1820"),
    (HOUSE, "#B93A22"), ([(41, 38), (54, 38), (54, 50), (38, 48)], "#DB5230"),
    (BRIDGE, "#F0EFE8"), (box(38.3, 32.2, 69.7, 37.3), "#0D1820")] + [(w, "#FFCB6B") for w in WINDOWS] + [
    (LAMP, "#FFE3A3")] + [(p, "#FFFFFF") for p in both(FLOE)] + [(p, "#A9CFDD") for p in both(FLOE_SHADE)]

# One colour: what the picture tells by colour is cut out here (windows, the edge between house and hull, the stem).
MONO = [[MAST], [YARD], [LAMP], [BRIDGE, *WINDOWS], [[(41, 40), (67, 40), (69, 46), (54, 48), (39, 46)]],
        [[(30, 48.5), (53, 51.5), (53, 82.3), (51, 81), (42, 72), (34, 60)]], [[(78, 48.5), (55, 51.5), (55, 82.3), (57, 81), (66, 72), (74, 60)]]]
MONO_FLOES = both([(25.5, 68), (31.5, 64.5), (38, 71.5), (43, 78.2), (39, 81), (30.5, 77)])


def path(points):
    return "M" + " L".join(f"{x:g},{y:g}" for x, y in points) + " Z"


def vector(body, size=108):
    return ('<?xml version="1.0" encoding="utf-8"?>\n<!-- made by android/app/icon_src/generate_icon.py -->\n'
            '<vector xmlns:android="http://schemas.android.com/apk/res/android" xmlns:aapt="http://schemas.android.com/aapt"\n'
            f'    android:width="{size}dp" android:height="{size}dp" android:viewportWidth="108" android:viewportHeight="108">\n{body}\n</vector>\n')


def gradient(y0, y1, stops):
    lo, hi = stops[0][0], stops[-1][0]
    items = "".join(f'<item android:offset="{(o - lo) / (hi - lo):.3f}" android:color="{c}"/>' for o, c in stops)
    return (f'  <path android:pathData="M0,{y0:g}H108V{y1:g}H0Z"><aapt:attr name="android:fillColor"><gradient android:type="linear" '
            f'android:startX="54" android:startY="{y0:g}" android:endX="54" android:endY="{y1:g}">{items}</gradient></aapt:attr></path>')


def write_resources():
    draw = RES / "drawable"
    mono = "\n".join(f'  <path android:fillColor="#FFFFFFFF" android:fillType="evenOdd" android:pathData="{" ".join(map(path, s))}"/>'
                     for s in MONO + [[f] for f in MONO_FLOES])
    files = {
        # one solid rectangle under the two gradients: no seam between them can let anything shine through
        draw / "ic_launcher_background.xml": vector('  <path android:fillColor="#4F9DB5" android:pathData="M0,0h108v108h-108z"/>\n'
                                                    + gradient(0, SPLIT, SKY) + "\n" + gradient(SPLIT, 108, ICE)),
        draw / "ic_launcher_foreground.xml": vector("\n".join(f'  <path android:fillColor="{c}" android:pathData="{path(p)}"/>' for p, c in FOREGROUND)),
        draw / "ic_launcher_monochrome.xml": vector(mono),
        draw / "ic_notify.xml": vector('  <group android:pivotX="54" android:pivotY="54" android:scaleX="1.42" android:scaleY="1.42">\n' + mono + "\n  </group>", 24)}
    for version in ("v26", "v33"):
        files[RES / f"mipmap-anydpi-{version}/ic_launcher.xml"] = (
            '<?xml version="1.0" encoding="utf-8"?>\n<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
            '    <background android:drawable="@drawable/ic_launcher_background"/>\n    <foreground android:drawable="@drawable/ic_launcher_foreground"/>\n'
            + ('    <monochrome android:drawable="@drawable/ic_launcher_monochrome"/>\n' if version == "v33" else "") + "</adaptive-icon>\n")
    for name, text in files.items():
        name.parent.mkdir(parents=True, exist_ok=True)
        name.write_text(text, encoding="utf-8", newline="\n")


def preview(out):
    """The same shapes drawn with Pillow: launcher view (the middle 72 dp) in two masks and three sizes, themed icon, notification."""
    from PIL import Image, ImageDraw
    n = 1296
    k = n / 108
    rgb = lambda c: tuple(int(c[i:i + 2], 16) for i in (1, 3, 5))
    im = Image.new("RGB", (n, n))
    d = ImageDraw.Draw(im)
    for y in range(n):
        q = y / n
        stops = SKY if q < .60 else ICE
        for (a, ca), (b, cb) in zip(stops, stops[1:]):
            if q <= b:
                f = max(0, (q - a) / (b - a))
                d.line((0, y, n, y), fill=tuple(round(u + (v - u) * f) for u, v in zip(rgb(ca), rgb(cb))))
                break
    for p, c in FOREGROUND:
        d.polygon([(x * k, y * k) for x, y in p], fill=c)
    alpha = Image.new("L", (n, n), 0)
    a = ImageDraw.Draw(alpha)
    for shape in MONO + [[f] for f in MONO_FLOES]:
        for i, p in enumerate(shape):
            a.polygon([(x * k, y * k) for x, y in p], fill=0 if i else 255)
    crop = (n // 6, n // 6, n - n // 6, n - n // 6)
    full, themed = im.crop(crop), Image.composite(Image.new("RGB", (n, n), "#C8E3F0"), Image.new("RGB", (n, n), "#20343F"), alpha).crop(crop)
    c = 54 * k
    r = c / 1.42
    note = Image.composite(Image.new("RGB", (n, n), "white"), Image.new("RGB", (n, n), "#30343A"), alpha).crop((int(c - r), int(c - r), int(c + r), int(c + r)))

    def tile(src, size, shape):
        m = Image.new("L", src.size, 0)
        w = src.size[0]
        dm = ImageDraw.Draw(m)
        dm.ellipse((0, 0, w - 1, w - 1), fill=255) if shape == "round" else dm.rounded_rectangle((0, 0, w - 1, w - 1), radius=w * .28, fill=255)
        return src.resize((size, size), Image.Resampling.LANCZOS), m.resize((size, size), Image.Resampling.LANCZOS)
    sheet = Image.new("RGB", (740, 620), "#E8EBEE")
    ImageDraw.Draw(sheet).rectangle((0, 310, 740, 620), fill="#12171D")
    for row in (0, 310):
        x = 15
        for src, size, shape in ((full, 280, "round"), (full, 150, "squircle"), (full, 96, "round"), (full, 48, "round"), (themed, 96, "round")):
            t, m = tile(src, size, shape)
            sheet.paste(t, (x, row + 15), m)
            x += size + 12
        sheet.paste(note.resize((48, 48), Image.Resampling.LANCZOS), (600, row + 150))
        sheet.paste(note.resize((24, 24), Image.Resampling.LANCZOS), (660, row + 150))
    out.mkdir(parents=True, exist_ok=True)
    sheet.save(out / "preview.png")
    full.resize((512, 512), Image.Resampling.LANCZOS).save(out / "icon_512.png")


if __name__ == "__main__":
    write_resources()
    if len(sys.argv) > 1:
        preview(Path(sys.argv[1]))
