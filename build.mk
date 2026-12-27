# Compilazione completa:  make -k -j2 -f build.mk objs
K?=$(CURDIR)/work/src/xbmc
P?=$(CURDIR)/work/prefix
G?=$(CURDIR)/gen
O?=$(CURDIR)/obj
CXX=arm-vita-eabi-g++
CC=arm-vita-eabi-gcc
DEF=-DTARGET_POSIX -DTARGET_VITA -D__vita__ -D_GNU_SOURCE -D__STDC_CONSTANT_MACROS -D__STDC_FORMAT_MACROS -D__STDC_LIMIT_MACROS -DHAS_GLES=2 -DHAS_PYTHON -DTIXML_USE_STL -DHAVE_NEW_CROSSGUID -DSPDLOG_FMT_EXTERNAL -DSPDLOG_COMPILED_LIB -DSPDLOG_NO_THREAD_ID -DFFMPEG_VER_SHA=\"6.0.1\" -DTAGLIB_STATIC -DCURL_STATICLIB -DPCRE_STATIC -DBUILD_KODI_ADDON_NO -DNDEBUG
INC=-I$(CURDIR)/overlay/xbmc -I$(CURDIR)/overlay -I$(CURDIR)/compat -I$K -I$K/xbmc -I$K/lib -I$K/xbmc/contrib -I$K/xbmc/platform/posix -I$K/xbmc/addons/kodi-dev-kit/include -I$K/xbmc/cores/VideoPlayer -I$K/tools/depends/native/TexturePacker/src -I$G -I$K/xbmc/interfaces/python -I$P/include -I$P/include/freetype2 -I$P/include/fribidi -I$P/include/harfbuzz -I$P/include/python3.11 -I$P/include/taglib
COMMON=-w -mtune=cortex-a9 -mfpu=neon -ffunction-sections -fdata-sections -fmax-errors=5 -MMD $(DEF) $(INC)
SRCS=$(shell cat sources.txt)
FAST=$(filter xbmc/cores/% xbmc/guilib/% xbmc/rendering/% xbmc/utils/%,$(SRCS))
OV=$(shell find overlay -name "*.cpp" -o -name "*.c")
GEN=$(wildcard $G/swig/*.cpp) $G/CompileInfo.cpp
OBJS=$(patsubst %,$O/%.o,$(OV)) $(patsubst $G/%,$O/gen/%.o,$(GEN))
$(patsubst %,$O/%.o,$(FAST)): OPT=-O2
OPT?=-Os
define cc
@mkdir -p $(@D); if $(1) $(COMMON) -c $< -o $@ 2> $@.err; then rm -f $@.err; else echo "ERRORE $<"; exit 1; fi
endef
objs: $(OBJS)
# it comes with the precompiled header, so the .d files do not name it
$(OBJS): compat/vita_port.h
# header precompilati: uno per livello di ottimizzazione
$O/pch-O2/pch.h.gch $O/pch-Os/pch.h.gch: compat/pch.h compat/vita_port.h
	@mkdir -p $(@D); cp compat/pch.h $(@D)/pch.h; $(CXX) -std=gnu++17 $(patsubst pch%,%,$(notdir $(@D))) $(COMMON) -MF $(@D)/pch.d -x c++-header $(@D)/pch.h -o $@
$(filter %.cpp.o,$(OBJS)): | $O/pch-O2/pch.h.gch $O/pch-Os/pch.h.gch
$O/overlay/%.cpp.o: overlay/%.cpp ; $(call cc,$(CXX) -std=gnu++17 $(OPT) -include $O/pch$(OPT)/pch.h)
$O/overlay/%.c.o: overlay/%.c ; $(call cc,$(CC) -std=gnu11 $(OPT) -include $(CURDIR)/compat/vita_port.h)
$O/gen/%.cpp.o: $G/%.cpp ; $(call cc,$(CXX) -std=gnu++17 $(OPT) -include $O/pch$(OPT)/pch.h)
$O/xbmc/%.cpp.o: $K/xbmc/%.cpp ; $(call cc,$(CXX) -std=gnu++17 $(OPT) -include $O/pch$(OPT)/pch.h)
$O/xbmc/%.c.o: $K/xbmc/%.c ; $(call cc,$(CC) -std=gnu11 $(OPT) -include $(CURDIR)/compat/vita_port.h)
-include $(shell find $O -name '*.d' 2>/dev/null)
