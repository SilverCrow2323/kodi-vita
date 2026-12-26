"""PyCryptodome by its other name: Crypto.Cipher.AES is Cryptodome.Cipher.AES, the same module."""
import importlib
import importlib.machinery
import sys

import Cryptodome

__path__ = []
__version__ = Cryptodome.__version__
version_info = Cryptodome.version_info


class _Alias:
    @staticmethod
    def find_spec(name, path=None, target=None):
        if name.startswith("Crypto."):
            return importlib.machinery.ModuleSpec(name, _Alias, is_package=True)

    @staticmethod
    def create_module(spec):
        module = importlib.import_module("Cryptodome" + spec.name[6:])
        spec.loader_state = module.__spec__
        return module

    @staticmethod
    def exec_module(module):
        module.__spec__ = module.__spec__.loader_state  # its own again


sys.meta_path.insert(0, _Alias)
