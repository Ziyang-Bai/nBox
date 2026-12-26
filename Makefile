CFLAGS = -Os -Wall -Wextra -marm -ffunction-sections -fdata-sections
.DEFAULT_GOAL := nBOX.tns
.DELETE_ON_ERROR:

FRONTEND := main.o input.o video.o menu.o settings.o drives.o keys.o
SDK := $(shell nspire-tools path)
SDL_INCLUDE := $(if $(NSDL),$(NSDL)/include,$(SDK)/include/SDL)
ifneq ($(NSDL),)
SDL_LIB := $(NSDL)/libSDL.a
SDL_LDFLAGS := -L$(NSDL)
endif

# DOSBox-X 2026.12.01, joncampbell123/dosbox-x@9a9f97e98453ffc8fa5f270ad6a30b57c6f0a4fc
DBX := vendor/dosbox-x
DBX_DIRS := gui ints fpu debug monitor output misc hardware hardware/mame hardware/parport \
	hardware/reSID hardware/serialport dos cpu shell aviwriter builtin libs/gui_tk \
	libs/zmbv libs/passthroughio libs/decoders/internal
DBX_MANIFESTS := $(addprefix $(DBX)/src/,$(addsuffix /Makefile.am,$(DBX_DIRS)))
# Read the unconditional source lists from the pinned Automake manifests.
DBX_SRC := dosbox.cpp $(shell awk '{sub(/\r$$/,"")} FNR==1 {dir=FILENAME; sub("^.*/src/","",dir); sub("Makefile.am$$","",dir)} \
	/^lib.*_a_SOURCES =/ {sources=1} sources {for(i=1;i<=NF;i++) if ($$i~/\.(cpp|c)$$/) print dir $$i; \
	sources=($$NF=="\\")}' $(DBX_MANIFESTS)) cpu/core_full.cpp cpu/core_simple.cpp
DBX_SRC := $(filter-out misc/localpipe.cpp misc/iconvpp.cpp hardware/opl2board/% hardware/opl3duoboard/% \
	hardware/RetroWaveLib/% dos/cdrom_ioctl_% dos/cdrom_aspi_% libs/decoders/internal/speexdsp/%,$(DBX_SRC)) \
	libs/decoders/internal/speexdsp/resample.c
DBX_OBJ := $(addprefix build/dbx/,$(addsuffix .o,$(basename $(DBX_SRC)))) \
	$(patsubst $(DBX)/vs/libpng/%.c,build/dbx/png/%.o,$(filter-out %/pngtest.c,$(wildcard $(DBX)/vs/libpng/png*.c)))
# Keep the CPU, generated-code helpers and hardware hot paths in ARM mode.
DBX_THUMB := build/dbx/dosbox.o build/dbx/dos/% build/dbx/shell/% build/dbx/ints/% build/dbx/misc/% \
	build/dbx/gui/sdl% build/dbx/gui/menu% build/dbx/libs/gui_tk/% build/dbx/png/%
DBX_ISA = $(if $(filter $(DBX_THUMB),$@),-mthumb,-marm)
# The bundled audio decoder uses ARM CLZ, unavailable in Thumb-1.
build/dbx/dos/cdrom_image.o: DBX_ISA = -marm
DBX_COMMON = -Os $(DBX_ISA) -fno-strict-aliasing -ffunction-sections -fdata-sections \
	-D__TINSPIRE__ -DNBOX_X -DRESDIR=\".\" -I$(DBX) -I$(DBX)/include -I$(DBX)/src -I$(DBX)/src/cpu \
	-I$(DBX)/src/dos -I$(DBX)/src/aviwriter -I$(DBX)/vs/libpng -I$(SDK)/include/freetype2 \
	-I$(SDL_INCLUDE) -Isrc
DBX_FLAGS = -std=gnu++17 $(DBX_COMMON)
DBX_LIBS = -lSDL -lfreetype -lz
# Give file offsets a distinct address range above the CX's 64 MiB of RAM.
DBX_LDFLAGS = -Wl,--gc-sections,--section-start=.builtin=0x4000000 $(SDL_LDFLAGS)
DBX_BUILTINS := $(filter build/dbx/builtin/%,$(DBX_OBJ)) build/dbx/ints/int_dosv.o
build/dbx/libs/decoders/internal/%.o: DBX_COMMON += -DHAVE_LRINT=1 -DHAVE_LRINTF=1
build/dbx/hardware/%.o: DBX_COMMON += $(addprefix -I$(DBX)/src/hardware/snd_pc98/,sound common generic sound/getsnd x11 cbus)
DBX_FRONT := $(addprefix build/dbx/frontend/,$(FRONTEND) transfer.o) build/dbx/SDL_sysjoystick.o
-include $(DBX_OBJ:.o=.d) $(DBX_FRONT:.o=.d)

