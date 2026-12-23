//
//  Charts.swift
//  PsiView
//
//  The charts of the sidebar: orbital energies, the energy along a sequence, the infrared spectrum. A click chooses.
//

import AppKit
import SwiftUI

/// kJ/mol per hartree, eV per hartree
nonisolated private let kJPerHartree = 2625.4996394799, eVPerHartree = 27.211386245988

// MARK: - drawing

/// A chart, drawn with Core Graphics. SwiftUI's Canvas would draw on the graphics card, with shaders that macOS brings along
/// compiled; where it cannot load them, as on a virtual Intel Mac with macOS 15, it ends the application (an assertion in
/// RenderBox, load_library_archive).
private struct Drawing: NSViewRepresentable {
    let draw: (Pen, CGSize) -> Void

    func makeNSView(context: Context) -> Sheet { Sheet(draw) }
    func updateNSView(_ sheet: Sheet, context: Context) { sheet.content = draw }

    final class Sheet: NSView {
        var content: (Pen, CGSize) -> Void { didSet { needsDisplay = true } }

        init(_ content: @escaping (Pen, CGSize) -> Void) {
            self.content = content
            super.init(frame: .zero)
        }

        @available(*, unavailable)
        required init?(coder: NSCoder) { fatalError("not used") }

        override var isFlipped: Bool { true }

        override func viewDidChangeEffectiveAppearance() {
            super.viewDidChangeEffectiveAppearance()
            needsDisplay = true
        }

        override func draw(_ dirtyRect: NSRect) {
            guard let context = NSGraphicsContext.current?.cgContext else { return }
            content(Pen(context: context), bounds.size)
        }
    }
}

/// Lines, areas and texts; the origin is the upper left corner.
private struct Pen {
    let context: CGContext

    func write(_ s: String, at p: CGPoint, size: CGFloat = 10.5, anchor: UnitPoint = .leading, colour: NSColor = .secondaryLabelColor, bold: Bool = false) {
        let text = NSAttributedString(string: s, attributes: [.font: NSFont.systemFont(ofSize: size, weight: bold ? .semibold : .regular), .foregroundColor: colour])
        let box = text.size()
        text.draw(at: CGPoint(x: p.x - anchor.x * box.width, y: p.y - anchor.y * box.height))
    }
    func line(_ a: CGPoint, _ b: CGPoint, _ colour: NSColor, width: CGFloat = 1, cap: CGLineCap = .butt) {
        stroke(Path { $0.move(to: a); $0.addLine(to: b) }, colour, width: width, cap: cap)
    }
    func stroke(_ path: Path, _ colour: NSColor, width: CGFloat, cap: CGLineCap = .butt) {
        context.addPath(path.cgPath)
        context.setStrokeColor(colour.cgColor)
        context.setLineWidth(width)
        context.setLineCap(cap)
        context.setLineJoin(.round)
        context.strokePath()
    }
    func fill(_ path: Path, _ colour: NSColor) {
        context.addPath(path.cgPath)
        context.setFillColor(colour.cgColor)
        context.fillPath()
    }
    func dot(_ p: CGPoint, _ radius: CGFloat, _ colour: NSColor) {
        fill(Path(ellipseIn: CGRect(x: p.x - radius, y: p.y - radius, width: 2 * radius, height: 2 * radius)), colour)
    }
}

private extension NSColor {
    /// The colour of texts in the appearance that is drawn, weakened.
    static func ink(_ strength: CGFloat) -> NSColor {
        guard let text = labelColor.usingColorSpace(.sRGB) else { return labelColor }
        return text.withAlphaComponent(strength * text.alphaComponent)
    }
}

private extension View {
    /// The chart behind a view that takes the clicks.
    func chart(height: CGFloat, _ draw: @escaping (Pen, CGSize) -> Void) -> some View {
        background { Drawing(draw: draw).allowsHitTesting(false) }
            .frame(height: height)
            .groupPanel()
            .accessibilityElement()
    }
}

// MARK: - orbital energies

