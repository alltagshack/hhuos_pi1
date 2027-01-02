# C64 Pi1 OS - bare-metal build for BCM2835 / ARM1176JZF-S

# No built-in rules: otherwise make tries to link roms/<name>.bin.o back
# into roms/<name>.bin and reports a circular dependency.
MAKEFLAGS  += -r

TOOLCHAIN ?= $(CURDIR)/toolchain/xpack-arm-none-eabi-gcc-15.2.1-1.1
CROSS     := $(TOOLCHAIN)/bin/arm-none-eabi-
CXX       := $(CROSS)g++
OBJCOPY   := $(CROSS)objcopy

# The kernel runs without the MMU, and there unaligned accesses fault on
# ARMv6. Without this flag GCC happily merges two 16 bit stores into one
# 32 bit store at an odd word offset, which ends in a data abort.
ARCH      := -mcpu=arm1176jzf-s -marm -mfloat-abi=soft -mno-unaligned-access
INCLUDES  := -Isrc -Isrc/kernel -Isrc/devices

CXXFLAGS  := $(ARCH) -std=c++17 -O2 -g -Wall -Wextra \
             -Wno-write-strings \
             -ffreestanding -fno-exceptions -fno-rtti \
             -fno-threadsafe-statics -fno-use-cxa-atexit \
             -fno-stack-protector $(INCLUDES) -MMD -MP
ASFLAGS   := $(ARCH) -g $(INCLUDES) -MMD -MP
LDFLAGS   := $(ARCH) -nostdlib -nostartfiles -T src/link.ld
LDLIBS    := -lgcc

# C64 ROM images, linked into the kernel as data objects. They are
# copyrighted and not part of the repository, so they must exist in
# roms/ before the build.
ROMS      := roms/basic.bin roms/kernal.bin \
             roms/chargen.bin
ROMOBJ    := $(addsuffix .o,$(ROMS))

# The ramdisk with the PRG files of prg/, packed by tools/mkramdisk
# (a host tool, like the tests) into the sdcard directory: the
# firmware loads it to 0x100000 (config.txt, ramfsaddr) and the
# kernel reads it from there.
RAMDISK    := sdcard/ramdisk.bin
MKRAMDISK  := tools/mkramdisk

SRC_CXX   := $(shell find src -name '*.cpp')
SRC_ASM   := $(shell find src -name '*.S')
BUILDINFO := buildinfo.cpp
BUILDINFO_OBJ := $(BUILDINFO:.cpp=.cpp.o)
BUILDINFO_CXXFLAGS := $(filter-out -MMD -MP,$(CXXFLAGS))
OBJ       := $(SRC_CXX:.cpp=.cpp.o) $(SRC_ASM:.S=.S.o) $(ROMOBJ)
DEP       := $(SRC_CXX:.cpp=.cpp.d) $(SRC_ASM:.S=.S.d)

TARGET    := sdcard/kernel.img

# QEMU is only used to run the kernel, never to build it.
#
# The window shows the framebuffer: the shell text (mirrored to the
# serial port), the cursor and the screen of the emulated C64, which
# are not mirrored. A USB keyboard (-device usb-kbd) is driven by the
# kernel's small DWC2/HID driver through QEMU's USB hub, just like a
# keyboard on the built-in hub of a Pi1, so the shell and the C64 can
# be controlled with the focus in the "bcm2835-fb" tab. The serial
# console is still a tab of its own ("serial0" next to "bcm2835-fb")
# and keeps working as before.
#
# Headless (e.g. over ssh):   make qemu QEMUDISPLAY=none
# keeps the serial console on stdio and prints every screen line.
QEMU       ?= qemu-system-arm
QEMUDISPLAY ?= gtk
ifeq ($(QEMUDISPLAY),gtk)
QEMUDISPLAYOPT := gtk,show-tabs=on
QEMUSERIAL     := vc
else
QEMUDISPLAYOPT := $(QEMUDISPLAY)
QEMUSERIAL     := stdio
endif
# The loader device takes the role of the firmware for the ramdisk:
# config.txt (ramfsfile/ramfsaddr) loads it the same way on the real
# Pi, QEMU has no firmware that reads config.txt.
QEMUFLAGS  ?= -M raspi1ap -m 512 -display $(QEMUDISPLAYOPT) \
	-monitor none -serial $(QEMUSERIAL) \
	-device usb-kbd \
	-device loader,file=sdcard/ramdisk.bin,addr=0x100000,force-raw=on

.PHONY: all clean qemu test e2e

all: $(TARGET) $(RAMDISK)

$(TARGET): kernel.elf
	$(OBJCOPY) -O binary $< $@

