//
//  ContentView.h
//  X-07
//
//  Created by Vladimir Vyskocil on 13/02/11.
//  Copyright 2011 __MyCompanyName__. All rights reserved.
//

#import <Cocoa/Cocoa.h>
#import "Emul.h"

@interface NSUpDownButton : NSButton
@property (nonatomic) BOOL isDown;
@property (nonatomic) BOOL needsToSendOff;
@end

@interface ContentView : NSView {
	IBOutlet Emul		*emul;
	IBOutlet NSButton	*onBtn;
	IBOutlet NSButton	*offBtn;
	IBOutlet NSButton	*f1Btn;
	IBOutlet NSButton	*f2Btn;
	IBOutlet NSButton	*f3Btn;
	IBOutlet NSButton	*f4Btn;
	IBOutlet NSButton	*f5Btn;
	IBOutlet NSUpDownButton	*f6Btn;
    IBOutlet NSUpDownButton *upBtn;
    IBOutlet NSUpDownButton *rightBtn;
    IBOutlet NSUpDownButton *downBtn;
    IBOutlet NSUpDownButton *leftBtn;
    IBOutlet NSUpDownButton *shiftBtn;
}

- (void)keyDown:(NSEvent *)theEvent;
- (void)keyUp:(NSEvent *)theEvent;

- (IBAction) onBtnPushed: (id)sender;
- (IBAction) offBtnPushed: (id)sender;
- (IBAction) f1BtnPushed: (id)sender;
- (IBAction) f2BtnPushed: (id)sender;
- (IBAction) f3BtnPushed: (id)sender;
- (IBAction) f4BtnPushed: (id)sender;
- (IBAction) f5BtnPushed: (id)sender;
- (IBAction) f6BtnPushed: (id)sender;
- (IBAction) grphBtnPushed:(id)sender;
- (IBAction) otherButtonPushed: (id)sender;

@end