/// The levels around the frontier orbitals: occupied ones dark with their electrons, degenerate ones side by side.
struct LevelDiagram: View {
    let set: DocumentInfo.OrbitalSet
    let selected: Int?
    let choose: (Int) -> Void

    private struct Level {
        var energy: Double
        var orbitals: [Int]
    }

    private struct Layout {
        var levels: [Level] = []
        var low = 0.0, high = 1.0
        var below = 0, above = 0

        init(_ set: DocumentInfo.OrbitalSet) {
            let energies = set.orbitals.compactMap(\.energy)
            guard let lowest = energies.min(), let highest = energies.max() else { return }
            if set.hydrogenic {
                let margin = 0.05 * (highest - lowest + 0.1)
                low = lowest - margin
                high = highest + margin
            } else {
                let homo = set.orbitals.filter { $0.occupation > 0 }.compactMap(\.energy).max() ?? lowest
                let lumo = set.orbitals.filter { $0.occupation <= 0 }.compactMap(\.energy).min() ?? homo + 0.5
                low = max(lowest, homo - 1.2) - 0.05
                high = min(highest, lumo + 0.8) + 0.05
            }
            for (k, orbital) in set.orbitals.enumerated() {
                guard let e = orbital.energy else { continue }
                if e < low { below += 1 }
                else if e > high { above += 1 }
                else if let last = levels.last, abs(last.energy - e) < 1e-4 { levels[levels.count - 1].orbitals.append(k) }
                else { levels.append(Level(energy: e, orbitals: [k])) }
            }
        }

        func y(_ e: Double, _ height: CGFloat) -> CGFloat { height - 14 - (e - low) / max(high - low, 1e-9) * (height - 30) }
        func width(_ level: Level, _ width: CGFloat) -> CGFloat { min(40, (width - 46 - 62) / CGFloat(level.orbitals.count) - 6) }
    }

    var body: some View {
        let layout = Layout(set)
        GeometryReader { geometry in
            Color.clear
                .contentShape(Rectangle())
                .onTapGesture { p in
                    guard let level = layout.levels.min(by: { abs(layout.y($0.energy, geometry.size.height) - p.y) < abs(layout.y($1.energy, geometry.size.height) - p.y) }) else { return }
                    let slot = Int(((p.x - 62) / (layout.width(level, geometry.size.width) + 6)).rounded(.down))
                    choose(level.orbitals[slot.clamped(to: 0...(level.orbitals.count - 1))])
                }
        }
        .chart(height: 214) { draw(layout, $0, $1) }
        .accessibilityLabel("Orbital energy levels")
        .help("Click a level to see its orbital")
    }

    private func draw(_ layout: Layout, _ pen: Pen, _ size: CGSize) {
        let x0: CGFloat = 46
        pen.line(CGPoint(x: x0 + 0.5, y: 8), CGPoint(x: x0 + 0.5, y: size.height - 8), .ink(0.35))
        // ticks in eV
        let range = (layout.high - layout.low) * eVPerHartree
        let step = [0.5, 1, 2, 5, 10, 20, 50, 100, 500, 1000, 5000].first { range / $0 <= 7 } ?? 5000
        var t = (layout.low * eVPerHartree / step).rounded(.up) * step
        while t <= layout.high * eVPerHartree + 1e-9 {
            let y = layout.y(t / eVPerHartree, size.height).rounded(.down) + 0.5
            pen.line(CGPoint(x: x0 - 4, y: y), CGPoint(x: x0, y: y), .ink(0.35))
            pen.write(fixed(t, step < 1 ? 1 : 0), at: CGPoint(x: x0 - 7, y: y), anchor: .trailing)
            t += step
        }
        var lastName = CGFloat.infinity
        for (k, level) in layout.levels.enumerated() {
            let y = layout.y(level.energy, size.height), width = layout.width(level, size.width)
            let hasRoom = k + 1 >= layout.levels.count || y - layout.y(layout.levels[k + 1].energy, size.height) > 13
            var mark: String?
            for (slot, i) in level.orbitals.enumerated() {
                let orbital = set.orbitals[i], isSelected = i == selected, x = x0 + 16 + CGFloat(slot) * (width + 6)
                pen.line(CGPoint(x: x, y: y), CGPoint(x: x + max(width, 1.5), y: y), isSelected ? .controlAccentColor : .ink(orbital.occupation > 0 ? 0.92 : 0.42), width: isSelected ? 3.4 : 1.8, cap: .round)
                if orbital.occupation > 0.5, width > 11, hasRoom, !set.hydrogenic {
                    pen.write(orbital.occupation > 1.5 ? "↑↓" : (set.spin == "beta" ? "↓" : "↑"), at: CGPoint(x: x + width / 2, y: y - 7.5), size: 9.5, anchor: .center, colour: isSelected ? .controlAccentColor : .ink(0.75))
                }
                if orbital.isFrontier { mark = orbital.label }
            }
            let end = CGPoint(x: x0 + 20 + CGFloat(level.orbitals.count) * (width + 6), y: y)
            if let mark {
                pen.write(mark, at: end, colour: .controlAccentColor, bold: true)
            } else if set.hydrogenic, y < lastName - 12 {   // the higher shells lie too close to be named
                lastName = y
                pen.write("n = " + String(set.orbitals[level.orbitals[0]].label.prefix(1)), at: end)
            }
        }
        pen.write("eV", at: CGPoint(x: 8, y: 10))
        if layout.below > 0 { pen.write("\(layout.below) lower", at: CGPoint(x: x0 + 16, y: size.height - 6), size: 10) }
        if layout.above > 0 { pen.write("\(layout.above) higher", at: CGPoint(x: x0 + 16, y: 7), size: 10) }
    }
}

