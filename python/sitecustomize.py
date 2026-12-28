"""Adattamenti per PS Vita, caricati da Python prima di ogni addon."""
import _socket


def _no_reverse_dns(address):
    # Il DNS inverso serve solo a dare un nome estetico ai server locali e puo' bloccare per secondi.
    raise _socket.herror(1, "reverse DNS is disabled on PS Vita")


_socket.gethostbyaddr = _no_reverse_dns


# La libreria standard sta in un file zip: Python lo riapre per ogni modulo (centinaia di volte). Qui resta aperto.
import _io
import _thread
import zipimport

_open = {}
_lock = _thread.allocate_lock()
_original = zipimport._get_data


def _get_data(archive, entry):
    if entry[1] != 0:  # compresso: segue la strada normale
        return _original(archive, entry)
    with _lock:
        f = _open.get(archive)
        if f is None:
            f = _open[archive] = _io.open(archive, "rb", buffering=0)
        f.seek(entry[4])
        head = f.read(30)
        if head[:4] != b"PK\x03\x04":
            return _original(archive, entry)
        f.seek(entry[4] + 30 + int.from_bytes(head[26:28], "little") + int.from_bytes(head[28:30], "little"))
        data = f.read(entry[2])
    return data if len(data) == entry[2] else _original(archive, entry)


zipimport._get_data = _get_data


# The rest was contributed by Breezyslasher (pull request 1).
# For every module, Python asks each folder of sys.path if it has changed, 2 ms each here: with 28 of them, that was
# half of the time an add-on took to start. A folder that was looked at just now is believed for a few seconds: a
# module that it does not have is not looked for there. importlib.invalidate_caches() works as before.
import time
from importlib._bootstrap_external import FileFinder

_find_spec = FileFinder.find_spec


def _find_spec_vita(self, fullname, target=None):
    now = time.monotonic()
    if now - getattr(self, "_seen", -99) < 5 and self._path_mtime != -1:
        name = fullname.rpartition(".")[2]
        cache = self._path_cache
        if name not in cache and not any(name + suffix in cache for suffix, _ in self._loaders):
            return None
        return _find_spec(self, fullname, target)
    spec = _find_spec(self, fullname, target)
    self._seen = now
    return spec


FileFinder.find_spec = _find_spec_vita


# Add-ons have an interpreter each: what one has read from the card is kept for the others (SharedFiles.c), which
# also forgets it when something changes below "addons".
try:
    import _vitashare as _share
except ImportError:
    _share = None

if _share:
    import marshal
    import os
    from importlib._bootstrap_external import FileLoader

    _file_data = FileLoader.get_data
    _fill_cache = FileFinder._fill_cache

    def _get_data_vita(self, path):
        if not path.endswith(".pyc") or "/addons/" not in path:
            return _file_data(self, path)
        data = _share.get("F" + path)
        if data is None:
            data = _file_data(self, path)
            _share.put("F" + path, data)
        return data

    def _fill_cache_vita(self):
        if "/addons/" not in self.path:
            return _fill_cache(self)
        try:
            changed = os.stat(self.path).st_mtime
        except OSError:
            return _fill_cache(self)
        key = "L" + self.path
        known = _share.get(key)
        if known is not None:
            when, names = marshal.loads(known)
            if when == changed:
                self._path_cache = set(names)
                return None
        _fill_cache(self)
        _share.put(key, marshal.dumps((changed, list(self._path_cache))))

    FileLoader.get_data = _get_data_vita
    FileFinder._fill_cache = _fill_cache_vita


# The Vita gives files no number (st_ino is always 0), so that Python took any two files for the same one:
# shutil.copyfile() over a file that exists always failed (SameFileError). Here the names decide.
import genericpath
import os

_samestat = genericpath.samestat


def _name(path):
    device, colon, rest = os.fsdecode(path).rpartition(":")
    if not colon:
        rest = os.path.abspath(rest)
    return (device + ":" + os.path.normpath("/" + rest).lstrip("/")).lower()


def _samefile(f1, f2):
    s1, s2 = os.stat(f1), os.stat(f2)  # as before: an error if one is missing
    if s1.st_ino or s2.st_ino or isinstance(f1, int) or isinstance(f2, int):
        return _samestat(s1, s2)
    return _name(f1) == _name(f2)


def _samestat_vita(s1, s2):
    return s1 is s2 if not s1.st_ino and not s2.st_ino else _samestat(s1, s2)


genericpath.samestat = os.path.samestat = _samestat_vita
genericpath.samefile = os.path.samefile = _samefile
