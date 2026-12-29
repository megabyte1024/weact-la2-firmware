# Open source firmware for WeAct Studio Logic Analyzer V2

## Features

- Captures at up to 400 MHz on 8 inputs (D0-D7) and at up to 200 MHz on all 16 inputs, streamed for as long as the
  computer's memory lasts.
- Twice the top sample rate of WeAct firmware on D0-D7, and 200 MHz on 16 inputs also on computers where WeAct firmware
  stops after some milliseconds.
- Adjustable logic level of the inputs, 1.0 V to 3.3 V in steps of 0.1 V (default 3.3 V).
- Can be built for any of the three application slots of the analyzer. By default it takes the place of WeAct logic
  analyzer (slot 0); built for slot 2 it installs beside WeAct firmware. WeAct bootloader stays as it is.

Sample rates:

| Inputs used | Sample rates, MHz |
|---|---|
| D0-D7 only | 400, 375, 350, 325, 300, 275, 250, 225 and all rates of the next row |
| any of D8-D15 | 200, 187.5, 175, 162.5, 150, 137.5, 125, 112.5, 100, 75, 50, 40, 25, 20, 10, 8 |

These are the rates over USB 3. With a USB 2.0 cable or port the analyzer works too, more slowly:

| Inputs used | Sample rates over USB 2.0, MHz |
|---|---|
| D0-D7 only | 40, 25, 20, 10, 8 |
| any of D8-D15 | 20, 10, 8 |

## LED

The LED shows the levels of the inputs: every input has its own color, and the colors of all inputs that are high are mixed.
Dark yellow means that all inputs are low. The LED is steady when the analyzer is idle and breathes during a capture. The
command-line tool sets its brightness (see "Command-line tool").

## Host software

