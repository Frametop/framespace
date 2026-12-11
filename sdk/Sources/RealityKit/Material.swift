// Materials and textures. Each material comes down to framespace's one material (ftspace_proto.h,
// ft_material): a base colour, metallic and roughness, emission, a normal map, see-through or
// cut out, one or two sided, lit or not. Colours are given in sRGB, as UIColor has them, and go
// out linear.
import CFTSpace
import CFTSpaceAsset
import Foundation
import SwiftUI
import simd

/// What a material sends: framespace's material, and the textures it names.
public struct _MaterialWire: Hashable {
    package var m: ft_material
    package var base: TextureResource?
    package var emissive: TextureResource?
    package var normal: TextureResource?
    package var metallicRoughness: TextureResource?

    package init() {
        m = ft_material()
        fts_material_default(&m, 0)
    }

    public static func == (a: _MaterialWire, b: _MaterialWire) -> Bool {
        withUnsafeBytes(of: a.m) { x in withUnsafeBytes(of: b.m) { y in x.elementsEqual(y) } }
            && a.base === b.base && a.emissive === b.emissive && a.normal === b.normal && a.metallicRoughness === b.metallicRoughness
    }
    public func hash(into h: inout Hasher) {
        withUnsafeBytes(of: m) { h.combine(bytes: $0) }
        for t in [base, emissive, normal, metallicRoughness] { h.combine(t.map { ObjectIdentifier($0) }) }
    }

    package mutating func color(_ c: UIColor, times opacity: Float = 1) {
        let l = c.rgba.linear
        m.base = (Float(l.0), Float(l.1), Float(l.2), Float(c.rgba.a) * opacity)
    }
    package mutating func see(through opacity: Float, threshold: Float?) {
        if let threshold {
            m.flags |= FT_MAT_MASK.rawValue
            m.cutoff = threshold
        } else if opacity < 1 || m.base.3 < 1 {
            m.flags |= FT_MAT_BLEND.rawValue
        }
    }
    package mutating func cull(_ c: MaterialParameterTypes.FaceCulling) {
        if c == .none { m.flags |= FT_MAT_DOUBLE_SIDED.rawValue }
    }
}

public protocol Material {
    func _wire() -> _MaterialWire
}
extension Material {
    public typealias Color = UIColor
    /// A material of the app's own, which framespace doesn't know: grey.
    public func _wire() -> _MaterialWire { _MaterialWire() }
}

// MARK: parameters

public enum MaterialParameterTypes {
    public enum FaceCulling: Sendable { case none, front, back }
    public enum TriangleFillMode: Sendable { case fill, lines }
}

public enum MaterialParameters {
    public struct Texture: Hashable {
        public var resource: TextureResource
        public var sampler: Sampler = Sampler()
        public var uvIndex = 0
        public init(_ resource: TextureResource, sampler: Sampler = Sampler(), swizzle: Int = 0) { self.resource = resource }
        public static func == (a: Texture, b: Texture) -> Bool { a.resource === b.resource }
        public func hash(into h: inout Hasher) { h.combine(ObjectIdentifier(resource)) }
    }
    public struct Sampler: Sendable {
        public init() {}
    }
}

public enum MaterialColorParameter: ExpressibleByNilLiteral {
    case color(UIColor)
    case texture(TextureResource)
    public init(nilLiteral: ()) { self = .color(.white) }
}

public enum MaterialScalarParameter: ExpressibleByFloatLiteral, ExpressibleByIntegerLiteral {
    case float(Float)
    case texture(TextureResource)
    public init(floatLiteral v: Float) { self = .float(v) }
    public init(integerLiteral v: Int) { self = .float(Float(v)) }
    var value: Float {
        if case .float(let v) = self { return v }
        return 1
    }
}

// MARK: the materials

