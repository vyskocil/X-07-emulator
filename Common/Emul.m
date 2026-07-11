//
//  Emul.m
//  X-07
//
//  Created by Vladimir Vyskocil on 12/02/11.
//  Copyright 2011 __MyCompanyName__. All rights reserved.
//

#import "Foundation/Foundation.h"

#import "Emul.h"
#import "SquareWavePlayer.h"
#if !TARGET_OS_IPHONE
#import "X720View.h"
#endif

@interface Emul ()
@property (class, nonatomic, strong) NSMutableSet<NSNumber *> *keyStatus;
@end

@implementation Emul
@synthesize lcd;
#if !TARGET_OS_IPHONE
@synthesize x720Screen;
@synthesize x720Window;
#endif

static id _keyStatus;

SquareWavePlayer *wavePlayer;

+(NSMutableSet<NSNumber *> *)keyStatus {
    return _keyStatus;
}

+(void)setKeyStatus:(NSMutableSet<NSNumber *> *)keyStatus {
    _keyStatus = keyStatus;
}

static char pathBuf[512];

static Emul *emul = nil;

void pset(int x, int y){
    if(emul && x<LCD_PIXELS_WIDTH && y<LCD_PIXELS_HEIGHT && x>=0 && y>=0){
        emul.lcd.pixels[x+y*LCD_PIXELS_WIDTH] = 1;
    }
}

void preset(int x, int y){
    if(emul && x<LCD_PIXELS_WIDTH && y<LCD_PIXELS_HEIGHT && x>=0 && y>=0){
        emul.lcd.pixels[x+y*LCD_PIXELS_WIDTH] = 0;
    }
}

int point(int x, int y) {
    if(emul && x<LCD_PIXELS_WIDTH && y<LCD_PIXELS_HEIGHT && x>=0 && y>=0){
        return emul.lcd.pixels[x+y*LCD_PIXELS_WIDTH] ? 0xFF : 0x00;
    } else {
        return 0xFF;
    }
}

void peor(int x, int y) {
    if (point(x,y)) {
        preset(x,y);
    } else {
        pset(x,y);
    }
}

void line(int x1, int y1, int x2, int y2, int c){
    int t,i,m,n;
    m=abs(x2-x1);
    n=abs(y2-y1);
    if (m>n) {
        if (x2<x1) {
            t=x2;x2=x1;x1=t;t=y2;y2=y1;y1=t;
        }
        if (y2>y1) {
            for (i=0; i<=m; i++) {
                pset(x1+i,y1+n*i/m);
            }
        } else {
            for (i=0; i<=m; i++) {
                pset(x1+i,y1-n*i/m);
            }
        }
    } else {
        if (y2<y1) {
            t=x2;x2=x1;x1=t;t=y2;y2=y1;y1=t;
        }
        if (x2>x1) {
            for (i=0; i<=n; i++) {
                pset(x1+m*i/n,y1+i);
            }
        } else {
            for (i=0; i<=n; i++) {
                pset(x1-m*i/n,y1+i);
            }
        }
    }
}

void circle(int x, int y, int r){
    double xlim = sqrt((double)(r * r) / 2);
    
    for (int cx = 0, cy = r; cx <= xlim ; cx++) {
        double d1 = (cx * cx + cy * cy) - r * r;
        double d2 = (cx * cx + (cy - 1) * (cy - 1)) - r * r;
        if (fabs(d1) > fabs(d2)) {
            cy--;
        }
        pset(cx + x, cy + y);
        pset(cx + x, -cy + y);
        pset(-cx + x, cy + y);
        pset(-cx + x, -cy + y);
        pset(cy + x, cx + y);
        pset(cy + x, -cx + y);
        pset(-cy + x, cx + y);
        pset(-cy + x, -cx + y);
    }
}

void lineClear(int n){
    int i,j;
    int d=n*8, f=d+8;
    for(j=d; j<f; j++) {
        for(i=0; i<LCD_PIXELS_WIDTH; i++) {
            preset(i,j);
        }
    }
}

void updateLcd(void){
    dispatch_async(dispatch_get_main_queue(), ^{
#if TARGET_OS_IPHONE
        [emul.lcd setNeedsDisplay];
#else
        [emul.lcd setNeedsDisplay:YES];
#endif
    });
}

// Draw a byte b (8 px horizontal line) at column c (x=8*c) and line y
void drawByte(int c, int y, uint8_t b) {
    int x = c<<3;
    for(int i=0; i<8; i++) {
        if (b & 0x80) {
            pset(x+i, y);
        } else {
            preset(x+i, y);
        }
        b <<= 1;
    }
}

void clearLcd(void){
    for (int j=0;j<LCD_PIXELS_HEIGHT;j++) {
        for (int i=0;i<LCD_PIXELS_WIDTH; i++) {
            preset(i,j);
        }
    }
}

void lcdOn(void){
    emul.lcd.lcdOn = 1;
    updateLcd();
}

