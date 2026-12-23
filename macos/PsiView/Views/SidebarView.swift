//
//  SidebarView.swift
//  PsiView
//
//  The sidebar: the molecule, its orbitals, its motion. The switch at its top is that of ΨLab.
//

import SwiftUI

struct SidebarView: View {
    let model: ViewerModel

    var body: some View {
        Group {
            if let info = model.info {
                switch model.page {
                case .molecule: MoleculePage(model: model, info: info)
                case .orbitals: OrbitalsPage(model: model, info: info)
                case .motion: MotionPage(model: model, info: info)
                }
            } else {
                Color.clear
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .environment(\.sidebarRowSize, .small)
        .toolbar(removing: model.isWelcome ? .sidebarToggle : nil)
        .safeAreaInset(edge: .top, spacing: 0) {
            CapsulePicker(label: "Page", choices: ViewerModel.Page.allCases.map { ($0, $0.title) }, selected: model.page) { model.select(page: $0) }
                .padding(.horizontal, 14)
                .padding(.top, 6)
                .padding(.bottom, 6)
        }
    }
}

/// Small grey text under or instead of something.
struct Note: View {
    let text: String
    init(_ text: String) { self.text = text }

    var body: some View {
        // no fixed height: proposed a narrow width, a long text would make the whole window taller than the screen
        Text(text)
            .font(.system(size: 11))
            .foregroundStyle(.secondary)
            .frame(maxWidth: .infinity, alignment: .leading)
            .textSelection(.enabled)
    }
}

// MARK: - molecule

private struct MoleculePage: View {
    @Bindable var model: ViewerModel
    let info: DocumentInfo

    private var selectedAtom: Binding<Int?> {
        Binding { model.selection.last } set: { model.select(atom: $0) }
    }

    var body: some View {
        List(selection: selectedAtom) {
            Section("Molecule") {
                ForEach(info.facts, id: \.name) { fact in
                    HStack(alignment: .firstTextBaseline) {
                        Text(fact.name).foregroundStyle(.secondary)
                        Spacer(minLength: 12)
                        Text(fact.value).monospacedDigit().multilineTextAlignment(.trailing).textSelection(.enabled)
                    }
                    .help(fact.value)
                }
                if info.isHydrogenLike {
                    Stepper(value: $model.nuclearCharge, in: 1...54) {
                        HStack {
                            Text("Nuclear charge Z").foregroundStyle(.secondary)
                            Spacer()
                            Text(verbatim: "\(model.nuclearCharge)").monospacedDigit()
                        }
                    }
                }
                ForEach(info.warnings, id: \.self) { warning in
                    Label(warning, systemImage: "exclamationmark.triangle").font(.system(size: 11)).foregroundStyle(.orange)
                }
            }
            .selectionDisabled()
            Section("Coordinates (Å)") {
                ForEach(info.atoms.indices, id: \.self) { k in
                    AtomRow(atom: info.atoms[k]).tag(Optional(k))
                }
            }
        }
        .listStyle(.sidebar)
        .scrollContentBackground(.hidden)
    }
}

private struct AtomRow: View {
    let atom: DocumentInfo.Atom

    var body: some View {
        HStack(spacing: 4) {
            Text(atom.name).fontWeight(.medium).frame(width: 46, alignment: .leading)
            ForEach([atom.x, atom.y, atom.z].indices, id: \.self) { k in
                Text(fixed([atom.x, atom.y, atom.z][k], 4)).font(.system(size: 11)).monospacedDigit().foregroundStyle(.secondary).frame(maxWidth: .infinity, alignment: .trailing)
            }
        }
        .lineLimit(1)
        .accessibilityElement(children: .combine)
    }
}

// MARK: - orbitals

private struct OrbitalsPage: View {
    let model: ViewerModel
    let info: DocumentInfo

    private var set: DocumentInfo.OrbitalSet? { info.orbitalSets.indices.contains(model.orbitalSet) ? info.orbitalSets[model.orbitalSet] : nil }
    private var selected: Int? { model.choice.flatMap { $0.isOrbital && $0.a == model.orbitalSet ? $0.b : nil } }

    var body: some View {
        VStack(spacing: 0) {
            VStack(alignment: .leading, spacing: 8) {
                if !info.otherFields.isEmpty {
                    VStack(spacing: 2) {
                        ForEach(info.otherFields, id: \.choice) { field in
                            FieldRow(title: field.title, isSelected: model.choice == field.choice) { model.choose(model.choice == field.choice ? nil : field.choice) }
                        }
                    }
                }
                if let set {
                    if info.orbitalSets.count > 1 {
                        Picker("Orbitals", selection: Binding { model.orbitalSet } set: { model.choose(set: $0) }) {
                            ForEach(info.orbitalSets.indices, id: \.self) { Text(info.orbitalSets[$0].title).tag($0) }
                        }
                        .labelsHidden()
                    }
                    if !set.note.isEmpty { Note(set.note) }
                    if set.hasEnergies { LevelDiagram(set: set, selected: selected) { model.choose(.orbital(model.orbitalSet, $0)) } }
                } else if info.volumes.isEmpty {
                    Note("This file has no orbitals. ΨLab writes them into its output files (.out), Gaussian into formatted checkpoint files (.fchk), ORCA, Psi4 and others into Molden files.")
                }
            }
            .padding(.horizontal, 12)
            .padding(.top, 6)
            .padding(.bottom, 4)
            if let set { OrbitalList(set: set, selected: selected) { model.choose($0.map { .orbital(model.orbitalSet, $0) }) } } else { Spacer(minLength: 0) }
        }
    }
}

private struct FieldRow: View {
    let title: String
    let isSelected: Bool
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Text(title)
                .fontWeight(isSelected ? .semibold : .regular)
                .lineLimit(1)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.horizontal, 10)
                .padding(.vertical, 5)
                .background(isSelected ? AnyShapeStyle(Color.accentColor.opacity(0.24)) : AnyShapeStyle(Color.clear), in: RoundedRectangle(cornerRadius: 8))
                .contentShape(RoundedRectangle(cornerRadius: 8))
        }
        .buttonStyle(.plain)
        .accessibilityAddTraits(isSelected ? .isSelected : [])
    }
}

