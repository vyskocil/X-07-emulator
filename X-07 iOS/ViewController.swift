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

    override func viewDidLoad() {
        super.viewDidLoad()
        upButton.kind = .up
        downButton.kind = .down
        leftButton.kind = .left
        rightButton.kind = .right
        centerButton.kind = .center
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
