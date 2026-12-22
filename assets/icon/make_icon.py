#!/usr/bin/env python3
"""Generates the ΨView application icon.

The icon is a sibling of ΨLab's: the same rounded square on Apple's 1024 px grid, the same indigo in the
upper left corner and the same white Ψ. Where ΨLab has Bohr's two crossed orbits, ΨView, which shows
orbitals, has an orbital: the d_xy function ψ ∝ x y exp(-r), drawn as its isosurface |ψ| = c in glass, the
lobes in the colours the viewer uses for ψ > 0 and ψ < 0.

The surface is not modelled but solved. Seen along z, a line of sight at (x, y) meets |ψ| = c at

    r = ln(|x y| / c),   z = ± sqrt(r² - x² - y²),

and the surface normal is the gradient of |ψ| there, so the drawing is exact at every size.

Usage:   python3 assets/icon/make_icon.py          (needs numpy, Pillow and fontTools; DejaVu Serif Bold)

Writes   assets/icon/AppIcon-1024.png                       the master
         macos/PsiView/Assets.xcassets/AppIcon.appiconset   the macOS icon set, 16 to 1024 px
         macos/PsiView/AppIcon.icon                         the layers for macOS 26 (Icon Composer)
         linux/data/icons/hicolor                           the Linux icons and the symbolic icon
"""
import json
import math
import pathlib
import shutil

import numpy as np
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = pathlib.Path(__file__).resolve().parents[2]
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf"
APP_ID = "org.psilab.PsiView"

SIZE = 1024
INSET = 100                                   # Apple's grid: the body is 824 px wide
INDIGO, VIOLET = (27, 38, 112), (116, 48, 188)  # upper left (as ΨLab), lower right
GLOW = (18, 20, 44)

LEVEL = 0.103                                 # the isovalue c
UNIT = 91.0                                   # px per unit of length

# colour of the glass in the light and in the shade
POSITIVE = ((0.50, 0.82, 1.00), (0.07, 0.34, 0.98))
NEGATIVE = ((1.00, 0.57, 0.42), (0.95, 0.15, 0.20))


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def unit_vector(*v):
    v = np.array(v, float)
    return v / np.linalg.norm(v)


class Canvas:
    """Drawing on a grid of SIZE * ss pixels; lengths are given in pixels of the 1024 px master."""

    def __init__(self, ss):
        self.ss, self.n = ss, SIZE * ss
        c = (np.arange(self.n) + 0.5) / ss - SIZE / 2
        self.x, self.y = np.meshgrid(c, -c)      # y upwards

    def blur(self, mask, radius):
        im = Image.fromarray((np.clip(mask, 0, 1) * 255).astype("uint8"))
        return np.asarray(im.filter(ImageFilter.GaussianBlur(radius * self.ss))) / 255.0

    def shadow(self, mask, radius, drop):
        return np.roll(self.blur(mask, radius), round(drop * self.ss), 0)[..., None]

    def body(self, exponent=5.0):
        half = SIZE / 2 - INSET
        d = ((np.abs(self.x) / half) ** exponent + (np.abs(self.y) / half) ** exponent) ** (1 / exponent)
        return np.clip((1 - d) * half * self.ss + 0.5, 0, 1)

    def background(self):
        t = ((self.x - self.y) / SIZE + 1)[..., None] / 2
        g = np.array(INDIGO) * (1 - t) + np.array(VIOLET) * t
        d = np.hypot(self.x, self.y - 0.04 * SIZE)[..., None] / (0.30 * SIZE)
        return np.clip((g + np.array(GLOW) * np.exp(-d * d)) / 255, 0, 1)

    def glyph(self, size):
        font = ImageFont.truetype(FONT, round(size * self.ss))
        im = Image.new("L", (self.n, self.n), 0)
        draw = ImageDraw.Draw(im)
        l, t, r, b = draw.textbbox((0, 0), "Ψ", font=font)
        draw.text(((self.n - (r - l)) / 2 - l, (self.n - (b - t)) / 2 - t), "Ψ", font=font, fill=255)
        return np.asarray(im) / 255.0


def orbital_walls(cv, scale=1.0):
    """The far and the near wall of the lobes: (mask, unit normals pointing out of the lobe, sign of ψ)."""
    x, y = cv.x / (UNIT * scale), cv.y / (UNIT * scale)
    xy = x * y
    with np.errstate(divide="ignore"):
        r = np.log(np.abs(xy) / LEVEL)
    z2 = r * r - x * x - y * y
    mask = (r > 0) & (z2 > 0)
    x, y, r, sign = x[mask], y[mask], r[mask], np.sign(xy[mask])
    walls = []
    for side in (-1.0, 1.0):
        z = side * np.sqrt(z2[mask])
        # -grad ln|ψ| = (x/r - 1/x, y/r - 1/y, z/r)
        n = np.stack([x / r - 1 / x, y / r - 1 / y, z / r], -1)
        walls.append((mask, n / np.linalg.norm(n, axis=-1, keepdims=True), sign))
    return walls


