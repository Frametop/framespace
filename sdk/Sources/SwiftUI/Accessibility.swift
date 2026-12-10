// Accessibility: the Frame has no screen reader for the shared space yet, so all of this is
// accepted and changes nothing.

/// Text an app shows or says, by its key.
public struct LocalizedStringResource: Hashable, Sendable, ExpressibleByStringInterpolation {
    public let key: String
    public var defaultValue: String { key }
    public init(stringLiteral value: String) { key = value }
    public init(_ key: String) { self.key = key }
}

@propertyWrapper public struct AccessibilityFocusState<Value: Hashable> {
    private final class Box { var value: Value; init(_ v: Value) { value = v } }
    private let box: Box
    public init() where Value == Bool { box = Box(false) }
    public var wrappedValue: Value {
        get { box.value }
        nonmutating set { box.value = newValue }
    }
    public var projectedValue: Binding {
        Binding(get: { box.value }, set: { box.value = $0 })
    }
    public struct Binding {
        let get: () -> Value
        let set: (Value) -> Void
    }
}

public enum AccessibilityNotification {
    public struct Announcement {
        public init(_ text: String) {}
        public init(_ text: AttributedString) {}
        public func post() {}
    }
}

/// How urgently an announcement is said.
public enum AccessibilitySpeechAnnouncementPriority: Sendable { case low, `default`, high }

extension AttributedString {
    public var accessibilitySpeechAnnouncementPriority: AccessibilitySpeechAnnouncementPriority? {
        get { nil }
        set {}
    }
}

public struct AccessibilityTraits: OptionSet, Sendable {
    public let rawValue: Int
    public init(rawValue: Int) { self.rawValue = rawValue }
    public static let isButton = AccessibilityTraits(rawValue: 1), isHeader = AccessibilityTraits(rawValue: 2), isSelected = AccessibilityTraits(rawValue: 4)
    public static let isImage = AccessibilityTraits(rawValue: 8), isStaticText = AccessibilityTraits(rawValue: 16), isLink = AccessibilityTraits(rawValue: 32)
}
public enum AccessibilityChildBehavior: Sendable { case ignore, contain, combine }

extension EnvironmentValues {
    public var accessibilityReduceMotion: Bool { false }
}

extension View {
    public func accessibilityLabel(_ label: Text) -> some View { self }
    public func accessibilityLabel(_ label: LocalizedStringKey) -> some View { self }
    public func accessibilityLabel<S: StringProtocol>(_ label: S) -> some View { self }
    public func accessibilityHint(_ hint: LocalizedStringKey) -> some View { self }
    public func accessibilityValue(_ value: LocalizedStringKey) -> some View { self }
    public func accessibilityHidden(_ hidden: Bool) -> some View { self }
    public func accessibility(hidden: Bool) -> some View { self }
    public func accessibilityAddTraits(_ traits: AccessibilityTraits) -> some View { self }
    public func accessibilityRemoveTraits(_ traits: AccessibilityTraits) -> some View { self }
    public func accessibilityElement(children: AccessibilityChildBehavior = .ignore) -> some View { self }
    public func accessibilitySortPriority(_ priority: Double) -> some View { self }
    public func accessibilityFocused(_ focused: AccessibilityFocusState<Bool>.Binding) -> some View { self }
    public func help(_ text: LocalizedStringKey) -> some View { self }
    public func help<S: StringProtocol>(_ text: S) -> some View { self }
}
