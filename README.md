# Pi1 hhuOS C64

Bare-metal Commodore 64 emulation on a Raspberry Pi 1
(BCM2835 / ARM1176JZF-S, ARMv6, no MMU).

The project combines three code bases:

- **dd-OS** (Raspberry Pi 4, AArch64): the C++ OS API, threading model,
  scheduler ideas and the heap.
- **pi4-irq-SystemTimer (Pi1 branch)**: the BCM2835 hardware base
  (system timer, legacy interrupt controller, PL011 UART, mailbox
  framebuffer) and the IRQ entry code.
- **Arduino-C64-Emulator**: a reference for the 6502/6510 emulation and
  the C64 memory map. The Arduino version is limited by its tiny RAM;
  this project uses a flat 64 KiB C64 address space instead.

## Related projects

| Project | Source | Role |
| --- | --- | --- |
| dd-OS (Master's thesis, Pi4) | <https://gitlab.com/alltagshack/dd-OS/-/tree/ARMv8/src?ref_type=heads> | OS API, `Thread`/`Scheduler` design, `MM` heap |
| pi4-irq-SystemTimer (Pi1 branch) | <https://github.com/alltagshack/pi4-irq-SystemTimer/tree/someGraphics_pi1> | BCM2835 base, IRQ entry, UART, framebuffer |
| Arduino-C64-Emulator | <https://github.com/michalin/Arduino-C64-Emulator> | 6502/6510 and C64 memory map reference |

## Goals

- Bring the Pi1 IRQ base to C++ with a real preemptive scheduler.
- Save and restore the complete thread context on IRQ entry, using the
  thread's own stack (stack-pointer based context switch).
- Emulate a C64 as a normal thread in the same address space.
- Video output to the Pi framebuffer (HDMI/composite); serial console
  for keyboard input and the monitor.
- RAM disk with KERNAL/BASIC/chargen ROMs and PRG files.
- No disk drive (d64) emulation. Sound is a possible future step.

## Layout

```
src/
  startup.S              boot entry, exception vectors, IRQ context switch
  link.ld                linker script (kernel at 0x8000, heap area)
  main.cpp               kernel entry and demo threads
  OS.hpp/.cpp            global OS objects, new/delete, C++ runtime stubs
  kernel/
    Mmio.hpp             volatile MMIO helpers
    Critical.hpp         IRQ-disabling critical section
    InterruptController  BCM2835 legacy interrupt controller (LIC)
    SystemTimer          system timer, compare channel 3 as scheduler tick
    Irq.cpp              IRQ dispatch
  threads/
    Thread.hpp/.cpp      abstract Thread base class (main/name)
    Scheduler.hpp/.cpp   thread chain, switchover, kickoff trampoline
  heap/
    MM.hpp/.cpp          abstract memory manager
    MMLinkedList.hpp/.cpp  chunk-based heap with join on free
  libs/
    Queue.hpp            FIFO queue used by the scheduler
    CharTool             number/string conversion helpers
    Font, fonts/         font abstraction and the Acorn 8x8 font
    Graphics.hpp/.cpp    framebuffer primitives (pixel, line, rect, ...)
    Sprite.hpp, Byte.hpp small helper types
  devices/
    CPU.hpp              interrupt control and wait/idle
    Peripherals.hpp      BCM2835 base addresses and MMIO helpers
    GpuMbox.hpp/.cpp     VideoCore mailbox
    VESA.hpp/.cpp        text console on the framebuffer (cursor, colors)
    Uart.hpp/.cpp        PL011 UART on GPIO14/15
```

## Video output

The kernel asks the VideoCore for a 640x480x32 framebuffer (mailbox
channel 8, tag `GETFB`) and renders text with the Acorn 8x8 font through
the `VESA` singleton:

```cpp
VESA::me().setpos(1, 1, 1);
VESA::me().print("hello\n");
```

Cursor changes and one line are protected by a critical section: the
cursor members hold pixel coordinates while a string is drawn, so a
thread switch in the middle would otherwise corrupt the position.

## Build

The cross toolchain is bundled locally (not part of the repository):

```
toolchain/xpack-arm-none-eabi-gcc-15.2.1-1.1/bin/arm-none-eabi-g++
```

Build the kernel image:

```
make
```

This produces `kernel.elf` and `kernel.img`.

- `kernel.elf` is the linked ELF executable. It is used by QEMU, GDB and
  other tools that understand ELF.
- `kernel.img` is the flat binary made from it with `objcopy -O binary`.
  The Raspberry Pi firmware does not parse ELF: on the Pi1 it loads
  `kernel.img` as a raw image at address `0x8000`.

`kernel.img` is not an SD card image. It is a single file that is copied
to the FAT boot partition of an SD card.

## Run

On real hardware, copy `kernel.img` to the boot partition of an SD card
that contains the Raspberry Pi firmware (`bootcode.bin`, `start.elf`,
`config.txt`). An example configuration is in `sdcard/config.txt`.

For a quick test without hardware, the kernel also runs on the QEMU
Raspberry Pi 1 machine:

```
make run-qemu
```

QEMU is only used to *run* the kernel; compilation always happens on the
host with the cross toolchain.

## Status

- M0: Pi1 hardware base ported to C++ (UART, system timer, LIC).
- M1: preemptive round-robin scheduler with full context save/restore
  on the thread stack; verified in QEMU raspi1ap.
- M2: `Thread`, `Scheduler`, `Queue`, `MM`, `MMLinkedList` ported from
  the Pi4 project, plus `GpuMbox`, `Graphics`, `Font`, `CharTool` and
  the `VESA` text console with framebuffer output.
- Next: RAM disk, C64 core.

See `docs/PLAN.md` for the milestone plan.

## License

GPL-3.0 (planned). The C64 ROMs and PRG files in `roms/` and `prg/` are
copyrighted and are not part of the repository.
