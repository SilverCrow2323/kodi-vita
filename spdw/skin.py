"""Makes the SPDW skin: skin.py <kodi> <output folder> <TexturePacker or "-">
It is Estuary with its own home screens (three styles), lists, TV channels, bars, fonts and colours (skin/)."""
import pathlib
import re
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

K, OUT, TP = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), sys.argv[3]
HERE = pathlib.Path(__file__).resolve().parent.parent
E = K / "addons/skin.estuary"
LANG = ("resource.language.en_gb", "resource.language.it_it")

shutil.rmtree(OUT, ignore_errors=True)
shutil.copytree(E, OUT, ignore=lambda d, n: [x for x in n if x in ("media", "themes", "changelog.txt", "colors", "extras")
                or x.startswith("screenshot-") or (x.startswith("resource.language.") and x not in LANG)])
(OUT / "extras").mkdir()

# ---- what is ours
shutil.copytree(HERE / "skin/colors", OUT / "colors")
for f in (HERE / "skin/xml").glob("*.xml"):
    shutil.copy(f, OUT / "xml")

(OUT / "addon.xml").write_text("""<?xml version="1.0" encoding="UTF-8"?>
<addon id="skin.spdw" version="1.0.0" name="SPDW" provider-name="SPDW Factory Lab, phil65, Ichabod Fletchman">
	<requires>
		<import addon="xbmc.gui" version="5.17.0"/>
	</requires>
	<extension point="xbmc.gui.skin" debugging="false">
		<res width="1920" height="1080" aspect="16:9" default="true" folder="xml" />
	</extension>
	<extension point="xbmc.addon.metadata">
		<platform>all</platform>
		<license>CC BY-SA 4.0, GNU GENERAL PUBLIC LICENSE Version 2.0</license>
		<source>https://github.com/SilverCrow2323/kodi-vita</source>
		<assets>
			<icon>resources/icon.png</icon>
		</assets>
		<summary lang="en_GB">Made for the screen and the buttons of the PS Vita, in three styles</summary>
		<description lang="en_GB">SPDW, Cinema and Arctic: choose one in the SELECT menu, Look. Based on Estuary.</description>
	</extension>
</addon>
""")


def include(s, name):  # the text of an include
    a = s.index(f'\t<include name="{name}">')
    return a, s.index("\n\t</include>", a) + len("\n\t</include>")


# ---- shared bars and the background
p = OUT / "xml/Includes.xml"
s = p.read_text()
s = s.replace("<includes>", '<includes>\n\t<include file="Includes_SPDW.xml" />\n\t<include file="Includes_SPDW_Home.xml" />', 1)
a, b = include(s, "TopBar")
s = s[:a] + """	<include name="TopBar">
		<param name="sublabel"></param>
		<definition>
			<control type="group">
				<depth>DepthBars</depth>
				<animation effect="slide" end="0,-130" time="200" condition="$EXP[infodialog_active]">conditional</animation>
				<control type="image">
					<left>56</left><top>30</top><width>68</width><height>68</height>
					<texture>spdw/symbol.png</texture>
				</control>
				<control type="label">
					<left>148</left><top>24</top><width>1100</width><height>80</height>
					<aligny>center</aligny><font>font_head</font>
					<label>Kodi on Vita</label>
					<visible>Window.IsActive(home)</visible>
				</control>
				<control type="label">
					<left>148</left><top>24</top><width>1250</width><height>80</height>
					<aligny>center</aligny><font>font_head</font>
					<label>$PARAM[breadcrumbs_label]</label>
					<visible>!Window.IsActive(home)</visible>
				</control>
				<control type="label" id="18900">
					<right>270</right><top>24</top><width>300</width><height>80</height>
					<align>right</align><aligny>center</aligny><font>font_hint</font><textcolor>grey</textcolor>
					<label>$INFO[Container.CurrentItem,, / ]$INFO[Container.NumItems]</label>
					<visible>!Window.IsActive(home)</visible>
				</control>
				<control type="label">
					<right>56</right><top>24</top><width>220</width><height>80</height>
					<align>right</align><aligny>center</aligny><font>font_head</font>
					<label>$INFO[System.Time]</label>
				</control>
				<control type="label">
					<right>290</right><top>24</top><width>900</width><height>80</height>
					<align>right</align><aligny>center</aligny><font>font_row</font><textcolor>blue</textcolor>
					<label>$INFO[Player.Title]</label>
					<visible>Player.HasMedia + Window.IsActive(home)</visible>
				</control>
			</control>
		</definition>
	</include>""" + s[b:]
