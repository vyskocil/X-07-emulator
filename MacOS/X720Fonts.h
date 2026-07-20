//
//  X720Fonts.h
//  X-07
//
//  Created by Vladimir Vyskocil on 07/07/2026.
//

#ifndef X720FONTS
#define X720FONTS

#include <stdint.h>

extern const uint8_t font8x12[224][12];

// Flat base pointer to the font, for callers (e.g. Swift) that need to index it
// dynamically without copying the whole table.
static inline const uint8_t *font8x12Ptr(void) { return &font8x12[0][0]; }

#endif
