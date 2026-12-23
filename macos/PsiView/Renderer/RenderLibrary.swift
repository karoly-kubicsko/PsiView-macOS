//
//  RenderLibrary.swift
//  PsiView
//
//  The shaders and pipelines, made once for all windows. The shaders are those of the Linux application, translated to
//  Metal (Shaders.msl, written by macos/tools/translate_shaders.py) and compiled when the application starts.
//

import Foundation
import Metal

struct RendererError: LocalizedError {
    let message: String
    var errorDescription: String? { message }
}

final class RenderLibrary {
    static let shared = Result { try RenderLibrary() }

    /// Colour with glow, normal with tag: what the opaque parts leave for the shading.
    static let partFormats: [MTLPixelFormat] = [.rgba8Unorm, .rgba16Float]
    static let lightFormat = MTLPixelFormat.rgba16Float
    static let openFormat = MTLPixelFormat.r8Unorm
    static let screenFormat = MTLPixelFormat.rgba8Unorm
    static let depthFormat = MTLPixelFormat.depth32Float
    static let windowFormat = MTLPixelFormat.bgra8Unorm

    let device: any MTLDevice
    let queue: any MTLCommandQueue
    let nearest: any MTLSamplerState
    let linear: any MTLSamplerState
    let mipmapped: any MTLSamplerState
    let nearer: any MTLDepthStencilState
    private var pipelines: [String: any MTLRenderPipelineState] = [:]

    private enum Blend {
        case none, over, under, average
    }

    /// Vertex streams start here: buffer 0 is the scene, 1 the values of a shader.
    static let firstStream = 2

    init() throws {
        guard let device = MTLCreateSystemDefaultDevice(), let queue = device.makeCommandQueue() else {
            throw RendererError(message: "ΨView draws with Metal, which this Mac does not offer.")
        }
        self.device = device
        self.queue = queue

        func sampler(_ filter: MTLSamplerMinMagFilter, mipmaps: Bool = false) throws -> any MTLSamplerState {
            let d = MTLSamplerDescriptor()
            d.minFilter = filter
            d.magFilter = filter
            d.mipFilter = mipmaps ? .linear : .notMipmapped
            d.maxAnisotropy = mipmaps ? 4 : 1
            guard let s = device.makeSamplerState(descriptor: d) else { throw RendererError(message: "Metal could not make a sampler.") }
            return s
        }
        nearest = try sampler(.nearest)
        linear = try sampler(.linear)
        mipmapped = try sampler(.linear, mipmaps: true)
        let depth = MTLDepthStencilDescriptor()
        depth.depthCompareFunction = .less
        depth.isDepthWriteEnabled = true
        guard let nearer = device.makeDepthStencilState(descriptor: depth) else { throw RendererError(message: "Metal could not make a depth state.") }
        self.nearer = nearer

        guard let url = Bundle.main.url(forResource: "Shaders", withExtension: "msl"), let source = try? String(contentsOf: url, encoding: .utf8) else {
            throw RendererError(message: "The shaders are missing from the application.")
        }
        var functions: [String: any MTLFunction] = [:]
        for part in source.components(separatedBy: "\n//// ").dropFirst() {
            let name = String(part.prefix { !$0.isNewline })
            functions[name] = try Self.compile("//" + part, name, device)
        }
        functions["show_vertex"] = try Self.compile(Self.showSource, "show_vertex", device)
        functions["show_fragment"] = try Self.compile(Self.showSource, "show_fragment", device)

        func make(_ name: String, _ shaders: String, _ colours: [MTLPixelFormat], depth: Bool = false, blend: Blend = .none, streams: MTLVertexDescriptor? = nil) throws {
            let d = MTLRenderPipelineDescriptor()
            d.label = name
            d.vertexFunction = functions[shaders + "_vertex"]
            d.fragmentFunction = functions[shaders + "_fragment"]
            d.vertexDescriptor = streams
            for (k, format) in colours.enumerated() { d.colorAttachments[k].pixelFormat = format }
            if depth { d.depthAttachmentPixelFormat = Self.depthFormat }
            if blend != .none, let c = d.colorAttachments[0] {
                c.isBlendingEnabled = true
                let (source, destination): (MTLBlendFactor, MTLBlendFactor) = switch blend {
                case .under: (.oneMinusDestinationAlpha, .one)
                case .average: (.blendAlpha, .oneMinusBlendAlpha)
                default: (.one, .oneMinusSourceAlpha)
                }
                c.sourceRGBBlendFactor = source
                c.sourceAlphaBlendFactor = source
                c.destinationRGBBlendFactor = destination
                c.destinationAlphaBlendFactor = destination
            }
            pipelines[name] = try device.makeRenderPipelineState(descriptor: d)
        }
        let parts = Self.partFormats, light = [Self.lightFormat], screen = [Self.screenFormat]
        try make("sphere", "sphere", parts, depth: true, streams: Self.floats([4, 4, 4], perInstance: true))
        try make("bar", "bar", parts, depth: true, streams: Self.floats([4, 4, 4, 4, 4], perInstance: true))
        try make("solid", "solid", parts, depth: true, streams: Self.floats([4, 4, 4]))
        try make("surface", "surface", parts, depth: true, streams: Self.meshStreams)
        try make("glass surface", "glass_surface", light, depth: true, streams: Self.meshStreams)
        try make("halo", "halo", light, depth: true, streams: Self.floats([4, 4, 4], perInstance: true))
        try make("slice", "slice", light, depth: true)
        try make("occlusion", "occlusion", [Self.openFormat])
        try make("blur", "blur", [Self.openFormat])
        try make("shade", "shade", light)
        try make("under", "copy", light, blend: .under)
        try make("over", "copy", light, blend: .over)
        try make("average", "copy", light, blend: .average)
        try make("present", "present", screen)
        try make("line", "line", screen, blend: .over, streams: Self.floats([4, 4, 4], perInstance: true))
        try make("text", "text", screen, blend: .over, streams: Self.floats([4, 1]))
        try make("show", "show", [Self.windowFormat])
    }