a, b = include(s, "BottomBar")
s = s[:a] + """	<include name="BottomBar">
		<param name="info_visible">False</param>
		<definition>
			<include>Hints</include>
		</definition>
	</include>""" + s[b:]
a, b = include(s, "ColoredBackgroundImages")
s = s[:a] + """	<include name="ColoredBackgroundImages">
		<control type="image">
			<include>FullScreenDimensions</include>
			<texture colordiffuse="background">colors/white.png</texture>
		</control>
	</include>""" + s[b:]
p.write_text(s)

# ---- lists: the large one, and three with pictures
drop = ("View_53_Shift", "View_55_WideList", "View_501_Banner", "View_502_FanArt")
for f in (OUT / "xml").glob("My*.xml"):
    s = f.read_text()
    for n in drop:
        s = s.replace(f"<include>{n}</include>", "")
    m = re.search(r"<views>([\d,]+)</views>", s)
    if m and "View_50_List" in s:
        left = [v for v in m[1].split(",") if v not in ("53", "55", "501", "502")]
        s = s.replace(m[0], "<views>%s</views>" % ",".join(left))
        s = s.replace("Control.IsVisible(50) | ", "")
        s = re.sub(r"<include[^>]*>MediaFlags</include>", "", s)
    f.write_text(s)
q = OUT / "xml/View_50_List.xml"
s = q.read_text()
a, b = include(s, "View_50_List")
q.write_text(s[:a] + s[b:])

# ---- TV channels: our list in the place of both of its own and of the panel on the right
p = OUT / "xml/MyPVRChannels.xml"
s = p.read_text()
a = s.index('\t\t\t<control type="group">\n\t\t\t\t<include>OpenClose_Left</include>')
b = s.index('\t\t\t<include content="TopBar">')
s = s[:a] + "\t\t\t<include>ChannelList</include>\n" + s[b:]
a = s.index("$VAR[PVRNextProgrammeLabel]")
a = s.rindex('\t\t\t<control type="label">', 0, a)
b = s.index("\t\t\t</control>", a) + len("\t\t\t</control>")
s = (s[:a] + s[b:]).replace("<views>50,51</views>", "<views>50</views>")
p.write_text(s)

p = OUT / "xml/FileManager.xml"  # it has its own line at the bottom
p.write_text(p.read_text().replace("<include>BottomBar</include>", ""))

# ---- what has the focus looks the same everywhere; progress bars without a frame; a menu that can be read
for f in (OUT / "xml").glob("*.xml"):
    s = f.read_text()
    s = re.sub(r"<(\w+)( colordiffuse=\"button(?:_alt)?_focus\")>lists/focus.png", r'<\1\2 border="24">spdw/card.png', s)
    s = s.replace('<texturebg border="3">progress/texturebg_border_white.png', '<texturebg colordiffuse="40FFFFFF">colors/white.png')
    s = s.replace('<midtexture colordiffuse="button_focus" border="3">progress/texturebg_white.png', '<midtexture colordiffuse="accent">colors/white.png')
    f.write_text(s)
p = OUT / "xml/DialogContextMenu.xml"
s = p.read_text()
s = s.replace("<width>450</width>", "<width>760</width>").replace("<height>65</height>", "<height>92</height>").replace('value="201"', 'value="356"')
s = s.replace('<texture colordiffuse="dialog_tint">colors/white.png', '<texture colordiffuse="dialog_tint" border="24">spdw/card.png')
s = s.replace("<align>center</align>", "<align>left</align>\n\t\t\t<aligny>center</aligny>\n\t\t\t<textoffsetx>36</textoffsetx>\n\t\t\t<font>font_list</font>")
s = s.replace('end="0,175"', 'end="0,0"')
p.write_text(s)
# the picture behind the lists is one more large image for every row: only Arctic, which is made of it, has it
p = OUT / "xml/Includes.xml"
s = p.read_text()
n = s.replace("<visible>!Window.IsActive(Home) + [!", "<visible>$EXP[arctic] + !Window.IsActive(Home) + [!", 1)
assert n != s
p.write_text(n)

