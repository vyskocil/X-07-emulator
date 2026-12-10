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

    /// 1 for the text mode, otherwise the graphic mode
    private func mode(_ state: UnsafeMutablePointer<X07State>) -> Int32 {
        state.pointee.X720.graph != 0 ? Int32(state.pointee.X720.grMode) - 1 : 1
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
        var borderColor = color(0, .mono)
        var backgroundColor = color(0, .mono)
        switch mode {
        case 1:
            backgroundColor = x720.palette != 0 ? color(2, .mode0) : color(0, .mode0)
        case 3, 5:
            borderColor = x720.palette != 0 ? color(0, .color2) : color(0, .color1)
            backgroundColor = borderColor
        case 4, 6:
            backgroundColor = x720.palette != 0 ? color(2, .mono) : color(0, .mono)
            borderColor = x720.palette != 0 ? color(3, .mono) : color(1, .mono)
        default:
            break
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
            let font = font8x12Ptr()!
            var grChar = [UInt8](repeating: 0, count: 12)
            let start = Int(X720_VRAMSTART)
            let end = start + Int(X720_TEXT_COL) * Int(X720_TEXT_ROW)
            for i in start..<end {
                let it = translateX720Addr(UInt16(i))
                let it2 = translateX720Addr(UInt16(i + 0x1000))
                let a = mem[Int(it2)]
                let grMode = a & 0x04
                let b = grMode != 0 ? mem[Int(it)] : mem[Int(it)] &- 0x20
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
                        var m = grMode != 0 ? grChar[j] : font[Int(b) * 12 + j]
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

        } else if mode == 3 || mode == 5 {
            let vramStart = Int(X720_VRAMSTART)
            let vramEnd = mode == 3 ? vramStart + 0xBFF : Int(X720_VRAMEND)
            let ySize = mode == 3 ? 2 : 1
            for i in vramStart...vramEnd {
                var b = mem[Int(translateX720Addr(UInt16(i)))]
                for j in 0..<4 {
                    let nColor = Int(b >> 6)
                    ctx.setFillColor(x720.palette == 0 ? color(nColor, .color1) : color(nColor, .color2))
                    ctx.fill(CGRect(x: CGFloat(x + j) * pixelSize * 2 + borderX,
                                    y: CGFloat(pixelsHeight - y * ySize - ySize) * pixelSize + borderY,
                                    width: pixelSize * 2,
                                    height: pixelSize * CGFloat(ySize)))
                    b <<= 2
                }
                x += 4
                if x >= pixelsWidth / 2 {
                    x = 0
                    y += 1
                }
            }

        } else if mode == 4 || mode == 6 {
            ctx.setFillColor(x720.palette == 0 ? color(1, .mono) : color(3, .mono))
            // Mode 6: 256 pixels a line; mode 4: 128 pixels twice as wide
            let wide = mode == 4
            let vramStart = Int(X720_VRAMSTART)
            let vramEnd = wide ? Int(X720_MODE4_VRAMEND) : Int(X720_VRAMEND)
            let lineWidth = wide ? pixelsWidth / 2 : pixelsWidth
            let width = wide ? pixelSize * 2 : pixelSize
            for i in vramStart...vramEnd {
                var b = mem[Int(translateX720Addr(UInt16(i)))]
                for j in 0..<8 {
                    if b & 0x80 != 0 {
                        ctx.fill(CGRect(x: CGFloat(x + j) * width + borderX,
                                        y: CGFloat(pixelsHeight - y - 1) * pixelSize + borderY,
                                        width: width, height: pixelSize))
                    }
                    b <<= 1
                }
                x += 8
                if x >= lineWidth {
                    x = 0
                    y += 1
                }
            }
        }

        previousMode = mode
        layer.contents = ctx.makeImage()
    }
}