void lcdOff(void){
    emul.lcd.lcdOn = 0;
    updateLcd();
}

void scrollExet(int l1, int l2){
    if (emul && l1 >= 0 && l1 < 4 && l2 >= 0 && l2 < 4 && l1 <= l2) {
        for(int y=l1*8; y<l2*8; y++){
            for(int x=0; x<LCD_PIXELS_WIDTH; x++){
                emul.lcd.pixels[x+y*LCD_PIXELS_WIDTH] = emul.lcd.pixels[x+(y+8)*LCD_PIXELS_WIDTH];
            }
        }
        lineClear(l2);
        updateLcd();
    }
}

int testKey(int code) {
    NSNumber *cNum = [NSNumber numberWithInt:code];
    return [[Emul keyStatus] containsObject: cNum];
}

void playSound(int freq) {
    [wavePlayer playFrequency:freq];
}

void stopSound(void) {
    [wavePlayer stop];
}

void playClic(void) {
    [wavePlayer playFrequency:1200 forDuration:0.01];
}

void playLongClic(void) {
    [wavePlayer playFrequency:1200 forDuration:0.06];
}

#if !TARGET_OS_IPHONE
void openX720Window(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        [emul.x720Screen setState: State()];
        [emul.x720Window makeKeyAndOrderFront:nil];
    });
}

void refreshX720Screen(uint16_t addr) {
    dispatch_async(dispatch_get_main_queue(), ^{
        if (addr) {
            [emul.x720Screen setAddrDirty: addr];
        } else {
            [emul.x720Screen setRedrawAll];
        }
        [emul.x720Screen setNeedsDisplay:TRUE];
    });
}
#endif

void outZ80Cb(uint16_t port, uint8_t value, char *debugStr, void *data){
    if (debugStr && strlen(debugStr)) {
        NSLog(@"%@",[NSString stringWithUTF8String:debugStr]);
    }
}

-(Emul *)init {    
    emul = self;
    setPsetCallback(pset);
    setPresetCallback(preset);
    setPointCallback(point);
    setScrollExetCallback(scrollExet);
    setLcdOnCallback(lcdOn);
    setLcdOffCallback(lcdOff);
    setUpdateLcdCallback(updateLcd);
    setLineClearCallback(lineClear);
    setLineCallback(line);
    setCircleCallback(circle);
    setDrawByteCallback(drawByte);
    setTestKeyCallback(testKey);
    
    setPlaySoundCallback(playSound);
    setStopSoundCallback(stopSound);
    setPlayClicCallback(playClic);
#if !TARGET_OS_IPHONE
    setOpenX720WindowCallback(openX720Window);
    setRefreshX720ScreenCallback(refreshX720Screen);
#endif
    setOutZ80Callback(outZ80Cb,NULL);
    
    _keyStatus = [NSMutableSet new];
    
    wavePlayer = [SquareWavePlayer new];
    
    const char *path = [[[NSBundle mainBundle] bundlePath] UTF8String];
#if TARGET_OS_IPHONE
    snprintf(pathBuf, sizeof(pathBuf),"%s",path);
#else
    snprintf(pathBuf, sizeof(pathBuf),"%s/Contents/Resources",path);
#endif
    InitX07(pathBuf);
    return self;
}

-(void) emulThread:(id)obj {
#if !TARGET_OS_IPHONE
    [self captureKeyEvents];
#endif
    RunX07();
}

-(void) start {
    [NSThread detachNewThreadSelector:@selector(emulThread:) toTarget:self withObject:nil];
}

#if !TARGET_OS_IPHONE

-(int) decodeKey:(unsigned short) keyCode chars:(NSString *)chars isDown:(BOOL) isDown {
    T6834 *p=&State()->T6834;
    int c = -1;
    
    switch (keyCode) {
        case leftArrowKeyCode:
            c = leftArrowX07Code;
            StickKey(c, isDown);
            break;
        case rightArrowKeyCode:
             c = rightArrowX07Code;
            StickKey(c, isDown);
            break;
        case upArrowKeyCode:
            c = upArrowX07Code;
            StickKey(c, isDown);
            break;
        case downArrowKeyCode:
            c = downArrowX07Code;
            StickKey(c, isDown);
            break;
        case backspaceKeyCode:
            c = 8;
            break;
        case spaceKeyCode:
            Strig1Key(isDown);
            c = 32;
            break;
        case circKeyCode:
            c = 94;
            if (p->keyMode == 2) {
                c = keyTblGraph[c];
            }
            break;
        default: {
            if ([chars length] == 1) {
                c = [chars UTF8String][0];
                if (c >= 'a' && c <= 'z') {
                    c = c + 'A' - 'a';
                } else if (c >= 'A' && c <= 'Z') {
                    c = c + 'a' - 'A';
                }
                if (p->keyMode == 2) {
                    c = keyTblGraph[c];
                }
                    
            }
            break;
        }
    }
    
    return c;
}