private struct OrbitalList: View {
    let set: DocumentInfo.OrbitalSet
    let selected: Int?
    let choose: (Int?) -> Void

    var body: some View {
        ScrollViewReader { reader in
            List(selection: Binding { selected } set: { if let k = $0 { choose(k) } }) {
                ForEach(set.orbitals.indices, id: \.self) { k in
                    OrbitalRow(orbital: set.orbitals[k], set: set, isSelected: k == selected).tag(Optional(k)).id(k)
                }
            }
            .listStyle(.sidebar)
            .scrollContentBackground(.hidden)
            .environment(\.defaultMinListRowHeight, 24)
            .onAppear { reader.scrollTo(selected ?? set.home, anchor: .center) }   // the frontier orbitals are what one looks for
            .onChange(of: selected) { _, k in if let k { withAnimation(.easeOut(duration: 0.2)) { reader.scrollTo(k) } } }
        }
    }
}

private struct OrbitalRow: View {
    let orbital: DocumentInfo.Orbital
    let set: DocumentInfo.OrbitalSet
    let isSelected: Bool

    private var isEmpty: Bool { orbital.occupation <= 0 && !set.hydrogenic }
    private var name: String { orbital.label.isEmpty ? orbital.symmetry : orbital.label }
    private var value: String {
        if let e = orbital.energy { return fixed(e * 27.211386245988, 3) }
        return set.natural ? fixed(orbital.occupation, 5) : ""
    }
    private var occupation: String {
        guard orbital.energy != nil, !set.hydrogenic else { return "" }
        return fixed(orbital.occupation, abs(orbital.occupation - orbital.occupation.rounded()) > 1e-3 ? 2 : 0)
    }

    var body: some View {
        HStack(spacing: 8) {
            Text(verbatim: "\(orbital.number)").foregroundStyle(.secondary).frame(minWidth: 24, alignment: .trailing)
            Text(name)
                .fontWeight(isSelected || orbital.isFrontier ? .semibold : .regular)
                .foregroundStyle(orbital.isFrontier && !isSelected ? Color.accentColor : Color.primary)
                .frame(maxWidth: .infinity, alignment: .leading)
            Text(value)
            Text(occupation).foregroundStyle(.secondary).frame(minWidth: 14, alignment: .trailing)
        }
        .monospacedDigit()
        .lineLimit(1)
        .opacity(isEmpty ? 0.75 : 1)
        .help(orbital.energy.map { "ε = \(fixed($0, 6)) Eₕ = \(fixed($0 * 27.211386245988, 4)) eV" } ?? name)
        .accessibilityElement(children: .combine)
    }
}

