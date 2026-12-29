//
//  main.c
//  X-07 SDL front end
//
//  Canon X-07 emulator front end built on SDL3, for Windows (MinGW-w64) and
//  any other platform SDL3 supports. It plays the role of the macOS Swift
//  code: it provides the callbacks of the emulator core (Common/EmulC.c),
//  draws the LCD and the X-720 TV screen, plays the buzzer and feeds the
//  keyboard.
//

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "EmulC.h"
#include "X07.h"
#include "defines.h"
#include "platform.h"

#ifndef _WIN32
// The native menu bar is Windows only: elsewhere the keyboard shortcuts
// give access to the commands
void PlatformInstallMenu(SDL_Window *window, Uint32 commandEventType) {
    (void)window;
    (void)commandEventType;
}
void PlatformUpdateMenu(bool tapeInserted, bool x720Interface, bool x720Snow,
                        bool basicExtension, bool sdCard) {
    (void)tapeInserted;
    (void)x720Interface;
    (void)x720Snow;
    (void)basicExtension;
    (void)sdCard;
}
#endif

// MARK: - Layout

#define LCD_MARGIN      12
#define LCD_TEX_W       (LCD_PIXELS_WIDTH * LCD_PIXEL_SIZE)
#define LCD_TEX_H       (LCD_PIXELS_HEIGHT * LCD_PIXEL_SIZE)
#define HELP_H          24
#define MAIN_W          (LCD_TEX_W + 2 * LCD_MARGIN)
#define MAIN_H          (LCD_TEX_H + 2 * LCD_MARGIN + HELP_H)
#define MAIN_SCALE      2

#define X720_BORDER     32
#define X720_TEX_W      (X720_PIXELS_WIDTH + 2 * X720_BORDER)
#define X720_TEX_H      (X720_PIXELS_HEIGHT + 2 * X720_BORDER)

// MARK: - State shared with the emulation thread

static SDL_Window *mainWindow = NULL;
static SDL_Renderer *mainRenderer = NULL;
static SDL_Texture *lcdTexture = NULL;

static SDL_Window *x720Window = NULL;
static SDL_Renderer *x720Renderer = NULL;
static SDL_Texture *x720Texture = NULL;

// One byte per LCD pixel, written by the emulator core callbacks
static volatile uint8_t lcdPixels[LCD_PIXELS_WIDTH * LCD_PIXELS_HEIGHT];
static volatile int lcdOn = 0;

// X-07 key codes currently pressed (for the T6834 "test key" command)
static volatile uint8_t keyDown[256];
// X-07 key code produced by each scancode, to release it on key up
static int scancodeKey[SDL_SCANCODE_COUNT];
static SDL_Scancode lastScancode = SDL_SCANCODE_UNKNOWN;

static Uint32 commandEvent = 0;     // menu command, user.code = CMD_*
static Uint32 dialogEvent = 0;      // file chosen, user.code = CMD_*, data1 = path
static Uint32 x720OpenEvent = 0;    // the X-720 ROM opens its screen

static char *tapeName = NULL;
static bool tapeWriting = false;
static bool x720Setting = true;
static bool x720SnowSetting = false;    // the snow of the real X-720, off by default
static bool basicExtension = true;      // the ROM of LOAD, SAVE"SD:NAME" and @DIR
static char *sdFolder = NULL;           // plays the SD card, NULL for no card
static char *settingsPath = NULL;

// MARK: - Buzzer

#define AUDIO_RATE 44100
static SDL_AudioStream *audioStream = NULL;
static SDL_AtomicInt toneFrequency;     // continuous tone, 0 = silent
static SDL_AtomicInt clickSamples;      // samples left of the key click
static double tonePhase = 0;
static double clickPhase = 0;

static void SDLCALL AudioCallback(void *userdata, SDL_AudioStream *stream,
                                  int additional, int total) {
    (void)userdata;
    (void)total;
    float buffer[512];
    int samples = additional / (int)sizeof(float);
    while (samples > 0) {
        int n = samples < 512 ? samples : 512;
        int freq = SDL_GetAtomicInt(&toneFrequency);
        for (int i = 0; i < n; i++) {
            float v = 0;
            if (SDL_GetAtomicInt(&clickSamples) > 0) {
                SDL_AddAtomicInt(&clickSamples, -1);
                v = clickPhase < 0.5 ? 0.25f : -0.25f;
                clickPhase += 1200.0 / AUDIO_RATE;
                if (clickPhase >= 1) clickPhase -= 1;
            } else if (freq > 0) {
                v = tonePhase < 0.5 ? 0.25f : -0.25f;
                tonePhase += (double)freq / AUDIO_RATE;
                if (tonePhase >= 1) tonePhase -= 1;
            }
            buffer[i] = v;
        }
        SDL_PutAudioStreamData(stream, buffer, n * (int)sizeof(float));
        samples -= n;
    }
}

static void OpenAudio(void) {
    SDL_AudioSpec spec = { SDL_AUDIO_F32, 1, AUDIO_RATE };
    audioStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                            AudioCallback, NULL);
    if (audioStream) {
        SDL_ResumeAudioStreamDevice(audioStream);
    } else {
        SDL_Log("No audio: %s", SDL_GetError());
    }
}

// MARK: - Emulator core callbacks

static void PsetCallback(int x, int y) {
    if (x >= 0 && y >= 0 && x < LCD_PIXELS_WIDTH && y < LCD_PIXELS_HEIGHT) {
        lcdPixels[x + y * LCD_PIXELS_WIDTH] = 1;
    }
}

static void PresetCallback(int x, int y) {
    if (x >= 0 && y >= 0 && x < LCD_PIXELS_WIDTH && y < LCD_PIXELS_HEIGHT) {
        lcdPixels[x + y * LCD_PIXELS_WIDTH] = 0;
    }
}

