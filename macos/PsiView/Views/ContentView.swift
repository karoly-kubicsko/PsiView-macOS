//
//  ContentView.swift
//  PsiView
//
//  A window: sidebar, scene and inspector.
//

import SwiftUI
import UniformTypeIdentifiers

struct ContentView: View {
    @Bindable var model: ViewerModel
    @AppStorage(AppearanceChoice.storageKey) private var appearance = AppearanceChoice.system
    @AppStorage("showsInspector") private var showsInspector = true
    @State private var columns = NavigationSplitViewVisibility.all
    @Environment(\.colorScheme) private var colorScheme
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        NavigationSplitView(columnVisibility: $columns) {
            SidebarView(model: model)
                .navigationSplitViewColumnWidth(min: 290, ideal: 310, max: 420)
        } detail: {
            SceneView(model: model)
                .toolbar { toolbar }
                .clearToolbar()
        }
        .inspector(isPresented: Binding { showsInspector && !model.isWelcome } set: { if !model.isWelcome { showsInspector = $0 } }) {
            InspectorView(model: model)
                .inspectorColumnWidth(min: 270, ideal: 290, max: 380)
        }
        .navigationTitle(model.isWelcome ? "ΨView" : model.info?.title ?? "ΨView")
        .navigationSubtitle(subtitle)
        .background(WindowFitter())
        .preferredColorScheme(appearance.colorScheme)
        .onChange(of: colorScheme, initial: true) { _, scheme in model.isDark = scheme == .dark }
        .onChange(of: model.isWelcome, initial: true) { _, isWelcome in columns = isWelcome ? .detailOnly : .all }
        .dropDestination(for: URL.self) { urls, _ in
            guard let first = urls.first else { return false }
            FilePanels.open(first, in: model)
            for url in urls.dropFirst() {
                PendingFiles.shared.urls.append(url)
                openWindow(id: ViewerWindow.id)
            }
            return true
        }
        .sheet(isPresented: $model.showsPictureSheet) { PictureSheet(model: model) }
        .alert("ΨView", isPresented: Binding { model.alert != nil } set: { if !$0 { model.alert = nil } }) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(model.alert ?? "")
        }
    }

    private var subtitle: String {
        guard let info = model.info, !model.isWelcome else { return "" }
        let level = info.level.isEmpty || info.level == "exact" ? "" : "  ·  " + info.level
        return info.name == info.title ? level : info.name + level
    }

    @ToolbarContentBuilder
    private var toolbar: some ToolbarContent {
        ToolbarItemGroup(placement: .primaryAction) {
            Button { FilePanels.open(in: model) } label: { Label("Open", systemImage: "folder") }
                .help("Open a file (⌘O)")
            Button { model.showsPictureSheet = true } label: { Label("Save Picture", systemImage: "camera") }
                .help("Save a picture as PNG, PDF or SVG (⌘S)")
                .disabled(!model.canMakePicture)
            Menu {
                Button("Reset View") { model.resetView() }
                Divider()
                Button("Along x") { model.look(along: 0) }
                Button("Along y") { model.look(along: 1) }
                Button("Along z") { model.look(along: 2) }
                Divider()
                Toggle("Turn Slowly", isOn: $model.isTurning)
            } label: {
                Label("View", systemImage: "rotate.3d")
            }
            .help("Reset the view, look along an axis, turn slowly")
        }
        ToolbarItem(placement: .primaryAction) {
            Button { showsInspector.toggle() } label: { Label("Inspector", systemImage: "sidebar.trailing") }
                .help("Show or hide the inspector (⌥⌘I)")
                .disabled(model.isWelcome)
        }
    }
}

/// Keeps a window on the screen: the usual size is larger than a small one (from ΨLab).
struct WindowFitter: NSViewRepresentable {
    func makeNSView(context: Context) -> NSView { FittingView() }
    func updateNSView(_ view: NSView, context: Context) {}

    private final class FittingView: NSView {
        override func viewDidMoveToWindow() {
            super.viewDidMoveToWindow()
            fit()
            // SwiftUI may still give the window its usual size afterwards
            Task { [weak self] in self?.fit() }
        }

        private func fit() {
            guard let window, let visible = (window.screen ?? NSScreen.main)?.visibleFrame else { return }
            var frame = window.frame
            frame.size.width = min(frame.width, visible.width)
            frame.size.height = min(frame.height, visible.height)
            frame.origin.x = min(max(frame.minX, visible.minX), visible.maxX - frame.width)
            frame.origin.y = min(max(frame.minY, visible.minY), visible.maxY - frame.height)
            if frame != window.frame { window.setFrame(frame, display: true) }
        }
    }
}
