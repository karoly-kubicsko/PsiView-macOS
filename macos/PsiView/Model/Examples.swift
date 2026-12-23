//
//  Examples.swift
//  PsiView
//
//  The examples in the application (examples/, computed with ΨLab), listed in examples/index.json.
//

import Foundation

nonisolated struct Example: Decodable, Identifiable, Hashable, Sendable {
    let file: String
    let title: String
    let about: String
    /// What is shown first: an orbital, "potential", "spin", "mode" or "sequence".
    let show: String

    var id: String { file }
    var url: URL { Self.folder.appendingPathComponent(file) }

    static let folder = Bundle.main.resourceURL?.appendingPathComponent("examples") ?? URL(fileURLWithPath: "examples")
    static let all: [Example] = load(from: folder)

    static func load(from folder: URL) -> [Example] {
        guard let data = try? Data(contentsOf: folder.appendingPathComponent("index.json")) else { return [] }
        return (try? JSONDecoder().decode([Example].self, from: data)) ?? []
    }

    /// By its title or the name of its file, for launch arguments.
    static func named(_ name: String) -> Example? {
        all.first { $0.file == name || $0.file == name + ".out" || $0.title.lowercased() == name.lowercased() }
    }
}