# The displayed build time is generated and compiled immediately
# before the link step, so it is the time kernel.elf is created and not
# the compile time of main.cpp. FORCE makes every build relink so the
# timestamp is always fresh.
.PHONY: FORCE
FORCE:
kernel.elf: $(OBJ) FORCE
	@stamp="$$(date '+%b %e %Y %H:%M:%S')"; \
	printf 'extern "C" const char kernelBuildDate[] = "%s";\n' \
	        "$$stamp" > $(BUILDINFO); \
	$(CXX) $(BUILDINFO_CXXFLAGS) -c $(BUILDINFO) -o $(BUILDINFO_OBJ); \
	$(CXX) $(LDFLAGS) -o $@ $(OBJ) $(BUILDINFO_OBJ) $(LDLIBS)

%.cpp.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

%.S.o: %.S
	$(CXX) $(ASFLAGS) -c $< -o $@

# objcopy -I binary takes the symbol names from the file name, every
# character that is not a letter or a digit becomes an underscore:
# _binary_roms_kernal_bin_start ... _end
%.bin.o: %.bin
	$(CROSS)objcopy -I binary -O elf32-littlearm -B arm \
	  --rename-section .data=.rodata,alloc,load,readonly,data,contents $< $@

# Declare the images as explicit targets. Without this make treats
# them as intermediate files of the %.bin.o rule, silently skips a
# missing one and links the old objects instead of reporting it.
# The declaration has no recipe: a missing image falls through to the
# %.bin rule below. It must stay behind "all", otherwise it becomes
# the default goal of make.
$(ROMS):

# A missing ROM image must not fail with make's "No rule to make
# target" but with the explanation in roms/README.md. An existing
# image has no prerequisites and is therefore always up to date, so
# this pattern rule only fires when the file is really absent.
%.bin:
	@echo "error: C64 ROM image '$@' is missing." >&2
	@echo "The ROMs are copyrighted and not part of this repository." >&2
	@echo "See roms/README.md for names, md5 sums and sources." >&2
	@false

# The ramdisk is generated, unlike the ROMs. The phony prerequisite
# runs the recipe on every build - make cannot depend on the files one
# by one because their names contain spaces - and tools/mkramdisk
# only rewrites the image when the content changed: an unchanged
# image keeps its date and a plain copy does not run again.
.PHONY: ramdisk-force
ramdisk-force:
$(RAMDISK): ramdisk-force $(MKRAMDISK)
	$(MKRAMDISK) prg $@

$(MKRAMDISK): tools/mkramdisk.cpp
	$(HOSTCXX) -std=c++17 -O2 -Wall -Wextra -o $@ $<

# Boot the freshly built kernel in QEMU. A window shows the framebuffer
# (text, cursor, C64 screen), the serial console is attached to
# stdio and carries a mirror of every screen line, so the shell (help,
# ps, mem, ...) can be used directly in this terminal.
# Leave the session with Ctrl-C.
qemu: kernel.elf $(RAMDISK)
	$(QEMU) $(QEMUFLAGS) -kernel $<

# End-to-end test of the emulated C64: boots headless, waits for BASIC,
# types into the machine over the serial mirror and checks the timing
# ("c64 fps"), the screen ("c64 screen") and the cursor blink with
# screendumps. --report only prints the measurements, the default fails
# on deviations. Details: tests/e2e_c64.py
e2e: kernel.elf
	python3 tests/e2e_c64.py

# Host side tests for the C64 parts, compiled with the system compiler
# instead of the cross toolchain. The golden tests over the KERNAL ROM
# only run when roms/ contains the image, the synthetic and execution
# tests always run. As a tool:
#   tests/dis6502_test dump roms/kernal.bin e000 fd50 fd90
TESTBIN     := tests/dis6502_test
TESTSRC     := tests/dis6502_test.cpp src/c64/Dis6502.cpp src/c64/Opcodes.cpp
CPUTESTBIN  := tests/cpu_test
CPUTESTSRC  := tests/cpu_test.cpp src/c64/Cpu6510.cpp src/c64/Memory.cpp \
               src/c64/Cia.cpp src/c64/Vic.cpp src/c64/Opcodes.cpp \
               src/c64/Keymap.cpp
HOSTCXX     ?= g++

$(TESTBIN): $(TESTSRC) src/c64/Dis6502.hpp src/c64/Opcodes.hpp
	$(HOSTCXX) -std=c++17 -O2 -Wall -Wextra -Isrc -o $@ $(TESTSRC)

$(CPUTESTBIN): $(CPUTESTSRC) src/c64/Cpu6510.hpp src/c64/Memory.hpp \
               src/c64/Cia.hpp src/c64/Vic.hpp src/c64/Opcodes.hpp \
               src/c64/Keymap.hpp
	$(HOSTCXX) -std=c++17 -O2 -Wall -Wextra -Isrc -o $@ $(CPUTESTSRC)

test: $(TESTBIN) $(CPUTESTBIN)
	./$(TESTBIN)
	./$(CPUTESTBIN)

clean:
	rm -f $(OBJ) $(DEP) $(BUILDINFO) $(BUILDINFO).tmp kernel.elf $(TARGET) \
	  $(RAMDISK) $(MKRAMDISK) $(TESTBIN) $(CPUTESTBIN)

-include $(DEP)
