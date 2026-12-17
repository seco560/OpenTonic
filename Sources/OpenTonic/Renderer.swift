import Metal
import MetalKit
import ImageIO
import UniformTypeIdentifiers
import simd
import TonicCore

/// Draws one converted level. The drawable always matches the view's backing pixels (native Retina resolution); the
/// level is drawn into the renderer's own targets (MSAA, supersampling) and ends up in it. The core's tc_viewer
/// (`Viewer`) owns the cameras, play mode, settings and what to draw each frame; this uploads its mesh table and the
/// level's textures once, then packs its shading values into `Uniforms` and draws its list.
@MainActor final class Renderer: NSObject, MTKViewDelegate {
    /// One tc_viewer_mesh on the GPU.
    private struct GPUMesh {
        var vertices: MTLBuffer
        var indices: MTLBuffer
        var indexCount: Int
        var scroll: SIMD2<Float>
    }

    private struct Uniforms {
        var viewProjection: float4x4
        var lightDirection: SIMD3<Float>
        var ambient: Float
        var time: Float
        var bakedScale: Float  // vertex colour (0..1) -> light factor: 255/128, see level.RADIOSITY_ONE
        var lightSet: UInt32   // baked set shown (light persos, number keys); falls back to set 0 per vertex
        var gamma: Float       // display gamma (- / = keys), 1 = unchanged
        var fog: SIMD4<Float>  // near, far, enabled, unused (matches Shaders.metal)
        var fogColor: SIMD4<Float>
        var eye: SIMD4<Float>
        var camRight: SIMD4<Float>  // camera axes, for billboards
        var camUp: SIMD4<Float>
        var lightNext: UInt32  // the set a change blends towards
        var lightBlend: Float  // 0..1
        var lighting: UInt32   // tc_view_lighting: 0 the original's formula, 1 the port's earlier look
        var ambientLight: SIMD4<Float>  // the ambient lights' sum (G)
        var skyLight: SIMD4<Float>      // the sky's light (day / night), for the water's sheen
    }

    /// Per-draw vertex constants (matches DrawParams in Shaders.metal).
    private struct DrawParams {
        var model: float4x4
        var scroll: SIMD2<Float>
        var billboard: UInt32  // TC_FLAG_BILLBOARD sprite quads
        var ambient: SIMD4<Float>  // the material's (tc_view_draw)
        var diffuse: SIMD4<Float>
        var water: SIMD4<Float>    // x: the water plane, y: 1 under the water effect (tc_view_draw.underwater)
    }

    /// Ed's shadow disc (matches ShadowParams in Shaders.metal).
    private struct ShadowParams {
        var viewProjection: float4x4
        var center: SIMD4<Float>  // xyz on the ground, w radius
        var axisU: SIMD4<Float>
        var axisV: SIMD4<Float>
        var normal: SIMD4<Float>  // w: the share of the radius at full darkness
        var fog: SIMD4<Float>     // near, far, enabled, darkness (alpha)
        var eye: SIMD4<Float>
    }

    /// The front faces' winding on screen (TC_FLAG_ONE_SIDED), and a mirrored draw's.
    static let frontWinding: MTLWinding = .counterClockwise
    static let backWinding: MTLWinding = .clockwise
    /// The particles' uniforms (matches ParticleParams in Shaders.metal).
    private struct ParticleParams {
        var viewProjection: float4x4
        var fog: SIMD4<Float>       // near, far, enabled, strength
        var fogColor: SIMD4<Float>
        var eye: SIMD4<Float>
        var forward: SIMD4<Float>
        var misc: SIMD4<Float>      // gamma, textured, additive, 0
    }

    let device: MTLDevice
    private let queue: MTLCommandQueue
    private let library: MTLLibrary
    private let vertexDescriptor = MTLVertexDescriptor()
    private let colorFormat: MTLPixelFormat, depthFormat: MTLPixelFormat
    /// The level and overlay pipelines for the current sample count (rebuilt by setMSAA). The opaque textured one uses
    /// alpha to coverage when multisampling, so alpha-tested cutouts (foliage, fences, sprites) are antialiased too.
    private var texturedPipeline: MTLRenderPipelineState!
    private var flatPipeline: MTLRenderPipelineState!
    /// TC_FLAG_TRANSPARENT surfaces: alpha blended, drawn after everything opaque without writing depth.
    private var blendedPipeline: MTLRenderPipelineState!
    /// TC_FLAG_ADDITIVE ones: added to what is behind them, otherwise as the blended.
    private var additivePipeline: MTLRenderPipelineState!
    private let blendedDepthState: MTLDepthStencilState
    /// Screen transitions and the loading screen's black (docs/PORTALS.md): 2D quads over the frame.
    private var overlayPipeline: MTLRenderPipelineState!
    /// Ed's round shadow (tc_viewer_shadow): blended, depth-tested without writing, biased towards the camera. Optional:
    /// the level draws without it.
    private var shadowPipeline: MTLRenderPipelineState?
    private let shadowDepthState: MTLDepthStencilState
    /// The particles (tc_viewer_particles): alpha-blended and added, depth-tested without writing. Optional.
    private var particlePipeline: MTLRenderPipelineState?, particleAddPipeline: MTLRenderPipelineState?
    /// Filters a supersampled frame down into the drawable (one sample, no depth).
    private let downsamplePipeline: MTLRenderPipelineState
    /// Multisample antialiasing: 1 (off), 2, 4 or 8 samples, as far as the GPU goes; F2 cycles it. Kept across levels and
    /// launches (UserDefaults "msaa", default 8).
    private(set) var msaa = 1
    static var preferredMSAA: Int {
        get { UserDefaults.standard.object(forKey: "msaa") as? Int ?? 8 }
        set { UserDefaults.standard.set(newValue, forKey: "msaa") }
    }
    /// Supersampling, percent of the drawable's pixels per axis: 100 (off), 150, 200; F3 cycles it. The level is drawn
    /// at that size (on top of the MSAA) into `scaled`, then filtered down into the drawable (at 200 a 2 x 2 box
    /// filter). Kept across levels and launches (UserDefaults "supersampling", default 150); off for this run when its
    /// targets can't be made.
    private(set) var scale = 100
    static var preferredScale: Int {
        get { UserDefaults.standard.object(forKey: "supersampling") as? Int ?? 150 }
        set { UserDefaults.standard.set(newValue, forKey: "supersampling") }
    }
    var nextScale: Int { scale >= 200 ? 100 : scale >= 150 ? 200 : 150 }
    /// The 3D targets: depth and, with MSAA, the multisampled colour (both memoryless on Apple GPUs: they live in tile
    /// memory and cost nothing), and when supersampling the single-sampled colour they resolve into.
    private var depth: MTLTexture?, msaaColor: MTLTexture?, scaled: MTLTexture?
    private var targetKey = (width: 0, height: 0, samples: 0)
    private let memoryless: Bool
    private let overlayDepthState: MTLDepthStencilState
    private let depthState: MTLDepthStencilState
    /// Level textures: trilinear, 16x anisotropy; repeating or clamped per axis as the surface's TC_FLAG_WRAP_U / _V
    /// say (the original's driver addressing, from the texture's name). Index: wrap u | wrap v << 1.
    private let samplers: [MTLSamplerState]
    /// Per-triangle lightmap atlas (.ttlv LMAP), or a 1x1 white texture for levels without lightmaps.
    private var lightmap: MTLTexture?
    private var textures: [MTLTexture?] = []  // level.textures order; nil = missing
    private var meshes: [GPUMesh?] = []        // tc_viewer_mesh order; nil = empty
    private var effects: [MTLTexture?] = []    // tc_viewer_effect_texture order
    /// Called from draw: the loading screen to show (level, progress 0...1), or nil.
    var onLoading: ((String, Float)?) -> Void = { _ in }
    /// The level scripts' picture (TC_VO_PICTURE: Vignette/<name>.png), or nil, every frame.
    var onPicture: (String?) -> Void = { _ in }
    /// Called once when a red portal's loading screen is done: open that level with this carry.
    var onPendingLevel: (tc_viewer_carry) -> Void = { _ in }
    /// Gamepad buttons for the app (level select, controls, play / free-fly), after the frame that read them.
    var onGamepad: (Gamepad.Command) -> Void = { _ in }
    /// Playing a recording back: it runs the frames instead of tc_viewer_update; onPlaybackEnd at its segment's end.
    /// A playback's renderer stays one until it is replaced: after its segment's end it shows the last frame and runs
    /// nothing, and never answers the level's own level change (tc_viewer_pending_level) — the next segment is the
    /// recording's, opened by onPlaybackEnd. (Until 2026-11-21 the end cleared `playback`, and the same draw opened the
    /// pending level as a normal one under the player's control.)
    var playback: Playback?
    var onPlaybackEnd: () -> Void = {}
    private var playbackDone = false
    private lazy var gamepad = Gamepad()  // made on first use, in draw (main actor)
    private var pendingSent = false
    private(set) var missingTextures = 0
    var textureCount: Int { textures.count - missingTextures }

