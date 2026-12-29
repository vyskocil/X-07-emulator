//
//  Emul.swift
//  X-07
//
//  Created by Vladimir Vyskocil on 12/02/11.
//

import Foundation
#if os(iOS)
import UIKit
#else
import Cocoa
#endif

// MARK: - Global state shared with the C emulator core
//
// The emulator core (EmulC.c) drives the UI through plain C function pointers,
// which cannot capture Swift context. The callbacks below therefore reach the
// running emulator through this global reference instead of `self`.
private var gEmul: Emul?

// InitX07() keeps the path pointer (`rscPath`) and dereferences it long after
// the call returns, so the backing storage must live for the whole app run —
// mirroring the original file-scope static buffer.
private var gResourcePath: UnsafeMutablePointer<CChar>?

// The Swift wrapper methods below share their names with these C core
// functions. Bind the C ones here at file scope — where the instance methods
// are not visible — so the wrappers can call through without the name clashing.
private let cLoadCasFile = loadCasFile
private let cSaveCasFile = saveCasFile
private let cLoadBinFile = loadBinFile
private let cInsertTape = insertTape
private let cRewindTape = rewindTape
private let cEjectTape = ejectTape

// MARK: - Emul

@objc(Emul)
final class Emul: NSObject {

    @IBOutlet private(set) weak var lcd: LcdView!
#if !os(iOS)
    @IBOutlet private(set) weak var x720Screen: X720View!
    @IBOutlet private(set) var x720Window: NSWindow!
#endif

    /// X-07 codes of the keys held down. Changed on the main thread, read
    /// by the emulation thread (Test Key, Test Chr): guarded by a lock.
    private var heldKeys = Set<Int32>()
    private let heldKeysLock = NSLock()

    fileprivate func isKeyHeld(_ code: Int32) -> Bool {
        heldKeysLock.lock()
        defer { heldKeysLock.unlock() }
        return heldKeys.contains(code)
    }

    /// Inserts (`held`) or removes a key, returns false if it was already
    /// in that state
    @discardableResult
    private func setKeyHeld(_ code: Int32, _ held: Bool) -> Bool {
        heldKeysLock.lock()
        defer { heldKeysLock.unlock() }
        return held ? heldKeys.insert(code).inserted : heldKeys.remove(code) != nil
    }
    fileprivate let wavePlayer = SquareWavePlayer()

    override init() {
        super.init()
        gEmul = self

        setPsetCallback(psetCallback)
        setPresetCallback(presetCallback)
        setPointCallback(pointCallback)
        setScrollExetCallback(scrollExetCallback)
        setLcdOnCallback(lcdOnCallback)
        setLcdOffCallback(lcdOffCallback)
        setUpdateLcdCallback(updateLcdCallback)
        setLineClearCallback(lineClearCallback)
        setLineCallback(lineCallback)
        setCircleCallback(circleCallback)
        setDrawByteCallback(drawByteCallback)
        setTestKeyCallback(testKeyCallback)

        setPlaySoundCallback(playSoundCallback)
        setStopSoundCallback(stopSoundCallback)
        setPlayClicCallback(playClicCallback)
        setOpenX720WindowCallback(openX720WindowCallback)
        setRefreshX720ScreenCallback(refreshX720ScreenCallback)
        setOutZ80Callback(outZ80Callback, nil)

        let bundlePath = Bundle.main.bundlePath
#if os(iOS)
        let resourcePath = bundlePath
#else
        let resourcePath = bundlePath + "/Contents/Resources"
#endif
        gResourcePath = strdup(resourcePath)
        Emul.resourcePath = resourcePath
        UserDefaults.standard.register(defaults: [Emul.ramChipKey: true,
                                                  Emul.cardKey: X07_CARD_NONE,
                                                  Emul.volumeKey: Float(1),
                                                  Emul.x720SnowKey: false,
                                                  Emul.basicExtensionKey: true])
        wavePlayer.volume = UserDefaults.standard.float(forKey: Emul.volumeKey)
        setX720Snow(Emul.x720SnowSetting ? 1 : 0)
        setSdRomEnabled(Emul.basicExtensionSetting ? 1 : 0)
#if os(iOS)
        // The ROMs of the cards are those copied into the Documents folder
        setCardRomPath(Emul.documentsPath)
        // LOAD"SD:NAME", SAVE"SD:NAME" and @DIR use the same folder
        setSdFolder(Emul.documentsPath)
#else
        UserDefaults.standard.register(defaults: [Emul.x720InterfaceKey: true])
        setX720Enabled(Emul.x720InterfaceSetting ? 1 : 0)
        setSdFolder(Emul.sdFolderSetting)
#endif
        // A ROM card whose ROM is gone is no longer in the slot
        if !Emul.isCardAvailable(Emul.cardSetting) {
            UserDefaults.standard.set(X07_CARD_NONE, forKey: Emul.cardKey)
        }
        setMemoryConfig(Emul.ramChipSetting ? 1 : 0, Emul.cardSetting)
        InitX07(gResourcePath)
    }

