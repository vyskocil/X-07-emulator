//
//  X_07AppDelegate.m
//  X-07
//
//  Created by Vladimir Vyskocil on 12/02/11.
//  Copyright 2011 __MyCompanyName__. All rights reserved.
//

#import "AppDelegateOSX.h"

@implementation AppDelegateOSX

@synthesize window;

- (void)applicationDidFinishLaunching:(NSNotification *)aNotification {
    // Serialize all view drawing on the main thread. Concurrent view drawing
    // lets AppKit touch the (non thread-safe on Intel) ColorSync transform
    // cache from several threads at once, which crashes on Intel Macs
    // (CGColorTransformBaseCacheAcquire/Release).
    self.window.allowsConcurrentViewDrawing = NO;
	[emulator start];
}

-(void)openDocument:(NSMenuItem *)menuItem {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = NO;
    panel.allowedFileTypes = @[@"dump", @"lst", @"cas", @"bin"]; // Allow only .dump, .lst, .cas and .bin files
    panel.prompt = @"Ouvrir";

    __weak typeof(self) weakSelf = self;
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result == NSModalResponseOK) {
            NSURL *url = panel.URL;
            if (!url) { return; }

            // Déterminer l'extension du fichier
            NSString *ext = url.pathExtension.lowercaseString;

            if ([ext isEqualToString:@"dump"]) {
                // Charger un dump mémoire
                NSError *readError = nil;
                NSData *data = [NSData dataWithContentsOfURL:url options:0 error:&readError];
                if (!data) {
                    NSAlert *alert = [[NSAlert alloc] init];
                    alert.alertStyle = NSAlertStyleWarning;
                    alert.messageText = @"Échec de l'ouverture";
                    alert.informativeText = readError.localizedDescription ?: @"Impossible de lire le fichier.";
                    [alert beginSheetModalForWindow:weakSelf.window completionHandler:nil];
                    return;
                }

                [self->emulator restoreRam: data];
                
            } else if ([ext isEqualToString:@"lst"]) {
                // Load a basic listing file
                NSString *filename = url.path;
                [self->emulator loadListing:filename];
                
            }  else if ([ext isEqualToString:@"cas"]) {
                // Load a cas file
                NSString *filename = url.path;
                [self->emulator loadCasFile:filename];
                
            }  else if ([ext isEqualToString:@"bin"]) {
                // Load a cas file
                NSString *filename = url.path;
                [self->emulator loadBinFile:filename];
            }
        }
    }];
}

-(void)saveDocumentAs:(NSMenuItem *)menuItem {
    // Configure and present a save panel
    NSSavePanel *panel = [NSSavePanel savePanel];
    panel.canCreateDirectories = YES;
    panel.showsTagField = YES;
    panel.allowsOtherFileTypes = NO;
    panel.allowedFileTypes = @[@"cas"]; // Ajustez les extensions selon le besoin
    panel.nameFieldStringValue = @"basic.cas"; // Nom par défaut

    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result == NSModalResponseOK) {
            NSURL *url = panel.URL;
            if (!url) { return; }
            NSString *filename = url.path;
            [self->emulator saveCasFile:filename];
        }
    }];
}

-(void)saveDumpDocumentAs:(NSMenuItem *)menuItem {
    // Configure and present a save panel
    NSSavePanel *panel = [NSSavePanel savePanel];
    panel.canCreateDirectories = YES;
    panel.showsTagField = YES;
    panel.allowsOtherFileTypes = NO;
    panel.allowedFileTypes = @[@"dump"]; // Ajustez les extensions selon le besoin
    panel.nameFieldStringValue = @"ram.dump"; // Nom par défaut

    __weak typeof(self) weakSelf = self;
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result == NSModalResponseOK) {
            NSURL *url = panel.URL;
            if (!url) { return; }

            NSData *dataToWrite = [self->emulator dumpRam];

            NSError *writeError = nil;
            BOOL success = [dataToWrite writeToURL:url options:NSDataWritingAtomic error:&writeError];
            if (!success) {
                // Présenter une alerte en cas d'erreur
                NSAlert *alert = [[NSAlert alloc] init];
                alert.alertStyle = NSAlertStyleWarning;
                alert.messageText = @"Échec de la sauvegarde";
                alert.informativeText = writeError.localizedDescription ?: @"Une erreur inconnue est survenue.";
                [alert beginSheetModalForWindow:weakSelf.window completionHandler:nil];
            }
        }
    }];
}

@end

