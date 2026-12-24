//
//  ViewerModel.swift
//  PsiView
//
//  What a window shows: the file, the page of the sidebar, the orbital or density with its surface and slice, the geometry
//  or normal mode, the measurement. Every window and tab has its own.
//

import Foundation
import Observation

@Observable
final class ViewerModel {
    enum Page: Int, CaseIterable, Identifiable {
        case molecule, orbitals, motion
        var id: Int { rawValue }
        var title: String { ["Molecule", "Orbitals", "Motion"][rawValue] }
    }

    /// The camera and what is drawn. The 3D view draws it and passes the pointer on.
    @ObservationIgnored let viewer = CoreViewer()
    /// Asks the 3D view for a new picture.
    @ObservationIgnored var redraw: () -> Void = {}
    /// Draws the window, and pictures of any size.
    @ObservationIgnored var renderer: MetalRenderer?

    // MARK: the document

    private(set) var document: CoreDocument?
    var info: DocumentInfo? { document?.info }
    /// The page with the examples, over a slowly turning orbital.
    private(set) var isWelcome = false
    private(set) var isLoading = false
    /// An error for the user, shown as an alert.
    var alert: String?
    var showsPictureSheet = false
    /// Something that has just been done, shown for a moment.
    private(set) var notice: String?
    /// How far the picture has got that is being made in the background, from 0 to 1; nil: there is none.
    private(set) var pictureProgress: Double?
    private(set) var page = Page.molecule

    // MARK: the function that is shown

    private(set) var choice: FieldChoice?
    private(set) var orbitalSet = 0
    private(set) var level = 0.05
    /// The range of the slider, as powers of ten.
    private(set) var levelRange = -3.0...0.0
    private(set) var isComputing = false
    private(set) var surfaceNote = ""
    /// The value of a painted potential that has the full colour (E_h/e).
    var paintRange = 0.05 {
        didSet {
            viewer.setPaintRange(paintRange)
            redraw()
        }
    }

    // MARK: the slice

    var sliceIsOn = false { didSet { if sliceIsOn != oldValue { sliceSwitched() } } }
    var slicePlane = 0 { didSet { if slicePlane != oldValue { computeSlice() } } }
    /// Bohr along the normal of the plane
    var sliceOffset = 0.0 { didSet { if sliceOffset != oldValue { computeSlice() } } }
    private(set) var sliceNote = ""
    private(set) var planeNames = [String](repeating: "", count: 4)

    // MARK: motion

    private(set) var sequence: Int?
    private(set) var position = 0.0
    private(set) var mode: Int?
    private(set) var isPlaying = false
    var speed = 4.0 { didSet { viewer.setSpeed(speed) } }
    var amplitude = 1.0 {
        didSet {
            viewer.setAmplitude(amplitude)
            redraw()
        }
    }
    var showsArrows = true {
        didSet {
            viewer.setArrows(showsArrows)
            redraw()
        }
    }
    var isTurning = false {
        didSet {
            viewer.setTurning(isTurning)
            redraw()
        }
    }

    // MARK: measuring

    private(set) var selection: [Int] = []
    private(set) var measurement = ""
    private(set) var keptMeasurements = 0

    // MARK: the look

    var style = ViewerStyle.stored() {
        didSet {
            guard style != oldValue else { return }
            style.store()
            styleChanged()
        }
    }
    /// The window has a dark appearance.
    var isDark = false { didSet { if isDark != oldValue { styleChanged() } } }

    // MARK: inner state

    /// An isovalue set by hand stays for the other orbitals of the file.
    @ObservationIgnored private var keptLevel: Double?
    @ObservationIgnored private var field: CoreField?
    @ObservationIgnored private var paint: CoreField?
    @ObservationIgnored private(set) var surface: CoreSurface?
    @ObservationIgnored private let loading = LatestWork()
    @ObservationIgnored private let surfaceWork = LatestWork()
    @ObservationIgnored private let sliceWork = LatestWork()
    @ObservationIgnored private let pictureWork = LatestWork()
    @ObservationIgnored private var refinement: Task<Void, Never>?
    @ObservationIgnored private var noticeEnd: Task<Void, Never>?

