// The events a screen reader sends an entity. There's none on the Frame: they never come.
import SwiftUI

public enum AccessibilityEvents {
    public struct Activate: Event { public let entity: Entity }
    public struct Increment: Event { public let entity: Entity }
    public struct Decrement: Event { public let entity: Entity }
    public struct CustomAction: Event {
        public let entity: Entity
        public let key: LocalizedStringResource
    }
}
