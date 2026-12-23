//
//  CoreViewer.swift
//  PsiView
//
//  The viewer of the core: camera, picking, motion, and the lists of what is to be drawn. It belongs to the main actor.
//

import Foundation

/// How molecule, surfaces and scene are drawn. The raw values are those of the core (pv_style); kept in the user defaults.
nonisolated struct ViewerStyle: Codable, Equatable, Sendable {
    enum Representation: Int32, Codable, CaseIterable, Identifiable, Sendable {
        case ballAndStick, sticks, spheres, lines, hidden
        var id: Int32 { rawValue }
        var title: String { ["Ball and stick", "Sticks", "Spheres", "Lines", "Hidden"][Int(rawValue)] }
    }
    enum Labels: Int32, Codable, CaseIterable, Identifiable, Sendable {
        case none, elements, numbers, charges
        var id: Int32 { rawValue }
        var title: String { ["None", "Elements", "Numbers", "Charges"][Int(rawValue)] }
    }
    enum Background: Int32, Codable, CaseIterable, Identifiable, Sendable {
        case window, white, black, studio
        var id: Int32 { rawValue }
        var title: String { ["As the window", "White", "Black", "Studio"][Int(rawValue)] }
    }
    enum Surface: Int32, Codable, CaseIterable, Identifiable, Sendable {
        case glass, solid, mesh
        var id: Int32 { rawValue }
        var title: String { ["Glass", "Solid", "Mesh"][Int(rawValue)] }
    }

    var representation = Representation.ballAndStick
    var labels = Labels.none
    var background = Background.window
    var surface = Surface.glass
    var palette = 0
    var bondLengths = false
    var hydrogens = true
    var multipleBonds = true
    var perspective = true
    var depthCue = true
    var occlusion = true
    var outlines = false
    var axes = false
    var swapColours = false
    var atomScale = 1.0
    var bondScale = 1.0
    var opacity = 0.5

    /// The same for the core; `dark`: the window has a dark appearance.
    func core(dark: Bool) -> pv_style {
        var s = pv_style()
        pv_style_default(&s)
        s.representation = representation.rawValue
        s.labels = labels.rawValue
        s.background = background.rawValue
        s.surface = surface.rawValue
        s.palette = Int32(palette)
        s.bond_lengths = bondLengths
        s.hydrogens = hydrogens
        s.multiple_bonds = multipleBonds
        s.dark = dark
        s.perspective = perspective
        s.depth_cue = depthCue
        s.occlusion = occlusion
        s.outlines = outlines
        s.axes = axes
        s.swap_colours = swapColours
        s.atom_scale = atomScale
        s.bond_scale = bondScale
        s.opacity = opacity
        return s
    }

    private static let key = "viewerStyle"

    static func stored(in defaults: UserDefaults = .standard) -> ViewerStyle {
        guard let data = defaults.data(forKey: key), let style = try? JSONDecoder().decode(ViewerStyle.self, from: data) else { return ViewerStyle() }
        return style
    }

    func store(in defaults: UserDefaults = .standard) {
        if let data = try? JSONEncoder().encode(self) { defaults.set(data, forKey: Self.key) }
    }
}

/// The parts of a view that panels cover, in points.
nonisolated struct Insets: Equatable, Sendable {
    var left = 0.0, top = 0.0, right = 0.0, bottom = 0.0
}

final class CoreViewer {
    nonisolated(unsafe) let handle: OpaquePointer

    init() { handle = pv_viewer_create() }
    /// The same view of the same things, for a picture of another shape.
    init(copy other: CoreViewer) { handle = pv_viewer_copy(other.handle) }
    deinit { pv_viewer_free(handle) }

    /// Seconds of a clock that never goes back.
    static var now: Double { ProcessInfo.processInfo.systemUptime }

    func setDocument(_ d: CoreDocument?) { pv_viewer_set_document(handle, d?.handle) }
    func setStyle(_ s: ViewerStyle, dark: Bool) {
        var style = s.core(dark: dark)
        pv_viewer_set_style(handle, &style)
    }
    /// The scene is dark: by the style, or because the window is.
    var isDark: Bool { pv_viewer_dark(handle) }

    // MARK: geometries and motion

    func showMolecule() { pv_viewer_show_molecule(handle) }
    func showFrame(sequence: Int, position: Double) { pv_viewer_show_frame(handle, Int32(sequence), position) }
    func playSequence(_ on: Bool) { pv_viewer_play_sequence(handle, on) }
    func setSpeed(_ framesPerSecond: Double) { pv_viewer_set_speed(handle, framesPerSecond) }
    func showMode(_ k: Int) { pv_viewer_show_mode(handle, Int32(k)) }
    func playMode(_ on: Bool) { pv_viewer_play_mode(handle, on) }
    func setAmplitude(_ a: Double) { pv_viewer_set_amplitude(handle, a) }
    func setArrows(_ on: Bool) { pv_viewer_set_arrows(handle, on) }
    var isPlaying: Bool { pv_viewer_playing(handle) }
    var position: Double { pv_viewer_position(handle) }

    // MARK: surfaces and slices

