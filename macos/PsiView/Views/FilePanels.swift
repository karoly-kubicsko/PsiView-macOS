//
//  FilePanels.swift
//  PsiView
//
//  Opening files, saving pictures and exporting, with the panels of the system.
//

import AppKit
import SwiftUI
import UniformTypeIdentifiers

enum FilePanels {
    static func open(in model: ViewerModel) {
        let panel = NSOpenPanel()
        panel.message = "A result of ΨLab, Gaussian, ORCA, Psi4 …, or a molecule"
        panel.allowedContentTypes = CoreDocument.fileExtensions.compactMap { UTType(filenameExtension: $0) }
        panel.allowsOtherFileTypes = true
        guard panel.runModal() == .OK, let url = panel.url else { return }
        open(url, in: model)
    }

    /// Shows a file and remembers it in File ▸ Open Recent.
    static func open(_ url: URL, in model: ViewerModel) {
        model.open(url) { RecentFiles.shared.add(url) }
    }

    // MARK: export

    /// Asks where to write and writes what `content` gives, which may take a while and is made in the background.
    private static func save(_ name: String, type: UTType, in model: ViewerModel, title: String, _ content: @escaping @Sendable () throws -> Data) {
        let panel = NSSavePanel()
        panel.title = title
        panel.nameFieldStringValue = name
        panel.allowedContentTypes = [type]
        panel.isExtensionHidden = false
        guard panel.runModal() == .OK, let url = panel.url else { return }
        Task {
            do {
                try await Task.detached(priority: .userInitiated) {
                    try content().write(to: url, options: .atomic)
                }.value
                model.tell("Saved “\(url.lastPathComponent)”")
            } catch {
                model.alert = "The file could not be written. \(error.localizedDescription)"
            }
        }
    }

    private static func type(_ fileExtension: String) -> UTType { UTType(filenameExtension: fileExtension, conformingTo: .data) ?? .data }

    static func exportXYZ(of model: ViewerModel, everyGeometry: Bool = false) {
        guard let info = model.info else { return }
        let text = model.xyz(everyGeometry: everyGeometry)
        save(info.stem + (everyGeometry ? "-all" : "") + ".xyz", type: type("xyz"), in: model, title: "Export the Geometry") { Data(text.utf8) }
    }

    static func exportCube(of model: ViewerModel) {
        guard let info = model.info, let source = model.cubeSource else { return }
        save(info.stem + ".cube", type: type("cube"), in: model, title: "Export as Cube File") { Data(source().utf8) }
    }

    static func exportOBJ(of model: ViewerModel) {
        guard let info = model.info, let surface = model.surface else { return }
        let palette = model.style.palette, swapped = model.style.swapColours, range = model.choice?.kind == .potential ? model.paintRange : 0
        save(info.stem + ".obj", type: type("obj"), in: model, title: "Export the Surface") { Data(surface.obj(palette: palette, swapColours: swapped, paintRange: range).utf8) }
    }

    static func savePicture(of model: ViewerModel, width: Int, height: Int, transparent: Bool) {
        guard let info = model.info else { return }
        do {
            let image = try picture(of: model, width: width, height: height, transparent: transparent)
            save(info.stem + ".png", type: .png, in: model, title: "Save the Picture") { try png(image) }
        } catch {
            model.alert = "The picture could not be made. \(error.localizedDescription)"
        }
    }

    static func copyPicture(of model: ViewerModel) {
        let v = model.viewer.viewport, scale = 2 * (NSScreen.main?.backingScaleFactor ?? 2)
        do {
            let image = try picture(of: model, width: Int(v.freeWidth * scale), height: Int(v.freeHeight * scale), transparent: false)
            let data = try png(image)
            NSPasteboard.general.clearContents()
            NSPasteboard.general.setData(data, forType: .png)
            model.tell("Copied the picture")
        } catch {
            model.alert = "The picture could not be made. \(error.localizedDescription)"
        }
    }

