//
//  X_07AppDelegate.m
//  X-07
//
//  Created by Vladimir Vyskocil on 12/02/11.
//  Copyright 2011 __MyCompanyName__. All rights reserved.
//

#import "X_07AppDelegate.h"

@implementation X_07AppDelegate

@synthesize window;

- (void)applicationDidFinishLaunching:(NSNotification *)aNotification {
	[emulator start];
}

@end
