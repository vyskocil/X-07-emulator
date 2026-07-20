//
//  SquareWavePlayer.swift
//  X-07
//
//  Created by Vladimir Vyskocil on 2026-05-22.
//

import AVFoundation

/// Generates square-wave tones for the emulated buzzer.
final class SquareWavePlayer {

    private let engine = AVAudioEngine()
    private let playerNode = AVAudioPlayerNode()   // continuous tones (looping)
    private let playerNode2 = AVAudioPlayerNode()  // one-shot clicks
    private var buffer: AVAudioPCMBuffer?

    init() {
        engine.attach(playerNode)
        engine.attach(playerNode2)
        let mainMixer = engine.mainMixerNode
        engine.connect(playerNode, to: mainMixer, format: nil)
        engine.connect(playerNode2, to: mainMixer, format: nil)
        do {
            try engine.start()
        } catch {
            NSLog("Failed to start AVAudioEngine: %@", error.localizedDescription)
        }
    }

    /// Plays a continuous square wave at `frequency` Hz until `stop()` is called.
    func playFrequency(_ frequency: Double) {
        guard frequency > 0,
              let format = AVAudioFormat(standardFormatWithSampleRate: 44100, channels: 2),
              let buffer = AVAudioPCMBuffer(pcmFormat: format,
                                            frameCapacity: AVAudioFrameCount(format.sampleRate))
        else { return }

        let frameCount = AVAudioFrameCount(format.sampleRate) // 1 second buffer
        buffer.frameLength = frameCount
        self.buffer = buffer
        fill(buffer, frameCount: frameCount, sampleRate: format.sampleRate, frequency: frequency)

        playerNode.scheduleBuffer(buffer, at: nil, options: [.loops, .interrupts], completionHandler: nil)
        playerNode.play()
    }

    /// Plays a one-shot square wave at `frequency` Hz for `duration` seconds.
    func playFrequency(_ frequency: Double, forDuration duration: TimeInterval) {
        guard frequency > 0, duration > 0,
              let format = AVAudioFormat(standardFormatWithSampleRate: 44100, channels: 2),
              let buffer = AVAudioPCMBuffer(pcmFormat: format,
                                            frameCapacity: AVAudioFrameCount(format.sampleRate * duration))
        else { return }

        let frameCount = AVAudioFrameCount(format.sampleRate * duration)
        buffer.frameLength = frameCount
        fill(buffer, frameCount: frameCount, sampleRate: format.sampleRate, frequency: frequency)

        playerNode2.stop()
        playerNode2.scheduleBuffer(buffer, at: nil, options: []) { [weak self] in
            DispatchQueue.main.async { self?.playerNode2.stop() }
        }
        playerNode2.play()
    }

    func stop() {
        if playerNode.isPlaying {
            playerNode.stop()
        }
    }

    // MARK: - Helpers

    private func fill(_ buffer: AVAudioPCMBuffer,
                      frameCount: AVAudioFrameCount,
                      sampleRate: Double,
                      frequency: Double) {
        guard let channels = buffer.floatChannelData else { return }
        let left = channels[0]
        let right = channels[1]
        let period = sampleRate / frequency
        for i in 0..<Int(frameCount) {
            let v: Float = fmod(Double(i), period) < period / 2 ? 1.0 : -1.0
            left[i] = v
            right[i] = v
        }
    }
}