// MARK: - the energy along a sequence

struct EnergyChart: View {
    let sequence: DocumentInfo.Sequence
    let position: Double?
    let choose: (Int) -> Void

    /// kJ/mol above the lowest; nil: some geometry has no energy, or none has.
    private var energies: [Double?] {
        let all = sequence.frames.map(\.energy)
        guard let lowest = all.compactMap({ $0 }).min() else { return [] }
        return all.map { $0.map { ($0 - lowest) * kJPerHartree } }
    }

    var body: some View {
        let energies = energies
        if energies.count > 1 {
            GeometryReader { geometry in
                Color.clear
                    .contentShape(Rectangle())
                    .gesture(DragGesture(minimumDistance: 0).onChanged { g in
                        let t = ((g.location.x - 12) / max(geometry.size.width - 24, 1)).clamped(to: 0...1)
                        choose(Int((t * Double(energies.count - 1)).rounded()))
                    })
            }
            .chart(height: 132) { draw(energies, $0, $1) }
            .accessibilityLabel("Energy along the sequence")
        }
    }

    private func draw(_ energies: [Double?], _ pen: Pen, _ size: CGSize) {
        let highest = max(energies.compactMap { $0 }.max() ?? 0, 1e-6)
        let x0: CGFloat = 12, x1 = size.width - 12, y0 = size.height - 14, y1: CGFloat = 26
        let place = { (k: Double, e: Double) in CGPoint(x: x0 + k / Double(energies.count - 1) * (x1 - x0), y: y0 - e / highest * (y0 - y1)) }
        pen.line(CGPoint(x: x0, y: y0 + 0.5), CGPoint(x: x1, y: y0 + 0.5), .ink(0.16))
        var path = Path(), isDown = false
        for (k, e) in energies.enumerated() {
            guard let e else { isDown = false; continue }
            if isDown { path.addLine(to: place(Double(k), e)) } else { path.move(to: place(Double(k), e)) }
            isDown = true
        }
        pen.stroke(path, .controlAccentColor, width: 1.8)
        if energies.count <= 60 { for (k, e) in energies.enumerated() { if let e { pen.dot(place(Double(k), e), 2.4, .controlAccentColor) } } }
        pen.write("Relative energy", at: CGPoint(x: x0, y: 11))
        guard let position else { return }
        let k = min(Int(position), energies.count - 1), n = min(k + 1, energies.count - 1)
        guard let a = energies[k], let b = energies[n] else { return }
        let e = a + (b - a) * (position - Double(k)), p = place(position, e)
        pen.line(CGPoint(x: p.x, y: y1 - 6), CGPoint(x: p.x, y: y0), .ink(0.3))
        pen.dot(p, 5, .controlAccentColor)
        pen.write(fixed(e, highest < 10 ? 3 : 1) + " kJ/mol", at: CGPoint(x: x1, y: 11), anchor: .trailing, colour: .labelColor, bold: true)
    }
}