static int PointCallback(int x, int y) {
    if (x >= 0 && y >= 0 && x < LCD_PIXELS_WIDTH && y < LCD_PIXELS_HEIGHT) {
        return lcdPixels[x + y * LCD_PIXELS_WIDTH] ? 0xFF : 0x00;
    }
    return 0xFF;
}

static void LineCallback(int x1, int y1, int x2, int y2, int c) {
    (void)c;
    int m = abs(x2 - x1);
    int n = abs(y2 - y1);
    int t;
    if (m > n) {
        if (x2 < x1) { t = x1; x1 = x2; x2 = t; t = y1; y1 = y2; y2 = t; }
        for (int i = 0; i <= m; i++) {
            PsetCallback(x1 + i, y2 > y1 ? y1 + n * i / m : y1 - n * i / m);
        }
    } else {
        if (y2 < y1) { t = x1; x1 = x2; x2 = t; t = y1; y1 = y2; y2 = t; }
        for (int i = 0; i <= n; i++) {
            int dx = n ? m * i / n : 0;
            PsetCallback(x2 > x1 ? x1 + dx : x1 - dx, y1 + i);
        }
    }
}

static void CircleCallback(int x, int y, int r) {
    double xlim = SDL_sqrt((double)(r * r) / 2);
    int cy = r;
    for (int cx = 0; cx <= xlim; cx++) {
        double d1 = cx * cx + cy * cy - r * r;
        double d2 = cx * cx + (cy - 1) * (cy - 1) - r * r;
        if (SDL_fabs(d1) > SDL_fabs(d2)) cy--;
        PsetCallback(cx + x, cy + y);
        PsetCallback(cx + x, -cy + y);
        PsetCallback(-cx + x, cy + y);
        PsetCallback(-cx + x, -cy + y);
        PsetCallback(cy + x, cx + y);
        PsetCallback(cy + x, -cx + y);
        PsetCallback(-cy + x, cx + y);
        PsetCallback(-cy + x, -cx + y);
    }
}

static void LineClearCallback(int n) {
    for (int y = n * 8; y < n * 8 + 8 && y < LCD_PIXELS_HEIGHT; y++) {
        for (int x = 0; x < LCD_PIXELS_WIDTH; x++) {
            lcdPixels[x + y * LCD_PIXELS_WIDTH] = 0;
        }
    }
}

// Draw a byte b (8 px horizontal line) at column c (x=8*c) and line y
static void DrawByteCallback(int c, int y, unsigned char b) {
    for (int i = 0; i < 8; i++) {
        if (b & 0x80) {
            PsetCallback(c * 8 + i, y);
        } else {
            PresetCallback(c * 8 + i, y);
        }
        b <<= 1;
    }
}

static void ClearLcd(void) {
    for (int i = 0; i < LCD_PIXELS_WIDTH * LCD_PIXELS_HEIGHT; i++) {
        lcdPixels[i] = 0;
    }
}

static void UpdateLcdCallback(void) {
    // The LCD is redrawn at every frame
}

static void LcdOnCallback(void) {
    lcdOn = 1;
}

static void LcdOffCallback(void) {
    lcdOn = 0;
}

static void ScrollExetCallback(int l1, int l2) {
    if (l1 < 0 || l1 > 3 || l2 < 0 || l2 > 3 || l1 > l2) {
        return;
    }
    for (int y = l1 * 8; y < l2 * 8; y++) {
        for (int x = 0; x < LCD_PIXELS_WIDTH; x++) {
            lcdPixels[x + y * LCD_PIXELS_WIDTH] = lcdPixels[x + (y + 8) * LCD_PIXELS_WIDTH];
        }
    }
    LineClearCallback(l2);
}

static int TestKeyCallback(int code) {
    return code >= 0 && code < 256 && keyDown[code] ? 1 : 0;
}

static void PlaySoundCallback(int freq) {
    SDL_SetAtomicInt(&toneFrequency, freq);
}

static void StopSoundCallback(void) {
    SDL_SetAtomicInt(&toneFrequency, 0);
}

static void PlayClicCallback(void) {
    SDL_SetAtomicInt(&clickSamples, AUDIO_RATE / 100);  // 10 ms
}

static void PlayLongClic(void) {
    SDL_SetAtomicInt(&clickSamples, AUDIO_RATE * 6 / 100);  // 60 ms
}

static void OpenX720WindowCallback(void) {
    // Called by the emulation thread: windows belong to the main thread
    SDL_Event event;
    SDL_zero(event);
    event.type = x720OpenEvent;
    SDL_PushEvent(&event);
}

static void RefreshX720ScreenCallback(uint16_t addr) {
    // The X-720 screen is redrawn at every frame
    (void)addr;
}

// MARK: - Rendering

static uint32_t Rgb(float r, float g, float b) {
    return ((uint32_t)(r * 255 + 0.5f) << 16) | ((uint32_t)(g * 255 + 0.5f) << 8)
        | (uint32_t)(b * 255 + 0.5f);
}

