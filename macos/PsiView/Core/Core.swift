//
//  Core.swift
//  PsiView
//
//  The portable core (core/include/psiview_c.h) in Swift: documents, functions in space, surfaces and slices. They never
//  change once they exist, so they may be made and used on any thread; the viewer itself belongs to the main actor
//  (CoreViewer.swift).
//

import Foundation

/// A message of the core, written for the user.
nonisolated struct CoreError: LocalizedError, Equatable {
    let message: String
    var errorDescription: String? { message }
}

/// Takes over a text of the core.
nonisolated func text(from pointer: UnsafeMutablePointer<CChar>?) -> String {
    guard let pointer else { return "" }
    defer { pv_string_free(pointer) }
    return String(cString: pointer)
}

/// Runs a function of the core that returns an object or nil with a message. Nil without a message: it was cancelled.
nonisolated private func created(_ body: (UnsafeMutablePointer<UnsafeMutablePointer<CChar>?>) -> OpaquePointer?) throws -> OpaquePointer {
    var message: UnsafeMutablePointer<CChar>?
    if let object = body(&message) { return object }
    guard message != nil else { throw CancellationError() }
    throw CoreError(message: text(from: message))
}

/// Lets a computation of the core be stopped from another thread.
nonisolated final class CoreTask: @unchecked Sendable {
    fileprivate let handle = pv_task_create()
    deinit { pv_task_free(handle) }
    func cancel() { pv_task_cancel(handle) }
    var isCancelled: Bool { pv_task_cancelled(handle) }
    /// How far a picture has got, from 0 to 1.
    var progress: Double { pv_task_progress(handle) }
}

/// What can be shown as a surface or a slice.
nonisolated struct FieldChoice: Hashable, Sendable {
    enum Kind: Int32, Sendable {
        case orbital = 0, density, spin, potential, volume
    }
    var kind: Kind
    /// Orbital: the set. Volume: its number. Densities: the set they are made from (-1: the canonical orbitals).
    var a: Int
    /// Orbital: its place in the set.
    var b = 0

    static func orbital(_ set: Int, _ number: Int) -> FieldChoice { FieldChoice(kind: .orbital, a: set, b: number) }
    var isOrbital: Bool { kind == .orbital }
}

/// The content of a file.
nonisolated final class CoreDocument: @unchecked Sendable {
    let handle: OpaquePointer
    let info: DocumentInfo

    private init(_ handle: OpaquePointer) throws {
        self.handle = handle
        do {
            info = try JSONDecoder().decode(DocumentInfo.self, from: Data(text(from: pv_document_json(handle)).utf8))
        } catch {
            pv_document_free(handle)
            throw error
        }
    }

    convenience init(contentsOf url: URL) throws {
        try self.init(created { pv_document_open(url.path, $0) })
    }

    convenience init(text content: String, name: String) throws {
        let bytes = Array(content.utf8)
        try self.init(created { message in
            bytes.withUnsafeBufferPointer { buffer in
                buffer.withMemoryRebound(to: CChar.self) { pv_document_read($0.baseAddress, $0.count, name, message) }
            }
        })
    }

    /// The orbitals of one electron and a nucleus with the charge Z.
    convenience init(hydrogenLike Z: Int, shells: Int = 7) throws {
        guard let handle = pv_document_hydrogen(Int32(Z), Int32(shells)) else { throw CoreError(message: "There is not enough memory.") }
        try self.init(handle)
    }

    deinit { pv_document_free(handle) }

    /// A geometry as XYZ text; frame -1: every frame of the sequence.
    func xyz(sequence: Int, frame: Int) -> String { text(from: pv_document_xyz(handle, Int32(sequence), Int32(frame))) }

    /// The file extensions ΨView opens.
    static let fileExtensions = String(cString: pv_file_extensions()).split(separator: " ").map(String.init)
}

/// A function in space with a survey of its values.
nonisolated final class CoreField: @unchecked Sendable {
    let handle: OpaquePointer
    let choice: FieldChoice

    init(_ document: CoreDocument, _ choice: FieldChoice, task: CoreTask? = nil) throws {
        self.choice = choice
        handle = try created { pv_field_create(document.handle, choice.kind.rawValue, Int32(choice.a), Int32(choice.b), task?.handle, $0) }
    }
    deinit { pv_field_free(handle) }

    var isSigned: Bool { pv_field_signed(handle) }
    var largest: Double { pv_field_largest(handle) }
    var defaultLevel: Double { pv_field_default_level(handle) }
    /// The share of the density inside the isosurface at a level; nil: unknown.
    func enclosed(at level: Double) -> Double? {
        let share = pv_field_enclosed(handle, level)
        return share.isFinite ? share : nil
    }
    func level(enclosing share: Double) -> Double? {
        let level = pv_field_level_for(handle, share)
        return level.isFinite && level > 0 ? level : nil
    }
    /// As a Gaussian cube file.
    func cube(_ document: CoreDocument, points: Int, title: String, orbital: Int) -> String {
        text(from: pv_field_cube(document.handle, handle, Int32(points), title, Int32(orbital), nil))
    }
}