    init() {
        viewer.setStyle(style, dark: isDark)
    }

    // MARK: - opening

    func welcome() {
        let first = Example.all.first.flatMap { try? CoreDocument(contentsOf: $0.url) }
        guard let shown = first ?? (try? CoreDocument(hydrogenLike: 1, shells: 4)) else { return }
        show(shown)
        isWelcome = true
        isTurning = true
    }

    /// Reads a file in the background and shows it. `show`: an orbital ("HOMO", "5"), "density", "potential", "mode" ….
    func open(_ url: URL, show name: String = "", then finished: (() -> Void)? = nil) {
        isLoading = true
        loading.run { _ in
            let scoped = url.startAccessingSecurityScopedResource()
            defer { if scoped { url.stopAccessingSecurityScopedResource() } }
            return try CoreDocument(contentsOf: url)
        } done: { [weak self] result in
            guard let self else { return }
            isLoading = false
            switch result {
            case .success(let document):
                show(document, name)
                finished?()
            case .failure(let error):
                if self.document == nil { welcome() }
                alert = "“\(url.lastPathComponent)” cannot be shown. \(error.localizedDescription)"
            }
        }
    }

    func open(_ example: Example) { open(example.url, show: example.show) }

    func showHydrogen(Z: Int = 1, orbital: String = "3d z²") {
        do {
            show(try CoreDocument(hydrogenLike: Z), orbital)
        } catch {
            alert = error.localizedDescription
        }
    }

    /// The nuclear charge of the hydrogen-like atom; another one keeps the orbital.
    var nuclearCharge: Int {
        get { info.flatMap { $0.isHydrogenLike ? $0.atoms.first?.Z : nil } ?? 1 }
        set {
            guard info?.isHydrogenLike == true, newValue != nuclearCharge, (1...54).contains(newValue) else { return }
            let label = choice.flatMap { info?.title(of: $0) } ?? "1s"
            showHydrogen(Z: newValue, orbital: label)
            select(page: .molecule)
        }
    }

    func show(_ document: CoreDocument, _ name: String = "") {
        for work in [surfaceWork, sliceWork] { work.cancel() }
        refinement?.cancel()
        isComputing = false
        self.document = document
        choice = nil
        clearFields()
        keptLevel = nil
        orbitalSet = 0
        sliceIsOn = false
        slicePlane = 0
        sliceOffset = 0
        isWelcome = false
        isTurning = false
        viewer.setDocument(document)
        viewer.setStyle(style, dark: isDark)
        motionChanged()
        selectionChanged()

        // what the file is about comes first: its orbitals, else its motion, else the molecule
        let info = document.info
        switch name.lowercased() {
        case "mode" where !info.modes.isEmpty:
            page = .motion
            showMode(0)
        case "sequence" where !info.sequences.isEmpty:
            page = .motion
            showSequence(0, at: 0)
            togglePlay()
        default:
            if info.hasFields {
                page = .orbitals
                choose(info.field(named: name) ?? (name.lowercased() == "none" ? nil : info.field(named: "")))
            } else if info.hasMotion {
                select(page: .motion)
                if !info.sequences.isEmpty { showSequence(0, at: 0) }
            } else {
                page = .molecule
            }
        }
        redraw()
    }

    // MARK: - pages and motion

    func select(page: Page) {
        self.page = page
        guard let info else { return }
        if page == .motion {
            guard sequence == nil, mode == nil else { return }
            if let first = info.sequences.first { showSequence(0, at: Double(first.frames.count - 1)) }
            else if !info.modes.isEmpty { showMode(0) }
        } else if sequence != nil || mode != nil {
            viewer.showMolecule()
            viewer.resetView()
            motionChanged()
            redraw()
        }
    }

    func showSequence(_ k: Int, at position: Double) {
        guard let info, info.sequences.indices.contains(k) else { return }
        let isOther = sequence != k
        viewer.showFrame(sequence: k, position: position)
        sequence = k
        mode = nil
        if isOther { viewer.resetView() }
        motionChanged()
        redraw()
    }

