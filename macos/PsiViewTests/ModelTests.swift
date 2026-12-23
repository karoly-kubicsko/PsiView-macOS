//
//  ModelTests.swift
//  PsiViewTests
//
//  The examples in the application, and the model of a window with the real core behind it.
//

import SwiftUI
import XCTest
@testable import PsiView

@MainActor
final class ModelTests: XCTestCase {
    /// Lets the main actor run until something has happened.
    private func wait(_ seconds: Double = 60, _ what: String = "nothing happened in time", file: StaticString = #filePath, line: UInt = #line, until done: () -> Bool) async {
        let end = Date().addingTimeInterval(seconds)
        while !done() && Date() < end { try? await Task.sleep(for: .milliseconds(10)) }
        XCTAssertTrue(done(), what, file: file, line: line)
    }

    private func opened(_ name: String) async throws -> ViewerModel {
        let model = ViewerModel()
        let example = try XCTUnwrap(Example.named(name))
        model.open(example.url)
        await wait { model.document != nil && !model.isComputing }
        return model
    }

    func testExamples() throws {
        XCTAssertEqual(Example.all.count, 10)
        for example in Example.all {
            let info = try CoreDocument(contentsOf: example.url).info
            XCTAssertFalse(info.atoms.isEmpty, example.file)
            XCTAssertFalse(info.facts.isEmpty, example.file)
            switch example.show {
            case "mode": XCTAssertFalse(info.modes.isEmpty, example.file)
            case "sequence": XCTAssertFalse(info.sequences.isEmpty, example.file)
            default: XCTAssertNotNil(info.field(named: example.show), example.file)
            }
        }
    }

    func testWhatIsShownFirst() async throws {
        let model = try await opened("water")
        XCTAssertEqual(model.info?.title, "H₂O")
        XCTAssertEqual(model.page, .orbitals)
        XCTAssertEqual(model.choice, .orbital(0, 4))
        XCTAssertEqual(model.level, 0.05, accuracy: 1e-9)
        XCTAssertTrue(model.surfaceNote.hasPrefix("Orbital 5 (HOMO), ε = −0.50899 Eₕ."), model.surfaceNote)
        XCTAssertEqual(model.viewer.picture.layer_count, 2)
    }

    func testIsovalue() async throws {
        let model = try await opened("water")
        model.levelExponent = -1.7
        await wait { !model.isComputing }
        try await Task.sleep(for: .milliseconds(300))   // the fine surface follows
        await wait { !model.isComputing }
        model.choose(.orbital(0, 3))
        await wait { !model.isComputing }
        XCTAssertEqual(log10(model.level), -1.7, accuracy: 1e-9, "an isovalue set by hand stays")
        model.enclose(0.8)
        await wait { !model.isComputing }
        XCTAssertTrue(model.surfaceNote.contains("80 %"), model.surfaceNote)
    }

    func testSlice() async throws {
        let model = try await opened("formaldehyde")
        model.sliceIsOn = true
        await wait { model.viewer.picture.slice != nil }
        XCTAssertEqual(model.planeNames[0], "Molecular plane")
        XCTAssertEqual(model.sliceNote, "")
        model.choose(model.info?.field(named: "LUMO"))
        await wait { model.sliceNote.contains("nodal plane") }
        model.sliceIsOn = false
        XCTAssertNil(model.viewer.picture.slice)
    }

    func testMotion() async throws {
        let model = try await opened("water")
        model.select(page: .motion)
        XCTAssertEqual(model.sequence, 0)
        XCTAssertEqual(model.position, 4)
        model.showMode(1)
        XCTAssertEqual(model.mode, 1)
        XCTAssertNil(model.sequence)
        XCTAssertTrue(model.isPlaying)
        model.step(1)
        model.step(1)
        XCTAssertEqual(model.mode, 2, "the last one")
        model.choose(.orbital(0, 4))
        XCTAssertNil(model.mode, "orbitals belong to the molecule at rest")
        XCTAssertFalse(model.isPlaying)
    }

    func testMeasuringAndExport() async throws {
        let model = try await opened("water")
        model.select(atoms: [1, 0, 2])
        XCTAssertTrue(model.measurement.contains("104."), model.measurement)
        model.keepMeasurement()
        XCTAssertEqual(model.keptMeasurements, 1)
        model.clearMeasurements()
        XCTAssertEqual(model.keptMeasurements, 0)
        XCTAssertTrue(model.xyz().hasPrefix("3\n"))
        XCTAssertEqual(model.xyz(everyGeometry: true).components(separatedBy: "\n").filter { $0 == "3" }.count, 5)
        let cube = try XCTUnwrap(model.cubeSource)()
        XCTAssertEqual(try CoreDocument(text: cube, name: "homo.cube").info.volumes.count, 1)
        let obj = try XCTUnwrap(model.surface).obj(palette: 0, swapColours: false, paintRange: 0)
        XCTAssertTrue(obj.contains("\no positive\nv "))
    }