/// The isosurfaces of a function at plus and minus a level.
nonisolated final class CoreSurface: @unchecked Sendable {
    let handle: OpaquePointer

    /// `paint`: the function that colours it (nil: the sign).
    init(_ field: CoreField, level: Double, points: Int, paint: CoreField? = nil, task: CoreTask? = nil) throws {
        handle = try created { pv_surface_create(field.handle, level, Int32(points), paint?.handle, task?.handle, $0) }
    }
    deinit { pv_surface_free(handle) }

    var triangleCount: Int { Int(pv_surface_triangles(handle)) }

    /// As a Wavefront OBJ file with a colour at every vertex; `paintRange`: of a painted surface, else 0.
    func obj(palette: Int, swapColours: Bool, paintRange: Double) -> String {
        text(from: pv_surface_obj(handle, Int32(palette), swapColours, paintRange))
    }
}

/// What a surface shows, in a sentence or two. `drawn` is the function whose isosurface it is: for a potential the density it
/// is painted on.
nonisolated func surfaceNote(drawn: CoreField, shown: FieldChoice, level: Double, surface: CoreSurface?) -> String {
    text(from: pv_surface_note(drawn.handle, shown.kind.rawValue, Int32(shown.a), Int32(shown.b), level, surface?.handle))
}

/// A plane in space: centre, two directions, half the width of the part that is drawn.
nonisolated struct SlicePlane: Sendable {
    var numbers = [Double](repeating: 0, count: 10)
}

/// The values of a function on a plane.
nonisolated final class CoreSlice: @unchecked Sendable {
    let handle: OpaquePointer

    init(_ field: CoreField, plane: SlicePlane, size: Int, task: CoreTask? = nil) throws {
        handle = try created { message in plane.numbers.withUnsafeBufferPointer { pv_slice_compute(field.handle, $0.baseAddress, Int32(size), task?.handle, message) } }
    }
    deinit { pv_slice_free(handle) }

    /// Why there is no contour line in it; "" if there are some.
    func note(level: Double) -> String { text(from: pv_slice_note(handle, level)) }
}

/// How a picture is made and what it is saved as.
nonisolated struct PictureOptions: Sendable {
    enum Format: String, CaseIterable, Identifiable, Sendable {
        case png, pdf, svg
        var id: String { rawValue }
        var title: String { rawValue.uppercased() }
        fileprivate var number: Int { [Format.png: PV_PICTURE_PNG, .pdf: PV_PICTURE_PDF, .svg: PV_PICTURE_SVG][self]! }
    }
    var format = Format.png
    /// Follow the light. Without it a PDF or SVG is a drawing of areas and lines, and a PNG is made by the graphics card.
    var followsLight = false
    var isTransparent = false
    /// In pixels; of a drawing only the shape counts.
    var width = 1600, height = 1200
    /// The width of a PDF or SVG on paper
    var centimetres = 17.4

    static let dotsPerInch = 300.0
    /// Made by the core, which can take a while, and not by the graphics card
    var isSlow: Bool { followsLight || format != .png }
    var shape: Double { Double(width) / Double(height) }
}

/// What a viewer shows, frozen for a picture. It does not change with the viewer and may be used on any thread.
nonisolated final class CoreScene: @unchecked Sendable {
    private let handle: OpaquePointer

    @MainActor init(of viewer: CoreViewer, shape: Double, isTransparent: Bool) throws {
        let viewer = viewer.handle
        handle = try created { pv_scene_create(viewer, shape, isTransparent, $0) }
    }
    deinit { pv_scene_free(handle) }

    /// The content of the file.
    func picture(_ options: PictureOptions, task: CoreTask? = nil) throws -> Data {
        var o = pv_picture_options()
        o.format = Int32(options.format.number)
        o.ray = options.followsLight
        o.width = Int32(options.width)
        o.height = Int32(options.height)
        o.millimetres = 10 * options.centimetres
        o.dots_per_inch = PictureOptions.dotsPerInch
        let file = try created { pv_scene_export(handle, &o, task?.handle, $0) }
        defer { pv_file_free(file) }
        guard let bytes = pv_file_bytes(file) else { return Data() }
        return Data(bytes: bytes, count: pv_file_size(file))
    }
}

/// A pair of colours for the two signs of a function.
nonisolated struct Palette: Identifiable, Sendable {
    let id: Int
    let name: String
    let positive: SIMD3<Float>
    let negative: SIMD3<Float>

    static let all: [Palette] = (0..<Int(pv_palette_count())).map { k in
        var positive: (Float, Float, Float) = (0, 0, 0), negative: (Float, Float, Float) = (0, 0, 0)
        withUnsafeMutablePointer(to: &positive) { p in
            withUnsafeMutablePointer(to: &negative) { n in
                p.withMemoryRebound(to: Float.self, capacity: 3) { p in
                    n.withMemoryRebound(to: Float.self, capacity: 3) { n in pv_palette_colours(Int32(k), p, n) }
                }
            }
        }
        return Palette(id: k, name: String(cString: pv_palette_name(Int32(k))),
                       positive: SIMD3(positive.0, positive.1, positive.2), negative: SIMD3(negative.0, negative.1, negative.2))
    }

    /// The colour of a painted potential, from -1 to 1.
    static func potentialColour(_ t: Double) -> SIMD3<Float> {
        var rgb: (Float, Float, Float) = (0, 0, 0)
        withUnsafeMutablePointer(to: &rgb) { $0.withMemoryRebound(to: Float.self, capacity: 3) { pv_potential_colour(t, $0) } }
        return SIMD3(rgb.0, rgb.1, rgb.2)
    }
}