    func showMode(_ k: Int) {
        guard let info, info.modes.indices.contains(k) else { return }
        let isFirst = mode == nil
        viewer.showMode(k)
        mode = k
        sequence = nil
        if isFirst { viewer.resetView() }
        motionChanged()
        redraw()
    }

    func togglePlay() {
        if mode != nil { viewer.playMode(!viewer.isPlaying) }
        else if sequence != nil { viewer.playSequence(!viewer.isPlaying) }
        isPlaying = viewer.isPlaying
        redraw()
    }

    /// The slider of the playback bar
    func scrub(to p: Double) {
        guard let sequence else { return }
        viewer.playSequence(false)
        showSequence(sequence, at: p.rounded())
    }

    /// A click into the energies of a sequence
    func scrubOrShow(_ k: Int, to p: Double) {
        viewer.playSequence(false)
        showSequence(k, at: p)
    }

    /// The next or previous geometry, mode or orbital.
    func step(_ by: Int) {
        guard let info else { return }
        if let sequence {
            viewer.playSequence(false)
            showSequence(sequence, at: (position.rounded() + Double(by)).clamped(to: 0...Double(info.sequences[sequence].frames.count - 1)))
        } else if let mode {
            showMode((mode + by).clamped(to: 0...(info.modes.count - 1)))
        } else if let choice, choice.isOrbital {
            choose(.orbital(choice.a, (choice.b + by).clamped(to: 0...(info.orbitalSets[choice.a].orbitals.count - 1))))
        }
    }
    var canStep: Bool { !isWelcome && (sequence != nil || mode != nil || choice?.isOrbital == true) }

    /// The viewer has gone back to the geometry of the calculation, or on to another one.
    private func motionChanged() {
        if pv_viewer_sequence(viewer.handle) < 0 { sequence = nil }
        if pv_viewer_mode(viewer.handle) < 0 { mode = nil }
        position = viewer.position
        isPlaying = viewer.isPlaying
    }

    /// Called by the 3D view for every picture while something moves.
    func pictureAdvanced() {
        if sequence != nil, position != viewer.position { position = viewer.position }
        if isPlaying != viewer.isPlaying { isPlaying = viewer.isPlaying }
    }

    // MARK: - orbitals and densities

    func choose(set k: Int) {
        guard let info, info.orbitalSets.indices.contains(k), k != orbitalSet else { return }
        orbitalSet = k
        guard let choice, choice.isOrbital else { return }
        // the orbital with the same label in the other set, so that the two can be compared
        let label = info.orbitalSets[choice.a].orbitals[choice.b].label, set = info.orbitalSets[k]
        choose(.orbital(k, (label.isEmpty ? nil : set.orbitals.firstIndex { $0.label == label }) ?? set.home))
    }

    func choose(_ new: FieldChoice?) {
        guard document != nil else { return }
        let isSame = new == choice
        choice = new
        if let new, new.isOrbital { orbitalSet = new.a }
        guard new != nil else {
            surfaceWork.cancel()
            sliceWork.cancel()
            isComputing = false
            clearFields()
            redraw()
            return
        }
        if sequence != nil || mode != nil {   // orbitals belong to the geometry of the calculation
            viewer.showMolecule()
            viewer.resetView()
            motionChanged()
        }
        if isSame && field != nil { return }
        field = nil
        paint = nil
        updatePlaneNames()
        computeSurface()
    }

    private func clearFields() {
        field = nil
        paint = nil
        surface = nil
        surfaceNote = ""
        sliceNote = ""
        viewer.setSurface(nil)
        viewer.setSlice(nil)
    }

    private struct Computed: Sendable {
        var field: CoreField
        var paint: CoreField?
        var surface: CoreSurface
        var level: Double
        var isFresh: Bool
    }

