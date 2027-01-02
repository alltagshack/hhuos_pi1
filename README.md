# C64 Pi1 OS

*WIP !!! 2026-12-30*

Bare-metal Commodore 64 emulation on a Raspberry Pi 1
(BCM2835 / ARM1176JZF-S, ARMv6, no MMU).

The project combines three code bases:

- **dd-OS** (Raspberry Pi 4, AArch64): the C++ OS API, threading model,
  scheduler ideas, heap, graphics stack and the application threads.
- **pi4-irq-SystemTimer (Pi1 branch)**: the BCM2835 hardware base
  (system timer, legacy interrupt controller, PL011 UART, mailbox
  framebuffer) and the IRQ entry code.
- **Arduino-C64-Emulator**: a reference for the 6502/6510 emulation and
  the C64 memory map. The Arduino version is limited by its tiny RAM;
  this project uses a flat 64 KiB C64 address space instead.

![Emulation works on real Pi1 and qemu](Screenshot.jpg)

## Get it

[Download some Examples](https://www.dropbox.com/scl/fo/9p4ebghemkd8iclpxy9bw/AJEiyk45slDEMeRvCAG7vQ8?rlkey=alpwfhoriyjqtk5p6k1wex4ka&st=hrjtwigi&dl=0)

## Related projects

| Project | Source | Role |
| --- | --- | --- |
| dd-OS (Master's thesis, Pi4) | <https://gitlab.com/alltagshack/dd-OS/-/tree/ARMv8/src?ref_type=heads> | OS API, `Thread`/`Scheduler` design, `MM` heap, apps |
| pi4-irq-SystemTimer (Pi1 branch) | <https://github.com/alltagshack/pi4-irq-SystemTimer/tree/someGraphics_pi1> | BCM2835 base, IRQ entry, UART, framebuffer |
| Arduino-C64-Emulator | <https://github.com/michalin/Arduino-C64-Emulator> | 6502/6510 and C64 memory map reference |

## Goals

- Bring the Pi1 IRQ base to C++ with a real preemptive scheduler.
- Save and restore the complete thread context on IRQ entry, using the
  thread's own stack (stack-pointer based context switch).
- Emulate a C64 as a normal thread in the same address space.
- Video output to the Pi framebuffer (HDMI/composite); serial console
  and a USB HID keyboard (direct or behind the built-in Pi1 USB hub)
  as input.
- PRG files in `sdcard/ramdisk.bin` (loaded by the firmware):
  `ramdisk` lists them, `load <file.prg>` copies one into the memory
  of the running machine.
- No disk drive (d64) emulation. Sound is a possible future step.

## Layout

```
src/
  startup.S              boot entry, exception vectors, IRQ/SVC/abort entry
  link.ld                linker script (kernel at 0x8000, heap area)
  main.cpp               kernel entry, creates Shell/Interact
  OS.hpp/.cpp            global OS objects, new/delete, C++ runtime stubs
  kernel/
    Critical.hpp         IRQ-disabling critical section
  exceptions/
    ServiceRoutine       interface of every interrupt/call service routine
    Dispatcher           IRQ dispatch: assign()/report() over the LIC
    Calls                software interrupt dispatcher (svc based calls)
    LIC                  BCM2835 legacy interrupt controller
    Bluescreen           exception end of life (prints type/code/registers)
    RisingEdge           GPIO rising edge service routine
    PsDumpCall           "ps" system call
    SysinfoCall          "sysinfo" system call
  threads/
    Thread.hpp/.cpp      abstract Thread base class (main/name)
    Scheduler.hpp/.cpp   thread chain, switchover, kickoff trampoline
    YieldCall/PauseCall/OYieldCall   call service routines
  heap/
    MM.hpp/.cpp          abstract memory manager
    MMLinkedList.hpp/.cpp  chunk-based heap with join on free
  libs/
    Queue.hpp            FIFO queue used by the scheduler
    CharTool             number/string conversion helpers
    Font, fonts/         font abstraction and the C64 font
    Graphics.hpp/.cpp    framebuffer primitives (pixel, line, rect, ...)
    Sprite.hpp, Byte.hpp small helper types
  apps/
    Shell                command shell (serial input)
    Interact             serial console: echo, cursor, escape sequences
  devices/
    CPU.hpp              interrupt control and wait/idle
    Peripherals.hpp      BCM2835 base addresses
    PIT                  system timer as a service routine (2 ms scheduler
                         tick, 10 ms system time)
    GpuMbox              VideoCore mailbox
    Gpio                 GPIO (BCM2835 pull up/down sequence)
    UART0, Serial        PL011 on GPIO14/15 as keyboard replacement
    UsbKeyboard          DWC2 host, hub/port reset, split transactions,
                         USB boot-protocol HID keyboard
    VESA.hpp/.cpp        text console on the framebuffer (cursor, colors)
    Clocks/Temperature/Revision/Power   mailbox based services
```

## Kernel design

The kernel runs everything in SVC mode (like the Pi4 project runs in
EL1). All threads share one address space, there is no MMU.

**Exception entry** (see `startup.S`): `SRSDB` stores LR and SPSR on the
SVC stack of the interrupted thread, then the full register context is
pushed there. C code runs on a separate exception stack. The dispatcher
works with one pointer per thread (`OS::context`), the Pi1 counterpart
of the `os_regs` array of the Pi4 project; the assembly entry restores
whatever `OS::context` points to.

**Calls** (`svc` instruction): the call id is taken from the `svc`
instruction itself. Because an SVC exception in SVC mode overwrites the
banked link register, `Calls::calling()` wraps the instruction in
`push/pop lr`.

**No C library**: everything is compiled with `-ffreestanding` and
linked with `-nostdlib`, so `std::function` is not available; the
thread helpers use plain function pointers (all call sites use
capture-less lambdas).

## Video output

The kernel asks the VideoCore for an 800x600x32 framebuffer (mailbox
channel 8, tag `GETFB`, the only mode) and renders text with the C64
character font through the `VESA` singleton:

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

This produces `kernel.elf` and `sdcard/kernel.img`.

- `kernel.elf` is the linked ELF executable. It is used by QEMU, GDB and
  other tools that understand ELF.
- `sdcard/kernel.img` is the flat binary made from it with
  `objcopy -O binary`. The Raspberry Pi firmware does not parse ELF: on
  the Pi1 it loads `kernel.img` as a raw image at address `0x8000`.

`kernel.img` is not an SD card image. It is a single file that is copied
to the FAT boot partition of an SD card.

## Run

On real hardware, copy `kernel.img` to the boot partition of an SD card
that contains the Raspberry Pi firmware (`bootcode.bin`, `start.elf`,
`config.txt`). An example configuration is in `sdcard/config.txt`.

For a quick test without hardware, the kernel also runs on the QEMU
Raspberry Pi 1 machine:

```
make qemu
```

QEMU is only used to *run* the kernel; compilation always happens on the
host with the cross toolchain.

- A **window** shows the framebuffer: everything the shell prints
  (mirrored line by line to the serial console), the cursor, which is
  drawn with `drawString()` and is *not* mirrored, and the screen of
  the emulated C64 while the machine runs. A QEMU USB keyboard is
  attached behind QEMU's USB hub (`-device usb-kbd`); the kernel resets
  the hub port, enumerates the keyboard (also through a high-speed hub
  with USB 2.0 split transactions) and feeds its keys into the same
  input path as the serial console. With the focus in the
  **`bcm2835-fb`** tab the shell and the C64 can be controlled directly
  there.
- The **`serial0`** tab carries a mirror of every line printed with
  `VESA::print()` and still accepts typed input, so `help`, `ps`, `mem`,
  ... work there as before. Switch tabs with a click or Ctrl+Alt+1
  (framebuffer) / Ctrl+Alt+3 (serial).

For a headless run (over ssh, in a script) drop the window:

```
make qemu QEMUDISPLAY=none
```

`QEMU`, `QEMUDISPLAY` and `QEMUFLAGS` can all be overridden on the
command line.

The same machine also runs the automated end-to-end test:

```
make e2e
```

`tests/e2e_c64.py` boots headless, waits for `READY.`, types into the
emulated C64 over the serial mirror and checks the frame rate
(`c64 fps`), the screen content (`c64 screen`) and the cursor blink
with screendumps. The default fails on deviations; `python3
tests/e2e_c64.py --report` only prints the measurements.

## Bluescreen

`break` and `fault` (and every unexpected exception) end in the
bluescreen, which is rendered into the **second half of the double
height virtual framebuffer** – the application output is not lost and
`q` switches back to it:

```
VESA::me().offset(VESA::me()._yres, false);   // show the bluescreen
VESA::me().offset(-VESA::me()._yres, false);  // show the application again
```

It shows the ARMv6 register set (r0-r12, lr, pc, spsr), the SPSR
details (flags, IRQ/FIQ mask, mode), SCTLR, the fault address/status of
the abort registers (DFAR/DFSR, IFAR/IFSR) and a memory dump around the
old stack pointer. The serial port offers a control menu:

```
h/i          hex or integer display
- + b f B F 1 2   navigate the memory dump
s            dump around the old stack
n / q        skip the faulting instruction / resume
r / o / p / t  reset, power off, process list, thread switch
```

The pixel order is set to BGR (`SETPXLORDR = 0`), which matches the
`RGB_24` color encoding of the graphics library and the original Pi1
project.

## Shell commands

`help` shows the list inside the running system. Highlights:

```
rev                 board revision number
usb                 USB host, hub ports and keyboard state
mem                 heap information
ps, kill            process list and kill a thread
break, fault        bluescreen tests
c64, c64 off        start/stop the emulated C64 (display and keyboard)
c64 regs, c64 dis   registers / disassembly of the emulated 6510
c64 fps, c64 screen timing statistics / text screen on the console
joy               raw states of the two joystick GPIO ports
```

While the emulated C64 runs it takes the display and the keyboard.
Every character typed on the serial console or the USB keyboard
(Return and Backspace included) goes through `Shell::toC64` into the key queue of the
machine, where the frame loop presses it into the CIA1 keyboard matrix
for two frames and releases it for one, so the KERNAL's scans in the
system interrupt (about 60 per second, the matrix is stable between
two frames) pick the key up exactly like on a real C64. Two
tildes (`~~`, the one key the C64 does not have) hand the keyboard
back to the shell, `c64` returns it to the machine, `c64 off` stops
both. Characters the matrix has no key for are dropped.

Keys a single serial byte cannot carry reach the machine as well:

- Cursor and function keys arrive as terminal escape sequences and
  are mapped to the matrix positions they stand for: `ESC[A..D` are
  the cursor keys (up and left are shift + the key on the machine),
  `ESC[11~`..`ESC[18~` are F1-F8 (the even ones are shift + their
  partner), plus HOME (`ESC[H`, `ESC[1~`), DEL (`ESC[3~`) and INST
  (`ESC[2~`). While the shell has the keyboard the same sequences
  move the console cursor and scroll as before.
- The serial line has no key up, so four control bytes toggle
  sticky keys instead: **Ctrl+Space (0x00) holds CTRL** (with it
  CTRL+1..8 change the text color), **Ctrl+L (0x0C) holds C=**
  (C=+letter is the lowercase letter, C=+1..8 the colors 9-16),
  **Ctrl+O (0x0F) holds SHIFT** and **Ctrl+6 (0x1E) pulses
  RESTORE** on the NMI line. Each prints its state (`ctrl: on`) on
  the serial; in shell mode these bytes are ignored instead of
  ending up in the command line.

The graphics characters of the machine come from the sticky SHIFT,
exactly as on the real keyboard in the default uppercase/graphics
mode: **Ctrl+O, then a letter** types the graphics character
(Shift+A is the spade, Shift+Q the pi, and so on), **Ctrl+O + Ctrl+L
+ a letter** reaches the symbols of the second set, and **Ctrl+O +
Ctrl+L** flips between the graphics and the text character set - the
SHIFT+C= of the real machine. Both sticky keys drop again by
themselves a few frames after the combination (the shell prints
`shift+c=: charset`), so the switch is a one shot and cannot flip
the set back and forth. The `c64 screen` mirror prints graphics
characters as `.` (the framebuffer shows them correctly).

The PRG files of `prg/` are packed by the C++ tool `tools/mkramdisk`
into `sdcard/ramdisk.bin`, a separate file next to `kernel.img`: the Pi
firmware loads it to `0x100000` as `config.txt` says (`ramfsfile`,
`ramfsaddr`) and the kernel reads it from there. **`ramdisk`**
lists the files with their load address and size, **`load
<file.prg>`** copies one into the memory of the running machine -
the first two bytes of a .prg are the load address, a program at
$0801 also gets its end at $2D/$2E so RUN finds it. The machine
should sit at READY while it loads, `RUN` (or `SYS` for machine
code) starts the game in the machine. An image at another address
is selected with `ramdisk <addr>`.

Two digital joysticks can be wired to the GPIO header, one per C64
control port (pin order up, down, left, right, fire, the switch
closes to GND, input with pull-up, active low):

```
port 1 (shares the keyboard matrix, like on the real machine):
  GPIO 17, 18, 22, 23, 24
port 2 (the port most games use):
  GPIO  4,  7,  8,  9, 10
```

The frame loop samples both sticks once per frame, which doubles as
their debounce, and feeds them to CIA1 like the original hardware —
port 1 therefore reads as phantom key presses while a direction is
held, exactly as on a real C64, which is why games use port 2. `joy`
prints the raw pin states for the wiring test; GPIO14/15 (serial
console), 0/1 (ID EEPROM) and 2/3 (I2C) are never touched. The pins
of board-owned signals are left alone too: on a Pi1 Model B rev2
GPIO6 is LAN_RUN (the USB hub/Ethernet reset), which must not be
reconfigured as a joystick input.

## Status

See `PLAN.md` for the milestone plan.

## C64 ROM images

The build needs the three original ROM images in `roms/`:

| File | md5 |
| --- | --- |
| `basic.bin` (BASIC V2, 901226-01) | `57af4ae21d4b705c2991d98ed5c1f7b8` |
| `kernal.bin` (KERNAL, 901227-01) | `1ae0ea224f2b291dafa2c20b990bb7d4` |
| `chargen.bin` (901225-01) | `12a4202f5331d45af846af6c58fba946` |

They are copyrighted and never enter the repository: only
`roms/.gitkeep` and `roms/README.md` are tracked, the history contains
no ROM bytes, and no committed file embeds them. The Makefile wraps the
images with `objcopy -I binary` into data objects for the kernel, so
their bytes only ever exist in the local, gitignored build artifacts
`kernel.elf` and `sdcard/kernel.img`. The host tests load the images at
run time and report `SKIP` when they are missing.

`roms/README.md` says where the images come from, why the exact KERNAL
revision matters (startup colours, the `38911 BASIC BYTES FREE` count
and the golden disassembly tests) and how to verify the md5 sums.
`make` fails with a short hint when a file is missing.

## License

The code in this repository is released into the public domain
(`LICENSE`, The Unlicense). Not covered by it:

- **C64 ROM images** (`roms/`) and **PRG files** (`prg/`): copyright
  Commodore/Cloanto, supplied by the user, never committed.
- `src/libs/CharTool.cpp` contains `doubleToStr()` derived from the
  Arduino `Print::printFloat()` by David A. Mellis, licensed under
  LGPL 2.1; the file keeps its original license header.

The project builds on the three code bases listed under "Related
projects": dd-OS and pi4-irq-SystemTimer are Unlicense like this
repository, the Arduino-C64-Emulator (GPLv3) was used as a reference
for the 6510 instruction set and the C64 memory map.
