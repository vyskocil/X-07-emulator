//
//  ViewController.m
//  X-07 iOS
//
//  Created by Vladimir Vyskocil on 16/07/2017.
//
//

#import "ViewController.h"
#import "Emul.h"

@interface ViewController ()
@property (nonatomic, strong) IBOutlet Emul *emul;
@property (nonatomic, weak) IBOutlet UIButton *upButton;
@property (nonatomic, weak) IBOutlet UIButton *downButton;
@property (nonatomic, weak) IBOutlet UIButton *leftButton;
@property (nonatomic, weak) IBOutlet UIButton *rightButton;
@property (weak, nonatomic) IBOutlet UIButton *centerButton;

@end

@implementation ViewController

- (void)viewDidLoad {
    [super viewDidLoad];
    [self.emul start];
    
}
- (IBAction)centerAction:(id)sender {
}

- (IBAction)upAction:(id)sender {
    [self.emul sendKey:upArrowX07Code];
}

- (IBAction)downAction:(id)sender {
    [self.emul sendKey:downArrowX07Code];
}

- (IBAction)leftAction:(id)sender {
    [self.emul sendKey:leftArrowX07Code];
}

- (IBAction)rightAction:(id)sender {
    [self.emul sendKey:rightArrowX07Code];
}

@end
