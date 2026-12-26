"""PyCryptodome's Util/_raw_api.py for the Vita: its C code is in the executable, and there is no
ctypes or cffi to call it with. See _vitacffi.c."""
import struct

import _vitacffi

null_pointer = None
backend = "vita"


class c_ulonglong(tuple):
    def __new__(cls, x):
        return tuple.__new__(cls, (x,))


def c_ulong(x):
    return x


c_uint = c_size_t = c_ulong


def c_ubyte(x):
    if not 0 <= x < 256:
        raise OverflowError()
    return x


class _Buffer(bytearray):
    """What create_string_buffer gives: C code writes in it, so its size must stay."""


def create_string_buffer(init_or_size, size=None):
    if isinstance(init_or_size, bytes):
        result = _Buffer(max(len(init_or_size) + 1, size or 0))
        result[:len(init_or_size)] = init_or_size
        return result
    if size:
        raise ValueError("Size must be specified once only")
    return _Buffer(init_or_size)


def get_c_string(c_string):
    return bytes(c_string).split(b"\0", 1)[0]


def get_raw_buffer(buf):
    return bytes(buf)


def c_uint8_ptr(data):
    if isinstance(data, (bytes, bytearray, memoryview)):
        return data
    raise TypeError("Object type %s cannot be passed to C code" % type(data))


class _VoidPointer:
    def __init__(self):
        self._p = bytearray(_POINTER)

    def get(self):
        return int.from_bytes(self._p, "little")

    def address_of(self):
        return self._p


_POINTER = struct.calcsize("P")


def VoidPointer():
    return _VoidPointer()


class SmartPointer:
    """Class to hold a non-managed piece of memory"""

    def __init__(self, raw_pointer, destructor):
        self._raw_pointer = raw_pointer
        self._destructor = destructor

    def get(self):
        return self._raw_pointer

    def release(self):
        rp, self._raw_pointer = self._raw_pointer, None
        return rp

    def __del__(self):
        try:
            if self._raw_pointer is not None:
                self._destructor(self._raw_pointer)
                self._raw_pointer = None
        except AttributeError:
            pass


class _Function(int):
    """A function's address, so that one can be given to another"""

    __slots__ = ()

    def __call__(self, *args, _call=_vitacffi.call):
        return _call(self, *args)


class _Library:
    def __init__(self, name):
        self._name = name

    def __getattr__(self, function):
        result = _Function(_vitacffi.lookup(self._name, function))
        setattr(self, function, result)
        return result


def load_lib(name, cdecl):
    raise OSError("Cannot load library '%s'" % name)


def load_pycryptodome_raw_lib(name, cdecl):
    try:
        _vitacffi.lookup(name, "")
    except AttributeError:
        raise OSError("Cannot load native module '%s'" % name) from None
    return _Library(name)


def is_buffer(x):
    """Return True if object x supports the buffer interface"""
    return isinstance(x, (bytes, bytearray, memoryview))


def is_writeable_buffer(x):
    return isinstance(x, bytearray) or (isinstance(x, memoryview) and not x.readonly)
