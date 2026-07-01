//
//  X_07AppDelegate.h
//  X-07
//
//  Created by Vladimir Vyskocil on 12/02/11.
//  Copyright 2011 __MyCompanyName__. All rights reserved.
//

#import <Cocoa/Cocoa.h>

#import "Emul.h"

@interface AppDelegateOSX : NSObject <NSApplicationDelegate> {
    __unsafe_unretained NSWindow *window;
	IBOutlet Emul *emulator;
}

@property (assign) IBOutlet NSWindow *window;

@end
