//
//  PictureTests.swift
//  PsiViewTests
//
//  Pictures as files: what the system makes of the PDF and SVG files, and of the ray-traced PNG, against the picture of the
//  Metal renderer.
//

import AppKit
import ImageIO
import XCTest
@testable import PsiView

@MainActor
final class PictureTests: XCTestCase {
    private let width = 480, height = 360

    /// Pixels on white paper
    private func onPaper(_ draw: (CGContext) throws -> Void) throws -> [UInt8] {
        var bytes = [UInt8](repeating: 0, count: 4 * width * height)
        let context = try XCTUnwrap(CGContext(data: &bytes, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 4 * width,
                                              space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue))
        context.setFillColor(CGColor(srgbRed: 1, green: 1, blue: 1, alpha: 1))
        context.fill(CGRect(x: 0, y: 0, width: width, height: height))
        context.interpolationQuality = .high
        try draw(context)
        return try withExtendedLifetime(context) { Array(UnsafeRawBufferPointer(start: try XCTUnwrap(context.data), count: bytes.count)) }
    }

    /// The mean difference between two pictures, of 255
    private func difference(_ a: [UInt8], _ b: [UInt8]) -> Double {
        var sum = 0
        for k in stride(from: 0, to: a.count, by: 4) { sum += (0..<3).map { abs(Int(a[k + $0]) - Int(b[k + $0])) }.max()! }
        return Double(sum) / Double(a.count / 4)
    }

    /// The highest occupied orbital of benzene, with labels
    private func benzene(_ change: (inout ViewerStyle) -> Void = { _ in }) throws -> CoreViewer {
        let document = try CoreDocument(contentsOf: XCTUnwrap(Example.named("benzene")).url)
        let v = CoreViewer()
        var style = ViewerStyle()
        style.labels = .elements
        style.occlusion = false   // which a drawing leaves out
        change(&style)
        v.setStyle(style, dark: false)
        v.setViewport(width: Double(width), height: Double(height), insets: Insets())
        v.setDocument(document)
        v.setSurface(try CoreSurface(CoreField(document, .orbital(0, 20)), level: 0.05, points: 60_000))
        v.resetView(animated: false)
        return v
    }

    private func options(_ format: PictureOptions.Format, followsLight: Bool = false, isTransparent: Bool) -> PictureOptions {
        PictureOptions(format: format, followsLight: followsLight, isTransparent: isTransparent, width: width, height: height)
    }

    private func image(_ png: Data) throws -> CGImage {
        try XCTUnwrap(CGImageSourceCreateImageAtIndex(XCTUnwrap(CGImageSourceCreateWithData(png as CFData, nil)), 0, nil))
    }

    func testRayTracedPNG() throws {
        let v = try benzene(), renderer = try MetalRenderer(), page = CGRect(x: 0, y: 0, width: width, height: height)
        for isTransparent in [true, false] {
            let png = try CoreScene(of: v, shape: 4.0 / 3, isTransparent: isTransparent).picture(options(.png, followsLight: true, isTransparent: isTransparent))
            let picture = try image(png)
            XCTAssertEqual(picture.width, width)
            XCTAssertEqual(picture.height, height)
            XCTAssertEqual([.none, .noneSkipLast, .noneSkipFirst].contains(picture.alphaInfo), !isTransparent)
            let metal = try renderer.picture(of: v, width: width, height: height, transparent: isTransparent)
            let d = difference(try onPaper { $0.draw(picture, in: page) }, try onPaper { $0.draw(metal, in: page) })
            print("ray-traced PNG, transparent \(isTransparent): differs by \(d)")
            XCTAssertLessThan(d, 2.5)
        }
        // nothing in the corner, not even white
        let png = try CoreScene(of: v, shape: 1, isTransparent: true).picture(PictureOptions(followsLight: true, isTransparent: true, width: 60, height: 60))
        var corner: [UInt8] = [9, 9, 9, 9]
        let context = try XCTUnwrap(CGContext(data: &corner, width: 1, height: 1, bitsPerComponent: 8, bytesPerRow: 4, space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue))
        context.clear(CGRect(x: 0, y: 0, width: 1, height: 1))
        context.draw(try image(png), in: CGRect(x: 0, y: 0, width: 60, height: 60))
        XCTAssertEqual(try XCTUnwrap(context.data).load(as: UInt32.self), 0)
        let properties = try XCTUnwrap(CGImageSourceCopyPropertiesAtIndex(XCTUnwrap(CGImageSourceCreateWithData(png as CFData, nil)), 0, nil) as? [CFString: Any])
        XCTAssertEqual(try XCTUnwrap(properties[kCGImagePropertyDPIWidth] as? Double), 300, accuracy: 0.5)
    }