    /// Folder of the ROMs
    private(set) static var resourcePath = ""

    // MARK: - Sound volume

    /// Preference key of the volume, saved in the app's standard defaults
    static let volumeKey = "SoundVolume"

    /// Volume of the buzzer, from 0 (silent) to 1, kept between launches
    @objc var volume: Float {
        get { wavePlayer.volume }
        set {
            wavePlayer.volume = newValue
            UserDefaults.standard.set(wavePlayer.volume, forKey: Emul.volumeKey)
        }
    }

    /// Plays a short beep, to hear the volume being set
    @objc func playVolumeSample() {
        wavePlayer.playFrequency(880, forDuration: 0.1)
    }

    // MARK: - Memory: internal RAM chip and cards

    /// Preference keys, saved in the app's standard defaults
    static let ramChipKey = "RamChip8K"
    static let cardKey = "Card"

    /// Whether the user wants the internal 8 KB RAM chip installed
    @objc static var ramChipSetting: Bool {
        UserDefaults.standard.bool(forKey: ramChipKey)
    }

    /// The card the user wants in the slot (X07_CARD_...)
    @objc static var cardSetting: Int32 {
        Int32(UserDefaults.standard.integer(forKey: cardKey))
    }

    /// Installs or removes the internal RAM chip, saves the choice and
    /// resets the X-07: the ROM cold start clears the program in memory.
    @objc func setRamChip(_ installed: Bool) {
        UserDefaults.standard.set(installed, forKey: Emul.ramChipKey)
        ReconfigureRamChip(installed ? 1 : 0)
    }

    /// Inserts a card (X07_CARD_NONE removes it) and saves the choice: the
    /// X-07 switches off, the card is in place when it is switched on again.
    @objc func setCard(_ card: Int32) {
        UserDefaults.standard.set(Int(card), forKey: Emul.cardKey)
        ChangeCard(card)
    }

    /// File of the ROM of a ROM card, nil for a RAM card
    static func romFileName(ofCard card: Int32) -> String? {
        switch Int(card) {
        case X07_CARD_XP140: return "XP140.bin"
        case X07_CARD_XP150: return "XP150.bin"
        default: return nil
        }
    }

    /// The ROM files the emulator knows: they are not programs to load
    static let romFileNames: Set<String> = ["x07.bin", "x720.bin", "x720cg.bin", "x720sd.bin",
                                            "xp140.bin", "xp150.bin"]

    /// Whether a card can be used: the ROM of a ROM card must be present,
    /// on iOS in the Documents folder
    @objc static func isCardAvailable(_ card: Int32) -> Bool {
        guard let rom = romFileName(ofCard: card) else { return true }
#if os(iOS)
        let folder = documentsPath
#else
        let folder = resourcePath
#endif
        return FileManager.default.fileExists(atPath: folder + "/" + rom)
    }

#if os(iOS)
    /// Documents folder of the app, which the Files app shows
    static var documentsPath: String {
        FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].path
    }
#endif

