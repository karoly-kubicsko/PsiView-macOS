//
//  PsiViewApp.swift
//  PsiView
//
//  The application: windows and tabs, each with a file of its own (as in ΨLab), the menus, and files opened from the Finder.
//

import AppKit
import SwiftUI

@main
struct PsiViewApp: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) private var delegate

    var body: some Scene {
        WindowGroup(id: ViewerWindow.id) {
            ViewerWindow()
        }
        .defaultSize(width: 1180, height: 760)
        // files from the Finder go to the application delegate, which knows the window in front
        .handlesExternalEvents(matching: [])
        .commands { ViewerCommands() }
    }
}

/// Files that wait for a window.
final class PendingFiles {
    static let shared = PendingFiles()
    var urls: [URL] = []
}

/// The model of the focused window or tab, for the menus.
struct ViewerModelKey: FocusedValueKey {
    typealias Value = ViewerModel
}

extension FocusedValues {
    var viewerModel: ViewerModel? {
        get { self[ViewerModelKey.self] }
        set { self[ViewerModelKey.self] = newValue }
    }
}

/// The content of a window or tab. Its model is made once, when the window appears.
struct ViewerWindow: View {
    static let id = "viewer"
    @State private var model: ViewerModel?

    var body: some View {
        Group {
            if let model {
                ContentView(model: model).focusedSceneValue(\.viewerModel, model)
            } else {
                Color.clear
            }
        }
        .frame(minWidth: 900, minHeight: 560)
        .onAppear {
            guard model == nil else { return }
            let new = ViewerModel()
            AppDelegate.shared?.register(new)
            if !PendingFiles.shared.urls.isEmpty {
                FilePanels.open(PendingFiles.shared.urls.removeFirst(), in: new)
            } else if !new.openLaunchArguments() {
                new.welcome()
            }
            model = new
        }
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    static private(set) weak var shared: AppDelegate?

    private struct Weak {
        weak var model: ViewerModel?
    }
    private var models: [Weak] = []
    private var openWindow: (() -> Void)?

    override init() {
        super.init()
        AppDelegate.shared = self
    }

    func register(_ model: ViewerModel) {
        models.removeAll { $0.model == nil }
        models.append(Weak(model: model))
    }

    /// The menus hand over how a window is opened: the application may have been started by a file, and has none then.
    func connect(_ open: @escaping () -> Void) {
        let isFirst = openWindow == nil
        openWindow = open
        if isFirst, !PendingFiles.shared.urls.isEmpty { Task { for _ in PendingFiles.shared.urls { open() } } }
    }

    /// Files from the Finder and the Dock: into the window that shows the welcome page, else into windows of their own.
    func application(_ application: NSApplication, open urls: [URL]) {
        for url in urls {
            if let empty = models.compactMap(\.model).first(where: { $0.isWelcome && !$0.isLoading }) {
                FilePanels.open(url, in: empty)
            } else {
                PendingFiles.shared.urls.append(url)
                openWindow?()
            }
        }
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { false }
}

extension ViewerModel {
    /// For scripts and the smoke test: open ΨView.app --args -example water -show LUMO -page motion. False without them.
    func openLaunchArguments() -> Bool {
        let defaults = UserDefaults.standard
        guard !Self.launchArgumentsUsed, let name = defaults.string(forKey: "example") else { return false }
        Self.launchArgumentsUsed = true
        let show = defaults.string(forKey: "show"), page = defaults.string(forKey: "page")
        if name == "hydrogen" {
            showHydrogen(Z: max(1, defaults.integer(forKey: "charge")), orbital: show ?? "3d z²")
        } else if let example = Example.named(name) {
            open(example.url, show: show ?? example.show) { [weak self] in
                guard let self else { return }
                if let page = Page.allCases.first(where: { $0.title.lowercased() == page }) { select(page: page) }
                if defaults.bool(forKey: "slice") { sliceIsOn = true }
                if let atoms = defaults.string(forKey: "atoms") {
                    select(atoms: atoms.split(separator: ",").compactMap { Int($0) })
                }
            }
        } else {
            return false
        }
        return true
    }

    private static var launchArgumentsUsed = false
}

// MARK: - the menus

struct ViewerCommands: Commands {
    @FocusedValue(\.viewerModel) private var focused: ViewerModel?
    @AppStorage(AppearanceChoice.storageKey) private var appearance = AppearanceChoice.system
    @AppStorage("showsInspector") private var showsInspector = true
    @Environment(\.openWindow) private var openWindow

    /// The window in front, if it shows a file.
    private var model: ViewerModel? { focused.flatMap { $0.isWelcome ? nil : $0 } }

    var body: some Commands {
        let _ = AppDelegate.shared?.connect { openWindow(id: ViewerWindow.id) }
        CommandGroup(replacing: .newItem) {
            Button("New Window") { openSeparateWindow() }.keyboardShortcut("n")
            Button("New Tab") { openTab() }.keyboardShortcut("t")
            Divider()
            Button("Open…") { if let focused { FilePanels.open(in: focused) } }.keyboardShortcut("o").disabled(focused == nil)
            Menu("Open Recent") {
                ForEach(RecentFiles.shared.urls, id: \.self) { url in
                    Button(url.lastPathComponent) { if let focused { FilePanels.open(url, in: focused) } }
                }
                Divider()
                Button("Clear Menu") { RecentFiles.shared.clear() }.disabled(RecentFiles.shared.urls.isEmpty)
            }
            .disabled(focused == nil)
            Menu("Examples") {
                ForEach(Example.all) { example in Button(example.title) { focused?.open(example) } }
                Divider()
                Button("Hydrogen Atom") { focused?.showHydrogen() }
            }
            .disabled(focused == nil)
        }
        CommandGroup(before: .saveItem) {   // Close stays
            Button("Save Picture…") { model?.showsPictureSheet = true }.keyboardShortcut("s").disabled(model?.canMakePicture != true)
            Menu("Export") {
                ForEach(PictureOptions.Format.allCases) { format in
                    Button("Picture as \(format.title)…") {
                        UserDefaults.standard.set(format.rawValue, forKey: PictureSheet.formatKey)
                        model?.showsPictureSheet = true
                    }
                    .disabled(model?.canMakePicture != true)
                }
                Divider()
                Button("Geometry as XYZ…") { if let model { FilePanels.exportXYZ(of: model) } }
                Button("Every Geometry as XYZ…") { if let model { FilePanels.exportXYZ(of: model, everyGeometry: true) } }.disabled(model?.info?.sequences.isEmpty != false)
                Divider()
                Button("Orbital or Density as Cube…") { if let model { FilePanels.exportCube(of: model) } }.disabled(model?.choice == nil)
                Button("Surface as OBJ…") { if let model { FilePanels.exportOBJ(of: model) } }.disabled(model?.choice == nil)
            }
            .disabled(model == nil)
        }
        CommandGroup(after: .pasteboard) {
            Button("Copy Picture") { if let model { FilePanels.copyPicture(of: model) } }.keyboardShortcut("c", modifiers: [.command, .shift]).disabled(model == nil)
        }
        CommandGroup(before: .toolbar) {
            Group {
                ForEach(ViewerModel.Page.allCases) { page in
                    Button(page.title) { model?.select(page: page) }.keyboardShortcut(KeyEquivalent(Character("\(page.rawValue + 1)")))
                }
                Divider()
                Button("Reset View") { model?.resetView() }.keyboardShortcut("0")
                ForEach(0..<3, id: \.self) { axis in
                    let name = ["x", "y", "z"][axis]
                    Button("Along \(name)") { model?.look(along: axis) }.keyboardShortcut(KeyEquivalent(Character(name)), modifiers: [.command, .option])
                }
                Divider()
                Button(model?.isPlaying == true ? "Pause" : "Play") { model?.togglePlay() }
                    .keyboardShortcut("p", modifiers: [.command, .option])
                    .disabled(model?.sequence == nil && model?.mode == nil)
                Button("Next Orbital, Mode or Geometry") { model?.step(1) }.keyboardShortcut("]").disabled(model?.canStep != true)
                Button("Previous Orbital, Mode or Geometry") { model?.step(-1) }.keyboardShortcut("[").disabled(model?.canStep != true)
                Divider()
            }
            .disabled(model == nil)
            Button(showsInspector ? "Hide Inspector" : "Show Inspector") { showsInspector.toggle() }.keyboardShortcut("i", modifiers: [.command, .option]).disabled(model == nil)
            Picker("Appearance", selection: $appearance) { ForEach(AppearanceChoice.allCases) { Text($0.title).tag($0) } }
            Divider()
        }
        CommandGroup(replacing: .help) {
            Link("ΨView on GitHub", destination: URL(string: "https://github.com/karoly-kubicsko/PsiView-macOS")!)
        }
    }

    // MARK: windows and tabs, as in ΨLab

    /// The window that openWindow brings up: it appears after a moment.
    private func newWindow(then action: @escaping (NSWindow) -> Void) {
        let before = Set(NSApp.windows.map(ObjectIdentifier.init))
        openWindow(id: ViewerWindow.id)
        Task {
            for _ in 0..<40 {
                if let window = NSApp.windows.first(where: { !before.contains(ObjectIdentifier($0)) && $0.canBecomeMain }) { return action(window) }
                try? await Task.sleep(for: .milliseconds(25))
            }
        }
    }

    private func openTab() {
        let host = NSApp.keyWindow ?? NSApp.mainWindow
        newWindow { window in
            if let host, host !== window, window.tabGroup !== host.tabGroup || host.tabGroup == nil { host.addTabbedWindow(window, ordered: .above) }
            window.makeKeyAndOrderFront(nil)
        }
    }

    /// A window of its own also where the system would add a tab.
    private func openSeparateWindow() {
        newWindow { window in
            if let group = window.tabGroup, group.windows.count > 1 { window.moveTabToNewWindow(nil) }
            window.makeKeyAndOrderFront(nil)
        }
    }
}
