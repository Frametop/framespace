// Text and images. Text is drawn with Pango in the app; SF Symbols aren't on Linux, so
// Image(systemName:) draws the nearest Unicode character, or a dot when there's none.

/// A string literal in a view: Text("Count: \(n)") is one.
public struct LocalizedStringKey: ExpressibleByStringInterpolation, Hashable, Sendable {
    package var string: String
    public init(_ value: String) { string = value }
    public init(stringLiteral value: String) { string = value }
    public init(stringInterpolation: StringInterpolation) { string = stringInterpolation.out }

    public struct StringInterpolation: StringInterpolationProtocol {
        var out = ""
        public init(literalCapacity: Int, interpolationCount: Int) { out.reserveCapacity(literalCapacity) }
        public mutating func appendLiteral(_ s: String) { out += s }
        public mutating func appendInterpolation<T>(_ value: T) { out += "\(value)" }
        public mutating func appendInterpolation(_ text: Text) { out += text.string }
        public mutating func appendInterpolation<T: BinaryFloatingPoint>(_ value: T, specifier: String) {
            out += String(format: specifier, Double(value))
        }
        public mutating func appendInterpolation<T: BinaryInteger>(_ value: T, specifier: String) {
            out += String(format: specifier, Int(value))
        }
        public mutating func appendInterpolation<F: FormatStyle>(_ value: F.FormatInput, format: F) where F.FormatOutput == String {
            out += format.format(value)
        }
    }
}

public struct Text: View, PrimitiveView, Equatable {
    public typealias Body = Never
    package var string: String
    var font: Font?
    var color: RGBA?
    var weight: Font.Weight?
    var isItalic = false
    var isMonospaced = false

    public init(_ key: LocalizedStringKey) { string = key.string }
    public init<S: StringProtocol>(_ content: S) { string = String(content) }
    public init(verbatim content: String) { string = content }
    public init(_ key: LocalizedStringKey, tableName: String? = nil, bundle: Bundle? = nil, comment: StaticString? = nil) { string = key.string }
    public init<F: FormatStyle>(_ input: F.FormatInput, format: F) where F.FormatOutput == String { string = format.format(input) }
    public init(_ date: Date, style: DateStyle) { string = style.format(date) }

    public struct DateStyle: Sendable {
        let format: @Sendable (Date) -> String
        public static let date = DateStyle { d in DateFormatter.localizedString(from: d, dateStyle: .medium, timeStyle: .none) }
        public static let time = DateStyle { d in DateFormatter.localizedString(from: d, dateStyle: .none, timeStyle: .short) }
        public static let relative = DateStyle { d in
            let s = Int(abs(d.timeIntervalSinceNow))
            let n = s < 60 ? "\(s) sec" : s < 3600 ? "\(s / 60) min" : s < 86400 ? "\(s / 3600) hr" : "\(s / 86400) days"
            return d.timeIntervalSinceNow < 0 ? n + " ago" : "in " + n
        }
        public static let timer = DateStyle { d in
            let s = Int(abs(d.timeIntervalSinceNow))
            return String(format: "%d:%02d", s / 60, s % 60)
        }
        public static let offset = timer
    }

    public static func == (a: Text, b: Text) -> Bool { a.string == b.string && a.font == b.font && a.color == b.color }

    public func font(_ font: Font?) -> Text { var t = self; t.font = font; return t }
    public func bold() -> Text { fontWeight(.bold) }
    public func bold(_ on: Bool) -> Text { on ? bold() : self }
    public func fontWeight(_ weight: Font.Weight?) -> Text { var t = self; t.weight = weight; return t }
    public func italic() -> Text { var t = self; t.isItalic = true; return t }
    public func italic(_ on: Bool) -> Text { on ? italic() : self }
    public func monospaced() -> Text { var t = self; t.isMonospaced = true; return t }
    public func monospacedDigit() -> Text { self }
    public func foregroundColor(_ color: Color?) -> Text { var t = self; t.color = color?.rgba; return t }
    public func foregroundStyle<S: ShapeStyle>(_ style: S) -> Text { var t = self; t.color = style._paint(EnvironmentValues()).rgba; return t }
    public func kerning(_ k: CGFloat) -> Text { self }
    public func tracking(_ t: CGFloat) -> Text { self }
    public func underline(_ on: Bool = true, color: Color? = nil) -> Text { self }
    public func strikethrough(_ on: Bool = true, color: Color? = nil) -> Text { self }
    public func baselineOffset(_ o: CGFloat) -> Text { self }

