# Milestone Plan

## References

- dd-OS (Master's thesis, Pi4, AArch64):
  <https://gitlab.com/alltagshack/dd-OS/-/tree/ARMv8/src?ref_type=heads>
- pi4-irq-SystemTimer, Pi1 branch:
  <https://github.com/alltagshack/pi4-irq-SystemTimer/tree/someGraphics_pi1>
- Arduino-C64-Emulator:
  <https://github.com/michalin/Arduino-C64-Emulator>

## M0 - Pi1 base in C++

Port the Pi1 system-timer project to C++ classes: UART, system timer,
interrupt controller, GPIO and mailbox. Keep the behaviour identical to
the original C implementation.

Status: done (UART, system timer, LIC; GPIO is part of the UART setup).

## M1 - Context switch and scheduler

- IRQ entry saves LR_irq/SPSR_irq on the interrupted thread's SVC stack
  (SRSDB), switches to SVC mode and pushes r0-r12 plus LR_svc.
- C dispatch runs on a separate exception stack.
- The scheduler stores one stack pointer per thread control block;
  `OS::context` points to the frame of the currently dispatched thread
  and the IRQ epilogue (RFEIA) restores it.
- Round-robin tick driven by system timer compare channel 3 (10 ms).
- The boot context (idle loop) is the first context.

Status: done, verified in QEMU raspi1ap (two demo threads alternate).

## M2 - dd-OS API migration

- Replace AArch64-specific parts (startup, exception model, GIC, MMU).
- Reuse the dd-OS thread, heap and library APIs on 32-bit ARMv6.
- Check pointer-size assumptions.

Status: done. `Thread`, `Scheduler`, `Queue`, `MM`, `MMLinkedList`,
`GpuMbox`, `Graphics`, `Font`, `CharTool` and `VESA` are ported;
`OS::mm` and the global `new`/`delete` use the memory manager. Text
output goes to the framebuffer (640x480, Acorn 8x8 font). The VESA
cursor is protected by a critical section because it holds pixel
coordinates while a line is drawn.

## M2b - Exception framework and dd-OS apps

- `exceptions/`: `ServiceRoutine`, `Dispatcher` (IRQ map over the LIC),
  `Calls` (software interrupt via `svc`), `LIC`, `Bluescreen`,
  `RisingEdge`, `PsDumpCall`, `SysinfoCall`.
- `threads/`: `YieldCall`, `PauseCall`, `OYieldCall`.
- Devices: `PIT` as a service routine (10 ms tick, `stampToTime`),
  `Serial`/`UART0` as keyboard replacement, `Gpio` with the BCM2835
  pull up/down sequence, `Clocks`, `Temperature`, `Revision`, `Power`.
- Apps: `Shell` and `Interact` (serial part only, no PS/2). The demo
  and test apps migrated first (`ClockApp`, `Ant`, `Worm`, `Turmite`,
  `VClock`, `GlowFont`, `CoCount`, `SemCount`, `BufferedFactory`,
  `RotEncoder`) were dropped again later (`c5abd64`), `LOGO` and
  `AudioControlApp` were never migrated.
- `main()` follows the structure of the Pi4 project: serial, dispatcher
  and call init, LIC init, scheduler init, memory manager, service
  routine plugins, thread creation, welcome message, `Scheduler::run()`.
- No C library: `-ffreestanding` stays, `std::function` is replaced by
  function pointers (capture-less lambdas only).

Status: done, verified in QEMU raspi1ap (`rev`, `mem`, `ps`,
cursor and echo on screen).

Known details:

- `Shell::_count` is `volatile` because Interact writes it while the
  shell polls it (dd-OS compiles with `-O0`, which hides this).
- `Semaphore` members are `volatile` for the same reason.
- `VESA::init` sets `SETPXLORDR = 0` (BGR): byte 0 of a pixel is blue,
  which matches the `RGB_24` encoding and the original Pi1 project.
- The bluescreen uses the second half of the double height virtual
  framebuffer (like the Pi4 project), so the application output stays
  visible and `q` switches back.
- `coco` finished in under a second (90000 increments), `semco` took
  about 45 s - as documented in dd-OS ("about 1000x slower", every
  `P()` waits for a scheduler tick); both apps are gone since
  `c5abd64`.

## M3 - C64 core

- 6510 CPU core with all official opcodes and cycle counting.
- Flat 64 KiB memory, ROM images, exact banking via the CPU port and PLA.
- CIA1/CIA2 (timers, keyboard matrix, TOD clock).
- Minimal VIC-II (raster counter, raster IRQ, registers) so the KERNAL
  IRQ handler and BASIC work.

## M4 - Input and output

- Video: render the C64 screen into the Pi framebuffer. The kernel text
  console (`VESA`) is done and the C64 text mode is rendered (scaled
  by two); bitmap mode, sprites and multicolor text still need to be
  rendered.
- UART: keyboard input (PETSCII to matrix): done - the serial console
  queues every character as a key press into the CIA1 matrix, two
  tildes (`~~`) return to the shell. Terminal escape sequences reach
  the machine as cursor and function keys. Sticky control bytes hold
  what a byte stream cannot carry: `0x00` (Ctrl+Space) = CTRL with
  the color keys 1-8, `0x0C` (Ctrl+L) = C= (lowercase letters,
  colors 9-16), `0x0F` (Ctrl+O) = SHIFT (the graphics characters,
  SHIFT+C= for the character set), `0x1E` (Ctrl+6) = RESTORE on the
  NMI line; each prints its state and the `c64` command lists them.
  Monitor commands.
- PRG loading from the RAM disk: done - `ramdisk` lists the files of
  `sdcard/ramdisk.bin` (name, load address, size), `load <file.prg>`
  copies one into the memory of the running machine. The firmware
  loads the file to 0x100000 (config.txt, ramfsaddr).
- Optional: SD card/FAT driver to replace the embedded RAM disk.

## M5 - Sound (optional)

SID emulation and PWM audio output.
