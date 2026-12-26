"""Precompila tutto il Python del pacchetto: bytecode.py <python311.zip> <pkg> <PIL> <PyCryptodome>   (serve python3.11 sul PC)
app0: e' in sola lettura, quindi la Vita non puo' salvare i .pyc e ricompilerebbe ogni file a ogni apertura."""
import importlib.util
import marshal
import pathlib
import re
import sys
import zipfile

assert importlib.util.MAGIC_NUMBER == (3495).to_bytes(2, "little") + b"\r\n", "serve Python 3.11"
SRC, S, PIL = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])


def pyc(text, name):
    code = compile(text, name, "exec", dont_inherit=True, optimize=2)
    # flag 1 = basato su hash, senza controllo del sorgente
    return importlib.util.MAGIC_NUMBER + (1).to_bytes(4, "little") + bytes(8) + marshal.dumps(code)


# libreria standard: non compressa, cosi' non va decompressa a ogni import
SKIP = ("idlelib", "lib2to3", "tkinter", "turtledemo", "ensurepip", "pydoc_data", "msilib", "venv", "config-3.11-arm-vita-eabi")
mine = {f.stem + ".pyc": f for f in pathlib.Path("python").glob("*.py")}
with zipfile.ZipFile(SRC) as a, zipfile.ZipFile(S / "system/python/lib/python311.zip", "w", zipfile.ZIP_STORED) as b:
    def put(n, data):
        b.writestr(zipfile.ZipInfo(n, (2026, 12, 24, 0, 0, 0)), data, zipfile.ZIP_STORED)
    for i in a.infolist():
        n = i.filename
        if "__pycache__" in n or n.endswith("/") or n.split("/")[0] in SKIP or n == "turtle.pyc" or n in mine:
            continue
        put(n, a.read(n))
    for f in sorted(PIL.glob("*.py")):  # la parte C di Pillow e' dentro eboot.bin
        put("PIL/" + f.name + "c", pyc(f.read_bytes(), "./PIL/" + f.name))
    for f in sorted(pathlib.Path(sys.argv[4]).rglob("*.py")):  # come sopra, per PyCryptodome
        n = f.relative_to(sys.argv[4]).as_posix()
        put(n + "c", pyc(f.read_bytes(), "./" + n))
    for n, f in mine.items():
        put(n, pyc(f.read_bytes(), "./" + f.name))

# addon: i file di avvio restano .py (Kodi li apre per nome), i moduli diventano .pyc
done = 0
for addon in sorted((S / "addons").iterdir()):
    xml = addon / "addon.xml"
    if not xml.exists():
        continue
    start = set(re.findall(r'(?:library|start|default)="([^"]+\.py)"', xml.read_text(errors="replace")))
    start |= set(re.findall(r">([^<>]+\.py)<", xml.read_text(errors="replace")))
    for f in addon.rglob("*.py"):
        rel = f.relative_to(addon).as_posix()
        if rel in start or "/" not in rel:
            continue
        try:
            data = pyc(f.read_bytes(), f"app0:/addons/{addon.name}/{rel}")
        except SyntaxError as e:
            print("kept as source:", addon.name, rel, e)
            continue
        f.with_suffix(".pyc").write_bytes(data)
        f.unlink()
        done += 1
print("precompiled Python modules:", done)