    public static func + (a: Text, b: Text) -> Text { var t = a; t.string += b.string; return t }

    func resolvedFont(_ env: EnvironmentValues) -> Font {
        var f = font ?? env.font ?? .body
        if let weight { f = f.weight(weight) }
        if isItalic { f = f.italic() }
        if isMonospaced { f = f.monospaced() }
        return f
    }

    package func makeNode(_ ctx: BuildContext) -> Node {
        let paint = color ?? ctx.env.foreground ?? RGBA(1, 1, 1)
        return TextNode(string, resolvedFont(ctx.env), paint.times(ctx.env.enabled ? 1 : 0.4), align: ctx.env.textAlignment, lines: ctx.env.lineLimit)
    }
}

/// Text: one line as long as it fits, wrapped at the width it's offered when it doesn't.
final class TextNode: Node {
    let text: String, font: Font, color: RGBA, align: TextAlignment, lines: Int?
    lazy var natural: CGSize = TextMeasure.size(text, font, wrap: 0)

    init(_ text: String, _ font: Font, _ color: RGBA, align: TextAlignment, lines: Int?) {
        self.text = text
        self.font = font
        self.color = color
        self.align = align
        self.lines = lines
        super.init()
    }

    package override func measure(_ p: Proposal) -> CGSize {
        guard let w = p.width, w < Double(natural.width) else { return natural }
        if w <= 1 { return CGSize(width: 0, height: natural.height) }
        if lines == 1 { return CGSize(width: w, height: natural.height) }
        let s = TextMeasure.size(text, font, wrap: w)
        var h = Double(s.height)
        if let lines { h = min(h, Double(natural.height) * Double(lines)) }
        return CGSize(width: min(Double(s.width), w), height: h)
    }

    package override func collect(_ c: Collector) {
        guard !text.isEmpty else { return }
        let wrap = Double(frame.width) + 0.5 < Double(natural.width) && lines != 1 ? Double(frame.width) : 0
        c.op(.text(text, font, color, frame, wrap: wrap, align: align))
    }
}

// MARK: images

public struct Image: View, PrimitiveView, Equatable {
    public typealias Body = Never
    let glyph: String?
    private var asset: (name: String, bundle: Bundle?)?
    var resizable = false
    var color: RGBA?

    public init(systemName name: String) { glyph = Image.glyphs[name] ?? Image.glyphs[Image.base(name)] ?? "•" }
    /// An image from the app's assets (Images.swift).
    public init(_ name: String, bundle: Bundle? = nil) {
        glyph = nil
        asset = (name, bundle)
    }
    public init(decorative name: String, bundle: Bundle? = nil) { self.init(name, bundle: bundle) }

    public static func == (a: Image, b: Image) -> Bool {
        a.glyph == b.glyph && a.asset?.name == b.asset?.name && a.resizable == b.resizable && a.color == b.color
    }

    public enum ResizingMode: Sendable { case stretch, tile }
    public enum Scale: Sendable { case small, medium, large }
    public enum TemplateRenderingMode: Sendable { case template, original }

    public func resizable(capInsets: EdgeInsets = EdgeInsets(), resizingMode: ResizingMode = .stretch) -> Image {
        var i = self; i.resizable = true; return i
    }
    public func renderingMode(_ mode: TemplateRenderingMode?) -> Image { self }
    public func foregroundColor(_ color: Color?) -> Image { var i = self; i.color = color?.rgba; return i }
    public func symbolRenderingMode(_ mode: SymbolRenderingMode?) -> Image { self }
    public func interpolation(_ i: Interpolation) -> Image { self }
    public func antialiased(_ on: Bool) -> Image { self }
    public enum Interpolation: Sendable { case none, low, medium, high }

    static func base(_ name: String) -> String {
        name.replacingOccurrences(of: ".fill", with: "").replacingOccurrences(of: ".circle", with: "")
    }