    /// Cameras, play mode, settings, draw list (C core); keeps the level alive.
    private(set) var viewer: Viewer?
    private var lastTime: CFTimeInterval?

    init(view: MTKView) throws {
        guard let device = view.device ?? MTLCreateSystemDefaultDevice(), let queue = device.makeCommandQueue() else {
            throw NSError(domain: "OpenTonic", code: 1, userInfo: [NSLocalizedDescriptionKey: "No Metal device"])
        }
        self.device = device
        self.queue = queue
        view.device = device
        view.colorPixelFormat = .bgra8Unorm
        // The view only provides the drawable: depth and multisampling are the renderer's own targets (ensureTargets).
        view.depthStencilPixelFormat = .invalid
        view.sampleCount = 1
        view.preferredFramesPerSecond = 120
        if Renderer.shotPrefix != nil {  // shots: frames of its own, one after the other, whether the screen is on or not
            view.isPaused = true
            view.enableSetNeedsDisplay = false
            Renderer.shotTimer?.invalidate()  // the last level's
            Renderer.shotTimer = Timer.scheduledTimer(withTimeInterval: 0.001, repeats: true) { [weak view] _ in
                MainActor.assumeIsolated { view?.draw() }
            }
        }
        memoryless = device.supportsFamily(.apple7)  // Apple silicon

        // Inside OpenTonic.app the shader sits in Contents/Resources; `swift run` builds use the SwiftPM bundle.
        let shaderURL = Bundle.main.url(forResource: "Shaders", withExtension: "metal")
            ?? Bundle.module.url(forResource: "Shaders", withExtension: "metal")!
        library = try device.makeLibrary(source: String(contentsOf: shaderURL, encoding: .utf8), options: nil)
        colorFormat = view.colorPixelFormat
        depthFormat = .depth32Float

        let vd = vertexDescriptor
        vd.attributes[0].format = .float3; vd.attributes[0].offset = 0
        vd.attributes[1].format = .float3; vd.attributes[1].offset = 12
        vd.attributes[2].format = .float2; vd.attributes[2].offset = 24
        for (i, off) in [(3, 32), (4, 36), (5, 40)] { vd.attributes[i].format = .uchar4Normalized; vd.attributes[i].offset = off }
        vd.attributes[6].format = .float2; vd.attributes[6].offset = 44  // lightmap atlas uv
        vd.attributes[7].format = .float3; vd.attributes[7].offset = 52  // the object's centre (light culling)
        for i in 0..<8 { vd.attributes[i].bufferIndex = 0 }
        vd.layouts[0].stride = MemoryLayout<tc_vertex>.stride  // 64: pos3 + normal3 + uv floats, 3 x rgba8 baked sets, uv2, centre3


        // Reversed depth (TC_DEPTH_REVERSED: 1 at near, cleared to 0), tested greater-or-equal as the original's driver
        // (D3D ZFUNC GREATEREQUAL): a tie goes to the later draw, and decals 0.01 off a wall no longer z-fight.
        let ds = MTLDepthStencilDescriptor()
        ds.depthCompareFunction = .greaterEqual
        ds.isDepthWriteEnabled = true
        depthState = device.makeDepthStencilState(descriptor: ds)!
        ds.isDepthWriteEnabled = false
        blendedDepthState = device.makeDepthStencilState(descriptor: ds)!
        shadowDepthState = device.makeDepthStencilState(descriptor: ds)!
        ds.depthCompareFunction = .always
        overlayDepthState = device.makeDepthStencilState(descriptor: ds)!

        let dd = MTLRenderPipelineDescriptor()
        dd.vertexFunction = library.makeFunction(name: "downsample_vertex")
        dd.fragmentFunction = library.makeFunction(name: "downsample_fragment")
        dd.colorAttachments[0].pixelFormat = colorFormat
        downsamplePipeline = try device.makeRenderPipelineState(descriptor: dd)

        let sd = MTLSamplerDescriptor()
        sd.minFilter = .linear; sd.magFilter = .linear; sd.mipFilter = .linear
        sd.maxAnisotropy = 16  // sharp floors and walls at grazing angles
        samplers = (0..<4).map { i in
            sd.sAddressMode = i & 1 != 0 ? .repeat : .clampToEdge
            sd.tAddressMode = i & 2 != 0 ? .repeat : .clampToEdge
            return device.makeSamplerState(descriptor: sd)!
        }
        super.init()
        try setMSAA(Renderer.preferredMSAA)
        setScale(Renderer.preferredScale)
    }

    /// The largest supported sample count up to `wanted` (1, 2, 4, 8).
    private func supported(_ wanted: Int) -> Int {
        [8, 4, 2].first { $0 <= wanted && device.supportsTextureSampleCount($0) } ?? 1
    }

    /// The next setting after the current one: off -> 2x -> 4x -> 8x -> off, skipping what the GPU lacks.
    var nextMSAA: Int { [2, 4, 8, 1].first { $0 > msaa && supported($0) == $0 } ?? 1 }

