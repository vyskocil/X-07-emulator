//
//  X720ScreenView.swift
//  X-07 iOS
//
//  The TV screen of the X-720 interface, shown on the external display
//  (a TV or a monitor) the iPhone is connected to.
//

import UIKit

/// Logs what happens with the external display (HDMI, AirPlay), in the
/// console of Xcode or of the Console app, under "X-720 TV"
func tvLog(_ message: String) {
    NSLog("X-720 TV: %@", message)
}

/// Describes a screen for the logs
func tvDescription(_ screen: UIScreen) -> String {
    let size = screen.nativeBounds.size
    return "\(Int(size.width))x\(Int(size.height)) pixels, scale \(screen.scale)"
}

/// Logs the scenes of the app and their screens: with an external display
/// that shows the X-720, there is a scene for it besides the iPhone's
func tvLogScenes() {
    let scenes = UIApplication.shared.connectedScenes.map { scene -> String in
        let role = scene.session.role == .windowExternalDisplayNonInteractive ? "external display"
            : scene.session.role == .windowApplication ? "iPhone" : scene.session.role.rawValue
        let screen = (scene as? UIWindowScene).map { tvDescription($0.screen) } ?? "no screen"
        return "\(role) (\(screen))"
    }
    tvLog("\(scenes.count) scene(s): " + scenes.joined(separator: ", "))
}

/// The scene of the external display: it only shows the screen of the
/// X-720, the X-07 is used on the iPhone
final class X720SceneDelegate: UIResponder, UIWindowSceneDelegate {

    var window: UIWindow?

    func scene(_ scene: UIScene,
               willConnectTo session: UISceneSession,
               options connectionOptions: UIScene.ConnectionOptions) {
        guard let windowScene = scene as? UIWindowScene else {
            tvLog("scene connected, but it is not a window scene")
            return
        }
        tvLog("scene connected: \(tvDescription(windowScene.screen)), the X-720 screen is shown on it")
        let screen = X720ScreenView()
        let controller = UIViewController()
        controller.view = screen
        let window = UIWindow(windowScene: windowScene)
        window.rootViewController = controller
        window.isHidden = false
        self.window = window
        X720ScreenView.current = screen
        NotificationCenter.default.post(name: X720ScreenView.didConnect, object: screen)
    }

    func sceneDidDisconnect(_ scene: UIScene) {
        tvLog("scene disconnected, the X-720 stays plugged in")
        window = nil
        NotificationCenter.default.post(name: X720ScreenView.didDisconnect, object: nil)
    }
}

/// The picture of the X-720 on the TV: the same drawing as the X-720 window
/// of the macOS app, in a bitmap scaled to the TV with its border
final class X720ScreenView: UIView {

    /// The screen on the TV, nil without a TV
    static weak var current: X720ScreenView?
    /// Posted when a TV is connected, with its screen as the object
    static let didConnect = Notification.Name("X720ScreenViewDidConnect")
    /// Posted when the TV is disconnected
    static let didDisconnect = Notification.Name("X720ScreenViewDidDisconnect")

    // MARK: - Palettes

    private enum Palette {
        case mode0, mono, color1, color2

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

    private let colorSpace = CGColorSpace(name: CGColorSpace.sRGB)!
    private lazy var colors: [Palette: [CGColor]] = {
        var colors: [Palette: [CGColor]] = [:]
        for palette in [Palette.mode0, .mono, .color1, .color2] {
            colors[palette] = palette.components.map {
                CGColor(colorSpace: colorSpace, components: [$0[0], $0[1], $0[2], 1])!
            }
        }
        return colors
    }()

    private func color(_ n: Int, _ palette: Palette) -> CGColor {
        colors[palette]![n]
    }

    // MARK: - State

    /// The picture: the 256x192 pixels of the MC6847, X720_PIXELS_SIZE
    /// points each, inside the border
    private static let width = Int(X720_PIXELS_WIDTH * X720_PIXELS_SIZE + 2 * X720_BORDER_X)
    private static let height = Int(X720_PIXELS_HEIGHT * X720_PIXELS_SIZE + 2 * X720_BORDER_Y)
    private let backBuffer: CGContext

