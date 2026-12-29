/*
 *  EmulC.c
 *  X-07
 *
 *  Created by Vladimir Vyskocil on 12/02/11.
 *  Copyright 2011 __MyCompanyName__. All rights reserved.
 *
 */

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>
#include <pthread.h>
#include "sd_port.h"
#include "Z80.h"
#include "EmulC.h"
#include "defines.h"
#include "X720Fonts.h"

#ifdef _WIN32
// The Windows sleep granularity (~15.6 ms) would slow the emulation down a
// lot: the Windows front end provides an accurate sleep
void X07SleepMicroseconds(unsigned int us);
#define usleep(us) X07SleepMicroseconds(us)
#endif

// State of the emulator (RAM, CPU registers, ...)
static X07State X07;
static void syncBuzzer(void);
static int buzzerRunning(void);

// Set by ResumeFromSleep() when the ON key powers the CPU on again,
// handled by the emulation thread in LoopZ80()
static volatile int PowerOnRequest = 0;
static void PowerOnCPU(void);

// X-720 TV interface wanted by the user, applied by InitX07() or by the
// reset ReconfigureX07() asks the emulation thread to do in LoopZ80()
#if TARGET_OS_IPHONE
static int X720Wanted = 0;
#else
static int X720Wanted = 1;
#endif
static volatile int ReconfigureRequest = 0;
static void applyX720Config(void);

// Memory configuration: the one wanted by the user, applied by InitX07(),
// by the reset ReconfigureRamChip() asks for, or at the next power on after
// ChangeCard(), and the one in use
static int RamChipWanted = 1;
static int CardWanted = X07_CARD_NONE;
static volatile int CardChangeRequest = 0;
static int RamChip = 1;
static int Card = X07_CARD_NONE;
// End of the RAM in use: the whole RAM area until InitX07() applies the
// configuration
static uint16_t RamTop = NSC800_RAMEND;
static void applyMemoryConfig(void);

// Emulated cassette (K7). A .cas file is the raw stream of bytes sent to or
// received from the T6834 UART while it is in tape mode.
typedef struct _Tape {
    FILE *file;
    char *fileName;
    int forWriting;     // 1 = blank tape for SAVE/CSAVE, 0 = tape to LOAD/CLOAD
    int endReported;    // the end of the tape was already logged
} Tape;
static Tape TapeDeck;
static pthread_mutex_t TapeLock = PTHREAD_MUTEX_INITIALIZER;

// The ROM X720SD.bin (LOAD"SD:NAME", SAVE"SD:NAME", @DIR) is loaded at 9800h.
// Its ports 9Ch and 9Dh read and write the .cas files of a folder of the host
// (sd_port.c), which the user can change while the emulation thread uses it.
static int SdRomWanted = 1;
static int SdRomLoaded = 0;
static void applySdConfig(void);
static pthread_mutex_t SdLock = PTHREAD_MUTEX_INITIALIZER;

static int isSdPort(uint16_t port) {
    return SdRomLoaded && (port == 0x9C || port == 0x9D);
}

static void resetSdPort(void) {
    pthread_mutex_lock(&SdLock);
    sdPortReset();
    pthread_mutex_unlock(&SdLock);
}

// The folder that plays the SD card, NULL for no card
void setSdFolder(const char *path) {
    pthread_mutex_lock(&SdLock);
    sdPortSetFolder(path);
    pthread_mutex_unlock(&SdLock);
}

// Minimum free room in the ROM serial ring buffer to deliver a byte
#define TAPE_RX_MIN_FREE 2

static int tapeReceiveByte(void);
static int tapeIsRunning(void);
static void tapeSendByte(uint8_t data);

static void T6834Default(void);
static void T6834Dummy(void);
static void T6834Locate(void);
static void T6834Home(void);
static void T6834LocateClose(void);
static void T6834WriteChar(void);
static void T6834ReadChar(void);
static void T6834ScanRight(void);
static void T6834ScanLeft(void);
static void T6834LcdOn(void);
static void T6834LcdOff(void);
static void T6834OnState(void);
static void T6834OffRequest(void);
static void T6834RamRead(void);
static void T6834RamWrite(void);
static void T6834ScrollSet(void);
static void T6834ScrollExet(void);
static void T6834LineClear(void);
static void T6834Cls(void);
static void T6834Point(void);
static void T6834Pset(void);
static void T6834Preset(void);
static void T6834Line(void);
static void T6834LineBitRead(void);
static void T6834Circle(void);
static void T6834Peor(void);
static void T6834CursorOn(void);
static void T6834CursorOff(void);
static void T6834ReadUDC(void);
static void T6834WriteUDC(void);
static void T6834UDCInit(void);
static void T6834TimeCall(void);
static void T6834TimeSet(void);
static void T6834UDKWrite(void);
static void T6834UDKRead(void);
static void T6834SPWrite(void);
static void T6834SPRead(void);
static void T6834UDKInit(void);
static void T6834RequestSleep(void);
static void T6834Stick(void);
static void T6834Strig(void);
static void T6834Strig1(void);
static void T6834KeyBufferClear(void);
static void T6834LockKeys(void);
static void T6834UnlockKeys(void);
static void T6834TestChr(void);
static void T6834TestKey(void);
static void T6834RepeatKeyOn(void);
static void T6834RepeatKeyOff(void);
static void T6834ClickOff(void);
static void T6834ClickOn(void);
static void T6834ShowUDK(void);
static void T6834HideUDK(void);
static void T6834UDKOn(void);
static void T6834UDKOff(void);
static void T6834SpOn(void);
static void T6834SpOff(void);
static void T6834TimeCheck(void);
static void T6834DayOfWeek(void);

/* Arrow keys
 * none         : 0
 * up           : 1
 * up + right   : 2
 * right        : 3
 * right + down : 4
 * down         : 5
 * down + left  : 6
 * left         : 7
 * up + left    : 8
 */
static int stickKeyValue = 0x30;

/* F6 key
 * pushed   : 0x00
 * released : 0xFF
 */
static int strigKeyValue = 0xFF;

/* Spacebar key
 * pushed   : 0x00
 * released : 0xFF
 */
static int strig1KeyValue = 0xFF;


static T6834Op T6834Ops[] = {
	{1,0,"Dummy",T6834Dummy},                   // 0x00
	{1,8,"Time Call",T6834TimeCall},            // 0x01
	{1,1,"Stick",T6834Stick},                   // 0x02
	{1,1,"Strig",T6834Strig},                   // 0x03
	{1,1,"Strig1",T6834Strig1},                 // 0x04
	{3,1,"Ram Read",T6834RamRead},              // 0x05
	{4,0,"Ram Write",T6834RamWrite},            // 0x06
	{3,0,"Scroll Set",T6834ScrollSet},          // 0x07
	{1,0,"Scroll Exet",T6834ScrollExet},        // 0x08
	{2,0,"Line Clear",T6834LineClear},          // 0x09
	{9,0,"Time Set",T6834TimeSet},              // 0x0A
	{1,0,"Day of Week",T6834DayOfWeek},         // 0x0B
	{9,0,"Alarm Set",T6834Default},             // 0x0C
	{1,0,"Buzzer Off",T6834Default},            // 0x0D
	{1,0,"Buzzer On",T6834Default},             // 0x0E
	{2,120,"Line Bit Read", T6834LineBitRead},  // 0x0F
	{3,1,"Point",T6834Point},                   // 0x10
	{3,0,"Pset",T6834Pset},                     // 0x11
	{3,0,"Preset",T6834Preset},                 // 0x12
	{3,0,"Peor",T6834Peor},                     // 0x13
	{5,0,"Line",T6834Line},                     // 0x14
	{4,0,"Circle",T6834Circle},                 // 0x15
	{-1,0,"Write UDK",T6834UDKWrite},           // 0x16
	{2,-1,"Read UDK",T6834UDKRead},             // 0x17
	{1,0,"UDK On",T6834UDKOn},                  // 0x18
	{1,0,"UDK Off",T6834UDKOff},                // 0x19
	{10,0,"Write UDC",T6834WriteUDC},           // 0x1A
	{2,8,"Read UDC",T6834ReadUDC},              // 0x1B
	{1,0,"UDC Init",T6834UDCInit},              // 0x1C
	{-1,0,"Write Start Program",T6834SPWrite},  // 0x1D
	{-1,0,"Write SP Cont",T6834Default},        // 0x1E
	{1,0,"SP On",T6834SpOn},                    // 0x1F
	{1,0,"SP Off",T6834SpOff},                  // 0X20
	{1,-1,"SP Read",T6834SPRead},               // 0x21
	{1,1,"On State",T6834OnState},              // 0x22
	{1,0,"Off Request",T6834OffRequest},        // 0x23
	{4,0,"Locate",T6834Locate},                 // 0x24
	{1,0,"Cursor On",T6834CursorOn},            // 0x25
	{1,0,"Cursor Off",T6834CursorOff},          // 0x26
	{3,1,"Test Key", T6834TestKey},             // 0x27
	{2,1,"Test Chr",T6834TestChr},              // 0x28
	{1,0,"Reset seconds",T6834Default},         // 0x29
	{2,0,"Set Date Data",T6834Default},         // 0x2A
	{1,0,"Lcd Off",T6834LcdOff},                // 0x2B
	{1,0,"Lcd On",T6834LcdOn},                  // 0x2C
	{1,0,"Key Buffer Clear",T6834KeyBufferClear},   // 0x2D
    {1,0,"Cls Screen",T6834Cls},                // 0x2E
	{1,0,"Home",T6834Home},                     // 0x2F
	{1,0,"Show UDK",T6834ShowUDK},              // 0x30
	{1,0,"Hide UDK",T6834HideUDK},              // 0x31
	{1,0,"Repeat Key On",T6834RepeatKeyOn},     // 0x32
	{1,0,"Repeat Key Off",T6834RepeatKeyOff},   // 0x33
	{1,0,"Set Kana",T6834Default},              // 0x34
	{-1,0,"Write UDK Cont",T6834Default},       // 0x35
	{1,8,"Read Alarm",T6834Default},            // 0x36
	{1,1,"Buzer Zero",T6834Default},            // 0x37
	{1,0,"Click Off",T6834ClickOff},            // 0x38
	{1,0,"Click On",T6834ClickOn},              // 0x39
	{1,0,"Locate Close",T6834LocateClose},      // 0x3A
	{1,0,"Unlock Keys",T6834UnlockKeys},        // 0x3B
	{1,0,"Lock Keys",T6834LockKeys},            // 0x3C
	{1,0,"Exec Start Programme",T6834Default},  // 0x3D
    {1,0,"No Exec Start Programme",T6834Default},  // 0x3E
	{1,0,"Request Sleep",T6834RequestSleep},    // 0x3F
	{1,0,"UDK Init",T6834UDKInit},              // 0x40
	{9,0,"Write Char",T6834WriteChar},          // 0x41
	{1,8,"Read Char",T6834ReadChar},            // 0x42
	{3,2,"Scan Right",T6834ScanRight},          // 0x43
	{3,2,"Scan Left",T6834ScanLeft},            // 0x44
	{1,1,"Time Check",T6834TimeCheck},          // 0x45
	{1,1,"Alarm Check",T6834Default}            // 0x46
};

static uint8_t Cursor[][8] = {
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0xF8,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}
};

