//
//  ViewController.swift
//  X-07 iOS
//
//  Created by Vladimir Vyskocil on 16/07/2017.
//

import UIKit

@objc(ViewController)
class ViewController: UIViewController, UIGestureRecognizerDelegate {

    @IBOutlet var emul: Emul!
    @IBOutlet weak var upButton: X07PadKey!
    @IBOutlet weak var downButton: X07PadKey!
    @IBOutlet weak var leftButton: X07PadKey!
    @IBOutlet weak var rightButton: X07PadKey!
    @IBOutlet weak var centerButton: X07PadKey!

    private let keyboard = X07Keyboard()

    // The side menu, which slides from the left edge of the screen and
    // covers 4/5 of it, over a dimmed view
    private let sideMenu = X07SideMenu()
    private let dimmingView = UIView()
    private var menuOpening: CGFloat = 0 {
        didSet { layoutSideMenu() }
    }
    private var menuWidth: CGFloat { view.bounds.width * 0.8 }
    /// Number of slides of the menu under way: while it slides, it stays
    /// visible even when it closes
    private var menuSlides = 0
    private weak var edgePan: UIPanGestureRecognizer?
    /// Width of the left edge where the swipe that opens the menu starts
    private let edgeWidth: CGFloat = 24

    /// When the X-07 was started, and whether the X-720 was asked for
    private var startDate = Date()
    private var x720Requested = false
    /// The question asked when a TV is connected, until it is answered
    private weak var tvAlert: UIAlertController?
    /// The registration of the external display on iOS 27, kept as long as
    /// the X-720 screen can be shown on it
    private var tvRegistration: AnyObject?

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
        // Several keys can be held at once (SHIFT and a key, a direction
        // and F6): a view that is not multiple touch ignores a new touch
        // while one of its subviews is touched
        view.isMultipleTouchEnabled = true
        keyboard.isMultipleTouchEnabled = true
        setUpSideMenu()
        registerExternalDisplay()
        NotificationCenter.default.addObserver(self, selector: #selector(tvConnected),
                                               name: X720ScreenView.didConnect, object: nil)
        NotificationCenter.default.addObserver(self, selector: #selector(tvDisconnected),
                                               name: X720ScreenView.didDisconnect, object: nil)
        startDate = Date()
        emul.start()
        if X720ScreenView.current != nil {
            tvConnected()
        }
    }

    // MARK: - X-720 TV interface

    /// From iOS 27, UIKit gives an external display to the app only if a
    /// view controller registers it as a scene accessory; otherwise the
    /// iPhone is mirrored on it. Up to iOS 26 the Info.plist declaration of
    /// the external display scene is enough.
    private func registerExternalDisplay() {
        let system = "iOS \(UIDevice.current.systemVersion)"
#if compiler(>=6.4)
        if #available(iOS 27.0, *) {
            let configuration = UISceneConfiguration(name: "TV",
                                                     sessionRole: .windowExternalDisplayNonInteractive)
            configuration.delegateClass = X720SceneDelegate.self
            tvRegistration = registerSceneAccessory(.externalNonInteractive(sceneConfiguration: configuration))
            tvLog("\(system): external display registered as a scene accessory")
            return
        }
