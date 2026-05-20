//
//  LcdView.h
//  X-07
//
//  Created by Vladimir Vyskocil on 12/02/11.
//  Copyright 2011 __MyCompanyName__. All rights reserved.
//

#include "TargetConditionals.h"
#if TARGET_OS_IPHONE
#import <UIKit/UIKit.h>
#else
#import <Cocoa/Cocoa.h>
#endif
#import "X07.h"


#if TARGET_OS_IPHONE
@interface LcdView : UIView {
    uint8_t _pixels[LCD_PIXELS_WIDTH*LCD_PIXELS_HEIGHT];
    uint8_t _lcdOn;
    CGColorRef backgroundColor;
    CGColorRef pixelColor;
}
#else
@interface LcdView : NSView {
    uint8_t _pixels[LCD_PIXELS_WIDTH*LCD_PIXELS_HEIGHT];
    uint8_t _lcdOn;
    NSColor *backgroundColor;
    NSColor *pixelColor;
}
#endif

@property (readonly) uint8_t *pixels;
@property (readwrite) uint8_t lcdOn;

@end
