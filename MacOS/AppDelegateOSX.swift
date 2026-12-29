//
//  AppDelegateOSX.swift
//  X-07
//
//  Created by Vladimir Vyskocil on 12/02/11.
//

import Cocoa
import UniformTypeIdentifiers

@objc(AppDelegateOSX)
final class AppDelegateOSX: NSObject, NSApplicationDelegate, NSMenuItemValidation {

    @IBOutlet weak var window: NSWindow!
    @IBOutlet var emulator: Emul!

    private var fileName = "basic.cas"

    func applicationDidFinishLaunching(_ notification: Notification) {
        // Serialize all view drawing on the main thread. Concurrent view drawing
        // lets AppKit touch the (non thread-safe on Intel) ColorSync transform
        // cache from several threads at once, which crashes on Intel Macs
        // (CGColorTransformBaseCacheAcquire/Release).
        window.allowsConcurrentViewDrawing = false
        fileName = "basic.cas"
        installTapeMenu()
        installSetupMenu()
        emulator.start()
    }

    @objc func openDocument(_ sender: NSMenuItem) {
        let panel = NSOpenPanel()
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowsMultipleSelection = false
        // Allow only .dump, .cas and .bin files
        panel.allowedContentTypes = ["dump", "cas", "bin"].compactMap {
            UTType(filenameExtension: $0)
        }
        panel.prompt = "Ouvrir"

        panel.beginSheetModal(for: window) { [weak self] result in
            guard result == .OK, let self, let url = panel.url else { return }

            switch url.pathExtension.lowercased() {
            case "dump":
                // Load a RAM dump
                do {
                    let data = try Data(contentsOf: url)
                    self.emulator.restoreRam(data)
                } catch {
                    self.presentError(title: "Échec de l'ouverture",
                                      message: error.localizedDescription)
                }
            case "cas":
                // Load a cas file
                self.fileName = url.path
                self.emulator.loadCasFile(self.fileName)
            case "bin":
                // Load a bin file
                self.fileName = url.path
                self.emulator.loadBinFile(self.fileName)
            default:
                break
            }
        }
    }

    @objc func saveDocumentAs(_ sender: NSMenuItem) {
        let panel = NSSavePanel()
        panel.canCreateDirectories = true
        panel.showsTagField = true
        panel.allowsOtherFileTypes = false
        if let casType = UTType(filenameExtension: "cas") {
            panel.allowedContentTypes = [casType]
        }
        panel.nameFieldStringValue = (fileName as NSString)
            .lastPathComponent
            .deletingPathExtensionAppending("cas")

        panel.beginSheetModal(for: window) { [weak self] result in
            guard result == .OK, let self, let url = panel.url else { return }
            self.emulator.saveCasFile(url.path)
        }
    }

    /// Asks before resetting the X-07, which restarts from its ROM
    @IBAction func resetX07(_ sender: NSMenuItem) {
        let alert = NSAlert()
        alert.messageText = "Reset the X-07?"
        alert.informativeText = "The X-07 restarts from its ROM: the BASIC program in memory is erased."
        alert.alertStyle = .warning
        let reset = alert.addButton(withTitle: "Reset")
        reset.hasDestructiveAction = true
        alert.addButton(withTitle: "Cancel")
        alert.beginSheetModal(for: window) { [weak self] response in
            if response == .alertFirstButtonReturn {
                self?.emulator.reset()
            }
        }
    }

    @IBAction func dumpRamAs(_ sender: NSMenuItem) {
        let panel = NSSavePanel()
        panel.canCreateDirectories = true
        panel.showsTagField = true
        panel.allowsOtherFileTypes = false
        if let dumpType = UTType(filenameExtension: "dump") {
            panel.allowedContentTypes = [dumpType]
        }
        panel.nameFieldStringValue = "ram.dump" // Default file name

        panel.beginSheetModal(for: window) { [weak self] result in
            guard result == .OK, let self, let url = panel.url else { return }

            do {
                try self.emulator.dumpRam().write(to: url, options: .atomic)
            } catch {
                self.presentError(title: "Échec de la sauvegarde",
                                  message: error.localizedDescription)
            }
        }
    }

