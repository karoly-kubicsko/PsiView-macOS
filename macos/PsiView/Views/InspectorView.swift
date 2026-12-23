//
//  InspectorView.swift
//  PsiView
//
//  The panel on the right: the surface, the slice, how molecule and scene are drawn; in the grouped rows of ΨLab's sidebar.
//

import SwiftUI

struct InspectorView: View {
    @Bindable var model: ViewerModel

    private var showsField: Bool { model.info?.hasFields == true && model.choice != nil }
    private var isPotential: Bool { model.choice?.kind == .potential }

    var body: some View {
        Form {
            if showsField {
                surface
                slice
            }
            molecule
            scene
        }
        .formStyle(.grouped)
        .scrollContentBackground(.hidden)
        .controlSize(.small)
        .font(.system(size: 13))
    }

    // MARK: the surface

    private var surface: some View {
        Section("Surface") {
            VStack(spacing: 4) {
                HStack {
                    Text("Isovalue")
                    Spacer()
                    if model.isComputing { ProgressView().controlSize(.mini).accessibilityLabel("Computing") }
                    LevelField(level: model.level) { model.setLevel(byHand: $0) }
                }
                Slider(value: $model.levelExponent, in: model.levelRange).labelsHidden().accessibilityLabel("Isovalue")
            }
            VStack(alignment: .leading, spacing: 6) {
                Note(model.surfaceNote)
                HStack(spacing: 6) {
                    Text("Enclose").font(.system(size: 11)).foregroundStyle(.secondary)
                    ForEach([0.5, 0.8, 0.9, 0.95], id: \.self) { share in
                        Button("\(Int(share * 100)) %") { model.enclose(share) }
                            .font(.system(size: 11))
                            .frame(maxWidth: .infinity)
                            .help("The surface that encloses this share of the density")
                    }
                }
                .buttonStyle(.bordered)
            }
            Picker("Look", selection: $model.style.surface) {
                ForEach(ViewerStyle.Surface.allCases) { Text($0.title).tag($0) }
            }
            .pickerStyle(.segmented)
            .labelsHidden()
            if model.style.surface == .glass {
                LabeledContent("Opacity") { Slider(value: $model.style.opacity, in: 0.1...1).labelsHidden().accessibilityLabel("Opacity") }
            }
            if isPotential { potentialScale } else { colours }
        }
    }

    private var colours: some View {
        HStack(spacing: 6) {
            ForEach(Palette.all) { palette in
                Button { model.style.palette = palette.id } label: {
                    HStack(spacing: -3) {
                        Circle().fill(Color(palette.positive)).frame(width: 14, height: 14)
                        Circle().fill(Color(palette.negative)).frame(width: 14, height: 14)
                    }
                    .padding(4)
                    .overlay(Capsule().strokeBorder(Color.primary.opacity(model.style.palette == palette.id ? 0.5 : 0), lineWidth: 2))
                    .contentShape(Capsule())
                }
                .buttonStyle(.plain)
                .help(palette.name)
                .accessibilityLabel(palette.name)
                .accessibilityAddTraits(model.style.palette == palette.id ? .isSelected : [])
            }
            Spacer(minLength: 0)
            Button { model.style.swapColours.toggle() } label: { Image(systemName: "arrow.left.arrow.right") }
                .buttonStyle(.borderless)
                .help("Exchange the colours: the sign of an orbital is arbitrary")
                .accessibilityLabel("Exchange the colours")
        }
    }

