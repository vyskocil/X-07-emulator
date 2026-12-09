//
//  ContentView.swift
//  X-07
//
//  Created by Vladimir Vyskocil on 13/02/11.
//

import Cocoa

/// A push button that reports its transient pressed state and guarantees a
/// matching "released" action even when the mouse is released outside its
/// bounds — used for the emulator's momentary keys.
@objc(NSUpDownButton)
final class NSUpDownButton: NSButton {

    var isDown = false
    var needsToSendOff = false

    override func sendAction(_ action: Selector?, to target: Any?) -> Bool {
        // reset needsToSendOff whenever an action is sent
        needsToSendOff = false
        return super.sendAction(action, to: target)
    }

    override func mouseDown(with event: NSEvent) {
        // call action as soon as mouse is clicked with isDown set to yes
        isDown = true
        _ = sendAction(action, to: target)

        // reset isDown to off
        isDown = false

        // set needsToSendOff in case user releases outside of the button;
        // if the user releases inside of the button, needsToSendOff will be
        // reset to NO in the override of sendAction(_:to:).
        needsToSendOff = true

        // track the mouse
        super.mouseDown(with: event)

        // if user released the mouse outside of the button, needsToSendOff
        // will still be YES. In that case, send the action to ensure the button
        // release is seen by the target.
        if needsToSendOff {
            _ = sendAction(action, to: target)
        }
    }
}

/// The window's content view: forwards keyboard events and on-screen button
/// presses to the emulator.
@objc(ContentView)
final class ContentView: NSView {

    @IBOutlet private weak var emul: Emul!
    @IBOutlet private weak var onBtn: NSButton!
    @IBOutlet private weak var offBtn: NSButton!
    @IBOutlet private weak var f1Btn: NSButton!
    @IBOutlet private weak var f2Btn: NSButton!
    @IBOutlet private weak var f3Btn: NSButton!
    @IBOutlet private weak var f4Btn: NSButton!
    @IBOutlet private weak var f5Btn: NSButton!
    @IBOutlet private weak var f6Btn: NSUpDownButton!
    @IBOutlet private weak var upBtn: NSUpDownButton!
    @IBOutlet private weak var rightBtn: NSUpDownButton!
    @IBOutlet private weak var downBtn: NSUpDownButton!
    @IBOutlet private weak var leftBtn: NSUpDownButton!
    @IBOutlet private weak var shiftBtn: NSUpDownButton!

    override func draw(_ dirtyRect: NSRect) {
        // Drawing code here.
    }

    override var acceptsFirstResponder: Bool { true }

    override func keyDown(with event: NSEvent) {
        emul.keyDown(event)
    }

    override func keyUp(with event: NSEvent) {
        emul.keyUp(event)
    }

    // MARK: - Actions
    //
    // The keys are NSUpDownButtons: their action is sent when they are
    // pressed and again when they are released. A key is held for the Test
    // Key command of the T6834 until it is released, and repeats meanwhile.

    @IBAction func onBtnPushed(_ sender: Any) {
        if holdMatrixKey(X07_KEY_ON, sender) { emul.onPressed() }
    }

    @IBAction func offBtnPushed(_ sender: Any) {
        if holdMatrixKey(X07_KEY_OFF, sender) { emul.offPressed() }
    }

    @IBAction func shiftBtnPushed(_ sender: Any) {
        let down = holdMatrixKey(X07_KEY_SHIFT, sender)
        emul.setShiftState(down ? 1 : 0)
    }

    @IBAction func ctrlBtnPushed(_ sender: Any) {
        holdMatrixKey(X07_KEY_CTRL, sender)
    }

    @IBAction func numBtnPushed(_ sender: Any) {
        holdMatrixKey(X07_KEY_NUM, sender)
    }

    @IBAction func f1BtnPushed(_ sender: Any) {
        functionKey(1, sender)
    }

    @IBAction func f2BtnPushed(_ sender: Any) {
        functionKey(2, sender)
    }

    @IBAction func f3BtnPushed(_ sender: Any) {
        functionKey(3, sender)
    }

    @IBAction func f4BtnPushed(_ sender: Any) {
        functionKey(4, sender)
    }

    @IBAction func f5BtnPushed(_ sender: Any) {
        functionKey(5, sender)
    }

    @IBAction func f6BtnPushed(_ sender: Any) {
        StrigKey(isDown(sender) ? 1 : 0)
    }

    @IBAction func upBtnPushed(_ sender: Any) {
        sendArrow(UInt16(upArrowKeyCode), sender: sender)
    }

    @IBAction func rightBtnPushed(_ sender: Any) {
        sendArrow(UInt16(rightArrowKeyCode), sender: sender)
    }

    @IBAction func downBtnPushed(_ sender: Any) {
        sendArrow(UInt16(downArrowKeyCode), sender: sender)
    }

    @IBAction func leftBtnPushed(_ sender: Any) {
        sendArrow(UInt16(leftArrowKeyCode), sender: sender)
    }

    @IBAction func grphBtnPushed(_ sender: Any) {
        if holdMatrixKey(X07_KEY_GRPH, sender) { GrphMode() }
    }

    @IBAction func insButtonPushed(_ sender: Any) {
        charKey(18, sender)
    }

    @IBAction func delButtonPushed(_ sender: Any) {
        charKey(22, sender)
    }

    @IBAction func homeClrButtonPushed(_ sender: Any) {
        charKey(11, typing: emul.isShiftPressed() != 0 ? 12 : 11, sender)
    }

    @IBAction func otherButtonPushed(_ sender: Any) {
        if let button = sender as? NSButton, button.tag != 0 {
            charKey(Int32(button.tag), sender)
        }
    }

    // MARK: - Helpers

    /// Whether the action was sent by the key being pressed (else released)
    private func isDown(_ sender: Any) -> Bool {
        (sender as? NSUpDownButton)?.isDown ?? true
    }

    /// Holds or releases a key that types no character, returns whether it
    /// was pressed
    @discardableResult
    private func holdMatrixKey(_ key: Int, _ sender: Any) -> Bool {
        let down = isDown(sender)
        HoldKey(Int32(key), down ? 1 : 0)
        return down
    }

    /// F1-F5, F6-F10 with SHIFT
    private func functionKey(_ n: Int32, _ sender: Any) {
        if holdMatrixKey(X07_KEY_F1 + Int(n) - 1, sender) {
            emul.sendFuncKey(emul.isShiftPressed() != 0 ? n + 6 : n)
        }
    }

    /// A key that types `typed` (`code` by default) when it is pressed, and
    /// repeats it while it is held
    private func charKey(_ code: Int32, typing typed: Int32? = nil, _ sender: Any) {
        let down = isDown(sender)
        emul.holdKey(code, down: down)
        let key = sender as AnyObject
        if down {
            let c = typed ?? code
            emul.sendKey(c)
            emul.startKeyRepeat(key) { [weak emul] in emul?.sendKey(c) }
        } else {
            emul.stopKeyRepeat(key)
        }
    }

    private func sendArrow(_ keyCode: UInt16, sender: Any) {
        guard let button = sender as? NSUpDownButton else { return }
        if button.isDown {
            emul.keyDownFromCode(keyCode)
            emul.startKeyRepeat(button) { [weak emul] in emul?.keyDownFromCode(keyCode) }
        } else {
            emul.keyUpFromCode(keyCode)
            emul.stopKeyRepeat(button)
        }
    }
}