.PHONY: dbx-core
dbx-core: build/dbx/libdosbox-x.a

build/dbx/builtin.o: src/builtin.ld $(DBX_BUILTINS)
	arm-none-eabi-ld -r -T $< $(DBX_BUILTINS) -o $@

build/dbx/libdosbox-x.a: $(filter-out $(DBX_BUILTINS),$(DBX_OBJ)) build/dbx/builtin.o Makefile
	$(RM) $@
	arm-none-eabi-gcc-ar rcs $@ $(filter %.o,$^)

build/dbx/%.o: $(DBX)/src/%.c Makefile
	@mkdir -p $(@D)
	nspire-gcc $(DBX_COMMON) -MMD -MP -c $< -o $@

build/dbx/SDL_sysjoystick.o: $(DBX)/vs/sdl/src/joystick/dummy/SDL_sysjoystick.c Makefile
	@mkdir -p $(@D)
	nspire-gcc $(DBX_COMMON) -MMD -MP -c $< -o $@

build/dbx/png/%.o: $(DBX)/vs/libpng/%.c Makefile
	@mkdir -p $(@D)
	nspire-gcc $(DBX_COMMON) -MMD -MP -c $< -o $@

build/dbx/%.o: $(DBX)/src/%.cpp Makefile
	@mkdir -p $(@D)
	nspire-g++ $(DBX_FLAGS) -MMD -MP -c $< -o $@

build/dbx/frontend/%.o: src/%.cpp Makefile
	@mkdir -p $(@D)
	nspire-g++ $(DBX_FLAGS) -MMD -MP -c $< -o $@

nBOX-X.elf: $(DBX_FRONT) build/dbx/libdosbox-x.a $(SDL_LIB)
	nspire-g++ -Os -marm $(DBX_LDFLAGS) $^ $(DBX_LIBS) -o $@

nBOX-X.tns: nBOX-X.elf
	genzehn --input $< --output build/dbx/nBOX-X.zehn --name nBOX-X --compress --uses-lcd-blit true --240x320-support true
	make-prg build/dbx/nBOX-X.zehn $@
	arm-none-eabi-objcopy -O binary -j .builtin --set-section-flags .builtin=alloc,load,readonly,contents $< build/dbx/files.bin
	cat build/dbx/files.bin >> $@

DOSBOX := vendor/dosbox
CXXFLAGS := -std=gnu++11 -O2 -marm -fno-strict-aliasing -ffunction-sections -fdata-sections \
	-D__TINSPIRE__ -Isrc -I$(DOSBOX) -I$(DOSBOX)/include -I$(DOSBOX)/src/dos -I$(SDL_INCLUDE) -MMD -MP
SRC := dosbox cpu/callback cpu/core_full cpu/core_normal cpu/core_prefetch cpu/core_simple cpu/core_dynrec cpu/cpu \
	cpu/flags cpu/modrm cpu/paging fpu/fpu gui/render gui/render_scalers gui/midi \
	hardware/serialport/serialdummy hardware/serialport/serialport hardware/serialport/misc_util
SRC += $(addprefix dos/,cdrom cdrom_image dos dos_classes dos_devices dos_execute dos_files \
	dos_ioctl dos_keyboard_layout dos_memory dos_misc dos_mscdex dos_programs dos_tables \
	drive_cache drive_fat drive_iso drive_local drive_virtual drives)
SRC += $(addprefix hardware/,adlib cmos dbopl disney dma gameblaster hardware iohandler \
	joystick keyboard mame/saa1099 mame/sn76496 memory mixer mpu401 pcspeaker pic sblaster \
	tandy_sound timer vga vga_attr vga_crtc vga_dac vga_draw vga_gfx vga_memory vga_misc \
	vga_other vga_paradise vga_s3 vga_seq vga_tseng vga_xga)
SRC += $(addprefix ints/,bios bios_disk bios_keyboard ems int10 int10_char int10_memory \
	int10_misc int10_modes int10_pal int10_put_pixel int10_vesa int10_video_state \
	int10_vptable mouse xms)
