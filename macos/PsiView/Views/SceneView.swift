//
//  SceneView.swift
//  PsiView
//
//  The molecule, from edge to edge under the sidebar and the toolbar, with bars of glass over it: the measurement above,
//  playback below.
//

import SwiftUI

struct SceneView: View {
    let model: ViewerModel
    @State private var barHeight = 0.0

    private var showsPlayback: Bool { !model.isWelcome && (model.sequence != nil || model.mode != nil) }
    private var showsMeasurement: Bool { !model.isWelcome && (!model.measurement.isEmpty || model.keptMeasurements > 0) }

    var body: some View {
        GeometryReader { geometry in
            let safe = geometry.safeAreaInsets
            // the molecule is centred in the part that nothing covers
            MoleculeView(model: model, insets: Insets(left: safe.leading, top: safe.top, right: safe.trailing, bottom: safe.bottom + (showsPlayback ? 66 : 8)))
                .ignoresSafeArea()
        }
        .overlay(alignment: .top) {
            if showsMeasurement { MeasurementBar(model: model).padding(.top, 10).transition(.opacity) }
        }
        .overlay(alignment: .bottom) {
            VStack(spacing: 10) {
                if let notice = model.notice {
                    Text(notice).padding(.horizontal, 16).padding(.vertical, 8).glassCapsule().transition(.opacity)
                }
                if showsPlayback { PlaybackBar(model: model).transition(.opacity) }
            }
            .padding(.bottom, 16)
        }
        .overlay {
            if model.isWelcome { WelcomeView(model: model).transition(.opacity) }
        }
        .animation(.easeOut(duration: 0.2), value: showsPlayback)
        .animation(.easeOut(duration: 0.2), value: showsMeasurement)
        .animation(.easeOut(duration: 0.2), value: model.notice)
        .animation(.easeOut(duration: 0.25), value: model.isWelcome)
    }
}

// MARK: - measuring

private struct MeasurementBar: View {
    let model: ViewerModel

    var body: some View {
        HStack(spacing: 8) {
            Text(model.measurement.isEmpty ? "\(model.keptMeasurements) measurement\(model.keptMeasurements == 1 ? "" : "s") kept" : model.measurement)
                .font(.system(size: 13, weight: .semibold))
                .monospacedDigit()
                .textSelection(.enabled)
            if model.selection.count >= 2 {
                Button { model.keepMeasurement() } label: { Image(systemName: "pin") }
                    .help("Keep this measurement (K)")
                    .accessibilityLabel("Keep this measurement")
            }
            Button { model.clearMeasurements() } label: { Image(systemName: "xmark") }
                .help("Clear measurements (Escape)")
                .accessibilityLabel("Clear measurements")
        }
        .buttonStyle(.borderless)
        .padding(.leading, 16)
        .padding(.trailing, 12)
        .padding(.vertical, 8)
        .glassCapsule()
    }
}

// MARK: - playback

private struct PlaybackBar: View {
    @Bindable var model: ViewerModel

    var body: some View {
        HStack(spacing: 12) {
            Button { model.togglePlay() } label: { Image(systemName: model.isPlaying ? "pause.fill" : "play.fill").frame(width: 18) }
                .help(model.isPlaying ? "Pause (Space)" : "Play (Space)")
                .accessibilityLabel(model.isPlaying ? "Pause" : "Play")
            if let k = model.sequence, let sequence = model.info?.sequences[k] {
                step(-1, "backward.frame.fill", "Previous geometry")
                step(1, "forward.frame.fill", "Next geometry")
                Slider(value: Binding { model.position } set: { model.scrub(to: $0) }, in: 0...Double(max(sequence.frames.count - 1, 1)))
                    .frame(width: 190)
                    .accessibilityLabel("Geometry")
                Image(systemName: "gauge.with.dots.needle.67percent").foregroundStyle(.secondary).accessibilityHidden(true)
                Slider(value: Binding { log(model.speed) } set: { model.speed = exp($0) }, in: log(0.5)...log(30))
                    .frame(width: 70)
                    .help("Speed")
                    .accessibilityLabel("Speed")
                caption(sequence.caption(Int(model.position.rounded())))
            } else if let k = model.mode, let mode = model.info?.modes[k] {
                Text("Amplitude").foregroundStyle(.secondary)
                Slider(value: $model.amplitude, in: 0.3...3).frame(width: 120).accessibilityLabel("Amplitude")
                Toggle("Arrows", isOn: $model.showsArrows).toggleStyle(.button)
                caption(mode.number + " cm⁻¹")
            }
        }
        .buttonStyle(.borderless)
        .controlSize(.small)
        .padding(.horizontal, 18)
        .padding(.vertical, 10)
        .glassCapsule()
        .accessibilityElement(children: .contain)
        .accessibilityLabel("Playback")
    }

    private func step(_ by: Int, _ symbol: String, _ label: String) -> some View {
        Button { model.step(by) } label: { Image(systemName: symbol) }.help(label).accessibilityLabel(label)
    }

    private func caption(_ s: String) -> some View {
        Text(s).monospacedDigit().lineLimit(1).frame(width: 96, alignment: .leading)
    }
}