This firmware works only with [bitoscope](https://github.com/megabyte1024/bitoscope) and its driver
[bitoscope-weact-la2](https://github.com/megabyte1024/bitoscope-weact-la2). WeAct's PC program (U3LogicAnalyzer) does
not work with it.

## Limits

- USB 2.0 needs High Speed (480 Mbit/s). A port or hub that offers only Full Speed is not enough.
- 400 MHz is far above the 125 MHz that the chip's maker names for this part of the chip. While the analyzer samples at 400 MHz the
  firmware raises the core voltage of the chip to the value the maker gives for higher performance (for up to 70 degrees Celsius around
  the chip). The chip then gets about 20 degrees warmer than at the other rates. This was tested on one analyzer.
- The firmware watches that no samples are missing. If some are, bitoscope reports "analyzer lost samples" and saves nothing.
  Choose 375 MHz then: it needs no raised voltage.
- The button has no function while the firmware runs.
- Tested in slots 0 and 2 only.

## Compatibility

The bitoscope driver works with both firmwares. It recognizes the one that runs by itself and offers its sample rates; in
the device list, project firmware has "(open firmware)" after the name.

| Firmware running | bitoscope with driver bitoscope-weact-la2 | U3LogicAnalyzer |
|---|---|---|
| Project firmware | works, up to 400 MHz | does not work |
| WeAct logic analyzer | works, up to 200 MHz | works |

## Before you start

- **Installing project firmware replaces the application in its slot.** Choose the slot before you build:

  | Slot | Address | Application that is replaced |
  |---|---|---|
  | 0 (default) | `0x08006000` | WeAct logic analyzer |
  | 1 | `0x08052000` | WeAct USB-serial + DAP |
  | 2 | `0x0809E000` | WeAct example, or an application of your own |

  WeAct's images, to install them again, are in the folder `Firmware` of
  [WeAct's repository](https://github.com/WeActStudio/WeActStudio.LogicAnalyzerV2). Keep the image file of an application
  of your own.
- An image runs only from the slot it was built for; the number in its file name says which. Do not write it to another
  slot.
- For the fast sample rates use a USB 3 port and a USB 3 cable. Many USB-C cables carry only USB 2.0.

## Prerequisites

Linux and Windows:

- CMake 3.30 or newer
- Ninja, for the firmware (on Linux also for the command-line tool)
- Git, to clone the repository
- Firmware: xPack GNU RISC-V Embedded GCC (built and tested with 15.2.0), see "Firmware" below
- Command-line tool: a C++23 compiler and libusb-1.0, see below

### Linux

GCC 13 or newer. On Debian-based distributions:

```sh
sudo apt install build-essential git ninja-build pkg-config libusb-1.0-0-dev
```

KDE neon's own CMake is new enough; Ubuntu 24.04's own `cmake` package (3.28) is not, there install a newer one, for
example with `sudo snap install cmake --classic`.

### Windows

CMake, Ninja and Git, for example with winget (then open a new terminal):

```bat
winget install Kitware.CMake
winget install Ninja-build.Ninja
winget install Git.Git
```

Only for the command-line tool:

- Visual Studio 2022 or newer, or its Build Tools, with the "Desktop development with C++" workload
- libusb from vcpkg, here installed into `C:\vcpkg`:

  ```bat
  git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
  C:\vcpkg\bootstrap-vcpkg.bat
  C:\vcpkg\vcpkg install libusb:x64-windows
  ```

## How to compile

The commands for Windows are the same in Command Prompt and PowerShell; the quotes are needed in PowerShell.

```sh
git clone https://github.com/megabyte1024/weact-la2-firmware.git
cd weact-la2-firmware
```

### Firmware

The compiler is the [xPack GNU RISC-V Embedded GCC](https://xpack-dev-tools.github.io/riscv-none-elf-gcc-xpack/)
(`riscv-none-elf-gcc`; the xPack for ARM, `arm-none-eabi-gcc`, does not work). Unpack it in any folder and add its `bin`
folder to your `PATH`. Instead of `PATH`, the environment variable `RISCV_TOOLCHAIN` can name the unpacked folder.

Linux:

```sh
cmake -S firmware -B build-firmware -G Ninja -DCMAKE_TOOLCHAIN_FILE=toolchain.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-firmware
```

Windows:

```bat
cmake -S firmware -B build-firmware -G Ninja "-DCMAKE_TOOLCHAIN_FILE=toolchain.cmake" "-DCMAKE_BUILD_TYPE=Release"
cmake --build build-firmware
```

This builds for slot 0. For another slot add `-DWEACT_LA2_SLOT=1` or `-DWEACT_LA2_SLOT=2` to the first command.

#### Result

The build makes the file to install:

- `build-firmware/own_firmware_slot0.bin`: project firmware for slot 0. For another slot the name has its number.

### Command-line tool

The tool is optional. It starts another slot of the analyzer without its button (see "Back to WeAct firmware") and sets the
brightness of the LED: `la2_tool brightness 50` for 50 % (0 to 100, 0 is off). After a restart of the analyzer it is 20 %
again.

Linux:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Windows:

```bat
cmake -S . -B build "-DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake" "-DCMAKE_CONFIGURATION_TYPES=Release"
cmake --build build --config Release
```

#### Result

- Linux: `build/la2_tool`, the command-line tool.
- Windows: `build\Release\la2_tool.exe`, with `libusb-1.0.dll` beside it. Keep the two files together.

## Install

### What you need

- Linux: script `third_party/weact-la2-flash/la2_flash.py` from this repository, with Python 3, pyusb and pyserial, on
  Debian-based distributions:

  ```sh
  sudo apt install python3-usb python3-serial
  ```

- Windows: the same script, with Python 3 and its packages. In the commands below write `python` instead of `python3`.

  ```bat
  python -m pip install pyusb pyserial libusb-package
  ```

- Instead of the script: WeAct's firmware upgrade tool,
  [CH32H417_LogicAnalyzer_Upgrade](https://github.com/WeActStudio/CH32H417_LogicAnalyzer_Upgrade/releases), or
  U3LogicAnalyzer (Help > FW Update). **Neither has been tried with this firmware yet.** With these, start the bootloader
  first (see "Start the bootloader with the button", or run `la2_flash.py --bootloader`), then write the image to the address
  of its slot (see "Before you start").

### Windows drivers

Script `la2_flash.py` and the command-line tool work with either of two drivers and find out by themselves which one
Windows has chosen: WCH's own driver ("USB CH372/CH375" in Device Manager) or WinUSB. The bootloader needs no driver.

bitoscope needs WinUSB. To install it: start [Zadig](https://zadig.akeo.ie/), choose Options > List All Devices, pick
`LA2 own firmware` (USB ID 1A86 5537), select WinUSB and press Install Driver (or Replace Driver).

### Linux permissions

Allow your user to access the analyzer and its bootloader, for example with a file `/etc/udev/rules.d/60-weact-la2.rules`:

```
SUBSYSTEM=="usb", ATTR{idVendor}=="1a86", ATTR{idProduct}=="5537", TAG+="uaccess"
SUBSYSTEM=="usb", ATTR{idVendor}=="1a86", ATTR{idProduct}=="fe17", TAG+="uaccess"
KERNEL=="hidraw*", ATTRS{idVendor}=="1a86", ATTRS{idProduct}=="fe17", TAG+="uaccess"
```

then `sudo udevadm control --reload` and replug the analyzer.

### Project firmware

```sh
python3 third_party/weact-la2-flash/la2_flash.py --slot 0 build-firmware/own_firmware_slot0.bin
```

For another slot name it with `--slot` and give the image built for it; without `--slot` the script takes slot 1. Connect
only one analyzer. The script starts the bootloader by itself; if it cannot, start it with the button. The analyzer starts
this slot from now on, also after it was unplugged.

Then list the analyzer and capture:

```sh
bitoscope_cli --list-devices
bitoscope_cli -C 0-15 -c samplerate=200m:input_level=1.8 --time 1s -o capture.h5
```

### Back to WeAct firmware

The WeAct application that project firmware has replaced must be installed again, with its image from WeAct's repository.
For WeAct logic analyzer:

```sh
python3 third_party/weact-la2-flash/la2_flash.py --slot 0 SLOT0_CH32H417_Logic_Analyzer_APP_v0.2.bin
```

The applications in the other slots are still in the analyzer. To start one from the computer:

```sh
build/la2_tool restart 2
```

On Windows the command is `build\Release\la2_tool restart 2`.

`restart 1` starts slot 0, `restart 2` slot 1, `restart 3` slot 2 and `restart 0` the bootloader.

Without a computer, and to come back to project firmware: start the bootloader with the button, press the button until the LED blinks in the color of the slot you want (green: slot 0, blue: slot 1, red: slot 2), and
wait 3 seconds. The analyzer starts this slot from then on.

### Start the bootloader with the button

Unplug the analyzer, hold its button while you plug it in again, and release the button when the LED lights up. If you want
to write an image, do not press it again. The analyzer then shows up with USB ID 1A86:FE17.

### If the analyzer offers only 40 MHz or less

It is connected over USB 2.0. Push the plug in fully or turn it over, or use another cable or port. It changes to USB 3 by
itself as soon as it gets a USB 3 connection.

### If the analyzer does not appear

- It shows up with USB ID 1A86:FE17 after about half a minute: it has no working USB connection. Use another cable or
  port.
- It does not show up at all: start the bootloader with the button and install the firmware again.

## License

MIT, see `LICENSE`, except the flash script `third_party/weact-la2-flash/la2_flash.py`: it is a separate program under
GPL-3.0-or-later, see `LICENSE` in its folder.

The firmware image also contains `memcpy` and `memset` from newlib, the C library of the RISC-V toolchain, under newlib's
BSD-style licenses (see `third_party/README.md`). Pass the image on together with the license texts in
`third_party/licenses/`.
