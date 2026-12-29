//
//  platform.h
//  X-07 SDL front end
//
//  Platform specific parts of the SDL front end: the native menu bar on
//  Windows (other platforms use the keyboard shortcuts only).
//

#ifndef X07_PLATFORM_H
#define X07_PLATFORM_H

#include <SDL3/SDL.h>

// Commands of the menus and keyboard shortcuts
enum {
    CMD_OPEN = 1001,
    CMD_SAVE_AS,
    CMD_RESET,
    CMD_DUMP_RAM,
    CMD_QUIT,
    CMD_TAPE_INSERT,
    CMD_TAPE_INSERT_BLANK,
    CMD_TAPE_REWIND,
    CMD_TAPE_EJECT,
    CMD_SETUP_X720,
    CMD_MACHINE_ON,
    CMD_MACHINE_OFF,
    CMD_SHOW_X720,
    CMD_SETUP_X720_SNOW,
    CMD_SETUP_SD_FOLDER,
    CMD_SETUP_SD_REMOVE,
    CMD_SETUP_SD_ROM,
};

// Adds the menu bar to the window. A menu command pushes an SDL event of
// type commandEventType with the command in event.user.code.
void PlatformInstallMenu(SDL_Window *window, Uint32 commandEventType);

// Enables or checks the menu items that depend on the emulator state
void PlatformUpdateMenu(bool tapeInserted, bool x720Interface, bool x720Snow,
                        bool basicExtension, bool sdCard);

#endif
