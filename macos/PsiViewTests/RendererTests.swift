//
//  RendererTests.swift
//  PsiViewTests
//
//  What the Metal renderer draws, looked at pixel by pixel (as linux/tests/test_renderer.cpp does with OpenGL).
//

import XCTest
@testable import PsiView

@MainActor
final class RendererTests: XCTestCase {
    private struct Pixels {
        let width: Int, height: Int
        let bytes: [UInt8]

        init(_ image: CGImage) throws {
            width = image.width
            height = image.height
            var bytes = [UInt8](repeating: 0, count: 4 * image.width * image.height)
            let context = try XCTUnwrap(CGContext(data: &bytes, width: image.width, height: image.height, bitsPerComponent: 8, bytesPerRow: 4 * image.width,
                                                  space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue))
            context.draw(image, in: CGRect(x: 0, y: 0, width: image.width, height: image.height))
            self.bytes = bytes
        }
        /// From the upper left corner
        func at(_ x: Int, _ y: Int) -> SIMD4<Int> {
            let i = 4 * (y * width + x)
            return SIMD4(Int(bytes[i]), Int(bytes[i + 1]), Int(bytes[i + 2]), Int(bytes[i + 3]))
        }
        var blackCount: Int { stride(from: 0, to: bytes.count, by: 4).filter { bytes[$0] == 0 && bytes[$0 + 1] == 0 && bytes[$0 + 2] == 0 }.count }
    }

    private func viewer(_ document: CoreDocument, _ change: (inout ViewerStyle) -> Void = { _ in }, width: Double = 300, height: Double = 300) -> CoreViewer {
        let v = CoreViewer()
        var style = ViewerStyle()
        change(&style)
        v.setStyle(style, dark: false)
        v.setViewport(width: width, height: height, insets: Insets())
        v.setDocument(document)
        return v
    }

    func testAnAtomIsADiscInTheMiddle() throws {
        let renderer = try MetalRenderer(), oxygen = try CoreDocument(text: "1\n\nO 0 0 0\n", name: "o.xyz")
        for perspective in [false, true] {
            let v = viewer(oxygen) { $0.perspective = perspective; $0.representation = .spheres }
            let p = try Pixels(renderer.picture(of: v, width: 300, height: 300, transparent: true, series: 4))
            let middle = p.at(150, 150)
            XCTAssertEqual(middle.w, 255)
            XCTAssertGreaterThan(middle.x, 150, "oxygen is red")
            XCTAssertLessThan(middle.y, middle.x * 6 / 10)
            XCTAssertEqual(p.at(2, 2).w, 0, "transparent")
            let row = (0..<300).filter { p.at($0, 150).w > 127 }, column = (0..<300).filter { p.at(150, $0).w > 127 }
            XCTAssertEqual(row.count, column.count, accuracy: 2, "round")
            XCTAssertEqual(try XCTUnwrap(row.first) + XCTUnwrap(row.last), 299, accuracy: 2, "centred")
            XCTAssertEqual(try XCTUnwrap(column.first) + XCTUnwrap(column.last), 299, accuracy: 2)
        }
    }

    /// Up is up and left is left: three different atoms are where the camera projects them.
    func testOrientation() throws {
        let renderer = try MetalRenderer(), d = try CoreDocument(text: "3\n\nO 0 0 0\nN 3 0 0\nCl 0 3 0\n", name: "corner.xyz")
        let v = viewer(d) { $0.perspective = false; $0.representation = .spheres }
        v.look(along: 2)
        for _ in 0..<200 where v.advance() { usleep(5000) }
        let p = try Pixels(renderer.picture(of: v, width: 300, height: 300, transparent: true, series: 2))
        // chlorine is green, nitrogen blue, oxygen red
        for (index, dominant) in [(2, 1), (1, 2), (0, 0)] {
            var x = 0.0, y = 0.0
            XCTAssertTrue(pv_viewer_project_atom(v.handle, Int32(index), &x, &y))
            let c = p.at(Int(x), Int(y))
            let channels = [c.x, c.y, c.z]
            XCTAssertEqual(channels.firstIndex(of: channels.max()!), dominant, "atom \(index) at \(Int(x)), \(Int(y)): \(channels)")
        }
    }

    func testNoViewHasHoles() async throws {
        let renderer = try MetalRenderer(), water = try CoreDocument(contentsOf: XCTUnwrap(Example.named("water")).url)
        let field = try CoreField(water, .orbital(0, 4)), surface = try CoreSurface(field, level: 0.05, points: 40_000)
        var spots = 0
        for k in 0..<40 {
            let v = viewer(water, { s in
                s.perspective = k % 2 == 0
                s.surface = ViewerStyle.Surface.allCases[k / 2 % 3]
                s.background = .white
            }, width: 200, height: 160)
            if k % 3 != 0 { v.setSurface(surface) }
            v.select([0, 1, 2])
            if k > 5 { v.turn(right: Double(k) * 0.7, down: Double(k) * 0.31) } else { v.look(along: k % 3, fromBehind: k > 2) }
            for _ in 0..<20 where v.advance() { usleep(1000) }
            spots += try Pixels(renderer.picture(of: v, width: 200, height: 160, transparent: false, series: 3)).blackCount
        }
        XCTAssertEqual(spots, 0)
    }

    func testPicturesOfEveryShape() throws {
        let renderer = try MetalRenderer(), ethylene = try CoreDocument(contentsOf: XCTUnwrap(Example.named("ethylene")).url)
        let v = viewer(ethylene, width: 900, height: 600)
        v.setViewport(width: 900, height: 600, insets: Insets(left: 280, top: 60, right: 280, bottom: 20))
        v.resetView(animated: false)
        for (width, height) in [(600, 400), (150, 500), (500, 150)] {
            let p = try Pixels(renderer.picture(of: v, width: width, height: height, transparent: true, series: 1))
            XCTAssertEqual(p.width, width)
            XCTAssertEqual(p.height, height)
            XCTAssertEqual(p.at(width / 2, height / 2).w, 255)
            XCTAssertTrue((0..<height).allSatisfy { p.at(0, $0).w == 0 && p.at(width - 1, $0).w == 0 }, "nothing is cut off at the sides")
        }
    }

    func testLabels() throws {
        let renderer = try MetalRenderer(), water = try CoreDocument(contentsOf: XCTUnwrap(Example.named("water")).url)
        let plain = try Pixels(renderer.picture(of: viewer(water) { $0.background = .white }, width: 300, height: 300, transparent: false, series: 2))
        let marked = try Pixels(renderer.picture(of: viewer(water) { $0.background = .white; $0.labels = .numbers; $0.axes = true }, width: 300, height: 300, transparent: false, series: 2))
        let different = stride(from: 0, to: plain.bytes.count, by: 4).filter { abs(Int(plain.bytes[$0]) - Int(marked.bytes[$0])) > 40 }.count
        XCTAssertGreaterThan(different, 200)
    }
}
