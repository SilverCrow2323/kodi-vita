#!/usr/bin/env bash
# Scarica in extra/ gli addon SlyGuy (Pluto TV e Samsung TV Plus) con le loro dipendenze, dal mirror ufficiale.
set -euo pipefail; cd "$(dirname "$0")"; T=$(mktemp -d); rm -rf extra; mkdir extra
git clone -q --depth 1 https://github.com/matthuisman/slyguy.addons "$T/r"
for a in slyguy.pluto.tv.provider slyguy.samsung.tv.plus script.module.slyguy slyguy.dependencies repository.slyguy; do unzip -q "$(ls "$T/r/$a"/*.zip | sort -V | tail -1)" -d extra; done
# 580 file di fusi orari usati solo da librerie che questi due addon non caricano
rm -rf extra/slyguy.dependencies/resources/modules/pytz/zoneinfo "$T"
echo "$(find extra -type f | wc -l) file"
