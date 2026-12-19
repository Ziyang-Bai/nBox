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
DBX_SRC := $(wildcard $(DBX)/src/*.cpp $(DBX)/src/*/*.cpp)
DBX_OBJ := $(patsubst $(DBX)/src/%.cpp,build/dbx/%.o,$(DBX_SRC))
# The Ndless linker keeps ARM unwind tables. Drop unused code before generating them.
DBX_FLAGS = -std=gnu++17 -Os -marm -flto -fno-strict-aliasing -ffunction-sections -fdata-sections \
	-D__TINSPIRE__ -DNBOX_X -I$(DBX) -I$(DBX)/include -I$(DBX)/src -I$(DBX)/src/cpu \
	-I$(DBX)/src/dos -I$(SDL_INCLUDE) -Isrc
DBX_FRONT := $(addprefix build/dbx/frontend/,$(FRONTEND))
-include $(DBX_OBJ:.o=.d) $(DBX_FRONT:.o=.d)

.PHONY: dbx-core
dbx-core: build/dbx/libdosbox-x.a

build/dbx/libdosbox-x.a: $(DBX_OBJ) Makefile
	$(RM) $@
	arm-none-eabi-gcc-ar rcs $@ $(DBX_OBJ)

build/dbx/%.o: $(DBX)/src/%.cpp Makefile
	@mkdir -p $(@D)
	nspire-g++ $(DBX_FLAGS) -MMD -MP -c $< -o $@

build/dbx/frontend/%.o: src/%.cpp Makefile
	@mkdir -p $(@D)
	nspire-g++ $(DBX_FLAGS) -MMD -MP -c $< -o $@

nBOX-X.elf: $(DBX_FRONT) build/dbx/libdosbox-x.a $(SDL_LIB)
	nspire-g++ -Os -marm -flto=auto -Wl,--gc-sections $(SDL_LDFLAGS) $^ -o $@

nBOX-X.tns: nBOX-X.elf
	genzehn --input $< --output build/dbx/nBOX-X.zehn --name nBOX-X --compress --uses-lcd-blit true --240x320-support true
	make-prg build/dbx/nBOX-X.zehn $@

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
	nspire-g++ $(DBX_FLAGS) -flto=auto -DNBOX_BENCH -Wl,--gc-sections $^ -o $@

.PHONY: test-dbx-paging
test-dbx-paging:
	@mkdir -p build
	$(CXX) -std=gnu++17 -I$(DBX) -I$(DBX)/include tests/dbx_paging.cpp -o build/test-dbx-paging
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