    private var potentialScale: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text("Potential on the surface")
            LinearGradient(colors: stride(from: -1.0, through: 1.0, by: 0.1).map { Color(Palette.potentialColour($0)) }, startPoint: .leading, endPoint: .trailing)
                .frame(height: 10)
                .clipShape(Capsule())
            HStack {
                Text("−" + fixed(model.paintRange, 3))
                Spacer()
                Text("Eₕ/e")
                Spacer()
                Text("+" + fixed(model.paintRange, 3))
            }
            .font(.system(size: 11))
            .monospacedDigit()
            .foregroundStyle(.secondary)
            Slider(value: Binding { log10(model.paintRange) } set: { model.paintRange = pow(10, $0) }, in: log10(0.005)...log10(0.3)).labelsHidden().accessibilityLabel("Range of the colours")
        }
    }

    // MARK: the slice

    private var slice: some View {
        Section("Slice") {
            Toggle("Contours in a plane", isOn: $model.sliceIsOn)
            if model.sliceIsOn {
                Picker("Plane", selection: $model.slicePlane) {
                    ForEach(0..<4, id: \.self) { k in Text(model.planeNames[k]).tag(k).selectionDisabled(k == 3 && model.selection.count < 3) }
                }
                LabeledContent("Offset") {
                    // comes to rest in the middle
                    Slider(value: Binding { model.sliceOffset } set: { model.sliceOffset = abs($0) < 0.12 ? 0 : $0 }, in: -6...6).labelsHidden().accessibilityLabel("Offset")
                }
                if !model.sliceNote.isEmpty { Note(model.sliceNote) }
                Button("Look at It Face On") { model.faceSlice() }.buttonStyle(.borderless).foregroundStyle(.tint)
            }
        }
    }

    // MARK: molecule and scene

    private var molecule: some View {
        Section("Molecule") {
            Picker("Style", selection: $model.style.representation) { ForEach(ViewerStyle.Representation.allCases) { Text($0.title).tag($0) } }
            LabeledContent("Atoms") { Slider(value: $model.style.atomScale, in: 0.4...2).labelsHidden().accessibilityLabel("Size of the atoms") }
            LabeledContent("Bonds") { Slider(value: $model.style.bondScale, in: 0.4...2).labelsHidden().accessibilityLabel("Width of the bonds") }
            Picker("Labels", selection: $model.style.labels) { ForEach(ViewerStyle.Labels.allCases) { Text($0.title).tag($0) } }
            Toggle("Bond lengths", isOn: $model.style.bondLengths)
            Toggle("Multiple bonds", isOn: $model.style.multipleBonds)
            Toggle("Hydrogen atoms", isOn: $model.style.hydrogens)
        }
    }

    private var scene: some View {
        Section("Scene") {
            Picker("Background", selection: $model.style.background) { ForEach(ViewerStyle.Background.allCases) { Text($0.title).tag($0) } }
            Toggle("Perspective", isOn: $model.style.perspective)
            Toggle("Depth cue", isOn: $model.style.depthCue)
            Toggle("Soft shadows", isOn: $model.style.occlusion)
            Toggle("Outlines", isOn: $model.style.outlines)
            Toggle("Axes", isOn: $model.style.axes)
        }
    }
}

/// The isovalue as a number that can be typed, with a decimal point or a decimal comma.
private struct LevelField: View {
    let level: Double
    let commit: (Double) -> Void
    @State private var text = ""
    @FocusState private var isFocused: Bool

    var body: some View {
        TextField("Isovalue", text: $text)
            .labelsHidden()
            .textFieldStyle(.roundedBorder)
            .multilineTextAlignment(.trailing)
            .monospacedDigit()
            .frame(width: 76)
            .focused($isFocused)
            .onSubmit(take)
            .onAppear { text = formatLevel(level) }
            .onChange(of: level) { _, new in if !isFocused { text = formatLevel(new) } }
            .onChange(of: isFocused) { _, focused in if !focused { text = formatLevel(level) } }
    }

    private func take() {
        let number = Double(text.replacingOccurrences(of: ",", with: ".").replacingOccurrences(of: "−", with: "-").trimmingCharacters(in: .whitespaces))
        if let number, number > 0 { commit(number) }
        isFocused = false
        text = formatLevel(number.flatMap { $0 > 0 ? $0 : nil } ?? level)
    }
}

extension Color {
    init(_ rgb: SIMD3<Float>) { self.init(.sRGB, red: Double(rgb.x), green: Double(rgb.y), blue: Double(rgb.z)) }
}
