#!/usr/bin/env bash
# Crea Kodi_SPDW.vpk : package.sh <kodi> <prefix> <TexturePacker>
# PUBLIC=1 : versione da distribuire, senza add-on SlyGuy, playlist personale e logo di Kodi
set -euo pipefail; K=$1; P=$2; TP=$3; PILLOW_SRC=${PILLOW_SRC:-$K/../src/pillow}; cd "$(dirname "$0")"; S=pkg; rm -rf $S; mkdir -p $S/addons $S/system/python/lib $S/media $S/userdata
arm-vita-eabi-strip -g kodi.elf -o obj/kodi.s.elf; vita-elf-create obj/kodi.s.elf obj/kodi.velf >/dev/null; vita-make-fself -c obj/kodi.velf obj/eboot.bin
python3 - "$K" $S <<'E'
import sys,shutil,pathlib,re
K,S=map(pathlib.Path,sys.argv[1:]);keep={'resource.language.en_gb','resource.language.it_it'}
drop={'service.xbmc.versioncheck','webinterface.default','metadata.demo.movies','metadata.demo.tv'}
for a in sorted((K/'addons').iterdir()):
    if a.name in drop or not a.is_dir(): continue
    def ig(d,n):
        d=pathlib.Path(d);out=set()
        for x in n:
            if d.name=='language' and x not in keep and x.startswith('resource.language.'): out.add(x)
            if x in('CMakeLists.txt','changelog.txt') or x.endswith(('.in','.md')): out.add(x)
            if a.name=='skin.estuary' and d==a and x in('media','themes'): out.add(x)
        return out
    shutil.copytree(a,S/'addons'/a.name,ignore=ig)
v=dict(re.findall(r'#define (ADDON_\w+_VERSION_\w+)\s+"([\d.]+)"',(K/'xbmc/addons/kodi-dev-kit/include/kodi/versions.h').read_text()))
v['APP_ADDON_API']=re.search(r'ADDON_API (\S+)',(K/'version.txt').read_text())[1]
v['JSONRPC_VERSION']=re.search(r'JSONRPC_VERSION (\S+)',(K/'xbmc/interfaces/json-rpc/schema/version.txt').read_text())[1]
for f in (K/'addons').rglob('*.xml.in'):  # schede che la build ufficiale genera da modello
    (S/f.relative_to(K)).with_suffix('').write_text(re.sub(r'@(\w+)@',lambda m:v[m[1]],f.read_text()))
for x in ('certs','keymaps','library','settings','addon-manifest.xml','colors.xml','dialogcolors.xml','peripherals.xml','playercorefactory.xml'):
    s=K/'system'/x;(shutil.copytree if s.is_dir() else shutil.copy)(s,S/'system'/x)
(S/'system/shaders').mkdir();shutil.copytree(K/'system/shaders/GLES',S/'system/shaders/GLES')
(S/'system/keyboardlayouts').mkdir()
for l in('english','italian'):shutil.copy(K/f'system/keyboardlayouts/{l}.xml',S/'system/keyboardlayouts')
m=S/'system/addon-manifest.xml';t=m.read_text();t=re.sub(r'\s*<addon[^>]*>(webinterface\.default|service\.xbmc\.versioncheck)</addon>','',t);m.write_text(t)
shutil.copytree(K/'media/Fonts',S/'media/Fonts')
for f in('media/icon256x256.png','media/vendor_logo.png'):
    if (K/f).exists():shutil.copy(K/f,S/'media')
