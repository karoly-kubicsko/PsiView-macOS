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

    private static func askWhere(_ name: String, type: UTType, title: String) -> URL? {
        let panel = NSSavePanel()
        panel.title = title
        panel.nameFieldStringValue = name
        panel.allowedContentTypes = [type]
        panel.isExtensionHidden = false
        return panel.runModal() == .OK ? panel.url : nil
    }

    /// Asks where to write and writes what `content` gives, which may take a while and is made in the background.
    private static func save(_ name: String, type: UTType, in model: ViewerModel, title: String, _ content: @escaping @Sendable () throws -> Data) {
        guard let url = askWhere(name, type: type, title: title) else { return }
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

    static func savePicture(of model: ViewerModel, _ options: PictureOptions) {
        guard let info = model.info else { return }
        let name = "\(info.stem).\(options.format.rawValue)", title = "Save the Picture"
        guard options.isSlow else {   // at once, by the graphics card
            do {
                let image = try picture(of: model, width: options.width, height: options.height, transparent: options.isTransparent)
                save(name, type: .png, in: model, title: title) { try png(image) }
            } catch {
                model.alert = "The picture could not be made. \(error.localizedDescription)"
            }
            return
        }
        guard let url = askWhere(name, type: options.format.type, title: title) else { return }
        model.makePicture(options, finish: { try $0.write(to: url, options: .atomic) }, done: { _ in model.tell("Saved “\(url.lastPathComponent)”") })
    }

    /// Puts the picture on the pasteboard.
    static func copyPicture(of model: ViewerModel, _ options: PictureOptions) {
        guard options.isSlow else {
            do {
                try put(png(picture(of: model, width: options.width, height: options.height, transparent: options.isTransparent)), as: options.format)
                model.tell("Copied the picture")
            } catch {
                model.alert = "The picture could not be made. \(error.localizedDescription)"
            }
            return
        }
        model.makePicture(options, done: { data in
            put(data, as: options.format)
            model.tell("Copied the picture")
        })
    }

    /// The picture as it is on the screen, twice as fine
    static func copyPicture(of model: ViewerModel) {
        let v = model.viewer.viewport, scale = 2 * (NSScreen.main?.backingScaleFactor ?? 2)
        copyPicture(of: model, PictureOptions(width: max(1, Int(v.freeWidth * scale)), height: max(1, Int(v.freeHeight * scale))))
    }

    private static func put(_ data: Data, as format: PictureOptions.Format) {
        let board = NSPasteboard.general
        board.clearContents()
        board.setData(data, forType: NSPasteboard.PasteboardType(format.type.identifier))
        // drawing programs also take the text of an SVG file
        if format == .svg { board.setString(String(decoding: data, as: UTF8.self), forType: .string) }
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
        let resolution = [kCGImagePropertyDPIWidth: PictureOptions.dotsPerInch, kCGImagePropertyDPIHeight: PictureOptions.dotsPerInch]
        CGImageDestinationAddImage(destination, image, resolution as CFDictionary)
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

extension PictureOptions.Format {
    var type: UTType {
        switch self {
        case .png: .png
        case .pdf: .pdf
        case .svg: .svg
        }
    }
}

/// Format, shape, size and background of a picture, before it is saved or copied.
struct PictureSheet: View {
    static let formatKey = "pictureFormat"

    let model: ViewerModel
    @Environment(\.dismiss) private var dismiss
    @AppStorage(PictureSheet.formatKey) private var format = PictureOptions.Format.png
    @AppStorage("pictureFollowsLight") private var followsLight = false
    @AppStorage("pictureShape") private var shape = Shape.screen
    @AppStorage("pictureHeight") private var height = 2160
    @AppStorage("pictureCentimetres") private var centimetres = 17.4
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
            case .screen: max(v.freeWidth, 1) / max(v.freeHeight, 1)
            case .square: 1
            case .fourThree: 4.0 / 3
            case .threeTwo: 1.5
            case .sixteenNine: 16.0 / 9
            }
        }
    }

    private var ratio: Double { shape.ratio(model.viewer.viewport) }
    /// A drawing of areas and lines: sharp at every size
    private var isDrawing: Bool { format != .png && !followsLight }

    private var options: PictureOptions {
        PictureOptions(format: format, followsLight: followsLight, isTransparent: isTransparent, width: max(1, Int((Double(height) * ratio).rounded())), height: height, centimetres: centimetres)
    }

    private var explanation: String {
        if followsLight { return format == .png ? "Follows the light: soft shadows, every translucent layer. Takes a while." : "The ray-traced picture, with the labels as letters above it. Takes a while." }
        switch format {
        case .png: return "Made by the graphics card, as on the screen."
        case .pdf: return "Areas, lines and letters, sharp at every size: for LaTeX, Word and print. Without soft shadows."
        case .svg: return "Areas, lines and letters, to be edited in Inkscape or Illustrator. Without soft shadows."
        }
    }

    var body: some View {
        VStack(spacing: 0) {
            CapsulePicker(label: "Format", choices: PictureOptions.Format.allCases.map { ($0, $0.title) }, selected: format) { format = $0 }
                .padding(.horizontal, 20)
                .padding(.top, 20)
            // always the same number of rows: the sheet keeps its size
            Form {
                Section {
                    Picker("Rendering", selection: $followsLight) {
                        Text(format == .png ? "Draw (fast)" : "Vector").tag(false)
                        Text("Ray (slow)").tag(true)
                    }
                    .pickerStyle(.segmented)
                    Picker("Shape", selection: $shape) { ForEach(Shape.allCases) { Text($0.title).tag($0) } }
                    if isDrawing {
                        Picker("Size", selection: $centimetres) {
                            ForEach([(8.4, "One column"), (17.4, "Two columns"), (25.4, "Slide")], id: \.0) { w, name in
                                Text(verbatim: "\(name) – \(fixed(w, 1)) × \(fixed(w / ratio, 1)) cm").tag(w)
                            }
                        }
                    } else {
                        Picker("Size", selection: $height) {
                            ForEach([(720, "Screen"), (1080, "Full HD"), (2160, "4K"), (3600, "Print")], id: \.0) { h, name in
                                Text(verbatim: "\(name) – \(Int((Double(h) * ratio).rounded())) × \(h)").tag(h)
                            }
                        }
                    }
                    Toggle("Transparent background", isOn: $isTransparent)
                }
            }
            .formStyle(.grouped)
            .scrollContentBackground(.hidden)
            .scrollDisabled(true)
            Note(explanation)
                .frame(height: 30, alignment: .topLeading)
                .padding(.horizontal, 30)
                .padding(.bottom, 14)
            HStack {
                Button("Cancel", role: .cancel) { dismiss() }.keyboardShortcut(.cancelAction).secondaryActionStyle()
                Spacer()
                Button("Copy") {
                    let options = options
                    dismiss()
                    FilePanels.copyPicture(of: model, options)
                }
                .help("Put the picture on the clipboard")
                .secondaryActionStyle()
                Button("Save…") {
                    let options = options
                    dismiss()
                    FilePanels.savePicture(of: model, options)
                }
                .keyboardShortcut(.defaultAction)
                .prominentActionStyle()
            }
            .padding([.horizontal, .bottom], 20)
        }
        .frame(width: 430)
        .fixedSize(horizontal: false, vertical: true)
    }
}
