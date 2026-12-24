#!/usr/bin/env python3
"""Compila sources.txt a gruppi (unity build); se un gruppo ha conflitti lo divide a meta'.
Uso: ubuild.py K=<kodi> P=<prefix> G=<gen> [-jN]. Riprende da dove era arrivato."""
import subprocess, sys, os, hashlib, json, itertools, threading, queue, pathlib, shlex
here = pathlib.Path(__file__).resolve().parent
args = [a for a in sys.argv[1:] if '=' in a]
jobs = next((int(a[2:]) for a in sys.argv if a.startswith('-j')), os.cpu_count())
K = next(a[2:] for a in args if a.startswith('K='))
common = subprocess.run(['make', '-s', '-f', 'build.mk', '-f', '-', 'pf', *args], cwd=here, text=True, capture_output=True,
                        input="pf:\n\t@echo '$(COMMON)'\n").stdout.strip()
common = [x for x in shlex.split(common) if x not in ('-MMD', '-fmax-errors=5')]
common = [x if not x.startswith('-DFFMPEG_VER_SHA') else '-DFFMPEG_VER_SHA="6.0.1"' for x in common]
O = here / 'obj'; U = O / 'u'; U.mkdir(parents=True, exist_ok=True)
for lv in ('O2', 'Os'):
    subprocess.run(['make', '-s', '-f', 'build.mk', *args, f'{O}/pch-{lv}/pch.h.gch'], cwd=here, check=True)
state_f = O / 'state.json'; state = json.loads(state_f.read_text()) if state_f.exists() else {}
FAST = ('xbmc/cores/', 'xbmc/guilib/', 'xbmc/rendering/', 'xbmc/utils/', 'xbmc/threads/', 'xbmc/interfaces/info/', 'xbmc/GUIInfoManager', 'xbmc/dbwrappers/', 'xbmc/platform/posix/threads/')
srcs = [l.strip() for l in (here / 'sources.txt').read_text().splitlines() if l.strip()]
done = {f for v in state.values() for f in v}
q = queue.LifoQueue(); lock = threading.Lock(); failed = {}; left = [0]
todo = [s for s in srcs if s not in done]
groups = []
for d, it in itertools.groupby([s for s in todo if s.endswith('.cpp')], os.path.dirname):
    it = list(it); groups += [it[i:i + 10] for i in range(0, len(it), 10)]
groups += [[s] for s in todo if not s.endswith('.cpp')]
def comp(g):
    name = hashlib.md5('\n'.join(g).encode()).hexdigest()[:12]
    out = U / f'{name}.o'
    lv = 'O2' if g[0].startswith(FAST) else 'Os'
    if g[0].endswith('.c'):
        cmd = ['arm-vita-eabi-gcc', '-std=gnu11', '-' + lv, '-include', f'{here}/compat/vita_port.h', *common, '-c', f'{K}/{g[0]}']
    else:
        if len(g) == 1: src = f'{K}/{g[0]}'
        else:
            src = U / f'{name}.cpp'; src.write_text(''.join(f'#include "{K}/{s}"\n#undef quad\n' for s in g))
        cmd = ['arm-vita-eabi-g++', '-std=gnu++17', '-' + lv, '-include', f'{O}/pch-{lv}/pch.h', *common, '-fmax-errors=%d' % (1 if len(g) > 1 else 5), '-c', str(src)]
    r = subprocess.run(cmd + ['-o', str(out)], capture_output=True, text=True)
    return r.returncode == 0, name, r.stderr
def work():
    while True:
        g = q.get()
        if g is None: return
        ok, name, err = comp(g)
        with lock:
            if ok:
                state[name] = g; state_f.write_text(json.dumps(state))
                print(f'OK {len(g):2d} {g[0]}', flush=True)
            elif len(g) > 1:
                m = len(g) // 2; q.put(g[:m]); q.put(g[m:]); left[0] += 2
            else:
                failed[g[0]] = err; (O / 'errors.json').write_text(json.dumps(failed)); print('ERRORE', g[0], flush=True)
            left[0] -= 1
            if left[0] == 0:
                for _ in range(jobs): q.put(None)
left[0] = len(groups)
for g in reversed(groups): q.put(g)
if groups:
    T = [threading.Thread(target=work) for _ in range(jobs)]; [t.start() for t in T]; [t.join() for t in T]
print('FINE', len({f for v in state.values() for f in v}), 'ok,', len(failed), 'errori', flush=True)
