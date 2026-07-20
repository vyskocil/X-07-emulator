//
//  AppDelegateOSX.swift
//  X-07
//
//  Created by Vladimir Vyskocil on 12/02/11.
//

import Cocoa
import UniformTypeIdentifiers

@objc(AppDelegateOSX)
final class AppDelegateOSX: NSObject, NSApplicationDelegate {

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
        emulator.start()
    }

    @objc func openDocument(_ sender: NSMenuItem) {
        let panel = NSOpenPanel()
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowsMultipleSelection = false
        // Allow only .dump, .lst, .cas and .bin files
        panel.allowedContentTypes = ["dump", "lst", "cas", "bin"].compactMap {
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
            case "lst":
                // Load a basic listing file
                self.fileName = url.path
                self.emulator.loadListing(self.fileName)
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

    // MARK: - Helpers

    private func presentError(title: String, message: String) {
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText = title
        alert.informativeText = message
        alert.beginSheetModal(for: window, completionHandler: nil)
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
