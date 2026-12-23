//
//  MoleculeView.swift
//  PsiView
//
//  The 3D view: a Metal view that draws while something moves or the picture still gets better, and rests otherwise. The
//  pointer: drag turns, ⇧-drag or the right button moves, ⌥-drag turns about the line of sight, scrolling and pinching
//  zoom, a click picks an atom.
//

import AppKit
import MetalKit
import SwiftUI

struct MoleculeView: NSViewRepresentable {
    let model: ViewerModel
    /// The parts of the view under the sidebar, the toolbar and the inspector.
    let insets: Insets

    func makeNSView(context: Context) -> MoleculeMetalView { MoleculeMetalView(model: model) }

    func updateNSView(_ view: MoleculeMetalView, context: Context) { view.insets = insets }
}

final class MoleculeMetalView: MTKView, MTKViewDelegate {
    private let model: ViewerModel
    private var viewer: CoreViewer { model.viewer }
    private(set) var renderer: MetalRenderer?
    private var restingFrames = 0
    private var pressed: CGPoint?
    private var isDragging = false
    private var occlusion: (any NSObjectProtocol)?

    var insets = Insets() {
        didSet { if insets != oldValue { layoutChanged() } }
    }

    init(model: ViewerModel) {
        self.model = model
        let library = RenderLibrary.shared
        super.init(frame: .zero, device: try? library.get().device)
        colorPixelFormat = RenderLibrary.windowFormat
        colorspace = CGColorSpace(name: CGColorSpace.sRGB)
        framebufferOnly = true
        enableSetNeedsDisplay = false
        isPaused = true
        delegate = self
        do {
            renderer = try MetalRenderer()
        } catch {
            model.alert = error.localizedDescription
        }
        model.redraw = { [weak self] in self?.request() }
        model.renderer = renderer
        setAccessibilityElement(true)
        setAccessibilityRole(.image)
        setAccessibilityLabel("Molecule in 3D")
        addTrackingArea(NSTrackingArea(rect: .zero, options: [.mouseMoved, .mouseEnteredAndExited, .activeInKeyWindow, .inVisibleRect], owner: self))
    }

    @available(*, unavailable)
    required init(coder: NSCoder) { fatalError("not used") }