static void RenderMainWindow(void) {
    static uint32_t pixels[LCD_TEX_W * LCD_TEX_H];
    const uint32_t background = Rgb(0.7f, 0.75f, 0.7f);
    const uint32_t ink = Rgb(0.2f, 0.2f, 0.2f);

    for (int i = 0; i < LCD_TEX_W * LCD_TEX_H; i++) {
        pixels[i] = background;
    }
    if (lcdOn) {
        // Each LCD pixel is a 3x3 dot in a 4x4 cell, like on macOS
        for (int y = 0; y < LCD_PIXELS_HEIGHT; y++) {
            for (int x = 0; x < LCD_PIXELS_WIDTH; x++) {
                if (!lcdPixels[x + y * LCD_PIXELS_WIDTH]) continue;
                for (int j = 0; j < LCD_PIXEL_SIZE - 1; j++) {
                    uint32_t *row = &pixels[(y * LCD_PIXEL_SIZE + j) * LCD_TEX_W + x * LCD_PIXEL_SIZE];
                    for (int i = 0; i < LCD_PIXEL_SIZE - 1; i++) {
                        row[i] = ink;
                    }
                }
            }
        }
    }
    SDL_UpdateTexture(lcdTexture, NULL, pixels, LCD_TEX_W * (int)sizeof(uint32_t));

    SDL_SetRenderDrawColor(mainRenderer, 48, 48, 52, 255);
    SDL_RenderClear(mainRenderer);
    SDL_FRect dst = { LCD_MARGIN, LCD_MARGIN, LCD_TEX_W, LCD_TEX_H };
    SDL_RenderTexture(mainRenderer, lcdTexture, NULL, &dst);

    SDL_SetRenderDrawColor(mainRenderer, 170, 170, 175, 255);
    SDL_RenderDebugText(mainRenderer, LCD_MARGIN, LCD_MARGIN * 2 + LCD_TEX_H,
                        "Esc ON/BRK  F12 OFF  F1-F5  F6 STRIG  F7 GRPH");
    SDL_RenderDebugText(mainRenderer, LCD_MARGIN, LCD_MARGIN * 2 + LCD_TEX_H + 12,
                        "Ins INS  Del DEL  Home HOME/CLR");
    SDL_RenderPresent(mainRenderer);
}

// X-720 palettes, the same as the macOS X720View, in the order of
// X720_PALETTE_TEXT and the others
enum { PAL_MODE0, PAL_MONO, PAL_COLOR1, PAL_COLOR2 };
static const float x720Palettes[4][4][3] = {
    { {0.0f, 0.48f, 0.0f}, {0.19f, 0.82f, 0.0f}, {0.42f, 0.15f, 0.0f}, {1.0f, 0.71f, 0.0f} },
    { {0.05f, 0.08f, 0.14f}, {0.19f, 0.82f, 0.0f}, {0.05f, 0.08f, 0.14f}, {0.96f, 0.94f, 0.90f} },
    { {0.19f, 0.82f, 0.0f}, {0.75f, 0.89f, 0.0f}, {0.10f, 0.25f, 0.90f}, {0.60f, 0.19f, 0.21f} },
    { {0.96f, 0.94f, 0.90f}, {0.25f, 0.68f, 0.44f}, {0.78f, 0.30f, 0.93f}, {0.83f, 0.50f, 0.0f} },
};

static uint32_t X720Color(int palette, int n) {
    const float *c = x720Palettes[palette][n & 3];
    return Rgb(c[0], c[1], c[2]);
}

static uint32_t x720Pixels[X720_TEX_W * X720_TEX_H];

// Fill a rectangle given in X-720 screen pixels (256x192)
static void X720Fill(int x, int y, int w, int h, uint32_t color) {
    for (int j = y; j < y + h; j++) {
        if (j < 0 || j >= X720_PIXELS_HEIGHT) continue;
        uint32_t *row = &x720Pixels[(j + X720_BORDER) * X720_TEX_W + X720_BORDER];
        for (int i = x; i < x + w; i++) {
            if (i >= 0 && i < X720_PIXELS_WIDTH) row[i] = color;
        }
    }
}

