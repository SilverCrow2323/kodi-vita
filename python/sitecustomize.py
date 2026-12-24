"""Adattamenti per PS Vita, caricati da Python prima di ogni addon."""
import _socket


def _no_reverse_dns(address):
    # Il DNS inverso serve solo a dare un nome estetico ai server locali e puo' bloccare per secondi.
    raise _socket.herror(1, "reverse DNS is disabled on PS Vita")


_socket.gethostbyaddr = _no_reverse_dns
