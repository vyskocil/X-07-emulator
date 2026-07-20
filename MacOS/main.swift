//
//  main.swift
//  X-07
//
//  Created by Vladimir Vyskocil on 12/02/11.
//

import Cocoa

// The application delegate is instantiated and wired from MainMenu.xib, so we
// keep the classic NSApplicationMain entry point instead of the @main attribute
// (using @main would make AppKit create a second, unwired delegate).
_ = NSApplicationMain(CommandLine.argc, CommandLine.unsafeArgv)
