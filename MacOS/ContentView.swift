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

    @IBAction func onBtnPushed(_ sender: Any) {
        emul.onPressed()
    }

    @IBAction func offBtnPushed(_ sender: Any) {
        emul.offPressed()
    }

    @IBAction func shiftBtnPushed(_ sender: Any) {
        if let button = sender as? NSUpDownButton {
            emul.setShiftState(button.isDown ? 1 : 0)
        }
    }

    @IBAction func f1BtnPushed(_ sender: Any) {
        emul.sendFuncKey(emul.isShiftPressed() != 0 ? 7 : 1)
    }

    @IBAction func f2BtnPushed(_ sender: Any) {
        emul.sendFuncKey(emul.isShiftPressed() != 0 ? 8 : 2)
    }

    @IBAction func f3BtnPushed(_ sender: Any) {
        emul.sendFuncKey(emul.isShiftPressed() != 0 ? 9 : 3)
    }

    @IBAction func f4BtnPushed(_ sender: Any) {
        emul.sendFuncKey(emul.isShiftPressed() != 0 ? 10 : 4)
    }

    @IBAction func f5BtnPushed(_ sender: Any) {
        emul.sendFuncKey(emul.isShiftPressed() != 0 ? 11 : 5)
    }

    @IBAction func f6BtnPushed(_ sender: Any) {
        if let button = sender as? NSUpDownButton {
            StrigKey(button.isDown ? 1 : 0)
        }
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
        GrphMode()
    }

    @IBAction func insButtonPushed(_ sender: Any) {
        emul.sendKey(18)
    }

    @IBAction func delButtonPushed(_ sender: Any) {
        emul.sendKey(22)
    }

    @IBAction func homeClrButtonPushed(_ sender: Any) {
        emul.sendKey(emul.isShiftPressed() != 0 ? 12 : 11)
    }

    @IBAction func otherButtonPushed(_ sender: Any) {
        if let button = sender as? NSButton, button.tag != 0 {
            emul.sendKey(Int32(button.tag))
        }
    }

    // MARK: - Helpers

    private func sendArrow(_ keyCode: UInt16, sender: Any) {
        guard let button = sender as? NSUpDownButton else { return }
        if button.isDown {
            emul.keyDownFromCode(keyCode)
        } else {
            emul.keyUpFromCode(keyCode)
        }
    }
}
