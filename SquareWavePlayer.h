//
//  SquareWavePlayer.h
//  X-07
//
//  Created by Vladimir Vyskocil on 2026-05-22.
//

#import <Foundation/Foundation.h>

@interface SquareWavePlayer : NSObject

- (void)playFrequency:(double)frequency;
- (void)playFrequency:(double)frequency forDuration:(NSTimeInterval)duration;
- (void)stop;

@end