// Draws the whole X-720 screen from its VRAM, a port of X720View.updateLayer
static void RenderX720Window(void) {
    pX07State state = State();
    uint8_t *mem = Memory();
    int palette = state->X720.palette;
    int text = !state->X720.graph;
    X720GraphicMode graphic = x720GraphicMode(state->X720.grMode);

    uint32_t border = X720Color(PAL_MONO, 0);
    uint32_t background = X720Color(PAL_MONO, 0);
    int borderSet = text ? 0 : x720BorderSet(191);
    if (text) {
        background = palette ? X720Color(PAL_MODE0, 2) : X720Color(PAL_MODE0, 0);
    } else if (graphic.bpp == 2) {
        // 4 colors: the border and the background are color 0
        border = X720Color(PAL_COLOR1 + borderSet, 0);
        background = border;
    } else {
        // 2 colors: black background, border of the ink color
        border = X720Color(PAL_MONO, 2 * borderSet + 1);
    }
    for (int i = 0; i < X720_TEX_W * X720_TEX_H; i++) {
        x720Pixels[i] = border;
    }
    if (!text && state->X720.CSS0) {
        // The bytes choose the color set: the border changes with the lines
        for (int y = 0; y < X720_PIXELS_HEIGHT; y++) {
            int set = x720BorderSet(y);
            uint32_t *row = &x720Pixels[(y + X720_BORDER) * X720_TEX_W];
            uint32_t left = graphic.bpp == 2 ? X720Color(PAL_COLOR1 + borderSet, 0) : X720Color(PAL_MONO, 2 * borderSet + 1);
            uint32_t right = graphic.bpp == 2 ? X720Color(PAL_COLOR1 + set, 0) : X720Color(PAL_MONO, 2 * set + 1);
            for (int i = 0; i < X720_BORDER; i++) {
                row[i] = left;
                row[X720_BORDER + X720_PIXELS_WIDTH + i] = right;
            }
            borderSet = set;    // the left of the next line
        }
    }
    X720Fill(0, 0, X720_PIXELS_WIDTH, X720_PIXELS_HEIGHT, background);

    if (text) {
        // Text: 32x16 chars of 8x12 pixels, attributes 0x1000 bytes further
        for (int n = 0; n < X720_TEXT_COL * X720_TEXT_ROW; n++) {
            int x = (n % X720_TEXT_COL) * 8;
            int y = (n / X720_TEXT_COL) * 12;
            uint8_t a = mem[translateX720Addr((uint16_t)(X720_VRAMSTART + n + 0x1000))];
            uint8_t c = mem[translateX720Addr((uint16_t)(X720_VRAMSTART + n))];
            int graphic = a & 0x04;
            int inverse = a & 0x01;
            int pal = x720ColorSet(a);
            uint32_t color1, color2;
            uint8_t rows[12];

            if (!graphic) {
                color1 = X720Color(PAL_MODE0, pal ? (inverse ? 2 : 3) : (inverse ? 0 : 1));
                color2 = X720Color(PAL_MODE0, pal ? (inverse ? 3 : 2) : (inverse ? 1 : 0));
                for (int j = 0; j < 12; j++) {
                    rows[j] = x720FontRow(c, j);
                }
            } else {
                // Semi-graphic char: 2x3 blocks (bits c..h), color in bits 6-7
                color1 = pal ? X720Color(PAL_COLOR2, c >> 6) : X720Color(PAL_COLOR1, c >> 6);
                color2 = X720Color(PAL_MONO, 0);
                for (int j = 0; j < 12; j++) {
                    int shift = 5 - (j / 4) * 2;
                    uint8_t left = (c >> shift) & 1;
                    uint8_t right = (c >> (shift - 1)) & 1;
                    rows[j] = (uint8_t)((left ? 0xF0 : 0) | (right ? 0x0F : 0));
                }
            }
            for (int j = 0; j < 12; j++) {
                uint8_t m = rows[j];
                for (int k = 0; k < 8; k++) {
                    X720Fill(x + k, y + j, 1, 1, (m & 0x80) ? color1 : color2);
                    m <<= 1;
                }
            }
        }

    } else {
        // Graphic mode: elements of 1 or 2 bits from 8000h, line by line
        int perByte = 8 / graphic.bpp;
        int bytesPerLine = graphic.width / perByte;
        int xSize = X720_PIXELS_WIDTH / graphic.width;
        int ySize = X720_PIXELS_HEIGHT / graphic.height;
        for (int i = 0; i < bytesPerLine * graphic.height; i++) {
            uint8_t b = mem[translateX720Addr((uint16_t)(X720_VRAMSTART + i))];
            int set = x720ColorSet(b);
            int line = i / bytesPerLine;
            int first = (i % bytesPerLine) * perByte;
            for (int j = 0; j < perByte; j++) {
                int x = (first + j) * xSize;
                if (graphic.bpp == 2) {
                    X720Fill(x, line * ySize, xSize, ySize, X720Color(PAL_COLOR1 + set, b >> 6));
                    b <<= 2;
                } else {
                    if (b & 0x80) {
                        X720Fill(x, line * ySize, xSize, ySize, X720Color(PAL_MONO, 2 * set + 1));
                    }
                    b <<= 1;
                }
            }
        }
    }

    // Snow: the bytes the MC6847 got from the CPU during the last frame,
    // each on one line of the picture
    static X720SnowBar bars[X720_SNOW_MAX];
    int barCount = x720SnowBars(bars, X720_SNOW_MAX);
    for (int n = 0; n < barCount; n++) {
        uint8_t dots[16];
        int count = x720SnowDots(&bars[n], dots);
        for (int k = 0; k < count; k++) {
            X720Fill(bars[n].column * 8 + k, bars[n].line, 1, 1, X720Color(dots[k] >> 2, dots[k] & 3));
        }
    }

    SDL_UpdateTexture(x720Texture, NULL, x720Pixels, X720_TEX_W * (int)sizeof(uint32_t));
    SDL_RenderClear(x720Renderer);
    SDL_RenderTexture(x720Renderer, x720Texture, NULL, NULL);
    SDL_RenderPresent(x720Renderer);
}

// MARK: - Settings (an .ini file in the user's application data folder)

static void LoadSettings(void) {
    char *dir = SDL_GetPrefPath("bleuazur", "X-07");
    if (!dir) {
        return;
    }
    SDL_asprintf(&settingsPath, "%sX-07.ini", dir);
    SDL_free(dir);

    FILE *f = fopen(settingsPath, "r");
    if (!f) {
        return;
    }
    char line[2048];
    while (fgets(line, sizeof(line), f)) {
        int value;
        if (sscanf(line, " X720Interface = %d", &value) == 1) {
            x720Setting = value != 0;
        } else if (sscanf(line, " X720Snow = %d", &value) == 1) {
            x720SnowSetting = value != 0;
        } else if (sscanf(line, " BasicExtension = %d", &value) == 1) {
            basicExtension = value != 0;
        } else if (SDL_strncmp(line, "SDFolder=", 9) == 0) {
            line[strcspn(line, "\r\n")] = 0;
            SDL_free(sdFolder);
            sdFolder = line[9] ? SDL_strdup(line + 9) : NULL;
        }
    }
    fclose(f);
}

static void SaveSettings(void) {
    FILE *f = settingsPath ? fopen(settingsPath, "w") : NULL;
    if (!f) {
        return;
    }
    fprintf(f, "[Setup]\nX720Interface=%d\nX720Snow=%d\nBasicExtension=%d\n",
            x720Setting ? 1 : 0, x720SnowSetting ? 1 : 0, basicExtension ? 1 : 0);
    if (sdFolder) {
        fprintf(f, "SDFolder=%s\n", sdFolder);
    }
    fclose(f);
}

// MARK: - Commands

