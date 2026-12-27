import SwiftUI
import AppKit

enum Ink {
    static let panel = Color(red: 0.056, green: 0.098, blue: 0.106)
    static let base = Color(red: 0.035, green: 0.145, blue: 0.159)
    static let amber = Color(red: 1, green: 0.765, blue: 0.245)
    static let mint = Color(red: 0.36, green: 0.89, blue: 0.80)
    static let pale = Color(red: 0.93, green: 0.964, blue: 0.962)
    static let soft = Color(red: 0.668, green: 0.744, blue: 0.746)
    static let line = Color.white.opacity(0.105)
    static let dark = Color(red: 0.112, green: 0.114, blue: 0.063)
}

// A sectioned hub, with separate machined faces and a recessed hex socket.
private enum Assembly {
    nonisolated static func paint(_ c: CGContext, size: CGSize) {
        func tint(_ hex: Int, _ alpha: CGFloat = 1) -> CGColor {
            CGColor(red: CGFloat((hex >> 16) & 255) / 255, green: CGFloat((hex >> 8) & 255) / 255,
                    blue: CGFloat(hex & 255) / 255, alpha: alpha)
        }
        func circle(_ r: CGFloat, _ x: CGFloat = 0, _ y: CGFloat = 0) -> CGRect {
            CGRect(x: x-r, y: y-r, width: 2*r, height: 2*r)
        }
        func rim(_ r: CGFloat, _ color: CGColor, width: CGFloat = 1) {
            c.setStrokeColor(color)
            c.setLineWidth(width)
            c.strokeEllipse(in: circle(r))
        }
        func disk(_ r: CGFloat, _ a: Int, _ b: Int) {
            c.saveGState()
            c.addEllipse(in: circle(r))
            c.clip()
            Gear.gradient(c, circle(r), tint(a), tint(b))
            c.restoreGState()
        }
        func hex(_ radius: CGFloat, _ color: CGColor, _ y: CGFloat = 0) {
            let shape = CGMutablePath()
            for i in 0..<6 {
                let angle = CGFloat(i) * .pi / 3 + .pi / 6
                let p = CGPoint(x: radius*cos(angle), y: y+radius*sin(angle))
                if i == 0 { shape.move(to: p) } else { shape.addLine(to: p) }
            }
            shape.closeSubpath()
            c.setFillColor(color)
            c.addPath(shape)
            c.fillPath()
        }
        let scale = size.width / 272
        c.saveGState()
        defer { c.restoreGState() }
        c.translateBy(x: size.width / 2, y: size.height / 2)
        c.scaleBy(x: scale, y: scale)
        c.setLineCap(.round)

        let blue = tint(0x81dcce, 0.32)
        c.setStrokeColor(tint(0x9ae2dc, 0.08))
        c.setLineWidth(0.65)
        for i in -10...10 {
            let a = CGFloat(i)*18
            c.strokeLineSegments(between: [CGPoint(x: -148,y:a),CGPoint(x:148,y:a),
                                           CGPoint(x:a,y:-180),CGPoint(x:a,y:180)])
        }
        c.setStrokeColor(tint(0x90d8cf, 0.46))
        c.setLineWidth(1)
        for x in [-108,108] {
            for y in [-126,126] {
                c.strokeLineSegments(between: [CGPoint(x:x-3,y:y),CGPoint(x:x+3,y:y),
                                               CGPoint(x:x,y:y-3),CGPoint(x:x,y:y+3)])
            }
        }
        c.setLineDash(phase: 0, lengths: [7,4,1,4])
        c.strokeLineSegments(between: [CGPoint(x:0,y:-144), CGPoint(x:0,y:144),
                                       CGPoint(x:-140,y:0), CGPoint(x:140,y:0)])
        rim(101, blue, width: 0.8)
        c.setLineDash(phase: 0, lengths: [])
        rim(115, tint(0x7dded2,0.21), width: 0.7)
        for i in 0..<96 {
            let a=CGFloat(i) * .pi / 48
            let len: CGFloat = i % 8 == 0 ? 8 : 3
            c.setLineWidth(i % 8 == 0 ? 1.6 : 0.8)
            c.setStrokeColor(i % 8 == 0 ? tint(0x9af8e1,0.73) : blue)
            c.strokeLineSegments(between: [CGPoint(x:cos(a)*111,y:sin(a)*111),
                                           CGPoint(x:cos(a)*(111-len),y:sin(a)*(111-len))])
        }
        c.setLineWidth(2.2)
        c.setStrokeColor(tint(0x6cd5c2,0.76))
        for arc in [-1.21,1.93] {
            c.addArc(center: .zero, radius: 115, startAngle: arc, endAngle: arc + 0.72, clockwise: false)
            c.strokePath()
        }
        c.setShadow(offset: CGSize(width: 3,height: 10), blur: 17, color: tint(0x000905,0.62))
        disk(80,0x224145,0x051317)
        c.setShadow(offset: .zero, blur: 0)
        rim(80, tint(0x78bab0,0.60))
        rim(76, tint(0x060e12), width: 4)
        disk(70,0x688383,0x0b2325)
        c.saveGState()
        c.rotate(by: -0.12)
        for y in stride(from: 9, through: 1, by: -1) {
            Gear.draw(in: c, center: CGPoint(x:0,y:CGFloat(y)-5), size: 177)
        }
        c.setShadow(offset: CGSize(width: 0,height: 3), blur: 2, color: tint(0x673000,0.64))
        Gear.draw(in: c, center: CGPoint(x:0,y:-6), size: 177)
        c.setShadow(offset: .zero, blur: 0)
        c.translateBy(x: 0, y: -6)
        rim(55,tint(0x804411,0.5))
        rim(54,tint(0xffeda1,0.62))
        for i in 0..<8 {
            let angle = CGFloat(i) * .pi / 4
            let x=cos(angle)*49, y=sin(angle)*49
            c.setFillColor(tint(0xffda87))
            c.fillEllipse(in: circle(3.25,x,y+1))
            c.setFillColor(tint(0x814513))
            c.fillEllipse(in: circle(3.25,x,y))
            c.setFillColor(tint(0x442618))
            c.fillEllipse(in: circle(2.1,x,y+0.4))
        }
        disk(42,0x172529,0x526b68)
        rim(42,tint(0xffda80),width:1.1)
        disk(38,0x081417,0x315053)
        rim(37,tint(0x7e9b92))
        for i in 0..<14 {
            let a=CGFloat(i) * .pi / 7
            c.setFillColor(tint(0x839994))
            c.fillEllipse(in: circle(3,cos(a)*32.5,sin(a)*32.5))
            c.setFillColor(tint(0xc4ded5,0.86))
            c.fillEllipse(in: circle(1.25,cos(a)*32.5,sin(a)*32.5-1))
        }
        disk(28,0xc8d9cb,0x456260)
        rim(27,tint(0x11272c))
        disk(25,0xa1b9b1,0x6b8582)
        hex(18,tint(0xc6d4c7),1)
        hex(18,tint(0x122b2e))
        hex(16,tint(0x08191d),-1)
        c.restoreGState()
    }
}

