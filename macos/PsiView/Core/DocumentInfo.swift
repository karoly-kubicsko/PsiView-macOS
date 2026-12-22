//
//  DocumentInfo.swift
//  PsiView
//
//  What the interface shows of a file, decoded from the JSON of the core (pv_document_json).
//

import Foundation

nonisolated struct DocumentInfo: Decodable, Sendable {
    struct Atom: Decodable, Sendable {
        let symbol: String
        let Z: Int
        let name: String
        /// Å
        let x, y, z: Double
        let charge: Double?
    }
    struct Frame: Decodable, Sendable {
        let label: String
        let energy: Double?
        let parameter: Double?
    }
    struct Sequence: Decodable, Sendable {
        let title: String
        let kind: String
        let parameter: String
        let unit: String
        let frames: [Frame]

        var fullTitle: String { title + (parameter.isEmpty ? "" : " " + parameter) + " (\(frames.count))" }
        /// The text beside the slider at a frame.
        func caption(_ k: Int) -> String {
            guard frames.indices.contains(k) else { return "" }
            if let p = frames[k].parameter { return fixed(p, unit == "°" ? 1 : 3) + unit }
            return frames[k].label
        }
    }
    struct Mode: Decodable, Sendable {
        let wavenumber: Double
        let symmetry: String
        let reducedMass: Double?
        let forceConstant: Double?
        let irIntensity: Double?

        var isImaginary: Bool { wavenumber < 0 }
        /// "1649.8", an imaginary one as "1026.4i"
        var number: String { isImaginary ? fixed(-wavenumber, 1) + "i" : fixed(wavenumber, 1) }
    }
    struct Orbital: Decodable, Sendable {
        let number: Int
        let energy: Double?
        let occupation: Double
        let label: String
        let symmetry: String

        var isFrontier: Bool { label == "HOMO" || label == "LUMO" }
    }
    struct OrbitalSet: Decodable, Sendable {
        let title: String
        let note: String
        let spin: String
        let natural: Bool
        let hydrogenic: Bool
        let orbitals: [Orbital]

        var hasEnergies: Bool { orbitals.contains { $0.energy != nil } }
        /// The orbital shown first.
        var home: Int { hydrogenic ? 0 : (orbitals.firstIndex { $0.label == "HOMO" } ?? 0) }
    }
    struct Volume: Decodable, Sendable {
        let title: String
    }
    struct Derived: Decodable, Sendable {
        let kind: Int32
        let a: Int
        let title: String

        var choice: FieldChoice? { FieldChoice.Kind(rawValue: kind).map { FieldChoice(kind: $0, a: a) } }
    }
    struct Basis: Decodable, Sendable {
        let functions: Int
    }

    let title: String
    let name: String
    let format: String
    let program: String
    let level: String
    let formula: String
    let charge: Int
    let hasCharge: Bool
    let multiplicity: Int
    let atoms: [Atom]
    let properties: [[String]]
    let warnings: [String]
    let sequences: [Sequence]
    let modes: [Mode]
    let orbitalSets: [OrbitalSet]
    let basis: Basis
    let volumes: [Volume]
    let fields: [Derived]

    var hasFields: Bool { !orbitalSets.isEmpty || !volumes.isEmpty }
    var hasMotion: Bool { !sequences.isEmpty || !modes.isEmpty }
    /// One electron in the field of one nucleus, solved exactly.
    var isHydrogenLike: Bool { orbitalSets.first?.hydrogenic ?? false }

    /// The file name without its extension, for exported files.
    var stem: String {
        let stem = (name as NSString).deletingPathExtension
        return stem.isEmpty ? "molecule" : stem
    }

    /// The densities, the potential and the volumes: what is shown besides single orbitals.
    var otherFields: [(title: String, choice: FieldChoice)] {
        volumes.enumerated().map { ($1.title, FieldChoice(kind: .volume, a: $0)) } + fields.compactMap { f in f.choice.map { (f.title, $0) } }
    }

    func title(of choice: FieldChoice) -> String {
        if choice.isOrbital {
            guard orbitalSets.indices.contains(choice.a), orbitalSets[choice.a].orbitals.indices.contains(choice.b) else { return "" }
            let set = orbitalSets[choice.a], orbital = set.orbitals[choice.b]
            if set.hydrogenic { return orbital.label }
            return (set.natural ? "Natural orbital " : "Orbital ") + "\(orbital.number)" + (orbital.label.isEmpty ? "" : " (\(orbital.label))")
        }
        return otherFields.first { $0.choice == choice }?.title ?? ""
    }

    /// The field that "HOMO", "LUMO+1", "5", "density", "spin", "potential" … stands for (as on the command line of the Linux
    /// application); "": what is shown first.
    func field(named name: String, set wanted: Int? = nil) -> FieldChoice? {
        let name = name.lowercased().replacingOccurrences(of: "−", with: "-")
        if name == "none" { return nil }
        let kinds: [String: FieldChoice.Kind] = ["density": .density, "spin": .spin, "potential": .potential, "volume": .volume]
        if let kind = kinds[name] { return otherFields.first { $0.choice.kind == kind }?.choice }
        if name.isEmpty, !volumes.isEmpty { return FieldChoice(kind: .volume, a: 0) }
        let set = wanted ?? 0
        guard orbitalSets.indices.contains(set) else { return nil }
        if name.isEmpty { return .orbital(set, orbitalSets[set].home) }
        let found = orbitalSets[set].orbitals.firstIndex {
            $0.label.lowercased().replacingOccurrences(of: "−", with: "-") == name || String($0.number) == name
        }
        return found.map { .orbital(set, $0) }
    }

    /// The rows of the page Molecule.
    var facts: [(name: String, value: String)] {
        var rows: [(String, String)] = []
        if title != formula { rows.append(("Formula", formula)) }
        rows.append(("Atoms", "\(atoms.count)"))
        if hasCharge && !isHydrogenLike {
            rows.append(("Charge", charge > 0 ? "+\(charge)" : fixed(Double(charge), 0)))
            let names = ["", "singlet", "doublet", "triplet", "quartet", "quintet", "sextet", "septet"]
            rows.append(("Multiplicity", "\(multiplicity)" + (names.indices.contains(multiplicity) && multiplicity > 0 ? " (\(names[multiplicity]))" : "")))
        }
        rows.append(("Level", level))
        for p in properties where p.count == 2 { rows.append((p[0], p[1])) }
        if basis.functions > 0 { rows.append(("Basis functions", "\(basis.functions)")) }
        rows.append(("Format", format))
        if program != "ΨView" { rows.append(("Program", program)) }
        return rows.filter { !$0.1.isEmpty }.map { (name: $0.0, value: $0.1) }
    }
}

/// A number with a fixed number of decimals, a decimal point and a true minus sign, as in ΨLab.
nonisolated func fixed(_ x: Double, _ decimals: Int) -> String {
    let s = String(format: "%.\(decimals)f", locale: Locale(identifier: "en_US_POSIX"), x)
    // no "−0.000"
    if s.hasPrefix("-"), !s.contains(where: { ("1"..."9").contains($0) }) { return String(s.dropFirst()) }
    return s.replacingOccurrences(of: "-", with: "−")
}

/// An isovalue with three significant digits or so.
nonisolated func formatLevel(_ x: Double) -> String {
    let pattern = x < 0.001 ? "%.2e" : (x < 0.1 ? "%.4f" : "%.3f")
    return String(format: pattern, locale: Locale(identifier: "en_US_POSIX"), x).replacingOccurrences(of: "-", with: "−")
}