# ---- letters: the screen is 5 inches wide
s = (OUT / "xml/Font.xml").read_text()
size = {"font10": 27, "font12": 29, "font13": 34, "font23_narrow": 26, "font25_narrow": 28, "font27": 32, "font27_narrow": 30,
        "font_clock": 60}
for n, v in size.items():
    s, k = re.subn(rf"(<name>{n}</name>.*?<size>)\d+", rf"\g<1>{v}", s, count=1, flags=re.S)
    assert k, n
s = s.replace("Roboto-Thin.ttf", "NotoSans-Regular.ttf").replace("NotoMono-Regular.ttf", "NotoSans-Regular.ttf")
new = "".join(f"\t\t<font>\n\t\t\t<name>{n}</name>\n\t\t\t<filename>NotoSans-Regular.ttf</filename>\n\t\t\t<size>{z}</size>\n{b}\t\t</font>\n"
              for n, z, b in (("font_hint", 32, ""), ("font_row", 34, ""), ("font_text", 34, ""), ("font_list", 42, ""),
                              ("font_head", 44, "\t\t\t<style>bold</style>\n"), ("font_big", 66, "\t\t\t<style>bold</style>\n"),
                              ("font_hero", 76, "\t\t\t<style>bold</style>\n")))
s = re.sub(r"(<fontset [^>]*>\n)", lambda m: m[1] + new, s)
(OUT / "xml/Font.xml").write_text(s)
for f in (OUT / "fonts").glob("*"):
    if f.name not in s:
        f.unlink()

# ---- pictures
M = OUT / "media-src"
shutil.copytree(E / "media", M)
S = M / "spdw"
S.mkdir()
Z = 4


def save(im, name, size):
    im.resize(size, Image.LANCZOS).save(S / name)


im = Image.new("RGBA", (64 * Z, 64 * Z), (255, 255, 255, 0))
ImageDraw.Draw(im).rounded_rectangle((0, 0, 64 * Z - 1, 64 * Z - 1), 22 * Z, fill=(255, 255, 255, 255))
save(im, "card.png", (64, 64))
im = Image.new("RGBA", (64 * Z, 64 * Z), (255, 255, 255, 0))
ImageDraw.Draw(im).rounded_rectangle((0, 0, 64 * Z - 1, 64 * Z - 1), 22 * Z, outline=(255, 255, 255, 255), width=5 * Z)
save(im, "ring.png", (64, 64))
c = 24 * Z
for name, col in (("cross", (122, 202, 254)), ("circle", (240, 110, 110)), ("triangle", (90, 220, 170))):
    im = Image.new("RGBA", (48 * Z, 48 * Z), (255, 255, 255, 0))
    d = ImageDraw.Draw(im)
    d.ellipse((2 * Z, 2 * Z, 46 * Z, 46 * Z), outline=(170, 186, 192, 255), width=4 * Z)
    q = 9 * Z
    if name == "cross":
        for k in (-1, 1):
            d.line((c - q, c - q * k, c + q, c + q * k), fill=col + (255,), width=4 * Z)
    elif name == "circle":
        d.ellipse((c - q, c - q, c + q, c + q), outline=col + (255,), width=4 * Z)
    else:
        d.polygon((c, c - q - 2 * Z, c - q - Z, c + q - 2 * Z, c + q + Z, c + q - 2 * Z), outline=col + (255,), width=4 * Z)
    save(im, name + ".png", (48, 48))
im = Image.new("RGBA", (120 * Z, 48 * Z), (255, 255, 255, 0))
d = ImageDraw.Draw(im)
d.rounded_rectangle((2 * Z, 5 * Z, 118 * Z, 43 * Z), 19 * Z, outline=(170, 186, 192, 255), width=4 * Z)
d.text((60 * Z, 24 * Z), "SELECT", font=ImageFont.truetype(str(K / "addons/skin.estuary/fonts/Roboto-Bold.ttf"), 21 * Z)
       if (K / "addons/skin.estuary/fonts/Roboto-Bold.ttf").exists() else ImageFont.load_default(21 * Z), fill=(240, 244, 245, 255), anchor="mm")
