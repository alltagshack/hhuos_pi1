# Pi1 hhuOS

Bare-metal OS on a Raspberry Pi 1 with multi-threading, heap, stack and graphics
(BCM2835 / ARM1176JZF-S, ARMv6, no MMU).

The project combines two code bases:

- **dd-OS** (Raspberry Pi 4, AArch64): the C++ OS API, threading model,
  scheduler ideas, heap, graphics stack and the application threads.
- **pi4-irq-SystemTimer (Pi1 branch)**: the BCM2835 hardware base
  (system timer, legacy interrupt controller, PL011 UART, mailbox
  framebuffer) and the IRQ entry code.
- Apps: shell, help, ps, kill, mem, font size, vesa modi, some graphic apps.
- Bluescreen feature with controle aund quit keys!

![works on real Pi1 and qemu](Screenshot.jpg)

## Related projects

| Project | Source | Role |
| --- | --- | --- |
| dd-OS (Master's thesis, Pi4) | <https://gitlab.com/alltagshack/dd-OS/-/tree/ARMv8/src?ref_type=heads> | OS API, `Thread`/`Scheduler` design, `MM` heap, apps |
| pi4-irq-SystemTimer (Pi1 branch) | <https://github.com/alltagshack/pi4-irq-SystemTimer/tree/someGraphics_pi1> | BCM2835 base, IRQ entry, UART, framebuffer |

## Goals

- Bring the Pi1 IRQ base to C++ with a real preemptive scheduler.
- Save and restore the complete thread context on IRQ entry, using the
  thread's own stack (stack-pointer based context switch).
- Video output to the Pi framebuffer (HDMI/composite); serial console
  for keyboard input and the monitor.

## Layout

```
src/
  startup.S              boot entry, exception vectors, IRQ/SVC/abort entry
  link.ld                linker script (kernel at 0x8000, heap area)
  main.cpp               kernel entry, creates Shell/Interact/ClockApp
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
    SimpleThread         thread with a function pointer as main()
    Semaphore            counting semaphore (PAUSE/OYIELD based)
    BoundedBuffer        producer/consumer buffer on top of it
    CharTool             number/string conversion helpers
    Font, fonts/         font abstraction and the fonts
    Graphics.hpp/.cpp    framebuffer primitives (pixel, line, rect, ...)
    Sprite.hpp, Byte.hpp small helper types
  apps/
    Shell                command shell (serial input)
    Interact             serial console: echo, cursor, escape sequences
    ClockApp             digital clock in the upper right
    VClockApp, AntApp, WormApp, TurmiteApp, GlowFontApp   graphic apps
    CoCountApp           cooperative counting test
    SemCountApp          semaphore counting test
    BufferedFactoryApp   bounded buffer test
    RotEncoderApp        GPIO rotation encoder
  devices/
    CPU.hpp              interrupt control and wait/idle
    Peripherals.hpp      BCM2835 base addresses
    PIT                  system timer as a service routine (10 ms tick)
    GpuMbox              VideoCore mailbox
    Gpio                 GPIO (BCM2835 pull up/down sequence)
    UART0, Serial        PL011 on GPIO14/15 as keyboard replacement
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

- A **window** shows the framebuffer: the text colors of the shell and
  of `mem`, the graphic apps (`graph`, `ant`, `worm`, ...) and the clock.
  These are drawn with `drawString()` and are *not* mirrored, so they
  only exist in that window.
- The **serial console** lands on the terminal and carries a mirror of
  every line printed with `VESA::print()`, so `help`, `ps`, `mem`,
  `coco`, ... can be used directly there. Leave the session with Ctrl-C.

For a headless run (over ssh, in a script) drop the window:

```
make qemu QEMUDISPLAY=none
```

`QEMU`, `QEMUDISPLAY` and `QEMUFLAGS` can all be overridden on the
command line.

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
rev, temp, rate     board revision, CPU temperature, ARM clock rate
mem, new, del       heap information and test allocations
ps, kill            process list and kill a thread
clock, vclock       clock apps
ant, worm, turmite  graphic apps
double 123.45       float operation test
call, break, fault  system call / bluescreen tests
```

## Status

### M0 - Pi1 base in C++

Port the Pi1 system-timer project to C++ classes: UART, system timer,
interrupt controller, GPIO and mailbox. Keep the behaviour identical to
the original C implementation.

Status: done (UART, system timer, LIC; GPIO is part of the UART setup).

### M1 - Context switch and scheduler

- IRQ entry saves LR_irq/SPSR_irq on the interrupted thread's SVC stack
  (SRSDB), switches to SVC mode and pushes r0-r12 plus LR_svc.
- C dispatch runs on a separate exception stack.
- The scheduler stores one stack pointer per thread control block;
  `OS::context` points to the frame of the currently dispatched thread
  and the IRQ epilogue (RFEIA) restores it.
- Round-robin tick driven by system timer compare channel 3 (10 ms).
- The boot context (idle loop) is the first context.

Status: done, verified in QEMU raspi1ap (two demo threads alternate).

### M2 - OS API migration

- Replace AArch64-specific parts (startup, exception model, GIC, MMU).
- Reuse the OS thread, heap and library APIs on 32-bit ARMv6.
- Check pointer-size assumptions.

Status: done. `Thread`, `Scheduler`, `Queue`, `MM`, `MMLinkedList`,
`GpuMbox`, `Graphics`, `Font`, `CharTool` and `VESA` are ported;
`OS::mm` and the global `new`/`delete` use the memory manager. Text
output goes to the framebuffer (640x480, Acorn 8x8 font). The VESA
cursor is protected by a critical section because it holds pixel
coordinates while a line is drawn.

### M2b - Exception framework and OS apps

- `exceptions/`: `ServiceRoutine`, `Dispatcher` (IRQ map over the LIC),
  `Calls` (software interrupt via `svc`), `LIC`, `Bluescreen`,
  `RisingEdge`, `PsDumpCall`, `SysinfoCall`.
- `threads/`: `YieldCall`, `PauseCall`, `OYieldCall`.
- Devices: `PIT` as a service routine (10 ms tick, `stampToTime`),
  `Serial`/`UART0` as keyboard replacement, `Gpio` with the BCM2835
  pull up/down sequence, `Clocks`, `Temperature`, `Revision`, `Power`.
- Apps: `Shell`, `Interact` (serial part only, no PS/2), `ClockApp`,
  the graphic apps (`Ant`, `Worm`, `Turmite`, `VClock`, `GlowFont`) and
  the test apps (`CoCount`, `SemCount`, `BufferedFactory`,
  `RotEncoder`). `LOGO` and `AudioControlApp` are not migrated.
- `main()` follows the structure of the Pi4 project: serial, dispatcher
  and call init, LIC init, scheduler init, memory manager, service
  routine plugins, thread creation, welcome message, `Scheduler::run()`.
- No C library: `-ffreestanding` stays, `std::function` is replaced by
  function pointers (capture-less lambdas only).

Status: done, verified in QEMU raspi1ap (`rev`, `temp`, `mem`, `ps`,
`double`, clock app, cursor and echo on screen).

Known details:

- `Shell::_count` is `volatile` because Interact writes it while the
  shell polls it (OS compiles with `-O0`, which hides this).
- `Semaphore` members are `volatile` for the same reason.
- `VESA::init` sets `SETPXLORDR = 0` (BGR): byte 0 of a pixel is blue,
  which matches the `RGB_24` encoding and the original Pi1 project.
- The bluescreen uses the second half of the double height virtual
  framebuffer (like the Pi4 project), so the application output stays
  visible and `q` switches back.
- `coco` finishes in under a second (90000 increments), `semco` takes
  about 45 s - as documented in OS ("about 1000x slower", every
  `P()` waits for a scheduler tick).



