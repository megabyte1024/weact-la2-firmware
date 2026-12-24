# Third-party code

The firmware compiles no third-party source. The image contains two functions of the toolchain's C library, `memcpy` and
`memset` from newlib (xPack GNU RISC-V Embedded GCC 15.2.0, newlib 4.5.0.20241231). newlib's code is under several
BSD-style licenses, all collected in its `COPYING.NEWLIB`.

## Flash script

`weact-la2-flash/la2_flash.py` writes an image to a slot of the analyzer. It is a separate program under
GPL-3.0-or-later (text: `weact-la2-flash/LICENSE`), copied from the port of Black Magic Debug to this analyzer, with support
for Windows added.
Its bootloader protocol was taken from WeAct Studio's
[upgrade tool](https://github.com/WeActStudio/CH32H417_LogicAnalyzer_Upgrade), Copyright (C) 2026 WeAct Studio.

No other file of this repository contains code of it. Everything else stays under MIT, so do not copy parts of the script
into other files.

## License texts

License texts of code in the firmware image, copied unchanged, in `licenses/`:

| File | License of |
|---|---|
| `newlib-COPYING.NEWLIB` | newlib, from the toolchain's `distro-info/licenses/newlib-4.5.0.20241231/COPYING.NEWLIB` |