public struct SimpleMaterial: Material {
    public struct BaseColor {
        public var tint: UIColor
        public var texture: MaterialParameters.Texture?
        public init(tint: UIColor = .white, texture: MaterialParameters.Texture? = nil) {
            self.tint = tint
            self.texture = texture
        }
    }
    public var color = BaseColor()
    public var metallic: MaterialScalarParameter = 0
    public var roughness: MaterialScalarParameter = 0
    public var faceCulling: MaterialParameterTypes.FaceCulling = .back
    public var triangleFillMode: MaterialParameterTypes.TriangleFillMode = .fill
    public init() {}
    public init(color: UIColor, roughness: MaterialScalarParameter = 0, isMetallic: Bool) {
        self.color = BaseColor(tint: color)
        self.roughness = roughness
        metallic = isMetallic ? 1 : 0
    }
    public var baseColor: MaterialColorParameter {
        get { color.texture.map { .texture($0.resource) } ?? .color(color.tint) }
        set {
            switch newValue {
            case .color(let c): color = BaseColor(tint: c)
            case .texture(let t): color = BaseColor(texture: MaterialParameters.Texture(t))
            }
        }
    }
    public var tintColor: UIColor {
        get { color.tint }
        set { color.tint = newValue }
    }
    public func _wire() -> _MaterialWire {
        var w = _MaterialWire()
        w.color(color.tint)
        w.base = color.texture?.resource
        w.m.metallic = metallic.value
        w.m.roughness = roughness.value
        w.see(through: 1, threshold: nil)
        w.cull(faceCulling)
        return w
    }
}

public struct UnlitMaterial: Material {
    public struct BaseColor {
        public var tint: UIColor
        public var texture: MaterialParameters.Texture?
        public init(tint: UIColor = .white, texture: MaterialParameters.Texture? = nil) {
            self.tint = tint
            self.texture = texture
        }
    }
    public var color = BaseColor()
    public typealias Blending = PhysicallyBasedMaterial.Blending
    public var blending: Blending = .opaque
    public var opacityThreshold: Float?
    public var faceCulling: MaterialParameterTypes.FaceCulling = .back
    public init() {}
    public init(applyPostProcessToneMap: Bool) {}
    public init(color: UIColor) { self.color = BaseColor(tint: color) }
    public var baseColor: MaterialColorParameter {
        get { color.texture.map { .texture($0.resource) } ?? .color(color.tint) }
        set {
            switch newValue {
            case .color(let c): color = BaseColor(tint: c)
            case .texture(let t): color = BaseColor(texture: MaterialParameters.Texture(t))
            }
        }
    }
    public func _wire() -> _MaterialWire {
        var w = _MaterialWire()
        w.m.flags |= FT_MAT_UNLIT.rawValue
        w.color(color.tint, times: blending.opacity)
        w.base = color.texture?.resource
        if case .transparent(let o) = blending {
            w.m.flags |= FT_MAT_BLEND.rawValue
            // the opacity's picture goes in the colour's, as its alpha
            if let mask = o.texture?.resource { w.base = TextureResource.masked(w.base, by: mask) }
        }
        // what's cut out at nothing is all there
        w.see(through: blending.opacity, threshold: opacityThreshold.flatMap { $0 > 0 ? $0 : nil })
        w.cull(faceCulling)
        return w
    }
}