#if !os(iOS)
    // MARK: - SD card

    /// Preference key, saved in the app's standard defaults
    static let sdFolderKey = "SDFolder"

    /// The folder whose .cas files LOAD"SD:NAME", SAVE"SD:NAME" and @DIR
    /// use, nil for no SD card
    static var sdFolderSetting: String? {
        UserDefaults.standard.string(forKey: sdFolderKey)
    }

    /// Chooses the folder of the SD card (nil removes the card) and saves
    /// the choice: the next command uses it, without a reset
    func setSDFolder(_ path: String?) {
        UserDefaults.standard.set(path, forKey: Emul.sdFolderKey)
        setSdFolder(path)
    }

    // MARK: - X-720 TV interface

    /// Preference key, saved in the app's standard defaults
    static let x720InterfaceKey = "X720Interface"

    /// Whether the user wants the X-720 interface plugged in
    @objc static var x720InterfaceSetting: Bool {
        UserDefaults.standard.bool(forKey: x720InterfaceKey)
    }

    /// Plugs or unplugs the X-720 interface, saves the choice and resets
    /// the X-07: the ROM cold start clears the program in memory.
    @objc func setX720Interface(_ enabled: Bool) {
        UserDefaults.standard.set(enabled, forKey: Emul.x720InterfaceKey)
        if !enabled {
            // Once enabled, the X-720 ROM opens its window again at reset
            x720Window?.orderOut(nil)
        }
        ReconfigureX07(enabled ? 1 : 0)
    }
#endif

    // MARK: - BASIC extension ROM

    /// Preference key of the ROM that adds LOAD, SAVE"SD:NAME" and @DIR, on by
    /// default
    static let basicExtensionKey = "BasicExtension"

    /// Whether the user wants the BASIC extension ROM
    static var basicExtensionSetting: Bool {
        UserDefaults.standard.bool(forKey: basicExtensionKey)
    }

    /// Adds or removes the BASIC extension ROM, saves the choice and resets
    /// the X-07: the ROM cold start clears the program in memory.
    func setBasicExtension(_ enabled: Bool) {
        UserDefaults.standard.set(enabled, forKey: Emul.basicExtensionKey)
        ReconfigureSdRom(enabled ? 1 : 0)
    }

    // MARK: - X-720 snow

    /// Preference key of the snow of the X-720, off by default
    static let x720SnowKey = "X720Snow"

    /// Whether the X-720 shows the snow of the CPU accesses to its VRAM
    @objc static var x720SnowSetting: Bool {
        UserDefaults.standard.bool(forKey: x720SnowKey)
    }

    /// Shows or hides the snow, and saves the choice
    @objc func setX720SnowEnabled(_ enabled: Bool) {
        UserDefaults.standard.set(enabled, forKey: Emul.x720SnowKey)
        setX720Snow(enabled ? 1 : 0)
    }

    // MARK: - Emulation lifecycle

    @objc func start() {
        Thread.detachNewThread { [weak self] in
#if !os(iOS)
            self?.captureKeyEvents()
#endif
            RunX07()
        }
    }

    // MARK: - Key handling

