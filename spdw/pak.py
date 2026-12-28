"""All the small files of the package in one, read by PackFiles.c:  pak.py pack|unpack <folder> <file>
Installing thousands of small files takes long on the Vita, and opening them, too."""
import os
import pathlib
import struct
import sys

HEAD = struct.Struct("<4sIII")  # "SPK1", entries, bytes of names, 0
ENTRY = struct.Struct("<III")  # name, position, size
FOLDER = 0xFFFFFFFF
LOOSE = ("eboot.bin", "sce_sys", "LICENSE.md")  # the system reads these by itself


def order(name):  # as Compare() does: a folder comes right before what is in it
    return name.lower().replace("/", "\x01").encode()


def pack(folder, out):
    names = {}
    for f in folder.rglob("*"):
        n = f.relative_to(folder).as_posix()
        if n.split("/")[0] not in LOOSE:
            names[n] = f
    todo = sorted(names, key=order)
    assert len({order(n) for n in todo}) == len(todo), "names that differ in upper and lower case only"
    text = b""
    at = HEAD.size + ENTRY.size * len(todo) + sum(len(n.encode()) + 1 for n in todo)
    entries, data = [], []
    for n in todo:
        f = names[n]
        if f.is_dir():
            entries.append((len(text), 0, FOLDER))
        else:
            b = f.read_bytes()
            pad = -at % (4096 if len(b) >= 65536 else 16)
            data += [bytes(pad), b]
            at += pad
            entries.append((len(text), at, len(b)))
            at += len(b)
        text += n.encode() + b"\0"
    with open(out, "wb") as o:
        o.write(HEAD.pack(b"SPK1", len(todo), len(text), 0))
        for e in entries:
            o.write(ENTRY.pack(*e))
        o.write(text)
        for d in data:
            o.write(d)
    for n in reversed(todo):
        names[n].rmdir() if names[n].is_dir() else names[n].unlink()
    print(f"packed: {len(todo)} entries, {at / 1e6:.1f} MB")


def unpack(folder, src):
    b = pathlib.Path(src).read_bytes()
    _, n, size, _ = HEAD.unpack_from(b)
    text = b[HEAD.size + n * ENTRY.size:][:size]
    for i in range(n):
        name, at, length = ENTRY.unpack_from(b, HEAD.size + i * ENTRY.size)
        f = folder / text[name:text.index(b"\0", name)].decode()
        if length == FOLDER:
            f.mkdir(parents=True, exist_ok=True)
        else:
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_bytes(b[at:at + length])
    os.remove(src)


{"pack": pack, "unpack": unpack}[sys.argv[1]](pathlib.Path(sys.argv[2]), sys.argv[3])