public struct PhysicallyBasedMaterial: Material {
    public struct BaseColor {
        public var tint: UIColor
        public var texture: MaterialParameters.Texture?
        public init(tint: UIColor = .white, texture: MaterialParameters.Texture? = nil) {
            self.tint = tint
            self.texture = texture
        }
    }
    public struct Metallic: ExpressibleByFloatLiteral, ExpressibleByIntegerLiteral {
        public var scale: Float
        public var texture: MaterialParameters.Texture?
        public init(floatLiteral v: Float) { scale = v }
        public init(integerLiteral v: Int) { scale = Float(v) }
        public init(scale: Float = 1, texture: MaterialParameters.Texture? = nil) {
            self.scale = scale
            self.texture = texture
        }
    }
    public typealias Roughness = Metallic
    public typealias AmbientOcclusion = Metallic
    public typealias Specular = Metallic
    public struct EmissiveColor {
        public var color: UIColor
        public var texture: MaterialParameters.Texture?
        public init(color: UIColor = .black, texture: MaterialParameters.Texture? = nil) {
            self.color = color
            self.texture = texture
        }
    }
    public struct Normal {
        public var texture: MaterialParameters.Texture?
        public init(texture: MaterialParameters.Texture? = nil) { self.texture = texture }
    }
    public struct Opacity: ExpressibleByFloatLiteral, ExpressibleByIntegerLiteral {
        public var scale: Float
        public var texture: MaterialParameters.Texture?
        public init(floatLiteral v: Float) { scale = v }
        public init(integerLiteral v: Int) { scale = Float(v) }
        public init(scale: Float = 1, texture: MaterialParameters.Texture? = nil) {
            self.scale = scale
            self.texture = texture
        }
    }
    public enum Blending {
        case opaque
        case transparent(opacity: Opacity)
        var opacity: Float {
            if case .transparent(let o) = self { return o.scale }
            return 1
        }
        var isTransparent: Bool {
            if case .transparent = self { return true }
            return false
        }
    }
    public var baseColor = BaseColor()
    public var metallic: Metallic = 0
    public var roughness: Roughness = 0.5
    public var specular: Specular = 0.5
    public var ambientOcclusion: AmbientOcclusion = 1
    public var emissiveColor = EmissiveColor()
    public var emissiveIntensity: Float = 1
    public var normal = Normal()
    public var blending: Blending = .opaque
    public var opacityThreshold: Float?
    public var faceCulling: MaterialParameterTypes.FaceCulling = .back
    public var triangleFillMode: MaterialParameterTypes.TriangleFillMode = .fill
    public init() {}

    public func _wire() -> _MaterialWire {
        var w = _MaterialWire()
        w.color(baseColor.tint, times: blending.opacity)
        w.base = baseColor.texture?.resource
        w.m.metallic = metallic.scale
        w.m.roughness = roughness.scale
        let e = emissiveColor.color.rgba.linear
        w.m.emissive = (Float(e.0) * emissiveIntensity, Float(e.1) * emissiveIntensity, Float(e.2) * emissiveIntensity)
        if emissiveColor.texture != nil {
            w.emissive = emissiveColor.texture?.resource
            if e == (0, 0, 0) { w.m.emissive = (emissiveIntensity, emissiveIntensity, emissiveIntensity) }
        }
        w.normal = normal.texture?.resource
        if blending.isTransparent { w.m.flags |= FT_MAT_BLEND.rawValue }
        w.see(through: blending.opacity, threshold: opacityThreshold)
        w.cull(faceCulling)
        return w
    }
}

/// Hides what's behind it on visionOS; framespace can't, so it shows nothing.
public struct OcclusionMaterial: Material {
    public init() {}
    public init(receivesDynamicLighting: Bool) {}
    public func _wire() -> _MaterialWire {
        var w = _MaterialWire()
        w.m.base = (0, 0, 0, 0)
        w.m.flags |= FT_MAT_BLEND.rawValue | FT_MAT_UNLIT.rawValue
        return w
    }
}

/// Reality Composer Pro's shader graphs don't run here: one shows as plain grey.
public struct ShaderGraphMaterial: Material {
    public enum Error: Swift.Error { case parameterNotFound, unsupported }
    public init(named name: String, from file: String, in bundle: Bundle? = nil) async throws {}
    public mutating func setParameter(name: String, value: MaterialParameters.Value) throws {}
    public func getParameter(name: String) -> MaterialParameters.Value? { nil }
    public var parameterNames: [String] { [] }
    public var faceCulling: MaterialParameterTypes.FaceCulling = .back
}

extension MaterialParameters {
    public enum Value {
        case float(Float)
        case simd2Float(SIMD2<Float>)
        case simd3Float(SIMD3<Float>)
        case simd4Float(SIMD4<Float>)
        case color(UIColor)
        case textureResource(TextureResource)
        case bool(Bool)
        case int(Int32)
    }
}

/// A material read from a model file: framespace's material as the file gave it.
package struct AssetMaterial: Material {
    package var wire: _MaterialWire
    package func _wire() -> _MaterialWire { wire }
}

// MARK: textures

public final class TextureResource: @unchecked Sendable {
    package let rgba: [UInt8]
    package let format: UInt32
    public let width: Int
    public let height: Int