static void UpdateTitleAndMenu(void) {
    char title[512];
    if (tapeName) {
        SDL_snprintf(title, sizeof(title), "Canon X-07 - Tape: %s (%s)", tapeName,
                     tapeWriting ? "recording" : "playing");
    } else {
        SDL_snprintf(title, sizeof(title), "Canon X-07");
    }
    SDL_SetWindowTitle(mainWindow, title);
    PlatformUpdateMenu(tapeName != NULL, x720Setting, x720SnowSetting, basicExtension,
                       sdFolder != NULL);
}

static void SDLCALL DialogCallback(void *userdata, const char * const *files, int filter) {
    (void)filter;
    if (!files || !files[0]) {
        return;  // error or cancelled
    }
    // May be called on another thread: handle the file on the main thread
    SDL_Event event;
    SDL_zero(event);
    event.type = dialogEvent;
    event.user.code = (Sint32)(intptr_t)userdata;
    event.user.data1 = SDL_strdup(files[0]);
    SDL_PushEvent(&event);
}

static const SDL_DialogFileFilter openFilters[] = {
    { "X-07 files (cas, bin, dump)", "cas;bin;dump" },
    { "All files", "*" },
};
static const SDL_DialogFileFilter casFilter[] = { { "Tapes (cas)", "cas" } };
static const SDL_DialogFileFilter dumpFilter[] = { { "RAM dumps (dump)", "dump" } };

// ON switches the X-07 on with the long beep of OFF, even when the key click
// is off (CONSOLE,,,0); while it is on, ON is BREAK and clicks
static void OnPressed(void) {
    if (isX07Off()) {
        PlayLongClic();
        ResumeFromSleep();
        return;
    }
    if (State()->T6834.clickOn) {
        PlayClicCallback();
    }
    if (lcdOn) {
        SystemCmd(0x05);
    } else {
        ResumeFromSleep();
    }
}

// OFF switches the X-07 off with a long beep, silent when the key click is off
// (CONSOLE,,,0); it does nothing while the X-07 is off
static void OffPressed(void) {
    if (isX07Off()) {
        return;
    }
    if (State()->T6834.clickOn) {
        PlayLongClic();
    }
    SystemCmd(0x04);
}

static void ShowX720Window(void) {
    if (State()->X720.useX720) {
        SDL_ShowWindow(x720Window);
        SDL_RaiseWindow(x720Window);
    }
}

// Asks before resetting the X-07, which restarts from its ROM
static void ConfirmReset(void) {
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Reset" },
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel" },
    };
    const SDL_MessageBoxData data = {
        SDL_MESSAGEBOX_WARNING, mainWindow, "Reset the X-07?",
        "The X-07 restarts from its ROM: the BASIC program in memory is erased.",
        2, buttons, NULL
    };
    int button = 0;
    if (SDL_ShowMessageBox(&data, &button) && button == 1) {
        RestartX07();
    }
}

static void ToggleX720Interface(void) {
    bool enable = !x720Setting;
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "OK" },
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel" },
    };
    char message[256];
    SDL_snprintf(message, sizeof(message),
                 "If you click OK, the X-07 will be reset to %s the X-720 TV interface. "
                 "The program in memory will be lost.", enable ? "enable" : "disable");
    const SDL_MessageBoxData data = {
        SDL_MESSAGEBOX_WARNING, mainWindow,
        enable ? "Enable the X-720 interface?" : "Disable the X-720 interface?",
        message, 2, buttons, NULL
    };
    int button = 0;
    if (!SDL_ShowMessageBox(&data, &button) || button != 1) {
        return;
    }
    x720Setting = enable;
    SaveSettings();
    if (!enable) {
        // Once enabled, the X-720 ROM opens its window again at reset
        SDL_HideWindow(x720Window);
    }
    ReconfigureX07(enable ? 1 : 0);
    UpdateTitleAndMenu();
}

// The snow of the CPU accesses to the VRAM of the X-720, as on the real
// interface
static void ToggleX720Snow(void) {
    x720SnowSetting = !x720SnowSetting;
    setX720Snow(x720SnowSetting ? 1 : 0);
    SaveSettings();
    UpdateTitleAndMenu();
}

// Adding or removing the ROM of the SD card commands resets the X-07: asks
// first
static void ToggleBasicExtension(void) {
    bool enable = !basicExtension;
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "OK" },
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel" },
    };
    char message[256];
    SDL_snprintf(message, sizeof(message),
                 "If you click OK, the X-07 will be reset to %s the ROM of LOAD\"SD:NAME\", "
                 "SAVE\"SD:NAME\" and @DIR. The program in memory will be lost.", enable ? "add" : "remove");
    const SDL_MessageBoxData data = {
        SDL_MESSAGEBOX_WARNING, mainWindow,
        enable ? "Enable the SD card BASIC extension?" : "Disable the SD card BASIC extension?",
        message, 2, buttons, NULL
    };
    int button = 0;
    if (!SDL_ShowMessageBox(&data, &button) || button != 1) {
        return;
    }
    basicExtension = enable;
    SaveSettings();
    ReconfigureSdRom(enable ? 1 : 0);
    UpdateTitleAndMenu();
}

// The folder that plays the SD card: LOAD"SD:NAME", SAVE"SD:NAME" and @DIR
// use its .cas files, and nothing else. NULL removes the card.
static void ChooseSdFolder(const char *path) {
    SDL_free(sdFolder);
    sdFolder = path ? SDL_strdup(path) : NULL;
    setSdFolder(sdFolder);
    SaveSettings();
    UpdateTitleAndMenu();
}

