//
//  AppearanceChoice.swift
//  PsiView
//
//  The appearance of the application: that of the system, light or dark, as in ΨLab. Kept in the user defaults under
//  `appearanceChoice`, so that it can be given at the start: open ΨView.app --args -appearanceChoice dark
//

import SwiftUI

enum AppearanceChoice: String, CaseIterable, Identifiable {
    case system, light, dark

    static let storageKey = "appearanceChoice"

    var id: String { rawValue }
    var title: String { rawValue.capitalized }
    /// nil: follow the system
    var colorScheme: ColorScheme? {
        switch self {
        case .system: nil
        case .light: .light
        case .dark: .dark
        }
    }
}
