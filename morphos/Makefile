# OpenCMR2 for MorphOS, cross-built with GCC:
#   make -f morphos/Makefile [B=build dir] [stage_probe] [opencmr2]
-include morphos/local.mk
GG ?= $(error set GG to the ppc-morphos toolchain root, e.g. in morphos/local.mk)
SDL3 ?= $(error set SDL3 to the MorphOS SDL3 SDK directory, e.g. in morphos/local.mk)
B ?= build/mos

CC = $(GG)/bin/ppc-morphos-gcc
CXX = $(GG)/bin/ppc-morphos-g++
AR = $(GG)/bin/ppc-morphos-ar
STRIP = $(GG)/bin/ppc-morphos-strip

CPU ?= 750
TUNE ?= 7450
ARCH = -noixemul -mcpu=$(CPU) -mtune=$(TUNE)
SEM = -fwrapv -fno-strict-aliasing -fsigned-char -ffp-contract=off
INC = -Igame -Isrc -Isrc/port/compat -Ithird_party/stb -Ithird_party/potrace -I$(B)/gen -I$(SDL3)/include
CFLAGS = $(ARCH) -O2 $(SEM) $(INC) -std=gnu99
CXXFLAGS = $(ARCH) -O2 $(SEM) $(INC) -std=gnu++17
GAMEFLAGS = -include src/port/types.h -include src/port/msvcrt.h -fms-extensions -fpermissive -Wno-narrowing \
	-D__fastcall= -D__thiscall= -D__forceinline=inline -w

QIFIST = Race StageUI TimingUtils Frontend FrontendScreens Game GameInfo Graphics Sprite Car Sound \
	CarPhysics HudDash CarEffects TrackCollision RallyData Mesh Sector StageTiming StageObjects \
	SceneNode FixedPoint RallyTiming NetRace
ZLIB_C = $(filter-out game/ZlibZutil.cpp,$(wildcard game/Zlib*.cpp))
GAME = $(filter-out $(ZLIB_C),$(wildcard game/*.cpp))

PLATFORM = src/platform/sys.cpp src/platform/keys.cpp src/platform/msvcrt.cpp src/port/disk.cpp src/port/disk_order.cpp \
	src/port/replay_disk.cpp src/diagnostics/observer.cpp src/diagnostics/timing.cpp \
	src/render/gfx_core.cpp src/render/gfx_tinygl.cpp src/render/outline_font.cpp src/render/distance_field.cpp \
	src/render/vector_sprite.cpp src/audio/audio_sdl.cpp src/input/input_sdl.cpp src/video/movie.cpp \
	src/video/bink_decoder.cpp morphos/stubs.cpp morphos/shell.cpp
POTRACE = $(addprefix third_party/potrace/,curve.c trace.c decompose.c potracelib.c)

OBJ = $(GAME:%.cpp=$(B)/%.o) $(ZLIB_C:%.cpp=$(B)/%.o) $(PLATFORM:%.cpp=$(B)/%.o) $(POTRACE:%.c=$(B)/%.o)
LIBS = $(B)/libopencmr2.a $(SDL3)/lib/libSDL3.a -lGL -lpthread -lm

all: $(B)/stage_probe $(B)/opencmr2 $(B)/math_tables $(B)/gfx_smoke

$(B)/libopencmr2.a: $(OBJ)
	rm -f $@
	$(AR) rcs $@ $^

$(B)/stage_probe: $(B)/tests/stage_probe.o $(B)/libopencmr2.a
	$(CXX) $(ARCH) -o $@ $< $(LIBS)

$(B)/gfx_smoke: $(B)/morphos/gfx_smoke.o $(B)/libopencmr2.a
	$(CXX) $(ARCH) -o $@ $< $(LIBS)

$(B)/math_tables: $(B)/tests/math_tables.o $(B)/libopencmr2.a
	$(CXX) $(ARCH) -o $@ $< $(LIBS)

$(B)/opencmr2: $(B)/src/platform/main.o $(B)/libopencmr2.a
	$(CXX) $(ARCH) -o $@ $(filter %.o,$^) $(LIBS)

$(B)/gen/fonts_embedded.h: cmake/embed_spirv.cmake third_party/tex-gyre-heros/texgyreheros-regular.otf third_party/tex-gyre-heros/texgyreheros-bold.otf
	@mkdir -p $(@D)
	cmake -DOUTPUT=$@ "-DINPUTS=third_party/tex-gyre-heros/texgyreheros-regular.otf|third_party/tex-gyre-heros/texgyreheros-bold.otf" -P cmake/embed_spirv.cmake
$(B)/gen/opencmr2_icon.h: cmake/embed_spirv.cmake res/opencmr2_icon.bmp res/opencmr2_256.png
	@mkdir -p $(@D)
	cmake -DOUTPUT=$@ "-DINPUTS=res/opencmr2_icon.bmp|res/opencmr2_256.png" -P cmake/embed_spirv.cmake

$(B)/src/render/outline_font.o: $(B)/gen/fonts_embedded.h
$(B)/src/platform/sys.o: $(B)/gen/opencmr2_icon.h
$(QIFIST:%=$(B)/game/%.o): GAMEFLAGS += -DCMR2_QIFIST
HOT_GAME = CarPhysics TrackCollision Mesh Graphics Sector
$(HOT_GAME:%=$(B)/game/%.o): CXXFLAGS += -O3 -fno-math-errno
$(ZLIB_C:%.cpp=$(B)/%.o): CFLAGS += -O3 -fno-math-errno
$(B)/src/render/gfx_core.o: CXXFLAGS += -DOPENCMR2_RENDERER_GL -O3 -fno-math-errno -ffp-contract=fast
$(B)/src/render/gfx_tinygl.o: CXXFLAGS += -O3 -fno-math-errno -ffp-contract=fast
$(B)/src/video/bink_decoder.o: CXXFLAGS += -O3 -fno-math-errno -ffp-contract=fast
$(B)/src/audio/audio_sdl.o: CXXFLAGS += -O3 -fno-math-errno -ffp-contract=fast
$(B)/src/port/disk_order.o: CXXFLAGS += -O3 -fno-math-errno -ffp-contract=fast

$(B)/game/%.o: game/%.cpp
	@mkdir -p $(@D)
	$(if $(filter $<,$(ZLIB_C)),$(CC) -x c $(CFLAGS),$(CXX) $(CXXFLAGS)) $(GAMEFLAGS) -MMD -c -o $@ $<
$(B)/%.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -MMD -c -o $@ $<
$(B)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DVERSION=\"1.16\" -DHAVE_INTTYPES_H=1 -MMD -c -o $@ $<

STRIPPED ?= $(B)/opencmr2.stripped
strip: $(B)/opencmr2
	$(STRIP) -o "$(STRIPPED)" $<

check:
	$(CXX) $(CXXFLAGS) $(GAMEFLAGS) -fsyntax-only morphos/bitfield_check.cpp

ENTRY_OBJ = $(addprefix $(B)/,src/platform/main.o tests/math_tables.o tests/stage_probe.o morphos/gfx_smoke.o)
$(OBJ) $(ENTRY_OBJ): morphos/Makefile

-include $(OBJ:.o=.d) $(ENTRY_OBJ:.o=.d)

.PHONY: all check strip
