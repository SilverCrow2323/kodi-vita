"""Compiles the Python files of the installed add-ons, so that they open faster.  prepare.py <data folder>
Runs at start-up. Progress: temp/prepare.progress (done|total|add-on). Done add-ons are kept in prepared.json."""
import importlib.util
import json
import os
import py_compile
import sys
import time

HOME = sys.argv[1]
PROGRESS = HOME + "/temp/prepare.progress"
STATE = HOME + "/prepared.json"
LIMIT = 120  # seconds: whatever is left continues at the next start


def report(done, total, name):
    with open(PROGRESS, "w") as f:
        f.write("%d|%d|%s" % (done, total, name))


def slyguy():
    """SlyGuy's add-ons send every piece of a video through a small web server of their own, in Python. Pluto TV and
    Samsung TV Plus do not need it here, and it is the slowest part of all. This is their own option "Proxy": it is
    turned off once, and the user can turn it on again."""
    name = "script.module.slyguy"
    done = HOME + "/userdata/addon_data/%s/spdw-proxy.txt" % name
    if os.path.exists(done) or not any(os.path.isdir(p + name) for p in ("app0:/addons/", HOME + "/addons/")):
        return
    import sqlite3
    os.makedirs(os.path.dirname(done), exist_ok=True)
    db = sqlite3.connect(os.path.dirname(done) + "/settings.db", timeout=5)
    db.execute('CREATE TABLE IF NOT EXISTS "settings" ("addon_id" VARCHAR(255) NOT NULL, "key" VARCHAR(255) NOT NULL, '
               '"value" TEXT NOT NULL, PRIMARY KEY ("addon_id", "key"))')
    db.execute('INSERT OR REPLACE INTO "settings" VALUES (?, ?, ?)', (name, "proxy_enabled", "false"))
    db.commit()
    db.close()
    with open(done, "w") as f:
        f.write("The proxy was turned off once by Kodi on Vita.\n")


def main():
    try:
        slyguy()
    except Exception as e:
        print("slyguy: %r" % (e,), file=sys.stderr)
    try:
        with open(STATE) as f:
            state = json.load(f)
    except Exception:
        state = {}
    todo = []
    # the second is for add-ons with folders too deep for the first: see DeepAddons.h
    found = [(base, name) for base in (HOME + "/addons", "ux0:kodi-addons") if os.path.isdir(base)
             for name in sorted(os.listdir(base)) if not name.startswith(".")]
    for base, name in found:
        try:
            st = os.stat("%s/%s/addon.xml" % (base, name))
        except OSError:
            continue
        key = "%d-%d" % (st.st_mtime, st.st_size)
        if state.get(name) == key:
            continue
        files = []
        for folder, dirs, names in os.walk("%s/%s" % (base, name)):
            dirs[:] = [d for d in dirs if d not in ("__pycache__", "tests", "test", ".git")]
            files += [folder + "/" + n for n in names if n.endswith(".py")]
        todo.append((name, key, files))
    total = sum(len(t[2]) for t in todo)
    done = made = failed = 0
    start = shown = time.time()
    for name, key, files in todo:
        for path in files:
            done += 1
            if time.time() - shown > 0.4:
                shown = time.time()
                report(done, total, name)
            if time.time() - start > LIMIT or os.path.exists(HOME + "/temp/prepare.stop"):
                return report(total, total, "stopped, %d of %d files" % (done, total))
            try:
                if os.path.getmtime(importlib.util.cache_from_source(path)) >= os.path.getmtime(path):
                    continue
            except OSError:
                pass
            try:
                py_compile.compile(path, doraise=True)
                made += 1
            except Exception:  # files for other Python versions: the add-on may never use them
                failed += 1
        state[name] = key
        with open(STATE, "w") as f:
            json.dump(state, f)
    report(total, total, "%d files compiled, %d skipped" % (made, failed))


try:
    main()
except BaseException as e:
    report(0, 0, "error: %r" % (e,))
