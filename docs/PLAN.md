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
- C dispatch runs on a separate IRQ stack.
- The scheduler stores one stack pointer per thread control block and
  returns the next thread's pointer to the IRQ epilogue (RFEIA).
- Round-robin tick driven by system timer compare channel 3.
- Slot 0 is the boot/idle context.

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

## M3 - C64 core

- 6510 CPU core with all official opcodes and cycle counting.
- Flat 64 KiB memory, ROM images, exact banking via the CPU port and PLA.
- CIA1/CIA2 (timers, keyboard matrix, TOD clock).
- Minimal VIC-II (raster counter, raster IRQ, registers) so the KERNAL
  IRQ handler and BASIC work.

## M4 - Input and output

- Video: render the C64 screen into the Pi framebuffer. The kernel text
  console (`VESA`) is done; the C64 screen (text mode first, then
  bitmap and sprites) still needs to be rendered.
- UART: keyboard input (PETSCII to matrix) and monitor commands.
- PRG loading from the RAM disk (`load <file.prg>`).
- Optional: SD card/FAT driver to replace the embedded RAM disk.

## M5 - Sound (optional)

SID emulation and PWM audio output.
