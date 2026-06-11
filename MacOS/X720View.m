//
//  X720ContentView.m
//  X-07
//
//  Created by Vladimir Vyskocil on 08/06/2026.
//

#import "X720View.h"

@implementation X720View
@synthesize borderColor0;
@synthesize borderColor1;
@synthesize borderColor2;
@synthesize backgroundColor;
@synthesize foregroundColor0;
@synthesize foregroundColor1;

-(id)defaults {
    backgroundColor = [[NSColor colorWithDeviceRed:0.0 green:0.0 blue:0.0 alpha:1] copy];
    foregroundColor0 = [[NSColor colorWithDeviceRed:0.0 green:0.8 blue:0.0 alpha:1] copy];
    foregroundColor1 = [[NSColor colorWithDeviceRed:0.9 green:0.9 blue:0.9 alpha:1] copy];
    borderColor0 = [[NSColor colorWithDeviceRed:0.0 green:0.0 blue:0.0 alpha:1] copy];
    borderColor1 = [[NSColor colorWithDeviceRed:0.0 green:0.8 blue:0.0 alpha:1] copy];
    borderColor2 = [[NSColor colorWithDeviceRed:0.9 green:0.9 blue:0.9 alpha:1] copy];
    return self;
}

-(id)init {
    self = [super init];
    if (self) {
        [self defaults];
    }
    return self;
}

-(id)initWithCoder:(NSCoder *)coder {
    self = [super initWithCoder:coder];
    if (self) {
        [self defaults];
    }
    return self;
}

- (id)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        [self defaults];
    }
    return self;
}

-(void)setState:(pX07State)aState {
    state = aState;
}

- (void)drawRect:(NSRect)dirtyRect {
    switch(state->X720.mode) {
        case 1:
        case 2:
            [borderColor0 set];
            break;
        case 3:
        case 4:
        case 5:
        case 6:
            if (state->X720.palette == 0) {
                [borderColor1 set];
            } else {
                [borderColor2 set];

            }
            break;
    }
    NSRectFill([self bounds]);
    [backgroundColor set];
    NSRect displayRect = CGRectMake(X720_BORDER_X, X720_BORDER_Y, X720_PIXELS_WIDTH*X720_PIXELS_SIZE, X720_PIXELS_HEIGHT*X720_PIXELS_SIZE);
    NSRectFill(displayRect);
    
    if (state->X720.mode == 4 || state->X720.mode == 6) {
        NSRect pixel;
        int x = 0;
        int y = 0;
        if (state->X720.palette == 0) {
            [foregroundColor0 set];
        } else {
            [foregroundColor1 set];
        }
        
        if (state->X720.mode == 6) {
            for(int i=X720_VRAMSTART;i<=X720_VRAMEND;i++){
                uint8_t b = state->NSC800.Mem[i];
                for(int j=0;j<8;j++) {
                    if (b&0x80) {
                        pixel = CGRectMake((x+j)*X720_PIXELS_SIZE + X720_BORDER_X, (X720_PIXELS_HEIGHT - y - 1)*X720_PIXELS_SIZE + X720_BORDER_Y, X720_PIXELS_SIZE, X720_PIXELS_SIZE);
                        NSRectFill(pixel);
                    }
                    b<<=1;
                }
                x+=8;
                if (x>=X720_PIXELS_WIDTH) {
                    x = 0;
                    y += 1;
                }
            }
            
        } else {
            
            int offset = state->X720.page ? 0x400 : 0x400;
            for(int i=X720_MODE4_VRAMSTART+offset;i<=X720_MODE4_VRAMEND+offset;i++){
                uint8_t b = state->NSC800.Mem[i];
                for(int j=0;j<8;j++) {
                    if (b&0x80) {
                        pixel = CGRectMake((x+j)*X720_PIXELS_SIZE*2 + X720_BORDER_X, (X720_PIXELS_HEIGHT-y-1)*X720_PIXELS_SIZE + X720_BORDER_Y, X720_PIXELS_SIZE*2, X720_PIXELS_SIZE);
                        NSRectFill(pixel);
                    }
                    b<<=1;
                }
                x+=8;
                if (x>=X720_PIXELS_WIDTH/2) {
                    x = 0;
                    y += 1;
                }
            }
            
        }
    }
}

@end