    func testPDF() throws {
        let v = try benzene(), renderer = try MetalRenderer()
        // also much smaller and much larger than the view
        for (followsLight, isTransparent, centimetres) in [(false, true, 17.4), (false, false, 17.4), (true, true, 17.4), (false, true, 8.4), (false, true, 40)] {
            var o = options(.pdf, followsLight: followsLight, isTransparent: isTransparent)
            o.centimetres = centimetres
            let pdf = try CoreScene(of: v, shape: 4.0 / 3, isTransparent: isTransparent).picture(o)
            let document = try XCTUnwrap(CGPDFDocument(XCTUnwrap(CGDataProvider(data: pdf as CFData)))), page = try XCTUnwrap(document.page(at: 1)), box = page.getBoxRect(.mediaBox)
            XCTAssertEqual(document.numberOfPages, 1)
            XCTAssertEqual(box.width, centimetres / 2.54 * 72, accuracy: 0.02)
            XCTAssertEqual(box.height, 0.75 * box.width, accuracy: 0.02)
            let drawn = try onPaper { context in
                context.scaleBy(x: CGFloat(width) / box.width, y: CGFloat(height) / box.height)
                context.drawPDFPage(page)
            }
            let metal = try renderer.picture(of: v, width: width, height: height, transparent: isTransparent)
            let d = difference(drawn, try onPaper { $0.draw(metal, in: CGRect(x: 0, y: 0, width: width, height: height)) })
            print("PDF, ray-traced \(followsLight), transparent \(isTransparent), \(centimetres) cm: differs by \(d)")
            XCTAssertLessThan(d, 3)
        }
    }

    func testSVG() throws {
        let v = try benzene(), renderer = try MetalRenderer()
        for isTransparent in [false, true] {
            let svg = try CoreScene(of: v, shape: 4.0 / 3, isTransparent: isTransparent).picture(options(.svg, isTransparent: isTransparent))
            XCTAssertNoThrow(try XMLDocument(data: svg))
            let picture = try XCTUnwrap(NSImage(data: svg))
            XCTAssertTrue(picture.isValid)
            XCTAssertEqual(picture.size.width / picture.size.height, 4.0 / 3, accuracy: 0.01)
            let drawn = try onPaper { context in
                NSGraphicsContext.saveGraphicsState()
                NSGraphicsContext.current = NSGraphicsContext(cgContext: context, flipped: false)
                picture.draw(in: CGRect(x: 0, y: 0, width: width, height: height))
                NSGraphicsContext.restoreGraphicsState()
            }
            let metal = try renderer.picture(of: v, width: width, height: height, transparent: isTransparent)
            let d = difference(drawn, try onPaper { $0.draw(metal, in: CGRect(x: 0, y: 0, width: width, height: height)) })
            print("SVG, transparent \(isTransparent): differs by \(d)")
            XCTAssertLessThan(d, 3.5)
        }
    }

    func testMakingAPictureInTheBackground() async throws {
        let model = ViewerModel()
        XCTAssertFalse(model.canMakePicture)
        model.open(try XCTUnwrap(Example.named("water")).url)
        let end = Date().addingTimeInterval(60)
        while (model.document == nil || model.isComputing) && Date() < end { try await Task.sleep(for: .milliseconds(10)) }
        XCTAssertTrue(model.canMakePicture)
        // a large one takes a while, tells how far it is, and can be stopped
        var made = 0
        model.makePicture(PictureOptions(followsLight: true, width: 6000, height: 4500), done: { _ in made += 1 })
        XCTAssertFalse(model.canMakePicture)
        while (model.pictureProgress ?? 1) < 0.01 && Date() < end { try await Task.sleep(for: .milliseconds(10)) }
        XCTAssertGreaterThan(try XCTUnwrap(model.pictureProgress), 0)
        model.stopPicture()
        XCTAssertTrue(model.canMakePicture)
        // the next one goes through, to a file
        let url = FileManager.default.temporaryDirectory.appendingPathComponent("water.pdf")
        model.makePicture(PictureOptions(format: .pdf), finish: { try $0.write(to: url) }, done: { data in
            made += 1
            XCTAssertTrue(data.starts(with: Data("%PDF-1.4".utf8)))
        })
        while model.pictureProgress != nil && Date() < end { try await Task.sleep(for: .milliseconds(10)) }
        XCTAssertEqual(made, 1, "the one that was stopped is not heard of")
        XCTAssertNil(model.alert)
        XCTAssertNotNil(CGPDFDocument(url as CFURL))
        try? FileManager.default.removeItem(at: url)
        // where nothing can be written there is a message
        model.makePicture(PictureOptions(format: .svg), finish: { try $0.write(to: URL(fileURLWithPath: "/nowhere/water.svg")) }, done: { _ in made += 1 })
        while model.pictureProgress != nil && Date() < end { try await Task.sleep(for: .milliseconds(10)) }
        XCTAssertEqual(made, 1)
        XCTAssertNotNil(model.alert)
    }
}
