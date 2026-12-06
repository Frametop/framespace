// Fonts, drawn by Pango from the fonts fontconfig finds. Sizes are points, as visionOS's text
// styles have them.

public struct Font: Hashable, Sendable {
    package var size: Double
    package var weight: Weight
    package var isItalic = false
    package var design: Design = .default

    package init(size: Double, weight: Weight, design: Design = .default) { self.size = size; self.weight = weight; self.design = design }

    public struct Weight: Hashable, Sendable {
        let value: Int
        public static let ultraLight = Weight(value: 100), thin = Weight(value: 200), light = Weight(value: 300)
        public static let regular = Weight(value: 400), medium = Weight(value: 500), semibold = Weight(value: 600)
        public static let bold = Weight(value: 700), heavy = Weight(value: 800), black = Weight(value: 900)
    }

    public enum Design: Hashable, Sendable { case `default`, serif, rounded, monospaced }

    public enum TextStyle: CaseIterable, Hashable, Sendable {
        case extraLargeTitle2, extraLargeTitle, largeTitle, title, title2, title3, headline, subheadline, body, callout, footnote, caption, caption2
    }

    public static func system(size: Double, weight: Weight = .regular, design: Design = .default) -> Font {
        Font(size: size, weight: weight, design: design)
    }
    public static func system(_ style: TextStyle, design: Design? = nil, weight: Weight? = nil) -> Font {
        var f = Font.style(style)
        if let design { f.design = design }
        if let weight { f.weight = weight }
        return f
    }
    public static func custom(_ name: String, size: Double) -> Font { Font(size: size, weight: .regular) }

    static func style(_ s: TextStyle) -> Font {
        switch s {
        case .extraLargeTitle2: return Font(size: 40, weight: .bold)
        case .extraLargeTitle: return Font(size: 48, weight: .bold)
        case .largeTitle: return Font(size: 34, weight: .bold)
        case .title: return Font(size: 28, weight: .semibold)
        case .title2: return Font(size: 24, weight: .semibold)
        case .title3: return Font(size: 20, weight: .semibold)
        case .headline: return Font(size: 17, weight: .semibold)
        case .subheadline: return Font(size: 15, weight: .regular)
        case .body: return Font(size: 17, weight: .regular)
        case .callout: return Font(size: 16, weight: .regular)
        case .footnote: return Font(size: 13, weight: .regular)
        case .caption: return Font(size: 12, weight: .regular)
        case .caption2: return Font(size: 11, weight: .regular)
        }
    }

    public static let extraLargeTitle2 = style(.extraLargeTitle2)
    public static let extraLargeTitle = style(.extraLargeTitle)
    public static let largeTitle = style(.largeTitle)
    public static let title = style(.title)
    public static let title2 = style(.title2)
    public static let title3 = style(.title3)
    public static let headline = style(.headline)
    public static let subheadline = style(.subheadline)
    public static let body = style(.body)
    public static let callout = style(.callout)
    public static let footnote = style(.footnote)
    public static let caption = style(.caption)
    public static let caption2 = style(.caption2)

    public func bold() -> Font { weight(.bold) }
    public func weight(_ w: Weight) -> Font {
        var f = self
        f.weight = w
        return f
    }
    public func italic() -> Font {
        var f = self
        f.isItalic = true
        return f
    }
    public func monospaced() -> Font {
        var f = self
        f.design = .monospaced
        return f
    }
    public func monospacedDigit() -> Font { self }

    /// Pango's font description, less its size.
    package var pango: String {
        var s = design == .monospaced ? "Monospace" : design == .serif ? "Serif" : "Sans"
        switch weight.value {
        case ..<250: s += " Light"
        case ..<350: s += " Light"
        case ..<450: break
        case ..<550: s += " Medium"
        case ..<650: s += " Semi-Bold"
        case ..<750: s += " Bold"
        default: s += " Heavy"
        }
        if isItalic { s += " Italic" }
        return s
    }
}
