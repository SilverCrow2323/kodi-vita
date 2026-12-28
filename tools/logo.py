"""Draws the project's logos as SVG and PNG: logo.py <output folder> [colour of the symbol]
Own lettering and pictures, nothing of Kodi's artwork. With a colour (such as "#e0483c") it draws only the SPDW Factory label,
for another project: the letters stay as they are, the symbol takes the colour of that project."""
import pathlib
import sys

import cairosvg

OUT = pathlib.Path(sys.argv[1])
ONLY_LABEL = len(sys.argv) > 2
TEAL, WHITE, BLACK = sys.argv[2] if ONLY_LABEL else "#1aa8ae", "#ffffff", "#000000"
# centre lines on a height of 100: width, path
G = {
    "K": (66, "M0 0V100M66 0L4 52M22 38L66 100"), "D": (72, "M0 0H34Q72 0 72 38V62Q72 100 34 100H0Z"), "I": (0, "M0 0V100"), "B": (64, "M0 0H42Q62 0 62 20V30Q62 48 44 48H0M44 48Q64 48 64 68V80Q64 100 42 100H0V0"), "E": (56, "M56 0H0V100H56M0 50H46"),
    "V": (84, "M0 0L42 100L84 0"), "T": (72, "M0 0H72M36 0V100"), "A": (84, "M0 100L42 0L84 100M15 66H69"),
    "S": (64, "M64 18Q64 0 46 0H18Q0 0 0 18V31Q0 49 18 49H46Q64 49 64 67V82Q64 100 46 100H18Q0 100 0 82"),
    "P": (64, "M0 100V0H42Q64 0 64 22V34Q64 56 42 56H0"), "W": (112, "M0 0L27 100L56 18L85 100L112 0"),
    "F": (56, "M56 0H0V100M0 50H46"), "C": (64, "M64 20Q64 0 44 0H20Q0 0 0 20V80Q0 100 20 100H44Q64 100 64 80"),
    "R": (64, "M0 100V0H42Q64 0 64 22V32Q64 54 42 54H0M34 54L64 100"), "Y": (76, "M0 0L38 52L76 0M38 52V100"),
    "O": (70, "M22 0H48Q70 0 70 22V78Q70 100 48 100H22Q0 100 0 78V22Q0 0 22 0Z"), "N": (68, "M0 100V0L68 100V0"),
}


def text(s, x, y, h, w, gap, color=WHITE, sym=1.12, ring=0.8, tree=0.62):
    """y is the top of the letters, w the thickness, gap the space between them; @ is the symbol, as an O."""
    out, k = [], (h - w) / 100
    for c in s:
        if c == " ":
            x += h * 0.42
        elif c == "@":
            d = h * sym
            out += symbol(x + d / 2, y + h / 2, d, w * ring, w * tree)
            x += d + gap
        else:
            gw, p = G[c]
            out.append((f'<path transform="translate({x + w / 2:.2f} {y + w / 2:.2f}) scale({k:.4f})" d="{p}"', w / k, color, k))
            x += gw * k + w + gap
    return out, x - gap


def symbol(cx, cy, d, ring, tree):
    """The SPDW symbol, on a square of 530: the ring is nearly as heavy as the letters, what is inside is lighter."""
    k = d / 530
    a, b = ring / k, tree / k
    r = 265 - a / 2
    at = f'<path transform="translate({cx - d / 2:.2f} {cy - d / 2:.2f}) scale({k:.4f})" d="'
    y = 350 - b / 2
    return [(at + f'M{265 - r:.1f} 265A{r:.1f} {r:.1f} 0 1 0 {265 + r:.1f} 265A{r:.1f} {r:.1f} 0 1 0 {265 - r:.1f} 265Z"', a, TEAL, k),
            (at + f'M265 {84 + b:.1f}L{104 + b * .87:.1f} {y:.1f}H{426 - b * .87:.1f}ZM265 {y:.1f}V{265 + r:.1f}"', b, TEAL, k)]


def draw(items, edge):
    s = ""
    for black in (1, 0) if edge else (0,):  # all the edges first: they must not cover the letters beside them
        for head, w, color, k in items:
            s += f'{head} fill="none" stroke="{BLACK if black else color}" stroke-width="{w + (2 * edge / k if black else 0):.2f}" stroke-linejoin="round" stroke-linecap="round"/>\n'
    return s