    /// Switches multisampling: the 3D targets and every pipeline (they must match its sample count).
    func setMSAA(_ wanted: Int) throws {
        let n = supported(wanted)
        func pipeline(_ fragment: String, blended: Bool = false, additive: Bool = false, coverage: Bool = false) throws -> MTLRenderPipelineState {
            let d = MTLRenderPipelineDescriptor()
            if blended || additive {
                let c = d.colorAttachments[0]!
                c.isBlendingEnabled = true
                c.sourceRGBBlendFactor = .sourceAlpha
                c.destinationRGBBlendFactor = additive ? .one : .oneMinusSourceAlpha
                c.sourceAlphaBlendFactor = additive ? .zero : .one
                c.destinationAlphaBlendFactor = additive ? .one : .oneMinusSourceAlpha
            }
            d.vertexFunction = library.makeFunction(name: "level_vertex")
            d.fragmentFunction = library.makeFunction(name: fragment)
            d.vertexDescriptor = vertexDescriptor
            d.colorAttachments[0].pixelFormat = colorFormat
            d.depthAttachmentPixelFormat = depthFormat
            d.rasterSampleCount = n
            d.isAlphaToCoverageEnabled = coverage && n > 1
            return try device.makeRenderPipelineState(descriptor: d)
        }
        let od = MTLRenderPipelineDescriptor()
        od.vertexFunction = library.makeFunction(name: "overlay_vertex")
        od.fragmentFunction = library.makeFunction(name: "overlay_fragment")
        od.colorAttachments[0].pixelFormat = colorFormat
        od.colorAttachments[0].isBlendingEnabled = true
        od.colorAttachments[0].sourceRGBBlendFactor = .sourceAlpha
        od.colorAttachments[0].destinationRGBBlendFactor = .oneMinusSourceAlpha
        od.depthAttachmentPixelFormat = depthFormat
        od.rasterSampleCount = n
        overlayPipeline = try device.makeRenderPipelineState(descriptor: od)
        texturedPipeline = try pipeline("level_fragment_textured", coverage: true)
        flatPipeline = try pipeline("level_fragment_flat")
        blendedPipeline = try pipeline("level_fragment_textured", blended: true)
        additivePipeline = try pipeline("level_fragment_textured", additive: true)
        let sd = MTLRenderPipelineDescriptor()
        sd.vertexFunction = library.makeFunction(name: "shadow_vertex")
        sd.fragmentFunction = library.makeFunction(name: "shadow_fragment")
        let c = sd.colorAttachments[0]!
        c.pixelFormat = colorFormat
        c.isBlendingEnabled = true
        c.sourceRGBBlendFactor = .sourceAlpha
        c.destinationRGBBlendFactor = .oneMinusSourceAlpha
        c.sourceAlphaBlendFactor = .one
        c.destinationAlphaBlendFactor = .oneMinusSourceAlpha
        sd.depthAttachmentPixelFormat = depthFormat
        sd.rasterSampleCount = n
        shadowPipeline = try? device.makeRenderPipelineState(descriptor: sd)
        func particles(additive: Bool) -> MTLRenderPipelineState? {
            let d = MTLRenderPipelineDescriptor()
            d.vertexFunction = library.makeFunction(name: "particle_vertex")
            d.fragmentFunction = library.makeFunction(name: "particle_fragment")
            let c = d.colorAttachments[0]!
            c.pixelFormat = colorFormat
            c.isBlendingEnabled = true
            c.sourceRGBBlendFactor = .sourceAlpha
            c.destinationRGBBlendFactor = additive ? .one : .oneMinusSourceAlpha
            c.sourceAlphaBlendFactor = additive ? .zero : .one
            c.destinationAlphaBlendFactor = additive ? .one : .oneMinusSourceAlpha
            d.depthAttachmentPixelFormat = depthFormat
            d.rasterSampleCount = n
            return try? device.makeRenderPipelineState(descriptor: d)
        }
        particlePipeline = particles(additive: false)
        particleAddPipeline = particles(additive: true)
        msaa = n
        releaseTargets()
    }

    /// Switches supersampling (100, 150 or 200 % of the drawable's pixels per axis; anything else rounds down).
    func setScale(_ percent: Int) {
        let p = percent >= 200 ? 200 : percent >= 150 ? 150 : 100
        guard p != scale else { return }
        scale = p
        releaseTargets()
    }

    private func releaseTargets() {
        depth = nil; msaaColor = nil; scaled = nil
        targetKey = (0, 0, 0)
    }