    // MARK: - Cassette (K7)

    /// File of the tape in the emulated recorder, nil when there is none.
    private var tapeURL: URL?
    private var tapeIsBlank = false

    private func installTapeMenu() {
        let menu = NSMenu(title: "Tape")
        menu.addItem(withTitle: "Insert Tape…",
                     action: #selector(insertTape(_:)), keyEquivalent: "t")
        let blankItem = menu.addItem(withTitle: "Insert Blank Tape…",
                                     action: #selector(insertBlankTape(_:)), keyEquivalent: "t")
        blankItem.keyEquivalentModifierMask = [.command, .shift]
        menu.addItem(.separator())
        menu.addItem(withTitle: "Rewind Tape",
                     action: #selector(rewindTape(_:)), keyEquivalent: "")
        menu.addItem(withTitle: "Eject Tape",
                     action: #selector(ejectTape(_:)), keyEquivalent: "e")
        menu.items.forEach { $0.target = self }

        let tapeItem = NSMenuItem(title: "Tape", action: nil, keyEquivalent: "")
        tapeItem.submenu = menu
        // Put the Tape menu right after the File menu
        let mainMenu = NSApp.mainMenu
        let index = mainMenu?.items.firstIndex { $0.submenu?.title == "File" }
        mainMenu?.insertItem(tapeItem, at: (index ?? 0) + 1)
    }

    /// A tape to read with LOAD"CASI:name" or CLOAD"name"
    @objc func insertTape(_ sender: NSMenuItem) {
        let panel = NSOpenPanel()
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowsMultipleSelection = false
        if let casType = UTType(filenameExtension: "cas") {
            panel.allowedContentTypes = [casType]
        }
        panel.prompt = "Insert"

        panel.beginSheetModal(for: window) { [weak self] result in
            guard result == .OK, let self, let url = panel.url else { return }
            self.mountTape(url, forWriting: false)
        }
    }

    /// A blank tape to write with SAVE"CASO:name" or CSAVE"name"
    @objc func insertBlankTape(_ sender: NSMenuItem) {
        let panel = NSSavePanel()
        panel.canCreateDirectories = true
        panel.allowsOtherFileTypes = false
        if let casType = UTType(filenameExtension: "cas") {
            panel.allowedContentTypes = [casType]
        }
        panel.nameFieldStringValue = "tape.cas"
        panel.prompt = "Insert"

        panel.beginSheetModal(for: window) { [weak self] result in
            guard result == .OK, let self, let url = panel.url else { return }
            self.mountTape(url, forWriting: true)
        }
    }

    /// A recorded tape is played back once rewound
    @objc func rewindTape(_ sender: NSMenuItem) {
        emulator.rewindTape()
        tapeIsBlank = false
        updateTapeStatus()
    }

    @objc func ejectTape(_ sender: NSMenuItem) {
        emulator.ejectTape()
        tapeURL = nil
        updateTapeStatus()
    }

    private func mountTape(_ url: URL, forWriting: Bool) {
        if emulator.insertTape(url.path, forWriting: forWriting) {
            tapeURL = url
            tapeIsBlank = forWriting
        } else {
            emulator.ejectTape()
            tapeURL = nil
            presentError(title: "Unable to insert the tape",
                         message: "\(url.lastPathComponent) can't be opened.")
        }
        updateTapeStatus()
    }

    private func updateTapeStatus() {
        if let tapeURL {
            let mode = tapeIsBlank ? "recording" : "playing"
            window.subtitle = "Tape: \(tapeURL.lastPathComponent) (\(mode))"
        } else {
            window.subtitle = ""
        }
    }

    // MARK: - Setup

    /// Cards of the Cards menu; the ROM cards only when their ROM is there
    private static let cards: [(card: Int, title: String)] = [
        (X07_CARD_XM100, "XM-100 4K bytes"),
        (X07_CARD_XM101, "XM-101 8K bytes"),
        (X07_CARD_XP140, "XP-140 Monitor Card 4K bytes"),
        (X07_CARD_XP150, "XP-150 Function Card"),
    ]

    private func installSetupMenu() {
        let menu = NSMenu(title: "Setup")
        menu.addItem(withTitle: "8K bytes chip",
                     action: #selector(toggleRamChip(_:)), keyEquivalent: "")
            .target = self

        let cardsMenu = NSMenu(title: "Cards")
        for (card, title) in Self.cards where Emul.isCardAvailable(Int32(card)) {
            let item = cardsMenu.addItem(withTitle: title,
                                         action: #selector(selectCard(_:)),
                                         keyEquivalent: "")
            item.target = self
            item.tag = card
        }
        let cardsItem = menu.addItem(withTitle: "Cards", action: nil, keyEquivalent: "")
        cardsItem.submenu = cardsMenu

        menu.addItem(.separator())
        menu.addItem(withTitle: "X-720 interface",
                     action: #selector(toggleX720Interface(_:)), keyEquivalent: "")
            .target = self
        menu.addItem(withTitle: "X-720 snow",
                     action: #selector(toggleX720Snow(_:)), keyEquivalent: "")
            .target = self

        menu.addItem(.separator())
        menu.addItem(withTitle: "SD card BASIC extension",
                     action: #selector(toggleBasicExtension(_:)), keyEquivalent: "")
            .target = self
        menu.addItem(withTitle: "SD Card Folder…",
                     action: #selector(chooseSDFolder(_:)), keyEquivalent: "")
            .target = self
        menu.addItem(withTitle: "Remove SD Card",
                     action: #selector(removeSDCard(_:)), keyEquivalent: "")
            .target = self

        let setupItem = NSMenuItem(title: "Setup", action: nil, keyEquivalent: "")
        setupItem.submenu = menu
        // Put the Setup menu right after the Tape menu
        let mainMenu = NSApp.mainMenu
        let index = mainMenu?.items.firstIndex { $0.submenu?.title == "Tape" }
        mainMenu?.insertItem(setupItem, at: (index ?? 0) + 1)
    }

    /// Installing or removing the internal RAM chip resets the X-07, so ask
    /// first
    @objc func toggleRamChip(_ sender: NSMenuItem) {
        let install = !Emul.ramChipSetting
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText = install ? "Install the 8K bytes RAM chip?"
                                    : "Remove the 8K bytes RAM chip?"
        alert.informativeText = "If you click OK, the X-07 will be reset to "
            + (install ? "install" : "remove")
            + " the internal 8K bytes RAM chip. The program in memory will be lost."
        alert.addButton(withTitle: "OK")
        alert.addButton(withTitle: "Cancel")

        alert.beginSheetModal(for: window) { [weak self] response in
            guard response == .alertFirstButtonReturn, let self else { return }
            self.emulator.setRamChip(install)
        }
    }

    /// Inserts the card of the menu item, or removes it if it is the card in
    /// the slot (there is only one slot): the X-07 switches off, the user
    /// switches it on again with ON
    @objc func selectCard(_ sender: NSMenuItem) {
        let card = Emul.cardSetting == Int32(sender.tag) ? Int32(X07_CARD_NONE)
                                                          : Int32(sender.tag)
        emulator.setCard(card)
    }

    /// Plugging or unplugging the X-720 TV interface resets the X-07,
    /// so ask first
    @objc func toggleX720Interface(_ sender: NSMenuItem) {
        let enable = !Emul.x720InterfaceSetting
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText = enable ? "Enable the X-720 interface?"
                                   : "Disable the X-720 interface?"
        alert.informativeText = "If you click OK, the X-07 will be reset to "
            + (enable ? "enable" : "disable")
            + " the X-720 TV interface. The program in memory will be lost."
        alert.addButton(withTitle: "OK")
        alert.addButton(withTitle: "Cancel")

        alert.beginSheetModal(for: window) { [weak self] response in
            guard response == .alertFirstButtonReturn, let self else { return }
            self.emulator.setX720Interface(enable)
        }
    }

    /// The snow of the CPU accesses to the VRAM of the X-720, as on the real
    /// interface (off by default)
    @objc func toggleX720Snow(_ sender: NSMenuItem) {
        emulator.setX720SnowEnabled(!Emul.x720SnowSetting)
    }

    /// Adding or removing the ROM of the SD card commands resets the X-07, so
    /// ask first
    @objc func toggleBasicExtension(_ sender: NSMenuItem) {
        let enable = !Emul.basicExtensionSetting
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText = enable ? "Enable the SD card BASIC extension?"
                                   : "Disable the SD card BASIC extension?"
        alert.informativeText = "If you click OK, the X-07 will be reset to "
            + (enable ? "add" : "remove")
            + " the ROM of LOAD\"SD:NAME\", SAVE\"SD:NAME\" and @DIR. The program in memory will be lost."
        alert.addButton(withTitle: "OK")
        alert.addButton(withTitle: "Cancel")

        alert.beginSheetModal(for: window) { [weak self] response in
            guard response == .alertFirstButtonReturn, let self else { return }
            self.emulator.setBasicExtension(enable)
        }
    }

    /// The folder that plays the SD card: LOAD"SD:NAME", SAVE"SD:NAME" and
    /// @DIR use its .cas files, and nothing else
    @objc func chooseSDFolder(_ sender: NSMenuItem) {
        let panel = NSOpenPanel()
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.canCreateDirectories = true
        panel.allowsMultipleSelection = false
        panel.message = "The X-07 reads the .cas files of this folder with LOAD\"SD:NAME\", writes them with SAVE\"SD:NAME\" and lists them with @DIR."
        panel.prompt = "Choose"
        if let folder = Emul.sdFolderSetting {
            panel.directoryURL = URL(fileURLWithPath: folder, isDirectory: true)
        }

        panel.beginSheetModal(for: window) { [weak self] result in
            guard result == .OK, let self, let url = panel.url else { return }
            self.emulator.setSDFolder(url.path)
        }
    }

    @objc func removeSDCard(_ sender: NSMenuItem) {
        emulator.setSDFolder(nil)
    }

    // MARK: - Helpers

    private func presentError(title: String, message: String) {
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText = title
        alert.informativeText = message
        alert.beginSheetModal(for: window, completionHandler: nil)
    }
}

extension AppDelegateOSX {
    func validateMenuItem(_ menuItem: NSMenuItem) -> Bool {
        switch menuItem.action {
        case #selector(rewindTape(_:)), #selector(ejectTape(_:)):
            return tapeURL != nil
        case #selector(toggleX720Interface(_:)):
            menuItem.state = Emul.x720InterfaceSetting ? .on : .off
            return true
        case #selector(toggleX720Snow(_:)):
            menuItem.state = Emul.x720SnowSetting ? .on : .off
            return Emul.x720InterfaceSetting
        case #selector(chooseSDFolder(_:)):
            menuItem.state = Emul.sdFolderSetting != nil ? .on : .off
            menuItem.toolTip = Emul.sdFolderSetting
            return Emul.basicExtensionSetting
        case #selector(removeSDCard(_:)):
            return Emul.basicExtensionSetting && Emul.sdFolderSetting != nil
        case #selector(toggleBasicExtension(_:)):
            menuItem.state = Emul.basicExtensionSetting ? .on : .off
            return true
        case #selector(toggleRamChip(_:)):
            menuItem.state = Emul.ramChipSetting ? .on : .off
            return true
        case #selector(selectCard(_:)):
            menuItem.state = Emul.cardSetting == Int32(menuItem.tag) ? .on : .off
            return true
        default:
            return true
        }
    }
}

private extension String {
    /// Mirrors `-[NSString stringByDeletingPathExtension]` followed by
    /// `-[NSString stringByAppendingPathExtension:]`.
    func deletingPathExtensionAppending(_ ext: String) -> String {
        ((self as NSString).deletingPathExtension as NSString)
            .appendingPathExtension(ext) ?? self
    }
}
