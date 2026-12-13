import Foundation
import XCTest
@testable import AVFAudio

final class AudioTests: XCTestCase {
    private func voice(_ samples: [Int16], channels: Int = 1, rate: Int = 48000) -> Voice {
        let v = Voice(samples.withUnsafeBytes { Data($0) }, rate: rate, channels: channels)
        v.playing = true
        return v
    }

    func testEffectPansOverStereoMusicAndEnds() {
        let music = voice([20, -40, 40, -20], channels: 2)
        music.volume = 0.5
        music.remaining = -1
        let effect = voice([100, 50])
        effect.pan = -1
        var buffer = [Float](repeating: 0, count: 8)
        music.mix(into: &buffer)
        effect.mix(into: &buffer)
        XCTAssertEqual(buffer, [110, -20, 70, -10, 10, -20, 20, -10])
        XCTAssertFalse(effect.playing)
        XCTAssertTrue(music.playing)
    }

    func testFractionalLoopCrossesBlockWithoutSilence() {
        let v = voice([10, 30], rate: 24000)
        v.remaining = 1
        v.pan = 1
        var first = [Float](repeating: 0, count: 6)
        var second = [Float](repeating: 0, count: 12)
        v.mix(into: &first)
        v.mix(into: &second)
        XCTAssertEqual(first, [0, 10, 0, 20, 0, 30])
        XCTAssertEqual(second, [0, 20, 0, 10, 0, 20, 0, 30, 0, 30, 0, 0])
        XCTAssertFalse(v.playing)
    }

    func testCannotPlayMissingFile() {
        XCTAssertThrowsError(try AVAudioPlayer(contentsOf: URL(fileURLWithPath: "/missing/song.flac")))
    }
}
