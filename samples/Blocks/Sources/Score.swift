import Observation

/// What's happened on the table.
@MainActor @Observable final class Score {
    var pushed = 0
    var bumps = 0
    var thrown = 0
    /// Counts the times the blocks are stacked again.
    var stacking = 0
    var handsAllowed = true

    func stackAgain() {
        (pushed, bumps, thrown) = (0, 0, 0)
        stacking += 1
    }
}