// MARK: - the infrared spectrum

struct SpectrumChart: View {
    let modes: [DocumentInfo.Mode]
    let selected: Int?
    let choose: (Int) -> Void

    private var hasIntensities: Bool { modes.contains { ($0.irIntensity ?? 0) > 0 } }
    private var top: Double { ((modes.map(\.wavenumber).max() ?? 0) * 1.06 / 500).rounded(.up).clamped(to: 2...100) * 500 }
    private var low: Double { min(0, (modes.map(\.wavenumber).min() ?? 0) * 1.1) }
    private func x(_ v: Double, _ width: CGFloat) -> CGFloat { 12 + (v - low) / (top - low) * (width - 24) }

    var body: some View {
        GeometryReader { geometry in
            Color.clear
                .contentShape(Rectangle())
                .onTapGesture { p in
                    if let k = modes.indices.min(by: { abs(x(modes[$0].wavenumber, geometry.size.width) - p.x) < abs(x(modes[$1].wavenumber, geometry.size.width) - p.x) }) { choose(k) }
                }
        }
        .chart(height: 132) { draw($0, $1) }
        .accessibilityLabel("Infrared spectrum")
        .help("Click a line to see its vibration")
    }

    private func draw(_ pen: Pen, _ size: CGSize) {
        let y0 = size.height - 20, y1: CGFloat = 22
        let heights = modes.map { hasIntensities ? $0.irIntensity ?? 0 : 1 }, strongest = max(heights.max() ?? 1, 1e-9)
        pen.line(CGPoint(x: 12, y: y0 + 0.5), CGPoint(x: size.width - 12, y: y0 + 0.5), .ink(0.16))
        if hasIntensities {
            // broadened lines
            let half = max(10, 1.2 * (top - low) / (size.width - 24))
            let columns = Array(stride(from: CGFloat(12), through: size.width - 12, by: 1))
            let sums = columns.map { column in
                let v = low + (column - 12) / (size.width - 24) * (top - low)
                return zip(modes, heights).reduce(0) { $1.0.isImaginary ? $0 : $0 + $1.1 / (1 + pow((v - $1.0.wavenumber) / half, 2)) }
            }
            let most = max(sums.max() ?? 1, 1e-9)
            var path = Path()
            path.move(to: CGPoint(x: 12, y: y0))
            for (column, s) in zip(columns, sums) { path.addLine(to: CGPoint(x: column, y: y0 - s / most * (y0 - y1))) }
            path.addLine(to: CGPoint(x: size.width - 12, y: y0))
            pen.fill(path, .controlAccentColor.withAlphaComponent(0.18))
            pen.stroke(path, .controlAccentColor.withAlphaComponent(0.55), width: 1)
        }
        for (k, mode) in modes.enumerated() {
            let isSelected = k == selected, t = max(heights[k] / strongest, 0.03), column = x(mode.wavenumber, size.width)
            pen.line(CGPoint(x: column, y: y0), CGPoint(x: column, y: y0 - (isSelected ? max(t, 0.12) : t) * (y0 - y1)), isSelected ? .systemOrange : .controlAccentColor, width: isSelected ? 3 : 1.6)
        }
        let step = top - low > 2500 ? 1000.0 : 500.0
        var v = (low / step).rounded(.up) * step
        while v < top {
            pen.write(fixed(v, 0), at: CGPoint(x: x(v, size.width), y: size.height - 9), size: 9.5, anchor: .center)
            v += step
        }
        pen.write(hasIntensities ? "IR spectrum" : "Wavenumbers", at: CGPoint(x: 12, y: 11))
        pen.write("cm⁻¹", at: CGPoint(x: size.width - 12, y: 11), anchor: .trailing)
    }
}
