# C64 ROM images

The three original ROM images belong in this directory, but they are
copyrighted (Commodore/Cloanto) and therefore **not tracked by git**:
this README and `.gitkeep` are the only files here that are part of
the repository.

| File | Content | Size | md5 |
| --- | --- | --- | --- |
| `basic-901226-01.bin` | BASIC V2 | 8192 | `57af4ae21d4b705c2991d98ed5c1f7b8` |
| `kernal-906145-02.bin` | KERNAL, Japanese C64 revision | 8192 | `479553fd53346ec84054f0b1c6237397` |
| `chargen-906143-02.bin` | character generator | 4096 | `cf32a93c0a693ed359a4f483ef6db53d` |

Verify with `md5sum *.bin`.

## Why the exact revision matters

906145-02 is the KERNAL of the Japanese C64. Compared to the common
901227-03 it differs in two visible places:

- the startup colours come from the table at `$ECD9`: cyan/white
  instead of light blue/dark blue, and
- RAMTAS at `$FD90` sets the start of BASIC to `$1000`, so the banner
  prints `36863 BASIC BYTES FREE` instead of 38911.

The host tests and the VICE reference screenshot were verified against
exactly the md5 sums above. Other revisions boot as well, but with
different colours and a different byte count.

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
