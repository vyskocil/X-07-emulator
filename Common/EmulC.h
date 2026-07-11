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

#define DEBUG_IO 1
//#define DEBUG_X720 1
//#define DEBUG_X720_VRAM 1
//#define DEBUG_X720_FULL_VRAM 1

#define X07_CPU_HZ 1574800UL
#define SYNC_HZ    200
#define SLICE_NS   (1000000000ULL / SYNC_HZ)

#define CURSOR_BLINK_SPEED 1200

#define NSC800_MEMSIZE 0xFFFF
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
#define X720_MODE4_VRAMSTART 0x8000
#define X720_MODE4_VRAMEND 0x8BFF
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
    uint8_t Out90;
    uint8_t OutF0;
    uint8_t OutF1;
    uint8_t OutF2;
    uint8_t OutF3;
    uint8_t OutF4;
    uint8_t OutF5;
    uint8_t OutF6;
    uint8_t OutF7;
    int SystemCmd;
    int CursorX, CursorY, CursorBlinkCpt;
    time_t BootTime;
    struct tm RefTime;
    struct tm TmpTime;
    uint8_t lockKeys;
    uint8_t repeatKeys; // 1=auto repeat is on
    uint8_t clickOn;    // 1=keyboard emit click sound
    uint8_t keyMode;    // 0=normal 1=kana 2=graph 3=num
    uint8_t shift;      // 1=SHIFT key is pressed
    uint8_t tapeMotor;
    uint8_t tapeRead;
    uint8_t tapeCpt;
    uint8_t tapeOn;
    uint8_t cmtMode;
    uint16_t soundFreq; // current sound frequency (registers $F2/$F3)
    uint8_t soundOn;    // 1=sound is playing
    uint8_t lcdOn;      // 1=LCD is switched ON
    uint8_t drawUDK;    // 1=UDK are displayed on the 4th LCD line
    uint8_t udkOn;
    uint8_t spOn;       // 1=Start program is ON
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
    
    uint8_t port80;
    
    int rstcCount;
} X720;

typedef struct _X07State {
    NSC800 NSC800;
    T6834 T6834;
    X720 X720;

    uint8_t useXP140;
    FILE *tapeFile;
    int tapeOpenForWriting;
} X07State, *pX07State;

typedef struct _T6834Op {
    int nbInputs;
    int nbOutputs;
    char *descr;
    void (*fun)(void);
} T6834Op;

static const int keyTblGraph[256] = {
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x0d,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x20,0x00,0x00,0x00, 0x0c,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x9c,0xf0,0x9a,0x80,
    0x8a,0xe9,0x90,0x91, 0x92,0x93,0xec,0xe0, 0xf2,0xf1,0x81,0x82, 0x00,0x00,0x00,0x83,
    0xe7,0x88,0xed,0xe4, 0xef,0x99,0xfd,0x9d, 0xfe,0xf9,0xe5,0x9b, 0xf4,0xf5,0x89,0x9e,
    0xf7,0x8b,0xf6,0x9f, 0x97,0x94,0x95,0xfb, 0x98,0x96,0xe1,0x84, 0x00,0x85,0xfc,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x81,0x82, 0x9c,0xf0,0x9a,0x80,
    0xe7,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x84, 0x00,0x85,0xfc,0x00,
    0x00,0x00,0x83,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00
};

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

void T6834Update(void);
void T6834Read(void);
uint16_t T6834DataRead(void);
char *T6834DataSend(void);
void T6834LogOutputs(void);

void ReceiveFromTape(void);
void SendToTape(void);
void closeTape(void);

void loadListing(const char *filename);
void loadCasFile(const char *filename);
void loadBinFile(const char *filename);
void saveCasFile(const char *filename);
void typeRun(void);
void runSampleProg(char *path, char *fileName);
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
void SendFuncKey(int n);

void GrphMode(void);
uint16_t translateX720Addr(uint16_t addr);

int LoadState(char *);
int SaveState(char *);
#ifdef __cplusplus
}
#endif
