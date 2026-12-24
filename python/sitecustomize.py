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
