"""Aggiunge al pacchetto il client IPTV interno: extras.py <pvr.iptvsimple> <pkg>"""
import pathlib
import re
import shutil
import sys

I, S = map(pathlib.Path, sys.argv[1:3])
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