static void RunCommand(int command) {
    switch (command) {
        case CMD_OPEN:
            SDL_ShowOpenFileDialog(DialogCallback, (void *)(intptr_t)CMD_OPEN, mainWindow,
                                   openFilters, 2, NULL, false);
            break;
        case CMD_SAVE_AS:
            SDL_ShowSaveFileDialog(DialogCallback, (void *)(intptr_t)CMD_SAVE_AS, mainWindow,
                                   casFilter, 1, "basic.cas");
            break;
        case CMD_RESET:
            ConfirmReset();
            break;
        case CMD_DUMP_RAM:
            SDL_ShowSaveFileDialog(DialogCallback, (void *)(intptr_t)CMD_DUMP_RAM, mainWindow,
                                   dumpFilter, 1, "ram.dump");
            break;
        case CMD_QUIT: {
            SDL_Event event;
            SDL_zero(event);
            event.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&event);
            break;
        }
        case CMD_TAPE_INSERT:
            SDL_ShowOpenFileDialog(DialogCallback, (void *)(intptr_t)CMD_TAPE_INSERT, mainWindow,
                                   casFilter, 1, NULL, false);
            break;
        case CMD_TAPE_INSERT_BLANK:
            SDL_ShowSaveFileDialog(DialogCallback, (void *)(intptr_t)CMD_TAPE_INSERT_BLANK,
                                   mainWindow, casFilter, 1, "tape.cas");
            break;
        case CMD_TAPE_REWIND:
            if (tapeName) {
                // A recorded tape is played back once rewound
                rewindTape();
                tapeWriting = false;
                UpdateTitleAndMenu();
            }
            break;
        case CMD_TAPE_EJECT:
            ejectTape();
            SDL_free(tapeName);
            tapeName = NULL;
            UpdateTitleAndMenu();
            break;
        case CMD_SETUP_X720:
            ToggleX720Interface();
            break;
        case CMD_SETUP_X720_SNOW:
            ToggleX720Snow();
            break;
        case CMD_SETUP_SD_FOLDER:
            SDL_ShowOpenFolderDialog(DialogCallback, (void *)(intptr_t)CMD_SETUP_SD_FOLDER,
                                     mainWindow, sdFolder, false);
            break;
        case CMD_SETUP_SD_ROM:
            ToggleBasicExtension();
            break;
        case CMD_SETUP_SD_REMOVE:
            ChooseSdFolder(NULL);
            break;
        case CMD_MACHINE_ON:
            OnPressed();
            break;
        case CMD_MACHINE_OFF:
            OffPressed();
            break;
        case CMD_SHOW_X720:
            ShowX720Window();
            break;
    }
}

static bool HasExtension(const char *path, const char *ext) {
    size_t n = strlen(path), m = strlen(ext);
    return n > m && path[n - m - 1] == '.' && SDL_strcasecmp(path + n - m, ext) == 0;
}

static const char *BaseName(const char *path) {
    const char *name = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') name = p + 1;
    }
    return name;
}

static void FileChosen(int command, const char *path) {
    switch (command) {
        case CMD_OPEN:
            if (HasExtension(path, "cas")) {
                loadCasFile(path);
            } else if (HasExtension(path, "bin")) {
                loadBinFile(path);
            } else if (HasExtension(path, "dump")) {
                FILE *f = fopen(path, "rb");
                if (f) {
                    HaltX07();
                    fread(Memory() + NSC800_RAMSTART, 1, NSC800_RAMEND - NSC800_RAMSTART + 1, f);
                    fclose(f);
                    SoftResetX07();
                    ClearLcd();
                    ResumeX07();
                }
            }
            break;
        case CMD_SAVE_AS:
            saveCasFile(path);
            break;
        case CMD_SETUP_SD_FOLDER:
            ChooseSdFolder(path);
            break;
        case CMD_DUMP_RAM: {
            FILE *f = fopen(path, "wb");
            if (f) {
                fwrite(Memory() + NSC800_RAMSTART, 1, NSC800_RAMEND - NSC800_RAMSTART + 1, f);
                fclose(f);
            }
            break;
        }
        case CMD_TAPE_INSERT:
        case CMD_TAPE_INSERT_BLANK: {
            bool writing = command == CMD_TAPE_INSERT_BLANK;
            SDL_free(tapeName);
            tapeName = NULL;
            if (insertTape(path, writing ? 1 : 0) == 0) {
                tapeName = SDL_strdup(BaseName(path));
                tapeWriting = writing;
            } else {
                ejectTape();
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Unable to insert the tape",
                                         BaseName(path), mainWindow);
            }
            UpdateTitleAndMenu();
            break;
        }
    }
}

// MARK: - Keyboard

// Maps an ASCII code to the X-07 graphic-mode character when keyMode == 2
static const uint8_t keyTblGraph[256] = {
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
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
};

// Sends an X-07 key code, like Emul.keyDown on macOS: a held key only
// repeats when the X-07 auto repeat is on
static void PressX07Key(int code, SDL_Scancode scancode, bool repeat) {
    if (code < 0 || code > 255) {
        return;
    }
    if ((repeat || keyDown[code]) && !State()->T6834.repeatKeys) {
        return;
    }
    keyDown[code] = 1;
    if (scancode != SDL_SCANCODE_UNKNOWN) {
        scancodeKey[scancode] = code;
    }
    KeyPressed(code);
}

static void ReleaseScancode(SDL_Scancode scancode) {
    int code = scancodeKey[scancode];
    if (code >= 0) {
        keyDown[code] = 0;
        scancodeKey[scancode] = -1;
    }
}

