//
//  X720View.swift
//  X-07
//
//  Created by Vladimir Vyskocil on 08/06/2026.
//

import Cocoa
import CoreGraphics

/// The X-720 extension screen.
///
/// The whole class is built to avoid per-frame ColorSync color transforms,
/// which crash on Intel Macs (CGColorTransformBaseCacheAcquire/Release): a
/// single shared color space backs the offscreen bitmap AND every cached color,
/// and rendering is done into that bitmap then handed to the layer
/// (`updateLayer`) so Core Animation composites on the GPU rather than building
/// a CPU color transform.
@objc(X720View)
final class X720View: NSView {

    // MARK: - Palettes

    private enum Palette: Hashable {
        case mode0, mono, color1, color2

        /// RGB components, defined in the shared device color space so fills
        /// need no color transform.
        var components: [[CGFloat]] {
            switch self {
            case .mode0:
                return [[0.0, 0.48, 0.0],    // DARK GREEN
                        [0.19, 0.82, 0.0],   // BRIGHT GREEN
                        [0.42, 0.15, 0.0],   // DARK ORANGE
                        [1.0, 0.71, 0.0]]    // BRIGHT ORANGE
            case .mono:
                return [[0.05, 0.08, 0.14],  // BLACK
                        [0.19, 0.82, 0.0],   // GREEN
                        [0.05, 0.08, 0.14],  // BLACK
                        [0.96, 0.94, 0.90]]  // WHITE
            case .color1:
                return [[0.19, 0.82, 0.00],  // GREEN
                        [0.75, 0.89, 0.00],  // YELLOW
                        [0.10, 0.25, 0.90],  // BLUE
                        [0.60, 0.19, 0.21]]  // RED
            case .color2:
                return [[0.96, 0.94, 0.90],  // WHITE
                        [0.25, 0.68, 0.44],  // CYAN
                        [0.78, 0.30, 0.93],  // MAGENTA
                        [0.83, 0.50, 0.00]]  // ORANGE
            }
        }
    }

    // MARK: - State

    private var backBufferCG: CGContext?
    private var state: UnsafeMutablePointer<X07State>?

    private var dirtyAddr: CFMutableBitVector?
    private var redrawAll: Int32 = 0

    // A single color space shared by the back buffer AND all cached colors.
    // Sharing the same object is what lets CoreGraphics treat fills as an
    // identity conversion and skip building a ColorSync transform.
    private var rgbColorSpace: CGColorSpace?
    private var nsColorSpace: NSColorSpace = .sRGB

    // Cached colors, built once per color space so drawing needs no transform.
    private var cachedColors: [Palette: [NSColor]] = [:]

    // Was a static local in the original -updateLayer (a single view instance).
    private var previousMode: Int32 = -1

    // MARK: - Init

    override init(frame frameRect: NSRect) {
        super.init(frame: frameRect)
        setUpDefaults()
        ensureBackBuffer()
    }

    required init?(coder: NSCoder) {
        super.init(coder: coder)
        setUpDefaults()
        ensureBackBuffer()
    }

    private func setUpDefaults() {
        // Layer-backed + updateLayer: we render into an offscreen bitmap and
        // hand the image to the layer, never drawing into AppKit's CGContext.
        wantsLayer = true

        // One dirty bit per VRAM address (0x8000..0x97FF). The count must be set
        // explicitly: setting a bit past the count is out of bounds and
        // corrupts the heap.
        let dirtyBits = CFIndex(X720_VRAMEND - X720_VRAMSTART + 1)
        dirtyAddr = CFBitVectorCreateMutable(kCFAllocatorDefault, dirtyBits)
        if let dirtyAddr { CFBitVectorSetCount(dirtyAddr, dirtyBits) }

        // sRGB fallback until the window's real color space is known.
        nsColorSpace = .sRGB
        rgbColorSpace = nsColorSpace.cgColorSpace
        rebuildColors()
    }

    // MARK: - Colors

    private func rebuildColors() {
        for palette in [Palette.mode0, .mono, .color1, .color2] {
            cachedColors[palette] = colors(for: palette)
        }
    }

    private func colors(for palette: Palette) -> [NSColor] {
        palette.components.map { rgb in
            var comps: [CGFloat] = [rgb[0], rgb[1], rgb[2], 1.0]
            return NSColor(colorSpace: nsColorSpace, components: &comps, count: 4)
        }
    }

    private func color(_ n: Int, _ palette: Palette) -> NSColor {
        if let cached = cachedColors[palette] {
            return cached[n]
        }
        let rgb = palette.components[n]
        var comps: [CGFloat] = [rgb[0], rgb[1], rgb[2], 1.0]
        return NSColor(colorSpace: nsColorSpace, components: &comps, count: 4)
    }

