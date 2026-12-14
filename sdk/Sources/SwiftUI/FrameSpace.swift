// What only FrameSpace has, and Apple's SwiftUI doesn't: an app that builds for Apple Vision Pro as
// well puts its uses in `#if os(Linux)`.
import FTSpaceRuntime

public enum FrameSpace {
    /// Whether the wearer's drawn hands stop at this app's solid things, a fingertip resting on a
    /// block and a fist wrapping a handle, or go through them as tracked. On by default; set it at
    /// any time, before or after the first scene opens. Only the drawn hands change: taps, drags
    /// and ARKit's hand anchors go by the tracked hand either way. The wearer can turn it off for
    /// every app (Frametop Settings), and then it does nothing.
    @MainActor public static var handsStopAtThings: Bool {
        get { Space.shared.handsStop }
        set { Space.shared.handsStop = newValue }
    }
}
