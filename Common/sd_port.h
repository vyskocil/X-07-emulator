// The ports 9Ch and 9Dh of the ROM X720SD.bin (LOAD"SD:NAME", SAVE"SD:NAME", @DIR), for an emulator:
// see doc/basic_sd.md. Only reads and writes the .cas files of one folder of the host.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SD_PORT_H
#define SD_PORT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// The folder that plays X720/BASIC of the microSD card, NULL for no card
void sdPortSetFolder(const char *path);
// Closes what is open: when the X-07 is reset or goes off
void sdPortReset(void);
void sdPortOut(uint8_t port, uint8_t value);    // port 9Ch or 9Dh
uint8_t sdPortIn(uint8_t port);

#ifdef __cplusplus
}
#endif
#endif