save(im, "select.png", (120, 48))
im = Image.open(HERE / "art/src/spdw-symbol.png").convert("RGBA")
im.resize((68, 68), Image.LANCZOS).save(S / "symbol.png")
# from left to right (Cinema) and from top to bottom (Arctic): the picture ends in the background
y, x = np.mgrid[0:88, 0:155]
a = np.clip(np.maximum(1 - x / 95, (y - 40) / 47), 0, 1) ** 0.9
Image.fromarray(np.dstack([np.full((*a.shape, 3), 255), a * 255]).astype("uint8"), "RGBA").save(S / "shade.png")
a = np.clip(np.linspace(0, 1.25, 128), 0, 1)[:, None] ** 1.2 * np.ones((128, 8))
Image.fromarray(np.dstack([np.full((*a.shape, 3), 255), a * 235]).astype("uint8"), "RGBA").save(S / "fade.png")
# Arctic's own picture: mountains of snow under a cold light
W, H = 960, 544
rng = np.random.default_rng(23)
y, x = np.mgrid[0:H, 0:W].astype(float)
t = (y / H)[..., None]
sky = np.array([14, 30, 54]) * (1 - t) + np.array([92, 146, 190]) * t
light = np.exp(-(((x - 690) / 300) ** 2 + ((y - 250) / 150) ** 2))[..., None]
im = sky + light * np.array([90, 90, 74])
stars = rng.random((H, W)) > 0.9993
im[stars & (y < 230)] += 90
for base, high, col, seed in ((330, 120, (74, 112, 150), 1), (385, 105, (48, 80, 114), 2), (450, 80, (26, 48, 74), 3)):
    r = np.random.default_rng(seed)
    line = np.zeros(W)
    for o in range(1, 7):
        n = 3 * 2 ** o
        line += np.interp(np.arange(W), np.linspace(0, W, n + 1), r.random(n + 1)) / 1.75 ** o
    line = base - high * (line - line.min()) / np.ptp(line)
    depth = (y - line[None])
    snow = np.clip(1 - depth / (26 + 30 * np.abs(np.sin(x / 23 + seed))), 0, 1) ** 1.5 * (seed < 3)
    m = np.clip(depth + 0.5, 0, 1)[..., None]
    im = im * (1 - m) + m * (np.array(col) + snow[..., None] * (np.array([190, 212, 232]) - np.array(col)) * 0.75)
im += rng.uniform(-1.5, 1.5, (H, W, 1))
Image.fromarray(im.clip(0, 255).astype("uint8")).save(S / "arctic.jpg", quality=88)
im = Image.new("RGBA", (256, 256), (16, 38, 46, 255))
g = Image.open(HERE / "art/src/spdw-symbol.png").convert("RGBA").resize((196, 196), Image.LANCZOS)
im.alpha_composite(g, (30, 30))
im.save(OUT / "resources/icon.png")
(OUT / "resources/fanart.jpg").unlink(missing_ok=True)

# every include that is used is there
have, used = set(), {}
for f in (OUT / "xml").glob("*.xml"):
    t = re.sub(r"<!--.*?-->", "", f.read_text(), flags=re.S)
    have |= set(re.findall(r'<include name="([^"]+)"', t))
    for x in re.findall(r"<include(?: condition=\"[^\"]*\")?>([^<$]+)</include>", t) + re.findall(r'<include [^>]*content="([^"$]+)"', t):
        used[x] = f.name
print("missing includes:", {k: v for k, v in used.items() if k not in have})
(OUT / "media").mkdir()
if TP == "-":  # to look at it on a PC
    shutil.rmtree(OUT / "media")
    M.rename(OUT / "media")
else:
    subprocess.run([TP, "-dupecheck", "-input", M, "-output", OUT / "media/Textures.xbt"], check=True, stdout=subprocess.DEVNULL)
    shutil.rmtree(M)
print("skin.spdw:", sum(1 for f in OUT.rglob("*") if f.is_file()), "files")
