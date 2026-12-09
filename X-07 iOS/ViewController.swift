//
//  ViewController.swift
//  X-07 iOS
//
//  Created by Vladimir Vyskocil on 16/07/2017.
//

import UIKit

@objc(ViewController)
class ViewController: UIViewController {

    @IBOutlet var emul: Emul!
    @IBOutlet weak var upButton: X07PadKey!
    @IBOutlet weak var downButton: X07PadKey!
    @IBOutlet weak var leftButton: X07PadKey!
    @IBOutlet weak var rightButton: X07PadKey!
    @IBOutlet weak var centerButton: X07PadKey!

    private let keyboard = X07Keyboard()

    override func viewDidLoad() {
        super.viewDidLoad()
        upButton.kind = .up
        downButton.kind = .down
        leftButton.kind = .left
        rightButton.kind = .right
        centerButton.kind = .center

        // The direction keys are also the joystick (STICK) while they are
        // held, and the center key is STRIG, as F6 in the macOS app
        for (button, code) in [(upButton!, upArrowX07Code), (downButton!, downArrowX07Code),
                               (leftButton!, leftArrowX07Code), (rightButton!, rightArrowX07Code)] {
            button.tag = Int(code)
            button.addTarget(self, action: #selector(arrowDown(_:)), for: .touchDown)
            button.addTarget(self, action: #selector(arrowUp(_:)),
                             for: [.touchUpInside, .touchUpOutside, .touchCancel])
        }
        centerButton.addTarget(self, action: #selector(strigDown(_:)), for: .touchDown)
        centerButton.addTarget(self, action: #selector(strigUp(_:)),
                               for: [.touchUpInside, .touchUpOutside, .touchCancel])

        keyboard.emul = emul
        view.addSubview(keyboard)
        emul.start()
    }

    /// The keyboard takes the room under the LCD: its top row stays left of
    /// the direction pad, the other rows are under the pad
    override func viewDidLayoutSubviews() {
        super.viewDidLayoutSubviews()
        guard let lcd = emul.lcd else { return }
        let pad = upButton.frame.union(downButton.frame)
            .union(leftButton.frame).union(rightButton.frame)
        let safe = view.bounds.inset(by: view.safeAreaInsets)
        let top = lcd.frame.maxY + 4
        // The interface is 20 points left of the margins, as in the storyboard
        keyboard.frame = CGRect(x: lcd.frame.minX, y: top,
                                width: max(safe.maxX - 20 - lcd.frame.minX, 0),
                                height: max(safe.maxY - top - 4, 0))
        keyboard.topRowWidth = max(pad.minX - 8 - lcd.frame.minX, 0)
        keyboard.padBottom = pad.maxY - top
    }

    @objc private func arrowDown(_ sender: UIButton) {
        StickKey(Int32(sender.tag), 1)
        emul.sendKey(Int32(sender.tag))
    }

    @objc private func arrowUp(_ sender: UIButton) {
        StickKey(Int32(sender.tag), 0)
    }

    @objc private func strigDown(_ sender: UIButton) {
        StrigKey(1)
    }

    @objc private func strigUp(_ sender: UIButton) {
        StrigKey(0)
    }
}

/// The keys of the X-07 under the LCD, laid out as in the macOS window: each
/// key keeps its frame of the macOS layout, scaled to the room it is given.
/// The keys of the top row (F1-F5 ... ON/BREAK) are narrower and closer than
/// in the macOS window, so that they fit under the LCD, left of the pad.
/// The colors are those of the X-07: blue function keys, an orange ON/BREAK
/// key and cream keys.
///
/// SHIFT and CTRL apply to the next key (they can't be held while another key
/// is touched with a mouse on the Mac, and a finger would hide the keys).
/// GRPH switches the graphic mode of the X-07 on and off.
final class X07Keyboard: UIView {

    weak var emul: Emul?

    private enum Action {
        case char(Int32)        // a character, shifted by SHIFT, CTRL
        case function(Int32)    // F1-F5, F6-F10 with SHIFT
        case home               // HOME, CLR with SHIFT
        case off, on, shift, ctrl, num, grph
    }

    private struct Key {
        let title: String
        let label: String?      // written above the key, for the top row
        let frame: CGRect       // in the macOS window, y upwards
        let action: Action

        var isTopRow: Bool { label != nil }

        var style: X07KeyButton.Style {
            switch action {
            case .function: return .blue
            case .on: return .orange
            default: return .cream
            }
        }
    }

    /// Room for the top row, left of the direction pad, and bottom of the
    /// pad, in the keyboard: the other rows are under both
    var topRowWidth: CGFloat = 0 {
        didSet { setNeedsLayout() }
    }
    var padBottom: CGFloat = 0 {
        didSet { setNeedsLayout() }
    }

    /// The part of the macOS window taken by the keys under the top row
    private static let macBounds = CGRect(x: 32, y: 43, width: 702, height: 220)
    /// Centers of the first and last keys of the top row in the macOS window
    private static let topRowSpan: ClosedRange<CGFloat> = 104...708

    private static let keys: [Key] = {
        var keys: [Key] = []
        let top: [(String, CGFloat, Action)] = [
            ("F1", 89, .function(1)), ("F2", 149, .function(2)), ("F3", 209, .function(3)),
            ("F4", 268, .function(4)), ("F5", 328, .function(5)), ("INS", 444, .char(18)),
            ("DEL", 502, .char(22)), ("HOME/CLR", 560, .home), ("Off", 636, .off),
            ("On/Break", 693, .on),
        ]
        for (label, x, action) in top {
            keys.append(Key(title: "", label: label,
                            frame: CGRect(x: x, y: 270, width: 30, height: 42), action: action))
        }
        let rows: [(String, CGFloat, CGFloat)] = [
            ("1234567890-^", 45, 223), ("QWERTYUIOP@[", 69, 178),
            ("ASDFGHJKL;:]", 89, 133), ("ZXCVBNM,./?", 109, 88),
        ]
        for (chars, x, y) in rows {
            for (i, c) in chars.enumerated() {
                keys.append(Key(title: String(c), label: nil,
                                frame: CGRect(x: x + 55 * CGFloat(i), y: y, width: 40, height: 40),
                                action: .char(Int32(c.asciiValue!))))
            }
        }
        keys.append(Key(title: "CTRL", label: nil,
                        frame: CGRect(x: 34, y: 133, width: 40, height: 40), action: .ctrl))
        keys.append(Key(title: "SHIFT", label: nil,
                        frame: CGRect(x: 32, y: 43, width: 120, height: 40), action: .shift))
        keys.append(Key(title: "NUM", label: nil,
                        frame: CGRect(x: 178, y: 43, width: 43, height: 40), action: .num))
        keys.append(Key(title: "GRPH", label: nil,
                        frame: CGRect(x: 233, y: 43, width: 40, height: 40), action: .grph))
        keys.append(Key(title: "", label: nil,
                        frame: CGRect(x: 288, y: 43, width: 160, height: 40), action: .char(32)))
        keys.append(Key(title: "RETURN", label: nil,
                        frame: CGRect(x: 614, y: 43, width: 120, height: 40), action: .char(13)))
        return keys
    }()

    /// The character of a key with SHIFT, from the keyboard matrix of the
    /// X-07 ("Les mystères du X-07", figure 25); letters are lower case
    private static let shifted: [Character: Character] = [
        "1": "!", "2": "\"", "3": "#", "4": "$", "5": "%", "6": "&", "7": "'",
        "8": "(", "9": ")", "-": "=", "^": "~", "@": "`", "[": "{", ";": "+",
        ":": "*", "]": "}", ",": "<", ".": ">", "/": "?",
    ]

    private var buttons: [(button: X07KeyButton, label: UILabel?, key: Key)] = []
    private var shiftOn = false {
        didSet { emul?.setShiftState(shiftOn ? 1 : 0); updateStickyKeys() }
    }
    private var ctrlOn = false {
        didSet { updateStickyKeys() }
    }

    override init(frame: CGRect) {
        super.init(frame: frame)
        for (i, key) in Self.keys.enumerated() {
            let button = X07KeyButton(style: key.style)
            button.setTitle(key.title, for: .normal)
            button.tag = i
            button.addTarget(self, action: #selector(keyPressed(_:)), for: .touchDown)
            addSubview(button)
            var label: UILabel?
            if let text = key.label {
                let l = UILabel()
                l.text = text
                l.textAlignment = .center
                l.textColor = .darkGray
                l.adjustsFontSizeToFitWidth = true
                l.minimumScaleFactor = 0.5
                addSubview(l)
                label = l
            }
            buttons.append((button, label, key))
        }
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        // The top row: its labels, then its keys, half as wide as in the
        // macOS window, spread over the room left of the pad
        let labelHeight: CGFloat = 12
        let topKeyHeight: CGFloat = 28
        let labelWidth: CGFloat = 52
        let span = Self.topRowSpan
        let spread = max(topRowWidth - labelWidth, 0) / (span.upperBound - span.lowerBound)
        // The other rows, under the top row and the pad
        let mac = Self.macBounds
        let mainTop = max(labelHeight + topKeyHeight, padBottom) + 8
        let sx = bounds.width / mac.width
        let sy = max(bounds.height - mainTop, 0) / mac.height
        let fontSize = max(min(13 * sy / 0.7, 15), 8)

        for (button, label, key) in buttons {
            let f = key.frame
            if key.isTopRow {
                let centerX = labelWidth / 2 + (f.midX - span.lowerBound) * spread
                let width = f.width / 2 * sx
                button.frame = CGRect(x: centerX - width / 2, y: labelHeight,
                                      width: width, height: topKeyHeight)
                if let label {
                    label.font = .systemFont(ofSize: 9)
                    label.frame = CGRect(x: centerX - labelWidth / 2, y: 0,
                                         width: labelWidth, height: labelHeight)
                }
            } else {
                button.frame = CGRect(x: (f.minX - mac.minX) * sx,
                                      y: mainTop + (mac.maxY - f.maxY) * sy,
                                      width: f.width * sx, height: f.height * sy)
                let small = key.title.count > 1
                button.titleLabel?.font = .systemFont(ofSize: small ? fontSize * 0.7 : fontSize)
            }
        }
        updateStickyKeys()
    }

    /// The keyboard covers the bottom of the direction pad: a touch outside
    /// its keys goes through to the pad
    override func hitTest(_ point: CGPoint, with event: UIEvent?) -> UIView? {
        let view = super.hitTest(point, with: event)
        return view === self ? nil : view
    }

    /// SHIFT, CTRL and GRPH stay lit while they are active
    private func updateStickyKeys() {
        for (button, _, key) in buttons {
            switch key.action {
            case .shift: button.isSelected = shiftOn
            case .ctrl: button.isSelected = ctrlOn
            case .grph: button.isSelected = emul?.isGraphMode ?? false
            default: break
            }
        }
    }

    @objc private func keyPressed(_ sender: X07KeyButton) {
        guard let emul else { return }
        let key = buttons[sender.tag].key
        switch key.action {
        case .char(let code):
            var c = code
            if ctrlOn, (64...95).contains(c) {
                c &= 0x1F
            } else if shiftOn, let ch = UnicodeScalar(UInt32(c)).map(Character.init) {
                if ch.isLetter {
                    c = Int32(ch.lowercased().unicodeScalars.first!.value)
                } else if let s = Self.shifted[ch] {
                    c = Int32(s.asciiValue!)
                }
            }
            emul.typeKey(c)
            shiftOn = false
            ctrlOn = false
        case .function(let n):
            emul.sendFuncKey(shiftOn ? n + 6 : n)
            shiftOn = false
        case .home:
            emul.sendKey(shiftOn ? 12 : 11)
            shiftOn = false
        case .off:
            emul.offPressed()
        case .on:
            emul.onPressed()
        case .shift:
            shiftOn.toggle()
        case .ctrl:
            ctrlOn.toggle()
        case .num:
            break
        case .grph:
            GrphMode()
            updateStickyKeys()
        }
    }
}

/// A key of the on-screen keyboard, in the colors of the keys of the X-07
final class X07KeyButton: UIButton {

    enum Style {
        case cream, blue, orange

        /// Colors of the key: normal, pressed, lit (SHIFT, CTRL, GRPH active)
        /// and edge. Cream is the color of the direction pad.
        var colors: (normal: UIColor, pressed: UIColor, lit: UIColor, edge: UIColor) {
            switch self {
            case .cream:
                return (UIColor(red: 0.95, green: 0.92, blue: 0.82, alpha: 1),
                        UIColor(red: 0.80, green: 0.76, blue: 0.66, alpha: 1),
                        UIColor(red: 0.85, green: 0.81, blue: 0.70, alpha: 1),
                        UIColor(red: 0.62, green: 0.58, blue: 0.50, alpha: 1))
            case .blue:
                return (UIColor(red: 0.42, green: 0.62, blue: 0.80, alpha: 1),
                        UIColor(red: 0.32, green: 0.50, blue: 0.66, alpha: 1),
                        UIColor(red: 0.36, green: 0.55, blue: 0.72, alpha: 1),
                        UIColor(red: 0.28, green: 0.42, blue: 0.55, alpha: 1))
            case .orange:
                return (UIColor(red: 0.93, green: 0.50, blue: 0.12, alpha: 1),
                        UIColor(red: 0.78, green: 0.40, blue: 0.08, alpha: 1),
                        UIColor(red: 0.85, green: 0.45, blue: 0.10, alpha: 1),
                        UIColor(red: 0.62, green: 0.32, blue: 0.05, alpha: 1))
            }
        }
    }

    private let style: Style

    init(style: Style) {
        self.style = style
        super.init(frame: .zero)
        setTitleColor(UIColor(red: 0.12, green: 0.13, blue: 0.17, alpha: 1), for: .normal)
        layer.cornerRadius = 5
        layer.borderWidth = 0.5
        layer.borderColor = style.colors.edge.cgColor
        layer.shadowColor = UIColor.black.cgColor
        layer.shadowOpacity = 0.15
        layer.shadowOffset = CGSize(width: 0, height: 1)
        layer.shadowRadius = 0.5
        updateColor()
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    override var isHighlighted: Bool {
        didSet { updateColor() }
    }

    override var isSelected: Bool {
        didSet { updateColor() }
    }

    private func updateColor() {
        let colors = style.colors
        backgroundColor = isHighlighted ? colors.pressed
            : isSelected ? colors.lit : colors.normal
    }
}

/// A key of the direction pad, drawn like the keys of the X-07: four
/// trapezoids around a square key, cream colored, with a dark triangle.
///
/// The up and down keys span the width of the pad and the left and right
/// keys its height, and they are less deep than the center key. Their
/// slanted sides are at 45 degrees, so that the gap between two keys is a
/// channel of constant width, and their outer corners are cut. A touch only counts inside the drawn shape, as the frames of the
/// keys overlap.
@objc(X07PadKey)
class X07PadKey: UIButton {

    enum Kind {
        case up, down, left, right, center
    }

    var kind: Kind = .center {
        didSet { setNeedsDisplay() }
    }

    /// Width of the channel between the slanted sides of two keys
    private let slantedGap: CGFloat = 16
    private let cornerRadius: CGFloat = 6
    /// Length of the cut of the outer corners, along their edges, in key
    /// depths
    private let cornerCut: CGFloat = 0.35

    private let keyColor = UIColor(red: 0.95, green: 0.92, blue: 0.82, alpha: 1)
    private let pressedColor = UIColor(red: 0.80, green: 0.76, blue: 0.66, alpha: 1)
    private let edgeColor = UIColor(red: 0.62, green: 0.58, blue: 0.50, alpha: 1)
    private let arrowColor = UIColor(red: 0.12, green: 0.13, blue: 0.17, alpha: 1)

    override var isHighlighted: Bool {
        didSet { setNeedsDisplay() }
    }

    override func awakeFromNib() {
        super.awakeFromNib()
        backgroundColor = .clear
        isOpaque = false
        contentMode = .redraw
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        setNeedsDisplay()
    }

    // MARK: - Shape

    /// Length of the key along the side of the pad, and its depth
    private var length: CGFloat {
        kind == .left || kind == .right ? bounds.height : bounds.width
    }
    private var depth: CGFloat {
        kind == .left || kind == .right ? bounds.width : bounds.height
    }

    /// A point of the key given by its position along the side of the pad
    /// (u) and from the outer edge towards the center key (v)
    private func point(u: CGFloat, v: CGFloat) -> CGPoint {
        switch kind {
        case .up, .center: return CGPoint(x: u, y: v)
        case .down: return CGPoint(x: u, y: depth - v)
        case .left: return CGPoint(x: v, y: u)
        case .right: return CGPoint(x: depth - v, y: u)
        }
    }

    /// Corners of the key in its bounds
    private var corners: [CGPoint] {
        let l = length, d = depth
        if kind == .center {
            return [point(u: 0, v: 0), point(u: l, v: 0),
                    point(u: l, v: d), point(u: 0, v: d)]
        }
        // The slanted sides are at 45 degrees and set back by s from the
        // corners of the center key, so that the channel between two keys
        // is slantedGap wide
        let s = slantedGap / sqrt(2)
        let cut = d * cornerCut
        return [point(u: s + cut, v: 0),
                point(u: l - s - cut, v: 0),
                point(u: l - s - cut / sqrt(2), v: cut / sqrt(2)),
                point(u: l - d - s, v: d),
                point(u: d + s, v: d),
                point(u: s + cut / sqrt(2), v: cut / sqrt(2))]
    }

    /// The polygon of the corners, with rounded corners
    private var shapePath: UIBezierPath {
        let points = corners
        let path = UIBezierPath()
        for i in 0..<points.count {
            let prev = points[(i + points.count - 1) % points.count]
            let point = points[i]
            let next = points[(i + 1) % points.count]
            let start = towards(point, prev, cornerRadius)
            let end = towards(point, next, cornerRadius)
            if i == 0 {
                path.move(to: start)
            } else {
                path.addLine(to: start)
            }
            path.addQuadCurve(to: end, controlPoint: point)
        }
        path.close()
        return path
    }

    /// The point at distance d from a towards b
    private func towards(_ a: CGPoint, _ b: CGPoint, _ d: CGFloat) -> CGPoint {
        let dx = b.x - a.x, dy = b.y - a.y
        let length = max(sqrt(dx * dx + dy * dy), 1)
        let t = min(d / length, 0.5)
        return CGPoint(x: a.x + dx * t, y: a.y + dy * t)
    }

    /// The triangle pointing in the direction of the key, in the middle of
    /// the part of the key outside the center key
    private var arrowPath: UIBezierPath? {
        let size: CGFloat = 14
        let angle: CGFloat
        switch kind {
        case .up: angle = 0
        case .down: angle = .pi
        case .left: angle = -.pi / 2
        case .right: angle = .pi / 2
        case .center: return nil
        }
        let center = point(u: length / 2, v: depth / 2)
        let path = UIBezierPath()
        path.move(to: CGPoint(x: 0, y: -size * 0.55))
        path.addLine(to: CGPoint(x: size * 0.6, y: size * 0.45))
        path.addLine(to: CGPoint(x: -size * 0.6, y: size * 0.45))
        path.close()
        path.apply(CGAffineTransform(rotationAngle: angle))
        path.apply(CGAffineTransform(translationX: center.x, y: center.y))
        return path
    }

    // MARK: - Drawing and touches

    override func draw(_ rect: CGRect) {
        let shape = shapePath
        (isHighlighted ? pressedColor : keyColor).setFill()
        shape.fill()
        edgeColor.setStroke()
        shape.lineWidth = 1
        shape.stroke()
        if let arrow = arrowPath {
            arrowColor.setFill()
            arrow.fill()
        }
    }

    override func point(inside point: CGPoint, with event: UIEvent?) -> Bool {
        shapePath.contains(point)
    }
}