    override var isFlipped: Bool { true }
    override var acceptsFirstResponder: Bool { true }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
    override var mouseDownCanMoveWindow: Bool { false }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        if let occlusion { NotificationCenter.default.removeObserver(occlusion) }
        occlusion = nil
        guard let window else { return }
        preferredFramesPerSecond = window.screen?.maximumFramesPerSecond ?? 60
        // nothing is drawn while the window is covered
        occlusion = NotificationCenter.default.addObserver(forName: NSWindow.didChangeOcclusionStateNotification, object: window, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.request() }
        }
        request()
    }

    // MARK: - drawing

    /// A new picture is needed.
    func request() {
        restingFrames = 0
        if isPaused { isPaused = false }
    }

    private func layoutChanged() {
        viewer.setViewport(width: max(bounds.width, 1), height: max(bounds.height, 1), insets: insets)
        request()
    }

    func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) { layoutChanged() }

    func draw(in view: MTKView) {
        guard let window, window.occlusionState.contains(.visible), let renderer else {
            isPaused = true
            return
        }
        if viewer.viewport.width != bounds.width || viewer.viewport.height != bounds.height { layoutChanged() }
        let isMoving = viewer.advance()
        if isMoving { model.pictureAdvanced() }
        guard let drawable = currentDrawable, let commands = renderer.queue.makeCommandBuffer() else { return }
        let getsBetter = renderer.draw(viewer, into: drawable.texture, commands)
        commands.present(drawable)
        commands.commit()
        // a picture at rest costs nothing
        restingFrames = isMoving || getsBetter ? 0 : restingFrames + 1
        if restingFrames > 2 { isPaused = true }
    }

    // MARK: - the pointer

    private func place(of event: NSEvent) -> CGPoint { convert(event.locationInWindow, from: nil) }

    private func begin(_ event: NSEvent) {
        window?.makeFirstResponder(self)
        let p = place(of: event)
        pressed = p
        isDragging = false
        viewer.press(p.x, p.y)
        request()
    }

    private func drag(_ event: NSEvent, moves: Bool) {
        let p = place(of: event)
        if let pressed, !isDragging, hypot(p.x - pressed.x, p.y - pressed.y) < 3 { return }
        isDragging = true
        if moves || event.modifierFlags.contains(.shift) { viewer.move(p.x, p.y) }
        else if event.modifierFlags.contains(.option) { viewer.roll(p.x, p.y) }
        else { viewer.drag(p.x, p.y) }
        request()
    }

    private func end(_ event: NSEvent, picks: Bool) {
        if !isDragging, picks {
            let p = place(of: event)
            if event.clickCount == 2, viewer.atom(at: p.x, p.y) == nil { model.resetView() }
            else { model.click(p.x, p.y) }
        }
        viewer.release()
        pressed = nil
        isDragging = false
        request()
    }

    override func mouseDown(with event: NSEvent) { begin(event) }
    override func mouseDragged(with event: NSEvent) { drag(event, moves: false) }
    override func mouseUp(with event: NSEvent) { end(event, picks: true) }
    override func rightMouseDown(with event: NSEvent) { begin(event) }
    override func rightMouseDragged(with event: NSEvent) { drag(event, moves: true) }
    override func rightMouseUp(with event: NSEvent) { end(event, picks: false) }
    override func otherMouseDown(with event: NSEvent) { begin(event) }
    override func otherMouseDragged(with event: NSEvent) { drag(event, moves: true) }
    override func otherMouseUp(with event: NSEvent) { end(event, picks: false) }

    override func scrollWheel(with event: NSEvent) {
        let isSmooth = event.hasPreciseScrollingDeltas
        viewer.zoom(exp(event.scrollingDeltaY * (isSmooth ? 0.006 : 0.06)))
        request()
    }

    override func magnify(with event: NSEvent) {
        viewer.zoom(max(0.1, 1 + event.magnification))
        request()
    }

    override func smartMagnify(with event: NSEvent) { model.resetView() }

    override func mouseMoved(with event: NSEvent) {
        guard pressed == nil, !model.isWelcome else { return }
        let before = viewer.pictureVersion, p = place(of: event)
        viewer.hover(p.x, p.y)
        if viewer.pictureVersion != before { request() }
    }

    override func mouseExited(with event: NSEvent) {
        viewer.hover(-1e6, -1e6)
        request()
    }

    // MARK: - the keys

    override func keyDown(with event: NSEvent) {
        guard event.modifierFlags.isDisjoint(with: [.command, .control, .option]) else { return super.keyDown(with: event) }
        let angle = event.modifierFlags.contains(.shift) ? 0.35 : 0.09
        switch event.specialKey {
        case .leftArrow: viewer.turn(right: -angle, down: 0)
        case .rightArrow: viewer.turn(right: angle, down: 0)
        case .upArrow: viewer.turn(right: 0, down: -angle)
        case .downArrow: viewer.turn(right: 0, down: angle)
        default:
            switch event.charactersIgnoringModifiers?.lowercased() {
            case "+", "=": viewer.zoom(1.12)
            case "-": viewer.zoom(1 / 1.12)
            case "x": model.look(along: 0)
            case "y": model.look(along: 1)
            case "z": model.look(along: 2)
            case " " where model.sequence != nil || model.mode != nil: model.togglePlay()
            case ",": model.step(-1)
            case ".": model.step(1)
            case "k": model.keepMeasurement()
            case "\u{1B}": model.clearMeasurements()
            default: return super.keyDown(with: event)
            }
        }
        request()
    }
}