-(int) keyCodeFromEvent:(NSEvent *)event pushed:(BOOL) pushed {
    int isDown = pushed ? 1 : 0;
    unsigned short keyCode = [event keyCode];
    NSString *chars = [event characters];

    return [self decodeKey:keyCode chars: chars isDown:isDown];
}

-(void) keyUp:(NSEvent *)event {
    int c = [self keyCodeFromEvent: event pushed:NO];
    NSNumber *cNum = [NSNumber numberWithInt:c];
    [_keyStatus removeObject:cNum];
    printf("Key up event c=%d\n", c);
}

-(void) keyDown:(NSEvent *)event {
    T6834 *p=&State()->T6834;
    int c = [self keyCodeFromEvent: event pushed: YES];
    NSNumber *cNum = [NSNumber numberWithInt:c];
    if (c >= 0 && (p->repeatKeys || ![_keyStatus containsObject: cNum])) {
        printf("Key down event c=%d\n", c);
        [_keyStatus addObject:cNum];
        KeyPressed(c);
    }
}

-(void) keyDownFromCode:(unsigned short) keyCode {
    int c = [self decodeKey: keyCode chars:@"" isDown: YES];
    if (c >= 0){
        KeyPressed(c);
    }
}

-(void) keyUpFromCode:(unsigned short) keyCode {
    [self decodeKey: keyCode chars:@"" isDown: NO];
}

-(void)captureKeyEvents {
    __weak typeof(self) weakSelf = self;
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskFlagsChanged|NSEventMaskKeyDown|NSEventMaskKeyUp handler:^NSEvent * (NSEvent * theEvent) {
        if (theEvent.type == NSEventTypeFlagsChanged) {
            if ([theEvent modifierFlags] & NSEventModifierFlagShift) {
                if (theEvent.keyCode == 56 || theEvent.keyCode == 60) { // this is Shift key
                    ShiftState(1);
                }
            } else {
                if (theEvent.keyCode == 56 || theEvent.keyCode == 60) { // this is Shift key
                    ShiftState(0);
                }
            }
            return theEvent;
        }

        // Route key events to the emulator when the X720 window is in front:
        // unlike the main ContentView, it has no responder feeding
        // -keyDown:/-keyUp:, so without this the keyboard would be dead there.
        // Consume the event (return nil) to avoid the system alert beep.
        typeof(self) strongSelf = weakSelf;
        if (strongSelf && strongSelf.x720Window.isKeyWindow) {
            if (theEvent.type == NSEventTypeKeyDown) {
                [strongSelf keyDown:theEvent];
            } else if (theEvent.type == NSEventTypeKeyUp) {
                [strongSelf keyUp:theEvent];
            }
            return nil;
        }

        return theEvent;
    }];
}


#else

-(void) keyUp:(UIEvent *)event {
}

-(void) keyDown:(UIEvent *)event {
}

#endif

-(void) onPressed {
    T6834 *p=&State()->T6834;
    
    if (emul.lcd.lcdOn) {
        if (p->clickOn) {
            playClic();
        }
        SystemCmd(0x05);
    } else {
        lcdOn();
        ResumeFromSleep();
    }
}

-(void) offPressed {
    playLongClic();
	SystemCmd(0x04);
}

-(void) sendKey:(int)keyCode {
	KeyPressed(keyCode);
}

-(void) sendFuncKey:(int)n {
    SendFuncKey(n);
}

-(int)isShiftPressed {
    return State()->T6834.shift;
}

-(void)setShiftState:(int)state {
    ShiftState(state);
}

-(NSData *)dumpRam {
    NSData *dump =  [NSData dataWithBytes:Memory() length:NSC800_RAMEND - NSC800_RAMSTART + 1];
    
    return dump;
}

-(void)restoreRam:(NSData *)data {
    HaltX07();
    byte *ram = Memory() + NSC800_RAMSTART;
    [data getBytes:ram length:NSC800_RAMEND - NSC800_RAMSTART + 1];
    SoftResetX07();
    clearLcd();
    ResumeX07();
}

-(void)loadListing:(NSString *)filename {
    const char *filenameC = [filename UTF8String];
    printf("Load listing: %s\n", filenameC);
    loadListing(filenameC);
}

-(void)loadCasFile:(NSString *)filename {
    const char *filenameC = [filename UTF8String];
    printf("Load CAS file: %s\n", filenameC);
    loadCasFile(filenameC);
}

-(void)saveCasFile:(NSString *)filename {
    const char *filenameC = [filename UTF8String];
    printf("Save BASIC to CAS file: %s\n", filenameC);
    saveCasFile(filenameC);
}

-(void)loadBinFile:(NSString *)filename {
    const char *filenameC = [filename UTF8String];
    printf("Load bin file: %s\n", filenameC);
    loadBinFile(filenameC);
}

@end

