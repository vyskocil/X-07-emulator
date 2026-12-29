/*
 *  EmulC.h
 *  X-07
 *
 *  Created by Vladimir Vyskocil on 12/02/11.
 *  Copyright 2011 __MyCompanyName__. All rights reserved.
 *
 */
#include <stdint.h>
#include "Z80.h"

#ifdef __cplusplus
extern "C" 
{
#endif

//#define DEBUG_IO 1
//#define DEBUG_T6834 1
//#define DEBUG_TAPE 1
//#define DEBUG_SOUND 1
//#define DEBUG_X720 1
//#define DEBUG_X720_VRAM 1
//#define DEBUG_X720_FULL_VRAM 1

// Speed of the CPU, measured on a real X-07 (Listings/Vitesse2.lst): code in
// RAM and code in ROM both run at 1.92 MHz, without wait states
#define X07_CPU_HZ 1920000UL
// The baud rate generator divides 384 kHz by the value written in ports F2
// and F3. When BIE is set it raises RST B at that rate, and the buzzer plays
// half of it (BEEP counts duration x 19200/divisor RST B: 50 ms per unit).
#define X07_BRG_HZ 384000UL
// The CPU runs in slices of X07_SLICE_CYCLES, then LoopZ80() is called
#define X07_SLICE_CYCLES 1000
// Number of slices that last ms milliseconds
#define SLICES_FOR_MS(ms) ((int)((uint64_t)X07_CPU_HZ * (ms) / X07_SLICE_CYCLES / 1000))

// Period of the LCD cursor blink, in slices
#define CURSOR_BLINK_SPEED SLICES_FOR_MS(1600)

#define NSC800_MEMSIZE 0xFFFF
// RAM area: 8 KB of RAM, the internal 8 KB RAM chip and the RAM of a card
// (ramTop() is the end of the RAM in use)
#define NSC800_RAMSTART 0x0000
#define NSC800_RAMEND 0x3FFF+0x2000
#define NSC800_ROMSTART 0xB000
#define NSC800_ROMEND 0xFFFF

#define XPCARD_ROMSTART 0x6000
#define XPCARD_ROMEND (XPCARD_ROMSTART + 0x2000 - 1)

#define X720_ROMSTART 0xA000
#define X720_ROMEND (X720_ROMSTART + 0x1000 - 1)
#define X720_VRAMSTART 0x8000
#define X720_VRAMEND 0x97FF
// ROM of the SD card commands (X720SD.bin)
#define SDCARD_ROMSTART 0x9800
#define SDCARD_ROMEND 0x9FFF
#define X720_TEXT_COL 32
#define X720_TEXT_ROW 16

#define T6834_MEMSIZE 4096
#define T6834_RAMSTART 0xC000
#define T6834_RAMEND (T6834_RAMSTART + T6834_MEMSIZE - 1)

#define T6834_VRAMSTART 0xE000
#define T6834_VRAMEND (T6834_VRAMSTART + 512 - 1)

// Etat de l'emulateur
typedef	struct _NSC800 {
    uint8_t Mem[NSC800_MEMSIZE];
    Z80 Regs;
    uint16_t IntVect;
    uint8_t isHalted;
} NSC800;

#define T6834ONOFFSLEEPFLAGS 0xC006
#define T6834CURSORONOFF 0xC080
#define T6834KEYBUFSTART 0xC086
#define T6834KEYBUFEND 0xC088
#define T6834SCROLLEND 0xC096
#define T6834SCROLLSTART 0xC09E

#define T6834UDK 0xC800
#define T6834UDK1 0xC800
#define T6834UDK2 0xC82A
#define T6834UDK3 0xC854
#define T6834UDK4 0xC87E
#define T6834UDK5 0xC8A8
#define T6834UDK6 0xC8D2
#define T6834UDK7 0xC900
#define T6834UDK8 0xC92A
#define T6834UDK9 0xC954
#define T6834UDK10 0xC97E
#define T6834UDK11 0xC9A8
#define T6834UDK12 0xC9D2

#define T6834UDC1 0xCA00
#define T6834UDC2 0xCB00
#define T6834KEYBUF 0xCC00
#define T6834KEYBUFLEN 0x100 // 256 bytes - 127 keys
#define T6834SPBUF 0xCE00
#define T6834SPBUFLEN 0x200

typedef struct _T6834 {
    int Reset;
    uint8_t Mem[T6834_MEMSIZE];
    uint8_t BufIn[256];
    int BufInPtr;
    int NbInputs;
    uint8_t In90;
    uint8_t InF0;
    uint8_t InF1;
    uint8_t InF2;
    uint8_t InF3;
    uint8_t InF4;
    uint8_t InF5;
    uint8_t InF6;
    uint8_t InF7;
    uint8_t BufOut[256];
    int BufOutPtr;
    int NbOutputs;
    uint8_t OutF0;
    uint8_t OutF1;
    uint8_t OutF2;
    uint8_t OutF3;
    uint8_t OutF4;
    uint8_t OutF5;
    uint8_t OutF6;
    uint8_t OutF7;
    int SystemCmd;
    int replyPending;       // 1 = a byte for RST A waits for OUT (F5),01
    uint32_t replyCycles;   // CPU cycle counter when it was sent
    int CursorX, CursorY, CursorBlinkCpt;
    time_t BootTime;
    struct tm RefTime;
    struct tm TmpTime;
    uint8_t lockKeys;
    uint8_t repeatKeys; // 1=auto repeat is on
    uint8_t clickOn;    // 1=keyboard emit click sound
    uint8_t keyMode;    // 0=normal 1=kana 2=graph 3=num
    uint8_t shift;      // 1=SHIFT key is pressed
    uint8_t tapeMotor;  // 1=tape motor is on
    uint8_t cmtMode;
    uint16_t soundFreq; // current sound frequency (registers $F2/$F3)
    uint8_t soundOn;    // 1=sound is playing
    uint8_t lcdOn;      // 1=LCD is switched ON
    uint8_t drawUDK;    // 1=UDK are displayed on the 4th LCD line
    uint8_t udkOn;
    uint8_t spOn;       // 1=Start program is ON
    // Tone generator: the divider of F2/F3 is loaded into it when F4 is
    // written with SETBC (bit 7), which restarts its phase
    uint16_t buzzerDiv;   // loaded divider, 0 counts 4096
    uint32_t buzzerPhase; // CPU cycle of its last tick
} T6834;

typedef struct _X720 {
    uint8_t useX720;
    uint8_t isWindowOpen;
    uint8_t grMode;
    uint8_t palette;
    uint8_t CSS0;
    uint8_t graph;
    uint8_t FSR;
    uint8_t page;
    
    uint8_t port80;     // character code latched for the CG ROM
    uint8_t intLatch;   // frame interrupt request, read in bit 6 of 90h
    
    uint32_t rstcFrame;  // X-720 frame of the last RST C
} X720;

typedef struct _X07State {
    NSC800 NSC800;
    T6834 T6834;
    X720 X720;
} X07State, *pX07State;

typedef struct _T6834Op {
    int nbInputs;
    int nbOutputs;
    char *descr;
    void (*fun)(void);
} T6834Op;

// Fonctions exportée
int InitX07(const char *path);

Z80 *Registers(void);
uint8_t *Memory(void);
pX07State State(void);

void StepX07(void);
void RunX07(void);
void setOutZ80Callback(void (*)(uint16_t, uint8_t, char *,  void *), void *);
void setInZ80Callback(void (*)(uint16_t, uint8_t, void *), void *);
void setDebugCallback(void (*)(void *), void *);

void HaltX07(void);
void ResumeX07(void);
void ResetX07(void);
void SoftResetX07(void);
void ResumeFromSleep(void);
// 1 when the X-07 is off (OFF or SLEEP): the ON key switches it on again
int isX07Off(void);

// X-720 TV interface: setX720Enabled() before InitX07(), ReconfigureX07()
// once running plugs or unplugs it and resets the X-07
void setX720Enabled(int enabled);
int isX720Enabled(void);
void ReconfigureX07(int useX720);
// Resets the X-07 (on the emulation thread)
void RestartX07(void);

// Memory: 8 KB of RAM, the internal 8 KB RAM chip (2000h-3FFFh) and a card
// in the slot, whose RAM follows the internal RAM and whose ROM is at 6000h
enum {
    X07_CARD_NONE = 0,
    X07_CARD_XM100,     // XM-100: 4 KB of RAM
    X07_CARD_XM101,     // XM-101: 8 KB of RAM
    X07_CARD_XP140,     // XP-140 Monitor Card: 8 KB of ROM, 4 KB of RAM
    X07_CARD_XP150,     // XP-150 Function Card: 8 KB of ROM, 4 KB of RAM
    X07_CARD_COUNT
};
// Before InitX07(): the RAM chip and the card in place at power on
void setMemoryConfig(int ramChip, int card);
// Folder of the ROMs of the cards (XP140.bin, XP150.bin), instead of the
// resources folder; NULL for the resources folder
void setCardRomPath(const char *path);
int isRamChipInstalled(void);
int insertedCard(void);
// Install or remove the RAM chip: the X-07 is reset
void ReconfigureRamChip(int ramChip);
// Insert a card (X07_CARD_NONE removes it): the X-07 switches off, the card
// is in place when it is switched on again
void ChangeCard(int card);
// Last address of the RAM in use
uint16_t ramTop(void);
// Copy a RAM dump into the RAM in use
void RestoreRam(const uint8_t *data, size_t len);

void T6834Update(void);
void T6834Read(void);
uint16_t T6834DataRead(void);
int T6834DataSend(void);
#ifdef DEBUG_T6834
void T6834LogOutputs(void);
#endif

// Cassette (K7): forWriting=1 creates a blank tape, 0 inserts a tape to read
int insertTape(const char *fileName, int forWriting);
// Rewind the tape; a recorded tape is switched to playback
void rewindTape(void);
void ejectTape(void);

void loadCasFile(const char *filename);
void loadBinFile(const char *filename);
void saveCasFile(const char *filename);
size_t basProgLen(void);

void setPsetCallback(void (*)(int, int));
void setPresetCallback(void (*)(int, int));
void setLcdOffCallback(void (*)(void));
void setLcdOnCallback(void (*)(void));
void setUpdateLcdCallback(void (*)(void));
void setScrollExetCallback(void (*)(int, int));
void setLineClearCallback(void (*)(int));
void setPointCallback(int (*)(int, int));
void setLineCallback(void (*)(int, int, int, int, int));
void setCircleCallback(void (*)(int, int, int));
void setDrawByteCallback(void(*)(int, int, unsigned char));
void setTestKeyCallback(int (*)(int));
void setPlaySoundCallback(void (*)(int));
void setStopSoundCallback(void (*)(void));
void setPlayClicCallback(void (*)(void));
void setOpenX720WindowCallback(void (*)(void));
void setRefreshX720ScreenCallback(void (*)(uint16_t));

void startOrUpdateSound(void);

void ClearBackCursor(void);

void KeyPressed(int);
void ShiftState(int);
void SystemCmd(int);
void StickKey(int, int);
void StrigKey(int);
void Strig1Key(int);

// Keys of the keyboard matrix that type no character: the front ends tell
// when they are pressed and released, for the Test Key command
enum {
    X07_KEY_F1, X07_KEY_F2, X07_KEY_F3, X07_KEY_F4, X07_KEY_F5, X07_KEY_F6,
    X07_KEY_KANA, X07_KEY_GRPH, X07_KEY_NUM, X07_KEY_OFF, X07_KEY_ON,
    X07_KEY_SHIFT, X07_KEY_CTRL,
};
void HoldKey(int key, int isDown);
void SendFuncKey(int n);

void GrphMode(void);
uint16_t translateX720Addr(uint16_t addr);

// Row 0-15 of a character of the X-720 CG ROM, as read on ports 80h-8Fh.
// Without its dump (X720CG.bin), only rows 0-11 of the codes 20h-FFh are
// known: the others read 00h.
uint8_t x720FontRow(uint8_t code, int row);

// MC6847 graphic mode GM2-GM0 (A/G = 1): elements per line and per column,
// and bits per element (1: 2 colors, 2: 4 colors). The elements are read
// from 8000h, bytesPerLine = width * bpp / 8 bytes a line.
typedef struct {
    int width;
    int height;
    int bpp;
} X720GraphicMode;
X720GraphicMode x720GraphicMode(int gm);

// The palettes of the X-720 screens, 4 colors each, in this order
enum {
    X720_PALETTE_TEXT,  // text: dark green, green, dark orange, orange
    X720_PALETTE_MONO,  // 2-color modes: black, green, black, buff
    X720_PALETTE_SET0,  // green, yellow, blue, red
    X720_PALETTE_SET1,  // buff, cyan, magenta, orange
};
#define X720_COLOR(palette, n) ((uint8_t)(4*(palette) + (n)))

// Color set (0 or 1) of a text cell, from its attribute byte, or of a byte of
// a graphic mode. CSS1 of port 90h chooses the set; CSS0 lets bit 1 of the
// attribute, or bit 7 of the graphic byte, change it.
int x720ColorSet(uint8_t byte);
// Color set of the border in a graphic mode: that of the last byte of the
// line (0-191). The right border follows its own line, the left one the line
// above, the top and the bottom line 191.
int x720BorderSet(int line);

// Snow of the X-720 (off by default): a CPU access to the VRAM or to the CG
// ROM while the MC6847 displays the picture shows the CPU's byte instead of
// its own, in a bar on the line being displayed, for one frame.
// x720SnowBars() copies the bars of the last frame and returns their number.
#define X720_SNOW_MAX 4096
enum { X720_SNOW_BYTE, X720_SNOW_ATTRIBUTE, X720_SNOW_CGROM };
typedef struct {
    uint8_t line;    // line of the picture, 0-191
    uint8_t column;  // position on the line, 0-31, in 1/32 of its width
    uint8_t value;   // byte the MC6847 got
    uint8_t kind;    // from 8000h-8FFFh, 9000h-97FFh or the CG ROM
} X720SnowBar;
void setX720Snow(int enabled);

// The folder of the host whose .cas files LOAD"SD:NAME", SAVE"SD:NAME" and
// @DIR use, NULL for no SD card. It can be changed at any time.
void setSdFolder(const char *path);

// ROM of these commands, wanted by default: setSdRomEnabled() before InitX07(),
// ReconfigureSdRom() once running adds or removes it and resets the X-07
void setSdRomEnabled(int enabled);
void ReconfigureSdRom(int enabled);
int isX720SnowEnabled(void);
int x720SnowBars(X720SnowBar *bars, int max);
// The dots of a bar, from x = 8 * column, as X720_COLOR() values. Returns
// their number, 8 or 16.
int x720SnowDots(const X720SnowBar *bar, uint8_t colors[16]);

int LoadState(char *);
int SaveState(char *);
#ifdef __cplusplus
}
#endif