    /// One dirty flag per VRAM address, changed on the main thread
    private var dirty = [Bool](repeating: false, count: Int(X720_VRAMEND - X720_VRAMSTART + 1))
    private var redrawAll = true
    private var previousMode: Int32 = -1

    override init(frame: CGRect) {
        let info = CGImageAlphaInfo.premultipliedFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue
        backBuffer = CGContext(data: nil, width: Self.width, height: Self.height,
                               bitsPerComponent: 8, bytesPerRow: 0,
                               space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: info)!
        super.init(frame: frame)
        backgroundColor = .black
        // The whole picture on the TV, its pixels kept sharp
        layer.contentsGravity = .resizeAspect
        layer.magnificationFilter = .nearest
        layer.setNeedsDisplay()
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) is not used")
    }

    // MARK: - Updates (main thread)

    func setAddrDirty(_ addr: UInt16) {
        guard addr >= X720_VRAMSTART, addr <= X720_VRAMEND else { return }
        dirty[Int(addr) - Int(X720_VRAMSTART)] = true
    }

    private func setAddrClean(_ addr: UInt16) {
        guard addr >= X720_VRAMSTART, addr <= X720_VRAMEND else { return }
        dirty[Int(addr) - Int(X720_VRAMSTART)] = false
    }

    private func isAddrDirty(_ addr: UInt16) -> Bool {
        guard addr >= X720_VRAMSTART, addr <= X720_VRAMEND else { return false }
        return dirty[Int(addr) - Int(X720_VRAMSTART)]
    }

    func setRedrawAll() {
        redrawAll = true
    }

    /// Draws the picture again at the next display of the screen. The view
    /// has no draw(_:): UIKit would not display it after setNeedsDisplay().
    func refresh() {
        layer.setNeedsDisplay()
    }

    // MARK: - Rendering

    /// 1 for the text modes, 10 + GM2-GM0 for the graphic modes
    private func mode(_ state: UnsafeMutablePointer<X07State>) -> Int32 {
        state.pointee.X720.graph != 0 ? 10 + Int32(state.pointee.X720.grMode) : 1
    }

    override func display(_ layer: CALayer) {
        guard let state = State(), let mem = Memory() else { return }
        let ctx = backBuffer
        let fullWidth = CGFloat(Self.width)
        let fullHeight = CGFloat(Self.height)

        // Black until the ROM of the X-720 has set its screen up
        guard state.pointee.X720.useX720 != 0, state.pointee.X720.isWindowOpen != 0 else {
            ctx.setFillColor(UIColor.black.cgColor)
            ctx.fill(CGRect(x: 0, y: 0, width: fullWidth, height: fullHeight))
            previousMode = -1
            layer.contents = ctx.makeImage()
            return
        }

        let x720 = state.pointee.X720
        let mode = mode(state)
        let graphic = x720GraphicMode(Int32(x720.grMode))
        var borderColor = color(0, .mono)
        var backgroundColor = color(0, .mono)
        if mode == 1 {
            backgroundColor = x720.palette != 0 ? color(2, .mode0) : color(0, .mode0)
        } else if graphic.bpp == 2 {
            // 4 colors: the border and the background are color 0
            borderColor = x720.palette != 0 ? color(0, .color2) : color(0, .color1)
            backgroundColor = borderColor
        } else {
            // 2 colors: black background, border of the ink color
            backgroundColor = x720.palette != 0 ? color(2, .mono) : color(0, .mono)
            borderColor = x720.palette != 0 ? color(3, .mono) : color(1, .mono)
        }

        let fullRedraw = redrawAll
            || (mode != 1 && mode != 2)
            || ((mode > 2 || previousMode > 2) && previousMode != mode)
            || previousMode == -1
        redrawAll = false

        let pixelSize = CGFloat(X720_PIXELS_SIZE)
        let borderX = CGFloat(X720_BORDER_X)
        let borderY = CGFloat(X720_BORDER_Y)
        let pixelsWidth = Int(X720_PIXELS_WIDTH)
        let pixelsHeight = Int(X720_PIXELS_HEIGHT)

        if fullRedraw {
            ctx.setFillColor(borderColor)
            ctx.fill(CGRect(x: 0, y: 0, width: fullWidth, height: fullHeight))
            ctx.setFillColor(backgroundColor)
            ctx.fill(CGRect(x: borderX, y: borderY,
                            width: CGFloat(pixelsWidth) * pixelSize,
                            height: CGFloat(pixelsHeight) * pixelSize))
        }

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

                    let color1: CGColor
                    let color2: CGColor
                    if grMode == 0 {
                        color1 = color(palette != 0 ? (inv != 0 ? 2 : 3) : (inv != 0 ? 0 : 1), .mode0)
                        color2 = color(palette != 0 ? (inv != 0 ? 3 : 2) : (inv != 0 ? 1 : 0), .mode0)
                    } else {
                        let nColor1 = Int(b >> 6)
                        color1 = palette != 0 ? color(nColor1, .color2) : color(nColor1, .color1)
                        color2 = color(0, .mono)
                        // The semigraphic character: 2x3 blocks c d / e f / g h
                        let bits = (0..<6).map { (b >> (5 - $0)) & 1 }
                        for row in 0..<3 {
                            let left = bits[row * 2], right = bits[row * 2 + 1]
                            let byte = (left != 0 ? 0xF0 : 0) | (right != 0 ? 0x0F : 0)
                            for j in 0..<4 {
                                grChar[row * 4 + j] = UInt8(byte)
                            }
                        }
                    }

                    for j in 0..<12 {
                        var m = grMode != 0 ? grChar[j] : x720FontRow(b, Int32(j))
                        let yy = y + j
                        for k in 0..<8 {
                            ctx.setFillColor(m & 0x80 != 0 ? color1 : color2)
                            ctx.fill(CGRect(x: CGFloat(x + k) * pixelSize + borderX,
                                            y: CGFloat(pixelsHeight - yy - 1) * pixelSize + borderY,
                                            width: pixelSize, height: pixelSize))
                            m <<= 1
                        }
                    }
                }

