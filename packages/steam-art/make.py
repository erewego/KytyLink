#!/usr/bin/env python3
"""KytyLink's pictures for Steam's library, from the icon's own shapes: make.py FONT.ttf OUT   (fontTools; rsvg-convert makes the .png files)
The words are outlines, so that nobody needs the font. Sizes are those that Steam asks for with "Manage, Set custom artwork"."""
import math, subprocess, sys
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen

FONT, OUT = sys.argv[1:3]
TEAL, DEEP, DARK, PALE = "#0f8f86", "#0a5f5b", "#06282a", "#8ff0e4"
EARS = ("M296.8 187.9 L390.2 106.4 Q404.2 94.2 404.2 113.7 L404.7 244.1 A214 214 0 0 0 296.8 187.9 Z",
        "M215.2 187.9 L121.8 106.4 Q107.8 94.2 107.8 113.7 L107.3 244.1 A214 214 0 0 1 215.2 187.9 Z")
DOT = (256, 398)  # the waves go out from here; the glyph lies within 85..427 by 96..431

def glyph(x, y, size, colour="#fff"):
    """The icon's sign without its tile, `size` high, its upper left corner at x, y."""
    k = size / 335
    ears = "".join(f'<path d="{d}" fill="{colour}" stroke="{colour}" stroke-width="10" stroke-linejoin="round"/>' for d in EARS)
    return (f'<g transform="translate({x - 85 * k:.2f} {y - 96 * k:.2f}) scale({k:.4f})">{ears}<g fill="none" stroke="{colour}" stroke-linecap="round">'
            f'<path d="M111.5 248.4 A208 208 0 0 1 400.5 248.4" stroke-width="52"/><path d="M182.3 319 A108 108 0 0 1 329.7 319" stroke-width="48"/></g>'
            f'<circle cx="256" cy="398" r="33" fill="{colour}"/></g>')

def glyph_width(size): return 342 * size / 335
def dot(x, y, size): return x + (DOT[0] - 85) * size / 335, y + (DOT[1] - 96) * size / 335

font = TTFont(FONT); glyphs = font.getGlyphSet(); names = font.getBestCmap(); em = font["head"].unitsPerEm

def words(parts, x, base, size, space=-0.01):
    """Outlines of the parts (text, colour), one behind the other from x on: the shapes and the width."""
    k, out, at = size / em, "", x
    for text, colour in parts:
        d = ""
        for letter in text:
            g = glyphs[names[ord(letter)]]; pen = SVGPathPen(glyphs, ntos=lambda v: f"{v:.2f}".rstrip("0").rstrip("."))
            g.draw(TransformPen(pen, (k, 0, 0, -k, at, base))); d += pen.getCommands(); at += (g.width + space * em) * k
        out += f'<path d="{d}" fill="{colour}"/>'
    return out, at - x - space * size

NAME = (("Kyty", "#fff"), ("Link", PALE))

def waves(cx, cy, first, step, count, width, light=0.16):
    """What the sign sends out: rings that fade."""
    return "".join(f'<circle cx="{cx:.1f}" cy="{cy:.1f}" r="{first + i * step:.1f}" fill="none" stroke="{PALE}" stroke-width="{width}" stroke-opacity="{light * (1 - i / count) ** 1.4:.3f}"/>'
                   for i in range(count))

def ground(w, h, cx, cy, reach):
    return (f'<defs><radialGradient id="g" gradientUnits="userSpaceOnUse" cx="{cx:.0f}" cy="{cy:.0f}" r="{reach:.0f}"><stop offset="0" stop-color="{TEAL}"/>'
            f'<stop offset=".45" stop-color="{DEEP}"/><stop offset="1" stop-color="{DARK}"/></radialGradient></defs><rect width="{w}" height="{h}" fill="url(#g)"/>')

def save(name, w, h, body, sizes=None):
    with open(f"{OUT}/{name}.svg", "w", newline="\n") as f:
        f.write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}">{body}</svg>\n')
    subprocess.run(["rsvg-convert", "-w", str(sizes or w), "-o", f"{OUT}/{name}.png", f"{OUT}/{name}.svg"], check=True)

# Upright, in the library: the sign over the name.
W, H, S = 600, 900, 300
x, y = (W - glyph_width(S)) / 2, 215
cx, cy = dot(x, y, S)
_, wide = words(NAME, 0, 0, 104)
save("library", W, H, ground(W, H, cx, cy, 760) + waves(cx, cy, 330, 74, 8, 30) + glyph(x, y, S) + words(NAME, (W - wide) / 2, 690, 104)[0])
# Lying, in lists and on the shelf of what was played last.
W, H, S = 920, 430, 190
_, wide = words(NAME, 0, 0, 122); gap = 46; x = (W - glyph_width(S) - gap - wide) / 2; y = (H - S) / 2 - 4
cx, cy = dot(x, y, S)
save("header", W, H, ground(W, H, cx, cy, 800) + waves(cx, cy, 212, 62, 11, 24, 0.10) + glyph(x, y, S) + words(NAME, x + glyph_width(S) + gap, 254, 122)[0])
# Behind the page of the program. Steam lays the logo over its lower left, and that has the sign and the name: here are only the waves, from a place to the right.
W, H = 3840, 1240
cx, cy = 3060, 1010
save("hero", W, H, ground(W, H, cx, cy, 3100) + waves(cx, cy, 210, 235, 16, 96, 0.17) + f'<circle cx="{cx}" cy="{cy}" r="78" fill="{PALE}" fill-opacity=".5"/>')
# The name alone, over that.
S, size = 300, 230
_, wide = words(NAME, 0, 0, size); W, H = math.ceil(glyph_width(S) + 70 + wide) + 40, S + 40
save("logo", W, H, glyph(20, 20, S) + words(NAME, 20 + glyph_width(S) + 70, 262, size)[0], 1280)