static bool HandleShortcut(const SDL_KeyboardEvent *key) {
    if (!(key->mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) || key->repeat) {
        return false;
    }
    bool shift = (key->mod & SDL_KMOD_SHIFT) != 0;
    switch (key->key) {
        case SDLK_O: RunCommand(CMD_OPEN); return true;
        case SDLK_S: RunCommand(CMD_SAVE_AS); return true;
        case SDLK_T: RunCommand(shift ? CMD_TAPE_INSERT_BLANK : CMD_TAPE_INSERT); return true;
        case SDLK_R: RunCommand(CMD_TAPE_REWIND); return true;
        case SDLK_E: RunCommand(CMD_TAPE_EJECT); return true;
        case SDLK_D: RunCommand(shift ? CMD_SETUP_SD_REMOVE : CMD_SETUP_SD_FOLDER); return true;
        case SDLK_Q: RunCommand(CMD_QUIT); return true;
        default: return true;   // no X-07 key with Ctrl
    }
}

static void HandleKeyDown(const SDL_KeyboardEvent *key) {
    bool shift = (key->mod & SDL_KMOD_SHIFT) != 0;
    lastScancode = key->scancode;

    // CTRL is held for the Test Key command; with CTRL, the keys are the
    // shortcuts of the menus
    if (key->key == SDLK_LCTRL || key->key == SDLK_RCTRL) {
        HoldKey(X07_KEY_CTRL, 1);
        return;
    }
    if (HandleShortcut(key)) {
        return;
    }

    switch (key->key) {
        case SDLK_LSHIFT: case SDLK_RSHIFT:
            ShiftState(1);
            HoldKey(X07_KEY_SHIFT, 1);
            break;
        case SDLK_LEFT:
            StickKey(leftArrowX07Code, 1);
            PressX07Key(leftArrowX07Code, key->scancode, key->repeat);
            break;
        case SDLK_RIGHT:
            StickKey(rightArrowX07Code, 1);
            PressX07Key(rightArrowX07Code, key->scancode, key->repeat);
            break;
        case SDLK_UP:
            StickKey(upArrowX07Code, 1);
            PressX07Key(upArrowX07Code, key->scancode, key->repeat);
            break;
        case SDLK_DOWN:
            StickKey(downArrowX07Code, 1);
            PressX07Key(downArrowX07Code, key->scancode, key->repeat);
            break;
        case SDLK_SPACE:
            // The char itself comes with the text input event
            if (!key->repeat) Strig1Key(1);
            break;
        case SDLK_RETURN: case SDLK_KP_ENTER:
            PressX07Key(13, key->scancode, key->repeat);
            break;
        case SDLK_BACKSPACE:
            PressX07Key(8, key->scancode, key->repeat);
            break;
        case SDLK_INSERT:
            PressX07Key(18, key->scancode, key->repeat);
            break;
        case SDLK_DELETE:
            PressX07Key(22, key->scancode, key->repeat);
            break;
        case SDLK_HOME:
            PressX07Key(shift ? 12 : 11, key->scancode, key->repeat);
            break;
        case SDLK_ESCAPE: case SDLK_F11:
            HoldKey(X07_KEY_ON, 1);
            if (!key->repeat) OnPressed();
            break;
        case SDLK_F12:
            HoldKey(X07_KEY_OFF, 1);
            if (!key->repeat) OffPressed();
            break;
        case SDLK_F1: case SDLK_F2: case SDLK_F3: case SDLK_F4: case SDLK_F5:
            HoldKey(X07_KEY_F1 + (int)(key->key - SDLK_F1), 1);
            if (!key->repeat) {
                int n = (int)(key->key - SDLK_F1) + 1;
                SendFuncKey(State()->T6834.shift ? n + 6 : n);
            }
            break;
        case SDLK_F6:
            if (!key->repeat) StrigKey(1);
            break;
        case SDLK_F7:
            HoldKey(X07_KEY_GRPH, 1);
            if (!key->repeat) GrphMode();
            break;
        default:
            break;
    }
}

static void HandleKeyUp(const SDL_KeyboardEvent *key) {
    switch (key->key) {
        case SDLK_LSHIFT: case SDLK_RSHIFT: {
            int shift = (SDL_GetModState() & SDL_KMOD_SHIFT) ? 1 : 0;
            ShiftState(shift);
            HoldKey(X07_KEY_SHIFT, shift);
            break;
        }
        case SDLK_LCTRL: case SDLK_RCTRL:
            HoldKey(X07_KEY_CTRL, (SDL_GetModState() & SDL_KMOD_CTRL) ? 1 : 0);
            break;
        case SDLK_ESCAPE: case SDLK_F11: HoldKey(X07_KEY_ON, 0); break;
        case SDLK_F12: HoldKey(X07_KEY_OFF, 0); break;
        case SDLK_F1: case SDLK_F2: case SDLK_F3: case SDLK_F4: case SDLK_F5:
            HoldKey(X07_KEY_F1 + (int)(key->key - SDLK_F1), 0);
            break;
        case SDLK_F7: HoldKey(X07_KEY_GRPH, 0); break;
        case SDLK_LEFT: StickKey(leftArrowX07Code, 0); break;
        case SDLK_RIGHT: StickKey(rightArrowX07Code, 0); break;
        case SDLK_UP: StickKey(upArrowX07Code, 0); break;
        case SDLK_DOWN: StickKey(downArrowX07Code, 0); break;
        case SDLK_SPACE: Strig1Key(0); break;
        case SDLK_F6: StrigKey(0); break;
        default: break;
    }
    ReleaseScancode(key->scancode);
}

// Printable chars come from the text input, so the keyboard layout of the
// PC (AZERTY, QWERTY, ...) is respected
static void HandleTextInput(const char *text) {
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        int c = *p;
        if (c < 32 || c > 126) {
            continue;  // not an ASCII char
        }
        // The X-07 types upper case by default: swap the case like on macOS
        if (c >= 'a' && c <= 'z') {
            c -= 'a' - 'A';
        } else if (c >= 'A' && c <= 'Z') {
            c += 'a' - 'A';
        }
        if (State()->T6834.keyMode == 2) {
            c = keyTblGraph[c];
        }
        PressX07Key(c, lastScancode, false);
    }
}

