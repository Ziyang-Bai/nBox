CFLAGS = -Os -Wall -Wextra -marm -ffunction-sections -fdata-sections
.DEFAULT_GOAL := nBOX.tns
.DELETE_ON_ERROR:

DOSBOX := build/dosbox-0.74-3
SDK := $(shell nspire-tools path)
CXXFLAGS := -std=gnu++11 -O2 -marm -fno-strict-aliasing -ffunction-sections -fdata-sections \
	-D__TINSPIRE__ -I. -I$(DOSBOX)/include -I$(DOSBOX)/src/dos -I$(SDK)/include/SDL -MMD -MP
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

build/dosbox.tar.gz:
	mkdir -p build
	curl -fLsS https://deb.debian.org/debian/pool/main/d/dosbox/dosbox_0.74-3.orig.tar.gz -o $@

$(DOSBOX)/.patched: build/dosbox.tar.gz dosbox.patch
	echo 'c0d13dd7ed2ed363b68de615475781e891cd582e8162b5c3669137502222260a  $<' | sha256sum -c -
	tar xzf $< -C build
	patch -s -d $(DOSBOX) -p1 < dosbox.patch
	touch $@

CORE := $(addprefix build/,$(addsuffix .o,$(SRC)))
OBJECTS := $(CORE) $(addprefix build/,main.o input.o video.o menu.o settings.o drives.o keys.o)
-include $(OBJECTS:.o=.d)

.PHONY: FORCE
build/revision.h: FORCE
	@mkdir -p $(@D)
	@rev=$$(git rev-parse --short=8 HEAD 2>/dev/null || echo local); \
	printf '#define NBOX_REVISION "%s"\n' "$$rev" > $@.tmp
	@if cmp -s $@.tmp $@; then rm $@.tmp; else mv $@.tmp $@; fi

build/shell/shell.o: build/revision.h
build/shell/shell.o: CXXFLAGS += -include build/revision.h

$(CORE): build/%.o: $(DOSBOX)/.patched Makefile config.h
	@mkdir -p $(@D)
	nspire-g++ $(CXXFLAGS) -c $(DOSBOX)/src/$*.cpp -o $@

build/%.o: %.cpp $(DOSBOX)/.patched Makefile config.h
	nspire-g++ $(CXXFLAGS) -c $< -o $@

nBOX.elf: $(OBJECTS)
	nspire-g++ -marm -Wl,--gc-sections $^ -o $@

nBOX.tns: nBOX.elf
	genzehn --input $< --output build/nBOX.zehn --name nBOX --compress --uses-lcd-blit true --240x320-support true
	make-prg build/nBOX.zehn $@

.PHONY: test test-settings
test: test-settings nBOX.tns
	python3 tests/regression.py "$(FIREBIRD)" "$(NDLESS_DIR)"

test-settings: $(DOSBOX)/.patched
	$(CXX) -std=gnu++11 -ffunction-sections -fdata-sections -Wl,--gc-sections \
		-I. -I$(DOSBOX)/include tests/settings.cpp settings.cpp \
		$(DOSBOX)/src/misc/setup.cpp $(DOSBOX)/src/misc/support.cpp -o build/test-settings
	./build/test-settings

memprobe.tns: memprobe.elf
memprobe.elf: memprobe.c Makefile
	nspire-gcc $(CFLAGS) -Wl,--gc-sections -o $@ $<

# Example: make memprobe-8192.tns reserves an extra 8 MiB in BSS.
memprobe-%.elf: memprobe.c Makefile
	nspire-gcc $(CFLAGS) -DBSS_KIB=$* -Wl,--gc-sections -o $@ $<

%.tns: %.elf
	genzehn --input $< --output $@.zehn --name $* --uses-lcd-blit false --240x320-support true
	make-prg $@.zehn $@
	rm $@.zehn