    /// SF Symbols' nearest Unicode characters.
    static let glyphs: [String: String] = [
        "plus": "+", "minus": "−", "xmark": "✕", "multiply": "×", "divide": "÷", "equal": "=", "checkmark": "✓",
        "star": "☆", "star.fill": "★", "heart": "♡", "heart.fill": "♥", "circle": "○", "circle.fill": "●",
        "square": "□", "square.fill": "■", "triangle": "△", "triangle.fill": "▲", "diamond": "◇", "diamond.fill": "◆",
        "arrow.left": "←", "arrow.right": "→", "arrow.up": "↑", "arrow.down": "↓", "arrow.clockwise": "↻",
        "arrow.counterclockwise": "↺", "arrow.uturn.backward": "↶", "arrow.uturn.forward": "↷", "arrow.2.circlepath": "⟳",
        "chevron.left": "‹", "chevron.right": "›", "chevron.up": "˄", "chevron.down": "˅",
        "play": "▷", "play.fill": "▶", "pause": "⏸", "pause.fill": "⏸", "stop": "□", "stop.fill": "■",
        "backward": "⏪", "forward": "⏩", "backward.fill": "⏪", "forward.fill": "⏩", "shuffle": "⤮", "repeat": "🔁",
        "gear": "⚙", "gearshape": "⚙", "gearshape.fill": "⚙", "info": "ⓘ", "info.circle": "ⓘ", "questionmark": "?",
        "questionmark.circle": "?", "exclamationmark": "!", "exclamationmark.triangle": "⚠", "exclamationmark.triangle.fill": "⚠",
        "sun.max": "☀", "sun.max.fill": "☀", "moon": "☾", "moon.fill": "☾", "cloud": "☁", "cloud.fill": "☁", "bolt": "⚡",
        "bolt.fill": "⚡", "snowflake": "❄", "flame": "🔥", "drop": "💧", "leaf": "🍃", "globe": "🌐", "music.note": "♪",
        "pencil": "✎", "scissors": "✂", "trash": "🗑", "trash.fill": "🗑", "folder": "📁", "doc": "📄", "envelope": "✉",
        "phone": "✆", "person": "👤", "person.fill": "👤", "house": "⌂", "house.fill": "⌂", "magnifyingglass": "⌕",
        "line.3.horizontal": "≡", "list.bullet": "☰", "ellipsis": "…", "ellipsis.circle": "…", "cube": "⬡", "cube.fill": "⬢",
        "cube.transparent": "⬡", "rotate.3d": "⟲", "hand.tap": "☝", "hand.point.up": "☝", "hand.raised": "✋",
        "eye": "👁", "lock": "🔒", "lock.open": "🔓", "bell": "🔔", "bookmark": "🔖", "flag": "⚑", "flag.fill": "⚑",
        "speaker.wave.2": "🔊", "speaker.slash": "🔇", "mic": "🎤", "camera": "📷", "photo": "🖼", "link": "🔗",
        "square.and.arrow.up": "⇪", "plus.circle": "⊕", "plus.circle.fill": "⊕", "minus.circle": "⊖", "minus.circle.fill": "⊖",
        "xmark.circle": "ⓧ", "xmark.circle.fill": "ⓧ", "checkmark.circle": "✓", "checkmark.circle.fill": "✓",
        "sparkles": "✨", "wand.and.stars": "✨", "paintbrush": "🖌", "paintpalette": "🎨", "move.3d": "✥",
        "arrow.up.left.and.arrow.down.right": "⤢", "arrow.down.right.and.arrow.up.left": "⤡", "visionpro": "◉", "mappin.and.ellipse": "⌖", "arrow.triangle.2.circlepath": "⟳", "cloud.sun.fill": "⛅",
    ]

    package func makeNode(_ ctx: BuildContext) -> Node {
        if let asset, let p = Picture.named(asset.name, in: asset.bundle) { return PictureNode(p, resizable: resizable) }
        let paint = color ?? ctx.env.foreground ?? RGBA(1, 1, 1)
        return ImageNode(glyph: glyph, font: ctx.env.font ?? .body, color: paint.times(ctx.env.enabled ? 1 : 0.4), resizable: resizable)
    }
}

public enum SymbolRenderingMode: Sendable { case monochrome, hierarchical, multicolor, palette }

