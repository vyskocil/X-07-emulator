//
//  platform_win32.c
//  X-07 SDL front end
//
//  Windows only: native menu bar and an accurate sleep for the emulator core.
//

#include <windows.h>
#include <SDL3/SDL.h>
#include "platform.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

static WNDPROC sdlWindowProc = NULL;
static HMENU menuBar = NULL;
static Uint32 commandEvent = 0;

// Menu commands arrive as WM_COMMAND in the window procedure SDL owns:
// forward them as SDL events, let SDL handle everything else
static LRESULT CALLBACK MenuWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_COMMAND && HIWORD(wParam) == 0) {
        SDL_Event event;
        SDL_zero(event);
        event.type = commandEvent;
        event.user.code = LOWORD(wParam);
        SDL_PushEvent(&event);
        return 0;
    }
    return CallWindowProcW(sdlWindowProc, hwnd, msg, wParam, lParam);
}

void PlatformInstallMenu(SDL_Window *window, Uint32 commandEventType) {
    HWND hwnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                             SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (!hwnd) {
        return;
    }
    commandEvent = commandEventType;

    HMENU file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, CMD_OPEN, L"&Open...\tCtrl+O");
    AppendMenuW(file, MF_STRING, CMD_SAVE_AS, L"&Save As...\tCtrl+S");
    AppendMenuW(file, MF_STRING, CMD_RESET, L"&Reset...");
    AppendMenuW(file, MF_STRING, CMD_DUMP_RAM, L"&Dump RAM...");
    AppendMenuW(file, MF_SEPARATOR, 0, NULL);
    AppendMenuW(file, MF_STRING, CMD_QUIT, L"E&xit\tAlt+F4");

    HMENU tape = CreatePopupMenu();
    AppendMenuW(tape, MF_STRING, CMD_TAPE_INSERT, L"&Insert Tape...\tCtrl+T");
    AppendMenuW(tape, MF_STRING, CMD_TAPE_INSERT_BLANK, L"Insert &Blank Tape...\tCtrl+Shift+T");
    AppendMenuW(tape, MF_SEPARATOR, 0, NULL);
    AppendMenuW(tape, MF_STRING, CMD_TAPE_REWIND, L"&Rewind Tape\tCtrl+R");
    AppendMenuW(tape, MF_STRING, CMD_TAPE_EJECT, L"&Eject Tape\tCtrl+E");

    HMENU setup = CreatePopupMenu();
    AppendMenuW(setup, MF_STRING, CMD_SETUP_X720, L"X-720 interface");
    AppendMenuW(setup, MF_STRING, CMD_SETUP_X720_SNOW, L"X-720 snow");
    AppendMenuW(setup, MF_SEPARATOR, 0, NULL);
    AppendMenuW(setup, MF_STRING, CMD_SETUP_SD_ROM, L"SD card BASIC extension");
    AppendMenuW(setup, MF_STRING, CMD_SETUP_SD_FOLDER, L"SD Card &Folder...\tCtrl+D");
    AppendMenuW(setup, MF_STRING, CMD_SETUP_SD_REMOVE, L"Remove SD Card\tCtrl+Shift+D");

    HMENU machine = CreatePopupMenu();
    AppendMenuW(machine, MF_STRING, CMD_MACHINE_ON, L"&ON / BREAK\tEsc");
    AppendMenuW(machine, MF_STRING, CMD_MACHINE_OFF, L"O&FF\tF12");
    AppendMenuW(machine, MF_SEPARATOR, 0, NULL);
    AppendMenuW(machine, MF_STRING, CMD_SHOW_X720, L"Show X-720 &Screen");

    menuBar = CreateMenu();
    AppendMenuW(menuBar, MF_POPUP, (UINT_PTR)file, L"&File");
    AppendMenuW(menuBar, MF_POPUP, (UINT_PTR)tape, L"&Tape");
    AppendMenuW(menuBar, MF_POPUP, (UINT_PTR)setup, L"&Setup");
    AppendMenuW(menuBar, MF_POPUP, (UINT_PTR)machine, L"&Machine");

    // Keep the client area size: the menu bar takes room from it
    int w, h;
    SDL_GetWindowSize(window, &w, &h);
    SetMenu(hwnd, menuBar);
    sdlWindowProc = (WNDPROC)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)MenuWindowProc);
    SDL_SetWindowSize(window, w, h);
}

void PlatformUpdateMenu(bool tapeInserted, bool x720Interface, bool x720Snow,
                        bool basicExtension, bool sdCard) {
    if (!menuBar) {
        return;
    }
    UINT tapeState = MF_BYCOMMAND | (tapeInserted ? MF_ENABLED : MF_GRAYED);
    EnableMenuItem(menuBar, CMD_TAPE_REWIND, tapeState);
    EnableMenuItem(menuBar, CMD_TAPE_EJECT, tapeState);
    CheckMenuItem(menuBar, CMD_SETUP_X720, MF_BYCOMMAND | (x720Interface ? MF_CHECKED : MF_UNCHECKED));
    EnableMenuItem(menuBar, CMD_SHOW_X720, MF_BYCOMMAND | (x720Interface ? MF_ENABLED : MF_GRAYED));
    CheckMenuItem(menuBar, CMD_SETUP_X720_SNOW, MF_BYCOMMAND | (x720Snow ? MF_CHECKED : MF_UNCHECKED));
    EnableMenuItem(menuBar, CMD_SETUP_X720_SNOW, MF_BYCOMMAND | (x720Interface ? MF_ENABLED : MF_GRAYED));
    CheckMenuItem(menuBar, CMD_SETUP_SD_ROM, MF_BYCOMMAND | (basicExtension ? MF_CHECKED : MF_UNCHECKED));
    EnableMenuItem(menuBar, CMD_SETUP_SD_FOLDER, MF_BYCOMMAND | (basicExtension ? MF_ENABLED : MF_GRAYED));
    CheckMenuItem(menuBar, CMD_SETUP_SD_FOLDER, MF_BYCOMMAND | (sdCard ? MF_CHECKED : MF_UNCHECKED));
    EnableMenuItem(menuBar, CMD_SETUP_SD_REMOVE, MF_BYCOMMAND | (basicExtension && sdCard ? MF_ENABLED : MF_GRAYED));
}

// The emulator core sleeps 1 ms every 1000 cycles: Sleep() would wait up to
// 15.6 ms, so use a high resolution waitable timer (Windows 10 1803+)
void X07SleepMicroseconds(unsigned int us) {
    static HANDLE timer = NULL;
    if (!timer) {
        timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                       TIMER_ALL_ACCESS);
        if (!timer) {
            // Older Windows: a classic timer with a 1 ms system resolution
            timeBeginPeriod(1);
            timer = CreateWaitableTimerW(NULL, TRUE, NULL);
        }
    }
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG)us * 10;  // relative, in 100 ns units
    if (timer && SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) {
        WaitForSingleObject(timer, INFINITE);
    } else {
        Sleep((us + 999) / 1000);
    }
}