#if !os(iOS)

    private func decodeKey(_ keyCode: UInt16, chars: String, isDown: Bool) -> Int32 {
        let keyMode = State().pointee.T6834.keyMode
        let down: Int32 = isDown ? 1 : 0
        var c: Int32 = -1

        switch Int32(keyCode) {
        case leftArrowKeyCode:
            c = leftArrowX07Code
            StickKey(c, down)
        case rightArrowKeyCode:
            c = rightArrowX07Code
            StickKey(c, down)
        case upArrowKeyCode:
            c = upArrowX07Code
            StickKey(c, down)
        case downArrowKeyCode:
            c = downArrowX07Code
            StickKey(c, down)
        case backspaceKeyCode:
            c = 8
        case spaceKeyCode:
            Strig1Key(down)
            c = 32
        case circKeyCode:
            c = 94
            if keyMode == 2 { c = keyTblGraph[Int(c)] }
        default:
            if chars.count == 1, let byte = chars.utf8.first {
                var ch = Int32(byte)
                if ch >= 97 && ch <= 122 {        // a-z -> A-Z
                    ch += (65 - 97)
                } else if ch >= 65 && ch <= 90 {  // A-Z -> a-z
                    ch += (97 - 65)
                }
                if keyMode == 2 { ch = keyTblGraph[Int(ch)] }
                c = ch
            }
        }
        return c
    }

    private func keyCode(from event: NSEvent, pushed: Bool) -> Int32 {
        decodeKey(event.keyCode, chars: event.characters ?? "", isDown: pushed)
    }

    @objc func keyUp(_ event: NSEvent) {
        let c = keyCode(from: event, pushed: false)
        setKeyHeld(c, false)
    }

    @objc func keyDown(_ event: NSEvent) {
        let repeatKeys = State().pointee.T6834.repeatKeys
        let c = keyCode(from: event, pushed: true)
        if c >= 0 && (setKeyHeld(c, true) || repeatKeys != 0) {
            KeyPressed(c)
        }
    }

    @objc func keyDownFromCode(_ keyCode: UInt16) {
        let c = decodeKey(keyCode, chars: "", isDown: true)
        if c >= 0 {
            setKeyHeld(c, true)
            KeyPressed(c)
        }
    }

    @objc func keyUpFromCode(_ keyCode: UInt16) {
        let c = decodeKey(keyCode, chars: "", isDown: false)
        if c >= 0 { setKeyHeld(c, false) }
    }

    private func captureKeyEvents() {
        NSEvent.addLocalMonitorForEvents(matching: [.flagsChanged, .keyDown, .keyUp]) { [weak self] event in
            if event.type == .flagsChanged {
                // Shift key (left = 56, right = 60)
                if event.keyCode == 56 || event.keyCode == 60 {
                    let shift: Int32 = event.modifierFlags.contains(.shift) ? 1 : 0
                    ShiftState(shift)
                    HoldKey(Int32(X07_KEY_SHIFT), shift)
                }
                // Control key (left = 59, right = 62)
                if event.keyCode == 59 || event.keyCode == 62 {
                    HoldKey(Int32(X07_KEY_CTRL), event.modifierFlags.contains(.control) ? 1 : 0)
                }
                return event
            }

            // Route key events to the emulator when the X720 window is in front:
            // unlike the main ContentView, it has no responder feeding
            // -keyDown:/-keyUp:, so without this the keyboard would be dead there.
            // Consume the event (return nil) to avoid the system alert beep.
            guard let self = self else { return event }
            if self.x720Window?.isKeyWindow == true {
                if event.type == .keyDown {
                    self.keyDown(event)
                } else if event.type == .keyUp {
                    self.keyUp(event)
                }
                return nil
            }
            return event
        }
    }

#else

    @objc func keyUp(_ event: UIEvent) {}
    @objc func keyDown(_ event: UIEvent) {}

