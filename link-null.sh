#!/usr/bin/env bash
# Collega gli oggetti: link.sh <prefix> ; produce kodi.elf
set -u; P=$1; cd "$(dirname "$0")"
python3 - > obj/list.rsp <<'E'
import json,glob
print('\n'.join([f'obj/u/{n}.o' for n in json.load(open('obj/state.json'))]+sorted(glob.glob('obj/overlay/**/*.o',recursive=True)+glob.glob('obj/gen/**/*.o',recursive=True))))
E
S="SceGxm SceDisplay SceCtrl SceTouch SceCommonDialog SceAppMgr SceAppUtil SceSysmodule SceKernelDmacMgr SceKernelModulemgr SceLibKernel SceIofilemgr SceSysmem SceKernelThreadMgr SceAudio ScePower SceNet SceNetCtl SceRtc SceProcessmgr SceVshBridge SceMotion"
L=""; for s in $S; do [ -e "$VITASDK/arm-vita-eabi/lib/lib${s}_stub.a" ] && L="$L -l${s}_stub"; done
# lascia sempre spazio tra codice e dati: vita-elf-create ci scrive le tabelle Sony (circa 4 KB)
arm-vita-eabi-ld --verbose | awk '/^=====/{n++;next} n==1' | sed 's/^  \. = DATA_SEGMENT_ALIGN/  . = . + 0x4000;\n&/' > obj/vita.ld; grep -q 0x4000 obj/vita.ld || { echo "script del linker non riconosciuto"; exit 1; }
mkdir -p obj; arm-vita-eabi-gcc -O2 -w -c tools/nullgl.c -o obj/nullgl.o
arm-vita-eabi-g++ -T obj/vita.ld -Wl,-q -Wl,--gc-sections -Wl,--wrap=connect -Wl,--wrap=X509_STORE_load_locations -Wl,--wrap=glIsTexture -Wl,--wrap=pthread_condattr_setclock -Wl,--wrap=pte_osTlsAlloc -Wl,--wrap=pte_osTlsGetValue -Wl,--wrap=pte_osTlsSetValue -Wl,--wrap=pthread_mutex_lock -Wl,--wrap=pthread_mutex_trylock -Wl,--wrap=pthread_mutex_timedlock -Wl,--wrap=pthread_mutex_unlock -Wl,--wrap=pte_osSemaphoreCreate -Wl,--wrap=pte_osSemaphoreDelete -Wl,--wrap=pte_osSemaphorePost -Wl,--wrap=pte_osSemaphorePend -Wl,--wrap=pte_osSemaphoreCancellablePend -Wl,--wrap=sceKernelCreateSema -Wl,--wrap=sceKernelDeleteSema -Wl,--wrap=sceKernelCreateMutex -Wl,--wrap=sceKernelDeleteMutex -Wl,--wrap=sceKernelCreateThread -Wl,--wrap=sceKernelDeleteThread -Wl,--wrap=sceKernelExitDeleteThread -Wl,--wrap=sceKernelCreateEventFlag -Wl,--wrap=sceKernelDeleteEventFlag -Wl,--wrap=pthread_mutex_destroy -Wl,--wrap=exit -Wl,--wrap=abort -Wl,-Map=obj/kodin.map -o kodi-null.elf @obj/list.rsp -L"$P/lib" -L"$VITASDK/arm-vita-eabi/lib" -Wl,--start-group -lz \
 -liptvsimple "$P/lib/libisa.o" -lpymods -lpillow -lpycrypto -lpython3.11 -lass -lharfbuzz -lfribidi -lfreetype -lavfilter -lavformat -lavcodec -lpostproc -lswscale -lswresample -lavutil -lcurl -lssl -lcrypto -ltag -lspdlog -lfmt -ltinyxml2 -ltinyxml -lsqlite3 -lpcre -lpcrecpp -lfstrcmp -llzo2 -lexpat -lxml2 -llzma -lbz2 -lzstd -lpng16 -lturbojpeg -ljpeg -lmpdec -lz \
 obj/nullgl.o -ltaihen_stub -lkubridge_stub_weak -lmathneon $L -lstdc++ -Wl,--whole-archive -lpthread -Wl,--no-whole-archive -lm -lc -lgcc -Wl,--end-group > obj/linkn.log 2>&1
R=$?; grep -oE "undefined reference to .*" obj/linkn.log | sort | uniq -c | sort -rn > obj/undefn.txt; echo "link $R, simboli mancanti: $(wc -l < obj/undefn.txt)"; exit $R