// MARK: - motion

private struct MotionPage: View {
    let model: ViewerModel
    let info: DocumentInfo
    @State private var shownSequence = 0

    var body: some View {
        VStack(spacing: 0) {
            VStack(alignment: .leading, spacing: 8) {
                if !info.sequences.isEmpty {
                    let k = min(model.sequence ?? shownSequence, info.sequences.count - 1)
                    if info.sequences.count > 1 {
                        Picker("Geometries", selection: Binding { k } set: { shownSequence = $0; model.showSequence($0, at: 0) }) {
                            ForEach(info.sequences.indices, id: \.self) { Text(info.sequences[$0].fullTitle).tag($0) }
                        }
                        .labelsHidden()
                    } else {
                        Heading(info.sequences[0].fullTitle)
                    }
                    EnergyChart(sequence: info.sequences[k], position: model.sequence == nil ? nil : model.position) { model.scrubOrShow(k, to: Double($0)) }
                }
                if !info.modes.isEmpty {
                    Heading("Normal modes").padding(.top, info.sequences.isEmpty ? 0 : 6)
                    SpectrumChart(modes: info.modes, selected: model.mode) { model.showMode($0) }
                    HStack(spacing: 8) {
                        Text("Mode").frame(maxWidth: .infinity, alignment: .leading).padding(.leading, 32)
                        Text("cm⁻¹")
                        Text("km/mol").frame(width: 52, alignment: .trailing)
                    }
                    .font(.system(size: 11, weight: .semibold))
                    .foregroundStyle(.secondary)
                    .padding(.horizontal, 6)
                }
                if !info.hasMotion {
                    Note("This file has one geometry and no normal modes. Optimisations, scans, trajectories and frequency calculations have more to show here.")
                }
            }
            .padding(.horizontal, 12)
            .padding(.top, 6)
            .padding(.bottom, 2)
            if info.modes.isEmpty { Spacer(minLength: 0) } else { modes }
        }
    }

    private var modes: some View {
        ScrollViewReader { reader in
            List(selection: Binding { model.mode } set: { if let k = $0 { model.showMode(k) } }) {
                ForEach(info.modes.indices, id: \.self) { k in
                    let mode = info.modes[k]
                    HStack(spacing: 8) {
                        Text(verbatim: "\(k + 1)").foregroundStyle(.secondary).frame(minWidth: 24, alignment: .trailing)
                        Text(mode.symmetry).foregroundStyle(.secondary).frame(maxWidth: .infinity, alignment: .leading)
                        Text(mode.number).foregroundStyle(mode.isImaginary ? Color.red : Color.primary)
                        Text(mode.irIntensity.map { fixed($0, 1) } ?? "").foregroundStyle(.secondary).frame(width: 52, alignment: .trailing)
                    }
                    .monospacedDigit()
                    .lineLimit(1)
                    .help(help(mode))
                    .accessibilityElement(children: .combine)
                    .tag(Optional(k))
                    .id(k)
                }
            }
            .listStyle(.sidebar)
            .scrollContentBackground(.hidden)
            .environment(\.defaultMinListRowHeight, 24)
            .onChange(of: model.mode) { _, k in if let k { reader.scrollTo(k) } }
        }
    }

    private func help(_ m: DocumentInfo.Mode) -> String {
        var lines = ["\(fixed(m.wavenumber, 2)) cm⁻¹"]
        if let i = m.irIntensity { lines.append("IR intensity \(fixed(i, 2)) km/mol") }
        if let r = m.reducedMass { lines.append("Reduced mass \(fixed(r, 4)) u") }
        if let f = m.forceConstant { lines.append("Force constant \(fixed(f, 4)) mdyn/Å") }
        return lines.joined(separator: "\n")
    }
}

private struct Heading: View {
    let text: String
    init(_ text: String) { self.text = text }
    var body: some View { Text(text).font(.system(size: 11, weight: .semibold)).foregroundStyle(.secondary).padding(.leading, 4) }
}
