// Pictures from the app's files: where an Image("name") finds its picture (an asset catalog's
// imageset, or a PNG or JPEG of that name), and the picture decoded for drawing with Cairo.
import CFTSpaceAsset
import CFTSpaceUI
import CPangoCairo

/// Where an app's files are found.
package enum Resources {
    /// .usda first: Reality Composer Pro's scene of a name, over the .usdz it was made from.
    package static let models = ["usda", "usdz", "usdc", "usd", "glb", "gltf"]
    package static let images = ["png", "jpg", "jpeg"]

    /// The file called `name` (with or without its extension, maybe under folders) of one of
    /// `kinds`: in `bundle`, then the main bundle, then beside the program and in the working
    /// folder, looking inside folders (.rkassets among them) a few levels down.
    package static func find(_ name: String, kinds: [String], in bundle: Bundle?) -> URL? {
        let fm = FileManager.default
        if name.hasPrefix("/"), fm.fileExists(atPath: name) { return URL(fileURLWithPath: name) }
        let ext = (name as NSString).pathExtension.lowercased()
        let wanted = kinds.contains(ext) ? [name] : kinds.map { "\(name).\($0)" }
        for root in roots(bundle) {
            for w in wanted {
                let direct = root.appendingPathComponent(w)
                if fm.fileExists(atPath: direct.path) { return direct }
            }
            if let hit = search(root, wanted, depth: 0) { return hit }
        }
        return nil
    }

    /// The picture called `name`, and how many of its pixels make a point: from an asset
    /// catalog's imageset, its sharpest, or a file of its own.
    package static func image(_ name: String, in bundle: Bundle?) -> (url: URL, scale: Double)? {
        if let set = find(name + ".imageset", kinds: ["imageset"], in: bundle), let best = imageset(set) { return best }
        guard let url = find(name, kinds: images, in: bundle) else { return nil }
        let base = url.deletingPathExtension().lastPathComponent
        return (url, base.hasSuffix("@2x") ? 2 : base.hasSuffix("@3x") ? 3 : 1)
    }

    private struct Contents: Decodable {
        struct Entry: Decodable { var filename: String?, scale: String? }
        var images: [Entry]?
    }

    private static func imageset(_ dir: URL) -> (url: URL, scale: Double)? {
        guard let data = try? Data(contentsOf: dir.appendingPathComponent("Contents.json")),
              let c = try? JSONDecoder().decode(Contents.self, from: data) else { return nil }
        let all = (c.images ?? []).compactMap { e -> (url: URL, scale: Double)? in
            guard let f = e.filename else { return nil }
            return (dir.appendingPathComponent(f), Double(e.scale?.dropLast() ?? "1") ?? 1)
        }
        return all.max { $0.scale < $1.scale }
    }

    private static func roots(_ bundle: Bundle?) -> [URL] {
        var out: [URL] = []
        for b in [bundle, Bundle.main].compactMap({ $0 }) {
            if let r = b.resourceURL { out.append(r) }
            out.append(b.bundleURL)
        }
        let exe = URL(fileURLWithPath: CommandLine.arguments.first ?? ".").resolvingSymlinksInPath().deletingLastPathComponent()
        out += [exe, exe.appendingPathComponent("Resources"), URL(fileURLWithPath: FileManager.default.currentDirectoryPath)]
        var seen = Set<String>()
        return out.filter { seen.insert($0.standardizedFileURL.path).inserted }
    }

    private static func search(_ dir: URL, _ wanted: [String], depth: Int) -> URL? {
        guard depth < 5, let items = try? FileManager.default.contentsOfDirectory(at: dir, includingPropertiesForKeys: [.isDirectoryKey]) else { return nil }
        for w in wanted {
            let f = dir.appendingPathComponent(w)
            if FileManager.default.fileExists(atPath: f.path) { return f }
        }
        for item in items.sorted(by: { $0.lastPathComponent < $1.lastPathComponent }) {
            guard (try? item.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) == true, !item.lastPathComponent.hasPrefix(".") else { continue }
            if let hit = search(item, wanted, depth: depth + 1) { return hit }
        }
        return nil
    }
}

