"""Makes the package smaller, without taking features away: lighten.py <pkg>   Sizes are for a 960x544 screen."""
import io
import pathlib
import re
import sys

from PIL import Image

S = pathlib.Path(sys.argv[1])
before = sum(f.stat().st_size for f in S.rglob("*") if f.is_file())


def picture(f, side, colours=0):
    """Not larger than side; with colours, a palette. Kept only if it is smaller."""
    im = Image.open(f)
    out = io.BytesIO()
    if f.suffix == ".png":
        im = im.convert("RGBA")
        im.thumbnail((side, side), Image.LANCZOS)
        if colours:
            im = im.quantize(colours, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.FLOYDSTEINBERG)
        im.save(out, "PNG", optimize=True)
    else:
        im = im.convert("RGB")
        im.thumbnail((side, side), Image.LANCZOS)
        im.save(out, "JPEG", quality=85, optimize=True, progressive=False)
    if out.tell() < f.stat().st_size:
        f.write_bytes(out.getvalue())


for f in (S / "addons").rglob("*"):
    if f.suffix not in (".png", ".jpg") or f.stat().st_size < 12000:
        continue
    addon = f.relative_to(S / "addons").parts[0]
    if addon == "resource.images.weathericons.default":
        picture(f, 160, 256)
    elif addon.startswith("game.controller."):
        picture(f, 420 if f.stem == "layout" else 256, 256)
    elif f.suffix == ".png":
        picture(f, 256 if f.stem == "icon" else 960, 256)
    else:
        picture(f, 960)

# only for the add-on browser of the website
for f in (S / "addons").rglob("screenshot-*.jpg"):
    f.unlink()
for f in (S / "addons").glob("skin.*/addon.xml"):
    f.write_text(re.sub(r"\s*<screenshot>.*?</screenshot>", "", f.read_text()))
# a JavaScript compiler that no bundled add-on uses, and a theme that nothing selects
for n in ("addons/slyguy.dependencies/resources/modules/js2py/es6/babel.pyc", "addons/skin.estuary/media/curial.xbt"):
    (S / n).unlink(missing_ok=True)

after = sum(f.stat().st_size for f in S.rglob("*") if f.is_file())
print(f"lighter: {before / 1e6:.1f} -> {after / 1e6:.1f} MB")
