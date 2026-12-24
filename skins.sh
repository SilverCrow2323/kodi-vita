#!/usr/bin/env bash
# Scarica in skins/ le skin scelte per la Vita (repository ufficiali Kodi) e gli script che usa Quartz
set -e; cd "$(dirname "$0")"; rm -rf skins; mkdir skins; U=https://codeload.github.com/xbmc
curl -fsSL $U/repo-skins/tar.gz/refs/heads/omega | tar xz -C skins --strip-components=1 --wildcards '*/skin.confluence/*' '*/skin.quartz/*'
curl -fsSL $U/repo-scripts/tar.gz/refs/heads/matrix | tar xz -C skins --strip-components=1 --wildcards '*/script.favourites/*' '*/script.image.resource.select/*'
ls skins