/// A decoded picture, as Cairo draws it. Two are the same when they're the same file's.
package final class Picture: Hashable, @unchecked Sendable {
    let surface: OpaquePointer
    let pixels: CGSize
    /// Its size in points.
    let size: CGSize

    private init?(_ url: URL, scale: Double) {
        var im = fts_asset_image()
        var err = [CChar](repeating: 0, count: 256)
        guard fts_image_load(url.path, &im, &err, err.count) == 0, let rgba = im.rgba else {
            fputs("\(url.lastPathComponent): \(String(cString: err))\n", stderr)
            return nil
        }
        defer { free(UnsafeMutableRawPointer(mutating: rgba)) }
        let w = Int(im.width), h = Int(im.height)
        guard let s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, Int32(w), Int32(h)), let out = cairo_image_surface_get_data(s) else { return nil }
        let stride = Int(cairo_image_surface_get_stride(s))
        // straight RGBA to Cairo's: blue first, and each times its alpha
        for y in 0..<h {
            let from = rgba + y * w * 4, to = out + y * stride
            for x in 0..<w {
                let p = from + x * 4, q = to + x * 4
                let a = UInt32(p[3])
                q[0] = UInt8((UInt32(p[2]) * a + 127) / 255)
                q[1] = UInt8((UInt32(p[1]) * a + 127) / 255)
                q[2] = UInt8((UInt32(p[0]) * a + 127) / 255)
                q[3] = p[3]
            }
        }
        cairo_surface_mark_dirty(s)
        surface = s
        pixels = CGSize(width: w, height: h)
        // the loader halves a picture too big for a texture: its size in points stays the file's
        let full = Picture.headerWidth(url) ?? w
        size = CGSize(width: Double(full) / scale, height: Double(h) * Double(full) / Double(max(w, 1)) / scale)
    }

    /// A PNG's width, from its header.
    private static func headerWidth(_ url: URL) -> Int? {
        guard let f = try? FileHandle(forReadingFrom: url), let d = try? f.read(upToCount: 24), d.count == 24, d[1] == 0x50, d[2] == 0x4E, d[3] == 0x47 else { return nil }
        return d[16..<20].reduce(0) { $0 << 8 | Int($1) }
    }

    deinit { cairo_surface_destroy(surface) }
    package static func == (a: Picture, b: Picture) -> Bool { a === b }
    package func hash(into h: inout Hasher) { h.combine(ObjectIdentifier(self)) }

    @MainActor private static var loaded: [String: Picture?] = [:]

    /// The picture called `name`, or nil when there's none (said once).
    @MainActor static func named(_ name: String, in bundle: Bundle?) -> Picture? {
        let key = "\(bundle?.bundlePath ?? "")|\(name)"
        if let p = loaded[key] { return p }
        let found = Resources.image(name, in: bundle)
        if found == nil { fputs("Image(\"\(name)\"): no such image in the app's files\n", stderr) }
        let p = found.flatMap { Picture($0.url, scale: $0.scale) }
        loaded[key] = .some(p)
        return p
    }

    /// Drawn over `r`.
    func draw(_ r: CGRect, alpha: Double, on cr: OpaquePointer) {
        guard r.width > 0, r.height > 0, pixels.width > 0, pixels.height > 0 else { return }
        cairo_save(cr)
        cairo_translate(cr, Double(r.minX), Double(r.minY))
        cairo_scale(cr, Double(r.width / pixels.width), Double(r.height / pixels.height))
        cairo_set_source_surface(cr, surface, 0, 0)
        cairo_paint_with_alpha(cr, alpha)
        cairo_restore(cr)
    }
}

/// An image from the app's files: its own size, or as big as it's offered when resizable.
final class PictureNode: Node {
    let picture: Picture, resizable: Bool
    init(_ picture: Picture, resizable: Bool) {
        self.picture = picture
        self.resizable = resizable
        super.init()
    }
    package override func measure(_ p: Proposal) -> CGSize {
        guard resizable else { return picture.size }
        return CGSize(width: p.width.flatMap { $0.isFinite ? $0 : nil } ?? Double(picture.size.width),
                      height: p.height.flatMap { $0.isFinite ? $0 : nil } ?? Double(picture.size.height))
    }
    package override func collect(_ c: Collector) { c.op(.image(picture, frame, alpha: 1)) }
}
