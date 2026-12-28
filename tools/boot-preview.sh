#!/usr/bin/env bash
# Watch the boot screen on a PC, with a made-up start: tools/boot-preview.sh out.mp4   (after art.py)
set -e; cd "$(dirname "$0")/.."; gcc -O2 -DBOOT_PREVIEW overlay/xbmc/platform/vita/BootScreen.c -lm -o /tmp/boot-preview
/tmp/boot-preview art/boot.bin | ffmpeg -v error -y -f rawvideo -pix_fmt rgb0 -s 960x544 -r 25 -i - -pix_fmt yuv420p -crf 18 "$1"