SRC += misc/cross misc/messages misc/programs misc/setup misc/support \
	shell/shell shell/shell_batch shell/shell_cmds shell/shell_misc

CORE := $(addprefix build/,$(addsuffix .o,$(SRC)))
OBJECTS := $(CORE) $(addprefix build/,$(FRONTEND))
-include $(OBJECTS:.o=.d)

.PHONY: FORCE
build/revision.h: FORCE
	@mkdir -p $(@D)
	@rev=$$(git rev-parse --short=8 HEAD 2>/dev/null || echo local); \
	printf '#define NBOX_REVISION "%s"\n' "$$rev" > $@.tmp
	@if cmp -s $@.tmp $@; then rm $@.tmp; else mv $@.tmp $@; fi

build/shell/shell.o build/dbx/shell/shell.o: build/revision.h
build/shell/shell.o: CXXFLAGS += -include build/revision.h
build/dbx/shell/shell.o: DBX_FLAGS += -include build/revision.h

$(CORE): build/%.o: $(DOSBOX)/src/%.cpp Makefile $(DOSBOX)/config.h
	@mkdir -p $(@D)
	nspire-g++ $(CXXFLAGS) -c $< -o $@

build/%.o: src/%.cpp Makefile $(DOSBOX)/config.h
	@mkdir -p $(@D)
	nspire-g++ $(CXXFLAGS) -c $< -o $@

nBOX.elf: $(OBJECTS) $(SDL_LIB)
	nspire-g++ -marm -Wl,--gc-sections $(SDL_LDFLAGS) $^ -o $@

nBOX.tns: nBOX.elf
	genzehn --input $< --output build/nBOX.zehn --name nBOX --compress --uses-lcd-blit true --240x320-support true
	make-prg build/nBOX.zehn $@

.PHONY: bench
bench: nBOX-bench.tns nBOX-X-bench.tns

nBOX-bench.elf: $(filter-out build/main.o,$(OBJECTS)) src/main.cpp tests/bench.cpp
	nspire-g++ $(filter-out -MMD -MP,$(CXXFLAGS)) -DNBOX_BENCH -Wl,--gc-sections $^ -o $@

nBOX-X-bench.elf: src/main.cpp tests/bench.cpp $(filter-out build/dbx/frontend/main.o,$(DBX_FRONT)) build/dbx/libdosbox-x.a
	nspire-g++ $(DBX_FLAGS) -DNBOX_BENCH $(DBX_LDFLAGS) $^ $(DBX_LIBS) -o $@

.PHONY: test-dbx-paging
test-dbx-paging:
	@mkdir -p build
	$(CXX) -std=gnu++17 -DNBOX_X -I$(DBX) -I$(DBX)/include tests/dbx_paging.cpp -o build/test-dbx-paging
	./build/test-dbx-paging

.PHONY: test-dbx
test-dbx: test-dbx-paging nBOX-X.tns
	python3 tests/regression.py "$(FIREBIRD)" "$(NDLESS_DIR)" nBOX-X.tns

.PHONY: test test-settings
test: test-settings nBOX.tns
	python3 tests/regression.py "$(FIREBIRD)" "$(NDLESS_DIR)"

test-settings:
	@mkdir -p build
	$(CXX) -std=gnu++11 -ffunction-sections -fdata-sections -Wl,--gc-sections \
		-Isrc -I$(DOSBOX) -I$(DOSBOX)/include tests/settings.cpp src/settings.cpp \
		$(DOSBOX)/src/misc/setup.cpp $(DOSBOX)/src/misc/support.cpp -o build/test-settings
	./build/test-settings

memprobe.tns: memprobe.elf
memprobe.elf: tools/memprobe.c Makefile
	nspire-gcc $(CFLAGS) -Wl,--gc-sections -o $@ $<

# Example: make memprobe-8192.tns reserves an extra 8 MiB in BSS.
memprobe-%.elf: tools/memprobe.c Makefile
	nspire-gcc $(CFLAGS) -DBSS_KIB=$* -Wl,--gc-sections -o $@ $<

nBOX-bench.tns nBOX-X-bench.tns: ZEHN_FLAGS = --compress
%.tns: %.elf
	genzehn --input $< --output $@.zehn --name $* $(ZEHN_FLAGS) --uses-lcd-blit false --240x320-support true
	make-prg $@.zehn $@
	rm $@.zehn
