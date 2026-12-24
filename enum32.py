#!/usr/bin/env python3
"""Rende a 32 bit gli enum pubblici di FFmpeg: la libreria e' compilata con -fno-short-enums,
Kodi con i formati standard VitaSDK (enum corti). Uso: enum32.py <prefix>/include"""
import re, sys, pathlib
n = 0
def fix(m):
    global n
    body = m[2].rstrip()
    clean = re.sub(r'/\*.*?\*/|//[^\n]*', '', body, flags=re.S)
    clean = re.sub(r'^\s*#.*$', '', clean, flags=re.M).strip()
    if 'FF_FORCE32_' in body or not clean:
        return m[0]
    n += 1
    return f"{m[1]}{body}{'' if clean.endswith(',') else chr(10) + ','}\n    FF_FORCE32_{TAG}_{n} = 0x7fffffff\n}}"
for d in ('libavcodec', 'libavfilter', 'libavformat', 'libavutil', 'libswresample', 'libswscale', 'libpostproc'):
    for f in sorted((pathlib.Path(sys.argv[1]) / d).glob('*.h')):
        TAG = re.sub(r'\W', '_', f'{d}_{f.stem}').upper()
        s = f.read_text()
        # le graffe dentro i commenti non devono confondere la ricerca
        hid = re.sub(r'/\*.*?\*/|//[^\n]*', lambda m: m[0].replace('{', '\x01').replace('}', '\x02'), s, flags=re.S)
        t = re.sub(r'(\benum\b(?:\s+\w+)?\s*\{)([^{}]*)\}', fix, hid).replace('\x01', '{').replace('\x02', '}')
        if t != s:
            f.write_text(t)
print(n, 'enum a 32 bit')
