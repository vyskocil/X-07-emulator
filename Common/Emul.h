//
//  Emul.h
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

#include "EmulC.h"
#include "LcdView.h"
#include "defines.h"

#if !TARGET_OS_IPHONE
#include "X720View.h"
#endif

@interface Emul : NSObject 

@property (readonly) IBOutlet LcdView *lcd;
#if !TARGET_OS_IPHONE
@property (readonly) IBOutlet X720View *x720Screen;
@property (readonly) IBOutlet NSWindow *x720Window;

#endif

-(void)start;
#if TARGET_OS_IPHONE
-(void)keyUp:(UIEvent *)event;
-(void)keyDown:(UIEvent *)event;
#else
-(void)keyUp:(NSEvent *)event;
-(void)keyDown:(NSEvent *)event;
#endif
-(void)onPressed;
-(void)offPressed;
-(void)sendKey:(int)keyCode;
-(void)sendFuncKey:(int)n;
-(void)keyDownFromCode:(unsigned short) keyCode;
-(void)keyUpFromCode:(unsigned short) keyCode;
-(int)isShiftPressed;
-(void)setShiftState:(int)state;

void updateLcd(void);
void clearLcd(void);
void lcdOn(void);
void lcdOff(void);

-(NSData *)dumpRam;
-(void)restoreRam:(NSData *)data;

-(void)loadListing:(NSString *)filename;
-(void)loadCasFile:(NSString *)filename;
-(void)saveCasFile:(NSString *)filename;
-(void)loadBinFile:(NSString *)filename;

@end
