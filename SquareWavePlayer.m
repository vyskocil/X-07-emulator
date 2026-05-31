//
//  SquareWavePlayer.m
//  X-07
//
//  Created by Vladimir Vyskocil on 2026-05-22.
//

#import "SquareWavePlayer.h"
#import <AVFoundation/AVFoundation.h>

@interface SquareWavePlayer ()
@property (nonatomic, strong) AVAudioEngine *engine;
@property (nonatomic, strong) AVAudioPlayerNode *playerNode;
@property (nonatomic, strong) AVAudioPCMBuffer *buffer;
@end

@implementation SquareWavePlayer

- (instancetype)init {
    self = [super init];
    if (self) {
        _engine = [[AVAudioEngine alloc] init];
        _playerNode = [[AVAudioPlayerNode alloc] init];
        [_engine attachNode:_playerNode];
        AVAudioMixerNode *mainMixer = [_engine mainMixerNode];
        [_engine connect:_playerNode to:mainMixer format:nil];
        NSError *error = nil;
        [_engine startAndReturnError:&error];
        if (error) {
            NSLog(@"Failed to start AVAudioEngine: %@", error);
        }
    }
    return self;
}

- (void)playFrequency:(double)frequency {
    if (frequency <= 0) return;

    // Create a stereo buffer to match the mixer's default output
    AVAudioFormat *format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:44100 channels:2];
    AVAudioFrameCount frameCount = (AVAudioFrameCount)format.sampleRate; // 1 second buffer
    self.buffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:frameCount];
    self.buffer.frameLength = frameCount;
    float *left = self.buffer.floatChannelData[0];
    float *right = self.buffer.floatChannelData[1];
    double sampleRate = format.sampleRate;
    double period = sampleRate / frequency;
    for (AVAudioFrameCount i = 0; i < frameCount; ++i) {
        float v = (fmod(i, period) < period / 2) ? 1.0f : -1.0f;
        left[i] = v;
        right[i] = v;
    }
    [self.playerNode scheduleBuffer:self.buffer atTime:nil options:AVAudioPlayerNodeBufferLoops|AVAudioPlayerNodeBufferInterrupts completionHandler:nil];
    [self.playerNode play];
}

- (void)stop {
    if (self.playerNode.isPlaying) {
        [self.playerNode stop];
    }
}

@end