#endif

    // MARK: - Buttons / actions

    /// ON switches the X-07 on with the long beep of OFF, even when the key
    /// click is off (CONSOLE,,,0); while it is on, ON is BREAK and clicks
    @objc func onPressed() {
        if isX07Off() != 0 {
            playLongClic()
            // The emulator core lights the LCD up when the X-07 is on again
            ResumeFromSleep()
            return
        }
        if State().pointee.T6834.clickOn != 0 { playClicCallback() }
        if let lcd = lcd, lcd.lcdOn != 0 {
            SystemCmd(0x05)
        } else {
            ResumeFromSleep()
        }
    }

    /// OFF switches the X-07 off with a long beep, silent when the key click
    /// is off (CONSOLE,,,0); it does nothing while the X-07 is off
    @objc func offPressed() {
        guard isX07Off() == 0 else { return }
        if State().pointee.T6834.clickOn != 0 { playLongClic() }
        SystemCmd(0x04)
    }

    @objc func sendKey(_ keyCode: Int32) {
        KeyPressed(keyCode)
    }

    /// Types a character of the on-screen keyboard: in the GRPH mode of the
    /// X-07 it becomes its graphic character
    @objc func typeKey(_ code: Int32) {
        var c = code
        if State().pointee.T6834.keyMode == 2, c >= 0, Int(c) < keyTblGraph.count {
            c = keyTblGraph[Int(c)]
        }
        KeyPressed(c)
    }

    /// A key of the on-screen keyboard that types `code` (its character
    /// without SHIFT and CTRL) is pressed or released: the Test Key command
    /// sees it held until it is released. SPACE is also STRIG1.
    @objc func holdKey(_ code: Int32, down: Bool) {
        setKeyHeld(code, down)
        if code == 32 { Strig1Key(down ? 1 : 0) }
    }

    // MARK: - Auto repeat of the on-screen keys

    private var repeatTimer: Timer?
    private weak var repeatingKey: AnyObject?

    /// While the on-screen `key` is held, `type` types its character again,
    /// as the X-07 repeats a held key when its auto repeat is on: after
    /// 0.5 s, then every 0.1 s. A key pressed after it takes its place.
    func startKeyRepeat(_ key: AnyObject, _ type: @escaping () -> Void) {
        repeatTimer?.invalidate()
        let timer = Timer(fire: Date(timeIntervalSinceNow: 0.5), interval: 0.1,
                          repeats: true) { _ in
            if State().pointee.T6834.repeatKeys != 0 { type() }
        }
        RunLoop.main.add(timer, forMode: .common)
        repeatTimer = timer
        repeatingKey = key
    }

    /// The on-screen `key` is released: it stops repeating
    @objc func stopKeyRepeat(_ key: AnyObject) {
        guard repeatingKey === key else { return }
        repeatTimer?.invalidate()
        repeatTimer = nil
        repeatingKey = nil
    }

    /// Whether the X-07 is in its GRPH key mode
    @objc var isGraphMode: Bool {
        State().pointee.T6834.keyMode == 2
    }

    @objc func sendFuncKey(_ n: Int32) {
        SendFuncKey(n)
    }

    @objc func isShiftPressed() -> Int32 {
        Int32(State().pointee.T6834.shift)
    }

    @objc func setShiftState(_ state: Int32) {
        ShiftState(state)
    }

    /// Resets the X-07: it restarts from the entry point of its ROM
    @objc func reset() {
        RestartX07()
    }

    // MARK: - RAM & file I/O

    @objc func dumpRam() -> Data {
        Data(bytes: Memory() + Int(kNSC800RamStart),
             count: Int(kNSC800RamEnd - kNSC800RamStart + 1))
    }

    @objc func restoreRam(_ data: Data) {
        HaltX07()
        data.withUnsafeBytes { bytes in
            RestoreRam(bytes.bindMemory(to: UInt8.self).baseAddress, bytes.count)
        }
        SoftResetX07()
        clearLcd()
        ResumeX07()
    }

    @objc func loadCasFile(_ filename: String) {
        print("Load CAS file: \(filename)")
        filename.withCString { cLoadCasFile($0) }
    }

    @objc func saveCasFile(_ filename: String) {
        print("Save BASIC to CAS file: \(filename)")
        filename.withCString { cSaveCasFile($0) }
    }

    @objc func loadBinFile(_ filename: String) {
        print("Load bin file: \(filename)")
        filename.withCString { cLoadBinFile($0) }
    }

    // MARK: - Cassette (K7)

    /// Inserts a .cas file in the emulated tape recorder. With `forWriting`
    /// a blank tape is created (an existing file is overwritten) for
    /// SAVE/CSAVE, otherwise the tape is read by LOAD/CLOAD from its start.
    @objc func insertTape(_ filename: String, forWriting: Bool) -> Bool {
        filename.withCString { cInsertTape($0, forWriting ? 1 : 0) } == 0
    }

    /// Rewinds the tape; a recorded tape is then played back.
    @objc func rewindTape() {
        cRewindTape()
    }

    @objc func ejectTape() {
        cEjectTape()
    }
}

// MARK: - Emulator-core callbacks (plain C function pointers)
//
// These are file-private free functions so they carry no captured context and
// can be handed to the C core as `@convention(c)` pointers. They reach the LCD
// and audio through the `gEmul` global.