    /// `quick`: a coarse surface while the slider moves.
    private func computeSurface(quick: Bool = false) {
        guard let document, let choice else { return }
        let isPotential = choice.kind == .potential
        if quick && isPotential { return }   // painting takes a while: when the slider rests
        // a potential is painted on the surface of the density
        let drawn = isPotential ? FieldChoice(kind: .density, a: choice.a) : choice
        let field = field, paint = paint, level = level
        let kept = choice.isOrbital && !document.info.isHydrogenLike ? keptLevel : nil
        isComputing = true
        surfaceWork.run { task in
            let f = try field ?? CoreField(document, drawn, task: task)
            let l = field == nil ? kept ?? f.defaultLevel : level
            let p = try paint ?? (isPotential ? CoreField(document, choice, task: task) : nil)
            let s = try CoreSurface(f, level: l, points: quick ? 90_000 : 700_000, paint: p, task: task)
            return Computed(field: f, paint: p, surface: s, level: l, isFresh: field == nil)
        } done: { [weak self] result in
            guard let self else { return }
            isComputing = false
            switch result {
            case .success(let c):
                self.field = c.field
                self.paint = c.paint
                surface = c.surface
                if c.isFresh { setLevel(c.level) }
                viewer.setSurface(c.surface, paintRange: isPotential ? paintRange : 0)
                updateSurfaceNote()
                if c.isFresh && sliceIsOn { computeSlice() }
                redraw()
            case .failure(let error):
                alert = "The surface could not be computed. \(error.localizedDescription)"
            }
        }
    }

    // MARK: the isovalue

    private func setLevel(_ l: Double) {
        level = l
        if let field {
            let top = max(field.largest, 1e-6)
            let low = min(top / 300, l, choice?.isOrbital == true ? 0.002 : 1)
            levelRange = log10(low)...log10(max(0.9 * top, l, low * 1.01))
        }
        updateSurfaceNote()
    }

    /// The slider: a coarse surface at once, the fine one when it rests.
    var levelExponent: Double {
        get { log10(level).clamped(to: levelRange) }
        set {
            guard field != nil, abs(newValue - log10(level)) > 1e-9 else { return }
            setLevel(pow(10, newValue))
            if choice?.isOrbital == true { keptLevel = level }
            computeSurface(quick: true)
            refinement?.cancel()
            refinement = Task { [weak self] in
                try? await Task.sleep(for: .milliseconds(170))
                guard !Task.isCancelled, let self else { return }
                computeSurface()
                if sliceIsOn { computeSlice() }
            }
        }
    }

    func setLevel(byHand l: Double) {
        guard l > 0, l.isFinite, field != nil else { return }
        if choice?.isOrbital == true { keptLevel = l }
        setLevel(l)
        computeSurface()
        if sliceIsOn { computeSlice() }
    }

    /// The surface that encloses a share of the density.
    func enclose(_ share: Double) {
        guard let l = field?.level(enclosing: share) else { return }
        keptLevel = nil
        setLevel(l)
        computeSurface()
        if sliceIsOn { computeSlice() }
    }

    private func updateSurfaceNote() {
        guard let field, let choice else { return }
        surfaceNote = PsiView.surfaceNote(drawn: field, shown: choice, level: level, surface: surface)
    }

    // MARK: - the slice

    private func sliceSwitched() {
        if sliceIsOn {
            computeSlice()
        } else {
            sliceWork.cancel()
            viewer.setSlice(nil)
            sliceNote = ""
            redraw()
        }
    }

    private func updatePlaneNames() { planeNames = (0..<4).map(viewer.planeName) }

    private func computeSlice() {
        updatePlaneNames()
        guard sliceIsOn, let field, choice != nil else { return }
        let plane = viewer.plane(slicePlane, offset: sliceOffset)
        // the slice of a painted density shows the potential
        let shown = paint ?? field, level = paint == nil ? level : 0.05
        sliceWork.run { try CoreSlice(shown, plane: plane, size: 720, task: $0) } done: { [weak self] result in
            guard let self, sliceIsOn else { return }
            switch result {
            case .success(let slice):
                viewer.setSlice(slice, level: level)
                sliceNote = slice.note(level: level)
                redraw()
            case .failure(let error):
                alert = "The slice could not be computed. \(error.localizedDescription)"
            }
        }
    }

    func faceSlice() {
        viewer.faceSlice()
        redraw()
    }

    // MARK: - measuring

