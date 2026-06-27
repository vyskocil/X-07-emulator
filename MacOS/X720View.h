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
    uint16_t refreshAddr;
}

-(void)setState:(pX07State)state;
-(void)setRefreshAddr:(uint16_t)addr;

@end