def draw_glass(image, walls, body=0.68, rim=0.80):
    """The two walls over the image, the far one first: tinted glass, bright rims, a highlight."""
    lamp = unit_vector(-0.42, 0.74, 0.52)
    half = unit_vector(*(lamp + np.array([0, 0, 1.0])))
    out = image.copy()
    for (mask, n, sign), near in zip(walls, (False, True)):
        light = np.where((sign > 0)[:, None], POSITIVE[0], NEGATIVE[0])
        shade = np.where((sign > 0)[:, None], POSITIVE[1], NEGATIVE[1])
        lit = n @ lamp
        w = smooth(-0.8, 1.0, lit)[:, None]
        colour = shade * (1 - w) + (0.25 * shade + 0.75 * light) * w
        edge = (1 - np.abs(n[:, 2])) ** 2.2                       # Fresnel: glass reflects at grazing angles
        alpha = (body + (1 - body) * 0.9 * edge if near else 0.18 + 0.45 * edge)[:, None]
        px = out[mask] * (1 - alpha) + colour * alpha
        glare = rim * edge * (0.25 + 0.75 * smooth(-0.5, 0.9, lit)) * (1.0 if near else 0.35)
        px = px + glare[:, None] * (0.25 + 0.75 * light)
        if near:
            h = np.clip(n @ half, 0, 1)
            px = px + (0.85 * h ** 260 + 0.16 * h ** 22)[:, None]
        out[mask] = np.clip(px, 0, 1)
    return out


def render(px, ss=None):
    """The icon at px × px. Small sizes are drawn for their size: a larger Ψ, smaller and calmer lobes."""
    small = px <= 32
    ss = ss or 2
    cv = Canvas(ss)
    glyph_size = {16: 700, 24: 660, 32: 610}.get(px, 560)
    lobes = {16: 1.00, 24: 1.00, 32: 1.00}.get(px, 1.0)
    strength = {16: 0.50, 24: 0.66, 32: 0.84}.get(px, 1.0)

    image = cv.background()
    walls = orbital_walls(cv, lobes)
    mask = walls[0][0].astype(float)
    cover = np.clip((cv.blur(mask, 0.5) - 0.2) * 1.7, 0, 1)[..., None] * strength
    image = image * (1 - 0.42 * strength * cv.shadow(mask, 26, 20))
    image = image * (1 - cover) + draw_glass(image, walls) * cover

    psi = cv.glyph(glyph_size)
    image = image * (1 - 0.55 * cv.shadow(psi, 14, 12))
    if small:   # a dark edge keeps the letter apart from the lobes
        image = image * (1 - 0.45 * np.clip(cv.blur(psi, 22) * 1.8, 0, 1)[..., None])
    top = np.linspace(1.0, 0.955, cv.n)[:, None]
    ink = np.stack([np.broadcast_to(top, psi.shape), np.broadcast_to(top, psi.shape), np.ones_like(psi)], -1)
    image = image * (1 - psi[..., None]) + ink * psi[..., None]

    rgba = np.dstack([image, cv.body()])
    im = Image.fromarray((np.clip(rgba, 0, 1) * 255 + 0.5).astype("uint8"), "RGBA")
    return im.resize((px, px), Image.LANCZOS)


# --------------------------------------------------------------------------- vector layers

def psi_path(size, centre, baseline_box=None):
    """The outline of the Ψ as an SVG path, its ink box centred on `centre`."""
    font = TTFont(FONT)
    glyphs, name = font.getGlyphSet(), font.getBestCmap()[ord("Ψ")]
    box = font["glyf"][name]
    s = size / font["head"].unitsPerEm
    dx = centre[0] - s * (box.xMin + box.xMax) / 2
    dy = centre[1] + s * (box.yMin + box.yMax) / 2
    pen = SVGPathPen(glyphs, lambda v: f"{v:.2f}".rstrip("0").rstrip("."))
    glyphs[name].draw(TransformPen(pen, (s, 0, 0, -s, dx, dy)))
    return pen.getCommands()


def lobe_path(quadrant, scale=1.0, points=120):
    """The outline of one lobe: ρ²|sin 2φ|/2 · exp(-ρ) = c, both roots ρ for every direction φ."""
    peak = 2.0
    first = math.asin(LEVEL / (peak * peak / 2 * math.exp(-peak))) / 2

    def root(phi, outer):
        a = math.sin(2 * phi) / 2
        lo, hi = (peak, 30.0) if outer else (1e-9, peak)
        for _ in range(80):
            m = (lo + hi) / 2
            inside = a * m * m * math.exp(-m) >= LEVEL
            if inside == outer:
                lo = m
            else:
                hi = m
        return (lo + hi) / 2

    ts = [0.5 - 0.5 * math.cos(math.pi * k / points) for k in range(points + 1)]
    phis = [first + (math.pi / 2 - 2 * first) * t for t in ts]
    ring = [(p, root(p, True)) for p in phis] + [(p, root(p, False)) for p in reversed(phis)]
    out = []
    for phi, rho in ring:
        a = phi + quadrant * math.pi / 2
        out.append((SIZE / 2 + UNIT * scale * rho * math.cos(a), SIZE / 2 - UNIT * scale * rho * math.sin(a)))
    return "M" + "L".join(f"{x:.1f} {y:.1f}" for x, y in out) + "Z"


