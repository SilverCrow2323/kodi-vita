"""La Vita non puo' avviare altri programmi: il modulo esiste solo per far caricare subprocess e asyncio."""
import os

def _unavailable(*args, **kwargs):
    raise OSError(38, "starting processes is not possible on PS Vita")

fork_exec = cloexec_pipe = _unavailable
for _n in ("pipe", "waitpid", "waitstatus_to_exitcode", "WIFSTOPPED", "WSTOPSIG"):
    if not hasattr(os, _n):
        setattr(os, _n, _unavailable)
if not hasattr(os, "WNOHANG"):
    os.WNOHANG = 1
