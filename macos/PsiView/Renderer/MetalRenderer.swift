//
//  MetalRenderer.swift
//  PsiView
//
//  Draws a viewer of the core with Metal, into a window or into a picture. The steps are those of the OpenGL renderer of the
//  Linux application (linux/src/gl_renderer.cpp): the opaque parts with exact spheres and bars, how open their surroundings
//  are, light and background, the translucent parts layer by layer, the mean of a series of pictures, and the texts.
//

import CoreGraphics
import Foundation
import Metal

final class MetalRenderer {
    private static let peels = 6         // layers of translucent surfaces
    private static let seriesLength = 32

    /// The pictures a view of some size is made of.
    private final class Buffers {
        let width: Int, height: Int
        let parts: [any MTLTexture], depth: any MTLTexture
        let open: [any MTLTexture]
        let shaded: any MTLTexture, gathered: any MTLTexture, series: any MTLTexture
        let peel: [any MTLTexture], peelDepth: [any MTLTexture]
        let screen: any MTLTexture

        init(_ device: any MTLDevice, _ width: Int, _ height: Int) throws {
            self.width = width
            self.height = height
            func texture(_ format: MTLPixelFormat) throws -> any MTLTexture {
                let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: format, width: width, height: height, mipmapped: false)
                d.usage = [.renderTarget, .shaderRead]
                d.storageMode = .private
                guard let t = device.makeTexture(descriptor: d) else { throw RendererError(message: "There is not enough graphics memory for a picture of this size.") }
                return t
            }
            parts = try RenderLibrary.partFormats.map { try texture($0) }
            depth = try texture(RenderLibrary.depthFormat)
            open = try (0..<2).map { _ in try texture(RenderLibrary.openFormat) }
            shaded = try texture(RenderLibrary.lightFormat)
            gathered = try texture(RenderLibrary.lightFormat)
            series = try texture(RenderLibrary.lightFormat)
            peel = try (0..<2).map { _ in try texture(RenderLibrary.lightFormat) }
            peelDepth = try (0..<2).map { _ in try texture(RenderLibrary.depthFormat) }
            screen = try texture(RenderLibrary.screenFormat)
        }
    }

    private struct Layer {
        var positions: any MTLBuffer, normals: any MTLBuffer, colours: any MTLBuffer, triangles: any MTLBuffer
        var count: Int
    }

    private let library: RenderLibrary
    private var device: any MTLDevice { library.device }
    var queue: any MTLCommandQueue { library.queue }
    private let atlas: TextAtlas
    private var buffers: Buffers?

    // what has been given to the graphics card, with the versions of the core
    private var spheres: (any MTLBuffer)?, bars: (any MTLBuffer)?, solids: (any MTLBuffer)?, halos: (any MTLBuffer)?
    private var geometryVersion: UInt64 = 0
    private var layers: [UInt64: Layer] = [:]
    private var slice: (any MTLTexture)?
    private var sliceVersion: UInt64 = 0

    private var shownVersion: UInt64 = 0
    private var done = 0

    init() throws {
        library = try RenderLibrary.shared.get()
        atlas = try TextAtlas(device: library.device)
    }

    // MARK: - the window

    /// One picture into the window. While nothing changes the pictures of a series are averaged: smooth edges, smooth
    /// shadows. True while another picture would still improve it.
    func draw(_ viewer: CoreViewer, into target: any MTLTexture, _ commands: any MTLCommandBuffer) -> Bool {
        let width = target.width, height = target.height
        if buffers?.width != width || buffers?.height != height {
            buffers = nil   // its memory first
            buffers = try? Buffers(device, width, height)
            done = 0
        }
        guard let buffers else { return false }
        let picture = viewer.picture
        load(viewer, picture, commands)
        if picture.picture_version != shownVersion {
            shownVersion = picture.picture_version
            done = 0
        }
        if done < Self.seriesLength {
            render(viewer, picture, buffers, number: done, transparent: false, commands)
            average(buffers, number: done, commands)
            done += 1
        }
        present(viewer, buffers, smoothEdges: done < 3, transparent: false, commands)
        pass(commands, "window", colours: [target]) { e in
            e.setRenderPipelineState(library.pipeline("show"))
            e.setFragmentTexture(buffers.screen, index: 0)
            e.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
        }
        return done < Self.seriesLength
    }

    // MARK: - pictures

    /// A finished picture of any size. The camera is that of the viewer; everything in the free part of its view is in the
    /// picture, whatever its shape.
    func picture(of viewer: CoreViewer, width: Int, height: Int, transparent: Bool, series: Int = 32) throws -> CGImage {
        let v = CoreViewer(copy: viewer)
        let wide = max(viewer.viewport.freeWidth, 1), high = max(viewer.viewport.freeHeight, 1), ratio = Double(width) / Double(height)
        if ratio * high >= wide {
            v.setViewport(width: ratio * high, height: high, insets: Insets())
        } else {   // a narrow picture gets more above and below: nothing at the sides is cut off
            let more = 0.5 * (wide / ratio - high)
            v.setViewport(width: wide, height: wide / ratio, insets: Insets(top: more, bottom: more))
        }
        let b = try Buffers(device, width, height)
        guard let first = queue.makeCommandBuffer() else { throw RendererError(message: "Metal is not available at the moment.") }
        let list = v.picture
        load(v, list, first)
        first.commit()
        for k in 0..<max(series, 1) {
            guard let commands = queue.makeCommandBuffer() else { throw RendererError(message: "Metal is not available at the moment.") }
            render(v, list, b, number: k, transparent: transparent, commands)
            average(b, number: k, commands)
            commands.commit()
        }
        guard let last = queue.makeCommandBuffer(), let bytes = device.makeBuffer(length: 4 * width * height, options: .storageModeShared) else {
            throw RendererError(message: "There is not enough memory for a picture of this size.")
        }
        present(v, b, smoothEdges: false, transparent: transparent, last)
        if let blit = last.makeBlitCommandEncoder() {
            blit.copy(from: b.screen, sourceSlice: 0, sourceLevel: 0, sourceOrigin: MTLOrigin(x: 0, y: 0, z: 0), sourceSize: MTLSize(width: width, height: height, depth: 1),
                      to: bytes, destinationOffset: 0, destinationBytesPerRow: 4 * width, destinationBytesPerImage: 4 * width * height)
            blit.endEncoding()
        }
        last.commit()
        last.waitUntilCompleted()
        if let error = last.error { throw error }
        // the window starts afresh
        geometryVersion = 0
        sliceVersion = 0
        done = 0

        // row 0 of the renderer is at the bottom
        var rows = Data(capacity: 4 * width * height)
        for y in (0..<height).reversed() { rows.append(Data(bytes: bytes.contents() + 4 * width * y, count: 4 * width)) }
        guard let provider = CGDataProvider(data: rows as CFData),
              let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: 4 * width, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                  bitmapInfo: CGBitmapInfo(rawValue: (transparent ? CGImageAlphaInfo.premultipliedLast : .noneSkipLast).rawValue), provider: provider, decode: nil,
                                  shouldInterpolate: true, intent: .defaultIntent) else { throw RendererError(message: "The picture could not be made.") }
        return image
    }

    // MARK: - what is drawn

    private func buffer<Element>(_ list: UnsafePointer<Element>?, _ count: Int32) -> (any MTLBuffer)? {
        guard let list, count > 0 else { return nil }
        return device.makeBuffer(bytes: list, length: Int(count) * MemoryLayout<Element>.stride, options: .storageModeShared)
    }

    private func load(_ viewer: CoreViewer, _ p: pv_picture, _ commands: any MTLCommandBuffer) {
        if p.geometry_version != geometryVersion {
            geometryVersion = p.geometry_version
            spheres = buffer(p.spheres, p.sphere_count)
            bars = buffer(p.cylinders, p.cylinder_count)
            solids = buffer(p.vertices, p.vertex_count)
            halos = buffer(p.halos, p.halo_count)
        }
        var present: Set<UInt64> = []
        for k in 0..<Int(p.layer_count) {
            let l = viewer.layer(k)
            present.insert(l.version)
            guard layers[l.version] == nil, l.vertex_count > 0, l.triangle_count > 0 else { continue }
            let colours = l.colours.flatMap { device.makeBuffer(bytes: $0, length: 4 * Int(l.vertex_count), options: .storageModeShared) }
                ?? device.makeBuffer(length: 4 * Int(l.vertex_count), options: .storageModeShared)
            guard let positions = buffer(l.positions, 3 * l.vertex_count), let normals = buffer(l.normals, 3 * l.vertex_count), let colours,
                  let triangles = buffer(l.triangles, 3 * l.triangle_count) else { continue }
            layers[l.version] = Layer(positions: positions, normals: normals, colours: colours, triangles: triangles, count: 3 * Int(l.triangle_count))
        }
        layers = layers.filter { present.contains($0.key) }
        if p.slice_version != sliceVersion {
            sliceVersion = p.slice_version
            slice = nil
            if let pixels = p.slice, p.slice_size > 0 {
                let n = Int(p.slice_size)
                let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: n, height: n, mipmapped: true)
                d.usage = .shaderRead
                if let t = device.makeTexture(descriptor: d) {
                    t.replace(region: MTLRegionMake2D(0, 0, n, n), mipmapLevel: 0, withBytes: pixels, bytesPerRow: 4 * n)
                    if let blit = commands.makeBlitCommandEncoder() {
                        blit.generateMipmaps(for: t)
                        blit.endEncoding()
                    }
                    slice = t
                }
            }
        }
    }

    // MARK: - the steps

    private func pass(_ commands: any MTLCommandBuffer, _ label: String, colours: [any MTLTexture], keep: Bool = false, depth: (any MTLTexture)? = nil,
                      _ draw: (any MTLRenderCommandEncoder) -> Void) {
        let d = MTLRenderPassDescriptor()
        for (k, t) in colours.enumerated() {
            d.colorAttachments[k].texture = t
            d.colorAttachments[k].loadAction = keep ? .load : .clear
            d.colorAttachments[k].storeAction = .store
            d.colorAttachments[k].clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 0)
        }
        if let depth {
            d.depthAttachment.texture = depth
            d.depthAttachment.loadAction = .clear
            d.depthAttachment.storeAction = .store
            d.depthAttachment.clearDepth = 1
        }
        guard let e = commands.makeRenderCommandEncoder(descriptor: d) else { return }
        e.label = label
        if depth != nil { e.setDepthStencilState(library.nearer) }
        draw(e)
        e.endEncoding()
    }

    private func setScene(_ e: any MTLRenderCommandEncoder, _ u: pv_uniforms) {
        withUnsafeBytes(of: u) {
            e.setVertexBytes($0.baseAddress!, length: $0.count, index: 0)
            e.setFragmentBytes($0.baseAddress!, length: $0.count, index: 0)
        }
    }

    private func fullScreen(_ e: any MTLRenderCommandEncoder, _ name: String, _ textures: [(any MTLTexture, any MTLSamplerState)]) {
        e.setRenderPipelineState(library.pipeline(name))
        for (k, (t, s)) in textures.enumerated() {
            e.setFragmentTexture(t, index: k)
            e.setFragmentSamplerState(s, index: k)
        }
        e.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
    }

    /// The values of a surface shader: colour, style, and for the translucent ones the number of the layer.
    private struct SurfaceValues {
        var look: pv_surface_uniforms
        var layer: SIMD4<Int32>
    }

    private func drawLayer(_ e: any MTLRenderCommandEncoder, _ l: pv_layer, peel: Int) {
        guard let b = layers[l.version] else { return }
        var values = SurfaceValues(look: l.look, layer: SIMD4(Int32(peel), 0, 0, 0))
        e.setFragmentBytes(&values, length: MemoryLayout<SurfaceValues>.stride, index: 1)
        for (k, buffer) in [b.positions, b.normals, b.colours].enumerated() { e.setVertexBuffer(buffer, offset: 0, index: RenderLibrary.firstStream + k) }
        e.drawIndexedPrimitives(type: .triangle, indexCount: b.count, indexType: .uint32, indexBuffer: b.triangles, indexBufferOffset: 0)
    }

    private func render(_ viewer: CoreViewer, _ p: pv_picture, _ b: Buffers, number: Int, transparent: Bool, _ commands: any MTLCommandBuffer) {
        let u = viewer.uniforms(width: Double(b.width), height: Double(b.height), picture: number, transparent: transparent)
        let surfaces = (0..<Int(p.layer_count)).map(viewer.layer)
        let isGlass = { (l: pv_layer) in Int(l.look.style.0) == PV_SURFACE_GLASS }
        let stream = RenderLibrary.firstStream

        // ---- the opaque parts: colour, normal and depth of what is seen
        pass(commands, "parts", colours: b.parts, depth: b.depth) { e in
            setScene(e, u)
            if let spheres {
                e.setRenderPipelineState(library.pipeline("sphere"))
                e.setVertexBuffer(spheres, offset: 0, index: stream)
                e.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4, instanceCount: Int(p.sphere_count))
            }
            if let bars {
                e.setRenderPipelineState(library.pipeline("bar"))
                e.setVertexBuffer(bars, offset: 0, index: stream)
                e.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 14, instanceCount: Int(p.cylinder_count))
            }
            if let solids {
                e.setRenderPipelineState(library.pipeline("solid"))
                e.setVertexBuffer(solids, offset: 0, index: stream)
                e.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: Int(p.vertex_count))
            }
            e.setRenderPipelineState(library.pipeline("surface"))
            for l in surfaces where !isGlass(l) { drawLayer(e, l, peel: 0) }
        }

        // ---- how open the surroundings are
        if u.options.0 > 0 {
            pass(commands, "occlusion", colours: [b.open[0]]) { e in
                setScene(e, u)
                var samples = SIMD4<Int32>(15, 0, 0, 0)
                e.setFragmentBytes(&samples, length: 16, index: 1)
                fullScreen(e, "occlusion", [(b.depth, library.nearest), (b.parts[1], library.nearest)])
            }
            for k in 0..<2 {
                pass(commands, "blur", colours: [b.open[1 - k]]) { e in
                    setScene(e, u)
                    var direction = k == 0 ? SIMD4<Float>(1, 0, 0, 0) : SIMD4<Float>(0, 1, 0, 0)
                    e.setFragmentBytes(&direction, length: 16, index: 1)
                    fullScreen(e, "blur", [(b.open[k], library.linear), (b.depth, library.nearest)])
                }
            }
        }

        // ---- light and background
        pass(commands, "light", colours: [b.shaded]) { e in
            setScene(e, u)
            fullScreen(e, "shade", [(b.parts[0], library.nearest), (b.parts[1], library.nearest), (b.depth, library.nearest), (b.open[0], library.linear)])
        }

        // ---- the translucent parts, layer by layer from the front
        let hasGlass = surfaces.contains(where: isGlass)
        guard hasGlass || halos != nil || slice != nil else { return }
        pass(commands, "nothing gathered", colours: [b.gathered]) { _ in }
        for layer in 0..<Self.peels {
            let now = layer % 2, before = 1 - now
            pass(commands, "layer \(layer)", colours: [b.peel[now]], depth: b.peelDepth[now]) { e in
                setScene(e, u)
                for (k, t) in [b.depth, b.peelDepth[before]].enumerated() {
                    e.setFragmentTexture(t, index: k)
                    e.setFragmentSamplerState(library.nearest, index: k)
                }
                if hasGlass {
                    e.setRenderPipelineState(library.pipeline("glass surface"))
                    for l in surfaces where isGlass(l) { drawLayer(e, l, peel: layer) }
                }
                var number = SIMD4<Int32>(Int32(layer), 0, 0, 0)
                e.setFragmentBytes(&number, length: 16, index: 1)
                if let halos {
                    e.setRenderPipelineState(library.pipeline("halo"))
                    e.setVertexBuffer(halos, offset: 0, index: stream)
                    e.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4, instanceCount: Int(p.halo_count))
                }
                if let slice {
                    let c = p.slice_corners
                    var corners = [c.0, c.1, c.2, c.3].map { SIMD4<Float>($0.0, $0.1, $0.2, 1) }
                    e.setRenderPipelineState(library.pipeline("slice"))
                    e.setVertexBytes(&corners, length: 64, index: 1)
                    e.setFragmentTexture(slice, index: 2)
                    e.setFragmentSamplerState(library.mipmapped, index: 2)
                    e.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4)
                }
            }
            // under what has been gathered
            pass(commands, "gather", colours: [b.gathered], keep: true) { e in fullScreen(e, "under", [(b.peel[now], library.nearest)]) }
        }
        pass(commands, "glass over the rest", colours: [b.shaded], keep: true) { e in fullScreen(e, "over", [(b.gathered, library.nearest)]) }
    }

    /// The mean of the pictures of a series.
    private func average(_ b: Buffers, number: Int, _ commands: any MTLCommandBuffer) {
        pass(commands, "mean", colours: [b.series], keep: number > 0) { e in
            e.setBlendColor(red: 0, green: 0, blue: 0, alpha: 1 / Float(number + 1))
            fullScreen(e, "average", [(b.shaded, library.nearest)])
        }
    }

    /// From linear light to the screen, with the lines and texts over it.
    private func present(_ viewer: CoreViewer, _ b: Buffers, smoothEdges: Bool, transparent: Bool, _ commands: any MTLCommandBuffer) {
        let u = viewer.uniforms(width: Double(b.width), height: Double(b.height), picture: 0, transparent: transparent)
        let lines = viewer.lines
        let texts = textVertices(viewer.labels, scale: Double(u.options.2))
        pass(commands, "screen", colours: [b.screen]) { e in
            setScene(e, u)
            var smooth = SIMD4<UInt32>(smoothEdges ? 1 : 0, 0, 0, 0)
            e.setFragmentBytes(&smooth, length: 16, index: 1)
            fullScreen(e, "present", [(b.series, library.linear)])
            if let list = lines.withUnsafeBufferPointer({ buffer($0.baseAddress, Int32($0.count)) }) {
                e.setRenderPipelineState(library.pipeline("line"))
                e.setVertexBuffer(list, offset: 0, index: RenderLibrary.firstStream)
                e.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4, instanceCount: lines.count)
            }
            if let list = texts.withUnsafeBufferPointer({ buffer($0.baseAddress, Int32($0.count)) }) {
                e.setRenderPipelineState(library.pipeline("text"))
                e.setVertexBuffer(list, offset: 0, index: RenderLibrary.firstStream)
                e.setFragmentTexture(atlas.texture, index: 0)
                e.setFragmentSamplerState(library.linear, index: 0)
                e.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: texts.count / 5)
            }
        }
    }

    /// Two triangles for every text: position in pixels, position in the atlas, opacity.
    private func textVertices(_ labels: [pv_label], scale: Double) -> [Float] {
        attempts: for _ in 0..<2 {
            var data: [Float] = []
            for l in labels {
                guard let e = atlas.find(l, scale: scale) else { continue attempts }
                // on whole pixels, so that the letters stay sharp
                let x0 = Float((Double(l.x) * scale - 0.5 * Double(e.width)).rounded()), y0 = Float((Double(l.y) * scale - 0.5 * Double(e.height)).rounded())
                let x1 = x0 + Float(e.width), y1 = y0 + Float(e.height), s = 1 / Float(TextAtlas.size)
                let u0 = Float(e.x) * s, v0 = Float(e.y) * s, u1 = Float(e.x + e.width) * s, v1 = Float(e.y + e.height) * s
                for (x, y, u, v) in [(x0, y0, u0, v0), (x1, y0, u1, v0), (x0, y1, u0, v1), (x0, y1, u0, v1), (x1, y0, u1, v0), (x1, y1, u1, v1)] { data += [x, y, u, v, l.opacity] }
            }
            return data
        }
        return []
    }
}
