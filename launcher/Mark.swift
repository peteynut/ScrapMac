import CoreGraphics
import Foundation

// A machined eight-tooth gear with a hexagonal socket. The app icon and
// the header draw from the same paths, including at Retina scale.
enum Gear {
    private static func path() -> CGPath {
        let shape = CGMutablePath()
        func point(_ r: Double, _ degrees: Double) -> CGPoint {
            let a = degrees * .pi / 180
            return CGPoint(x: r * cos(a), y: r * sin(a))
        }
        let edge: [(Double, Double)] = [
            (36, -22.5), (36, -15), (38, -12), (48, -9), (50, -6),
            (50, 6), (48, 9), (38, 12), (36, 15)
        ]
        shape.move(to: point(36, -22.5))
        for i in 0..<8 {
            for (r, a) in edge { shape.addLine(to: point(r, a + Double(i) * 45)) }
        }
        shape.closeSubpath()
        shape.move(to: point(19, 30))
        for i in 1..<6 { shape.addLine(to: point(19, 30 + Double(i) * 60)) }
        shape.closeSubpath()
        return shape
    }

    static func gradient(_ c: CGContext, _ rect: CGRect, _ top: CGColor, _ bottom: CGColor) {
        let colors = [top, bottom] as CFArray
        let fill = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: colors, locations: nil)!
        c.drawLinearGradient(fill, start: CGPoint(x: rect.midX, y: rect.minY),
                             end: CGPoint(x: rect.midX, y: rect.maxY), options: [])
    }

    static func draw(in c: CGContext, center: CGPoint, size: CGFloat) {
        c.saveGState()
        defer { c.restoreGState() }
        c.translateBy(x: center.x, y: center.y)
        c.scaleBy(x: size / 100, y: size / 100)
        c.addPath(path())
        c.clip(using: .evenOdd)
        gradient(c, CGRect(x: -50, y: -50, width: 100, height: 100),
                 CGColor(red: 1, green: 0.77, blue: 0.28, alpha: 1),
                 CGColor(red: 1, green: 0.43, blue: 0.07, alpha: 1))
        if size >= 40 {
            let ring = CGRect(x: -26, y: -26, width: 52, height: 52)
            c.setLineWidth(1.4)
            c.setStrokeColor(CGColor(gray: 0, alpha: 0.22))
            c.strokeEllipse(in: ring)
            c.setStrokeColor(CGColor(gray: 1, alpha: 0.42))
            c.strokeEllipse(in: ring.offsetBy(dx: 0, dy: 1.3))
        }
    }
}