private func psetCallback(_ x: Int32, _ y: Int32) {
    guard let lcd = gEmul?.lcd else { return }
    if x >= 0, y >= 0, x < LCD_PIXELS_WIDTH, y < LCD_PIXELS_HEIGHT {
        lcd.pixels[Int(x) + Int(y) * Int(LCD_PIXELS_WIDTH)] = 1
    }
}

private func presetCallback(_ x: Int32, _ y: Int32) {
    guard let lcd = gEmul?.lcd else { return }
    if x >= 0, y >= 0, x < LCD_PIXELS_WIDTH, y < LCD_PIXELS_HEIGHT {
        lcd.pixels[Int(x) + Int(y) * Int(LCD_PIXELS_WIDTH)] = 0
    }
}

private func pointCallback(_ x: Int32, _ y: Int32) -> Int32 {
    guard let lcd = gEmul?.lcd else { return 0xFF }
    if x >= 0, y >= 0, x < LCD_PIXELS_WIDTH, y < LCD_PIXELS_HEIGHT {
        return lcd.pixels[Int(x) + Int(y) * Int(LCD_PIXELS_WIDTH)] != 0 ? 0xFF : 0x00
    }
    return 0xFF
}

private func lineCallback(_ x1: Int32, _ y1: Int32, _ x2: Int32, _ y2: Int32, _ c: Int32) {
    var x1 = x1, y1 = y1, x2 = x2, y2 = y2
    let m = abs(x2 - x1)
    let n = abs(y2 - y1)
    if m > n {
        if x2 < x1 { swap(&x1, &x2); swap(&y1, &y2) }
        if y2 > y1 {
            for i in 0...m { psetCallback(x1 + i, y1 + n * i / m) }
        } else {
            for i in 0...m { psetCallback(x1 + i, y1 - n * i / m) }
        }
    } else {
        if y2 < y1 { swap(&x1, &x2); swap(&y1, &y2) }
        if x2 > x1 {
            for i in 0...n { psetCallback(x1 + m * i / n, y1 + i) }
        } else {
            for i in 0...n { psetCallback(x1 - m * i / n, y1 + i) }
        }
    }
}

private func circleCallback(_ x: Int32, _ y: Int32, _ r: Int32) {
    let xlim = (Double(r * r) / 2).squareRoot()
    var cy = r
    var cx: Int32 = 0
    while Double(cx) <= xlim {
        let d1 = Double(cx * cx + cy * cy - r * r)
        let d2 = Double(cx * cx + (cy - 1) * (cy - 1) - r * r)
        if abs(d1) > abs(d2) { cy -= 1 }
        psetCallback(cx + x, cy + y)
        psetCallback(cx + x, -cy + y)
        psetCallback(-cx + x, cy + y)
        psetCallback(-cx + x, -cy + y)
        psetCallback(cy + x, cx + y)
        psetCallback(cy + x, -cx + y)
        psetCallback(-cy + x, cx + y)
        psetCallback(-cy + x, -cx + y)
        cx += 1
    }
}

private func lineClearCallback(_ n: Int32) {
    let d = Int(n) * 8
    let f = d + 8
    for j in d..<f {
        for i in 0..<Int(LCD_PIXELS_WIDTH) {
            presetCallback(Int32(i), Int32(j))
        }
    }
}

// Draw a byte b (8 px horizontal line) at column c (x=8*c) and line y
private func drawByteCallback(_ c: Int32, _ y: Int32, _ b: UInt8) {
    var b = b
    let x = Int(c) << 3
    for i in 0..<8 {
        if b & 0x80 != 0 {
            psetCallback(Int32(x + i), y)
        } else {
            presetCallback(Int32(x + i), y)
        }
        b <<= 1
    }
}

private func clearLcd() {
    for j in 0..<Int(LCD_PIXELS_HEIGHT) {
        for i in 0..<Int(LCD_PIXELS_WIDTH) {
            presetCallback(Int32(i), Int32(j))
        }
    }
}

private func updateLcdCallback() {
    DispatchQueue.main.async {
        guard let lcd = gEmul?.lcd else { return }
#if os(iOS)
        lcd.setNeedsDisplay()
#else
        lcd.needsDisplay = true
#endif
    }
}