    // Adopt the window's own color space for the back buffer and cached colors.
    // We only READ window.colorSpace; matching the layer contents to it keeps
    // CA compositing transform-free.
    private func useColorSpace(_ ns: NSColorSpace?) {
        guard let ns, let cg = ns.cgColorSpace, cg !== rgbColorSpace else { return }
        nsColorSpace = ns
        rgbColorSpace = cg
        rebuildColors()
        backBufferCG = nil
    }

    // MARK: - View lifecycle

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        // Serialize drawing on the main thread to avoid concurrent access to the
        // ColorSync transform cache (crashes on Intel).
        window?.allowsConcurrentViewDrawing = false
        useColorSpace(window?.colorSpace)
        needsDisplay = true
    }

    override func viewDidChangeBackingProperties() {
        super.viewDidChangeBackingProperties()
        useColorSpace(window?.colorSpace)
        needsDisplay = true
    }

    override func resizeSubviews(withOldSize oldSize: NSSize) {
        super.resizeSubviews(withOldSize: oldSize)
        backBufferCG = nil
        needsDisplay = true
    }

    // MARK: - Back buffer

    private func ensureBackBuffer() {
        var size = bounds.size
        guard size.width > 0, size.height > 0 else { return }
        size.width = ceil(size.width)
        size.height = ceil(size.height)
        let width = Int(size.width)
        let height = Int(size.height)

        var needsNew = false
        if let backBufferCG {
            if backBufferCG.width != width || backBufferCG.height != height {
                needsNew = true
            }
        } else {
            needsNew = true
        }

        guard needsNew, let space = rgbColorSpace else { return }
        // Use the shared color space so fills with the cached colors (built in
        // the same space) need no ColorSync transform. BGRA premultiplied.
        let info = CGImageAlphaInfo.premultipliedFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue
        backBufferCG = CGContext(data: nil,
                                 width: width,
                                 height: height,
                                 bitsPerComponent: 8,
                                 bytesPerRow: 0, // let CoreGraphics choose
                                 space: space,
                                 bitmapInfo: info)
        // The new buffer is empty (transparent) while text mode only redraws
        // the dirty chars: redraw everything, otherwise the window turns white
        // when it moves to a screen with another color space or is resized.
        redrawAll = 1
    }

    // Composite through the layer (GPU), never blitting into the AppKit context,
    // so no CPU ColorSync transform is ever created.
    override var wantsUpdateLayer: Bool { true }

    // MARK: - Public API (called from Emul)

    func setState(_ aState: UnsafeMutablePointer<X07State>?) {
        state = aState
    }

    func setAddrDirty(_ addr: UInt16) {
        guard addr >= X720_VRAMSTART, addr <= X720_VRAMEND, let dirtyAddr else { return }
        CFBitVectorSetBitAtIndex(dirtyAddr, CFIndex(addr - UInt16(X720_VRAMSTART)), 1)
    }

    func setAddrClean(_ addr: UInt16) {
        guard addr >= X720_VRAMSTART, addr <= X720_VRAMEND, let dirtyAddr else { return }
        CFBitVectorSetBitAtIndex(dirtyAddr, CFIndex(addr - UInt16(X720_VRAMSTART)), 0)
    }

    func isAddrDirty(_ addr: UInt16) -> Bool {
        guard addr >= X720_VRAMSTART, addr <= X720_VRAMEND, let dirtyAddr else { return false }
        return CFBitVectorGetBitAtIndex(dirtyAddr, CFIndex(addr - UInt16(X720_VRAMSTART))) != 0
    }

    func setRedrawAll() {
        redrawAll = 1
    }

    /// Returns 1 for the text modes (SCREEN 1 and 2), 10 + GM2-GM0 for the
    /// graphic modes.
    private func mode() -> Int32 {
        guard let state else { return 1 }
        if state.pointee.X720.graph != 0 {
            return 10 + Int32(state.pointee.X720.grMode)
        }
        return 1
    }

    // MARK: - Rendering

    override func updateLayer() {
        ensureBackBuffer()
        guard let state, let backBufferCG, let mem = Memory() else { return }

        let mode = mode()
        let graphic = x720GraphicMode(Int32(state.pointee.X720.grMode))

        var borderColor = color(0, .mono)
        var backgroundColor = color(0, .mono)

        if mode == 1 {
            borderColor = color(0, .mono)
            backgroundColor = state.pointee.X720.palette != 0 ? color(2, .mode0) : color(0, .mode0)
        } else if graphic.bpp == 2 {
            // 4 colors: the border and the background are color 0
            borderColor = state.pointee.X720.palette != 0 ? color(0, .color2) : color(0, .color1)
            backgroundColor = borderColor
        } else {
            // 2 colors: black background, border of the ink color
            backgroundColor = state.pointee.X720.palette != 0 ? color(2, .mono) : color(0, .mono)
            borderColor = state.pointee.X720.palette != 0 ? color(3, .mono) : color(1, .mono)
        }

        let fullRedraw = redrawAll != 0
            || (mode != 1 && mode != 2)
            || ((mode > 2 || previousMode > 2) && previousMode != mode)
            || previousMode == -1
        if redrawAll != 0 { redrawAll = 0 }

        let ctx = NSGraphicsContext(cgContext: backBufferCG, flipped: isFlipped)
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = ctx

        if fullRedraw {
            // Fill the whole window with borderColor
            borderColor.setFill()
            NSRect(x: 0, y: 0, width: CGFloat(backBufferCG.width), height: CGFloat(backBufferCG.height)).fill()

            // Fill display area with background color
            backgroundColor.setFill()
            NSRect(x: CGFloat(X720_BORDER_X),
                   y: CGFloat(X720_BORDER_Y),
                   width: CGFloat(X720_PIXELS_WIDTH * X720_PIXELS_SIZE),
                   height: CGFloat(X720_PIXELS_HEIGHT * X720_PIXELS_SIZE)).fill()
        }

        let pixelSize = CGFloat(X720_PIXELS_SIZE)
        let borderX = CGFloat(X720_BORDER_X)
        let borderY = CGFloat(X720_BORDER_Y)
        var x = 0
        var y = 0

        if mode == 1 {

            var grChar = [UInt8](repeating: 0, count: 12)

            let start = Int(X720_VRAMSTART)
            let end = start + Int(X720_TEXT_COL) * Int(X720_TEXT_ROW)
            for i in start..<end {
                let it = translateX720Addr(UInt16(i))
                let it2 = translateX720Addr(UInt16(i + 0x1000))
                let a = mem[Int(it2)]
                let grMode = a & 0x04
                let b = mem[Int(it)]
                let inv = a & 0x01
                let palette = (a & 0x02) >> 1

                if fullRedraw || isAddrDirty(it) || isAddrDirty(it2) {
                    setAddrClean(it)
                    setAddrClean(it2)

                    var color1: NSColor
                    var color2: NSColor

                    if grMode == 0 {
                        let nColor1 = palette != 0 ? (inv != 0 ? 2 : 3) : (inv != 0 ? 0 : 1)
                        let nColor2 = palette != 0 ? (inv != 0 ? 3 : 2) : (inv != 0 ? 1 : 0)
                        color1 = color(nColor1, .mode0)
                        color2 = color(nColor2, .mode0)
                    } else {
                        let nColor1 = Int(b >> 6)
                        color1 = palette != 0 ? color(nColor1, .color2) : color(nColor1, .color1)
                        color2 = color(0, .mono)

                        let cdefgh = b & 0x3F
                        let c = cdefgh >> 5
                        let d = (cdefgh & 0x10) >> 4
                        let e = (cdefgh & 0x08) >> 3
                        let f = (cdefgh & 0x04) >> 2
                        let g = (cdefgh & 0x02) >> 1
                        let h = cdefgh & 0x01
                        grChar[0] = (c << 7) | (c << 6) | (c << 5) | (c << 4) | (d << 3) | (d << 2) | (d << 1) | d
                        grChar[1] = grChar[0]
                        grChar[2] = grChar[0]
                        grChar[3] = grChar[0]
                        grChar[4] = (e << 7) | (e << 6) | (e << 5) | (e << 4) | (f << 3) | (f << 2) | (f << 1) | f
                        grChar[5] = grChar[4]
                        grChar[6] = grChar[4]
                        grChar[7] = grChar[4]
                        grChar[8] = (g << 7) | (g << 6) | (g << 5) | (g << 4) | (h << 3) | (h << 2) | (h << 1) | h
                        grChar[9] = grChar[8]
                        grChar[10] = grChar[8]
                        grChar[11] = grChar[8]
                    }

                    for j in 0..<12 {
                        var m = grMode != 0 ? grChar[j] : x720FontRow(b, Int32(j))
                        let yy = y + j
                        for k in 0..<8 {
                            if m & 0x80 != 0 {
                                color1.setFill()
                            } else {
                                color2.setFill()
                            }
                            NSRect(x: CGFloat(x + k) * pixelSize + borderX,
                                   y: CGFloat(Int(X720_PIXELS_HEIGHT) - yy - 1) * pixelSize + borderY,
                                   width: pixelSize,
                                   height: pixelSize).fill()
                            m <<= 1
                        }
                    }
                }

                x += 8
                if x >= X720_PIXELS_WIDTH {
                    x = 0
                    y += 12
                }
            }

        } else {
            // Graphic mode: elements of 1 or 2 bits from 8000h, line by line
            let perByte = 8 / Int(graphic.bpp)
            let bytesPerLine = Int(graphic.width) / perByte
            let width = CGFloat(Int(X720_PIXELS_WIDTH) / Int(graphic.width)) * pixelSize
            let height = CGFloat(Int(X720_PIXELS_HEIGHT) / Int(graphic.height)) * pixelSize
            let palette = state.pointee.X720.palette
            let ink = palette == 0 ? color(1, .mono) : color(3, .mono)
            for i in 0..<(bytesPerLine * Int(graphic.height)) {
                var b = mem[Int(translateX720Addr(UInt16(Int(X720_VRAMSTART) + i)))]
                let line = i / bytesPerLine
                let first = (i % bytesPerLine) * perByte
                for j in 0..<perByte {
                    let rect = NSRect(x: CGFloat(first + j) * width + borderX,
                                      y: CGFloat(X720_PIXELS_HEIGHT) * pixelSize - CGFloat(line + 1) * height + borderY,
                                      width: width, height: height)
                    if graphic.bpp == 2 {
                        let n = Int(b >> 6)
                        (palette == 0 ? color(n, .color1) : color(n, .color2)).setFill()
                        rect.fill()
                        b <<= 2
                    } else {
                        if b & 0x80 != 0 {
                            ink.setFill()
                            rect.fill()
                        }
                        b <<= 1
                    }
                }
            }
        }

        // Snow: the bytes the MC6847 got from the CPU during the last frame,
        // each on one line of the picture
        var bars = [X720SnowBar](repeating: X720SnowBar(), count: 1024)
        let barCount = Int(x720SnowBars(&bars, 1024))
        for bar in bars.prefix(barCount) {
            let y = Int(bar.line)
            var b = bar.value
            if mode == 1 {
                // A row of the character or of the semigraphic cell, in the
                // colours of the cell's attribute
                let cell = (y / 12) * Int(X720_TEXT_COL) + Int(bar.column)
                let a = mem[Int(translateX720Addr(UInt16(Int(X720_VRAMSTART) + cell + 0x1000)))]
                let palette = (a & 0x02) >> 1
                let inv = a & 0x01
                let color1, color2: NSColor
                var row: UInt8
                if a & 0x04 == 0 {
                    color1 = color(palette != 0 ? (inv != 0 ? 2 : 3) : (inv != 0 ? 0 : 1), .mode0)
                    color2 = color(palette != 0 ? (inv != 0 ? 3 : 2) : (inv != 0 ? 1 : 0), .mode0)
                    row = x720FontRow(b, Int32(y % 12))
                } else {
                    color1 = palette != 0 ? color(Int(b >> 6), .color2) : color(Int(b >> 6), .color1)
                    color2 = color(0, .mono)
                    let shift = 5 - ((y % 12) / 4) * 2
                    row = ((b >> shift) & 1 != 0 ? 0xF0 : 0) | ((b >> (shift - 1)) & 1 != 0 ? 0x0F : 0)
                }
                for k in 0..<8 {
                    (row & 0x80 != 0 ? color1 : color2).setFill()
                    NSRect(x: CGFloat(Int(bar.column) * 8 + k) * pixelSize + borderX, y: CGFloat(Int(X720_PIXELS_HEIGHT) - y - 1) * pixelSize + borderY, width: pixelSize, height: pixelSize).fill()
                    row <<= 1
                }
            } else {
                // The byte as the elements of the graphic mode
                let perByte = 8 / Int(graphic.bpp)
                let bytesPerLine = Int(graphic.width) / perByte
                let xSize = Int(X720_PIXELS_WIDTH) / Int(graphic.width)
                let x = Int(bar.column) * bytesPerLine / 32 * perByte * xSize
                let palette = state.pointee.X720.palette
                for j in 0..<perByte {
                    if graphic.bpp == 2 {
                        let n = Int(b >> 6)
                        (palette == 0 ? color(n, .color1) : color(n, .color2)).setFill()
                        b <<= 2
                    } else {
                        (b & 0x80 != 0 ? (palette == 0 ? color(1, .mono) : color(3, .mono)) : (palette == 0 ? color(0, .mono) : color(2, .mono))).setFill()
                        b <<= 1
                    }
                    NSRect(x: CGFloat(x + j * xSize) * pixelSize + borderX, y: CGFloat(Int(X720_PIXELS_HEIGHT) - y - 1) * pixelSize + borderY, width: pixelSize * CGFloat(xSize), height: pixelSize).fill()
                }
            }
        }

        previousMode = mode

        NSGraphicsContext.restoreGraphicsState()

        // Hand the rendered image to the layer (GPU composited, no CPU color
        // transform).
        if let img = backBufferCG.makeImage() {
            layer?.contents = img
        }
    }
}
