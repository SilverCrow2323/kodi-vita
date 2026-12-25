"""Aggiunge al pacchetto il client IPTV interno e le skin: extras.py <pvr.iptvsimple> <pkg> <TexturePacker> <inputstream.adaptive>"""
import pathlib
import re
import shutil
import subprocess
import sys

from PIL import Image

I, S = map(pathlib.Path, sys.argv[1:3])
TP = sys.argv[3]
LANG = ("resource.language.en_gb", "resource.language.it_it")


def lang(names):
    return [x for x in names if x.startswith("resource.language.") and x not in LANG]


def manifest(name):
    m = S / "system/addon-manifest.xml"
    m.write_text(m.read_text().replace("</addons>", f'  <addon optional="true">{name}</addon>\n</addons>'))


D = S / "addons/pvr.iptvsimple"
shutil.copytree(I / "pvr.iptvsimple", D,
                ignore=lambda d, n: lang(n) + [x for x in n if x.endswith(".in") or x == "changelog.txt"])
x = (I / "pvr.iptvsimple/addon.xml.in").read_text()
x = re.sub(r"<requires>.*?</requires>", "", x, flags=re.S)
x = x.replace('library_@PLATFORM@="@LIBRARY_FILENAME@"', 'library_vita="pvr.iptvsimple.so"').replace("@PLATFORM@", "vita")
(D / "addon.xml").write_text(x)
(D / "pvr.iptvsimple.so").write_text("The code is inside eboot.bin.\n")
manifest("pvr.iptvsimple")

# InputStream Adaptive (isa.sh)
A = pathlib.Path(sys.argv[4]) / "inputstream.adaptive"
D = S / "addons/inputstream.adaptive"
shutil.copytree(A, D, ignore=lambda d, n: lang(n) + [x for x in n if x.endswith(".in") or x == "changelog.txt"])
x = (A / "addon.xml.in").read_text()
x = re.sub(r"<requires>.*?</requires>", "", x, flags=re.S)
x = x.replace('library_@PLATFORM@="@LIBRARY_FILENAME@"', 'library_vita="inputstream.adaptive.so"').replace("@PLATFORM@", "vita")
(D / "addon.xml").write_text(x)
(D / "inputstream.adaptive.so").write_text("The code is inside eboot.bin.\n")
x = (A / "resources/settings.xml.in").read_text().replace("@DECRYPTERPATH@", "special://home/cdm")
# the video is decoded in software: not more than 480p unless the user says so
for i in ("adaptivestream.res.max", "adaptivestream.res.secure.max"):
    x, n = re.subn(rf'(id="{re.escape(i)}".*?<default>)auto<', r"\g<1>480p<", x, count=1, flags=re.S)
    assert n == 1, i
assert "@" not in x, "settings.xml.in has a name not filled in"
(D / "resources/settings.xml").write_text(x)
manifest("inputstream.adaptive")

skins = pathlib.Path("skins")
for a in sorted(skins.iterdir()) if skins.exists() else []:
    skin = a.name.startswith("skin.")
    D = S / "addons" / a.name

    def ig(d, n):
        out = lang(n) + [x for x in n if x.startswith("screenshot-") or x == "changelog.txt"]
        return out + ["media", "themes"] if skin and pathlib.Path(d) == a else out

    shutil.copytree(a, D, ignore=ig)
    if skin:
        x = (D / "addon.xml").read_text()
        x = re.sub(r"\s*<screenshot>.*?</screenshot>", "", x)
        # non indispensabili: la skin funziona anche senza
        x = re.sub(r'(<import addon="(?:script\.image\.resource\.select|resource\.images\.weatherfanart\.single)"[^>]*?)\s*/>',
                   r'\1 optional="true"/>', x)
        (D / "addon.xml").write_text(x)
        (D / "media").mkdir()
        packs = [(a / "media", "Textures")]
        if (a / "themes").exists():
            packs += [(t, t.name) for t in sorted((a / "themes").iterdir()) if t.is_dir()]
        for src, name in packs:
            subprocess.run([TP, "-dupecheck", "-input", src, "-output", D / "media" / (name + ".xbt")],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for j in [*D.glob("backgrounds/*.jpg"), *D.glob("extras/backgrounds/*.jpg")]:
            im = Image.open(j).convert("RGB")  # lo schermo e' 960x544
            im.thumbnail((960, 544), Image.LANCZOS)
            im.save(j, quality=88)
    manifest(a.name)
