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
    @IBOutlet weak var upButton: UIButton!
    @IBOutlet weak var downButton: UIButton!
    @IBOutlet weak var leftButton: UIButton!
    @IBOutlet weak var rightButton: UIButton!
    @IBOutlet weak var centerButton: UIButton!

    override func viewDidLoad() {
        super.viewDidLoad()
        emul.start()
    }

    @IBAction func centerAction(_ sender: Any) {
    }

    @IBAction func upAction(_ sender: Any) {
        emul.sendKey(upArrowX07Code)
    }

    @IBAction func downAction(_ sender: Any) {
        emul.sendKey(downArrowX07Code)
    }

    @IBAction func leftAction(_ sender: Any) {
        emul.sendKey(leftArrowX07Code)
    }

    @IBAction func rightAction(_ sender: Any) {
        emul.sendKey(rightArrowX07Code)
    }
}