                x += 8
                if x >= pixelsWidth {
                    x = 0
                    y += 12
                }
            }

        } else {
            // Graphic mode: elements of 1 or 2 bits from 8000h, line by line
            let perByte = 8 / Int(graphic.bpp)
            let bytesPerLine = Int(graphic.width) / perByte
            let width = CGFloat(pixelsWidth / Int(graphic.width)) * pixelSize
            let height = CGFloat(pixelsHeight / Int(graphic.height)) * pixelSize
            let ink = x720.palette == 0 ? color(1, .mono) : color(3, .mono)
            for i in 0..<(bytesPerLine * Int(graphic.height)) {
                var b = mem[Int(translateX720Addr(UInt16(Int(X720_VRAMSTART) + i)))]
                let line = i / bytesPerLine
                let first = (i % bytesPerLine) * perByte
                for j in 0..<perByte {
                    let rect = CGRect(x: CGFloat(first + j) * width + borderX,
                                      y: CGFloat(pixelsHeight) * pixelSize - CGFloat(line + 1) * height + borderY,
                                      width: width, height: height)
                    if graphic.bpp == 2 {
                        let n = Int(b >> 6)
                        ctx.setFillColor(x720.palette == 0 ? color(n, .color1) : color(n, .color2))
                        ctx.fill(rect)
                        b <<= 2
                    } else {
                        if b & 0x80 != 0 {
                            ctx.setFillColor(ink)
                            ctx.fill(rect)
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
                let color1, color2: CGColor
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
                    ctx.setFillColor(row & 0x80 != 0 ? color1 : color2)
                    ctx.fill(CGRect(x: CGFloat(Int(bar.column) * 8 + k) * pixelSize + borderX, y: CGFloat(pixelsHeight - y - 1) * pixelSize + borderY, width: pixelSize, height: pixelSize))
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
                        ctx.setFillColor(palette == 0 ? color(n, .color1) : color(n, .color2))
                        b <<= 2
                    } else {
                        ctx.setFillColor(b & 0x80 != 0 ? (palette == 0 ? color(1, .mono) : color(3, .mono)) : (palette == 0 ? color(0, .mono) : color(2, .mono)))
                        b <<= 1
                    }
                    ctx.fill(CGRect(x: CGFloat(x + j * xSize) * pixelSize + borderX, y: CGFloat(pixelsHeight - y - 1) * pixelSize + borderY, width: pixelSize * CGFloat(xSize), height: pixelSize))
                }
            }
        }

        previousMode = mode
        layer.contents = ctx.makeImage()
    }
}