    func pipeline(_ name: String) -> any MTLRenderPipelineState { pipelines[name]! }

    private static func compile(_ source: String, _ name: String, _ device: any MTLDevice) throws -> any MTLFunction {
        let options = MTLCompileOptions()
        // only the test for values that are not numbers needs exact arithmetic
        if name == "copy_fragment" {
            if #available(macOS 15, *) { options.mathMode = .safe } else { options.fastMathEnabled = false }
        }
        do {
            guard let f = try device.makeLibrary(source: source, options: options).makeFunction(name: name) else {
                throw RendererError(message: "The shader \(name) was not found.")
            }
            return f
        } catch let error as RendererError {
            throw error
        } catch {
            throw RendererError(message: "The shader \(name) could not be compiled: \(error.localizedDescription)")
        }
    }

    /// Attributes 0, 1, … of so many floats one after the other in one buffer.
    private static func floats(_ sizes: [Int], perInstance: Bool = false) -> MTLVertexDescriptor {
        let d = MTLVertexDescriptor()
        var offset = 0
        for (k, n) in sizes.enumerated() {
            d.attributes[k].format = n == 4 ? .float4 : .float
            d.attributes[k].offset = offset
            d.attributes[k].bufferIndex = firstStream
            offset += n * MemoryLayout<Float>.stride
        }
        d.layouts[firstStream].stride = offset
        d.layouts[firstStream].stepFunction = perInstance ? .perInstance : .perVertex
        return d
    }

    /// Positions, normals and colours of a mesh, each in a buffer of its own.
    private static var meshStreams: MTLVertexDescriptor {
        let d = MTLVertexDescriptor()
        for (k, (format, stride)) in [(MTLVertexFormat.float3, 12), (.float3, 12), (.uchar4Normalized, 4)].enumerated() {
            d.attributes[k].format = format
            d.attributes[k].offset = 0
            d.attributes[k].bufferIndex = firstStream + k
            d.layouts[firstStream + k].stride = stride
        }
        return d
    }

    /// The finished picture into the window. Inside the renderer row 0 is at the bottom, as in OpenGL.
    private static let showSource = """
        #include <metal_stdlib>
        using namespace metal;
        vertex float4 show_vertex(uint k [[vertex_id]]) { return float4(k == 1 ? 3.0 : -1.0, k == 2 ? 3.0 : -1.0, 0.0, 1.0); }
        fragment float4 show_fragment(float4 at [[position]], texture2d<float> picture [[texture(0)]]) {
            uint2 p = uint2(at.xy);
            return picture.read(uint2(min(p.x, picture.get_width() - 1), picture.get_height() - 1 - min(p.y, picture.get_height() - 1)));
        }
        """
}
