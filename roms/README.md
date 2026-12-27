# C64 ROM images

The three original ROM images belong in this directory, but they are
copyrighted (Commodore/Cloanto) and therefore **not tracked by git**:
this README and `.gitkeep` are the only files here that are part of
the repository.

| File | Content | Size | md5 |
| --- | --- | --- | --- |
| `basic.bin` | BASIC V2 (901226-01) | 8192 | `57af4ae21d4b705c2991d98ed5c1f7b8` |
| `kernal.bin` | KERNAL (901227-01) | 8192 | `1ae0ea224f2b291dafa2c20b990bb7d4` |
| `chargen.bin` | character generator (901225-01) | 4096 | `12a4202f5331d45af846af6c58fba946` |

Verify with `md5sum *.bin`.

## Why the exact revision matters

The three files above are the standard C64 set: the startup colours
come from the table at `$ECD9` as light blue/dark blue (`0e 06`) and
RAMTAS at `$FD90` sets the start of BASIC to `$0801`, so the banner
prints `38911 BASIC BYTES FREE`.

The KERNAL revision is visible to the tests: the golden disassembly
cases in `tests/dis6502_test.cpp` read bytes from this very image
(`$fd84`, `$ff5b`, `$ff80`), so another revision needs those cases
adjusted. The host tests and the VICE reference screenshot were
verified against exactly the md5 sums above.

## Where to get the images

1. Dump the EPROMs of an original C64 you own (2364/2332 chips).
2. Copy them from the ROM collection of an emulator you already use;
   VICE points to the classic dump archive at zimmers.net
   (`.../cbm/firmware/computers/c64/`), whose files match the md5 sums
   above.
3. An official license from Cloanto (C64 Forever).

## Why nothing here is committed

`.gitignore` keeps every file except this README and `.gitkeep` out of
git, and no ROM byte has ever entered the history. At build time the
Makefile wraps the images with `objcopy -I binary` into data objects
for the kernel, so their bytes only ever exist in the local, gitignored
build artifacts `kernel.elf` and `sdcard/kernel.img`.

Without the images `make` stops with a short hint pointing at this
file; `make test` runs anyway and reports `SKIP` for the ROM golden
tests.

PRG files for the shell command `load` live in `prg/` and follow the
same rule: user-supplied, never committed.
