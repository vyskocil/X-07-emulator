# Canon X-07 emulator — Windows version (SDL3)

This folder is the front end of the emulator for Windows, written in C with
[SDL3](https://www.libsdl.org) (zlib license). It shares the emulator core
with the macOS and iOS apps (`Common/EmulC.c`, `Z80/`) and builds with open
source tools only: MinGW-w64 (GCC) and CMake. It also builds on Linux and
macOS, without the menu bar.

## Building on Windows with MSYS2

1. Install [MSYS2](https://www.msys2.org), open the **UCRT64** shell and
   install the tools:

   ```bash
   pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-sdl3
   ```

2. From the root of the repository:

   ```bash
   cmake -S SDL -B build-windows -G "MinGW Makefiles"
   cmake --build build-windows
   ```

`build-windows` then holds `X-07.exe`, `SDL3.dll` and the ROMs in `roms/`.
Copy the three together to run the emulator on another PC.

## Cross-compiling from macOS or Linux

1. Install MinGW-w64 (`brew install mingw-w64` on macOS,
   `apt install gcc-mingw-w64-x86-64` on Debian/Ubuntu) and CMake.
2. Download `SDL3-devel-3.x.y-mingw.tar.gz` from the
   [SDL releases](https://github.com/libsdl-org/SDL/releases) and extract it.
3. From the root of the repository:

   ```bash
   cmake -S SDL -B build-windows -DCMAKE_TOOLCHAIN_FILE=SDL/mingw-w64-x86_64.cmake \
         -DCMAKE_PREFIX_PATH=/path/to/SDL3-3.x.y/x86_64-w64-mingw32
   cmake --build build-windows
   ```

## Building for macOS or Linux

With SDL3 installed (`brew install sdl3`, or your Linux distribution's
package):

```bash
cmake -S SDL -B build-sdl
cmake --build build-sdl
```

## Using the emulator

| PC key | X-07 key |
| --- | --- |
| Esc (or F11) | ON / BREAK |
| F12 | OFF |
| F1 – F5 | F1 – F5 (F6 – F10 with Shift) |
| F6 | STRIG |
| F7 | GRPH |
| Insert | INS |
| Delete | DEL |
| Home | HOME (CLR with Shift) |
| Arrows, Space | arrows and joystick, STRIG1 |

Letters and symbols follow the layout of the PC keyboard. Like on the X-07,
letters are typed upper case by default, and lower case with Shift.

The menus (Windows) and their shortcuts:

- **File**: Open a `.cas`, `.bin` (loaded at 2000h) or RAM `.dump` file
  (Ctrl+O), save the BASIC program as `.cas` (Ctrl+S), dump the RAM.
- **Tape**: insert a tape to read with `CLOAD` or `LOAD"CASI:name"` (Ctrl+T),
  a blank tape to write with `CSAVE` or `SAVE"CASO:name"` (Ctrl+Shift+T),
  rewind it (Ctrl+R, a recorded tape is then played back) or eject it (Ctrl+E).
- **Setup**: plug or unplug the X-720 TV interface. The X-07 is reset and
  the choice is saved in `%APPDATA%\bleuazur\X-07\X-07.ini`. Enable or
  disable the ROM of the SD card commands (the X-07 is reset), choose the folder
  of the SD card that `LOAD"SD:NAME"`, `SAVE"SD:NAME"` and `@DIR` use (Ctrl+D),
  or remove the card (Ctrl+Shift+D); the choice is saved in the same file.
- **Machine**: ON, OFF and show the X-720 screen again after closing it.

## Credits

- The Z80 CPU emulation (`Z80/`) is the portable Z80 emulator by Marat
  Fayzullin, Copyright (C) 1994-1997. It may not be distributed
  commercially. It was changed for the NSC800 interrupts of the X-07 and
  to count the CPU cycles of every instruction.
- [SDL3](https://www.libsdl.org) is distributed under the zlib license.