static uint8_t Fonts[][8] = {
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x20,0x20,0x20,0x20,0x20,0x00,0x20,0x00},
	{0x50,0x50,0x50,0x00,0x00,0x00,0x00,0x00},
	{0x50,0x50,0xF8,0x50,0xF8,0x50,0x50,0x00},
	{0x20,0x78,0xA0,0x70,0x28,0xF0,0x20,0x00},
	{0xC0,0xC8,0x10,0x20,0x40,0x98,0x18,0x00},
	{0x40,0xA0,0xA0,0x40,0xA8,0x90,0x68,0x00},
	{0x10,0x20,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x10,0x20,0x40,0x40,0x40,0x20,0x10,0x00},
	{0x40,0x20,0x10,0x10,0x10,0x20,0x40,0x00},
	{0x00,0x20,0xA8,0x70,0xA8,0x20,0x00,0x00},
	{0x00,0x20,0x20,0xF8,0x20,0x20,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x60,0x20,0x40,0x00},
	{0x00,0x00,0x00,0xF8,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x60,0x60,0x00},
	{0x00,0x08,0x10,0x20,0x40,0x80,0x00,0x00},
	{0x70,0x88,0x98,0xA8,0xC8,0x88,0x70,0x00},
	{0x20,0x60,0x20,0x20,0x20,0x20,0x70,0x00},
	{0x70,0x88,0x08,0x30,0x40,0x80,0xF8,0x00},
	{0x70,0x88,0x08,0x30,0x08,0x88,0x70,0x00},
	{0x10,0x30,0x50,0x90,0xF8,0x10,0x10,0x00},
	{0xF8,0x80,0xF0,0x08,0x08,0x88,0x70,0x00},
	{0x30,0x40,0x80,0xF0,0x88,0x88,0x70,0x00},
	{0xF8,0x08,0x10,0x20,0x40,0x40,0x40,0x00},
	{0x70,0x88,0x88,0x70,0x88,0x88,0x70,0x00},
	{0x70,0x88,0x88,0x78,0x08,0x10,0x60,0x00},
	{0x00,0x60,0x60,0x00,0x60,0x60,0x00,0x00},
	{0x00,0x60,0x60,0x00,0x60,0x20,0x40,0x00},
	{0x10,0x20,0x40,0x80,0x40,0x20,0x10,0x00},
	{0x00,0x00,0xF8,0x00,0xF8,0x00,0x00,0x00},
	{0x40,0x20,0x10,0x08,0x10,0x20,0x40,0x00},
	{0x70,0x88,0x08,0x10,0x20,0x00,0x20,0x00},
	{0x70,0x88,0xB8,0xA8,0xB8,0x80,0x78,0x00},
	{0x70,0x88,0x88,0xF8,0x88,0x88,0x88,0x00},
	{0xF0,0x88,0x88,0xF0,0x88,0x88,0xF0,0x00},
	{0x70,0x88,0x80,0x80,0x80,0x88,0x70,0x00},
	{0xE0,0x90,0x88,0x88,0x88,0x90,0xE0,0x00},
	{0xF8,0x80,0x80,0xF0,0x80,0x80,0xF8,0x00},
	{0xF8,0x80,0x80,0xF0,0x80,0x80,0x80,0x00},
	{0x70,0x88,0x80,0xB8,0x88,0x98,0x68,0x00},
	{0x88,0x88,0x88,0xF8,0x88,0x88,0x88,0x00},
	{0x70,0x20,0x20,0x20,0x20,0x20,0x70,0x00},
	{0x38,0x10,0x10,0x10,0x10,0x90,0x60,0x00},
	{0x88,0x90,0xA0,0xC0,0xA0,0x90,0x88,0x00},
	{0x80,0x80,0x80,0x80,0x80,0x80,0xF8,0x00},
	{0x88,0xD8,0xA8,0xA8,0x88,0x88,0x88,0x00},
	{0x88,0x88,0xC8,0xA8,0x98,0x88,0x88,0x00},
	{0x70,0x88,0x88,0x88,0x88,0x88,0x70,0x00},
	{0xF0,0x88,0x88,0xF0,0x80,0x80,0x80,0x00},
	{0x70,0x88,0x88,0x88,0xA8,0x90,0x68,0x00},
	{0xF0,0x88,0x88,0xF0,0xA0,0x90,0x88,0x00},
	{0x70,0x88,0x80,0x70,0x08,0x88,0x70,0x00},
	{0xF8,0x20,0x20,0x20,0x20,0x20,0x20,0x00},
	{0x88,0x88,0x88,0x88,0x88,0x88,0x70,0x00},
	{0x88,0x88,0x88,0x88,0x88,0x50,0x20,0x00},
	{0x88,0x88,0x88,0x88,0xA8,0xA8,0x50,0x00},
	{0x88,0x88,0x50,0x20,0x50,0x88,0x88,0x00},
	{0x88,0x88,0x50,0x20,0x20,0x20,0x20,0x00},
	{0xF8,0x08,0x10,0x20,0x40,0x80,0xF8,0x00},
	{0x70,0x40,0x40,0x40,0x40,0x40,0x70,0x00},
	{0x88,0x50,0x20,0xF8,0x20,0xF8,0x20,0x00},
	{0x70,0x10,0x10,0x10,0x10,0x10,0x70,0x00},
	{0x20,0x50,0x88,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0xF8,0x00},
	{0x40,0x20,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x70,0x08,0x78,0x88,0x78,0x00},
	{0x80,0x80,0xF0,0x88,0x88,0x88,0xF0,0x00},
	{0x00,0x00,0x70,0x80,0x80,0x80,0x70,0x00},
	{0x08,0x08,0x78,0x88,0x88,0x88,0x78,0x00},
	{0x00,0x00,0x70,0x88,0xF8,0x80,0x78,0x00},
	{0x18,0x20,0x78,0x20,0x20,0x20,0x20,0x00},
	{0x00,0x00,0x78,0x88,0x78,0x08,0xF0,0x00},
	{0x00,0x80,0x80,0xF0,0x88,0x88,0x88,0x00},
	{0x00,0x20,0x00,0x60,0x20,0x20,0x70,0x00},
	{0x10,0x00,0x30,0x10,0x10,0x10,0x60,0x00},
	{0x40,0x40,0x48,0x50,0x60,0x50,0x48,0x00},
	{0x60,0x20,0x20,0x20,0x20,0x20,0x70,0x00},
	{0x00,0x00,0x50,0xA8,0xA8,0xA8,0xA8,0x00},
	{0x00,0x00,0xB0,0x48,0x48,0x48,0x48,0x00},
	{0x00,0x00,0x70,0x88,0x88,0x88,0x70,0x00},
	{0x00,0x00,0xF0,0x88,0xF0,0x80,0x80,0x00},
	{0x00,0x00,0x78,0x88,0x78,0x08,0x08,0x00},
	{0x00,0x00,0x58,0x60,0x40,0x40,0x40,0x00},
	{0x00,0x00,0x78,0x80,0x70,0x08,0xF0,0x00},
	{0x20,0x20,0x78,0x20,0x20,0x20,0x18,0x00},
	{0x00,0x00,0x90,0x90,0x90,0x90,0x68,0x00},
	{0x00,0x00,0x88,0x88,0x88,0x50,0x20,0x00},
	{0x00,0x00,0x88,0x88,0xA8,0xA8,0x50,0x00},
	{0x00,0x00,0xC8,0x30,0x20,0x60,0x98,0x00},
	{0x00,0x00,0x88,0x88,0x78,0x08,0x70,0x00},
	{0x00,0x00,0xF8,0x10,0x20,0x40,0xF8,0x00},
	{0x10,0x20,0x20,0x40,0x20,0x20,0x10,0x00},
	{0x20,0x20,0x20,0x00,0x20,0x20,0x20,0x00},
	{0x40,0x20,0x20,0x10,0x20,0x20,0x40,0x00},
	{0x40,0xA8,0x10,0x00,0x00,0x00,0x00,0x00},
	{0x20,0x00,0x20,0x40,0x80,0x88,0x70,0x00},
	{0x00,0x20,0x70,0xF8,0xF8,0x20,0x70,0x00},
	{0x00,0xD8,0xF8,0xF8,0x70,0x70,0x20,0x00},
	{0x00,0x70,0x70,0xF8,0xF8,0x20,0x70,0x00},
	{0x00,0x20,0x70,0xF8,0xF8,0x70,0x20,0x00},
	{0x00,0x70,0x88,0x88,0x88,0x70,0x00,0x00},
	{0x00,0x70,0xF8,0xF8,0xF8,0x70,0x00,0x00},
	{0x50,0x00,0x70,0x88,0xF8,0x88,0x88,0x00},
	{0x20,0x50,0x20,0x70,0x88,0xF8,0x88,0x00},
	{0x50,0x00,0x70,0x08,0x78,0x88,0x78,0x00},
	{0x40,0x20,0x70,0x08,0x78,0x88,0x78,0x00},
	{0x20,0x88,0x70,0x08,0x78,0x88,0x78,0x00},
	{0x10,0x20,0x70,0x08,0x78,0x88,0x78,0x00},
	{0x20,0x20,0x70,0x08,0x78,0x88,0x78,0x00},
	{0x70,0x08,0x78,0x88,0x78,0x00,0xF8,0x00},
	{0x50,0x00,0x70,0x20,0x20,0x20,0x70,0x00},
	{0x50,0x00,0x00,0x60,0x20,0x20,0x70,0x00},
	{0x40,0x20,0x00,0x60,0x20,0x20,0x70,0x00},
	{0x20,0x88,0x00,0x60,0x20,0x20,0x70,0x00},
	{0x10,0x20,0x00,0x60,0x20,0x20,0x70,0x00},
	{0x50,0x00,0x88,0x88,0x88,0x88,0x70,0x00},
	{0x50,0x00,0x90,0x90,0x90,0x90,0x68,0x00},
	{0x40,0x20,0x90,0x90,0x90,0x90,0x68,0x00},
	{0x20,0x88,0x00,0x90,0x90,0x90,0x68,0x00},
	{0x10,0x20,0x90,0x90,0x90,0x90,0x68,0x00},
	{0x10,0x20,0xF8,0x80,0xF0,0x80,0xF8,0x00},
	{0x50,0x00,0x70,0x88,0xF8,0x80,0x78,0x00},
	{0x40,0x20,0x70,0x88,0xF8,0x80,0x78,0x00},
	{0x20,0x88,0x70,0x88,0xF8,0x80,0x78,0x00},
	{0x10,0x20,0x70,0x88,0xF8,0x80,0x78,0x00},
	{0x50,0x00,0x70,0x88,0x88,0x88,0x70,0x00},
	{0x50,0x00,0x00,0x70,0x88,0x88,0x70,0x00},
	{0x40,0x20,0x00,0x70,0x88,0x88,0x70,0x00},
	{0x38,0x20,0x20,0x20,0xA0,0x60,0x20,0x00},
	{0x00,0x00,0x00,0x00,0x20,0x50,0x20,0x00},
	{0x70,0x40,0x40,0x40,0x40,0x40,0x40,0x00},
	{0x10,0x10,0x10,0x10,0x10,0x10,0x70,0x00},
	{0x00,0x00,0x00,0x00,0x40,0x20,0x10,0x00},
	{0x00,0x00,0x00,0x00,0x20,0x70,0x20,0x00},
	{0xF8,0x08,0xF8,0x08,0x08,0x10,0x20,0x00},
	{0x00,0x00,0xF8,0x08,0x30,0x20,0x40,0x00},
	{0x00,0x00,0x18,0x60,0xA0,0x20,0x20,0x00},
	{0x00,0x00,0x20,0xF8,0x88,0x10,0x20,0x00},
	{0x00,0x00,0xF8,0x20,0x20,0x20,0xF8,0x00},
	{0x00,0x00,0x10,0xF8,0x30,0x50,0x90,0x00},
	{0x00,0x00,0x40,0xF8,0x48,0x50,0x40,0x00},
	{0x00,0x00,0x70,0x10,0x10,0x10,0xF8,0x00},
	{0x00,0x00,0xF0,0x10,0xF0,0x10,0xF0,0x00},
	{0x00,0x00,0xA8,0xA8,0x08,0x10,0x20,0x00},
	{0x00,0x00,0x00,0x70,0x00,0x00,0x00,0x00},
	{0xF8,0x08,0x28,0x30,0x20,0x20,0x40,0x00},
	{0x08,0x10,0x30,0x50,0x90,0x10,0x10,0x00},
	{0x20,0xF8,0x88,0x08,0x08,0x10,0x20,0x00},
	{0xF8,0x20,0x20,0x20,0x20,0x20,0xF8,0x00},
	{0x10,0xF8,0x10,0x30,0x50,0x90,0x10,0x00},
	{0x40,0xF8,0x48,0x48,0x48,0x48,0x98,0x00},
	{0x20,0xF8,0x20,0x20,0xF8,0x20,0x20,0x00},
	{0x78,0x48,0x88,0x08,0x08,0x10,0x20,0x00},
	{0x40,0x78,0x90,0x10,0x10,0x20,0x40,0x00},
	{0xF8,0x08,0x08,0x08,0x08,0x08,0xF8,0x00},
	{0x50,0xF8,0x50,0x50,0x10,0x20,0x40,0x00},
	{0xC0,0x00,0xC8,0x08,0x08,0x10,0xE0,0x00},
	{0xF8,0x08,0x08,0x10,0x20,0x50,0x88,0x00},
	{0x40,0xF8,0x48,0x40,0x40,0x40,0x38,0x00},
	{0x88,0x48,0x08,0x08,0x08,0x10,0x20,0x00},
	{0x78,0x48,0x88,0x38,0x08,0x10,0x20,0x00},
	{0xF8,0x20,0xF8,0x20,0x20,0x40,0x80,0x00},
	{0xA8,0xA8,0xA8,0x08,0x08,0x10,0x20,0x00},
	{0x70,0x00,0xF8,0x20,0x20,0x40,0x80,0x00},
	{0x40,0x40,0x40,0x60,0x50,0x40,0x40,0x00},
	{0x20,0xF8,0x20,0x20,0x20,0x40,0x80,0x00},
	{0x70,0x00,0x00,0x00,0x00,0x00,0xF8,0x00},
	{0xF8,0x08,0x08,0x50,0x20,0x50,0x88,0x00},
	{0x20,0xF8,0x10,0x20,0x70,0xA8,0x20,0x00},
	{0x08,0x08,0x08,0x08,0x10,0x20,0x40,0x00},
	{0x50,0x50,0x50,0x48,0x48,0x48,0x88,0x00},
	{0x80,0x80,0xF8,0x80,0x80,0x80,0x78,0x00},
	{0xF8,0x08,0x08,0x08,0x10,0x20,0x40,0x00},
	{0x40,0xA0,0xA0,0x90,0x10,0x08,0x08,0x00},
	{0x20,0xF8,0x20,0xA8,0xA8,0xA8,0x20,0x00},
	{0xF8,0x08,0x08,0x50,0x20,0x10,0x10,0x00},
	{0xF8,0x00,0x00,0xF8,0x00,0x00,0xF8,0x00},
	{0x20,0x20,0x40,0x40,0x88,0x88,0xF8,0x00},
	{0x08,0x08,0x50,0x20,0x30,0x48,0x80,0x00},
	{0xF8,0x40,0xF8,0x40,0x40,0x40,0x38,0x00},
	{0x40,0xF8,0x48,0x50,0x40,0x40,0x40,0x00},
	{0x70,0x10,0x10,0x10,0x10,0x10,0xF8,0x00},
	{0xF8,0x08,0x08,0xF8,0x08,0x08,0xF8,0x00},
	{0x70,0x00,0xF8,0x08,0x08,0x10,0x20,0x00},
	{0x88,0x88,0x88,0x88,0x08,0x10,0x20,0x00},
	{0x20,0xA0,0xA0,0xA0,0xA0,0xA8,0xB0,0x00},
	{0x80,0x80,0x80,0x88,0x90,0xA0,0xC0,0x00},
	{0xF8,0x88,0x88,0x88,0x88,0x88,0xF8,0x00},
	{0xF8,0x88,0x88,0x08,0x08,0x10,0x20,0x00},
	{0xC0,0x00,0x08,0x08,0x08,0x10,0xE0,0x00},
	{0x40,0x20,0x80,0x40,0x00,0x00,0x00,0x00},
	{0x40,0xA0,0x40,0x00,0x00,0x00,0x00,0x00},
	{0x20,0x88,0x00,0x70,0x88,0x88,0x70,0x00},
	{0x10,0x20,0x00,0x70,0x88,0x88,0x70,0x00},
	{0x00,0x70,0x88,0x88,0x70,0x00,0xF8,0x00},
	{0x50,0x00,0x88,0x50,0x20,0x40,0x80,0x00},
	{0x70,0x88,0x80,0x88,0x70,0x20,0x40,0x00},
	{0x00,0x70,0x80,0x80,0x70,0x20,0x40,0x00},
	{0x70,0x00,0x88,0xC8,0xA8,0x98,0x88,0x00},
	{0x70,0x00,0xB0,0x48,0x48,0x48,0x48,0x00},
	{0xF8,0x88,0x80,0x80,0x80,0x80,0x80,0x00},
	{0xF8,0x88,0x40,0x20,0x40,0x88,0xF8,0x00},
	{0xF8,0x88,0x88,0x88,0x88,0x88,0x88,0x00},
	{0x70,0x88,0x88,0x88,0x88,0x50,0xD8,0x00},
	{0x00,0x68,0x90,0x90,0x90,0x68,0x00,0x00},
	{0x60,0x90,0xB0,0x88,0x88,0xF0,0x80,0x00},
	{0x00,0xC8,0x30,0x20,0x20,0x20,0x20,0x00},
	{0x30,0x48,0xA0,0x90,0x90,0x60,0x00,0x00},
	{0x00,0x70,0x80,0x70,0x80,0x70,0x00,0x00},
	{0x08,0x78,0xA0,0x90,0x90,0x60,0x00,0x00},
	{0x60,0x90,0xF8,0x90,0x90,0x60,0x00,0x00},
	{0x00,0x98,0xA0,0xC0,0xA0,0x98,0x00,0x00},
	{0x40,0x20,0x20,0x20,0x50,0x98,0x00,0x00},
	{0x00,0x90,0x90,0x90,0xE8,0x80,0x80,0x00},
	{0x00,0x70,0x88,0x88,0xB0,0x80,0x80,0x00},
	{0x00,0xF8,0x50,0x50,0x50,0x98,0x00,0x00},
	{0x00,0xF8,0x40,0x40,0x48,0x30,0x00,0x00},
	{0x20,0x70,0xA8,0xA8,0x70,0x20,0x20,0x00},
	{0x00,0xC8,0x30,0x20,0x20,0x60,0x98,0x00},
	{0x00,0x98,0x88,0xA8,0xA8,0xD8,0x00,0x00},
	{0x00,0x88,0x88,0x90,0xA0,0xC0,0x00,0x00},
	{0x18,0x20,0x70,0x20,0x60,0xA0,0x58,0x00},
	{0x20,0x70,0xA8,0xA0,0xA8,0x70,0x20,0x00},
	{0x00,0x20,0x00,0xF8,0x00,0x20,0x00,0x00}
};

static uint16_t UDK[] = {(T6834UDK1-T6834_RAMSTART), (T6834UDK2-T6834_RAMSTART), (T6834UDK3-T6834_RAMSTART),
    (T6834UDK4-T6834_RAMSTART), (T6834UDK5-T6834_RAMSTART), (T6834UDK6-T6834_RAMSTART),
    (T6834UDK7-T6834_RAMSTART), (T6834UDK8-T6834_RAMSTART), (T6834UDK9-T6834_RAMSTART),
    (T6834UDK10-T6834_RAMSTART), (T6834UDK11-T6834_RAMSTART), (T6834UDK12-T6834_RAMSTART)};
    
char *rscPath = NULL;

// Log of the T6834 commands, compiled with DEBUG_T6834: each command the
// T6834 executes writes a line, given to the OUT callback
#ifdef DEBUG_T6834
static char DebugBuffer[100];
#define T6834_LOG(...) snprintf(DebugBuffer, sizeof(DebugBuffer), __VA_ARGS__)
#else
// Never run, but the arguments stay checked and used
#define T6834_LOG(...) do { if (0) printf(__VA_ARGS__); } while (0)
#endif

 
// Callbacks to C++

static void (*PsetCallback)(int, int) = NULL;
void setPsetCallback(void (*cb)(int, int)){
	PsetCallback = cb;
}

static void (*PresetCallback)(int, int) = NULL;
void setPresetCallback(void (*cb)(int, int)){
	PresetCallback = cb;
}

static void (*LineCallback)(int, int, int, int, int) = NULL;
void setLineCallback(void (*cb)(int, int, int, int, int)){
	LineCallback = cb;
}

static void (*CircleCallback)(int, int, int) = NULL;
void setCircleCallback(void (*cb)(int, int, int)){
	CircleCallback = cb;
}

static void (*LcdOffCallback)(void) = NULL;
void setLcdOffCallback(void (*cb)(void)){
	LcdOffCallback = cb;
}

static void (*LcdOnCallback)(void) = NULL;
void setLcdOnCallback(void (*cb)(void)){
	LcdOnCallback = cb;
}

static void (*UpdateLcdCallback)(void) = NULL;
void setUpdateLcdCallback(void (*cb)(void)){
	UpdateLcdCallback = cb;
}

static void (*ScrollExetCallback)(int, int) = NULL;
void setScrollExetCallback(void (*cb)(int, int)){
	ScrollExetCallback = cb;
}

static void (*LineClearCallback)(int) = NULL;
void setLineClearCallback(void (*cb)(int)){
	LineClearCallback = cb;
}

static int (*PointCallback)(int, int) = NULL;
void setPointCallback(int (*cb)(int, int)){
	PointCallback = cb;
}

static void (*DrawByteCallback)(int, int, uint8_t) = NULL;
void setDrawByteCallback(void (*cb)(int, int, uint8_t)) {
    DrawByteCallback = cb;
}

static int (*TestKeyCallback)(int) = NULL;
void setTestKeyCallback(int (*cb)(int)){
    TestKeyCallback = cb;
}

static void (*PlaySoundCallback)(int) = NULL;
void setPlaySoundCallback(void (*cb)(int)){
    PlaySoundCallback = cb;
}

static void (*StopSoundCallback)(void) = NULL;
void setStopSoundCallback(void (*cb)(void)){
    StopSoundCallback = cb;
}

static void (*PlayClicCallback)(void) = NULL;
void setPlayClicCallback(void (*cb)(void)){
    PlayClicCallback = cb;
}

static void (*OpenX720WindowCallback)(void) = NULL;
void setOpenX720WindowCallback(void (*cb)(void)){
    OpenX720WindowCallback = cb;
}

static void (*refreshX720Screen)(uint16_t) = NULL;
void setRefreshX720ScreenCallback(void (*cb)(uint16_t)){
    refreshX720Screen = cb;
}

// Access the T6834 RAM

uint8_t T6834Peek(uint16_t addr){
	if(addr>=T6834_RAMSTART && addr<=T6834_RAMEND){
		return X07.T6834.Mem[addr-T6834_RAMSTART];
	} else {
		return 0;
	}
}

void T6834Poke(uint16_t addr, uint8_t value){
	if(addr>=T6834_RAMSTART && addr<=T6834_RAMEND){
		X07.T6834.Mem[addr-T6834_RAMSTART] = value;
	}
}

uint16_t T6834PeekW(uint16_t addr){
	uint8_t *Mem=X07.T6834.Mem;
	if(addr>=T6834_RAMSTART && addr<T6834_RAMEND){
		return Mem[addr-T6834_RAMSTART]*256 + Mem[addr-T6834_RAMSTART+1];
	} else {
		return 0;
	}
}

void T6834PokeW(uint16_t addr, uint16_t value){
	uint8_t *Mem=X07.T6834.Mem;
	if(addr>=T6834_RAMSTART && addr<T6834_RAMEND){
		Mem[addr-T6834_RAMSTART]   = value >> 8;
		Mem[addr-T6834_RAMSTART+1] = value & 0xFF;
	}
}

void T6834PutKeyInBuf(uint8_t chr){
	uint16_t start = T6834PeekW(T6834KEYBUFSTART);
	uint16_t end = T6834PeekW(T6834KEYBUFEND);
	uint16_t len = (start<=end ? end-start : T6834KEYBUFLEN-start+end);
	// A full ring keeps one free place: start = end means empty
	if(len<T6834KEYBUFLEN-1){
		T6834Poke(end++,chr);
		if(end>=T6834KEYBUF+T6834KEYBUFLEN){
			end = T6834KEYBUF;
		}
		T6834PokeW(T6834KEYBUFEND, end);
	}
}

int T6834NbKeyInBuf(void){
	uint16_t start = T6834PeekW(T6834KEYBUFSTART);
	uint16_t end = T6834PeekW(T6834KEYBUFEND);
	return (start<=end ? end-start : T6834KEYBUFLEN-start+end);
}

int T6834GetKeyFromBuf(void){
	uint16_t start = T6834PeekW(T6834KEYBUFSTART);
	uint16_t len = T6834NbKeyInBuf();
	int key = -1;
	if(len>0){
		key = T6834Peek(start++);
		if(start>=T6834KEYBUF+T6834KEYBUFLEN){
			start = T6834KEYBUF;
		}
		T6834PokeW(T6834KEYBUFSTART, start);
	}
    return key>0 ? key : -1;
}