    func testBothSpins() async throws {
        let model = try await opened("allyl-radical")
        XCTAssertEqual(model.info?.orbitalSets.count, 2)
        model.choose(set: 1)
        await wait { !model.isComputing }
        XCTAssertEqual(model.choice, .orbital(1, 10), "the HOMO of the other spin")
        XCTAssertTrue(model.surfaceNote.hasPrefix("β orbital 11 (HOMO)"), model.surfaceNote)
    }

    func testPotential() async throws {
        let model = try await opened("water")
        model.choose(model.info?.field(named: "potential"))
        await wait { !model.isComputing }
        XCTAssertTrue(model.surfaceNote.hasPrefix("Electrostatic potential. The surface encloses 99"), model.surfaceNote)
        XCTAssertEqual(model.viewer.picture.layer_count, 1)
        XCTAssertNotNil(model.viewer.layer(0).colours)
    }

    func testHydrogenLikeAtoms() async throws {
        let model = ViewerModel()
        model.showHydrogen()
        await wait { !model.isComputing }
        XCTAssertEqual(model.choice.flatMap { model.info?.title(of: $0) }, "3d z²")
        model.nuclearCharge = 3
        await wait { !model.isComputing }
        XCTAssertEqual(model.nuclearCharge, 3)
        XCTAssertEqual(model.choice.flatMap { model.info?.title(of: $0) }, "3d z²")
    }

    func testAFileThatCannotBeShown() async throws {
        let model = try await opened("water")
        let url = FileManager.default.temporaryDirectory.appendingPathComponent("bad.xyz")
        try Data("this is not a molecule\n".utf8).write(to: url)
        model.open(url)
        await wait { model.alert != nil }
        XCTAssertTrue(model.alert?.contains("An XYZ file starts with the number of atoms") == true, model.alert ?? "")
        XCTAssertEqual(model.info?.title, "H₂O", "the file before stays")
    }

    func testCharts() throws {
        let info = try CoreDocument(contentsOf: XCTUnwrap(Example.named("benzene")).url).info
        let charts: [(name: String, view: AnyView, height: CGFloat)] = [
            ("levels", AnyView(LevelDiagram(set: info.orbitalSets[0], selected: 20) { _ in }), 214),
            ("energies", AnyView(EnergyChart(sequence: info.sequences[0], position: 1) { _ in }), 132),
            ("spectrum", AnyView(SpectrumChart(modes: info.modes, selected: 4) { _ in }), 132)
        ]
        for chart in charts {
            let window = NSWindow(contentRect: CGRect(x: 0, y: 0, width: 286, height: chart.height), styleMask: [.borderless], backing: .buffered, defer: false)
            window.isReleasedWhenClosed = false
            let host = NSHostingView(rootView: chart.view)
            window.contentView = host
            host.layoutSubtreeIfNeeded()
            let picture = try XCTUnwrap(host.bitmapImageRepForCachingDisplay(in: host.bounds))
            host.cacheDisplay(in: host.bounds, to: picture)
            var drawn = 0
            for y in 0..<picture.pixelsHigh {
                for x in 0..<picture.pixelsWide where (picture.colorAt(x: x, y: y)?.alphaComponent ?? 0) > 0.5 { drawn += 1 }
            }
            XCTAssertGreaterThan(drawn, 300, chart.name)
            window.close()
        }
    }

    func testNumbers() {
        XCTAssertEqual(fixed(-1.25, 2), "−1.25")
        XCTAssertEqual(fixed(-0.0004, 3), "0.000")
        XCTAssertEqual(formatLevel(0.05), "0.0500")
        XCTAssertEqual(CoreDocument.fileExtensions.contains("molden"), true)
    }

    func testStyleIsKept() throws {
        let defaults = try XCTUnwrap(UserDefaults(suiteName: "org.psilab.PsiViewTests"))
        defaults.removePersistentDomain(forName: "org.psilab.PsiViewTests")
        XCTAssertEqual(ViewerStyle.stored(in: defaults), ViewerStyle())
        var style = ViewerStyle()
        style.surface = .mesh
        style.opacity = 0.7
        style.store(in: defaults)
        XCTAssertEqual(ViewerStyle.stored(in: defaults), style)
    }
}