    func setSurface(_ s: CoreSurface?, paintRange: Double = 0) { pv_viewer_set_surface(handle, s?.handle, paintRange) }
    func setPaintRange(_ r: Double) { pv_viewer_set_paint_range(handle, r) }
    func setSlice(_ s: CoreSlice?, level: Double = 0.05) { pv_viewer_set_slice(handle, s?.handle, level, true, true, 0.92) }
    func plane(_ choice: Int, offset: Double) -> SlicePlane {
        var plane = SlicePlane()
        plane.numbers.withUnsafeMutableBufferPointer { pv_slice_plane(handle, Int32(choice), offset, $0.baseAddress) }
        return plane
    }
    func planeName(_ choice: Int) -> String { text(from: pv_viewer_plane_name(handle, Int32(choice))) }
    func faceSlice() { pv_viewer_face_slice(handle) }

    // MARK: camera and pointer (points from the upper left corner)

    /// The size of the view and the parts of it that panels cover.
    struct Viewport: Equatable {
        var width = 800.0, height = 600.0
        var insets = Insets()
        var freeWidth: Double { width - insets.left - insets.right }
        var freeHeight: Double { height - insets.top - insets.bottom }
    }
    private(set) var viewport = Viewport()

    func setViewport(width: Double, height: Double, insets: Insets) {
        viewport = Viewport(width: width, height: height, insets: insets)
        pv_viewer_set_viewport(handle, width, height, insets.left, insets.top, insets.right, insets.bottom)
    }
    /// The view for a picture of another shape (width / height); everything in the free part of the view is in it.
    func shapePicture(_ shape: Double) { pv_viewer_shape_picture(handle, shape) }
    func press(_ x: Double, _ y: Double) { pv_viewer_press(handle, x, y) }
    func drag(_ x: Double, _ y: Double) { pv_viewer_drag(handle, x, y, Self.now) }
    func move(_ x: Double, _ y: Double) { pv_viewer_drag_move(handle, x, y) }
    func roll(_ x: Double, _ y: Double) { pv_viewer_drag_roll(handle, x, y) }
    func release() { pv_viewer_release(handle, Self.now) }
    func zoom(_ factor: Double) { pv_viewer_zoom(handle, factor) }
    func turn(right: Double, down: Double) { pv_viewer_turn(handle, right, down) }
    func resetView(animated: Bool = true) { pv_viewer_reset_view(handle, animated) }
    func look(along axis: Int, fromBehind: Bool = false) { pv_viewer_look_along(handle, Int32(axis), fromBehind) }
    func setTurning(_ on: Bool) { pv_viewer_set_turning(handle, on) }

    // MARK: picking and measuring

    func click(_ x: Double, _ y: Double) { pv_viewer_click(handle, x, y) }
    func hover(_ x: Double, _ y: Double) { pv_viewer_hover(handle, x, y) }
    func atom(at x: Double, _ y: Double) -> Int? {
        let k = pv_viewer_atom_at(handle, x, y)
        return k < 0 ? nil : Int(k)
    }
    func select(_ atoms: [Int]) {
        let list = atoms.map(Int32.init)
        pv_viewer_select(handle, list, Int32(list.count))
    }
    var selection: [Int] {
        var atoms = [Int32](repeating: 0, count: 4)
        let n = pv_viewer_selection(handle, &atoms)
        return atoms.prefix(Int(n)).map(Int.init)
    }
    var measurement: String { text(from: pv_viewer_measurement(handle)) }
    func keepMeasurement() { pv_viewer_keep_measurement(handle) }
    func clearMeasurements() { pv_viewer_clear_measurements(handle) }
    var keptMeasurements: Int { Int(pv_viewer_kept_measurements(handle)) }

    // MARK: drawing

    /// Moves everything that moves; true while the picture goes on changing.
    func advance() -> Bool { pv_viewer_advance(handle, Self.now) }
    /// Changes with everything that is visible.
    var pictureVersion: UInt64 { picture.picture_version }
    /// What is to be drawn; valid until the viewer changes.
    var picture: pv_picture {
        var p = pv_picture()
        pv_viewer_picture(handle, &p)
        return p
    }
    func layer(_ k: Int) -> pv_layer {
        var l = pv_layer()
        pv_viewer_layer(handle, Int32(k), &l)
        return l
    }
    func uniforms(width: Double, height: Double, picture: Int, transparent: Bool) -> pv_uniforms {
        var u = pv_uniforms()
        pv_viewer_uniforms(handle, width, height, Int32(picture), transparent, &u)
        return u
    }
    var labels: [pv_label] {
        let n = Int(pv_viewer_labels(handle, nil, 0))
        guard n > 0 else { return [] }
        return [pv_label](unsafeUninitializedCapacity: n) { $1 = min(n, Int(pv_viewer_labels(handle, $0.baseAddress, Int32(n)))) }
    }
    var lines: [pv_line] {
        let n = Int(pv_viewer_lines(handle, nil, 0))
        guard n > 0 else { return [] }
        return [pv_line](unsafeUninitializedCapacity: n) { $1 = min(n, Int(pv_viewer_lines(handle, $0.baseAddress, Int32(n)))) }
    }
}