void T6834ClearKeyBuf(void){
    for(int i=0; i<T6834KEYBUFLEN; i++){
        T6834Poke(T6834KEYBUF+i, 0);
    }
    T6834PokeW(T6834KEYBUFSTART, T6834KEYBUF);
    T6834PokeW(T6834KEYBUFEND, T6834KEYBUF);
}

void SendFuncKey(int n) {
    T6834 *p=&X07.T6834;
    int i=3;
    uint8_t c;
    
    n--;
    int base = n<6 ? T6834UDK1 : T6834UDK7;
    if (n>=6) {
        n -= 6;
    }

    if (p->clickOn) {
        (*PlayClicCallback)();
    }
    
    do {
        c=T6834Peek((uint16_t)(base+0x2A*n + i++));
        if(c){
            T6834PutKeyInBuf(c);
        }
    } while(c || i>=0x2A);
}

__inline static void DrawChrFnt(uint8_t font[8], int x, int y){
	int i,j,xx=x*6,yy=y*8;
	uint8_t m;
	for(j=0; j<8;j++){
		m=0x80;
		for(i=0; i<6;i++){
			if(font[j] & m){
				(*PsetCallback)(xx+i, yy+j);
			} else {
				(*PresetCallback)(xx+i, yy+j);
			}
			m >>= 1;
		}
	}
	
}

// Where the cursor glyph is displayed, CursorShown=0 when it isn't
static int CursorShown = 0, CursorShownX = -1, CursorShownY = -1;

// At power on the LCD lights up when the ROM displays its banner
static int LcdOnAtNextChr = 0;

__inline static void DrawChr(int x, int y, uint8_t c){
	uint8_t *Mem=X07.T6834.Mem;
	uint16_t c16 = c;
	// Char 0 is transparent
	if(c){
		if (LcdOnAtNextChr) {
			LcdOnAtNextChr = 0;
			(*LcdOnCallback)();
		}
		// A char drawn over the displayed cursor replaces it
		if (x == CursorShownX && y == CursorShownY) {
			CursorShown = 0;
		}
		if(c16>=0x80 && c16<=0x9F){
			DrawChrFnt(&Mem[T6834UDC1+(c-0x80)*8-T6834_RAMSTART], x, y);
		} else if (c16>=0xE0u && c16<=0xFF) {
			DrawChrFnt(&Mem[T6834UDC2+(c-0xE0)*8-T6834_RAMSTART], x, y);
		} else {
			DrawChrFnt(&Fonts[c][0], x, y);
		}
	}
}

static void UpdateLcd(void){
	(*UpdateLcdCallback)();
}


__inline static void SaveChr(uint8_t *font, int x, int y){
	int i,j,xx=x*6,yy=y*8;
	uint8_t m;
	for(j=0; j<8;j++){
		m=0x00;	
		for(i=0; i<6;i++){
			m <<= 1;
			if((*PointCallback)(xx+i, yy+j)){
				m |= 4;
			}
		}
		font[j] = m;
	}
}

// Is the cursor glyph still displayed at (x,y), i.e. nothing was drawn over it
// since DrawCursor() displayed it
__inline static int CursorIsDisplayedAt(int x, int y){
	uint8_t cell[8];
	if (!CursorShown || x != CursorShownX || y != CursorShownY) {
		return 0;
	}
	SaveChr(cell, x, y);
	return memcmp(cell, Cursor[1], sizeof(cell)) == 0;
}

__inline static void DrawCursor(int x, int y, int onoff){
	int displayed = CursorIsDisplayedAt(x, y);
	if(onoff){
		// Save what is under the cursor, unless the cursor already hides it
		if (!displayed) {
			SaveChr(Cursor[2], x, y);
		}
		// Display the cursor
		DrawChrFnt(&Cursor[1][0], x, y);
		CursorShown = 1;
		CursorShownX = x;
		CursorShownY = y;
	} else {
		// Display the saved background, unless something was drawn over
		// the cursor meanwhile (e.g. INS writes a space under the cursor)
		if (displayed) {
			DrawChrFnt(&Cursor[2][0], x, y);
		}
		CursorShown = 0;
	}
	UpdateLcd();
}

__inline void ClearBackCursor(void){
    for(int i=0;i<8;i++) {
        Cursor[2][i] = 0;
    }
}


__inline static void DrawUDK(void){
    T6834 *p=&X07.T6834;
    uint8_t *Mem=X07.T6834.Mem;
    uint16_t udk;
    char c;
    int x;
    int y = 3;
    for(int i=0; i<6; i++) {
        udk = UDK[i + (p->shift ? 6 : 0)];
        DrawChrFnt(&Fonts[0x83][0], i*4, y);
        for(int j = 0; j<3; j++) {
            x = 1+i*4+j;
            c = Mem[udk+j];
            DrawChrFnt(&Fonts[c][0], x, y);
        }
    }
}

__inline static void ClearUDK(void){
    (*LineClearCallback)(3);
}

void UDKInit(uint8_t *Mem){
	// UDK par defaults
	strcpy((char *)&Mem[T6834UDK1-T6834_RAMSTART], "tim?TIME$\r");
	strcpy((char *)&Mem[T6834UDK2-T6834_RAMSTART], "cldCLOAD\"");
	strcpy((char *)&Mem[T6834UDK3-T6834_RAMSTART], "locLOCATE ");
	strcpy((char *)&Mem[T6834UDK4-T6834_RAMSTART], "lstLIST ");
	strcpy((char *)&Mem[T6834UDK5-T6834_RAMSTART], "runRUN\r");
	strcpy((char *)&Mem[T6834UDK6-T6834_RAMSTART], "nul");
	strcpy((char *)&Mem[T6834UDK7-T6834_RAMSTART], "dat?DATE$\r");
	strcpy((char *)&Mem[T6834UDK8-T6834_RAMSTART], "csvCSAVE\"");
	strcpy((char *)&Mem[T6834UDK9-T6834_RAMSTART], "prtPRINT ");
	strcpy((char *)&Mem[T6834UDK10-T6834_RAMSTART], "slpSLEEP\r");
	strcpy((char *)&Mem[T6834UDK11-T6834_RAMSTART], "cntCONT\r");
	strcpy((char *)&Mem[T6834UDK12-T6834_RAMSTART], "nul");
}

//
// T6834 functions
//
static void T6834Default(void){
	T6834 *p=&X07.T6834;
	T6834_LOG("T6834 Command : TODO: %s (0x%02X with %d args)\n",
			T6834Ops[p->BufIn[0]].descr, p->BufIn[0], p->NbInputs - 1);
}

static void T6834Dummy(void) {
    T6834 *p=&X07.T6834;
    T6834_LOG("T6834 Command : %s (%02X)\n",
            T6834Ops[p->BufIn[0]].descr, p->BufIn[0]);
}

static void T6834Locate(void){
	T6834 *p=&X07.T6834;
	int x = p->BufIn[1];
	int y = p->BufIn[2];
	char c = p->BufIn[3];
	DrawChr(x,y,c);
	p->CursorX = x;
	p->CursorY = y;
	(*UpdateLcdCallback)();
	if(p->BufIn[3]>31 && p->BufIn[3]<127){
		T6834_LOG("T6834 Command : %s (%d,%d) -> '%c'\n",
				T6834Ops[p->BufIn[0]].descr, p->BufIn[1], p->BufIn[2], p->BufIn[3]);
	} else {
		T6834_LOG("T6834 Command : %s (%d,%d) -> Chr(%d)\n", 
				T6834Ops[p->BufIn[0]].descr, p->BufIn[1], p->BufIn[2], p->BufIn[3]);
	}
}

// Hide the cursor glyph before the cursor moves, so that it doesn't stay on
// the screen at its previous position
static void HideCursor(void){
	T6834 *p=&X07.T6834;
	if (CursorShown) {
		DrawCursor(p->CursorX, p->CursorY, 0);
	}
	p->CursorBlinkCpt = 0;
}

/*
 * Home (0x2F): move the cursor to (0,0)
 */
static void T6834Home(void){
	T6834 *p=&X07.T6834;
	HideCursor();
	p->CursorX = 0;
	p->CursorY = 0;
	T6834_LOG("T6834 Command : %s\n",
			T6834Ops[p->BufIn[0]].descr);
}

/*
 * Locate Close (0x3A): bring the cursor back into the scroll area (the lines
 * set by Scroll Set, 0x07) when Locate (0x24) moved it out of it: to the
 * first line of the area if it is above, to the last one if it is below
 */
static void T6834LocateClose(void){
	T6834 *p=&X07.T6834;
	int first = T6834Peek(T6834SCROLLSTART);
	int last = T6834Peek(T6834SCROLLEND);
	if (last > 3) {
		last = 3;
	}
	if (first > last) {
		first = last;
	}
	HideCursor();
	if (p->CursorY < first) {
		p->CursorY = first;
	} else if (p->CursorY > last) {
		p->CursorY = last;
	}
	if (p->CursorX > 19) {
		p->CursorX = 19;
	}
	T6834_LOG("T6834 Command : %s -> (%d,%d)\n",
			T6834Ops[p->BufIn[0]].descr, p->CursorX, p->CursorY);
}

/*
 * Write Char (0x41): display the 6x8 dots pattern of the 8 bytes that follow
 * (the format of Write UDC, 0x1A: bit 7 is the left dot, bits 1-0 are not
 * used) at the cursor position, then move the cursor to the next position
 * (the start of the next line after the end of a line, the top line after
 * the bottom one)
 */
static void T6834WriteChar(void){
	T6834 *p=&X07.T6834;
	HideCursor();
	if (p->CursorX < 20 && p->CursorY < 4) {
		DrawChrFnt(&p->BufIn[1], p->CursorX, p->CursorY);
		(*UpdateLcdCallback)();
	}
	if (++p->CursorX >= 20) {
		p->CursorX = 0;
		p->CursorY = (p->CursorY + 1) % 4;
	}
	T6834_LOG("T6834 Command : %s\n",
			T6834Ops[p->BufIn[0]].descr);
}

/*
 * Read Char (0x42): reply the 6x8 dots displayed at the cursor position, in
 * the format of Read UDC (0x1B). The blinking cursor is not part of them.
 */
static void T6834ReadChar(void){
	T6834 *p=&X07.T6834;
	if (p->CursorX >= 20 || p->CursorY >= 4) {
		memset(p->BufOut, 0, 8);
	} else if (CursorIsDisplayedAt(p->CursorX, p->CursorY)) {
		memcpy(p->BufOut, Cursor[2], 8);
	} else {
		SaveChr(p->BufOut, p->CursorX, p->CursorY);
	}
	T6834_LOG("T6834 Command : %s\n",
			T6834Ops[p->BufIn[0]].descr);
}

// Scan Right / Scan Left (XP-140 technical guide), used to PAINT: set the dots
// from (x,y) in the direction step until a dot that was already set or the
// edge of the screen. Reply: the number of dots set, then 00h (stopped by a
// set dot), 40h (stopped by the edge of the screen) or 80h (the dot at (x,y)
// was already set).
static void ScanLine(int x, int y, int step){
	T6834 *p=&X07.T6834;
	int count = 0;
	uint8_t status;
	if (x < 0 || x >= 120 || y < 0 || y >= 32) {
		status = 0x40;
	} else if ((*PointCallback)(x, y)) {
		status = 0x80;
	} else {
		for (;;) {
			(*PsetCallback)(x, y);
			count++;
			x += step;
			if (x < 0 || x >= 120) {
				status = 0x40;
				break;
			}
			if ((*PointCallback)(x, y)) {
				status = 0x00;
				break;
			}
		}
		(*UpdateLcdCallback)();
	}
	p->BufOut[0] = (uint8_t)count;
	p->BufOut[1] = status;
}

/*
 * Scan Right (0x43): set the dots from (x,y) to the right
 */
static void T6834ScanRight(void){
	T6834 *p=&X07.T6834;
	ScanLine(p->BufIn[1], p->BufIn[2], 1);
	T6834_LOG("T6834 Command : %s (%d,%d) -> %d dots, %02X\n",
			T6834Ops[p->BufIn[0]].descr, p->BufIn[1], p->BufIn[2], p->BufOut[0], p->BufOut[1]);
}

/*
 * Scan Left (0x44): set the dots from (x-1,y) to the left
 */
static void T6834ScanLeft(void){
	T6834 *p=&X07.T6834;
	ScanLine(p->BufIn[1] - 1, p->BufIn[2], -1);
	T6834_LOG("T6834 Command : %s (%d,%d) -> %d dots, %02X\n",
			T6834Ops[p->BufIn[0]].descr, p->BufIn[1], p->BufIn[2], p->BufOut[0], p->BufOut[1]);
}