    func click(_ x: Double, _ y: Double) {
        guard !isWelcome else { return }
        viewer.click(x, y)
        selectionChanged()
    }

    func select(atom k: Int?) {
        viewer.select(k.map { [$0] } ?? [])
        selectionChanged()
    }

    func select(atoms: [Int]) {
        viewer.select(atoms)
        selectionChanged()
    }

    func keepMeasurement() {
        viewer.keepMeasurement()
        selectionChanged()
    }

    func clearMeasurements() {
        viewer.clearMeasurements()
        selectionChanged()
    }

    private func selectionChanged() {
        selection = viewer.selection
        measurement = viewer.measurement
        keptMeasurements = viewer.keptMeasurements
        updatePlaneNames()
        if slicePlane == 3 && sliceIsOn && selection.count >= 3 { computeSlice() }
        redraw()
    }

    // MARK: - the view

    func resetView() {
        viewer.resetView()
        redraw()
    }

    func look(along axis: Int) {
        viewer.look(along: axis)
        redraw()
    }

    private func styleChanged() {
        viewer.setStyle(style, dark: isDark)
        if sliceIsOn { computeSlice() }   // its colours are those of the style
        redraw()
    }

    func tell(_ message: String) {
        notice = message
        noticeEnd?.cancel()
        noticeEnd = Task { [weak self] in
            try? await Task.sleep(for: .seconds(3))
            if !Task.isCancelled { self?.notice = nil }
        }
    }

    // MARK: - pictures

    /// There is something to show, and no picture is being made.
    var canMakePicture: Bool { !isWelcome && document != nil && pictureProgress == nil }

    /// Makes a picture in the background from what is shown now; the view can be used meanwhile. `finish` runs in the background
    /// with the content of the file, `done` afterwards with what was made. Neither is called if it is stopped.
    func makePicture(_ options: PictureOptions, finish: @escaping @Sendable (Data) throws -> Void = { _ in }, done: @escaping (Data) -> Void) {
        let scene: CoreScene
        do {
            scene = try CoreScene(of: viewer, shape: options.shape, isTransparent: options.isTransparent)
        } catch {
            alert = "The picture could not be made. \(error.localizedDescription)"
            return
        }
        // the system must not slow it down while the application is hidden
        let activity = ProcessInfo.processInfo.beginActivity(options: .userInitiated, reason: "Making a picture")
        pictureProgress = 0
        pictureWork.run { task in
            let data = try scene.picture(options, task: task)
            guard !task.isCancelled else { throw CancellationError() }
            try finish(data)
            return data
        } done: { [weak self] result in
            guard let self else { return }
            pictureProgress = nil
            switch result {
            case .success(let data): done(data)
            case .failure(let error): alert = "The picture could not be made. \(error.localizedDescription)"
            }
        }
        Task { [weak self] in
            while let self, pictureWork.isRunning {
                pictureProgress = pictureWork.progress
                try? await Task.sleep(for: .milliseconds(100))
            }
            ProcessInfo.processInfo.endActivity(activity)
        }
    }

    func stopPicture() {
        pictureWork.cancel()
        pictureProgress = nil
    }

    // MARK: - export

    /// The geometry on the screen, or every one of the sequence.
    func xyz(everyGeometry: Bool = false) -> String {
        guard let document else { return "" }
        if everyGeometry { return document.xyz(sequence: sequence ?? 0, frame: -1) }
        return sequence.map { document.xyz(sequence: $0, frame: Int(position.rounded())) } ?? document.xyz(sequence: -1, frame: 0)
    }

    /// What a cube file is written from: the function that is shown.
    var cubeSource: (@Sendable () -> String)? {
        guard let document, let choice, let shown = paint ?? field else { return nil }
        let title = document.info.title(of: choice), isPotential = choice.kind == .potential
        let number = choice.isOrbital ? document.info.orbitalSets[choice.a].orbitals[choice.b].number : 0
        return { shown.cube(document, points: isPotential ? 60_000 : 500_000, title: title, orbital: number) }
    }
}

nonisolated extension Comparable {
    func clamped(to range: ClosedRange<Self>) -> Self { min(max(self, range.lowerBound), range.upperBound) }
}
