//
//  LcdView.m
//  X-07
//
//  Created by Vladimir Vyskocil on 12/02/11.
//  Copyright 2011 __MyCompanyName__. All rights reserved.
//

#import "LcdView.h"

@implementation LcdView
@dynamic pixels;
@dynamic lcdOn;

#if TARGET_OS_IPHONE

- (id)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        for(int i=0; i<LCD_PIXELS_HEIGHT; i++){
            for(int j=0; j<LCD_PIXELS_WIDTH; j++){
                _pixels[j+i*LCD_PIXELS_WIDTH] = 0;
            }
        }
        backgroundColor =  [UIColor colorWithRed:0.7 green:0.75 blue:0.7 alpha:1].CGColor;
        pixelColor = [UIColor colorWithRed:0.2 green:0.2 blue:0.2 alpha:1].CGColor;
    }
    return self;
}

- (void)drawRect:(CGRect)rect {
    CGContextRef cg = UIGraphicsGetCurrentContext();
    CGFloat h = self.bounds.size.height;
    CGContextSetRGBFillColor(cg, 0.7, 0.75, 0.5, 1.0);
    CGContextBeginPath(cg);
    CGContextAddRect(cg, rect);
    CGContextDrawPath(cg, kCGPathFill);
    CGContextBeginPath(cg);
    CGContextSetRGBFillColor(cg, 0.2, 0.2, 0.2, 1.0);
    for(int i=0; i<LCD_PIXELS_HEIGHT; i++){
        for(int j=0; j<LCD_PIXELS_WIDTH; j++){
            if(_pixels[j+i*LCD_PIXELS_WIDTH]){
                CGContextAddRect(cg, CGRectMake(j*LCD_PIXEL_SIZE, h-(LCD_PIXEL_SIZE*LCD_PIXELS_HEIGHT)+(i+1)*LCD_PIXEL_SIZE, LCD_PIXEL_SIZE-1, LCD_PIXEL_SIZE-1));
                
            }
        }
    }
    CGContextDrawPath(cg, kCGPathFill);
}

#else

- (id)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        _lcdOn = 0;
		for(int i=0; i<LCD_PIXELS_HEIGHT; i++){
			for(int j=0; j<LCD_PIXELS_WIDTH; j++){
				_pixels[j+i*LCD_PIXELS_WIDTH] = 0;
			}
		}
		backgroundColor = [[NSColor colorWithDeviceRed:0.7 green:0.75 blue:0.7 alpha:1] copy];
		pixelColor = [[NSColor colorWithDeviceRed:0.2 green:0.2 blue:0.2 alpha:1] copy];
    }
    return self;
}

- (void)drawRect:(NSRect)dirtyRect {
	[backgroundColor set];
    NSRectFill([self bounds]);
	[pixelColor set];
    if (_lcdOn) {
        for(int i=0; i<LCD_PIXELS_HEIGHT; i++){
            for(int j=0; j<LCD_PIXELS_WIDTH; j++){
                if(_pixels[j+i*LCD_PIXELS_WIDTH]){
                    NSRectFill(CGRectMake(j*LCD_PIXEL_SIZE, (LCD_PIXEL_SIZE*LCD_PIXELS_HEIGHT)-(i+1)*LCD_PIXEL_SIZE, LCD_PIXEL_SIZE-1, LCD_PIXEL_SIZE-1));
                }
            }
        }
    }
}
#endif

-(uint8_t *)pixels{
	return (uint8_t *)_pixels;
}

-(uint8_t)lcdOn {
    return _lcdOn;
}

-(void)setLcdOn:(uint8_t)lcdOn {
    _lcdOn = lcdOn;
}

@end