private func lcdOnCallback() {
    gEmul?.lcd?.lcdOn = 1
    updateLcdCallback()
}

private func lcdOffCallback() {
    gEmul?.lcd?.lcdOn = 0
    updateLcdCallback()
}

private func scrollExetCallback(_ l1: Int32, _ l2: Int32) {
    guard let lcd = gEmul?.lcd, l1 >= 0, l1 < 4, l2 >= 0, l2 < 4, l1 <= l2 else { return }
    let w = Int(LCD_PIXELS_WIDTH)
    for y in (Int(l1) * 8)..<(Int(l2) * 8) {
        for x in 0..<w {
            lcd.pixels[x + y * w] = lcd.pixels[x + (y + 8) * w]
        }
    }
    lineClearCallback(l2)
    updateLcdCallback()
}

private func testKeyCallback(_ code: Int32) -> Int32 {
    (gEmul?.isKeyHeld(code) ?? false) ? 1 : 0
}

private func playSoundCallback(_ freq: Int32) {
    gEmul?.wavePlayer.playFrequency(Double(freq))
}

private func stopSoundCallback() {
    gEmul?.wavePlayer.stop()
}

private func playClicCallback() {
    gEmul?.wavePlayer.playFrequency(1200, forDuration: 0.01)
}

private func playLongClic() {
    gEmul?.wavePlayer.playFrequency(1200, forDuration: 0.06)
}

#if os(iOS)

// On iOS the screen of the X-720 is on the TV the iPhone is connected to

private func openX720WindowCallback() {
    DispatchQueue.main.async {
        guard let screen = X720ScreenView.current else { return }
        screen.setRedrawAll()
        screen.refresh()
    }
}

private func refreshX720ScreenCallback(_ addr: UInt16) {
    DispatchQueue.main.async {
        guard let screen = X720ScreenView.current else { return }
        if addr != 0 {
            screen.setAddrDirty(addr)
        } else {
            screen.setRedrawAll()
        }
        screen.refresh()
    }
}

#else

private func openX720WindowCallback() {
    DispatchQueue.main.async {
        guard let emul = gEmul else { return }
        emul.x720Screen?.setState(State())
        emul.x720Window?.makeKeyAndOrderFront(nil)
    }
}

private func refreshX720ScreenCallback(_ addr: UInt16) {
    DispatchQueue.main.async {
        guard let screen = gEmul?.x720Screen else { return }
        if addr != 0 {
            screen.setAddrDirty(addr)
        } else {
            screen.setRedrawAll()
        }
        screen.needsDisplay = true
    }
}

#endif

private func outZ80Callback(_ port: UInt16,
                            _ value: UInt8,
                            _ debugStr: UnsafeMutablePointer<CChar>?,
                            _ data: UnsafeMutableRawPointer?) {
    if let s = debugStr, strlen(s) > 0 {
        NSLog("%@", String(cString: s))
    }
}

// MARK: - Graph-mode key translation table
//
// Maps an ASCII code to the X-07 graphic-mode character when keyMode == 2.

private let keyTblGraph: [Int32] = [
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x0d,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x20,0x00,0x00,0x00, 0x0c,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x9c,0xf0,0x9a,0x80,
    0x8a,0xe9,0x90,0x91, 0x92,0x93,0xec,0xe0, 0xf2,0xf1,0x81,0x82, 0x00,0x00,0x00,0x83,
    0xe7,0x88,0xed,0xe4, 0xef,0x99,0xfd,0x9d, 0xfe,0xf9,0xe5,0x9b, 0xf4,0xf5,0x89,0x9e,
    0xf7,0x8b,0xf6,0x9f, 0x97,0x94,0x95,0xfb, 0x98,0x96,0xe1,0x84, 0x00,0x85,0xfc,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x81,0x82, 0x9c,0xf0,0x9a,0x80,
    0xe7,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x84, 0x00,0x85,0xfc,0x00,
    0x00,0x00,0x83,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,
]
