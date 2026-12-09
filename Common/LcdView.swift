//
//  LcdView.swift
//  X-07
//
//  Created by Vladimir Vyskocil on 12/02/11.
//

#if os(iOS)
import UIKit
typealias LcdViewBase = UIView
#else
import Cocoa
typealias LcdViewBase = NSView
#endif

/// Renders the X-07's 120×32 monochrome LCD from a raw pixel buffer that the
/// emulator core writes to directly (through the `pixels` pointer).
@objc(LcdView)
final class LcdView: LcdViewBase {

    private static let pixelCount = Int(LCD_PIXELS_WIDTH) * Int(LCD_PIXELS_HEIGHT)

    /// One byte per pixel (0 = off, non-zero = on). Exposed as a raw pointer so
    /// the C emulator core can plot directly into it.
    let pixels: UnsafeMutablePointer<UInt8> = {
        let p = UnsafeMutablePointer<UInt8>.allocate(capacity: LcdView.pixelCount)
        p.initialize(repeating: 0, count: LcdView.pixelCount)
        return p
    }()

    var lcdOn: UInt8 = 0

#if !os(iOS)
    private let backgroundColor = NSColor(deviceRed: 0.7, green: 0.75, blue: 0.7, alpha: 1)
    private let pixelColor = NSColor(deviceRed: 0.2, green: 0.2, blue: 0.2, alpha: 1)
#endif

    deinit {
        pixels.deallocate()
    }

#if os(iOS)

    override func draw(_ rect: CGRect) {
        guard let cg = UIGraphicsGetCurrentContext() else { return }
        let h = bounds.size.height
        cg.setFillColor(red: 0.7, green: 0.75, blue: 0.5, alpha: 1.0)
        cg.beginPath()
        cg.addRect(rect)
        cg.drawPath(using: .fill)
        // The LCD is off (OFF, SLEEP): only its background is seen
        guard lcdOn != 0 else { return }
        cg.beginPath()
        cg.setFillColor(red: 0.2, green: 0.2, blue: 0.2, alpha: 1.0)
        let size = CGFloat(LCD_PIXEL_SIZE)
        for i in 0..<Int(LCD_PIXELS_HEIGHT) {
            for j in 0..<Int(LCD_PIXELS_WIDTH) {
                if pixels[j + i * Int(LCD_PIXELS_WIDTH)] != 0 {
                    cg.addRect(CGRect(x: CGFloat(j) * size,
                                      y: h - (size * CGFloat(LCD_PIXELS_HEIGHT)) + CGFloat(i + 1) * size,
                                      width: size - 1,
                                      height: size - 1))
                }
            }
        }
        cg.drawPath(using: .fill)
    }

#else

    override func draw(_ dirtyRect: NSRect) {
        backgroundColor.set()
        bounds.fill()
        pixelColor.set()
        guard lcdOn != 0 else { return }
        let size = CGFloat(LCD_PIXEL_SIZE)
        for i in 0..<Int(LCD_PIXELS_HEIGHT) {
            for j in 0..<Int(LCD_PIXELS_WIDTH) {
                if pixels[j + i * Int(LCD_PIXELS_WIDTH)] != 0 {
                    NSRect(x: CGFloat(j) * size,
                           y: (size * CGFloat(LCD_PIXELS_HEIGHT)) - CGFloat(i + 1) * size,
                           width: size - 1,
                           height: size - 1).fill()
                }
            }
        }
    }

#endif
}
