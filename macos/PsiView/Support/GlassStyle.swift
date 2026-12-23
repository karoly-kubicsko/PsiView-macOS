//
//  GlassStyle.swift
//  PsiView
//
//  Liquid Glass on macOS 26 and later, materials and standard styles on macOS 14 and 15: the style of ΨLab
//  (app/PsiLab/GlassStyle.swift). Glass is for controls and panels over the molecule.
//
//  This file needs the SDK of macOS 26 (Xcode 26): `#available` only protects at run time.
//

import AppKit
import SwiftUI

extension View {
    /// A panel of glass.
    @ViewBuilder
    func glassPanel(cornerRadius: CGFloat = 16) -> some View {
        if #available(macOS 26, *) {
            glassEffect(.regular, in: .rect(cornerRadius: cornerRadius))
        } else {
            background(.regularMaterial, in: RoundedRectangle(cornerRadius: cornerRadius))
                .overlay(RoundedRectangle(cornerRadius: cornerRadius).strokeBorder(Color.secondary.opacity(0.2), lineWidth: 1))
                .shadow(color: .black.opacity(0.12), radius: 14, y: 4)
        }
    }

    /// A capsule of glass, for the bars over the scene and the switch at the top of the sidebar.
    @ViewBuilder
    func glassCapsule(interactive: Bool = false) -> some View {
        if #available(macOS 26, *) {
            glassEffect(interactive ? .regular.interactive() : .regular, in: .capsule)
        } else {
            background(.regularMaterial, in: Capsule())
                .overlay(Capsule().strokeBorder(Color.secondary.opacity(0.2), lineWidth: 1))
        }
    }

    /// The main action of a page.
    @ViewBuilder
    func prominentActionStyle() -> some View {
        if #available(macOS 26, *) { buttonStyle(.glassProminent) } else { buttonStyle(.borderedProminent) }
    }

    /// The other actions.
    @ViewBuilder
    func secondaryActionStyle() -> some View {
        if #available(macOS 26, *) { buttonStyle(.glass) } else { buttonStyle(.bordered) }
    }

    /// The background of a chart in the sidebar, like the groups of a form.
    func groupPanel(cornerRadius: CGFloat = 12) -> some View {
        background(Color.primary.opacity(0.045), in: RoundedRectangle(cornerRadius: cornerRadius))
    }

    /// The scene reaches under the toolbar.
    @ViewBuilder
    func clearToolbar() -> some View {
        if #available(macOS 15, *) { toolbarBackgroundVisibility(.hidden, for: .windowToolbar) } else { toolbarBackground(.hidden, for: .windowToolbar) }
    }
}

/// Glass views that melt into each other when they are close, on macOS 26; before that only their content.
struct GlassGroup<Content: View>: View {
    var spacing: CGFloat = 12
    @ViewBuilder var content: () -> Content

    var body: some View {
        if #available(macOS 26, *) {
            GlassEffectContainer(spacing: spacing) { content() }
        } else {
            content()
        }
    }
}

/// A switch between a few choices, drawn like ΨLab's tab bar: a capsule of glass, the chosen one on a lighter capsule.
struct CapsulePicker<Value: Hashable>: View {
    let label: String
    let choices: [(value: Value, title: String)]
    let selected: Value
    let choose: (Value) -> Void
    @Namespace private var selection

    var body: some View {
        HStack(spacing: 2) {
            ForEach(choices, id: \.value) { choice in
                let isSelected = choice.value == selected
                Button { choose(choice.value) } label: {
                    Text(choice.title)
                        .font(.system(size: 13, weight: isSelected ? .semibold : .medium))
                        .foregroundStyle(isSelected ? Color.primary : Color.secondary)
                        .lineLimit(1)
                        .frame(maxWidth: .infinity)
                        .padding(.vertical, 6)
                        .padding(.horizontal, 8)
                        .background {
                            if isSelected {
                                Capsule().fill(Color.primary.opacity(0.13)).matchedGeometryEffect(id: "selected", in: selection)
                            }
                        }
                        .contentShape(Capsule())
                }
                .buttonStyle(.plain)
                .accessibilityLabel(choice.title)
                .accessibilityAddTraits(isSelected ? .isSelected : [])
            }
        }
        .animation(.snappy(duration: 0.25), value: selected)
        .padding(3)
        .glassCapsule()
        .accessibilityElement(children: .contain)
        .accessibilityLabel(label)
    }
}