static void T6834LcdOn(void){
	T6834 *p=&X07.T6834;
	(*LcdOnCallback)();
	T6834_LOG("T6834 Command : %s (%02X)\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[0]);
}

static void T6834LcdOff(void){
	T6834 *p=&X07.T6834;
	(*LcdOffCallback)();
	T6834_LOG("T6834 Command : %s (%02X)\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[0]);
}

static void T6834OnState(void){
	T6834 *p=&X07.T6834;
	// Renvoie les flags avant de positionner le flag ONSTATE a 0 : la ROM
	// conserve la RAM si le bit 0 est a 1 (le X-07 avait ete eteint par OFF)
	// et reprend le programme si le bit 6 (SLEEP) est a 1
    uint8_t value = T6834Peek(T6834ONOFFSLEEPFLAGS);
	T6834Poke(T6834ONOFFSLEEPFLAGS, (uint8_t)(value & 0xFE));
	if (value & 0x40) {
		// Resuming after SLEEP: the screen comes back as it was
		(*LcdOnCallback)();
	} else {
		// The ROM clears the screen then displays its banner: like on the
		// real X-07 the LCD lights up with the banner, not before
		LcdOnAtNextChr = 1;
	}
    p->BufOut[0] = value;
	T6834_LOG("T6834 Command : %s (%02X) -> %02X\n",
			T6834Ops[p->BufIn[0]].descr, p->BufIn[0], value);
}

static void T6834OffRequest(void){
	T6834 *p=&X07.T6834;
	// Positionne le flag ONSTATE a 1 et le flag SLEEP a 0 : au prochain ON
	// la ROM redemarre au lieu de reprendre un programme mis en SLEEP
	T6834Poke(T6834ONOFFSLEEPFLAGS, (uint8_t)((T6834Peek(T6834ONOFFSLEEPFLAGS) & ~0x40) | 0x01));
	T6834Poke(T6834CURSORONOFF, 0);
	p->CursorBlinkCpt = 0;
	(*LcdOffCallback)();
	T6834_LOG("T6834 Command : %s (%02X)\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[0]);
}

static void T6834RequestSleep(void){
	T6834 *p=&X07.T6834;
	// Positionne les flags ONSTATE et SLEEP a 1
	T6834Poke(T6834ONOFFSLEEPFLAGS, (uint8_t)(T6834Peek(T6834ONOFFSLEEPFLAGS) | 0x41));
	T6834Poke(T6834CURSORONOFF, 0);
	p->CursorBlinkCpt = 0;
	(*LcdOffCallback)();
	T6834_LOG("T6834 Command : %s (%02X)\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[0]);
}

static void T6834RamRead(void){
	T6834 *p=&X07.T6834;
	uint16_t address = p->BufIn[2]*256 + p->BufIn[1];
	uint8_t value;
    if (address == 0xC00E) {
        value = 0x0A;
    } else if (address == 0xD000) {
        /* Battery status OK=0x00, Low battery=0xFF */
        value = 0x00;
    } else {
        value = T6834Peek(address);
    }
	p->BufOut[0] = value;
	T6834_LOG("T6834 Command : %s @ %04X -> %02X\n", 
			T6834Ops[p->BufIn[0]].descr, address, value);
}

static void T6834RamWrite(void){
	T6834 *p=&X07.T6834;
	uint16_t address = p->BufIn[3]*256 + p->BufIn[2];
	uint8_t value = p->BufIn[1];
	T6834Poke(address, value);
    if (address >= T6834_VRAMSTART && address <= T6834_VRAMEND) {
        uint16_t offset = address - 0xE000;
        uint16_t y = offset >> 4;
        uint16_t x = offset - (y<<4);
        (*DrawByteCallback)(x, y, value);
        (*UpdateLcdCallback)();
    }
	T6834_LOG("T6834 Command : %s @ %04X <- %02X\n",
			T6834Ops[p->BufIn[0]].descr, address, value);
}

static void T6834ScrollSet(void){
	T6834 *p=&X07.T6834;
	T6834Poke(T6834SCROLLSTART, p->BufIn[1]);
	T6834Poke(T6834SCROLLEND, p->BufIn[2]);
	T6834_LOG("T6834 Command : %s l1=%d l2=%d\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[1], p->BufIn[2]);
}

// BEL (character 07): beep for BEL_DURATION_MS at BEL_FREQUENCY Hz, unless
// a BEEP is already playing. The sound is stopped by T6834Update().
#define BEL_FREQUENCY       1000
#define BEL_DURATION_MS     100
static uint64_t BelEndMs = 0;

// Frequency of the tone generator heard on the speaker, 0 when it is silent.
// Bit 1 of port F4 switches the speaker on: BEEP 0 and the silences of
// the programs that play music keep the generator running with it off.
static uint16_t SpeakerFreq = 0;

static uint64_t monotonicMs(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec*1000 + ts.tv_nsec/1000000;
}

// X-720 video frame, measured on a French X-720: 314 lines of 228 clocks at
// 3.579545 MHz = 20000 us, 50 Hz. The field sync FS is low during 32 lines
// (2038 us), as in the 262 lines of a NTSC MC6847: the 52 lines more are
// added while FS is high. Bit 7 of IN(90h) reads FS, and its
// falling edge raises RST C when FSR is set. The ROM and the games write the
// VRAM while FS is low.
// The frame is counted in CPU cycles, so that the CPU does as much work per
// frame as the real one, whatever the speed of the emulation.
#define X720_FRAME_US           20000
#define X720_BLANKING_US        2038
#define X720_FRAME_CYCLES       ((uint32_t)((uint64_t)X07_CPU_HZ * X720_FRAME_US / 1000000))
#define X720_BLANKING_CYCLES    ((uint32_t)((uint64_t)X07_CPU_HZ * X720_BLANKING_US / 1000000))

static struct {
    uint32_t frameStart;    // CPU cycle counter at the last falling edge of FS
    uint32_t frameCount;    // number of frames since then
} X720Sync;

// Snow: the CPU accesses the VRAM and the CG ROM without waiting for the
// MC6847. During the display of a line, the VDG then gets the byte of the CPU
// instead of its own, and shows it in a short bar on that line, for one frame.
// FS falls at the end of the last of the 192 lines of the picture, so these
// are taken as the last lines of the frame. On a line, the 32 bytes of 8 dots
// are fetched in 128 clocks, from about clock 52 (an estimate).
// The CPU holds the VRAM for 3 cycles of the real X-07 (1.56 us, 5.6 clocks)
// and the VDG fetches a byte every 4 clocks: it gets the CPU's byte once, or
// twice in 40 % of the cases. The CG ROM is held for less time (twice in 17 %
// of the cases, an estimate).
// The times on a line are counted in tenths of a clock.
#define X720_VDG_HZ             3579545UL
#define X720_CLOCKS_PER_LINE    228
#define X720_LINES_PER_FRAME    314
#define X720_FIRST_PICTURE_LINE (X720_LINES_PER_FRAME - 192)
#define X720_PICTURE_CLOCK      52
#define X720_SNOW_HOLD          56
#define X720_SNOW_HOLD_CG       47

static int SnowEnabled = 0;
static X720SnowBar SnowBars[X720_SNOW_MAX];     // the frame being made
static int SnowCount = 0;
static X720SnowBar SnowShown[X720_SNOW_MAX];    // the last complete frame
static int SnowShownCount = 0;
static pthread_mutex_t SnowLock = PTHREAD_MUTEX_INITIALIZER;

void setX720Snow(int enabled) {
    SnowEnabled = enabled ? 1 : 0;
}

int isX720SnowEnabled(void) {
    return SnowEnabled;
}

int x720SnowBars(X720SnowBar *bars, int max) {
    pthread_mutex_lock(&SnowLock);
    int n = SnowShownCount < max ? SnowShownCount : max;
    memcpy(bars, SnowShown, (size_t)n * sizeof(X720SnowBar));
    pthread_mutex_unlock(&SnowLock);
    return n;
}

// At the end of a frame, its bars replace those of the previous one. The
// screen is drawn again when there are bars to show or to remove.
static void x720SnowNewFrame(void) {
    if (!SnowCount && !SnowShownCount) {
        return;
    }
    pthread_mutex_lock(&SnowLock);
    memcpy(SnowShown, SnowBars, (size_t)SnowCount * sizeof(X720SnowBar));
    SnowShownCount = SnowCount;
    pthread_mutex_unlock(&SnowLock);
    SnowCount = 0;
    if (refreshX720Screen) {
        (*refreshX720Screen)(0);
    }
}

static void x720FrameUpdate(void);
static int x720WideBytes(void);

static void x720SnowBar(uint32_t line, uint32_t column, uint8_t value, uint8_t kind) {
    if (SnowCount < X720_SNOW_MAX) {
        X720SnowBar *bar = &SnowBars[SnowCount++];
        bar->line = (uint8_t)line;
        bar->column = (uint8_t)column;
        bar->value = value;
        bar->kind = kind;
    }
}

// A CPU access to the VRAM or to the CG ROM: the MC6847 gets the CPU's byte
// if it is fetching the picture at that moment
static void x720SnowAccess(uint8_t value, uint8_t kind) {
    if (!SnowEnabled) {
        return;
    }
    x720FrameUpdate();
    uint32_t cycles = X07.NSC800.Regs.Cycles - X720Sync.frameStart;
    uint32_t time = (uint32_t)((uint64_t)cycles * X720_VDG_HZ * 10 / X07_CPU_HZ);
    uint32_t line = time / (10 * X720_CLOCKS_PER_LINE);
    time %= 10 * X720_CLOCKS_PER_LINE;
    if (line < X720_FIRST_PICTURE_LINE || line >= X720_LINES_PER_FRAME
        || time < 10 * X720_PICTURE_CLOCK) {
        return;
    }
    line -= X720_FIRST_PICTURE_LINE;
    time -= 10 * X720_PICTURE_CLOCK;
    
    // The access ends now: the VDG got the CPU's byte at each fetch made
    // since it began. The modes of 16 bytes a line fetch every two columns.
    uint32_t columns = x720WideBytes() ? 2 : 1;
    uint32_t period = 40 * columns;
    uint32_t hold = kind == X720_SNOW_CGROM ? X720_SNOW_HOLD_CG : X720_SNOW_HOLD;
    for (uint32_t fetch = 0; fetch * columns < 32 && fetch * period <= time; fetch++) {
        if (time - fetch * period < hold) {
            x720SnowBar(line, fetch * columns, value, kind);
        }
    }
}

// Move to the current frame. The cycle counter is reset with the CPU: the
// frames start again from there.
static void x720FrameUpdate(void) {
    uint32_t elapsed = X07.NSC800.Regs.Cycles - X720Sync.frameStart;
    if (elapsed >= X720_FRAME_CYCLES) {
        if (elapsed >= 16*X720_FRAME_CYCLES) {
            X720Sync.frameStart = X07.NSC800.Regs.Cycles;
        } else {
            X720Sync.frameStart += elapsed / X720_FRAME_CYCLES * X720_FRAME_CYCLES;
        }
        X720Sync.frameCount++;
        x720SnowNewFrame();
        // The interrupt latch is set at the falling edge of FS while FSR
        // is set, and stays set until port 90h is written with FSR = 0
        if (X07.X720.FSR) {
            X07.X720.intLatch = 1;
        }
    }
}

// FS: 0 during the vertical blanking, at the start of the frame, then 1
// during the active display
static int x720FieldSync(void) {
    x720FrameUpdate();
    return X07.NSC800.Regs.Cycles - X720Sync.frameStart >= X720_BLANKING_CYCLES;
}

static void T6834Bell(void) {
    if (!SpeakerFreq && PlaySoundCallback) {
        (*PlaySoundCallback)(BEL_FREQUENCY);
        BelEndMs = monotonicMs() + BEL_DURATION_MS;
    }
    T6834_LOG("T6834 Command : Bell\n");
}

static void T6834BellUpdate(void) {
    if (BelEndMs && monotonicMs() >= BelEndMs) {
        BelEndMs = 0;
        if (!SpeakerFreq && StopSoundCallback) {
            (*StopSoundCallback)();
        }
    }
}

// Make the speaker play what the tone generator outputs. Called by
// T6834Update(), after the ports F2, F3 and F4 have all been written: a
// program sets the new divider before it switches the speaker off, so the
// tone of a silence must not be heard in between.
static void T6834SpeakerUpdate(void) {
    T6834 *p = &X07.T6834;
    uint16_t freq = p->soundOn && (p->InF4 & 0x02) ? p->soundFreq : 0;

    if (freq == SpeakerFreq) {
        return;
    }
    SpeakerFreq = freq;
    if (freq) {
        // The tone replaces the bell
        BelEndMs = 0;
        if (PlaySoundCallback) {
            (*PlaySoundCallback)(freq);
        }
    } else if (StopSoundCallback) {
        (*StopSoundCallback)();
    }
}

static void T6834ScrollExet(void){
	T6834 *p=&X07.T6834;
	(*ScrollExetCallback)(T6834Peek(T6834SCROLLSTART), 
						  T6834Peek(T6834SCROLLEND));
	T6834_LOG("T6834 Command : %s (%02X)\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[0]);
}

static void T6834LineClear(void){
	T6834 *p=&X07.T6834;
	(*LineClearCallback)(p->BufIn[1]);
	T6834_LOG("T6834 Command : %s line %d\n",
			T6834Ops[p->BufIn[0]].descr, p->BufIn[1]);
}

static void T6834Cls(void){
    T6834 *p=&X07.T6834;
    for(int i=0;i<4;i++){
        (*LineClearCallback)(i);
    }
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}


static void T6834Point(void){
	T6834 *p=&X07.T6834;
	p->BufOut[0] = (*PointCallback)(p->BufIn[1], p->BufIn[2]);
	T6834_LOG("T6834 Command : %s (%d,%d) -> %d\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[1], p->BufIn[2], p->BufOut[0]);
}

static void T6834Pset(void){
	T6834 *p=&X07.T6834;
	(*PsetCallback)(p->BufIn[1], p->BufIn[2]);
	(*UpdateLcdCallback)();
	T6834_LOG("T6834 Command : %s (%d,%d)\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[1], p->BufIn[2]);
}

static void T6834Preset(void){
	T6834 *p=&X07.T6834;
	(*PresetCallback)(p->BufIn[1], p->BufIn[2]);
	(*UpdateLcdCallback)();
	T6834_LOG("T6834 Command : %s (%d,%d)\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[1], p->BufIn[2]);
}

static void T6834Line(void){
	T6834 *p=&X07.T6834;
	(*LineCallback)(p->BufIn[1], p->BufIn[2], p->BufIn[3], p->BufIn[4], 1);
	(*UpdateLcdCallback)();
	T6834_LOG("T6834 Command : %s (%d,%d)-(%d,%d)\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[1], p->BufIn[2], 
			p->BufIn[3], p->BufIn[4]);
}

static void T6834Circle(void){
	T6834 *p=&X07.T6834;
	(*CircleCallback)(p->BufIn[1], p->BufIn[2], p->BufIn[3]);
	(*UpdateLcdCallback)();
	T6834_LOG("T6834 Command : %s (%d,%d)-%d\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[1], p->BufIn[2], p->BufIn[3]);
}

static void T6834Peor(void){
	T6834 *p=&X07.T6834;
	
	if((*PointCallback)(p->BufIn[1], p->BufIn[2]))
		(*PresetCallback)(p->BufIn[1], p->BufIn[2]);
	else	
		(*PsetCallback)(p->BufIn[1], p->BufIn[2]);
	T6834_LOG("T6834 Command : %s (%d,%d)\n", 
			T6834Ops[p->BufIn[0]].descr, p->BufIn[1], p->BufIn[2]);
}

static void T6834CursorOn(void){
	T6834 *p=&X07.T6834;
	T6834Poke(T6834CURSORONOFF, 1);
	p->CursorBlinkCpt = 0;
	DrawCursor(p->CursorX, p->CursorY, 1);
	T6834_LOG("T6834 Command : %s\n", 
			T6834Ops[p->BufIn[0]].descr);
}

static void T6834CursorOff(void){
	T6834 *p=&X07.T6834;
	T6834Poke(T6834CURSORONOFF, 0);
	p->CursorBlinkCpt = 0;
	DrawCursor(p->CursorX, p->CursorY, 0);
	T6834_LOG("T6834 Command : %s\n", 
			T6834Ops[p->BufIn[0]].descr);
}

static void T6834ReadUDC(void){
	T6834 *p=&X07.T6834;
	uint8_t c = p->BufIn[1];
	uint16_t c16 = c;
	uint8_t *ptrChr;
	int i;
	if(c16>=0x80 && c16<=0x9F)
		ptrChr = &p->Mem[T6834UDC1+8*(c-0x80)-T6834_RAMSTART];
	else if (c16>=0xE0 && c16<=0xFF){
		ptrChr = &p->Mem[T6834UDC2+8*(c-0xE0)-T6834_RAMSTART];
	} else {
		T6834_LOG("Warning T6834 Command : %s out of range\n", 
				T6834Ops[p->BufIn[0]].descr);
		return;
	}
	for(i=0; i<8; i++){
		p->BufOut[i] = *(ptrChr+i);
	}
	T6834_LOG("T6834 Command : %s\n", 
			T6834Ops[p->BufIn[0]].descr);
}

static void T6834WriteUDC(void){
	T6834 *p=&X07.T6834;
	uint8_t c = p->BufIn[1];
	uint16_t c16 = c;
	uint8_t *ptrChr;
	int i;
	if(c16>=0x80 && c16<=0x9F)
		ptrChr = &p->Mem[T6834UDC1+8*(c-0x80)-T6834_RAMSTART];
	else if (c16>=0xE0 && c16<=0xFF){
		ptrChr = &p->Mem[T6834UDC2+8*(c-0xE0)-T6834_RAMSTART];
	} else {
		T6834_LOG("Warning T6834 Command : %s out of range\n", 
				T6834Ops[p->BufIn[0]].descr);
		return;
	}
	for(i=0; i<8; i++){
		*(ptrChr+i) = p->BufIn[i+2];
	}
	T6834_LOG("T6834 Command : %s\n", 
			T6834Ops[p->BufIn[0]].descr);
}

static void T6834UDCInit(void){
	T6834 *p=&X07.T6834;
	int i,j;
	for(i=0; i<32; i++){
		for(j=0; j<8; j++){
			T6834Poke((uint16_t)(T6834UDC1+i*8+j), Fonts[i+0x80][j]);
			T6834Poke((uint16_t)(T6834UDC2+i*8+j), Fonts[i+0xE0][j]);
		}
	}
	T6834_LOG("T6834 Command : %s\n", 
			T6834Ops[p->BufIn[0]].descr);
}

/*
 * Line bit read (0x0F)
 */
static void T6834LineBitRead(void){
    T6834 *p=&X07.T6834;
    uint8_t line = p->BufIn[1];
    for(int i=0;i<120;i++){
        p->BufOut[i] = T6834Peek(T6834_VRAMSTART+line*120+i);
    }
    T6834_LOG("T6834 Command : %s line %d\n",
            T6834Ops[p->BufIn[0]].descr, line);
}

/*
 * Time call (0x01)
 */
static void T6834TimeCall(void){
	T6834 *p=&X07.T6834;
	time_t refTime, now, dftime;
	struct tm *tm;
    
	time(&now);
	dftime = (time_t)difftime(now, p->BootTime);
    refTime = mktime(&p->RefTime);
    refTime += dftime;
	tm = localtime(&refTime);
	
	p->BufOut[0] = tm->tm_year >> 8;
	p->BufOut[1] = tm->tm_year & 0xFF;
	p->BufOut[2] = tm->tm_mon + 1;
	p->BufOut[3] = tm->tm_mday;
	p->BufOut[4] = ~(0x40>>(tm->tm_wday - 1));
	p->BufOut[5] = tm->tm_hour;
	p->BufOut[6] = tm->tm_min;
	p->BufOut[7] = tm->tm_sec;
	T6834_LOG("T6834 Command : %s\n",
			T6834Ops[p->BufIn[0]].descr);
}

/*
 * Time set (0x0A)
 */
static void T6834TimeSet(void){
	T6834 *p=&X07.T6834;
	p->TmpTime.tm_sec = p->BufIn[1];
    p->TmpTime.tm_min = p->BufIn[2];
    p->TmpTime.tm_hour = p->BufIn[3];
    p->TmpTime.tm_mday = p->BufIn[5];
    p->TmpTime.tm_mon = p->BufIn[6] - 1;
    p->TmpTime.tm_year = p->BufIn[7] + p->BufIn[8]*256;
    
	T6834_LOG("T6834 Command : %s %02d/%02d/%04d %02d:%02d:%02d\n",
			T6834Ops[p->BufIn[0]].descr, p->TmpTime.tm_mday, p->TmpTime.tm_mon + 1, p->TmpTime.tm_year,
            p->TmpTime.tm_hour, p->TmpTime.tm_min, p->TmpTime.tm_sec);
}

/*
 * Time check (0x45)
 */
static void T6834TimeCheck(void){
    T6834 *p=&X07.T6834;
    uint8_t ret = 0;

    if (p->TmpTime.tm_sec < 0 || p->TmpTime.tm_sec >= 60) {
        ret |= 0x01;
    }
    if (p->TmpTime.tm_min < 0 || p->TmpTime.tm_min >= 60) {
        ret |= 0x02;
    }
    if (p->TmpTime.tm_hour < 0 || p->TmpTime.tm_hour>= 24) {
        ret |= 0x04;
    }
    // TODO: check for 28, 29, 30 & 31
    if (p->TmpTime.tm_mday <0 || p->TmpTime.tm_mday > 31) {
        ret |= 0x08;
    }
    if (p->TmpTime.tm_mon <= 0 || p->TmpTime.tm_mon > 12) {
        ret |= 0x10;
    }
    if (p->TmpTime.tm_year < 1901 || p->TmpTime.tm_sec > 2099) {
        ret |= 0x20;
    }

    if (ret == 0) {
        time_t newTime = mktime(&p->TmpTime);
        if (newTime > 0) {
            p->RefTime = *localtime(&newTime);
        } else {
            ret |= 0x08;
        }
    }

    p->BufOut[0] = ret;
    T6834_LOG("T6834 Command : %s -> %d\n",
            T6834Ops[p->BufIn[0]].descr, p->BufOut[0]);
}

/*
 * Day of week (0x0B)
 */
static void T6834DayOfWeek(void){
    T6834 *p=&X07.T6834;
    // Done in T6834TimeCall
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

static void T6834UDKWrite(void){
	T6834 *p=&X07.T6834;
	uint8_t k=p->BufIn[1]-1;
    int base = k<6 ? T6834UDK1 : T6834UDK7;
    if (k>=6) {
        k -= 6;
    }
	int i=2;
	do {
		T6834Poke((uint16_t)(base+0x2A*k+i-2), p->BufIn[i]);
	} while(p->BufIn[i++]);
    if (p->drawUDK){
        DrawUDK();
    }
	T6834_LOG("T6834 Command : %s (%d) = \"%s\"\n",
			T6834Ops[p->BufIn[0]].descr, k, &p->BufIn[2]);
}

static void T6834UDKRead(void){
	T6834 *p=&X07.T6834;
	uint8_t k=p->BufIn[1]-1;
    int base = k<6 ? T6834UDK1 : T6834UDK7;
    if (k>=6) {
        k -= 6;
    }
	int i=0;
	do {
		p->BufOut[i]=T6834Peek((uint16_t)(base+0x2A*k+i));
	} while(p->BufOut[i++]);
    p->BufOut[i] = '\0';
	T6834_LOG("T6834 Command : %s (%d) = \"%s\"\n",
			T6834Ops[p->BufIn[0]].descr, k, &p->BufOut[0]);
}

static void T6834SPWrite(void){
	T6834 *p=&X07.T6834;
	int i=1;
	do {
		T6834Poke((uint16_t)(T6834SPBUF+i-1), p->BufIn[i]);
	} while(p->BufIn[i++]);
	T6834_LOG("T6834 Command : %s = \"%s\"\n", 
			T6834Ops[p->BufIn[0]].descr, &p->BufIn[1]);
}

static void T6834SPRead(void){
	T6834 *p=&X07.T6834;
	int i=0;
	do {
		p->BufOut[i]=T6834Peek((uint16_t)(T6834SPBUF+i));
	} while(p->BufOut[i++]);
    p->BufOut[i] = '\0';
	T6834_LOG("T6834 Command : %s = \"%s\"\n",
			T6834Ops[p->BufIn[0]].descr, &p->BufOut[0]);
}

static void T6834UDKInit(void){
	T6834 *p=&X07.T6834;
	uint8_t *Mem=p->Mem;
	UDKInit(Mem);
	T6834_LOG("T6834 Command : %s\n", 
			T6834Ops[p->BufIn[0]].descr);
}

/*
 * none         : 0
 * up           : 1
 * up + right   : 2
 * right        : 3
 * right + down : 4
 * down         : 5
 * down + left  : 6
 * left         : 7
 * up + left    : 8
 */
static void T6834Stick(void){
    T6834 *p=&X07.T6834;
    p->BufOut[0] = stickKeyValue;
    T6834ClearKeyBuf();
    T6834_LOG("T6834 Command : %s -> %2x\n",
            T6834Ops[p->BufIn[0]].descr, p->BufOut[0]);
}

/*
 * F6 Key
 * pushed   : 0x00
 * released : 0xFF
 */
static void T6834Strig(void){
    T6834 *p=&X07.T6834;
    p->BufOut[0] = strigKeyValue;
    T6834ClearKeyBuf();
    T6834_LOG("T6834 Command : %s -> %2x\n",
            T6834Ops[p->BufIn[0]].descr, p->BufOut[0]);
}

/*
 * Space Key
 * pushed   : 0x00
 * released : 0xFF
 */
static void T6834Strig1(void){
    T6834 *p=&X07.T6834;
    p->BufOut[0] = strig1KeyValue;
    T6834ClearKeyBuf();
    T6834_LOG("T6834 Command : %s -> %2x\n",
            T6834Ops[p->BufIn[0]].descr, p->BufOut[0]);
}

static void T6834KeyBufferClear(void){
    T6834 *p=&X07.T6834;
    T6834ClearKeyBuf();
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

/*
 * Repeat key on (0x32)
 */
static void T6834RepeatKeyOn(void){
    T6834 *p=&X07.T6834;
    p->repeatKeys = 1;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

/*
 * Repeat key off (0x33)
 */
static void T6834RepeatKeyOff(void){
    T6834 *p=&X07.T6834;
    p->repeatKeys = 0;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

/*
 * Lock keys (0x3c)
 */
static void T6834LockKeys(void) {
    T6834 *p=&X07.T6834;
    p->lockKeys = 1;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

/*
 * Unlock keys (3B)
 */
static void T6834UnlockKeys(void) {
    T6834 *p=&X07.T6834;
    p->lockKeys = 0;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

// Keyboard matrix of the X-07 ("Les mystères du X-07", figure 25): the
// lines S1-S8, BZ and A1 are selected by the bits 0-9 of the Test Key
// command, the columns K1-K8 are the bits 0-7 of its reply. Each key is
// given by the codes the front ends put in the key status (the character
// typed with and without SHIFT). The keys without a code (F1-F6, KANA, GRPH,
// NUM, OFF, ON, SHIFT, CTRL) are held with HoldKey, in heldMatrix.
static const struct { uint8_t line, column; } KeyMatrixPosition[] = {
    [X07_KEY_F1] = {5, 0}, [X07_KEY_F2] = {5, 1}, [X07_KEY_F3] = {5, 2},
    [X07_KEY_F4] = {5, 3}, [X07_KEY_F5] = {5, 4}, [X07_KEY_F6] = {5, 5},
    [X07_KEY_KANA] = {8, 1}, [X07_KEY_GRPH] = {8, 2}, [X07_KEY_NUM] = {8, 3},
    [X07_KEY_OFF] = {8, 4}, [X07_KEY_ON] = {8, 7},
    [X07_KEY_SHIFT] = {9, 0}, [X07_KEY_CTRL] = {9, 1},
};

// Columns of the keys without a code that are held, for each line. Changed
// by the front ends, read by the emulation thread.
static volatile uint8_t heldMatrix[10];

void HoldKey(int key, int isDown) {
    if (key < 0 || key >= (int)(sizeof KeyMatrixPosition / sizeof KeyMatrixPosition[0])) {
        return;
    }
    uint8_t bit = 1 << KeyMatrixPosition[key].column;
    if (isDown) {
        heldMatrix[KeyMatrixPosition[key].line] |= bit;
    } else {
        heldMatrix[KeyMatrixPosition[key].line] &= ~bit;
    }
}

static const char *const KeyMatrix[10][8] = {
    // S1: INS, DEL, right, left, up, down, SPC
    { "\x12", "\x16\x08", "\x1c", "\x1d", "\x1e", "\x1f", " ", "" },
    // S2
    { "Zz", "Xx", "Cc", "Vv", "Bb", "Nn", "Mm", ",<" },
    // S3
    { "Aa", "Ss", "Dd", "Ff", "Gg", "Hh", "Jj", "Kk" },
    // S4
    { "Qq", "Ww", "Ee", "Rr", "Tt", "Yy", "Uu", "Ii" },
    // S5
    { "1!", "2\"", "3#", "4$", "5%", "6&", "7'", "8(" },
    // S6: F1-F6
    { "", "", "", "", "", "", "", "" },
    // S7: . / (yen) RETURN O P @ [
    { ".>", "/?", "", "\r", "Oo", "Pp", "@`", "[{" },
    // S8
    { "Ll", ";+", ":*", "]}", "9)", "0", "-=", "^~" },
    // BZ: HOME (CLR with SHIFT), KANA, GRPH, NUM, OFF, -, -, ON
    { "\x0b\x0c", "", "", "", "", "", "", "" },
    // A1: SHIFT, CTRL
    { "", "", "", "", "", "", "", "" },
};

/*
 * Test key (0x27)
 * BufIn[1-2]: lines of the keyboard matrix to test (bit 0 = S1 ... bit 9 = A1),
 * high byte first: a game sends 00 01 to test DEL (S1, K2), which works on
 * a real X-07
 * reply: columns of the pressed keys on these lines (bit 0 = K1 ... bit 7 = K8)
 */
static void T6834TestKey(void) {
    T6834 *p=&X07.T6834;
    uint16_t lines = p->BufIn[1]*256 + p->BufIn[2];
    uint8_t pressed = 0;
    for (int line = 0; line < 10; line++) {
        if (!(lines & (1 << line))) {
            continue;
        }
        pressed |= heldMatrix[line];
        for (int column = 0; column < 8; column++) {
            for (const char *c = KeyMatrix[line][column]; *c; c++) {
                if ((*TestKeyCallback)((uint8_t)*c)) {
                    pressed |= 1 << column;
                    break;
                }
            }
        }
    }
    p->BufOut[0] = pressed;
    T6834_LOG("T6834 Command : %s(%04X) -> %02X\n",
            T6834Ops[p->BufIn[0]].descr, lines, p->BufOut[0]);
}

/*
 * Test Chr (0x28)
 * pushed   : 0x00
 * released : 0xFF
 */
static void T6834TestChr(void) {
    T6834 *p=&X07.T6834;
    int chr = p->BufIn[1];
    p->BufOut[0] = (*TestKeyCallback)(chr) ? 0x00: 0xFF;
    T6834ClearKeyBuf();
    T6834_LOG("T6834 Command : %s('%c') -> %02X\n",
            T6834Ops[p->BufIn[0]].descr, chr, p->BufOut[0]);
}

/*
 * Click off (0x38)
 */
static void T6834ClickOff(void) {
    T6834 *p=&X07.T6834;
    p->clickOn = 0;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

/*
 * Click on (0x39)
 */
static void T6834ClickOn(void) {
    T6834 *p=&X07.T6834;
    p->clickOn = 1;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

/*
 * Show UDK (0x30)
 */
static void T6834ShowUDK(void) {
    T6834 *p=&X07.T6834;
    if (!p->drawUDK) {
        DrawUDK();
    }
    p->drawUDK = 1;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

/*
 * Hide UDK (0x31)
 */
static void T6834HideUDK(void) {
    T6834 *p=&X07.T6834;
    if (p->drawUDK) {
        ClearUDK();
    }
    p->drawUDK = 0;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

/*
 * UDK on (0x18)
 *
 */
static void T6834UDKOn(void) {
    T6834 *p=&X07.T6834;
    p->udkOn = 1;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

/*
 * UDK off (0x19)
 */
static void T6834UDKOff(void) {
    T6834 *p=&X07.T6834;
    p->udkOn = 0;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

/*
 * SP on (0x1F)
 */
static void T6834SpOn(void) {
    T6834 *p=&X07.T6834;
    p->spOn = 1;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

/*
 * SP off (0x20)
 */
static void T6834SpOff(void) {
    T6834 *p=&X07.T6834;
    p->spOn = 0;
    T6834_LOG("T6834 Command : %s\n",
            T6834Ops[p->BufIn[0]].descr);
}

static void *OutZ80CbData = NULL;
static void *InZ80CbData = NULL;
static void *DebugCbData = NULL;
static void (*OutZ80Callback)(uint16_t, uint8_t, char *, void *) = NULL;
static void (*InZ80Callback)(uint16_t, uint8_t, void *) = NULL;
static void (*DebugCallback)(void *) = NULL;

static uint64_t nowNS(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ((uint64_t)ts.tv_sec * 1000000000ULL) + ts.tv_nsec;
}

// Run the CPU at X07_CPU_HZ in real time: compare the cycles run since
// a reference point with the time elapsed, and sleep when the emulation is
// ahead by at least 1 ms. When it is late by more than 100 ms (the host was
// busy, the emulation was halted or the CPU was reset), it doesn't try to
// catch up: the reference point moves to now.
static struct {
    uint64_t ns;        // time of the reference point
    uint32_t cycles;    // CPU cycle counter at the reference point
} Pace;

static void paceRestart(void) {
    Pace.ns = nowNS();
    Pace.cycles = X07.NSC800.Regs.Cycles;
}

static void paceEmulation(void) {
    uint32_t cycles = X07.NSC800.Regs.Cycles - Pace.cycles;
    if (Pace.ns == 0 || cycles > 10*X07_CPU_HZ) {
        paceRestart();
        return;
    }
    uint64_t target = Pace.ns + (uint64_t)cycles * 1000000000ULL / X07_CPU_HZ;
    uint64_t now = nowNS();
    if (target > now + 1000000ULL) {
        usleep((unsigned int)((target - now) / 1000));
    } else if (now > target + 100000000ULL) {
        paceRestart();
        return;
    }
    // Move the reference point every second: the cycle counter wraps
    if (cycles >= X07_CPU_HZ) {
        Pace.ns += 1000000000ULL;
        Pace.cycles += X07_CPU_HZ;
    }
}

// CG ROM of the X-720: 256 characters of 16 rows. The MC6847 displays rows
// 0-11; rows 12-15 of three characters make one of the second set.
#define X720_CGROM_CHARS    256
#define X720_CGROM_ROWS     16
static uint8_t X720CGRom[X720_CGROM_CHARS][X720_CGROM_ROWS];

// Read the dump X720CG.bin. Without it, the built-in font gives rows 0-11
// of the characters 20h-FFh, and the rest reads 00h.
static void loadX720CGRom(const char *path) {
    static uint8_t dump[sizeof(X720CGRom) + 1];
    char pathBuf[512];
    size_t len = 0;
    
    snprintf(pathBuf, sizeof(pathBuf), "%s/X720CG.bin", path);
    FILE *f = fopen(pathBuf, "rb");
    if (f != NULL) {
        len = fread(dump, 1, sizeof(dump), f);
        fclose(f);
    }
    if (len == sizeof(X720CGRom)) {
        memcpy(X720CGRom, dump, sizeof(X720CGRom));
        printf("Loaded: X720CG.bin\n");
        return;
    }
    memset(X720CGRom, 0, sizeof(X720CGRom));
    for (int c = 0x20; c < X720_CGROM_CHARS; c++) {
        memcpy(X720CGRom[c], font8x12[c - 0x20], sizeof(font8x12[0]));
    }
}

uint8_t x720FontRow(uint8_t code, int row) {
    return row < 0 || row >= X720_CGROM_ROWS ? 0 : X720CGRom[code][row];
}

X720GraphicMode x720GraphicMode(int gm) {
    static const X720GraphicMode modes[8] = {
        { 64,  64, 2},  // CG1: 1 KB
        {128,  64, 1},  // RG1: 1 KB
        {128,  64, 2},  // CG2: 2 KB
        {128,  96, 1},  // RG2: 1.5 KB
        {128,  96, 2},  // CG3: 3 KB
        {128, 192, 1},  // RG3: 3 KB
        {128, 192, 2},  // CG6: 6 KB
        {256, 192, 1},  // RG6: 6 KB
    };
    return modes[gm & 7];
}

// The graphic modes of 16 bytes a line: each byte covers two columns
static int x720WideBytes(void) {
    X720GraphicMode mode = x720GraphicMode(X07.X720.grMode);
    return X07.X720.graph && mode.width * mode.bpp == 128;
}

int x720ColorSet(uint8_t byte) {
    uint8_t bit = X07.X720.graph ? byte >> 7 : (byte >> 1) & 1;
    return X07.X720.palette ^ (X07.X720.CSS0 & bit);
}

int x720BorderSet(int line) {
    X720GraphicMode mode = x720GraphicMode(X07.X720.grMode);
    int bytesPerLine = mode.width * mode.bpp / 8;
    int end = (line * mode.height / 192 + 1) * bytesPerLine - 1;
    return x720ColorSet(X07.NSC800.Mem[translateX720Addr((uint16_t)(X720_VRAMSTART + end))]);
}

int x720SnowDots(const X720SnowBar *bar, uint8_t colors[16]) {
    uint8_t b = bar->value;
    
    if (X07.X720.graph) {
        // The byte as the elements of the graphic mode
        X720GraphicMode mode = x720GraphicMode(X07.X720.grMode);
        int count = x720WideBytes() ? 16 : 8;
        int size = count * mode.bpp / 8;
        int set = x720ColorSet(b);
        for (int i = 0; i < count; i++) {
            int e = i / size;
            colors[i] = mode.bpp == 2
                ? X720_COLOR(X720_PALETTE_SET0 + set, (b >> (6 - 2*e)) & 3)
                : X720_COLOR(X720_PALETTE_MONO, 2*set + ((b >> (7 - e)) & 1));
        }
        return count;
    }
    
    // Text: a byte of 8000h takes the place of the character, a byte of 9000h
    // that of the character and of its attribute, a byte of the CG ROM that
    // of the dots
    int row = bar->line % 12;
    uint16_t cell = (uint16_t)(X720_VRAMSTART + bar->line / 12 * X720_TEXT_COL + bar->column);
    uint8_t c = bar->kind == X720_SNOW_CGROM ? X07.NSC800.Mem[translateX720Addr(cell)] : b;
    uint8_t a = bar->kind == X720_SNOW_ATTRIBUTE ? b : X07.NSC800.Mem[translateX720Addr(cell + 0x1000)];
    int set = x720ColorSet(a);
    if (a & 0x04) {
        // Semigraphic: the CG ROM is not used
        int pair = c >> (4 - row / 4 * 2);
        for (int i = 0; i < 8; i++) {
            colors[i] = (pair >> (i < 4 ? 1 : 0)) & 1 ? X720_COLOR(X720_PALETTE_SET0 + set, c >> 6)
                                                      : X720_COLOR(X720_PALETTE_MONO, 0);
        }
    } else {
        uint8_t dots = bar->kind == X720_SNOW_CGROM ? b : x720FontRow(c, row);
        for (int i = 0; i < 8; i++) {
            colors[i] = X720_COLOR(X720_PALETTE_TEXT, 2*set + (((dots >> (7 - i)) ^ a) & 1));
        }
    }
    return 8;
}

uint16_t translateX720Addr(uint16_t addr) {
    if (X07.X720.page) {
        return addr;
    }

    if (addr >= X720_VRAMSTART && addr < X720_VRAMSTART + 0x400) {
        return addr + 0xC00;
    }

    if (addr >= X720_VRAMSTART + 0x400 && addr < X720_VRAMSTART + 0x1000) {
        return addr - 0x400;
    }
    
    if (addr >= X720_VRAMSTART + 0x1000 && addr < X720_VRAMSTART + 0x1400) {
        return addr + 0x400;
    }

    if (addr >= X720_VRAMSTART + 0x1400 && addr < X720_VRAMSTART + 0x1800) {
        return addr - 0x400;
    }

    return addr;
}


/** RdZ80()/WrZ80() **/
/** These functions are called when access to RAM occurs.   **/
/** They allow to control memory access.                    **/
void WrZ80(register uint16_t addr,register uint8_t value){
    // on ecrit que dans la zone MEM correspondant a de la RAM
    if (addr <= RamTop) {
        X07.NSC800.Mem[addr] = value;
        
    // X-720 extension VRAM
    } else if (addr>=X720_VRAMSTART && addr<=X720_VRAMEND && X07.X720.useX720) {
        uint16_t trAddr = translateX720Addr(addr);
        X07.NSC800.Mem[trAddr] = value;
        x720SnowAccess(value, addr >= X720_VRAMSTART + 0x1000 ? X720_SNOW_ATTRIBUTE : X720_SNOW_BYTE);

#ifdef DEBUG_X720_VRAM
#ifndef DEBUG_X720_FULL_VRAM
        // Only log for text area
        if (addr <= X720_VRAMSTART + 32*16) {
#endif
            if (addr != trAddr) {
                printf("X720 VRAM [%04Xh->%04Xh] <- %02Xh\n", addr, trAddr, value);
            } else {
                printf("X720 VRAM [%04Xh] <- %02Xh\n", addr, value);
            }
#ifndef DEBUG_X720_FULL_VRAM
        }
#endif
#endif
        (*refreshX720Screen)(trAddr);
    }
}

uint8_t RdZ80(register uint16_t addr){
    uint8_t value = X07.NSC800.Mem[addr];

    // X-720 extension VRAM
    if (addr>=X720_VRAMSTART && addr<=X720_VRAMEND && X07.X720.useX720) {
        uint16_t trAddr = translateX720Addr(addr);
        value = X07.NSC800.Mem[trAddr];
        x720SnowAccess(value, addr >= X720_VRAMSTART + 0x1000 ? X720_SNOW_ATTRIBUTE : X720_SNOW_BYTE);
        
#ifdef DEBUG_X720_VRAM
#ifndef DEBUG_X720_FULL_VRAM
        // Only log for text area
        if (addr <= X720_VRAMSTART + 32*16) {
#endif
            if (addr != trAddr) {
                printf("X720 VRAM [%04Xh->%04Xh] -> %02Xh\n", addr, trAddr, value);
            } else {
                printf("X720 VRAM [%04Xh] -> %02Xh\n", addr, value);
            }
#ifndef DEBUG_X720_FULL_VRAM
        }
#endif
#endif
    }

        return value;
}
    
/** InZ80()/OutZ80() **/
/** Z80 emulation calls these functions to read/write from  **/
/** I/O ports. There can be 65536 I/O ports, but only first **/
/** 256 are usually used                                    **/

// The T6834 is a slow sub-CPU: after each byte the CPU sends it, it clears
// the bit 1 of port F2 (ready to receive) until it has dealt with the byte.
// After the last byte of a command, it also carries the command out. The ROM
// and the programs wait for this bit before each byte, so that the display
// takes as long as on a real X-07.
// These times are fitted on Listings/Vitesse3.lst and Vitesse4.lst, run on a
// real X-07.
#define T6834_BYTE_US           200     // a byte
#define T6834_DOT_US            2950    // Pset, Preset, Peor
#define T6834_LINE_US           2250    // Line, per dot
#define T6834_CIRCLE_US         19000   // Circle...
#define T6834_CIRCLE_RADIUS_US  9480    // ...and per unit of its radius
#define T6834_LOCATE_US         6360    // Locate: a character or the cursor
#define T6834_SCROLL_US         98600   // Scroll Exet
#define T6834_CLEAR_US          20700   // Line Clear, per line
#define T6834_POINT_US          5750    // Point
#define T6834_STICK_US          3850    // Stick, Strig, Strig1
#define T6834_TEST_KEY_US       4540    // Test Key
#define T6834_RAM_READ_US       6400    // Ram Read
#define T6834_RAM_WRITE_US      4470    // Ram Write
#define T6834_TIME_US           550     // Time Call
#define T6834_OTHER_US          4000    // the others: not measured, estimated
static int t6834Busy;
static uint32_t t6834BusyStart;
static uint32_t t6834BusyCycles;

// Time the T6834 takes to carry out the command that it has just received
static uint32_t T6834CommandUs(void) {
    const uint8_t *b = X07.T6834.BufIn;
    switch (b[0]) {
        case 0x01:
            return T6834_TIME_US;
        case 0x02: case 0x03: case 0x04:
            return T6834_STICK_US;
        case 0x05:
            return T6834_RAM_READ_US;
        case 0x06:
            return T6834_RAM_WRITE_US;
        case 0x08:
            return T6834_SCROLL_US;
        case 0x09:
            return T6834_CLEAR_US;
        case 0x10:
            return T6834_POINT_US;
        case 0x11: case 0x12: case 0x13:
            return T6834_DOT_US;
        case 0x14: {
            int dx = abs(b[3] - b[1]);
            int dy = abs(b[4] - b[2]);
            return (uint32_t)((dx > dy ? dx : dy) + 1) * T6834_LINE_US;
        }
        case 0x15:
            return T6834_CIRCLE_US + b[3] * T6834_CIRCLE_RADIUS_US;
        case 0x24:
            return T6834_LOCATE_US;
        case 0x27:
            return T6834_TEST_KEY_US;
        case 0x2E:
            return 4 * T6834_CLEAR_US;
        default:
            return T6834_OTHER_US;
    }
}

// The T6834 has received a byte. BufInPtr is back to 0 when it was the last
// one of a command.
static void T6834StartBusy(void) {
    uint32_t us = T6834_BYTE_US;
    if (X07.T6834.BufInPtr == 0) {
        us += T6834CommandUs();
    }
    X07.T6834.OutF2 &= ~0x02;
    t6834Busy = 1;
    t6834BusyStart = X07.NSC800.Regs.Cycles;
    t6834BusyCycles = (uint32_t)((uint64_t)us * X07_CPU_HZ / 1000000);
}

static void T6834UpdateBusy(void) {
    // The cycle counter restarts with the CPU: a counter below the start
    // of the busy time also ends it
    uint32_t elapsed = X07.NSC800.Regs.Cycles - t6834BusyStart;
    if (t6834Busy && (elapsed >= t6834BusyCycles || elapsed > 0x80000000UL)) {
        t6834Busy = 0;
        X07.T6834.OutF2 |= 0x02;
    }
}

void OutZ80(register uint16_t Port,register uint8_t Value){
    static uint8_t prev90 = 0;
    
    T6834 *p=&X07.T6834;
#ifdef DEBUG_T6834
    char *DebugStr = NULL;
#endif
    uint8_t tapeMotor = p->tapeMotor;
#ifdef DEBUG_IO
    if (!(Port == 0xf0 && Value & 0x40)) {
        printf("OUT(%02x,%02x)\n",Port,Value);
    }
#endif
    
    // SD card: with or without the X-720
    if (isSdPort(Port)) {
        pthread_mutex_lock(&SdLock);
        sdPortOut((uint8_t)Port, Value);
        pthread_mutex_unlock(&SdLock);
        return;
    }

    switch(Port) {
            
        // X-720
        // The X-720 decodes its ports in blocks: 80h-8Fh load the CG ROM
        // address latch, 91h-97h are copies of 90h
        case 0x80: case 0x81: case 0x82: case 0x83:
        case 0x84: case 0x85: case 0x86: case 0x87:
        case 0x88: case 0x89: case 0x8A: case 0x8B:
        case 0x8C: case 0x8D: case 0x8E: case 0x8F:
            if (!X07.X720.useX720) break;
            X07.X720.port80 = Value;
            break;
            
        case 0x90: case 0x91: case 0x92: case 0x93:
        case 0x94: case 0x95: case 0x96: case 0x97:
            if (!X07.X720.useX720) break;
            uint8_t before = (uint8_t)(X07.X720.graph << 6 | X07.X720.page << 5 | X07.X720.grMode << 2
                                       | !X07.X720.palette << 1 | X07.X720.CSS0);
            X07.X720.FSR = (Value & 0x80) >> 7;
            if (!X07.X720.FSR) {
                X07.X720.intLatch = 0;
            }
            // FSR=0 disables and acknowledges the frame interrupt: a RST C
            // the CPU hasn't taken yet (interrupts disabled) is cancelled.
            // Otherwise it blinks the cursor once more after LSETCUR has
            // hidden it, leaving an inverted cell when the cursor moves.
            if (!X07.X720.FSR && X07.NSC800.IntVect == NSC800_RSTC) {
                X07.NSC800.IntVect = INT_NONE;
            }
            X07.X720.graph = (Value & 0x40) >> 6;
            X07.X720.page = (Value & 0x20) >> 5;
            X07.X720.grMode = (Value & 0x1C) >> 2;
            X07.X720.palette = (0x02 - (Value & 0x02)) >> 1;
            X07.X720.CSS0 = Value & 0x01;
            // The page, the mode and the colour set change the whole picture
            if ((Value ^ before) & 0x7F) {
                (*refreshX720Screen)(0);
            }
            
            if (!X07.X720.isWindowOpen) {
                X07.X720.isWindowOpen = 1;
#ifdef DEBUG_X720
                printf("Open X720 window\n");
#endif
                (*OpenX720WindowCallback)();
            }
            
            if ((Value  & 0x7F) != (prev90 & 0x7F)) {
#ifdef DEBUG_X720
                printf("Set X720 (0x90)=%02x graph: %d grMode: %d palette: %d page: %d FSR: %d CSS0: %d\n", Value, X07.X720.graph, X07.X720.grMode, X07.X720.palette, X07.X720.page, X07.X720.FSR, X07.X720.CSS0);
#endif
            }
            prev90 = Value;
            break;
            
        // NSC800
        case 0xBB:
            X07.NSC800.Regs.ICR = Value;
            break;
            
        // T6834
        case 0xF0:
            p->InF0=Value;
            break;
        case 0xF1:
            p->InF1=Value;
            break;
        case 0xF2:
            p->InF2=Value;
            break;
        case 0xF3:
            p->InF3=Value;
            break;
        case 0xF4:
            syncBuzzer();
            if (Value & 0x80) {
                p->buzzerDiv = (p->InF2 | p->InF3 << 8) & 0xfff;
                p->buzzerPhase = X07.NSC800.Regs.Cycles;
            }
            p->InF4 = Value;

            p->cmtMode = (Value & 0xc) == 8;
            p->tapeMotor = (Value & 0x0d) == 0x09 ? 1 : 0;  // Mode = 10b (tape mode), motor_rem = 1 (motor on)
            if (tapeMotor != p->tapeMotor) {
#ifdef DEBUG_TAPE
                printf("Tape motor %s\n", p->tapeMotor ? "on" : "off");
#endif
                // The tape keeps its position when the motor stops, so
                // several programs can be saved or loaded one after another
                if (p->tapeMotor) {
                    TapeDeck.endReported = 0;
                } else {
                    pthread_mutex_lock(&TapeLock);
                    if (TapeDeck.file && TapeDeck.forWriting) {
                        fflush(TapeDeck.file);
                    }
                    pthread_mutex_unlock(&TapeLock);
                }
            }
            
            // Mode 11b runs the tone generator, also with the speaker off
            // (bit 1): BEEP 0 is a rest that lasts as long as a note
            if ((Value & 0x0C) == 0x0C) {
                startOrUpdateSound();
            }
            
            break;
        case 0xF5:
            syncBuzzer();
            if (Value & 0x10) p->OutF2 &= ~0x04;
            p->InF5=Value;
            
            // The CPU has read the byte sent by the T6834 with RST A: the
            // next one can be sent (by T6834Update())
            if (Value & 0x01) {
                p->replyPending = 0;
            }
            
            // The CPU is sending data to the T6834 through the 0xF1 port
            if (Value & 0x02) {
                // 0 when the byte is not a valid command: it is ignored
#ifdef DEBUG_T6834
                if (T6834DataSend()) {
                    DebugStr = strdup(DebugBuffer);
                }
                DebugBuffer[0] = 0;
#else
                T6834DataSend();
#endif
                T6834StartBusy();
            }
            
            // The CPU has read the byte received by the UART (port 0xF7)
            if (Value & 0x04) {
                p->OutF6 &= ~0x02;  // RX buffer empty
            }
            
            // The CPU asks the UART to transmit the byte written to port 0xF7
            if (Value & 0x08) {
                tapeSendByte(p->InF7);
            }

            break;
        case 0xF6:
            // UART control: 0x01 = TX enable, 0x04 = RX enable, 0x10 = reset errors
            p->InF6=Value;
            if (Value & 0x10) {
                p->OutF6 &= ~0x38;  // Clear parity, overrun and framing errors
            }
            break;
        case 0xF7:
            p->InF7=Value;
            break;
    }
    
    // The debug string is only valid during the call
    if (OutZ80Callback) {
#ifdef DEBUG_T6834
        (*OutZ80Callback)(Port, Value, DebugStr, OutZ80CbData);
#else
        (*OutZ80Callback)(Port, Value, NULL, OutZ80CbData);
#endif
    }
#ifdef DEBUG_T6834
    free(DebugStr);
#endif
}

// Send a command and its arguments to the T6834
// Return 0 if the byte is not a valid command (it is ignored)
int T6834DataSend(void) {
    T6834 *p=&X07.T6834;
    uint32_t opcode;

    // Is it a command ?
    if (p->BufInPtr == 0) {
        opcode = p->InF1 & 0x7F;
        // The ROM sets bit 7 of port F0 before the first byte of every
        // command, except when it prints the BEL character: it then sends
        // 07 alone, which must not be taken for Scroll Set (07 l1 l2).
        if (opcode == 0x07 && !(p->InF0 & 0x80)) {
            T6834Bell();
            return 1;
        }
        // Valid T6834 commands have opcode >=0 et <0x47
        if(opcode<0x47) {
            p->BufIn[0] = opcode;
            p->NbInputs = T6834Ops[opcode].nbInputs;
            p->BufInPtr = 1;
            p->NbOutputs = T6834Ops[opcode].nbOutputs;
            p->BufOutPtr = 0;
        } else {
            printf("T6834: invalid command %02X ignored\n", p->InF1);
            return 0;
        }
        
    } else {
        // This a parameter byte. A command of variable length ends with a
        // zero byte: keep the last bytes in the buffer if it is longer.
        if (p->BufInPtr >= (int)sizeof(p->BufIn)) {
            p->BufInPtr = sizeof(p->BufIn)-1;
        }
        p->BufIn[p->BufInPtr++] = p->InF1;
    }
    
    
    if (p->BufInPtr==p->NbInputs ||
        (p->NbInputs==-1 && p->InF1==0)) {
        
        if (p->NbOutputs) {
            p->OutF2 |= 1;
        }
        
        T6834Ops[p->BufIn[0]].fun();
        p->BufInPtr = 0;
    }
    
    return 1;
}
    
uint8_t InZ80(register uint16_t Port){
    uint8_t retval = 0;
    T6834 *p=&X07.T6834;
    
    // SD card: with or without the X-720
    if (isSdPort(Port)) {
        pthread_mutex_lock(&SdLock);
        retval = sdPortIn((uint8_t)Port);
        pthread_mutex_unlock(&SdLock);
        return retval;
    }

    // Without the X-720 interface nothing answers on its ports
    int x720Port = Port >= 0x80 && Port <= 0x9F;
    
    switch(x720Port && !X07.X720.useX720 ? 0xFFFF : Port) {
        // X-720: row (port - 80h) of the character latched by a write to
        // 80h-8Fh
        case 0x80: case 0x81: case 0x82: case 0x83:
        case 0x84: case 0x85: case 0x86: case 0x87:
        case 0x88: case 0x89: case 0x8A: case 0x8B:
        case 0x8C: case 0x8D: case 0x8E: case 0x8F:
            retval = x720FontRow(X07.X720.port80, Port & 0x0F);
            x720SnowAccess(retval, X720_SNOW_CGROM);
            break;
            
        // Bit 7: field sync, bit 6: frame interrupt request; 91h-97h are
        // copies of 90h
        case 0x90: case 0x91: case 0x92: case 0x93:
        case 0x94: case 0x95: case 0x96: case 0x97:
            retval = (x720FieldSync() ? 0x80 : 0x00) | (X07.X720.intLatch ? 0x40 : 0x00);
            break;
            
        // T6834
        case 0xF0:
            retval = p->OutF0;
            break;
        case 0xF1:
            retval = p->OutF1;
            break;
        case 0xF2:
            if (X07.T6834.Reset) {
                // The first IN(0xF2) shouldn't set bit 0 (the T6834 is not ready)
                
                // The T6834 is initialized
                p->Reset = 0;
                p->OutF2 = 0x2; // T6834 is ready
            }
            T6834UpdateBusy();
            syncBuzzer();
            retval = p->OutF2;
            break;
        case 0xF3:
            retval = p->OutF3;
            break;
        case 0xF4:
            // The ROM does read-modify-write on this port: bits 0-6 read back
            // the last value written (tape motor, mode, buzzer, baud counter)
            retval = (p->InF4 & 0x7F) | (p->OutF4 & 0x80);
            break;
        case 0xF5:
            retval = p->OutF5;
            break;
        case 0xF6:
            //if (p->cmtMode) {
            //    p->OutF6 |= 0x05; // TX and RX ready
            //}
            retval = p->OutF6;
            break;
        case 0xF7:
            retval = p->OutF7;
            break;
    }
#ifdef DEBUG_IO
    printf("IN(%02x)->%02x\n",Port, retval);
#endif
    if (InZ80Callback)
        (*InZ80Callback)(Port, retval, InZ80CbData);
    return retval;
}
    
/** PatchZ80() **/
/** Z80 emulation calls this function when it encounters a  **/
/** special patch command (ED FE) provided for user needs.  **/
/** For example, it can be called to emulate BIOS calls,    **/
/** such as disk and tape access. Replace it with an empty  **/
/** macro for no patching.                                  **/
void PatchZ80(register Z80 *R){
}
    
/** DebugZ80() **/
/** This function should exist if DEBUG is #defined. When   **/
/** Trace!=0, it is called after each command executed by   **/
/** the CPU, and given the Z80 registers. Emulation exits   **/
/** if DebugZ80() returns 0.                                **/
uint8_t DebugZ80(register Z80 *R){
    if (DebugCallback)
        (*DebugCallback)(DebugCbData);
    
    return (uint8_t)1;
}

// Number of CPU cycles between two ticks of the baud rate generator
static uint32_t baudPeriodCycles(void) {
    T6834 *p=&X07.T6834;
    uint32_t div = (p->InF2 | p->InF3 << 8) & 0x0fff;
    if (div == 0) {
        div = 0x1000;
    }
    return (uint32_t)((uint64_t)div * X07_CPU_HZ / X07_BRG_HZ);
}

// CPU cycle counter at the last RST B raised by the baud rate generator
static uint32_t BaudTickCycles = 0;

static int buzzerRunning(void) {
    return (X07.T6834.InF4 & 0x4c) == 0x4c;
}

static uint32_t buzzerPeriod(void) {
    uint32_t div = X07.T6834.buzzerDiv ? X07.T6834.buzzerDiv : 4096;
    return (uint32_t)((uint64_t)div * X07_CPU_HZ / X07_BRG_HZ);
}

// BGI is readable even when BIE or CPU interrupts are masked.
static void syncBuzzer(void) {
    uint32_t now = X07.NSC800.Regs.Cycles;
    if (!buzzerRunning()) {
        X07.T6834.buzzerPhase = now;
        return;
    }
    uint32_t period = buzzerPeriod();
    uint32_t elapsed = now - X07.T6834.buzzerPhase;
    if (elapsed >= period) {
        X07.T6834.buzzerPhase = now - elapsed % period;
        X07.T6834.OutF2 |= 4;
    }
}


/** LoopZ80() **/
/** Z80 emulation calls this function periodically to check **/
/** if the system hardware requires any interrupts. This    **/
/** function must return an address of the interrupt vector **/
/** (0x0038, 0x0066, etc.) or INT_NONE for no interrupt.    **/
/** Return INT_QUIT to exit the emulation loop.             **/
uint16_t LoopZ80(register Z80 *R){
    T6834 *p=&X07.T6834;
    int IntVect = INT_NONE;
    
    // The configuration has changed: reset the X-07 to apply it
    if (ReconfigureRequest) {
        ReconfigureRequest = 0;
        PowerOnRequest = 0;
        CardChangeRequest = 0;
        applyX720Config();
        applySdConfig();
        applyMemoryConfig();
        (*LcdOffCallback)();
        ResetX07();
        return INT_NONE;
    }
    
    // The ON key was pressed while the CPU was powered off
    if (PowerOnRequest) {
        PowerOnRequest = 0;
        PowerOnCPU();
        return INT_NONE;
    }
    
    if (T6834Peek(T6834CURSORONOFF)) {
        if (p->CursorBlinkCpt==CURSOR_BLINK_SPEED/2) {
            DrawCursor(p->CursorX, p->CursorY, 0);
        } else if (p->CursorBlinkCpt == 0) {
            DrawCursor(p->CursorX, p->CursorY, 1);
        }
        if (p->CursorBlinkCpt++ > CURSOR_BLINK_SPEED) {
            p->CursorBlinkCpt = 0;
        }
    } else {
        p->CursorBlinkCpt = 0;
    }
    
    // Has the T6834 just switch off the CPU ?
    //if (T6834Peek(T6834ONOFFSLEEPFLAGS) & 0x01) {
    //    X07.NSC800.isHalted = 1;
    //}
    
    // No throttling while a tape is playing: loading and saving are faster
    if (X07.NSC800.isHalted) {
        do {
            usleep(1000);
        } while (X07.NSC800.isHalted);
        paceRestart();
    } else if (tapeIsRunning()) {
        paceRestart();
    } else {
        paceEmulation();
    }
    
    
    IntVect = X07.NSC800.IntVect;
    // Only reset interrupt request if interrupt aren't masked
    if (X07.NSC800.Regs.IFF & 0x01) {
        X07.NSC800.IntVect = INT_NONE;
    }
    if (IntVect == INT_NONE) {
        T6834Update();
    }
    
    // The baud rate generator can tick faster than the slices: the next
    // slice ends at its next tick
    syncBuzzer();
    if (buzzerRunning() && (p->InF0 & 0x20) && (p->OutF2 & 4)
        && IntVect == INT_NONE && X07.NSC800.IntVect == INT_NONE
        && (R->IFF & 1) && (R->ICR & 4)) {
        IntVect = NSC800_RSTB;
    }
    uint32_t slice = X07_SLICE_CYCLES;
    if (p->InF0 & 0x20) {
        uint32_t period = baudPeriodCycles();
        uint32_t elapsed = X07.NSC800.Regs.Cycles - BaudTickCycles;
        if (buzzerRunning()) {
            period = buzzerPeriod();
            elapsed = R->Cycles - p->buzzerPhase;
            if (p->OutF2 & 4) slice = 50;
        }
        uint32_t next = elapsed < period ? period - elapsed : 1;
        if (next < slice) {
            slice = next < 50 ? 50 : next;
        }
    }
    // A response of the T6834 is due at the end of its busy time
    if (t6834Busy && (p->OutF2 & 0x01)) {
        uint32_t elapsed = R->Cycles - t6834BusyStart;
        uint32_t next = elapsed < t6834BusyCycles ? t6834BusyCycles - elapsed : 1;
        if (next < slice) {
            slice = next < 50 ? 50 : next;
        }
    }
    X07.NSC800.Regs.IPeriod = slice;

    return IntVect;
}
    
void T6834Update(void) {
    T6834 *p=&X07.T6834;
    
    // The baud rate generator counts from the moment BIE is set
    if (!(p->InF0 & 0x20)) {
        BaudTickCycles = X07.NSC800.Regs.Cycles;
    }

    T6834BellUpdate();
    
    // RST C is raised once per frame, at the falling edge of FS, only while
    // FSR is set: the frames that start while it is clear are skipped
    x720FrameUpdate();
    if (!X07.X720.FSR) {
        X07.X720.rstcFrame = X720Sync.frameCount;
    }
    
    if (p->soundOn && (p->InF4 & 0x0E) == 0) {
#ifdef DEBUG_SOUND
        printf("Stop playing sound\n");
#endif
        p->soundOn = 0;
        p->OutF0 &= ~0x20;
        p->OutF4 &= ~0x4e;  // generator not running
        p->OutF6 &= ~0x80;
        T6834SpeakerUpdate();
        return;
    }
    T6834SpeakerUpdate();

    if (X07.NSC800.IntVect != INT_NONE) {
        return;
    }
    
    // RST A
    
    // The T6834 sends a byte (key, system command or response) only when
    // the CPU has read the previous one, which it tells with OUT (F5),01 at
    // the end of its RST A handler. After 10 ms without it, it goes on.
    if (p->replyPending) {
        if (X07.NSC800.Regs.Cycles - p->replyCycles < X07_CPU_HZ / 100) {
            goto rstb;
        }
        p->replyPending = 0;
    }
    
    // If a key was pressed and keyboard is not locked
    if (T6834NbKeyInBuf() && !p->lockKeys) {
        // Read the next key in the buffer
        int key=T6834GetKeyFromBuf();
        if (key > 0) {
            // The T6834 raise an INTA
            p->OutF2 |= 0x01;
            // A keyboard key was pressed (F0 = 00xx xxxx)
            p->OutF0 = (p->OutF0 & 0x3F);
            // The key
            p->OutF1 = (uint8_t)key;
            X07.NSC800.IntVect = NSC800_RSTA;
            p->replyPending = 1;
            p->replyCycles = X07.NSC800.Regs.Cycles;
            return;
        }
    }
    
    // System commands
    if (p->SystemCmd) {
        // The T6834 raise an INTA
        p->OutF2 |= 0x01;
        // System Commands (OFF, empty batteries,...)
        // (F0 = 11xx xxxx)
        p->OutF0 |= 0xC0 ;
        // System command
        p->OutF1 = (uint8_t)p->SystemCmd;
        p->SystemCmd = 0;
        X07.NSC800.IntVect = NSC800_RSTA;
        p->replyPending = 1;
        p->replyCycles = X07.NSC800.Regs.Cycles;
        return;
    }
    
    // Is the T6834 sending a response to the CPU ? It first has to carry the
    // command out.
    T6834UpdateBusy();
    if ((p->OutF2 & 0x01) && !t6834Busy) {
        X07.NSC800.IntVect = T6834DataRead();
        if (X07.NSC800.IntVect != INT_NONE) {
            p->replyPending = 1;
            p->replyCycles = X07.NSC800.Regs.Cycles;
            return;
        }
    }
    
    // RST B
rstb:
    
    // A byte was read from the tape: the UART raises a RX interrupt
    if (tapeReceiveByte()) {
        X07.NSC800.IntVect = NSC800_RSTB;
        return;
    }
    
    // F0 & 0x20 = 0x20 -> BIE=1, baud generator is allowed to generated RST B
    // interrupts, at each of its ticks. A tick that comes while another
    // interrupt is pending is delayed, not lost.
    if (!buzzerRunning() && (p->InF0 & 0x20)) {
        uint32_t period = baudPeriodCycles();
        uint32_t elapsed = X07.NSC800.Regs.Cycles - BaudTickCycles;
        if (elapsed >= period) {
            if (elapsed >= 16*period) {
                BaudTickCycles = X07.NSC800.Regs.Cycles;
            } else {
                BaudTickCycles += period;
            }
            X07.NSC800.IntVect = NSC800_RSTB;
            p->OutF2 |= 0x04;      // signaling baud generator is running
            return;
        }
    }
    
    // RST C

    if (X07.X720.FSR && X720Sync.frameCount != X07.X720.rstcFrame) {
        X07.NSC800.IntVect = NSC800_RSTC;
        X07.X720.rstcFrame = X720Sync.frameCount;
    }
}
    
// Read the response to a command from the T6834
uint16_t T6834DataRead(void) {
    T6834 *p=&X07.T6834;
    
    if(((p->NbOutputs != -1 && p->BufOutPtr < p->NbOutputs)) || (p->NbOutputs == -1 && p->BufOut[p->BufOutPtr] != 0)) {
        p->OutF0 = 0x40;
        p->OutF1 = p->BufOut[p->BufOutPtr++];
        p->OutF2 |= 0x01;
        
#ifdef DEBUG_T6834
        if (p->NbOutputs != -1 && p->BufOutPtr == p->NbOutputs) {
            T6834LogOutputs();
        }
#endif
        return NSC800_RSTA;
        
    } else if (p->NbOutputs == -1 && p->BufOut[p->BufOutPtr] == 0) {
        p->OutF0 = 0x40;
        p->OutF1 = p->BufOut[p->BufOutPtr];
        p->OutF2 |= 0x01;
        
#ifdef DEBUG_T6834
        T6834LogOutputs();
#endif
        
        p->BufOutPtr = p->NbOutputs = 0;
        return NSC800_RSTA;
        
    } else {
        p->OutF2 &= 0xFE;
        return INT_NONE;
    }
}
    
#ifdef DEBUG_T6834
// Log the reply of a T6834 command
void T6834LogOutputs(void) {
    T6834 *p=&X07.T6834;
    
    if (p->NbOutputs == -1 && p->BufOut[p->BufOutPtr] == 0) {
        printf("NB outputs: %d  values: ", p->BufOutPtr);
        for(int i=0; i<p->BufOutPtr; i++) {
            uint8_t c = p->BufOut[i];
            if(c>31 && c<127) {
                printf("%c", c);
            } else {
                printf(" 0x%02x ", c);
            }
        }
        printf("\n");
        
    } else if (p->NbOutputs == p->BufOutPtr) {
        printf("NB outputs: %d  value: ", p->NbOutputs);
        for(int i=0; i<p->BufOutPtr; i++) {
            printf("0x%02x ", p->BufOut[i]);
        }
        printf("\n");
    }
}
#endif

void startOrUpdateSound(void) {
    T6834 *p=&X07.T6834;
    
    uint16_t div = p->buzzerDiv;
    uint16_t freq = div == 0 ? 0 : X07_BRG_HZ / 2 / div;
    
    // The speaker follows in T6834Update()
    p->soundFreq = freq;
    if (!p->soundOn) {
#ifdef DEBUG_SOUND
        printf("Start playing sound\n");
#endif
        p->soundOn = 1;
        p->OutF4 |= 0x4e;
        p->OutF6 |= 0x80;
        p->OutF0 |= 0x20;
    }
}
    
// Free room in the ROM ring buffer #1, where the RST B handler stores the
// bytes received by the UART. The table of ring buffer descriptors is pointed
// by (0006h), each one is 6 bytes long: [0] write index, [1] read index,
// [3] index mask, [4-5] buffer address.
// A real tape doesn't wait for the CPU, but the emulated CPU isn't cycle
// exact, so a byte is only delivered when the ROM has room to store it.
static int romSerialBufferFree(void) {
    uint8_t *m = X07.NSC800.Mem;
    uint16_t d = (uint16_t)((m[0x0006] | m[0x0007] << 8) + 6);
    return (m[(uint16_t)(d+1)] - m[d] - 1) & m[(uint16_t)(d+3)];
}

// Called by T6834Update(): deliver the next byte of the tape to the UART
// when the tape motor is on and the UART is receiving.
// Return 1 when a byte is available in port 0xF7.
static int tapeReceiveByte(void) {
    T6834 *p=&X07.T6834;
    int data = EOF;
    
    if (!p->tapeMotor || !(p->InF6 & 0x04) || (p->OutF6 & 0x02)) {
        return 0;
    }
    if (romSerialBufferFree() < TAPE_RX_MIN_FREE) {
        return 0;
    }
    
    pthread_mutex_lock(&TapeLock);
    if (TapeDeck.file && !TapeDeck.forWriting) {
        data = fgetc(TapeDeck.file);
    }
    pthread_mutex_unlock(&TapeLock);
    
    if (data == EOF) {
        if (!TapeDeck.endReported) {
#ifdef DEBUG_TAPE
            printf(TapeDeck.file ? "End of tape\n" : "No tape to read\n");
#endif
            TapeDeck.endReported = 1;
        }
        return 0;
    }
    
    p->OutF7 = (uint8_t)data;
    p->OutF6 |= 0x02;   // RX ready
#ifdef DEBUG_TAPE
    printf("Tape read: %02X\n", data);
#endif
    return 1;
}

// Called when the CPU asks the UART to transmit a byte
static void tapeSendByte(uint8_t data) {
    T6834 *p=&X07.T6834;
    
    if (p->tapeMotor) {
        pthread_mutex_lock(&TapeLock);
        if (TapeDeck.file && TapeDeck.forWriting) {
            fputc(data, TapeDeck.file);
        } else if (!TapeDeck.endReported) {
#ifdef DEBUG_TAPE
            printf("No blank tape to write to\n");
#endif
            TapeDeck.endReported = 1;
        }
        pthread_mutex_unlock(&TapeLock);
#ifdef DEBUG_TAPE
        if (data >= 32 && data < 127) {
            printf("Tape write: %c (%02X)\n", data, data);
        } else {
            printf("Tape write: %02X\n", data);
        }
#endif
    }
    
    // The byte is sent at once: TX buffer and shift register are empty
    p->OutF6 |= 0x05;
}

// The tape motor is on and the tape is not at its end
static int tapeIsRunning(void) {
    return X07.T6834.tapeMotor && TapeDeck.file && !TapeDeck.endReported;
}

static void closeTapeLocked(void) {
    if (TapeDeck.file) {
        fclose(TapeDeck.file);
        TapeDeck.file = NULL;
    }
    free(TapeDeck.fileName);
    TapeDeck.fileName = NULL;
    TapeDeck.forWriting = 0;
    TapeDeck.endReported = 0;
}

int insertTape(const char *fileName, int forWriting) {
    pthread_mutex_lock(&TapeLock);
    closeTapeLocked();
    TapeDeck.file = fopen(fileName, forWriting ? "wb" : "rb");
    TapeDeck.forWriting = forWriting ? 1 : 0;
    int ok = TapeDeck.file != NULL;
    if (ok) {
        TapeDeck.fileName = strdup(fileName);
    }
    pthread_mutex_unlock(&TapeLock);
#ifdef DEBUG_TAPE
    if (ok) {
        printf("Tape inserted for %s: %s\n", forWriting ? "writing" : "reading", fileName);
    } else {
        printf("Can't open tape %s\n", fileName);
    }
#endif
    return ok ? 0 : 1;
}

// Go back to the start of the tape. A recorded tape is then played back,
// so what was saved can be loaded again.
void rewindTape(void) {
    pthread_mutex_lock(&TapeLock);
    if (TapeDeck.file && TapeDeck.forWriting) {
        FILE *f = freopen(TapeDeck.fileName, "rb", TapeDeck.file);
        TapeDeck.file = f;
        TapeDeck.forWriting = 0;
        if (!f) {
            closeTapeLocked();
        }
    } else if (TapeDeck.file) {
        rewind(TapeDeck.file);
    }
    TapeDeck.endReported = 0;
    pthread_mutex_unlock(&TapeLock);
}

void ejectTape(void) {
    pthread_mutex_lock(&TapeLock);
    if (TapeDeck.file) {
        printf("Tape ejected\n");
    }
    closeTapeLocked();
    pthread_mutex_unlock(&TapeLock);
}

/* */
    
int LoadROM(char *fileName, word base, word len){
    FILE *f;
    f = fopen(fileName, "r");
    if (f != NULL){
        fread(X07.NSC800.Mem+base, 1, len, f);
        fclose(f);
        return 0;
    } else {
        return 1;
    }
}
    
int SaveState(char *fileName){
    FILE *f;
    f = fopen(fileName, "w");
    if (f != NULL){
        fwrite(&X07, 1, sizeof(X07State), f);
        fclose(f);
        return 0;
    } else {
        return 1;
    }
    
}
    
int LoadState(char *fileName){
    FILE *f;
    f = fopen(fileName, "r");
    if (f != NULL){
        fread(&X07, 1, sizeof(X07State), f);
        fclose(f);
        // The busy time of the T6834 is not saved: without this, a state saved
        // while it draws would wait for it forever
        t6834Busy = 0;
        X07.T6834.OutF2 |= 0x02;
        return 0;
    } else {
        return 1;
    }
    
}
    
void ResetT6834(T6834 *cpu) {
    byte *Mem=cpu->Mem;
    int i,j;
    
    memset(cpu, 0, sizeof(T6834));
    cpu->Reset = 1;
    
    // From the real X-07
    cpu->OutF0 = 0x04;
    cpu->OutF1 = 0x0d;
    cpu->OutF2 = 0x82;
    cpu->OutF3 = 0xc3;
    cpu->OutF4 = 0x80;
    cpu->OutF5 = 0xc3;
    cpu->OutF6 = 0x05;
    
    time(&cpu->BootTime);
    cpu->RefTime.tm_sec = 0;
    cpu->RefTime.tm_min = 0;
    cpu->RefTime.tm_hour = 0;
    cpu->RefTime.tm_mday = 1;
    cpu->RefTime.tm_mon = 1;
    cpu->RefTime.tm_year = 2000;
    
    // start screen scrolling at line 0
    T6834Poke(T6834SCROLLSTART,0);
    // end screen scrolling at line 3
    T6834Poke(T6834SCROLLEND,3);
    // cursor off
    T6834Poke(T6834CURSORONOFF,0);
    
    T6834Poke(T6834ONOFFSLEEPFLAGS, 0);
    
    // Copy the programmable chars 0x80 -> 0x9F and 0xE0 -> 0xFF
    // to the T6834 RAM
    for(i=0; i<32; i++){
        for(j=0; j<8; j++){
            T6834Poke((word)(T6834UDC1+i*8+j), Fonts[i+0x80][j]);
            T6834Poke((word)(T6834UDC2+i*8+j), Fonts[i+0xE0][j]);
        }
    }
    // Clear the circular key buffer
    T6834ClearKeyBuf();
    
    UDKInit(Mem);
    
    cpu->repeatKeys = 1; // Key autorepeat on
    cpu->clickOn = 1;    // Clic on key press on
    cpu->tapeMotor = 0;  // Tape motor off
    cpu->cmtMode = 0;
    cpu->lcdOn = 0;     // LCD is off
}
    
int loadX720ROM(const char *path){
    char pathBuf[512];
    snprintf(pathBuf, sizeof(pathBuf),"%s/X720.bin",path);
    int ret = LoadROM(pathBuf, X720_ROMSTART, X720_ROMEND - X720_ROMSTART + 1);
    if (!ret) {
        printf("Loaded: X720.bin at 0x%x len 0x%x\n", X720_ROMSTART, X720_ROMEND - X720_ROMSTART + 1);
    }
    return !ret;
}
    
int InitX07(const char *path){
    int ret;
    char pathBuf[512];
    
    memset(X07.NSC800.Mem, 0, NSC800_MEMSIZE);
    memset(X07.T6834.Mem, 0xFF, T6834_MEMSIZE);
    
    rscPath = (char *)path;
    snprintf(pathBuf, sizeof(pathBuf),"%s/X07.bin",rscPath);
    ret = LoadROM(pathBuf, NSC800_ROMSTART, NSC800_ROMEND - NSC800_ROMSTART + 1);
    if (ret) {
        return 1;
    } else {
        printf("Loaded: X07.bin at 0x%x len 0x%x\n", NSC800_ROMSTART, NSC800_ROMEND - NSC800_ROMSTART + 1);
    }
    
    loadX720CGRom(rscPath);
    applyMemoryConfig();
    applyX720Config();
    applySdConfig();
    
    ResetX07();
    
    return 0;
}

void ResetX07(void) {
    ResetZ80(&X07.NSC800.Regs);
    // Also clears the divider and phase of the tone generator
    ResetT6834(&X07.T6834);
    resetSdPort();
    // A tone or the bell that was playing stops with the X-07
    BelEndMs = 0;
    SpeakerFreq = 0;
    if (StopSoundCallback) {
        (*StopSoundCallback)();
    }
    // ROM entry point
    X07.NSC800.Regs.PC.W = 0xC3C3;
    // Check interrupts at the end of every slice
    X07.NSC800.Regs.IPeriod = X07_SLICE_CYCLES;
    X07.NSC800.Regs.Trace = 0;
    X07.NSC800.IntVect = INT_NONE;
}
    
void SoftResetX07(void) {
    // BASIC input loop entry point
    X07.NSC800.Regs.PC.W = 0xF23D;
    X07.NSC800.IntVect = INT_NONE;
}
    
Z80 *Registers(void){
    return &X07.NSC800.Regs;
}
    
byte *Memory(void){
    return X07.NSC800.Mem;
}
    
pX07State State(void){
    return &X07;
}
    
void StepX07(void){
    ExecZ80(&X07.NSC800.Regs);
}
    
void RunX07(void){
    RunZ80(&X07.NSC800.Regs);
}
    
void HaltX07(void) {
    X07.NSC800.isHalted = 1;
}
    
void ResumeX07(void) {
    X07.NSC800.isHalted = 0;
}

int isX07Off(void) {
    return (T6834Peek(T6834ONOFFSLEEPFLAGS) & 0x01) != 0;
}

// ON key pressed while the LCD is off: power the X-07 on again or BREAK
void ResumeFromSleep(void) {
    if (T6834Peek(T6834ONOFFSLEEPFLAGS) & 0x01) {
        // After OFF or SLEEP the T6834 has powered the CPU off (the ROM
        // loops at C5F8h waiting for it): power the CPU on again
        // The LCD stays off until the ROM displays its banner
        PowerOnRequest = 1;
    } else {
        // ON acts as BREAK
        (*LcdOnCallback)();
        SystemCmd(0x05);
    }
    X07.NSC800.isHalted = 0;
}

// Choose whether the X-720 TV interface is plugged, before InitX07()
void setX720Enabled(int enabled) {
    X720Wanted = enabled ? 1 : 0;
}

int isX720Enabled(void) {
    return X07.X720.useX720;
}

// Plug or unplug the X-720 TV interface and reset the X-07 (the RAM is
// cleared by the ROM cold start)
void ReconfigureX07(int useX720) {
    X720Wanted = useX720 ? 1 : 0;
    ReconfigureRequest = 1;
    X07.NSC800.isHalted = 0;
}

// Choose whether the ROM of the SD card commands is there, before InitX07()
void setSdRomEnabled(int enabled) {
    SdRomWanted = enabled ? 1 : 0;
}

// Add or remove the ROM of the SD card commands and reset the X-07, which only
// looks for the ROMs of its extensions when it starts
void ReconfigureSdRom(int enabled) {
    SdRomWanted = enabled ? 1 : 0;
    ReconfigureRequest = 1;
    X07.NSC800.isHalted = 0;
}

// Reset the X-07 from the menus: the emulation thread restarts it from the
// ROM entry point, as after a change of its configuration
void RestartX07(void) {
    ReconfigureRequest = 1;
    X07.NSC800.isHalted = 0;
}

// The cards: their RAM, and their ROM in the resources folder
static const struct {
    uint16_t ramSize;
    const char *rom;
} Cards[X07_CARD_COUNT] = {
    [X07_CARD_NONE] = { 0, NULL },
    [X07_CARD_XM100] = { 0x1000, NULL },
    [X07_CARD_XM101] = { 0x2000, NULL },
    [X07_CARD_XP140] = { 0x1000, "XP140.bin" },
    [X07_CARD_XP150] = { 0x1000, "XP150.bin" },
};

// Folder of the ROMs of the cards, instead of the resources folder
static char *CardRomPath = NULL;

void setCardRomPath(const char *path) {
    free(CardRomPath);
    CardRomPath = path ? strdup(path) : NULL;
}

void setMemoryConfig(int ramChip, int card) {
    RamChipWanted = ramChip ? 1 : 0;
    CardWanted = card >= 0 && card < X07_CARD_COUNT ? card : X07_CARD_NONE;
}

int isRamChipInstalled(void) {
    return RamChip;
}

int insertedCard(void) {
    return Card;
}

uint16_t ramTop(void) {
    return RamTop;
}

void ReconfigureRamChip(int ramChip) {
    RamChipWanted = ramChip ? 1 : 0;
    ReconfigureRequest = 1;
    X07.NSC800.isHalted = 0;
}

void ChangeCard(int card) {
    CardWanted = card >= 0 && card < X07_CARD_COUNT ? card : X07_CARD_NONE;
    CardChangeRequest = 1;
    // A card is inserted or removed with the X-07 off: switch it off
    if (!(T6834Peek(T6834ONOFFSLEEPFLAGS) & 0x01)) {
        SystemCmd(0x04);
    }
    X07.NSC800.isHalted = 0;
}

void RestoreRam(const uint8_t *data, size_t len) {
    size_t size = (size_t)RamTop - NSC800_RAMSTART + 1;
    memcpy(X07.NSC800.Mem + NSC800_RAMSTART, data, len < size ? len : size);
}

// Map the RAM of the internal chip and of the card after the 8 KB of RAM,
// so that the RAM is contiguous ("Les mystères du X-07", figure 19): with the
// chip, the RAM of the card is at 4000h, otherwise at 2000h. Without memory
// the RAM area reads FFh. Load the ROM of the card at 6000h, or FFh.
static void applyMemoryConfig(void) {
    int card = CardWanted;
    uint16_t previousTop = RamTop;
    
    if (Cards[card].rom) {
        char pathBuf[512];
        snprintf(pathBuf, sizeof(pathBuf), "%s/%s",
                 CardRomPath ? CardRomPath : rscPath, Cards[card].rom);
        if (LoadROM(pathBuf, XPCARD_ROMSTART, XPCARD_ROMEND - XPCARD_ROMSTART + 1)) {
            printf("Card ROM %s not found\n", Cards[card].rom);
            card = X07_CARD_NONE;
        } else {
            printf("Loaded: %s at 0x%x\n", Cards[card].rom, XPCARD_ROMSTART);
        }
    }
    if (!Cards[card].rom) {
        memset(X07.NSC800.Mem + XPCARD_ROMSTART, 0xFF, XPCARD_ROMEND - XPCARD_ROMSTART + 1);
    }
    
    RamChip = RamChipWanted;
    Card = card;
    RamTop = 0x1FFF + (RamChip ? 0x2000 : 0) + Cards[card].ramSize;
    if (RamTop > previousTop) {
        memset(X07.NSC800.Mem + previousTop + 1, 0, RamTop - previousTop);
    }
    if (RamTop < NSC800_RAMEND) {
        memset(X07.NSC800.Mem + RamTop + 1, 0xFF, NSC800_RAMEND - RamTop);
    }
    printf("RAM: %d KB (RAM chip %s, card %d)\n", (RamTop + 1) / 1024,
           RamChip ? "installed" : "removed", Card);
}

// Load the ROM of the SD card commands when it is wanted, otherwise remove it.
// The X-07 finds it by itself at 9800h, as the ROM of an extension.
static void applySdConfig(void) {
    char pathBuf[512];
    snprintf(pathBuf, sizeof(pathBuf), "%s/X720SD.bin", rscPath);
    memset(X07.NSC800.Mem + SDCARD_ROMSTART, 0, SDCARD_ROMEND - SDCARD_ROMSTART + 1);
    SdRomLoaded = SdRomWanted
        && !LoadROM(pathBuf, SDCARD_ROMSTART, SDCARD_ROMEND - SDCARD_ROMSTART + 1);
    if (SdRomLoaded) {
        printf("Loaded: X720SD.bin at 0x%x\n", SDCARD_ROMSTART);
    }
}

// Load the X-720 ROM when the interface is wanted, otherwise remove it so
// that the X-07 ROM doesn't find its "love" signature at A000h
static void applyX720Config(void) {
    memset(&X07.X720, 0, sizeof(X07.X720));
    memset(X07.NSC800.Mem + X720_ROMSTART, 0, X720_ROMEND - X720_ROMSTART + 1);
    memset(X07.NSC800.Mem + X720_VRAMSTART, 0, X720_VRAMEND - X720_VRAMSTART + 1);
    
    if (X720Wanted && loadX720ROM(rscPath)) {
        X07.X720.useX720 = 1;
        printf("X-720 initialized\n");
    } else {
        X07.X720.useX720 = 0;
        if (X720Wanted) {
            printf("X-720 ROM not found\n");
        }
    }
}

// Restart the CPU at the ROM entry point, keeping the RAM and the T6834
// state. The ROM asks the T6834 its ON state: after SLEEP it resumes the
// program, otherwise it does a warm start.
static void PowerOnCPU(void) {
    T6834 *p=&X07.T6834;
    
    printf("Power on\n");
    // A card inserted or removed while the X-07 was off
    if (CardChangeRequest) {
        CardChangeRequest = 0;
        applyMemoryConfig();
    }
    ResetZ80(&X07.NSC800.Regs);
    X07.NSC800.Regs.PC.W = 0xC3C3;
    X07.NSC800.IntVect = INT_NONE;
    
    // Forget the command or response the T6834 was exchanging with the CPU
    p->BufInPtr = 0;
    p->BufOutPtr = 0;
    p->NbOutputs = 0;
    p->OutF2 &= ~0x01;
    p->SystemCmd = 0;
    p->replyPending = 0;
    resetSdPort();
}
    
void setOutZ80Callback(void (*cb)(word, byte, char*, void *), void *data){
    OutZ80Callback = cb;
    OutZ80CbData = data;
}
    
void setInZ80Callback(void (*cb)(word, byte, void *), void *data){
    InZ80Callback = cb;
    InZ80CbData = data;
}
    
void setDebugCallback(void (*cb)(void *), void *data){
    DebugCallback = cb;
    DebugCbData = data;
}
    
void KeyPressed(int chr){
    T6834 *p=&X07.T6834;
    if (!p->lockKeys) {
        if (p->clickOn) {
            (*PlayClicCallback)();
        }
        T6834PutKeyInBuf((uint8_t)chr);
    }
}

void ShiftState(int pressed){
    T6834 *p=&X07.T6834;
    p->shift = pressed;
    if (p->drawUDK) {
        DrawUDK();
    }
}
    
// STRIG (F6) is read by the Strig command and the Test Key command, it is
// not typed in the key buffer: it clicks when it is pressed, as the keys
// that are typed
void StrigKey(int isDown) {
    if (isDown && strigKeyValue != 0x00 && X07.T6834.clickOn && PlayClicCallback) {
        (*PlayClicCallback)();
    }
    strigKeyValue = isDown ? 0x00 : 0xFF;
    HoldKey(X07_KEY_F6, isDown);
}
    
void Strig1Key(int isDown) {
    strig1KeyValue = isDown ? 0x00 : 0xFF;
}
    
void StickKey(int code, int state) {
    switch(code) {
            
            // left
        case leftArrowX07Code:
            if (stickKeyValue==0x31) {
                stickKeyValue = 0x38;
            } else if (stickKeyValue==0x35) {
                stickKeyValue = 0x36;
            } else if (stickKeyValue==0x36) {
                stickKeyValue = state ? 0x36 : 0x35;
            } else if (stickKeyValue==0x38) {
                stickKeyValue = state ? 0x38 : 0x31;
            } else {
                stickKeyValue = state ? 0x37 : 0x30;
            }
            break;
            
            // right
        case rightArrowX07Code:
            if (stickKeyValue==0x31) {
                stickKeyValue = 0x32;
            } else if (stickKeyValue==0x32) {
                stickKeyValue= state ? 0x32 : 0x31;
            } else if (stickKeyValue==0x34) {
                stickKeyValue = state ? 0x34 : 0x35;
            } else if (stickKeyValue==0x35) {
                stickKeyValue = 0x34;
            } else {
                stickKeyValue = state ? 0x33 : 0x30;
            }
            break;
            
            // up
        case upArrowX07Code:
            if (stickKeyValue==0x32) {
                stickKeyValue= state ? 0x32 : 0x33;
            } else if (stickKeyValue==0x33) {
                stickKeyValue = 0x32;
            } else if (stickKeyValue==0x37) {
                stickKeyValue = 0x38;
            } else if (stickKeyValue==0x38) {
                stickKeyValue = state ? 0x38 : 0x37;
            } else {
                stickKeyValue = state ? 0x31 : 0x30;
            }
            break;
            
            // down
        case downArrowX07Code:
            if (stickKeyValue==0x33) {
                stickKeyValue = 0x34;
            } else if (stickKeyValue==0x34) {
                stickKeyValue = state ? 0x34 : 0x33;
            } else if (stickKeyValue==0x36) {
                stickKeyValue = state ? 0x36 : 0x37;
            } else if (stickKeyValue==0x37) {
                stickKeyValue = 0x36;
            } else {
                stickKeyValue = state ? 0x35 : 0x30;
            }
            break;
    }
}
    
void SystemCmd(int cmd){
    T6834 *p=&X07.T6834;
    p->SystemCmd = cmd;
}
    
void GrphMode(void){
    T6834 *p=&X07.T6834;
    if (T6834Peek(0xC00C)){
        T6834Poke(0xC00C, 0x00);
        p->keyMode = 0;
    } else {
        T6834Poke(0xC00C, 0x02);
        p->keyMode = 2;
    }
}
    
void loadCasFile(const char *filename) {
    uint8_t *buffer;
    size_t bufferLen;
    size_t headerLen = 16;
    
    size_t txttab = 0x553; // txttab = start of BASIC program
    
    size_t vartab = 0x322;
    size_t strend = 0x326;
    
    FILE *fp;
    fp = fopen(filename, "r");
    if (fp != NULL){
        HaltX07();
        fseek(fp, 0L, SEEK_END);
        bufferLen = ftell(fp);
        rewind(fp);
        // The program follows the 16-byte header (10 x D3 and the name). Six
        // zero bytes are added after it, as the BASIC interpreter expects.
        size_t dataLen = bufferLen > headerLen ? bufferLen-headerLen : 0;
        if (txttab+dataLen+8 > 0x8000) {
            dataLen = 0x8000-txttab-8;
        }
        size_t progLen = dataLen+6;
        buffer = (uint8_t *)calloc(progLen, 1);
        fseek(fp, headerLen, SEEK_SET);
        dataLen = fread(buffer, 1, dataLen, fp);
        fclose(fp);
        for(size_t i=0;i<progLen;i++) {
            X07.NSC800.Mem[txttab+i] = buffer[i];
        }
        free(buffer);
        X07.NSC800.Mem[vartab] = (txttab+progLen+2) % 256;
        X07.NSC800.Mem[vartab+1] = (txttab+progLen+2) / 256;
        
        X07.NSC800.Mem[strend] = (txttab+progLen+2) % 256;
        X07.NSC800.Mem[strend+1] = (txttab+progLen+2) / 256;
        ResumeX07();
        printf("Loaded: %s\n", filename);
    }
}
    
size_t basProgLen(void) {
    size_t startBas = 0x553; // start of BASIC program
    do {
        startBas = X07.NSC800.Mem[startBas]+X07.NSC800.Mem[startBas+1]*256;
    } while (X07.NSC800.Mem[startBas] != 0 && X07.NSC800.Mem[startBas+1] != 0);
    return startBas - 0x553 + 11;
}

void saveCasFile(const char *filename) {
    size_t txttab = 0x553; // txttab = start of BASIC program
    
    FILE *fp;
    fp = fopen(filename, "w");
    if (fp != NULL){
        HaltX07();
        size_t progLen = basProgLen();;
        for(int i=0; i<10;i++){
            fputc(0xD3,fp);
        }
        fprintf(fp,"CanX07");
        fwrite(X07.NSC800.Mem+txttab, 1, progLen, fp);
        ResumeX07();
        fclose(fp);
        
        printf("Saved: %s\n", filename);
    }
}

// Load a binary file in the RAM at 2000h. The part of the file that goes
// beyond the end of the RAM is ignored.
void loadBinFile(const char *filename) {
    const size_t org = 0x2000; // load address
    
    FILE *fp = fopen(filename, "rb");
    if (fp != NULL){
        HaltX07();
        size_t len = org <= RamTop ? fread(X07.NSC800.Mem + org, 1, RamTop + 1 - org, fp) : 0;
        fclose(fp);
        ResumeX07();
        printf("Loaded: %s, %zu bytes\n", filename, len);
    }
}
