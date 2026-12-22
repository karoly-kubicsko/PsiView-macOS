//
//  TextAtlas.swift
//  PsiView
//
//  The texts of the overlay (atoms, distances, axes), drawn once with Core Text into a texture and copied from there.
//

import AppKit
import CoreText
import Metal

final class TextAtlas {
    struct Entry {
        var x = 0, y = 0, width = 0, height = 0
    }

    static let size = 2048
    let texture: any MTLTexture
    private var entries: [String: Entry] = [:]
    private var x = 0, y = 0, row = 0

    init(device: any MTLDevice) throws {
        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm, width: Self.size, height: Self.size, mipmapped: false)
        d.usage = .shaderRead
        guard let t = device.makeTexture(descriptor: d) else { throw RendererError(message: "There is not enough graphics memory.") }
        texture = t
    }

    private func clear() {
        entries.removeAll()
        x = 0
        y = 0
        row = 0
    }

    /// The place of a label in the texture; nil: the texture was full and is empty now, ask for all of them again.
    func find(_ label: pv_label, scale: Double) -> Entry? {
        let name = string(of: label.text), subscript_ = string(of: label.subscript)
        let size = (Double(label.size) * 2).rounded() / 2   // half points: few different pictures while zooming
        let colour = label.colour
        let key = "\(name)|\(subscript_)|\(label.kind)|\(label.dark)|\(size)|\(scale)|\(colour.0)|\(colour.1)|\(colour.2)"
        if let known = entries[key] { return known }

        let isDark = label.dark != 0, isAtom = Int(label.kind) == PV_LABEL_ATOM, isPlate = Int(label.kind) == PV_LABEL_PLATE, isPlain = !isAtom && !isPlate
        let own = NSColor(srgbRed: CGFloat(colour.0), green: CGFloat(colour.1), blue: CGFloat(colour.2), alpha: 1)
        let ink = isPlain ? own : (isDark ? NSColor(white: 0.96, alpha: 1) : NSColor(white: 0.10, alpha: 1))
        func line(_ s: String, _ points: Double, _ weight: NSFont.Weight, _ colour: NSColor) -> (CTLine, width: Double, ascent: Double, descent: Double) {
            let l = CTLineCreateWithAttributedString(NSAttributedString(string: s, attributes: [.font: NSFont.systemFont(ofSize: points * scale, weight: weight), .foregroundColor: colour]))
            var ascent: CGFloat = 0, descent: CGFloat = 0
            let width = CTLineGetTypographicBounds(l, &ascent, &descent, nil)
            return (l, width, Double(ascent), Double(descent))
        }
        let text = line(name, size, .semibold, ink)
        let sub = subscript_.isEmpty ? nil : line(subscript_, 0.68 * size, .medium, isDark ? NSColor(white: 0.86, alpha: 1) : NSColor(white: 0.22, alpha: 1))
        let rim = (isAtom ? 1.5 : (isPlate ? 0.8 : 0)) * scale
        let padX = (isAtom ? 5 : (isPlate ? 6.5 : 2)) * scale, padY = (isPlain ? 1 : 1.8) * scale
        let gap = sub == nil ? 0 : 0.5 * scale, content = text.width + gap + (sub?.width ?? 0)
        let textHeight = text.ascent + text.descent
        let height = Int((textHeight + 2 * padY).rounded(.up))
        var width = Int((content + 2 * padX).rounded(.up))
        if isAtom { width = max(width, height) }   // a short one is a disc
        let margin = 2, w = width + 2 * margin, h = height + 2 * margin
        guard w <= Self.size, h <= Self.size else {
            entries[key] = Entry()
            return Entry()
        }
        if x + w > Self.size {
            x = 0
            y += row
            row = 0
        }
        if y + h > Self.size {
            clear()
            return nil
        }
        guard let context = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: 4 * w, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                      bitmapInfo: CGImageAlphaInfo.premultipliedFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue) else { return Entry() }
        if !isPlain {
            let frame = CGRect(x: Double(margin) + rim / 2, y: Double(margin) + rim / 2, width: Double(width) - rim, height: Double(height) - rim)
            let radius = isAtom ? frame.height / 2 : 0.32 * Double(height)
            let plate = CGPath(roundedRect: frame, cornerWidth: min(radius, frame.width / 2), cornerHeight: min(radius, frame.height / 2), transform: nil)
            context.addPath(plate)
            context.setFillColor((isDark ? NSColor(srgbRed: 0.10, green: 0.10, blue: 0.12, alpha: 0.84) : NSColor(white: 1, alpha: 0.90)).cgColor)
            context.fillPath()
            // the rim in the colour of the atom; white hydrogen has a grey one
            let light = 0.299 * colour.0 + 0.587 * colour.1 + 0.114 * colour.2
            let edge = isPlate ? NSColor(white: isDark ? 1 : 0, alpha: 0.14) : (light > 0.85 ? NSColor(white: isDark ? 0.55 : 0.63, alpha: 1) : own)
            context.addPath(plate)
            context.setStrokeColor(edge.cgColor)
            context.setLineWidth(rim)
            context.strokePath()
        }
        let left = Double(margin) + 0.5 * (Double(width) - content), base = Double(margin) + 0.5 * (Double(height) - textHeight) + text.descent
        context.textPosition = CGPoint(x: left, y: base)
        CTLineDraw(text.0, context)
        if let sub {
            context.textPosition = CGPoint(x: left + text.width + gap, y: base - 0.18 * text.ascent)
            CTLineDraw(sub.0, context)
        }
        guard let data = context.data else { return Entry() }
        texture.replace(region: MTLRegionMake2D(x, y, w, h), mipmapLevel: 0, withBytes: data, bytesPerRow: context.bytesPerRow)
        let entry = Entry(x: x, y: y, width: w, height: h)
        entries[key] = entry
        x += w
        row = max(row, h)
        return entry
    }

    /// A text in a fixed array of characters
    private func string<Characters>(of characters: Characters) -> String {
        withUnsafeBytes(of: characters) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
    }
}