struct HardwarePanel: View {
    var body: some View {
        ZStack {
            LinearGradient(colors: [Ink.base, Color(red:0.027,green:0.109,blue:0.125)],
                           startPoint:.topLeading,endPoint:.bottomTrailing)
            RadialGradient(colors: [Ink.mint.opacity(0.21),.clear], center:.center,startRadius:12,endRadius:208)
            Canvas { context, size in
                context.withCGContext { Assembly.paint($0, size:size) }
            }
            .frame(height:354)
            .mask(LinearGradient(stops:[.init(color:.clear,location:0),.init(color:.white,location:0.14),
                                         .init(color:.white,location:0.86),.init(color:.clear,location:1)],
                                  startPoint:.top,endPoint:.bottom))
            .offset(y:11)
            .accessibilityHidden(true)
            VStack(alignment:.leading,spacing:5) {
                HStack(spacing:0) {
                    Text("Scrap")
                    Text("Mac").foregroundStyle(Ink.amber)
                }
                .font(.system(size:36,weight:.black)).tracking(-1.6)
                .accessibilityElement(children:.ignore).accessibilityLabel("ScrapMac")
                Text("Scrap Mechanic for Mac")
                    .font(.system(size:14,weight:.medium)).foregroundStyle(.white.opacity(0.76))
                Spacer()
                HStack(spacing:7) {
                    Image(systemName:"apple.logo").font(.system(size:16))
                    Text("Apple silicon").font(.system(size:13,weight:.medium))
                    Spacer()
                    Canvas { ctx, _ in
                        for i in 0..<5 {
                            let x = CGFloat(i)*8
                            var p=Path()
                            p.move(to:CGPoint(x:x,y:12)); p.addLine(to:CGPoint(x:x+6,y:0))
                            p.addLine(to:CGPoint(x:x+10,y:0)); p.addLine(to:CGPoint(x:x+4,y:12))
                            p.closeSubpath()
                            ctx.fill(p,with:.color(Ink.mint.opacity(0.44)))
                        }
                    }.frame(width:43,height:12).accessibilityHidden(true)
                }
                .foregroundStyle(.white.opacity(0.78))
            }
            .padding(.horizontal,29).padding(.top,52).padding(.bottom,32)
        }
        .frame(width:276)
        .overlay(alignment:.trailing) { Rectangle().fill(Ink.line).frame(width:1) }
    }
}

struct QRStamp: View {
    let rows: [String]
    var body: some View {
        // Integer module widths plus a four-module quiet zone on all sides.
        let step = max(1, 238 / (rows.count+8))
        let side = CGFloat(step*(rows.count+8))
        Canvas { context, size in
            context.fill(Path(CGRect(origin:.zero,size:size)),with:.color(.white))
            let unit=CGFloat(step)
            var path=Path()
            for (y,row) in rows.enumerated() {
                for (x,bit) in row.utf8.enumerated() where bit == 49 {
                    path.addRect(CGRect(x:CGFloat(x+4)*unit,y:CGFloat(y+4)*unit,width:unit,height:unit))
                }
            }
            context.fill(path,with:.color(.black),style:FillStyle(antialiased:false))
        }
        .frame(width:side,height:side)
        .accessibilityLabel("Scan with Steam Guard in the Steam mobile app")
    }
}