// MARK: - Main

static int Fail(const char *message) {
    SDL_Log("%s", message);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Canon X-07", message, mainWindow);
    return 1;
}

static int SDLCALL EmulationThread(void *data) {
    (void)data;
    RunX07();
    return 0;
}

static bool CreateWindows(void) {
    if (!SDL_CreateWindowAndRenderer("Canon X-07", MAIN_W * MAIN_SCALE, MAIN_H * MAIN_SCALE,
                                     SDL_WINDOW_RESIZABLE, &mainWindow, &mainRenderer)) {
        return false;
    }
    SDL_SetRenderLogicalPresentation(mainRenderer, MAIN_W, MAIN_H,
                                     SDL_LOGICAL_PRESENTATION_LETTERBOX);
    lcdTexture = SDL_CreateTexture(mainRenderer, SDL_PIXELFORMAT_XRGB8888,
                                   SDL_TEXTUREACCESS_STREAMING, LCD_TEX_W, LCD_TEX_H);
    SDL_SetTextureScaleMode(lcdTexture, SDL_SCALEMODE_NEAREST);

    if (!SDL_CreateWindowAndRenderer("X-720", X720_TEX_W * 3, X720_TEX_H * 3,
                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN,
                                     &x720Window, &x720Renderer)) {
        return false;
    }
    SDL_SetRenderLogicalPresentation(x720Renderer, X720_TEX_W, X720_TEX_H,
                                     SDL_LOGICAL_PRESENTATION_LETTERBOX);
    x720Texture = SDL_CreateTexture(x720Renderer, SDL_PIXELFORMAT_XRGB8888,
                                    SDL_TEXTUREACCESS_STREAMING, X720_TEX_W, X720_TEX_H);
    SDL_SetTextureScaleMode(x720Texture, SDL_SCALEMODE_NEAREST);

    SDL_StartTextInput(mainWindow);
    SDL_StartTextInput(x720Window);
    return lcdTexture && x720Texture;
}

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    SDL_SetAppMetadata("Canon X-07", "1.0", "com.bleuazur.X-07");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        return Fail(SDL_GetError());
    }
    Uint32 events = SDL_RegisterEvents(3);
    commandEvent = events;
    dialogEvent = events + 1;
    x720OpenEvent = events + 2;
    for (int i = 0; i < SDL_SCANCODE_COUNT; i++) {
        scancodeKey[i] = -1;
    }

    if (!CreateWindows()) {
        return Fail(SDL_GetError());
    }
    PlatformInstallMenu(mainWindow, commandEvent);
    OpenAudio();

    setPsetCallback(PsetCallback);
    setPresetCallback(PresetCallback);
    setPointCallback(PointCallback);
    setScrollExetCallback(ScrollExetCallback);
    setLcdOnCallback(LcdOnCallback);
    setLcdOffCallback(LcdOffCallback);
    setUpdateLcdCallback(UpdateLcdCallback);
    setLineClearCallback(LineClearCallback);
    setLineCallback(LineCallback);
    setCircleCallback(CircleCallback);
    setDrawByteCallback(DrawByteCallback);
    setTestKeyCallback(TestKeyCallback);
    setPlaySoundCallback(PlaySoundCallback);
    setStopSoundCallback(StopSoundCallback);
    setPlayClicCallback(PlayClicCallback);
    setOpenX720WindowCallback(OpenX720WindowCallback);
    setRefreshX720ScreenCallback(RefreshX720ScreenCallback);

    // The ROMs are in the "roms" folder next to the executable. InitX07()
    // keeps the path, so it must live as long as the program.
    static char romPath[1024];
    SDL_snprintf(romPath, sizeof(romPath), "%sroms", SDL_GetBasePath());
    LoadSettings();
    setX720Enabled(x720Setting ? 1 : 0);
    setX720Snow(x720SnowSetting ? 1 : 0);
    setSdRomEnabled(basicExtension ? 1 : 0);
    setSdFolder(sdFolder);
    if (InitX07(romPath)) {
        char message[1200];
        SDL_snprintf(message, sizeof(message), "The X-07 ROM (X07.bin) was not found in:\n%s",
                     romPath);
        return Fail(message);
    }
    UpdateTitleAndMenu();
    SDL_DetachThread(SDL_CreateThread(EmulationThread, "X-07", NULL));

    bool running = true;
    while (running) {
        SDL_Event event;
        if (SDL_WaitEventTimeout(&event, 16)) {
            do {
                if (event.type == SDL_EVENT_QUIT) {
                    running = false;
                } else if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                    if (event.window.windowID == SDL_GetWindowID(x720Window)) {
                        SDL_HideWindow(x720Window);
                    } else {
                        running = false;
                    }
                } else if (event.type == SDL_EVENT_KEY_DOWN) {
                    HandleKeyDown(&event.key);
                } else if (event.type == SDL_EVENT_KEY_UP) {
                    HandleKeyUp(&event.key);
                } else if (event.type == SDL_EVENT_TEXT_INPUT) {
                    HandleTextInput(event.text.text);
                } else if (event.type == commandEvent) {
                    RunCommand(event.user.code);
                } else if (event.type == dialogEvent) {
                    FileChosen(event.user.code, event.user.data1);
                    SDL_free(event.user.data1);
                } else if (event.type == x720OpenEvent) {
                    ShowX720Window();
                }
            } while (running && SDL_PollEvent(&event));
        }
        RenderMainWindow();
        if (SDL_GetWindowFlags(x720Window) & SDL_WINDOW_HIDDEN) {
            continue;
        }
        RenderX720Window();
    }

    // Flush a tape being recorded
    ejectTape();
    SDL_Quit();
    return 0;
}
