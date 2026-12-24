# Pi1 hhuOS C64 - bare-metal build for BCM2835 / ARM1176JZF-S

TOOLCHAIN ?= $(CURDIR)/toolchain/xpack-arm-none-eabi-gcc-15.2.1-1.1
CROSS     := $(TOOLCHAIN)/bin/arm-none-eabi-
CXX       := $(CROSS)g++
OBJCOPY   := $(CROSS)objcopy

ARCH      := -mcpu=arm1176jzf-s -marm -mfloat-abi=soft
INCLUDES  := -Isrc -Isrc/kernel -Isrc/devices

CXXFLAGS  := $(ARCH) -std=c++17 -O2 -g -Wall -Wextra \
             -Wno-write-strings \
             -ffreestanding -fno-exceptions -fno-rtti \
             -fno-threadsafe-statics -fno-use-cxa-atexit \
             -fno-stack-protector $(INCLUDES) -MMD -MP
ASFLAGS   := $(ARCH) -g $(INCLUDES) -MMD -MP
LDFLAGS   := $(ARCH) -nostdlib -nostartfiles -T src/link.ld
LDLIBS    := -lgcc

SRC_CXX   := $(shell find src -name '*.cpp')
SRC_ASM   := $(shell find src -name '*.S')
OBJ       := $(SRC_CXX:.cpp=.cpp.o) $(SRC_ASM:.S=.S.o)
DEP       := $(OBJ:.o=.d)

TARGET    := sdcard/kernel.img

.PHONY: all clean run-qemu

all: $(TARGET)

$(TARGET): kernel.elf
	$(OBJCOPY) -O binary $< $@

kernel.elf: $(OBJ)
	$(CXX) $(LDFLAGS) -o $@ $^ $(LDLIBS)

%.cpp.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

%.S.o: %.S
	$(CXX) $(ASFLAGS) -c $< -o $@

run-qemu: kernel.elf
	qemu-system-arm -M raspi1ap -m 512 -kernel kernel.elf -serial stdio -display none

clean:
	rm -f $(OBJ) $(DEP) kernel.elf $(TARGET)

-include $(DEP)