def glitch(body, W, H, cuts, name):
    """Thin horizontal bands that slip to one side, as in the SPDW Factory logo."""
    s, y, defs, n = "", 0, "", 0
    for a, b, dx in [*cuts, (H, H, 0)]:
        for y0, y1, d in ((y, a, 0), (a, b, dx)):
            if y1 > y0:
                n += 1
                defs += f'<clipPath id="{name}{n}"><rect x="-200" y="{y0}" width="{W + 400}" height="{y1 - y0}"/></clipPath>'
                s += f'<g transform="translate({d} 0)"><g clip-path="url(#{name}{n})">{body}</g></g>'
        y = b
    return f"<defs>{defs}</defs>{s}"


def corners(x0, y0, x1, y1, a, w):
    r = []
    for x, y, sx, sy in ((x0, y0, 1, 1), (x1, y0, -1, 1), (x0, y1, 1, -1), (x1, y1, -1, -1)):
        r.append((f'<path d="M{x} {y + sy * a * .8:.1f}V{y}H{x + sx * a}"', w, WHITE, 1))
    return r


def save(name, W, H, body, width):
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W:.0f} {H:.0f}">{body}</svg>'
    (OUT / f"{name}.svg").write_text(svg)
    cairosvg.svg2png(svg.encode(), write_to=str(OUT / f"{name}.png"), output_width=width)


# Codi on Vita: the title of the README, and what the app shows
INK = "#0a0f1c"


def box(x, y, w, h, r):
    return f"M{x + r} {y}H{x + w - r}q{r} 0 {r} {r}V{y + h - r}q0 {r} {-r} {r}H{x + r}q{-r} 0 {-r} {-r}V{y + r}q0 {-r} {r} {-r}Z"


def screen(x, y, size, edge):
    """A television that plays, on a square of 200."""
    parts = ((box(14, 28, 172, 118, 20), "#0c3a42", TEAL, 11), ("M100 150V172M64 174H136", "none", TEAL, 11), ("M84 62V112L128 87Z", WHITE, WHITE, 8))
    k, s = size / 200, ""
    for black in (1, 0) if edge else (0,):
        for d, fill, stroke, w in parts[: 2 if black else 3]:
            s += (f'<path d="{d}" fill="{BLACK if black and fill != "none" else fill}" stroke="{BLACK if black else stroke}" '
                  f'stroke-width="{w + (2 * edge / k if black else 0):.2f}" stroke-linejoin="round" stroke-linecap="round"/>')
    return f'<g transform="translate({x} {y}) scale({k:.4f})">{s}</g>'


if not ONLY_LABEL:
    E, T, GAP = 12, 38, 34
    a, x = text("C", 92, 84, 220, T, GAP)
    o, x = text("@", x + GAP - 6, 84, 220, T, 0, sym=1.15)
    d, x = text("DI", x + GAP - 4, 84, 220, T, GAP)
    b, x = text("ON", x + 46, 218, 86, 17, 22, TEAL)
    c, x = text("VITA", x + 40, 84, 220, T, GAP - 6)
    W, H = round(x + 92), 450
    # under it, in the middle of the frame
    _, end = text("BASED ON KODI", 0, 0, 46, 8, 15)
    small, _ = text("BASED ON KODI", (W - end) / 2, 354, 46, 8, 15)
    body = glitch(draw(a + d + c, E), W, H, [(142, 151, 15), (244, 252, -18)], "t")
    save("codi-on-vita", W, H, draw(corners(34, 30, W - 34, H - 34, 84, 13), 9) + body + draw(o + b, E) + draw(small, 7), W * 2)
    NIGHT = ('<defs><linearGradient id="p" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#0b1020"/>'
             '<stop offset="1" stop-color="#16243f"/></linearGradient></defs>')
    save("bubble", 256, 256, NIGHT + '<rect width="256" height="256" fill="url(#p)"/>'
         f'<circle cx="128" cy="128" r="119" fill="none" stroke="{TEAL}" stroke-width="10"/>' + screen(50, 52, 156, 0), 512)
    plate = "M42 8H214L248 42V214L214 248H42L8 214V42Z"
    save("icon", 256, 256, NIGHT + f'<path d="{plate}" fill="url(#p)" stroke="{BLACK}" stroke-width="16" stroke-linejoin="round"/>'
         f'<path d="{plate}" fill="url(#p)" stroke="{TEAL}" stroke-width="8" stroke-linejoin="round"/>' + screen(34, 34, 188, 0), 512)
    save("screen", 200, 200, screen(4, 2, 192, 5), 400)

# SPDW Factory: small label, the symbol is its O. One for dark pages, one for light pages
for name, color in (("spdw-factory-dark", WHITE), ("spdw-factory-light", "#12181c")):
    i, x = text("SPDW FACT@RY", 12, 20, 100, 19, 14, color, sym=1.18, tree=.66)
    save(name, x + 12, 140, draw(i, 0), 1000)