#endif
        tvLog("\(system): external display declared in the Info.plist")
    }

    /// A TV is connected: the X-720 is plugged in to show its screen there.
    /// Plugging it in restarts the X-07 from its ROM: at launch nothing is
    /// lost, later the user is asked first as the BASIC program would be
    /// erased. The X-720 stays plugged in when the TV is disconnected.
    @objc private func tvConnected() {
        if isX720Enabled() != 0 || x720Requested {
            tvLog("the X-720 is already plugged in")
            return
        }
        guard FileManager.default.fileExists(atPath: Emul.resourcePath + "/X720.bin") else {
            tvLog("X720.bin is not in the app: the X-720 can't be plugged in")
            return
        }
        if Date().timeIntervalSince(startDate) < 3 {
            tvLog("TV connected at launch: plugging the X-720 in")
            plugX720()
            return
        }
        guard tvAlert == nil else { return }
        tvLog("TV connected: asking before plugging the X-720 in")
        let alert = UIAlertController(title: "TV connected",
                                      message: "Plug the X-720 TV interface in? The X-07 restarts from its ROM: the BASIC program in memory is erased.",
                                      preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "Not Now", style: .cancel) { _ in
            tvLog("the X-720 is not plugged in (Not Now)")
        })
        alert.addAction(UIAlertAction(title: "Plug In", style: .destructive) { [weak self] _ in
            tvLog("plugging the X-720 in (Plug In)")
            self?.plugX720()
        })
        var top: UIViewController = self
        while let presented = top.presentedViewController {
            top = presented
        }
        top.present(alert, animated: true)
        tvAlert = alert
    }

    /// The TV is disconnected before the question is answered: it is no
    /// longer asked, the X-720 is not plugged in
    @objc private func tvDisconnected() {
        guard let alert = tvAlert else { return }
        tvLog("TV disconnected before the answer: the question is withdrawn")
        alert.dismiss(animated: true)
        tvAlert = nil
    }

    private func plugX720() {
        x720Requested = true
        ReconfigureX07(1)
    }

    // MARK: - Side menu

    /// The swipe from the left edge must not be taken by the system
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { .left }

    private func setUpSideMenu() {
        dimmingView.backgroundColor = .black
        dimmingView.isHidden = true
        dimmingView.addGestureRecognizer(
            UITapGestureRecognizer(target: self, action: #selector(closeSideMenu)))
        view.addSubview(dimmingView)

        sideMenu.emul = emul
        sideMenu.onDone = { [weak self] in self?.closeSideMenu() }
        addChild(sideMenu)
        view.addSubview(sideMenu.view)
        sideMenu.didMove(toParent: self)

        // A swipe that starts at the left edge of the screen opens the menu
        let edgePan = UIPanGestureRecognizer(target: self, action: #selector(edgePanned(_:)))
        edgePan.delegate = self
        // A swipe of one finger. The keys get the end of their touches at
        // once: by default, UIKit holds it back until the recognizer fails,
        // which it doesn't do while another finger (SHIFT) is down, so the
        // key went on repeating
        edgePan.maximumNumberOfTouches = 1
        edgePan.delaysTouchesEnded = false
        view.addGestureRecognizer(edgePan)
        self.edgePan = edgePan
        sideMenu.view.addGestureRecognizer(
            UIPanGestureRecognizer(target: self, action: #selector(menuPanned(_:))))
        layoutSideMenu()
    }

    private func layoutSideMenu() {
        let width = menuWidth
        sideMenu.view.frame = CGRect(x: -width + width * menuOpening, y: 0,
                                     width: width, height: view.bounds.height)
        let hidden = menuOpening == 0 && menuSlides == 0
        sideMenu.view.isHidden = hidden
        dimmingView.frame = view.bounds
        dimmingView.alpha = 0.4 * menuOpening
        dimmingView.isHidden = hidden
    }

    /// The menu follows the finger, then opens or closes when it is released
    /// isHidden is not animated: the menu and the dimmed view are hidden at
    /// the end of the slide, otherwise they would vanish as it starts
    private func setSideMenu(open: Bool) {
        menuSlides += 1
        UIView.animate(withDuration: 0.25, delay: 0, options: .curveEaseOut, animations: {
            self.menuOpening = open ? 1 : 0
        }, completion: { _ in
            self.menuSlides -= 1
            self.layoutSideMenu()
        })
    }

    @objc private func closeSideMenu() {
        setSideMenu(open: false)
    }

    /// The swipe that opens the menu starts at the left edge, while the menu
    /// is closed, and goes to the right
    func gestureRecognizerShouldBegin(_ gesture: UIGestureRecognizer) -> Bool {
        guard gesture === edgePan, let pan = gesture as? UIPanGestureRecognizer else { return true }
        let velocity = pan.velocity(in: view)
        return menuOpening == 0 && pan.location(in: view).x - pan.translation(in: view).x < edgeWidth
            && velocity.x > abs(velocity.y)
    }

    @objc private func edgePanned(_ gesture: UIPanGestureRecognizer) {
        let dx = gesture.translation(in: view).x
        switch gesture.state {
        case .began, .changed:
            menuOpening = min(max(dx / menuWidth, 0), 1)
        case .ended, .cancelled:
            let vx = gesture.velocity(in: view).x
            setSideMenu(open: vx > 300 || (vx > -300 && menuOpening > 0.4))
        default:
            break
        }
    }

    @objc private func menuPanned(_ gesture: UIPanGestureRecognizer) {
        let dx = gesture.translation(in: view).x
        switch gesture.state {
        case .began, .changed:
            menuOpening = min(max(1 + dx / menuWidth, 0), 1)
        case .ended, .cancelled:
            let vx = gesture.velocity(in: view).x
            setSideMenu(open: !(vx < -300 || (vx < 300 && menuOpening < 0.6)))
        default:
            break
        }
    }

    /// The keyboard takes the room under the LCD: its top row stays left of
    /// the direction pad, the other rows are under the pad
    override func viewDidLayoutSubviews() {
        super.viewDidLayoutSubviews()
        layoutSideMenu()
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
        let code = Int32(sender.tag)
        StickKey(code, 1)
        emul.holdKey(code, down: true)
        emul.sendKey(code)
        emul.startKeyRepeat(sender) { [weak emul] in emul?.sendKey(code) }
    }

    @objc private func arrowUp(_ sender: UIButton) {
        StickKey(Int32(sender.tag), 0)
        emul.holdKey(Int32(sender.tag), down: false)
        emul.stopKeyRepeat(sender)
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
/// SHIFT and CTRL apply to the keys touched while they are held, or to the
/// next key when they are touched and released. A held key repeats when the
/// auto repeat of the X-07 is on.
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
    /// X-07 ("Les mystères du X-07", figure 25); letters are lower case.
    /// The last key of the bottom row gives the Yen sign with SHIFT.
    private static let shifted: [Character: Character] = [
        "1": "!", "2": "\"", "3": "#", "4": "$", "5": "%", "6": "&", "7": "'",
        "8": "(", "9": ")", "-": "=", "^": "~", "@": "`", "[": "{", ";": "+",
        ":": "*", "]": "}", ",": "<", ".": ">", "/": "?", "?": "¥",
    ]

    /// Code of a SHIFT character: the Yen sign is 5Ch in the character set
    /// of the X-07, where the backslash is in ASCII
    private static func code(of character: Character) -> Int32 {
        character == "¥" ? 0x5C : Int32(character.asciiValue!)
    }

    private var buttons: [(button: X07KeyButton, label: UILabel?, key: Key)] = []
    private var shiftOn = false {
        didSet { emul?.setShiftState(shiftOn ? 1 : 0); updateStickyKeys() }
    }
    private var ctrlOn = false {
        didSet { updateStickyKeys() }
    }

    /// SHIFT and CTRL apply to the keys touched while they are held. Touched
    /// and released without another key, they apply to the next key (or are
    /// switched off if they were on).
    private struct Modifier {
        var isHeld = false
        var wasOn = false
        var isUsed = false
    }
    private var shiftKey = Modifier()
    private var ctrlKey = Modifier()

    /// A key has used SHIFT and CTRL: they stay on while they are held
    private func useModifiers(shift: Bool = true, ctrl: Bool = true) {
        if shift {
            if shiftKey.isHeld { shiftKey.isUsed = true } else { shiftOn = false }
        }
        if ctrl {
            if ctrlKey.isHeld { ctrlKey.isUsed = true } else { ctrlOn = false }
        }
    }

    override init(frame: CGRect) {
        super.init(frame: frame)
        for (i, key) in Self.keys.enumerated() {
            let button = X07KeyButton(style: key.style)
            button.setTitle(key.title, for: .normal)
            button.tag = i
            button.addTarget(self, action: #selector(keyPressed(_:)), for: .touchDown)
            button.addTarget(self, action: #selector(keyReleased(_:)),
                             for: [.touchUpInside, .touchUpOutside, .touchCancel])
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
                if let c = key.title.first, key.title.count == 1, let s = Self.shifted[c] {
                    // The character typed with SHIFT is written on the key
                    // too, as on the keys of the X-07
                    button.setTitles(key.title, shifted: String(s), fontSize: fontSize)
                } else {
                    let small = key.title.count > 1
                    button.titleLabel?.font = .systemFont(ofSize: small ? fontSize * 0.7 : fontSize)
                }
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

    /// The key of the keyboard matrix of the X-07 that an action holds while
    /// its button is touched, for the Test Key command: the character typed
    /// without SHIFT and CTRL, or a key that types no character
    private enum HeldKey {
        case char(Int32)
        case matrix(Int)
    }

    private func heldKey(_ action: Action) -> HeldKey {
        switch action {
        case .char(let code): return .char(code)
        case .function(let n): return .matrix(X07_KEY_F1 + Int(n) - 1)
        case .home: return .char(11)
        case .off: return .matrix(X07_KEY_OFF)
        case .on: return .matrix(X07_KEY_ON)
        case .shift: return .matrix(X07_KEY_SHIFT)
        case .ctrl: return .matrix(X07_KEY_CTRL)
        case .num: return .matrix(X07_KEY_NUM)
        case .grph: return .matrix(X07_KEY_GRPH)
        }
    }

    private func hold(_ action: Action, down: Bool) {
        switch heldKey(action) {
        case .char(let code): emul?.holdKey(code, down: down)
        case .matrix(let key): HoldKey(Int32(key), down ? 1 : 0)
        }
    }

    @objc private func keyReleased(_ sender: X07KeyButton) {
        let action = buttons[sender.tag].key.action
        hold(action, down: false)
        emul?.stopKeyRepeat(sender)
        switch action {
        case .shift:
            shiftKey.isHeld = false
            if shiftKey.isUsed || shiftKey.wasOn { shiftOn = false }
        case .ctrl:
            ctrlKey.isHeld = false
            if ctrlKey.isUsed || ctrlKey.wasOn { ctrlOn = false }
        default:
            break
        }
    }

    @objc private func keyPressed(_ sender: X07KeyButton) {
        guard let emul else { return }
        let key = buttons[sender.tag].key
        hold(key.action, down: true)
        switch key.action {
        case .char(let code):
            var c = code
            if ctrlOn, (64...95).contains(c) {
                c &= 0x1F
            } else if shiftOn, let ch = UnicodeScalar(UInt32(c)).map(Character.init) {
                if ch.isLetter {
                    c = Int32(ch.lowercased().unicodeScalars.first!.value)
                } else if let s = Self.shifted[ch] {
                    c = Self.code(of: s)
                }
            }
            emul.typeKey(c)
            emul.startKeyRepeat(sender) { [weak emul] in emul?.typeKey(c) }
            useModifiers()
        case .function(let n):
            emul.sendFuncKey(shiftOn ? n + 6 : n)
            useModifiers(ctrl: false)
        case .home:
            let c: Int32 = shiftOn ? 12 : 11
            emul.sendKey(c)
            emul.startKeyRepeat(sender) { [weak emul] in emul?.sendKey(c) }
            useModifiers(ctrl: false)
        case .off:
            emul.offPressed()
        case .on:
            emul.onPressed()
        case .shift:
            shiftKey = Modifier(isHeld: true, wasOn: shiftOn)
            shiftOn = true
        case .ctrl:
            ctrlKey = Modifier(isHeld: true, wasOn: ctrlOn)
            ctrlOn = true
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

    /// A key with the character typed with SHIFT: it is written small at
    /// the top right of the key, the character of the key at the bottom left,
    /// so that both fit on the key
    private var mainLabel: UILabel?
    private var shiftedLabel: UILabel?

    func setTitles(_ title: String, shifted: String, fontSize: CGFloat) {
        setTitle(nil, for: .normal)
        let labels = [mainLabel, shiftedLabel].map { existing -> UILabel in
            if let existing { return existing }
            let label = UILabel()
            label.textColor = titleColor(for: .normal)
            label.isUserInteractionEnabled = false
            addSubview(label)
            return label
        }
        mainLabel = labels[0]
        shiftedLabel = labels[1]
        labels[0].text = title
        labels[0].font = .systemFont(ofSize: fontSize)
        labels[1].text = shifted
        labels[1].font = .systemFont(ofSize: fontSize * 0.7)
        setNeedsLayout()
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        guard let mainLabel, let shiftedLabel else { return }
        mainLabel.sizeToFit()
        shiftedLabel.sizeToFit()
        mainLabel.center = CGPoint(x: bounds.width * 0.38, y: bounds.height * 0.62)
        shiftedLabel.center = CGPoint(x: bounds.width * 0.68, y: bounds.height * 0.32)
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

// MARK: - Side menu

/// The menu that slides from the left edge of the screen, in the dark blue
/// of the front panel of the X-07
final class X07SideMenu: UIViewController {

    weak var emul: Emul?
    /// Called when the menu has done its job and can close
    var onDone: (() -> Void)?

    private let tapeLabel = UILabel()
    private let programLabel = UILabel()
    private let cardLabel = UILabel()
    private var tapeName: String?
    private var programName: String?

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = UIColor(red: 0.12, green: 0.14, blue: 0.20, alpha: 1)

        let title = UILabel()
        title.text = "Canon X-07"
        title.font = .boldSystemFont(ofSize: 22)
        title.textColor = .white

        var configuration = UIButton.Configuration.filled()
        configuration.title = "Insert Tape…"
        configuration.baseBackgroundColor = UIColor(red: 0.95, green: 0.92, blue: 0.82, alpha: 1)
        configuration.baseForegroundColor = UIColor(red: 0.12, green: 0.13, blue: 0.17, alpha: 1)
        configuration.cornerStyle = .medium
        let insertTape = UIButton(configuration: configuration)
        insertTape.addTarget(self, action: #selector(chooseFile), for: .touchUpInside)

        var cardConfiguration = configuration
        cardConfiguration.title = "Memory Card…"
        let card = UIButton(configuration: cardConfiguration)
        card.showsMenuAsPrimaryAction = true
        // Built at each opening: the ROM of a card may have been copied into
        // the Documents folder in the meantime
        card.menu = UIMenu(children: [UIDeferredMenuElement.uncached { [weak self] completion in
            completion(self?.cardMenuItems() ?? [])
        }])

        // The volume of the buzzer, between a muted and a loud speaker
        let cream = configuration.baseBackgroundColor!
        let volume = UISlider()
        volume.minimumValueImage = UIImage(systemName: "speaker.fill")
        volume.maximumValueImage = UIImage(systemName: "speaker.wave.3.fill")
        volume.tintColor = UIColor(white: 0.8, alpha: 1)
        volume.minimumTrackTintColor = cream
        volume.value = emul?.volume ?? 1
        volume.addTarget(self, action: #selector(volumeChanged(_:)), for: .valueChanged)
        volume.addTarget(self, action: #selector(volumeSet),
                         for: [.touchUpInside, .touchUpOutside])
        volume.widthAnchor.constraint(equalToConstant: 240).isActive = true

        // The snow of the CPU accesses to the VRAM of the X-720, as on the
        // real interface (off by default)
        let snowRow = switchRow("X-720 TV snow", isOn: Emul.x720SnowSetting,
                                action: #selector(snowChanged(_:)))
        // The ROM of LOAD"SD:NAME", SAVE"SD:NAME" and @DIR, on by default
        let extensionRow = switchRow("SD card BASIC extension", isOn: Emul.basicExtensionSetting,
                                     action: #selector(extensionChanged(_:)))

        var resetConfiguration = configuration
        resetConfiguration.title = "Reset"
        let reset = UIButton(configuration: resetConfiguration)
        reset.addTarget(self, action: #selector(confirmReset), for: .touchUpInside)

        for label in [tapeLabel, programLabel, cardLabel] {
            label.font = .systemFont(ofSize: 14)
            label.textColor = UIColor(white: 0.8, alpha: 1)
            label.numberOfLines = 2
        }
        updateLabels()

        let labels = UIStackView(arrangedSubviews: [tapeLabel, programLabel])
        labels.axis = .vertical
        labels.alignment = .leading
        labels.spacing = 6

        // First column: the tape, the card and Reset
        let firstColumn = UIStackView(arrangedSubviews: [insertTape, labels, card, cardLabel,
                                                         reset])
        firstColumn.axis = .vertical
        firstColumn.alignment = .leading
        firstColumn.spacing = 16
        firstColumn.setCustomSpacing(32, after: labels)
        firstColumn.setCustomSpacing(24, after: cardLabel)

        // Second column: the volume, the X-720 and the SD card settings
        let secondColumn = UIStackView(arrangedSubviews: [volume, snowRow, extensionRow])
        secondColumn.axis = .vertical
        secondColumn.alignment = .leading
        secondColumn.spacing = 24

        let columns = UIStackView(arrangedSubviews: [firstColumn, secondColumn])
        columns.axis = .horizontal
        columns.alignment = .top
        columns.spacing = 64

        let stack = UIStackView(arrangedSubviews: [title, columns])
        stack.axis = .vertical
        stack.alignment = .leading
        stack.spacing = 24
        stack.translatesAutoresizingMaskIntoConstraints = false
        // The menu scrolls when it is taller than the screen, in landscape
        let scroll = UIScrollView()
        scroll.translatesAutoresizingMaskIntoConstraints = false
        scroll.alwaysBounceVertical = false
        view.addSubview(scroll)
        scroll.addSubview(stack)
        let content = scroll.contentLayoutGuide
        NSLayoutConstraint.activate([
            scroll.leadingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.leadingAnchor),
            scroll.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            scroll.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor),
            scroll.bottomAnchor.constraint(equalTo: view.bottomAnchor),
            stack.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 24),
            stack.trailingAnchor.constraint(lessThanOrEqualTo: content.trailingAnchor, constant: -24),
            stack.topAnchor.constraint(equalTo: content.topAnchor, constant: 24),
            stack.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -24),
            content.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor),
        ])
    }

    /// A switch and its title
    private func switchRow(_ title: String, isOn: Bool, action: Selector) -> UIStackView {
        let toggle = UISwitch()
        toggle.isOn = isOn
        toggle.onTintColor = UIColor(red: 0.45, green: 0.65, blue: 0.85, alpha: 1)
        toggle.accessibilityLabel = title
        toggle.addTarget(self, action: action, for: .valueChanged)
        let label = UILabel()
        label.text = title
        label.font = .systemFont(ofSize: 17)
        label.textColor = .white
        let row = UIStackView(arrangedSubviews: [toggle, label])
        row.axis = .horizontal
        row.alignment = .center
        row.spacing = 12
        return row
    }

    private func updateLabels() {
        tapeLabel.text = tapeName.map { "Tape: \($0)" } ?? "No tape"
        programLabel.text = programName.map { "Program: \($0), loaded at 2000h" }
        programLabel.isHidden = programName == nil
        let card = Emul.cardSetting
        cardLabel.text = Self.cards.first { $0.card == card }.map { "Card: \($0.title)" } ?? "No card"
    }

    /// The cards of the Memory Card menu
    private static let cards: [(card: Int32, title: String)] = [
        (Int32(X07_CARD_XM100), "XM-100, 4 KB of RAM"),
        (Int32(X07_CARD_XM101), "XM-101, 8 KB of RAM"),
        (Int32(X07_CARD_XP140), "XP-140 Monitor Card"),
        (Int32(X07_CARD_XP150), "XP-150 Function Card"),
    ]

    /// No card, then the cards; a ROM card only when its ROM is in the
    /// Documents folder. The X-07 switches off when the card
    /// changes, as the card is inserted with the power off.
    private func cardMenuItems() -> [UIMenuElement] {
        let current = Emul.cardSetting
        let choices = [(card: Int32(X07_CARD_NONE), title: "No Card")]
            + Self.cards.filter { Emul.isCardAvailable($0.card) }
        let actions = choices.map { choice in
            UIAction(title: choice.title,
                     state: choice.card == current ? .on : .off) { [weak self] _ in
                guard let self, choice.card != Emul.cardSetting else { return }
                self.emul?.setCard(choice.card)
                self.updateLabels()
                self.onDone?()
            }
        }
        return [UIMenu(title: "Changing the card switches the X-07 off",
                       options: .displayInline, children: actions)]
    }

    @objc private func volumeChanged(_ slider: UISlider) {
        emul?.volume = slider.value
    }

    @objc private func snowChanged(_ snow: UISwitch) {
        emul?.setX720SnowEnabled(snow.isOn)
    }

    /// Adding or removing the ROM resets the X-07, so ask first
    @objc private func extensionChanged(_ toggle: UISwitch) {
        let enable = toggle.isOn
        let alert = UIAlertController(
            title: enable ? "Enable the SD card BASIC extension?"
                          : "Disable the SD card BASIC extension?",
            message: "The X-07 is reset to " + (enable ? "add" : "remove")
                + " the ROM of LOAD\"SD:NAME\", SAVE\"SD:NAME\" and @DIR: the BASIC program in memory is erased.",
            preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "Cancel", style: .cancel) { _ in
            toggle.setOn(!enable, animated: true)
        })
        alert.addAction(UIAlertAction(title: "Reset", style: .destructive) { [weak self] _ in
            self?.emul?.setBasicExtension(enable)
            self?.onDone?()
        })
        present(alert, animated: true)
    }

    /// A short beep at the new volume, when the slider is released
    @objc private func volumeSet() {
        emul?.playVolumeSample()
    }

    /// Asks before resetting the X-07, which restarts from its ROM
    @objc private func confirmReset() {
        let alert = UIAlertController(title: "Reset the X-07?",
                                      message: "The X-07 restarts from its ROM: the BASIC program in memory is erased.",
                                      preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "Cancel", style: .cancel))
        alert.addAction(UIAlertAction(title: "Reset", style: .destructive) { [weak self] _ in
            self?.emul?.reset()
            self?.onDone?()
        })
        present(alert, animated: true)
    }

    /// The files are those of the Documents folder, which the Files app
    /// shows as the folder of the app: a .cas file is inserted as the tape,
    /// a .bin file is loaded in memory at 2000h
    @objc private func chooseFile() {
        let list = X07FileListController()
        list.onSelect = { [weak self] url in
            guard let self, let emul = self.emul else { return }
            if url.pathExtension.lowercased() == "bin" {
                emul.loadBinFile(url.path)
                self.programName = url.lastPathComponent
            } else if emul.insertTape(url.path, forWriting: false) {
                self.tapeName = url.lastPathComponent
            } else {
                return
            }
            self.updateLabels()
            self.onDone?()
        }
        let navigation = UINavigationController(rootViewController: list)
        navigation.modalPresentationStyle = .formSheet
        present(navigation, animated: true)
    }
}

/// The tapes (.cas files) and the binary programs (.bin files) of the
/// Documents folder of the app
final class X07FileListController: UITableViewController {

    var onSelect: ((URL) -> Void)?

    private struct Section {
        let title: String
        let icon: String
        let files: [URL]
    }
    private var sections: [Section] = []

    override func viewDidLoad() {
        super.viewDidLoad()
        title = "Insert Tape"
        navigationItem.leftBarButtonItem = UIBarButtonItem(
            systemItem: .cancel,
            primaryAction: UIAction { [weak self] _ in self?.dismiss(animated: true) })
        tableView.register(UITableViewCell.self, forCellReuseIdentifier: "file")
        loadFiles()
    }

    private func loadFiles() {
        let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
        let files = ((try? FileManager.default.contentsOfDirectory(
            at: documents, includingPropertiesForKeys: nil)) ?? [])
            .sorted { $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending }
        let tapes = files.filter { $0.pathExtension.lowercased() == "cas" }
        // The ROMs, those of the cards included, are not programs
        let programs = files.filter {
            $0.pathExtension.lowercased() == "bin"
                && !Emul.romFileNames.contains($0.lastPathComponent.lowercased())
        }
        sections = [
            Section(title: "Tapes", icon: "recordingtape", files: tapes),
            Section(title: "Programs, loaded in memory at 2000h", icon: "memorychip", files: programs),
        ].filter { !$0.files.isEmpty }

        if sections.isEmpty {
            let message = UILabel()
            message.text = "No tape and no program.\n\nCopy .cas or .bin files into the X-07 iOS folder of the Files app (On My iPhone)."
            message.numberOfLines = 0
            message.textAlignment = .center
            message.textColor = .secondaryLabel
            tableView.backgroundView = message
        } else {
            tableView.backgroundView = nil
        }
        tableView.reloadData()
    }

    override func numberOfSections(in tableView: UITableView) -> Int {
        sections.count
    }

    override func tableView(_ tableView: UITableView, titleForHeaderInSection section: Int) -> String? {
        sections[section].title
    }

    override func tableView(_ tableView: UITableView, numberOfRowsInSection section: Int) -> Int {
        sections[section].files.count
    }

    override func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
        let section = sections[indexPath.section]
        let cell = tableView.dequeueReusableCell(withIdentifier: "file", for: indexPath)
        var content = cell.defaultContentConfiguration()
        content.text = section.files[indexPath.row].deletingPathExtension().lastPathComponent
        content.image = UIImage(systemName: section.icon)
        cell.contentConfiguration = content
        return cell
    }

    override func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
        let url = sections[indexPath.section].files[indexPath.row]
        dismiss(animated: true) { [onSelect] in onSelect?(url) }
    }
}