shutil.copy(K/'userdata/RssFeeds.xml',S/'userdata')
shutil.copytree(K/'LICENSES',S/'LICENSES');shutil.copy(K/'LICENSE.md',S)
(S/'system/advancedsettings.xml').write_text('''<advancedsettings version="1.0">
  <loglevel>0</loglevel>
  <!-- la GPU della Vita non conserva i fotogrammi precedenti: ridisegna tutto quando cambia qualcosa -->
  <gui><algorithmdirtyregions>1</algorithmdirtyregions></gui>
  <imageres>540</imageres>
  <fanartres>544</fanartres>
  <splash>true</splash>
  <network>
    <catrustfile>special://xbmc/system/certs/cacert.pem</catrustfile>
    <!-- some add-ons serve the stream themselves, and Python here can take over 20 s (the default) to answer -->
    <curlclienttimeout>120</curlclienttimeout>
    <curllowspeedtime>120</curllowspeedtime>
  </network>
</advancedsettings>
''')
for p in S.rglob('__pycache__'):shutil.rmtree(p)
E
mkdir -p $S/addons/skin.estuary/media
# avvio, LiveArea e finestra del menu SELECT
python3 art.py "$K" ${PUBLIC:+public}; [ -z "${PUBLIC:-}" ] || { cp art/symbol.png $S/media/icon256x256.png; rm -f $S/media/vendor_logo.png; }; cp art/{splash.jpg,boot.bin} $S/media/; cp spdw/shaders/vita_yuv.* $S/system/shaders/GLES/2.0/
python3 spdw/tweaks.py spdw/tweaks/Tweaks.xml; cp -r spdw/tweaks $S/media/
# addon di terze parti scaricati da addons.sh, attivi dal primo avvio
if [ -z "${PUBLIC:-}" ] && [ -d extra ]; then cp -r extra/. $S/addons/; for a in extra/*/; do a=$(basename "$a"); sed -i "s#</addons>#  <addon optional=\"true\">$a</addon>\n</addons>#" $S/system/addon-manifest.xml; done; fi
"$TP" -dupecheck -input "$K/addons/skin.estuary/media" -output $S/addons/skin.estuary/media/Textures.xbt >/dev/null
for t in "$K"/addons/skin.estuary/themes/*; do "$TP" -dupecheck -input "$t" -output "$S/addons/skin.estuary/media/$(basename "$t").xbt" >/dev/null; done
# client IPTV interno, skin e aspetto SPDW
mkdir -p $S/system/spdw; cp spdw/iptv-1.xml spdw/guisettings.xml spdw/inputstreamhelper.xml spdw/prepare.py $S/system/spdw/; sed -i "s/NotoMono-Regular.ttf/NotoSans-Regular.ttf/" $S/addons/skin.estuary/xml/Font.xml; [ -n "${PUBLIC:-}" ] || [ ! -f spdw/iptv-local.xml ] || cp spdw/iptv-local.xml $S/system/spdw/iptv-1.xml; cp spdw/SPDW.xml $S/addons/skin.estuary/colors/
python3 spdw/skin.py "$K" $S/addons/skin.spdw "$TP"; mkdir -p $S/addons/repository.spdw.slyguy; cp spdw/repository.slyguy.xml $S/addons/repository.spdw.slyguy/addon.xml; sed -i "s#</addons>#  <addon>skin.spdw</addon>\n</addons>#" $S/system/addon-manifest.xml
python3 spdw/extras.py "${IPTV_SRC:-$K/../iptvs}" $S
PYTHONDONTWRITEBYTECODE=1 python3.11 spdw/bytecode.py "$P/lib/python311.zip" $S "$PILLOW_SRC/src/PIL" "$P/lib/pycrypto"
vita-mksfoex -s TITLE_ID=SPDWKODI1 -s APP_VER=00.16 -d ATTRIBUTE2=12 "Kodi on Vita" obj/param.sfo
# meno peso, poi un file solo: installare migliaia di file piccoli e' lentissimo
python3 spdw/lighten.py $S; python3 spdw/pak.py pack $S obj/data.pak; mv obj/data.pak $S/
A=(); while IFS= read -r f; do A+=(-a "$S/$f=$f"); done < <(cd $S; find . -type f -printf '%P\n' | sort)
for f in icon0 pic0; do A+=(-a "art/$f.png=sce_sys/$f.png"); done; for f in bg startup; do A+=(-a "art/$f.png=sce_sys/livearea/contents/$f.png"); done
A+=(-a "art/template.xml=sce_sys/livearea/contents/template.xml")
rm -f Kodi_SPDW.vpk; vita-pack-vpk -s obj/param.sfo -b obj/eboot.bin "${A[@]}" Kodi_SPDW.vpk
echo "file: $(unzip -Z1 Kodi_SPDW.vpk | wc -l), $(du -h Kodi_SPDW.vpk | cut -f1)"
