//
//  WelcomeView.swift
//  PsiView
//
//  The first page: open a file or look at an example. An orbital turns slowly behind the glass.
//

import AppKit
import SwiftUI

struct WelcomeView: View {
    let model: ViewerModel

    var body: some View {
        VStack(spacing: 10) {
            Image(nsImage: NSApp.applicationIconImage)
                .resizable()
                .frame(width: 104, height: 104)
                .accessibilityHidden(true)
            Text("ΨView").font(.system(size: 28, weight: .bold))
            Text("Molecules and orbitals in 3D").foregroundStyle(.secondary)
            Button("Open a File…") { FilePanels.open(in: model) }
                .prominentActionStyle()
                .controlSize(.large)
                .keyboardShortcut(.defaultAction)
                .padding(.top, 4)
            Text("Files of ΨLab, Gaussian, ORCA, Psi4 and others, or drop one here").font(.system(size: 11)).foregroundStyle(.secondary)
            LazyVGrid(columns: [GridItem(.flexible(), spacing: 8), GridItem(.flexible())], spacing: 8) {
                ForEach(Example.all.prefix(7)) { example in
                    tile(example.title, example.about) { model.open(example) }
                }
                tile("Hydrogen atom", "Every orbital, exactly") { model.showHydrogen() }
            }
            .padding(.top, 8)
        }
        .padding(28)
        .frame(width: 560)
        .glassPanel(cornerRadius: 30)
    }

    private func tile(_ title: String, _ about: String, _ action: @escaping () -> Void) -> some View {
        Button(action: action) {
            VStack(alignment: .leading, spacing: 1) {
                Text(title).fontWeight(.medium)
                Text(about).font(.system(size: 11)).foregroundStyle(.secondary)
            }
            .lineLimit(1)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.horizontal, 12)
            .padding(.vertical, 8)
            .background(Color.primary.opacity(0.05), in: RoundedRectangle(cornerRadius: 12))
            .contentShape(RoundedRectangle(cornerRadius: 12))
        }
        .buttonStyle(.plain)
        .accessibilityLabel(title)
        .accessibilityHint(about)
    }
}
