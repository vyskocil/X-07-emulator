# Canon X-07 emulator

An emulator of the Canon X-07, a 1983 pocket computer built around an NSC800
CPU (a CMOS Z80) and a T6834 sub-CPU that drives the LCD, the keyboard and
the clock. It runs on macOS, iOS and Windows.

![The macOS app with the X-720 TV screen in 4-color graphic mode](Images/screenshot-macos.webp)

It emulates:

- the NSC800 CPU, at the speed of a real X-07, with its RST A/B/C interrupts;
- the T6834 sub-CPU: 120x32 LCD, keyboard buffer and keyboard matrix,
  clock, user defined keys and characters, sound and BEEP;
- the cassette interface: `CLOAD`, `CSAVE`, `LOAD"CASI:"`, `SAVE"CASO:"`
  with `.cas` tape files;
- its memory: 8 KB of RAM, the internal 8 KB RAM chip and the cards
  XM-100 (4 KB of RAM), XM-101 (8 KB of RAM), XP-140 Monitor Card and XP-150
  Function Card (8 KB of ROM and 4 KB of RAM);
- the X-720 TV interface, in a second window: its text modes and the
  graphic modes of its MC6847, with the video frame timing.

[The Canon X-720 TV interface](Docs/X-720.md) describes its hardware and
how the NSC800 addresses it: memory map, I/O ports, frame interrupt,
character generator and video RAM.

## ROMs

The ROMs of the X-07 belong to Canon and are not part of this repository.
Copy your own dumps into the `Roms/` folder before building:

| File | Size | Content |
| --- | --- | --- |
| `X07.bin` | 20 KB | X-07 BASIC and system ROM, at B000h |
| `XP140.bin` | 8 KB | XP-140 Monitor Card ROM, at 6000h |
| `X720.bin` | 4 KB | X-720 TV interface ROM, at A000h |
| `X720CG.bin` | 4 KB | X-720 character generator ROM (optional: without it, the characters 00h-1Fh and the hiragana of the graphic modes are blank) |
| `XP150.bin` | 8 KB | XP-150 Function Card ROM, at 6000h |

The iOS app does not take the card ROMs from `Roms/`: copy `XP140.bin` and
`XP150.bin` into the X-07 iOS folder of the Files app (On My iPhone). Its
Memory Card menu offers a ROM card only when its file is there.

## Building

### macOS and iOS

Open `X-07.xcodeproj` in Xcode and build the `X-07` scheme (macOS 12 or
later) or the `X-07 iOS` scheme (iOS 16.6 or later).

### Windows

The Windows version is a C front end built with SDL3 and MinGW-w64, natively
with MSYS2 or cross-compiled from macOS or Linux. It also builds on Linux and
macOS. See [SDL/README.md](SDL/README.md).

## Using the emulator

- **File**: open a `.cas` program, a binary `.bin` file (loaded at 2000h,
  run it with `EXEC&H2000`) or a RAM `.dump`; save the BASIC program as a
  `.cas` file; dump the RAM.
- **Tape**: insert a tape to read or a blank tape to write, rewind it, eject
  it.
- **Setup**: install or remove the internal 8K bytes RAM chip (the X-07 is
  reset), insert or remove a card (the X-07 switches off: switch it on again
  with ON; the X-07 asks "Create system?" when its RAM has changed), plug or
  unplug the X-720 TV interface (the X-07 is reset), show the snow that the
  real X-720 makes when a program accesses its video RAM during the display
  (off by default; on iOS, in the side menu). The XP-140 and XP-150 cards
  are listed when their ROM is in `Roms/`.

The PC keyboard is mapped to the X-07 keyboard. Like on the X-07, letters are
typed upper case by default and lower case with Shift. On macOS the keys of
the X-07 that a Mac keyboard lacks (F6/STRIG, GRPH, ON, OFF...) are on the
picture of the X-07 in the window. The Windows key mapping is in
[SDL/README.md](SDL/README.md).

## Folders

- `Common/`: the emulator core in C (`EmulC.c`), shared by every app, and its
  Swift wrapper for macOS and iOS.
- `Z80/`: the Z80 CPU emulation, with the NSC800 interrupts.
- `MacOS/`, `X-07 iOS/`: the macOS and iOS apps.
- `SDL/`: the Windows (and Linux) front end.
- `Listings/`: BASIC test programs.

## License

The emulator is distributed under the GNU General Public License v3.0, see
[LICENSE](LICENSE), except the `Z80/` folder.

The Z80 CPU emulation in `Z80/` is the portable Z80 emulator by Marat
Fayzullin, Copyright (C) 1994-1997, under its own license: it may not be
distributed commercially. It was changed for the NSC800 interrupts of the
X-07 and to count the CPU cycles of every instruction.

## Credits

- Z80 emulation: Marat Fayzullin.
- [SDL3](https://www.libsdl.org) (zlib license) for the Windows version.
- The keyboard matrix of the X-07 comes from the book "Les mystères du
  X-07".
