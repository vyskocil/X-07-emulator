//
//  X-07-Bridging-Header.h
//  X-07
//
//  Exposes the C emulator core and the Objective-C views to Swift.
//

#import <Foundation/Foundation.h>

#import "EmulC.h"
#import "X07.h"
#import "defines.h"
#import "X720Fonts.h"

// The emulator core exposes these RAM bounds as expression macros
// (e.g. 0x3FFF+0x2000) that the Swift importer does not surface, so re-export
// them as plain constants Swift can read.
static const int kNSC800RamStart = NSC800_RAMSTART;
static const int kNSC800RamEnd   = NSC800_RAMEND;
