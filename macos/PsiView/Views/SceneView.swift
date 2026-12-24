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

    private var showsPlayback: Bool { !model.isWelcome && (model.sequence != nil || model.mode != nil) }

    var body: some View {
        GeometryReader { geometry in
            let safe = geometry.safeAreaInsets
            // the molecule is centred in the part that nothing covers
            MoleculeView(model: model, insets: Insets(left: safe.leading, top: safe.top, right: safe.trailing, bottom: safe.bottom + (showsPlayback ? 66 : 8)))
                .ignoresSafeArea()
        }
        .overlay(alignment: .top) { MeasurementArea(model: model).padding(.top, 10) }
        .overlay(alignment: .bottom) {
            VStack(spacing: 0) {
                PictureArea(model: model)
                if let notice = model.notice {
                    Text(notice).padding(.horizontal, 16).padding(.vertical, 8).glassCapsule().padding(.bottom, 10).transition(.opacity)
                }
                PlaybackArea(model: model)
            }
            .padding(.bottom, 16)
        }
        .overlay {
            if model.isWelcome { WelcomeView(model: model).transition(.opacity) }
        }
        .animation(.easeOut(duration: 0.2), value: model.notice)
        .animation(.easeOut(duration: 0.25), value: model.isWelcome)
    }
}

// The bars get what they show as values: one that fades out goes on showing what it did, while the model has changed already.

// MARK: - measuring

private struct MeasurementArea: View {
    let model: ViewerModel

    private var text: String? {
        if model.isWelcome { return nil }
        if !model.measurement.isEmpty { return model.measurement }
        let kept = model.keptMeasurements
        return kept > 0 ? "\(kept) measurement\(kept == 1 ? "" : "s") kept" : nil
    }

    var body: some View {
        let text = text
        ZStack {
            if let text { MeasurementBar(model: model, text: text, canBeKept: model.selection.count >= 2).transition(.opacity) }
        }
        .animation(.easeOut(duration: 0.2), value: text != nil)
    }
}

private struct MeasurementBar: View {
    let model: ViewerModel
    let text: String
    let canBeKept: Bool

    var body: some View {
        HStack(spacing: 8) {
            Text(text)
                .font(.system(size: 13, weight: .semibold))
                .monospacedDigit()
                .textSelection(.enabled)
            if canBeKept {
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

// MARK: - a picture in the making

private struct PictureArea: View {
    let model: ViewerModel

    var body: some View {
        let progress = model.pictureProgress
        ZStack {
            if let progress { PictureBar(progress: progress) { model.stopPicture() }.padding(.bottom, 10).transition(.opacity) }
        }
        .animation(.easeOut(duration: 0.2), value: progress != nil)
    }
}

private struct PictureBar: View {
    let progress: Double
    let stop: () -> Void

    var body: some View {
        HStack(spacing: 10) {
            Text("Making the picture")
            ProgressView(value: progress.clamped(to: 0...1)).progressViewStyle(.linear).frame(width: 170).accessibilityLabel("Progress of the picture")
            Button(action: stop) { Image(systemName: "xmark") }.help("Stop").accessibilityLabel("Stop the picture")
        }
        .buttonStyle(.borderless)
        .controlSize(.small)
        .padding(.leading, 16)
        .padding(.trailing, 12)
        .padding(.vertical, 8)
        .glassCapsule()
    }
}

// MARK: - playback

/// What the playback bar shows.
private struct Playback {
    let isPlaying: Bool
    let caption: String
    /// The place in a sequence and that of its last geometry; nil: a normal mode.
    var place: (now: Double, last: Double)?
}

private struct PlaybackArea: View {
    let model: ViewerModel

    private var playback: Playback? {
        guard !model.isWelcome, let info = model.info else { return nil }
        if let k = model.sequence, info.sequences.indices.contains(k) {
            let sequence = info.sequences[k], position = model.position
            return Playback(isPlaying: model.isPlaying, caption: sequence.caption(Int(position.rounded())), place: (position, Double(max(sequence.frames.count - 1, 1))))
        }
        if let k = model.mode, info.modes.indices.contains(k) { return Playback(isPlaying: model.isPlaying, caption: info.modes[k].number + " cm⁻¹") }
        return nil
    }

    var body: some View {
        let playback = playback
        ZStack {
            if let playback { PlaybackBar(model: model, playback: playback).transition(.opacity) }
        }
        .animation(.easeOut(duration: 0.2), value: playback != nil)
    }
}

private struct PlaybackBar: View {
    @Bindable var model: ViewerModel
    let playback: Playback

    var body: some View {
        HStack(spacing: 12) {
            Button { model.togglePlay() } label: { Image(systemName: playback.isPlaying ? "pause.fill" : "play.fill").frame(width: 18) }
                .help(playback.isPlaying ? "Pause (Space)" : "Play (Space)")
                .accessibilityLabel(playback.isPlaying ? "Pause" : "Play")
            if let place = playback.place {
                step(-1, "backward.frame.fill", "Previous geometry")
                step(1, "forward.frame.fill", "Next geometry")
                Slider(value: Binding { place.now } set: { model.scrub(to: $0) }, in: 0...place.last)
                    .frame(width: 190)
                    .accessibilityLabel("Geometry")
                Image(systemName: "gauge.with.dots.needle.67percent").foregroundStyle(.secondary).accessibilityHidden(true)
                Slider(value: Binding { log(model.speed) } set: { model.speed = exp($0) }, in: log(0.5)...log(30))
                    .frame(width: 70)
                    .help("Speed")
                    .accessibilityLabel("Speed")
            } else {
                Text("Amplitude").foregroundStyle(.secondary)
                Slider(value: $model.amplitude, in: 0.3...3).frame(width: 120).accessibilityLabel("Amplitude")
                Toggle("Arrows", isOn: $model.showsArrows).toggleStyle(.button)
            }
            Text(playback.caption).monospacedDigit().lineLimit(1).frame(width: 96, alignment: .leading)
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
}
