# Bundled toolchain

The toolchain is downloaded into this directory and is not tracked by git.
Only this description is checked in.

- Name: xPack GNU Arm Embedded GCC
- Version: 15.2.1-1.1 (GCC 15.2.1, 2025-12-03)
- Host: x86_64 Linux
- Target: `arm-none-eabi` (bare-metal ARM, EABI)
- Archive: `xpack-arm-none-eabi-gcc-15.2.1-1.1-linux-x64.tar.gz`
- Source: <https://github.com/xpack-dev-tools/arm-none-eabi-gcc-xpack/releases/tag/v15.2.1-1.1>
- Extracted to: `toolchain/xpack-arm-none-eabi-gcc-15.2.1-1.1/`
- Project CPU: ARM1176JZF-S (Raspberry Pi 1, BCM2835, ARMv6)

The `Makefile` uses:

```
TOOLCHAIN ?= $(CURDIR)/toolchain/xpack-arm-none-eabi-gcc-15.2.1-1.1
```

To restore the toolchain, download the archive from the release page above
and extract it in this directory.