    /// The 3D targets for a drawable of w x h: at scale % of it, msaa samples. Supersampling goes off when they can't be
    /// made (too big for the GPU).
    private func ensureTargets(_ w: Int, _ h: Int) -> Bool {
        let sw = w * scale / 100, sh = h * scale / 100
        if depth != nil, targetKey == (sw, sh, msaa) { return true }
        releaseTargets()
        func make(_ format: MTLPixelFormat, samples: Int, kept: Bool) -> MTLTexture? {
            let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: format, width: sw, height: sh, mipmapped: false)
            d.textureType = samples > 1 ? .type2DMultisample : .type2D
            d.sampleCount = samples
            d.usage = kept ? [.renderTarget, .shaderRead] : .renderTarget
            d.storageMode = kept ? .private : memoryless ? .memoryless : .private
            return device.makeTexture(descriptor: d)
        }
        let limit = 16384  // the largest 2D texture on every Mac GPU Metal runs on
        if sw <= limit, sh <= limit {
            depth = make(depthFormat, samples: msaa, kept: false)
            if msaa > 1 { msaaColor = make(colorFormat, samples: msaa, kept: false) }
            if scale > 100 { scaled = make(colorFormat, samples: 1, kept: true) }
        }
        if depth != nil, msaa == 1 || msaaColor != nil, scale == 100 || scaled != nil {
            targetKey = (sw, sh, msaa)
            return true
        }
        NSLog("3D targets (%d x %d, %dx MSAA) could not be made", sw, sh, msaa)
        guard scale > 100 else { return false }
        NSLog("supersampling off")
        setScale(100)
        return ensureTargets(w, h)
    }

    func load(_ viewer: Viewer) {
        self.viewer = viewer
        let level = viewer.level, r = level.raw
        lightmap = nil
        if let p = r.lightmap_atlas {
            lightmap = try? MTKTextureLoader(device: device).newTexture(URL: level.folder.appendingPathComponent(String(cString: p)),
                                                                    options: [.SRGB: false, .generateMipmaps: false])
        }
        if lightmap == nil {  // shaders always bind slot 1; only lightmapped vertices sample it
            let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: 1, height: 1, mipmapped: false)
            let t = device.makeTexture(descriptor: d)
            var white: UInt32 = 0xFFFF_FFFF
            t?.replace(region: MTLRegionMake2D(0, 0, 1, 1), mipmapLevel: 0, withBytes: &white, bytesPerRow: 4)
            lightmap = t
        }
        let loader = MTKTextureLoader(device: device)
        missingTextures = 0
        let mips = queue.makeCommandBuffer(), blit = mips?.makeBlitCommandEncoder()
        textures = level.textures(skin: ViewSettings.skin).map { url in  // Ed's skin (CUSTOMIZATION)
            if let t = loadBled(url, blit: blit) { return t }
            missingTextures += 1
            return nil
        }
        blit?.endEncoding()
        mips?.commit()
        effects = viewer.effectTextures.map { path in
            try? loader.newTexture(URL: level.folder.appendingPathComponent(path), options: [.SRGB: false, .generateMipmaps: false])
        }
        pendingSent = false
        meshes = (0..<tc_viewer_mesh_count(viewer.raw)).map { i in
            let m = tc_viewer_mesh(viewer.raw, i)!.pointee
            guard m.index_count > 0, m.vertex_count > 0, let v = m.vertices, let i = m.indices else { return nil }
            // tc_vertex is already the packed GPU layout (64 bytes).
            guard let vb = device.makeBuffer(bytes: v, length: Int(m.vertex_count) * MemoryLayout<tc_vertex>.stride),
                  let ib = device.makeBuffer(bytes: i, length: Int(m.index_count) * 4) else { return nil }
            return GPUMesh(vertices: vb, indices: ib, indexCount: Int(m.index_count), scroll: SIMD2(m.surface.scroll.0, m.surface.scroll.1))
        }
    }

    func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {}

    /// A level texture with mipmaps (generated by `blit`). Fully transparent texels take the colour of their opaque
    /// neighbours first (a ring per pass, 16 passes; the rest the image's average opaque colour), so filtering and the
    /// mipmaps don't fringe cutout edges with whatever colour the artist left under the transparency. As the SDL
    /// build's gpu_upload_surface.
    private func loadBled(_ url: URL, blit: MTLBlitCommandEncoder?) -> MTLTexture? {
        guard let src = CGImageSourceCreateWithURL(url as CFURL, nil),
              let image = CGImageSourceCreateImageAtIndex(src, 0, nil) else { return nil }
        let w = image.width, h = image.height
        var px = [UInt8](repeating: 0, count: w * h * 4)
        guard let space = CGColorSpace(name: CGColorSpace.sRGB),
              let ctx = CGContext(data: &px, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: space,
                                  bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return nil }
        ctx.draw(image, in: CGRect(x: 0, y: 0, width: w, height: h))
        Renderer.unpremultiplyAndBleed(&px, w, h, passes: 16)
        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: w, height: h, mipmapped: true)
        d.usage = .shaderRead
        d.storageMode = .shared
        guard let t = device.makeTexture(descriptor: d) else { return nil }
        t.replace(region: MTLRegionMake2D(0, 0, w, h), mipmapLevel: 0, withBytes: px, bytesPerRow: w * 4)
        blit?.generateMipmaps(for: t)
        return t
    }

    private static func unpremultiplyAndBleed(_ px: inout [UInt8], _ w: Int, _ h: Int, passes: Int) {
        var known = [UInt8](repeating: 0, count: w * h)
        var sum = (0, 0, 0), opaque = 0, unknown = 0
        for i in 0..<(w * h) {
            let a = Int(px[4 * i + 3])
            if a == 0 { unknown += 1; continue }
            if a < 255 { for c in 0..<3 { px[4 * i + c] = UInt8(min(255, Int(px[4 * i + c]) * 255 / a)) } }
            known[i] = 1
            sum.0 += Int(px[4 * i]); sum.1 += Int(px[4 * i + 1]); sum.2 += Int(px[4 * i + 2]); opaque += 1
        }
        guard unknown > 0, opaque > 0 else { return }
        for _ in 0..<passes where unknown > 0 {
            var filled = 0
            for y in 0..<h {
                for x in 0..<w where known[y * w + x] == 0 {
                    var r = 0, g = 0, b = 0, n = 0
                    for dy in -1...1 {
                        for dx in -1...1 {
                            let nx = x + dx, ny = y + dy
                            guard nx >= 0, ny >= 0, nx < w, ny < h, known[ny * w + nx] == 1 else { continue }
                            let q = 4 * (ny * w + nx)
                            r += Int(px[q]); g += Int(px[q + 1]); b += Int(px[q + 2]); n += 1
                        }
                    }
                    guard n > 0 else { continue }
                    let p = 4 * (y * w + x)
                    px[p] = UInt8(r / n); px[p + 1] = UInt8(g / n); px[p + 2] = UInt8(b / n)
                    known[y * w + x] = 2
                    filled += 1
                }
            }
            for i in 0..<(w * h) where known[i] == 2 { known[i] = 1 }
            unknown -= filled
            if filled == 0 { break }
        }
        if unknown > 0 {
            for i in 0..<(w * h) where known[i] == 0 {
                px[4 * i] = UInt8(sum.0 / opaque); px[4 * i + 1] = UInt8(sum.1 / opaque); px[4 * i + 2] = UInt8(sum.2 / opaque)
            }
        }
    }

    /// Shots for checking the look without a person at the screen (development): OPENTONIC_SHOT=/path/prefix writes the
    /// drawn frame to prefix_<k>.png at the times (s since the level's first frame) in OPENTONIC_SHOT_AT ("2,5"; default
    /// "3"), then quits. OPENTONIC_SHOT_TURN: the play camera turned this many radians a second meanwhile (a look round).
    static let shotPrefix = ProcessInfo.processInfo.environment["OPENTONIC_SHOT"]
    private static let shotTimes: [Double] = (ProcessInfo.processInfo.environment["OPENTONIC_SHOT_AT"] ?? "3")
        .split(separator: ",").compactMap { Double($0.trimmingCharacters(in: .whitespaces)) }.sorted()
    private static let shotTurn = Float(ProcessInfo.processInfo.environment["OPENTONIC_SHOT_TURN"] ?? "") ?? 0
    /// OPENTONIC_SHOT_HOLD: actions held meanwhile, "action@from-to" (tc_view_action numbers, seconds), comma-separated:
    /// "0@1-5" walks forward from 1 s to 5 s.
    private static let shotHolds: [(action: UInt32, from: Double, to: Double)] =
        (ProcessInfo.processInfo.environment["OPENTONIC_SHOT_HOLD"] ?? "").split(separator: ",").compactMap { item in
            let parts = item.split(separator: "@")
            guard parts.count == 2, let a = UInt32(parts[0]) else { return nil }
            let span = parts[1].split(separator: "-").compactMap { Double($0) }
            return span.count == 2 ? (a, span[0], span[1]) : nil
        }
    /// OPENTONIC_SHOT_CAM="x,y,z,yaw,pitch" (degrees): free-fly, the camera there, before the first frame.
    private static let shotCam: [Float] = (ProcessInfo.processInfo.environment["OPENTONIC_SHOT_CAM"] ?? "")
        .split(separator: ",").compactMap { Float($0.trimmingCharacters(in: .whitespaces)) }
    /// OPENTONIC_SHOT_ED="x,y,z,heading" (radians): Ed put there on the first frame (playing on, the camera behind him).
    private static let shotEd: [Float] = (ProcessInfo.processInfo.environment["OPENTONIC_SHOT_ED"] ?? "")
        .split(separator: ",").compactMap { Float($0.trimmingCharacters(in: .whitespaces)) }
    /// OPENTONIC_SHOT_PHOTO=seconds: photo mode on then, and a photo asked for as Space does (the photo's own path).
    private static let shotPhoto = Double(ProcessInfo.processInfo.environment["OPENTONIC_SHOT_PHOTO"] ?? "")
    private var shotPhotoDone = 0
    private var shotScript = ShotScript(ProcessInfo.processInfo.environment["OPENTONIC_SHOT_DO"] ?? "")
    private static var shotTimer: Timer?
    private var shotTarget: MTLTexture?
    private static let shotStep: Float = 1 / 60  // the game's time per frame: the same shots every run

    /// The texture a shot's frame is drawn into, in the drawable's place.
    private func shotTexture(_ width: Int, _ height: Int) -> MTLTexture? {
        if let t = shotTarget, t.width == width, t.height == height { return t }
        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm, width: width, height: height, mipmapped: false)
        d.usage = [.renderTarget, .shaderRead]
        d.storageMode = .private
        shotTarget = device.makeTexture(descriptor: d)
        return shotTarget
    }

    private var shotClock = 0.0, shotNext = 0, shotsPending = 0, shotPlaced = false

    private func takeShot(_ cmd: MTLCommandBuffer, _ texture: MTLTexture) {
        guard let prefix = Renderer.shotPrefix else { return }
        let path = "\(prefix)_\(shotNext).png", last = shotNext + 1 >= Renderer.shotTimes.count
        shotsPending += 1
        readBack(cmd, texture) { image in
            Renderer.write(image, to: URL(fileURLWithPath: path), type: UTType.png, quality: nil)
            print("shot: \(path)")
            if last { DispatchQueue.main.async { exit(0) } }
        }
    }

    /// The texture's pixels (BGRA8, the drawable's) once the command buffer has run, as an image, on a queue of its own.
    private func readBack(_ cmd: MTLCommandBuffer, _ texture: MTLTexture, then: @escaping @Sendable (CGImage) -> Void) {
        let w = texture.width, h = texture.height, row = w * 4
        guard let buffer = device.makeBuffer(length: row * h, options: .storageModeShared),
              let blit = cmd.makeBlitCommandEncoder() else { return }
        blit.copy(from: texture, sourceSlice: 0, sourceLevel: 0, sourceOrigin: MTLOrigin(x: 0, y: 0, z: 0),
                  sourceSize: MTLSize(width: w, height: h, depth: 1), to: buffer, destinationOffset: 0,
                  destinationBytesPerRow: row, destinationBytesPerImage: row * h)
        blit.endEncoding()
        nonisolated(unsafe) let read = buffer
        cmd.addCompletedHandler { _ in
            let data = Data(bytes: read.contents(), count: row * h)
            DispatchQueue.global(qos: .userInitiated).async {
                guard let provider = CGDataProvider(data: data as CFData),
                      let image = CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: row,
                                          space: CGColorSpace(name: CGColorSpace.sRGB) ?? CGColorSpaceCreateDeviceRGB(),
                                          bitmapInfo: CGBitmapInfo(rawValue: CGBitmapInfo.byteOrder32Little.rawValue |
                                                                   CGImageAlphaInfo.noneSkipFirst.rawValue),
                                          provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent)
                else { return }
                then(image)
            }
        }
    }

    @discardableResult
    nonisolated private static func write(_ image: CGImage, to url: URL, type: UTType, quality: Double?) -> Bool {
        guard let dest = CGImageDestinationCreateWithURL(url as CFURL, type.identifier as CFString, 1, nil) else { return false }
        let options = quality.map { [kCGImageDestinationLossyCompressionQuality: $0] as CFDictionary }
        CGImageDestinationAddImage(dest, image, options)
        return CGImageDestinationFinalize(dest)
    }

    // ---- Photo mode's photos (the user, 2026-11-20; the SDL build's sdl/src/photo.c) ----
    // Space or the pad's Cross / A in photo mode (P, the game menu's PHOTO MODE): the next frame, as shown, at the
    // drawable's pixels (the screen's native resolution), into ~/Pictures as OpenTonicScreenshot<date>_<time>.jpeg; then
    // a white flash, not in the photo.
    private var photoWanted = false
    private var photoFlashStart: CFTimeInterval = 0
    private static let photoFlashTime: CFTimeInterval = 0.3
    private lazy var flashTexture: MTLTexture? = {
        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: 1, height: 1, mipmapped: false)
        return device.makeTexture(descriptor: d)
    }()

    /// Photo mode: the game held (tc_viewer_toggle_pause), no menu over it, not a playback.
    func inPhotoMode() -> Bool {
        guard let v = viewer?.raw else { return false }
        return v.pointee.paused && !v.pointee.game_menu && playback == nil
    }

    /// Asks for a photo of the next frame (photo mode only).
    func requestPhoto(_ view: MTKView) {
        guard inPhotoMode() else { return }
        view.framebufferOnly = false  // the next drawables can be read; back once it is taken
        photoWanted = true
    }

    private func takePhoto(_ cmd: MTLCommandBuffer, _ texture: MTLTexture) {
        let folder = FileManager.default.urls(for: .picturesDirectory, in: .userDomainMask).first
            ?? FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Pictures")
        let stamp = DateFormatter()
        stamp.locale = Locale(identifier: "en_US_POSIX")
        stamp.dateFormat = "yyyy-MM-dd_HH-mm-ss"
        let base = "OpenTonicScreenshot" + stamp.string(from: Date())
        readBack(cmd, texture) { image in
            try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            var url = folder.appendingPathComponent(base + ".jpeg")
            var n = 2
            while FileManager.default.fileExists(atPath: url.path), n < 100 {  // two in one second: _2, _3 ...
                url = folder.appendingPathComponent("\(base)_\(n).jpeg")
                n += 1
            }
            if Renderer.write(image, to: url, type: UTType.jpeg, quality: 0.92) {
                print("photo: \(url.path) (\(image.width) x \(image.height))")
            } else {
                print("photo: could not write \(url.path)")
            }
        }
    }

    /// The flash after a photo: white over the frame, fading out.
    private func drawPhotoFlash(_ enc: MTLRenderCommandEncoder) {
        let t = CACurrentMediaTime() - photoFlashStart
        guard photoFlashStart > 0, t < Renderer.photoFlashTime, let tex = flashTexture else { return }
        var px: [UInt8] = [255, 255, 255, UInt8(max(0, min(255, 178 * (1 - t / Renderer.photoFlashTime))))]
        tex.replace(region: MTLRegionMake2D(0, 0, 1, 1), mipmapLevel: 0, withBytes: &px, bytesPerRow: 4)
        var verts = [OverlayVertex(position: [0, 0], uv: [0, 0]), OverlayVertex(position: [1, 0], uv: [1, 0]),
                     OverlayVertex(position: [0, 1], uv: [0, 1]), OverlayVertex(position: [1, 0], uv: [1, 0]),
                     OverlayVertex(position: [1, 1], uv: [1, 1]), OverlayVertex(position: [0, 1], uv: [0, 1])]
        var params = OverlayParams(mode: 3, threshold: 0)
        enc.setRenderPipelineState(overlayPipeline)
        enc.setDepthStencilState(overlayDepthState)
        enc.setVertexBytes(&verts, length: MemoryLayout<OverlayVertex>.stride * verts.count, index: 0)
        enc.setFragmentBytes(&params, length: MemoryLayout<OverlayParams>.stride, index: 0)
        enc.setFragmentTexture(tex, index: 0)
        enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: verts.count)
    }

    func draw(in view: MTKView) {
        guard let v = viewer?.raw else { return }
        let now = CACurrentMediaTime()
        let dt = Renderer.shotPrefix != nil ? Renderer.shotStep : Float(min(now - (lastTime ?? now), 0.1))
        lastTime = now
        var commands = gamepad.poll(v, dt: dt, watching: playback != nil && playback?.paused != true, photo: inPhotoMode())
        if commands.contains(.photo) {
            commands.removeAll { $0 == .photo }
            requestPhoto(view)
        }
        if !commands.isEmpty {
            let send = onGamepad
            DispatchQueue.main.async { commands.forEach(send) }  // the level select replaces this renderer: not from inside draw
        }
        if let playback {
            if !playbackDone, !playback.advance(dt, v) {
                playbackDone = true
                let end = onPlaybackEnd
                DispatchQueue.main.async { end() }  // opening a level replaces this renderer: not from inside draw
            }
        } else {
            tc_viewer_update(v, dt)
            Sfx.shared.play(v)
            if let name = viewer?.level.name { CourseRecords.keep(v, level: name) }
        }
        Sfx.shared.update(v)  // the sounds heard from somewhere: where their emitters are now

        let size = view.drawableSize
        var f = tc_view_frame()
        tc_viewer_frame(v, Float(size.width / max(size.height, 1)), &f)
        guard size.width >= 1, size.height >= 1, ensureTargets(Int(size.width), Int(size.height)) else { return }
        let drawable = Renderer.shotPrefix == nil ? view.currentDrawable : nil
        guard let shown = Renderer.shotPrefix == nil ? drawable?.texture : shotTexture(Int(size.width), Int(size.height)),
              let cmd = queue.makeCommandBuffer() else { return }
        // Draw multisampled and resolve, into the drawable or the supersampled target (filtered into the drawable after).
        let pass = MTLRenderPassDescriptor()
        let color = pass.colorAttachments[0]!
        color.clearColor = MTLClearColor(red: Double(f.clear_color.0), green: Double(f.clear_color.1), blue: Double(f.clear_color.2), alpha: 1)
        color.loadAction = .clear
        let out = scaled ?? shown
        if let msaaColor {
            color.texture = msaaColor
            color.resolveTexture = out
            color.storeAction = .multisampleResolve
        } else {
            color.texture = out
            color.storeAction = .store
        }
        pass.depthAttachment.texture = depth
        pass.depthAttachment.loadAction = .clear
        pass.depthAttachment.clearDepth = 0  // reversed: 0 = farthest
        pass.depthAttachment.storeAction = .dontCare
        guard let enc = cmd.makeRenderCommandEncoder(descriptor: pass) else { return }
        var uniforms = Uniforms(viewProjection: float4x4(f.view_projection), lightDirection: SIMD3(f.light_direction),
                                ambient: f.ambient, time: f.time, bakedScale: f.baked_scale, lightSet: f.light_set, gamma: f.gamma,
                                fog: SIMD4(f.fog_near, f.fog_far, f.fog_on ? 1 : 0, f.fog_strength),
                                fogColor: SIMD4(f.fog_color.0, f.fog_color.1, f.fog_color.2, 0), eye: SIMD4(SIMD3(f.eye), 0),
                                camRight: SIMD4(SIMD3(f.cam_right), 0), camUp: SIMD4(SIMD3(f.cam_up), 0),
                                lightNext: f.light_next, lightBlend: f.light_blend, lighting: f.lighting,
                                ambientLight: SIMD4(f.ambient_light.0, f.ambient_light.1, f.ambient_light.2, 0),
                                skyLight: SIMD4(f.sky_light.0, f.sky_light.1, f.sky_light.2, f.special_water != 0 ? 1 : 0))
        enc.setDepthStencilState(depthState)
        enc.setCullMode(.none)  // winding of OpenSpace elements not yet confirmed
        enc.setVertexBytes(&uniforms, length: MemoryLayout<Uniforms>.stride, index: 1)
        enc.setFragmentBytes(&uniforms, length: MemoryLayout<Uniforms>.stride, index: 1)
        // Lights in Shaders.metal: uint count, 12 bytes of padding, then tc_view_light as is (3 x float4 each).
        var lights = [UInt8](repeating: 0, count: 16 + MemoryLayout.size(ofValue: f.lights))
        withUnsafeBytes(of: f.light_count) { lights.replaceSubrange(0..<4, with: $0) }
        withUnsafeBytes(of: f.lights) { lights.replaceSubrange(16..<lights.count, with: $0) }
        enc.setVertexBytes(lights, length: lights.count, index: 4)

        var count: UInt32 = 0, opaque: UInt32 = 0
        // the window's shape: levels without sectors leave out what the camera can't see (tc_viewer_set_aspect)
        tc_viewer_set_aspect(v, Float(size.width / max(size.height, 1)))
        let draws = tc_viewer_draws(v, &count, &opaque)!
        func drawMesh(_ d: tc_view_draw) {
            // d's index range: all of the mesh, or the shown sectors' part of a static (tc_view_draw)
            guard let m = meshes[Int(d.mesh)], d.index_count > 0, Int(d.first_index) + Int(d.index_count) <= m.indexCount else { return }
            let transparent = d.flags & TC_FLAG_TRANSPARENT != 0 || d.alpha < 1  // a perso's fade: blended
            var flags = SIMD2<UInt32>(d.flags, !transparent && msaa > 1 ? 1 : 0)  // coverage: as the textured pipeline
            if d.texture >= 0, let tex = textures[Int(d.texture)] {
                enc.setRenderPipelineState(d.flags & TC_FLAG_ADDITIVE != 0 ? additivePipeline : transparent ? blendedPipeline : texturedPipeline)
                let wrap = (d.flags & TC_FLAG_WRAP_U != 0 ? 1 : 0) | (d.flags & TC_FLAG_WRAP_V != 0 ? 2 : 0)
                enc.setFragmentSamplerState(samplers[wrap], index: 0)
                enc.setFragmentTexture(tex, index: 0)
                enc.setFragmentTexture(lightmap, index: 1)
                enc.setFragmentBytes(&flags, length: MemoryLayout<SIMD2<UInt32>>.stride, index: 2)
            } else {
                enc.setRenderPipelineState(flatPipeline)
                enc.setFragmentTexture(lightmap, index: 1)
            }
            var params = DrawParams(model: float4x4(d.model), scroll: m.scroll, billboard: d.flags & TC_FLAG_BILLBOARD != 0 ? 1 : 0,
                                    ambient: SIMD4(d.ambient.0, d.ambient.1, d.ambient.2, d.alpha),
                                    diffuse: SIMD4(d.diffuse.0, d.diffuse.1, d.diffuse.2, 0),
                                    water: SIMD4(d.water_z, d.underwater != 0 ? 1 : 0, Float(d.light_first), Float(d.light_extra)))
            enc.setVertexBytes(&params, length: MemoryLayout<DrawParams>.stride, index: 2)
            // one-sided materials (TC_FLAG_ONE_SIDED): their back faces culled, the front counter-clockwise (reversed by
            // a mirroring matrix, TC_FLAG_MIRRORED)
            if d.flags & TC_FLAG_ONE_SIDED != 0 {
                enc.setCullMode(.back)
                enc.setFrontFacing(d.flags & TC_FLAG_MIRRORED != 0 ? Renderer.backWinding : Renderer.frontWinding)
            } else {
                enc.setCullMode(.none)
            }
            enc.setVertexBuffer(m.vertices, offset: 0, index: 0)
            enc.drawIndexedPrimitives(type: .triangle, indexCount: Int(d.index_count), indexType: .uint32, indexBuffer: m.indices,
                                      indexBufferOffset: Int(d.first_index) * 4)
        }
        // Opaque draws, Ed's shadow on them, then the transparent ones (alpha blended, no depth writes): water drawn
        // over shallow ground stays on top of the shadow.
        for i in 0..<Int(opaque) { drawMesh(draws[i]) }
        enc.setCullMode(.none)
        drawShadow(enc, v, f)
        enc.setDepthStencilState(blendedDepthState)
        for i in Int(opaque)..<Int(count) { drawMesh(draws[i]) }
        enc.setCullMode(.none)  // the rest is two-sided
        drawParticles(enc, v, f)
        drawOverlay(enc, viewer!)
        drawCrosshair(enc, v, Float(size.width / max(size.height, 1)))
        drawHud(enc, v, Float(size.width / max(size.height, 1)))
        drawSpeech(enc, v, Float(size.width / max(size.height, 1)))
        drawDebug(enc, v, Float(size.width / max(size.height, 1)))
        drawPhotoFlash(enc)
        enc.endEncoding()
        if let scaled {  // supersampled: filter it down into the drawable
            let p = MTLRenderPassDescriptor()
            p.colorAttachments[0].texture = shown
            p.colorAttachments[0].loadAction = .dontCare
            p.colorAttachments[0].storeAction = .store
            if let down = cmd.makeRenderCommandEncoder(descriptor: p) {
                down.setRenderPipelineState(downsamplePipeline)
                down.setFragmentTexture(scaled, index: 0)
                down.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
                down.endEncoding()
            }
        }
        if photoWanted, !shown.isFramebufferOnly {  // the frame as shown (asked for in photo mode)
            photoWanted = false
            if inPhotoMode() { takePhoto(cmd, shown) }
            photoFlashStart = CACurrentMediaTime()
            if Renderer.shotPrefix == nil { view.framebufferOnly = true }
        }
        if Renderer.shotPrefix != nil {
            if Renderer.shotEd.count == 4, !shotPlaced, let p = tc_viewer_player(v) {
                let e = Renderer.shotEd
                tc_player_teleport(UnsafeMutablePointer(mutating: p), tc_vec3(x: e[0], y: e[1], z: e[2]), e[3])
                tc_viewer_recenter_camera(v)
                shotPlaced = true
            }
            if Renderer.shotCam.count == 5 {
                if !shotPlaced, v.pointee.playing { tc_viewer_toggle_play(v) }
                if !shotPlaced, ProcessInfo.processInfo.environment["OPENTONIC_SHOT_ALL"] != nil { tc_viewer_cycle_sectors(v) }
                shotPlaced = true
                let c = Renderer.shotCam
                v.pointee.camera.position = tc_vec3(x: c[0], y: c[1], z: c[2])
                v.pointee.camera.yaw = c[3] * .pi / 180
                v.pointee.camera.pitch = c[4] * .pi / 180
            }
            shotClock += Double(dt)
            if let at = Renderer.shotPhoto, shotClock >= at, shotPhotoDone < 2 {  // a frame to pause, the next to ask
                if shotPhotoDone == 0, !v.pointee.paused { tc_viewer_toggle_pause(v) }
                if shotPhotoDone == 1 { requestPhoto(view) }
                shotPhotoDone += 1
            }
            shotScript.run(v, clock: shotClock)
            if Renderer.shotTurn != 0 { tc_viewer_mouse_look(v, Renderer.shotTurn * dt * 400, 0) }
            for action in Set(Renderer.shotHolds.map(\.action)) {  // held while any of its holds lasts
                let held = Renderer.shotHolds.contains { $0.action == action && shotClock >= $0.from && shotClock < $0.to }
                tc_viewer_set_action(v, tc_view_action(rawValue: action), held)
            }
            if shotNext < Renderer.shotTimes.count, shotClock >= Renderer.shotTimes[shotNext] {
                takeShot(cmd, shown)
                shotNext += 1
            }
        }
        if let drawable { cmd.present(drawable) }
        cmd.commit()
        if Renderer.shotPrefix != nil { cmd.waitUntilCompleted() }
        if !pendingSent, playback == nil, let carry = viewer?.pendingLevel {
            pendingSent = true
            let send = onPendingLevel
            DispatchQueue.main.async { send(carry) }  // opening a level replaces this renderer: not from inside draw
        }
    }

    /// Ed's round shadow (tc_viewer_shadow, after tc_viewer_draws), as the SDL build's gpu_draw_shadow: a disc on the
    /// ground under him, faded by the fog. Restores nothing but the depth bias: every level draw sets its own state.
    private func drawShadow(_ enc: MTLRenderCommandEncoder, _ v: UnsafeMutablePointer<tc_viewer>, _ f: tc_view_frame) {
        var s = tc_view_shadow()
        guard let shadowPipeline, tc_viewer_shadow(v, &s), s.alpha > 0, s.radius > 0 else { return }
        // two axes along the ground: across the normal, from whichever world axis is least along it
        let n = SIMD3<Float>(s.normal)
        let across = cross(n, abs(n.x) < 0.9 ? SIMD3<Float>(1, 0, 0) : SIMD3<Float>(0, 1, 0))
        guard length(across) > 0 else { return }
        let u = normalize(across), w = cross(n, u)
        var p = ShadowParams(viewProjection: float4x4(f.view_projection), center: SIMD4(SIMD3(s.position), s.radius),
                             axisU: SIMD4(u, 0), axisV: SIMD4(w, 0), normal: SIMD4(n, s.inner),
                             fog: SIMD4(f.fog_near, f.fog_far, f.fog_on ? 1 : 0, s.alpha), eye: SIMD4(SIMD3(f.eye), 0))
        enc.setRenderPipelineState(shadowPipeline)
        enc.setDepthStencilState(shadowDepthState)
        enc.setDepthBias(2, slopeScale: 2, clamp: 0)  // pulled towards the camera (reversed depth: +): no fighting the ground
        enc.setVertexBytes(&p, length: MemoryLayout<ShadowParams>.stride, index: 3)
        enc.setFragmentBytes(&p, length: MemoryLayout<ShadowParams>.stride, index: 3)
        enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 6)
        enc.setDepthBias(0, slopeScale: 0, clamp: 0)
    }

    /// The particles (tc_viewer_particles, after tc_viewer_draws), as the SDL build's view_draw_particles: Totalski's snow,
    /// Land's rain, marmite's spray, Ed's bubbles. One vertex buffer a frame, a draw per batch.
    private func drawParticles(_ enc: MTLRenderCommandEncoder, _ v: UnsafeMutablePointer<tc_viewer>, _ f: tc_view_frame) {
        var verts: UnsafePointer<tc_particle_vertex>?, batches: UnsafePointer<tc_particle_batch>?
        var nv: UInt32 = 0
        let nb = Int(tc_viewer_particles(v, &verts, &nv, &batches))
        guard nb > 0, nv > 0, let verts, let batches, let particlePipeline,
              let buffer = device.makeBuffer(bytes: verts, length: Int(nv) * MemoryLayout<tc_particle_vertex>.stride,
                                             options: .storageModeShared) else { return }
        let right = SIMD3<Float>(f.cam_right), up = SIMD3<Float>(f.cam_up)
        var p = ParticleParams(viewProjection: float4x4(f.view_projection),
                               fog: SIMD4(f.fog_near, f.fog_far, f.fog_on ? 1 : 0, f.fog_strength),
                               fogColor: SIMD4(f.fog_color.0, f.fog_color.1, f.fog_color.2, 0), eye: SIMD4(SIMD3(f.eye), 0),
                               forward: SIMD4(cross(up, right), 0), misc: SIMD4(f.gamma, 0, 0, 0))
        enc.setDepthStencilState(blendedDepthState)
        enc.setVertexBuffer(buffer, offset: 0, index: 0)
        enc.setFragmentSamplerState(samplers[0], index: 0)
        for i in 0..<nb {
            let b = batches[i]
            let tex = b.texture >= 0 && Int(b.texture) < textures.count ? textures[Int(b.texture)] : nil
            guard let pipeline = b.additive != 0 ? particleAddPipeline : particlePipeline else { continue }
            p.misc.y = tex != nil ? 1 : 0
            p.misc.z = b.additive != 0 ? 1 : 0
            enc.setRenderPipelineState(pipeline)
            enc.setFragmentTexture(tex ?? lightmap, index: 0)
            enc.setVertexBytes(&p, length: MemoryLayout<ParticleParams>.stride, index: 3)
            enc.setFragmentBytes(&p, length: MemoryLayout<ParticleParams>.stride, index: 3)
            enc.drawPrimitives(type: .triangle, vertexStart: Int(b.first), vertexCount: Int(b.count))
        }
    }

    private struct OverlayVertex { var position: SIMD2<Float>; var uv: SIMD2<Float> }

    /// The gunsight in first person while Ed is in a shooting behaviour (tc_viewer_crosshair): the texture's own colours.
    private func drawCrosshair(_ enc: MTLRenderCommandEncoder, _ v: UnsafeMutablePointer<tc_viewer>, _ aspect: Float) {
        var o = tc_view_overlay()
        guard tc_viewer_crosshair(v, aspect, &o), o.texture >= 0, Int(o.texture) < effects.count,
              let tex = effects[Int(o.texture)] else { return }
        let c = withUnsafeBytes(of: o.corners) { Array($0.bindMemory(to: Float.self)) }
        let t = withUnsafeBytes(of: o.uv) { Array($0.bindMemory(to: Float.self)) }
        var verts = [0, 1, 2, 1, 3, 2].map { OverlayVertex(position: [c[2 * $0], c[2 * $0 + 1]], uv: [t[2 * $0], t[2 * $0 + 1]]) }
        var params = OverlayParams(mode: 3, threshold: 0)
        enc.setRenderPipelineState(overlayPipeline)
        enc.setDepthStencilState(overlayDepthState)
        enc.setVertexBytes(&verts, length: MemoryLayout<OverlayVertex>.stride * verts.count, index: 0)
        enc.setFragmentBytes(&params, length: MemoryLayout<OverlayParams>.stride, index: 0)
        enc.setFragmentTexture(tex, index: 0)
        enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: verts.count)
    }
    private struct OverlayParams { var mode: UInt32; var threshold: Float }

    /// The game's HUD (tc_viewer_hud): the core's quads over its atlas. The atlas never changes for a viewer: it is
    /// uploaded when its bytes are another viewer's.
    private var hudTexture: MTLTexture?
    private var hudAtlas: UnsafePointer<UInt8>?
    private func drawHud(_ enc: MTLRenderCommandEncoder, _ v: UnsafeMutablePointer<tc_viewer>, _ aspect: Float) {
        var h = tc_view_hud()
        guard tc_viewer_hud(v, aspect, &h), let rgba = h.rgba, let quads = h.quads, h.count > 0 else { return }
        if hudTexture == nil || hudAtlas != rgba || hudTexture?.width != Int(h.width) || hudTexture?.height != Int(h.height) {
            let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: Int(h.width), height: Int(h.height),
                                                             mipmapped: false)
            guard let t = device.makeTexture(descriptor: d) else { return }
            t.replace(region: MTLRegionMake2D(0, 0, Int(h.width), Int(h.height)), mipmapLevel: 0, withBytes: rgba,
                      bytesPerRow: Int(h.width) * 4)
            hudTexture = t
            hudAtlas = rgba
        }
        guard let tex = hudTexture else { return }
        var verts: [OverlayVertex] = []
        verts.reserveCapacity(Int(h.count) * 6)
        for k in 0..<Int(h.count) {
            let r = quads[k].rect, t = quads[k].uv
            verts.append(OverlayVertex(position: [r.0, r.1], uv: [t.0, t.1]))
            verts.append(OverlayVertex(position: [r.2, r.1], uv: [t.2, t.1]))
            verts.append(OverlayVertex(position: [r.0, r.3], uv: [t.0, t.3]))
            verts.append(OverlayVertex(position: [r.2, r.1], uv: [t.2, t.1]))
            verts.append(OverlayVertex(position: [r.2, r.3], uv: [t.2, t.3]))
            verts.append(OverlayVertex(position: [r.0, r.3], uv: [t.0, t.3]))
        }
        // more than setVertexBytes takes (4 KB): a buffer for this frame
        guard let buffer = device.makeBuffer(bytes: verts, length: MemoryLayout<OverlayVertex>.stride * verts.count,
                                             options: .storageModeShared) else { return }
        var params = OverlayParams(mode: 3, threshold: 0)
        enc.setRenderPipelineState(overlayPipeline)
        enc.setDepthStencilState(overlayDepthState)
        enc.setVertexBuffer(buffer, offset: 0, index: 0)
        enc.setFragmentBytes(&params, length: MemoryLayout<OverlayParams>.stride, index: 0)
        enc.setFragmentTexture(tex, index: 0)
        enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: verts.count)
    }

    /// What a character is saying (tc_viewer_speech_panel): the core's picture of the text window, over the frame. Three
    /// textures in turn: a frame still in flight may be reading the last one while the text scrolls.
    private var speechTextures: [MTLTexture] = []
    private var speechTurn = 0
    private var speechVersion: UInt32 = 0
    private func drawSpeech(_ enc: MTLRenderCommandEncoder, _ v: UnsafeMutablePointer<tc_viewer>, _ aspect: Float) {
        var p = tc_view_speech_panel()
        guard tc_viewer_speech_panel(v, aspect, &p), let rgba = p.rgba else { return }
        if speechTextures.first.map({ $0.width != Int(p.width) || $0.height != Int(p.height) }) ?? true { // the credits' is larger
            let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: Int(p.width), height: Int(p.height),
                                                             mipmapped: false)
            speechTextures = (0..<3).compactMap { _ in device.makeTexture(descriptor: d) }
            speechVersion = p.version &- 1
        }
        guard speechTextures.count == 3 else { return }
        if p.version != speechVersion {
            speechVersion = p.version
            speechTurn = (speechTurn + 1) % 3
            speechTextures[speechTurn].replace(region: MTLRegionMake2D(0, 0, Int(p.width), Int(p.height)), mipmapLevel: 0,
                                               withBytes: rgba, bytesPerRow: Int(p.width) * 4)
        }
        let r = withUnsafeBytes(of: p.rect) { Array($0.bindMemory(to: Float.self)) }
        var verts = [OverlayVertex(position: [r[0], r[1]], uv: [0, 0]), OverlayVertex(position: [r[2], r[1]], uv: [1, 0]),
                     OverlayVertex(position: [r[0], r[3]], uv: [0, 1]), OverlayVertex(position: [r[2], r[1]], uv: [1, 0]),
                     OverlayVertex(position: [r[2], r[3]], uv: [1, 1]), OverlayVertex(position: [r[0], r[3]], uv: [0, 1])]
        var params = OverlayParams(mode: 3, threshold: 0)
        enc.setRenderPipelineState(overlayPipeline)
        enc.setDepthStencilState(overlayDepthState)
        enc.setVertexBytes(&verts, length: MemoryLayout<OverlayVertex>.stride * verts.count, index: 0)
        enc.setFragmentBytes(&params, length: MemoryLayout<OverlayParams>.stride, index: 0)
        enc.setFragmentTexture(speechTextures[speechTurn], index: 0)
        enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: verts.count)
    }

    /// The debug menu (tc_viewer_debug_panel; F4): the core's picture, over everything, as the text window's.
    private var debugTextures: [MTLTexture] = []
    private var debugTurn = 0
    private var debugVersion: UInt32 = 0
    private func drawDebug(_ enc: MTLRenderCommandEncoder, _ v: UnsafeMutablePointer<tc_viewer>, _ aspect: Float) {
        var p = tc_view_speech_panel()
        guard tc_viewer_debug_panel(v, aspect, &p), let rgba = p.rgba else { return }
        if debugTextures.isEmpty {
            let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: Int(p.width), height: Int(p.height),
                                                             mipmapped: false)
            debugTextures = (0..<3).compactMap { _ in device.makeTexture(descriptor: d) }
            debugVersion = p.version &- 1
        }
        guard debugTextures.count == 3 else { return }
        if p.version != debugVersion {
            debugVersion = p.version
            debugTurn = (debugTurn + 1) % 3
            debugTextures[debugTurn].replace(region: MTLRegionMake2D(0, 0, Int(p.width), Int(p.height)), mipmapLevel: 0,
                                             withBytes: rgba, bytesPerRow: Int(p.width) * 4)
        }
        let r = withUnsafeBytes(of: p.rect) { Array($0.bindMemory(to: Float.self)) }
        var verts = [OverlayVertex(position: [r[0], r[1]], uv: [0, 0]), OverlayVertex(position: [r[2], r[1]], uv: [1, 0]),
                     OverlayVertex(position: [r[0], r[3]], uv: [0, 1]), OverlayVertex(position: [r[2], r[1]], uv: [1, 0]),
                     OverlayVertex(position: [r[2], r[3]], uv: [1, 1]), OverlayVertex(position: [r[0], r[3]], uv: [0, 1])]
        var params = OverlayParams(mode: 3, threshold: 0)
        enc.setRenderPipelineState(overlayPipeline)
        enc.setDepthStencilState(overlayDepthState)
        enc.setVertexBytes(&verts, length: MemoryLayout<OverlayVertex>.stride * verts.count, index: 0)
        enc.setFragmentBytes(&params, length: MemoryLayout<OverlayParams>.stride, index: 0)
        enc.setFragmentTexture(debugTextures[debugTurn], index: 0)
        enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: verts.count)
    }

    /// The screen transition (mask wipe or spinning logo), black, or the loading screen's black backdrop.
    private func drawOverlay(_ enc: MTLRenderCommandEncoder, _ viewer: Viewer) {
        let o = viewer.overlay
        if o.kind == TC_VO_LOADING {
            onLoading((o.level.map { String(cString: $0) } ?? "", o.progress))
        } else {
            onLoading(nil)
        }
        onPicture(o.kind == TC_VO_PICTURE ? o.picture.map { String(cString: $0) } : nil)
        let full = [OverlayVertex(position: [0, 0], uv: [0, 0]), OverlayVertex(position: [1, 0], uv: [1, 0]),
                    OverlayVertex(position: [0, 1], uv: [0, 1]), OverlayVertex(position: [1, 0], uv: [1, 0]),
                    OverlayVertex(position: [1, 1], uv: [1, 1]), OverlayVertex(position: [0, 1], uv: [0, 1])]
        var verts: [OverlayVertex]
        var params: OverlayParams
        switch o.kind {
        case TC_VO_MASK:
            verts = full
            params = OverlayParams(mode: 0, threshold: o.threshold)
        case TC_VO_LOGO:
            let c = withUnsafeBytes(of: o.corners) { Array($0.bindMemory(to: Float.self)) }
            let t = withUnsafeBytes(of: o.uv) { Array($0.bindMemory(to: Float.self)) }
            verts = [0, 1, 2, 1, 3, 2].map { OverlayVertex(position: [c[2 * $0], c[2 * $0 + 1]], uv: [t[2 * $0], t[2 * $0 + 1]]) }
            params = OverlayParams(mode: 1, threshold: 0)
        case TC_VO_BLACK, TC_VO_LOADING, TC_VO_PICTURE:
            verts = full
            params = OverlayParams(mode: 2, threshold: 0)
        default:
            return
        }
        let tex = o.texture >= 0 && Int(o.texture) < effects.count ? effects[Int(o.texture)] : nil
        if params.mode != 2 && tex == nil { verts = full; params = OverlayParams(mode: 2, threshold: 0) }
        enc.setRenderPipelineState(overlayPipeline)
        enc.setDepthStencilState(overlayDepthState)
        enc.setVertexBytes(&verts, length: MemoryLayout<OverlayVertex>.stride * verts.count, index: 0)
        enc.setFragmentBytes(&params, length: MemoryLayout<OverlayParams>.stride, index: 0)
        enc.setFragmentTexture(tex ?? lightmap, index: 0)
        enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: verts.count)
    }
}
