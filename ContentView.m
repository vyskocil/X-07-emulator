//
//  ContentView.m
//  X-07
//
//  Created by Vladimir Vyskocil on 13/02/11.
//  Copyright 2011 __MyCompanyName__. All rights reserved.
//

#import "ContentView.h"

@implementation NSUpDownButton

- (BOOL)sendAction:(nullable SEL)action to:(nullable id)target {
    // reset needsToSendOff whenever an action is sent
    self.needsToSendOff = NO;
    return [super sendAction:action to:target];
}

-(void)mouseDown:(NSEvent *)event {
    // call action as soon as mouse is clicked with isDown set to yes
    self.isDown = YES;
    [self sendAction:self.action to:self.target];
    
    // reset isDown to off
    self.isDown = NO;

    // set needsToSendOff in case user releases outside of the button
    // if the user releases inside of the button, needsToSendOff will
    // be reset to NO in the override of the sendAction:to method.
    self.needsToSendOff = YES;

    // track the mouse
    [super mouseDown:event];
    
    // if user released the mouse outside of the button, then needsToSendOff
    // will be YES. In that case, send the action to ensure the button release
    // is seen by the target.
    if (self.needsToSendOff) {
        [self sendAction:self.action to:self.target];
    }
}
@end


@implementation ContentView

- (id)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
    }
    return self;
}

- (void)drawRect:(NSRect)dirtyRect {
    // Drawing code here.
}

- (BOOL) acceptsFirstResponder{
    return YES;
}
	
- (void)keyDown:(NSEvent *)theEvent{
    [emul keyDown: theEvent];
}

- (void)keyUp:(NSEvent *)theEvent{
	[emul keyUp:theEvent];
}

- (IBAction) onBtnPushed: (id)sender {
	[emul onPressed];
}

- (IBAction) offBtnPushed: (id)sender {
	[emul offPressed];
}

- (IBAction) shiftBtnPushed:(id)sender {
    if ([sender isKindOfClass:NSUpDownButton.class]) {
        NSUpDownButton *button = (NSUpDownButton *)sender;
        
        if (button.isDown) {
            [emul setShiftState:1];
        } else {
            [emul setShiftState:0];
        }
    }
    
}

- (IBAction) f1BtnPushed: (id)sender {
    if ([emul isShiftPressed]) {
        [emul sendFuncKey:7];
    } else {
        [emul sendFuncKey:1];
    }
}

- (IBAction) f2BtnPushed: (id)sender {
    if ([emul isShiftPressed]) {
        [emul sendFuncKey:8];
    } else {
        [emul sendFuncKey:2];
    }
}

- (IBAction) f3BtnPushed: (id)sender {
    if ([emul isShiftPressed]) {
        [emul sendFuncKey:9];
    } else {
        [emul sendFuncKey:3];
    }
}

- (IBAction) f4BtnPushed: (id)sender {
    if ([emul isShiftPressed]) {
        [emul sendFuncKey:10];
    } else {
        [emul sendFuncKey:4];
    }
}

- (IBAction) f5BtnPushed: (id)sender {
    if ([emul isShiftPressed]) {
        [emul sendFuncKey:11];
    } else {
        [emul sendFuncKey:5];
    }
}

- (IBAction) f6BtnPushed: (id)sender {
    if ([sender isKindOfClass:NSUpDownButton.class]) {
        NSUpDownButton *button = (NSUpDownButton *)sender;
        
        StrigKey(button.isDown);
    }
}

- (IBAction) upBtnPushed:(id)sender {
    if ([sender isKindOfClass:NSUpDownButton.class]) {
        NSUpDownButton *button = (NSUpDownButton *)sender;
        
        if (button.isDown) {
            [emul keyDownFromCode: upArrowKeyCode];
        } else {
            [emul keyUpFromCode: upArrowKeyCode];
        }
    }
}

- (IBAction) rightBtnPushed:(id)sender {
    if ([sender isKindOfClass:NSUpDownButton.class]) {
        NSUpDownButton *button = (NSUpDownButton *)sender;
        
        if (button.isDown) {
            [emul keyDownFromCode: rightArrowKeyCode];
        } else {
            [emul keyUpFromCode: rightArrowKeyCode];
        }
    }
}

- (IBAction) downBtnPushed:(id)sender {
    if ([sender isKindOfClass:NSUpDownButton.class]) {
        NSUpDownButton *button = (NSUpDownButton *)sender;
        
        if (button.isDown) {
            [emul keyDownFromCode: downArrowKeyCode];
        } else {
            [emul keyUpFromCode: downArrowKeyCode];
        }
    }
}

- (IBAction) leftBtnPushed:(id)sender {
    if ([sender isKindOfClass:NSUpDownButton.class]) {
        NSUpDownButton *button = (NSUpDownButton *)sender;
        
        if (button.isDown) {
            [emul keyDownFromCode: leftArrowKeyCode];
        } else {
            [emul keyUpFromCode: leftArrowKeyCode];
        }
    }
}

- (IBAction) grphBtnPushed:(id)sender {
    GrphMode();
}

- (IBAction) insButtonPushed:(id)sender {
    [emul sendKey:18];
}

- (IBAction) delButtonPushed:(id)sender {
    [emul sendKey:22];
}

- (IBAction) homeClrButtonPushed:(id)sender {
    if ([emul isShiftPressed]) {
        [emul sendKey:12];
    } else {
        [emul sendKey:11];
    }
}

- (IBAction) otherButtonPushed: (id)sender {
    if ([sender isKindOfClass:NSButton.class]) {
        NSButton *button = (NSButton *)sender;
        NSInteger tag = button.tag;
        if (tag) {
            [emul sendKey:(int)tag];
        }
    }
    
}


@end