def hexcolour(c):
    return "#" + "".join(f"{round(255 * v):02x}" for v in c)


def svg(content, size=SIZE):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" viewBox="0 0 {size} {size}">\n'
            f"{content}\n</svg>\n")


def lobes_svg(quadrants, colours, name):
    light, shade = colours
    grad = (f'<defs><linearGradient id="{name}" x1="0" y1="0" x2="0.6" y2="1"><stop offset="0" stop-color="{hexcolour(light)}"/>'
            f'<stop offset="0.75" stop-color="{hexcolour(shade)}"/></linearGradient></defs>')
    return svg(grad + "".join(f'<path d="{lobe_path(q)}" fill="url(#{name})"/>' for q in quadrants))


def write_layers(folder):
    """The Icon Composer document: the system draws the glass, the light and the dark and tinted variants."""
    if folder.exists():
        shutil.rmtree(folder)
    (folder / "Assets").mkdir(parents=True)
    # Icon Composer's canvas is the body itself: enlarge the drawing from the 824 px body to 1024 px
    zoom = SIZE / (SIZE - 2 * INSET)
    (folder / "Assets/psi.svg").write_text(svg(f'<path d="{psi_path(560, (SIZE / 2, SIZE / 2))}" fill="#ffffff"/>'))
    (folder / "Assets/positive.svg").write_text(lobes_svg((0, 2), POSITIVE, "p"))
    (folder / "Assets/negative.svg").write_text(lobes_svg((1, 3), NEGATIVE, "n"))

    def layer(name, glass=True):
        return {"glass": glass, "image-name": f"{name}.svg", "name": name,
                "position": {"scale": round(zoom, 4), "translation-in-points": [0, 0]}}

    def colour(c):
        return "srgb:" + ",".join(f"{v / 255:.5f}" for v in c) + ",1.00000"

    document = {
        "fill": {"linear-gradient": [colour(INDIGO), colour(VIOLET)],
                 "orientation": {"start": {"x": 0, "y": 0}, "stop": {"x": 1, "y": 1}}},
        "groups": [
            {"layers": [layer("psi", glass=False)], "shadow": {"kind": "neutral", "opacity": 0.5},
             "translucency": {"enabled": False, "value": 0.5}},
            {"layers": [layer("positive"), layer("negative")], "shadow": {"kind": "neutral", "opacity": 0.4},
             "translucency": {"enabled": True, "value": 0.35}},
        ],
        "supported-platforms": {"squares": ["macOS"]},
    }
    (folder / "icon.json").write_text(json.dumps(document, indent=2) + "\n")


def symbolic():
    """The monochrome icon of the Linux desktop (panels, high contrast): the Ψ with two lobes."""
    return svg(f'<path d="{psi_path(17.0, (8, 8))}" fill="#2e3436"/>', 16)


def main():
    master = render(1024)
    master.save(ROOT / "assets/icon/AppIcon-1024.png", optimize=True)
    drawn = {1024: master}

    def at(px):
        if px not in drawn:
            drawn[px] = render(px) if px <= 32 else master.resize((px, px), Image.LANCZOS)
        return drawn[px]

    iconset = ROOT / "macos/PsiView/Assets.xcassets/AppIcon.appiconset"
    iconset.mkdir(parents=True, exist_ok=True)
    images = []
    for pt in (16, 32, 128, 256, 512):
        for scale in (1, 2):
            name = f"icon_{pt}x{pt}{'@2x' if scale == 2 else ''}.png"
            at(pt * scale).save(iconset / name, optimize=True)
            images.append({"filename": name, "idiom": "mac", "scale": f"{scale}x", "size": f"{pt}x{pt}"})
    info = {"author": "xcode", "version": 1}
    (iconset / "Contents.json").write_text(json.dumps({"images": images, "info": info}, indent=2) + "\n")
    (iconset.parent / "Contents.json").write_text(json.dumps({"info": info}, indent=2) + "\n")
    write_layers(ROOT / "macos/PsiView/AppIcon.icon")

    hicolor = ROOT / "linux/data/icons/hicolor"
    for px in (16, 24, 32, 48, 64, 128, 256, 512):
        folder = hicolor / f"{px}x{px}/apps"
        folder.mkdir(parents=True, exist_ok=True)
        at(px).save(folder / f"{APP_ID}.png", optimize=True)
    folder = hicolor / "symbolic/apps"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / f"{APP_ID}-symbolic.svg").write_text(symbolic())
    print("wrote the master, the macOS icon set and layers, and the Linux icons")


if __name__ == "__main__":
    main()