    static func picture(of model: ViewerModel, width: Int, height: Int, transparent: Bool) throws -> CGImage {
        guard let renderer = model.renderer else { throw RendererError(message: "Metal is not available.") }
        defer { model.redraw() }
        let largest = 16384.0, shrink = min(1, largest / Double(max(width, height)))
        return try renderer.picture(of: model.viewer, width: max(1, Int(Double(width) * shrink)), height: max(1, Int(Double(height) * shrink)), transparent: transparent)
    }

    nonisolated static func png(_ image: CGImage) throws -> Data {
        let data = NSMutableData()
        guard let destination = CGImageDestinationCreateWithData(data, UTType.png.identifier as CFString, 1, nil) else { throw RendererError(message: "The picture could not be written.") }
        CGImageDestinationAddImage(destination, image, nil)
        guard CGImageDestinationFinalize(destination) else { throw RendererError(message: "The picture could not be written.") }
        return data as Data
    }
}

/// The files of File ▸ Open Recent. The system keeps them, with the right to open them again.
@Observable
final class RecentFiles {
    static let shared = RecentFiles()
    private(set) var urls = NSDocumentController.shared.recentDocumentURLs

    func add(_ url: URL) {
        NSDocumentController.shared.noteNewRecentDocumentURL(url)
        urls = [url] + NSDocumentController.shared.recentDocumentURLs.filter { $0 != url }
    }

    func clear() {
        NSDocumentController.shared.clearRecentDocuments(nil)
        urls = []
    }
}

// MARK: - the picture

/// Shape, size and background of a picture, before it is saved.
struct PictureSheet: View {
    let model: ViewerModel
    @Environment(\.dismiss) private var dismiss
    @AppStorage("pictureShape") private var shape = Shape.screen
    @AppStorage("pictureHeight") private var height = 2160
    @AppStorage("pictureTransparent") private var isTransparent = false

    enum Shape: String, CaseIterable, Identifiable {
        case screen, square, fourThree, threeTwo, sixteenNine
        var id: String { rawValue }
        var title: String {
            switch self {
            case .screen: "As on the screen"
            case .square: "Square"
            case .fourThree: "4 : 3"
            case .threeTwo: "3 : 2"
            case .sixteenNine: "16 : 9"
            }
        }
        func ratio(_ v: CoreViewer.Viewport) -> Double {
            switch self {
            case .screen: v.freeWidth / max(v.freeHeight, 1)
            case .square: 1
            case .fourThree: 4.0 / 3
            case .threeTwo: 1.5
            case .sixteenNine: 16.0 / 9
            }
        }
    }

    private var width: Int { Int((Double(height) * shape.ratio(model.viewer.viewport)).rounded()) }

    var body: some View {
        VStack(spacing: 0) {
            Form {
                Section("Picture") {
                    Picker("Shape", selection: $shape) { ForEach(Shape.allCases) { Text($0.title).tag($0) } }
                    Picker("Size", selection: $height) {
                        ForEach([(720, "Screen"), (1080, "Full HD"), (2160, "4K"), (3600, "Print")], id: \.0) { h, name in
                            Text(verbatim: "\(name) – \(Int((Double(h) * shape.ratio(model.viewer.viewport)).rounded())) × \(h)").tag(h)
                        }
                    }
                    Toggle("Transparent background", isOn: $isTransparent)
                }
            }
            .formStyle(.grouped)
            .scrollContentBackground(.hidden)
            .scrollDisabled(true)
            HStack {
                Button("Cancel", role: .cancel) { dismiss() }.keyboardShortcut(.cancelAction).secondaryActionStyle()
                Spacer()
                Button("Save…") {
                    let size = (width, height)
                    dismiss()
                    FilePanels.savePicture(of: model, width: size.0, height: size.1, transparent: isTransparent)
                }
                .keyboardShortcut(.defaultAction)
                .prominentActionStyle()
            }
            .padding([.horizontal, .bottom], 20)
        }
        .frame(width: 400)
        .fixedSize(horizontal: false, vertical: true)
    }
}