/// An image: a symbol's character at the font's size, or as big as it's offered when
/// resizable; one that isn't there is a grey placeholder.
final class ImageNode: Node {
    let glyph: String?, font: Font, color: RGBA, resizable: Bool
    init(glyph: String?, font: Font, color: RGBA, resizable: Bool) {
        self.glyph = glyph
        self.font = font
        self.color = color
        self.resizable = resizable
        super.init()
    }
    /// The chevrons' characters, and the way each points.
    static let chevrons: [String: (Double, Double)] = ["‹": (-1, 0), "›": (1, 0), "˄": (0, -1), "˅": (0, 1)]

    var natural: CGSize {
        if let glyph, ImageNode.chevrons[glyph] != nil { return CGSize(width: font.size, height: font.size * 1.3) }
        guard let glyph else { return CGSize(width: 100, height: 100) }
        let s = TextMeasure.size(glyph, font, wrap: 0)
        return CGSize(width: max(Double(s.width), Double(s.height)), height: s.height)
    }
    package override func measure(_ p: Proposal) -> CGSize {
        let n = natural
        guard resizable else { return n }
        return CGSize(width: p.width.flatMap { $0.isFinite ? $0 : nil } ?? Double(n.width), height: p.height.flatMap { $0.isFinite ? $0 : nil } ?? Double(n.height))
    }
    package override func collect(_ c: Collector) {
        guard let glyph else {
            c.op(.shape(.rounded(8), frame, RGBA(1, 1, 1, 0.15), line: 0))
            return
        }
        if let turn = ImageNode.chevrons[glyph] {
            // drawn, not text: as a character it's far smaller than a symbol is
            let r = (resizable ? Double(min(frame.width, frame.height)) : font.size) * 0.36
            let mx = Double(frame.midX), my = Double(frame.midY)
            let p = [(-r / 2, -r), (r / 2, 0), (-r / 2, r)].map { (mx + $0.0 * turn.0 - $0.1 * turn.1, my + $0.0 * turn.1 + $0.1 * turn.0) }
            c.op(.path([.move(p[0].0, p[0].1), .line(p[1].0, p[1].1), .line(p[2].0, p[2].1)], color, line: max(1.5, r * 0.3)))
            return
        }
        var f = font
        if resizable { f.size = max(4, min(Double(frame.width), Double(frame.height)) * 0.8) }
        let s = TextMeasure.size(glyph, f, wrap: 0)
        let r = Alignment.center.place(self, s, in: frame)
        c.op(.text(glyph, f, color, r, wrap: 0, align: .leading))
    }
}

public struct Label<Title: View, Icon: View>: View {
    let title: Title
    let icon: Icon
    public init(@ViewBuilder title: () -> Title, @ViewBuilder icon: () -> Icon) {
        self.title = title()
        self.icon = icon()
    }
    public var body: some View {
        LabelContent(title: title, icon: icon)
    }
}

package enum LabelParts { case both, icon, title }

private struct LabelContent<Title: View, Icon: View>: View, PrimitiveView {
    typealias Body = Never
    let title: Title, icon: Icon
    func makeNode(_ ctx: BuildContext) -> Node {
        switch ctx.env.labelParts {
        case .icon: return ctx.build(icon, "i")
        case .title: return ctx.build(title, "t")
        case .both:
            return ctx.build(HStack(spacing: 8) {
                icon
                title
            }, "b")
        }
    }
}

extension View {
    public func labelStyle<S: LabelStyle>(_ style: S) -> some View {
        node(env: { $0.labelParts = style is IconOnlyLabelStyle ? .icon : style is TitleOnlyLabelStyle ? .title : .both })
    }
}

extension Label where Title == Text, Icon == Image {
    public init(_ titleKey: LocalizedStringKey, systemImage: String) { self.init(title: { Text(titleKey) }, icon: { Image(systemName: systemImage) }) }
    public init<S: StringProtocol>(_ title: S, systemImage: String) { self.init(title: { Text(title) }, icon: { Image(systemName: systemImage) }) }
    public init(_ titleKey: LocalizedStringKey, image: String) { self.init(title: { Text(titleKey) }, icon: { Image(image) }) }
}
