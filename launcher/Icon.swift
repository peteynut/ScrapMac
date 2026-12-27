import AppKit

@main
enum Icon {
    private static func block(_ tag: String, _ payload: Data) -> Data {
        let size = UInt32(payload.count + 8).bigEndian
        return Data(tag.utf8) + withUnsafeBytes(of: size) { Data($0) } + payload
    }

    static func main() throws {
        // ICNS embeds PNG blocks for standard and Retina resolutions.
        let output = URL(fileURLWithPath: CommandLine.arguments[1])
        var icons = Data()
        let sizes = [(16, "icp4", "ic11"), (32, "icp5", "ic12"), (128, "ic07", "ic13"),
                     (256, "ic08", "ic14"), (512, "ic09", "ic10")]
        for (points, standard, retina) in sizes {
            for (scale, tag) in [(1, standard), (2, retina)] {
                let s = points * scale
                let c = CGContext(data: nil, width: s, height: s, bitsPerComponent: 8, bytesPerRow: 0,
                                  space: CGColorSpaceCreateDeviceRGB(),
                                  bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
                c.translateBy(x: 0, y: CGFloat(s))
                c.scaleBy(x: CGFloat(s) / 1024, y: -CGFloat(s) / 1024)
                let box = CGRect(x: 100, y: 100, width: 824, height: 824)
                let tile = CGPath(roundedRect: box, cornerWidth: 188, cornerHeight: 188, transform: nil)
                c.saveGState()
                c.setShadow(offset: CGSize(width: 0, height: -15), blur: 23,
                            color: CGColor(gray: 0, alpha: 0.38))
                c.addPath(tile)
                c.fillPath()
                c.restoreGState()
                c.addPath(tile)
                c.clip()
                Gear.gradient(c, box, CGColor(red: 0.23, green: 0.25, blue: 0.28, alpha: 1),
                              CGColor(red: 0.065, green: 0.07, blue: 0.085, alpha: 1))
                c.setStrokeColor(CGColor(gray: 1, alpha: 0.16))
                c.setLineWidth(8)
                c.addPath(tile)
                c.strokePath()
                Gear.draw(in: c, center: CGPoint(x: 512, y: 512), size: 632)
                let image = NSBitmapImageRep(cgImage: c.makeImage()!)
                let png = image.representation(using: .png, properties: [:])!
                icons.append(block(tag, png))
            }
        }
        let data = block("icns", icons)
        precondition(NSImage(data: data)?.isValid == true, "Could not read back application icon")
        try data.write(to: output, options: .atomic)
    }
}