    package init(width: Int, height: Int, rgba: [UInt8], srgb: Bool) {
        self.width = width
        self.height = height
        self.rgba = rgba
        format = srgb ? FT_RGBA8_SRGB.rawValue : FT_RGBA8_LINEAR.rawValue
    }

    public struct CreateOptions: Sendable {
        public enum Semantic: Sendable { case color, raw, normal, hdrColor, scalar }
        public var semantic: Semantic?
        public var mipmapsMode: MipmapsMode = .allocateAndGenerateAll
        public init(semantic: Semantic?) { self.semantic = semantic }
        public init(semantic: Semantic?, mipmapsMode: MipmapsMode) {
            self.semantic = semantic
            self.mipmapsMode = mipmapsMode
        }
    }
    public enum MipmapsMode: Sendable { case none, allocateAll, allocateAndGenerateAll }

    public enum LoadError: Error { case notFound(String), unreadable(String) }

    /// The PNG or JPEG named `name` in `bundle` (or the app's own files).
    public static func load(named name: String, in bundle: Bundle? = nil) throws -> TextureResource {
        guard let found = Resources.image(name, in: bundle) else { throw LoadError.notFound(name) }
        return try load(contentsOf: found.url)
    }
    public static func load(contentsOf url: URL, withName name: String? = nil, options: CreateOptions = CreateOptions(semantic: .color)) throws -> TextureResource {
        var img = fts_asset_image()
        var err = [CChar](repeating: 0, count: 256)
        guard fts_image_load(url.path, &img, &err, err.count) == 0, let p = img.rgba else { throw LoadError.unreadable(String(cString: err)) }
        defer { free(UnsafeMutableRawPointer(mutating: p)) }
        let n = Int(img.width) * Int(img.height) * 4
        return TextureResource(width: Int(img.width), height: Int(img.height), rgba: Array(UnsafeBufferPointer(start: p, count: n)),
                               srgb: options.semantic.map { $0 == .color || $0 == .hdrColor } ?? true)
    }
    public convenience init(named name: String, in bundle: Bundle? = nil) async throws {
        let t = try TextureResource.load(named: name, in: bundle)
        self.init(width: t.width, height: t.height, rgba: t.rgba, srgb: t.format == FT_RGBA8_SRGB.rawValue)
    }
    public convenience init(contentsOf url: URL, withName name: String? = nil, options: CreateOptions = CreateOptions(semantic: .color)) async throws {
        let t = try TextureResource.load(contentsOf: url, withName: name, options: options)
        self.init(width: t.width, height: t.height, rgba: t.rgba, srgb: t.format == FT_RGBA8_SRGB.rawValue)
    }
}

// MARK: a texture cut out by another

extension TextureResource {
    private struct Pair: Hashable { let base: ObjectIdentifier?, mask: ObjectIdentifier }
    private final class Masks: @unchecked Sendable {
        let lock = NSLock()
        var made: [Pair: (from: (TextureResource?, TextureResource), texture: TextureResource)] = [:]
    }
    private static let masks = Masks()

    /// `base` (nil: white) with `mask`'s red as its alpha, at the mask's size. Made once a pair.
    static func masked(_ base: TextureResource?, by mask: TextureResource) -> TextureResource {
        let key = Pair(base: base.map { ObjectIdentifier($0) }, mask: ObjectIdentifier(mask))
        masks.lock.lock()
        defer { masks.lock.unlock() }
        if let m = masks.made[key] { return m.texture }
        let w = base?.width ?? mask.width, h = base?.height ?? mask.height
        var out = base?.rgba ?? [UInt8](repeating: 255, count: w * h * 4)
        for y in 0..<h {
            let my = y * mask.height / max(h, 1)
            for x in 0..<w { out[(y * w + x) * 4 + 3] = mask.rgba[(my * mask.width + x * mask.width / max(w, 1)) * 4] }
        }
        let t = TextureResource(width: w, height: h, rgba: out, srgb: base.map { $0.format == FT_RGBA8_SRGB.rawValue } ?? true)
        masks.made[key] = ((base, mask), t)
        return t
    }
}
