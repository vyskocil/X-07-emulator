//
//  X720ContentView.h
//  X-07
//
//  Created by Vladimir Vyskocil on 08/06/2026.
//

#import <Cocoa/Cocoa.h>
#import "X07.h"
#import "EmulC.h"

@interface X720View : NSView {
    pX07State state;
}

@property (retain, nonatomic) NSColor *backgroundColor;
@property (retain, nonatomic) NSColor *foregroundColor0;
@property (retain, nonatomic) NSColor *foregroundColor1;
@property (retain, nonatomic) NSColor *borderColor0;
@property (retain, nonatomic) NSColor *borderColor1;
@property (retain, nonatomic) NSColor *borderColor2;

-(void)setState:(pX07State)state;

@end
