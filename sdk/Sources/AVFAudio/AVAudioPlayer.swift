// File playback from Apple's public AVAudioPlayer API. Short sounds and
// music are decoded once. Players share one stereo stream per process.
import Foundation
import FTSpaceRuntime
import CFTSpaceAudio

public final class AVAudioPlayer {
    private let voice: Voice
    private let mixer = Mixer.shared

    public init(contentsOf url: URL) throws {
        var rate: Int32 = 0, channels: Int32 = 0, frames: Int32 = 0
        guard url.isFileURL, let pcm = fta_read(url.path, &rate, &channels, &frames) else {
            throw CocoaError(.fileReadCorruptFile, userInfo: [NSURLErrorKey: url])
        }
        let samples = Data(bytesNoCopy: pcm, count: Int(frames) * Int(channels) * 2, deallocator: .free)
        voice = Voice(samples, rate: Int(rate), channels: Int(channels))
    }

    deinit { stop() }

    public var volume: Float {
        get { mixer.lock.withLock { voice.volume } }
        set { mixer.lock.withLock { voice.volume = min(1, max(0, newValue)) } }
    }
    public var pan: Float {
        get { mixer.lock.withLock { voice.pan } }
        set { mixer.lock.withLock { voice.pan = min(1, max(-1, newValue)) } }
    }
    public var numberOfLoops: Int {
        get { mixer.lock.withLock { voice.loops } }
        set { mixer.lock.withLock { voice.loops = newValue } }
    }
    public var isPlaying: Bool { mixer.lock.withLock { voice.playing } }
    public var duration: TimeInterval { Double(voice.frames) / voice.rate }
    public var currentTime: TimeInterval {
        get { mixer.lock.withLock { voice.position / voice.rate } }
        set { mixer.lock.withLock { voice.position = min(duration, max(0, newValue)) * voice.rate } }
    }

    @discardableResult public func play() -> Bool {
        mixer.start(voice)
        return true
    }
    public func pause() { mixer.stop(voice) }
    public func stop() { mixer.stop(voice) }
}

final class Voice {
    let samples: Data
    let rate: Double
    let channels: Int
    let frames: Int
    var playing = false
    var position = 0.0
    var volume: Float = 1
    var pan: Float = 0
    var loops = 0, remaining = 0

    init(_ samples: Data, rate: Int, channels: Int) {
        self.samples = samples
        self.rate = Double(rate)
        self.channels = channels
        frames = samples.count / (2 * channels)
    }

    // Linearly interpolate into the shared 48 kHz output. Carry the fractional
    // cursor through a loop, including one that ends in the middle of a block.
    func mix(into buffer: inout [Float]) {
        let count = buffer.count
        let left = volume * min(1, 1 - pan), right = volume * min(1, 1 + pan)
        let fCount = frames, ch = channels
        let ch1 = ch - 1
        samples.withUnsafeBytes { bytes in
            guard let pcm = bytes.bindMemory(to: Int16.self).baseAddress else { return }
            buffer.withUnsafeMutableBufferPointer { outBuf in
                guard let dst = outBuf.baseAddress else { return }
                let step = rate / Double(Mixer.rate)
                // Fast path: 1:1 48 kHz or exact 2:1 24 kHz -> 48 kHz on integer/half-step cursor.
                if step == 1.0 && position == floor(position) {
                    var idx = Int(position)
                    var k = 0
                    while k < count {
                        if idx >= fCount {
                            if remaining == 0 { playing = false; position = 0; return }
                            if remaining > 0 { remaining -= 1 }
                            idx -= fCount
                        }
                        let off = idx * ch
                        dst[k] += Float(pcm[off]) * left
                        dst[k + 1] += Float(pcm[off + ch1]) * right
                        idx += 1
                        k += 2
                    }
                    position = Double(idx)
                    return
                }
                var pos = position
                let dFrames = Double(fCount)
                var k = 0
                while k < count {
                    if pos >= dFrames {
                        if remaining == 0 { playing = false; position = 0; return }
                        if remaining > 0 { remaining -= 1 }
                        pos -= dFrames
                    }
                    let index = Int(pos)
                    let next = index + 1 < fCount ? index + 1 : (remaining == 0 ? index : 0)
                    let fraction = Float(pos - Double(index))
                    let offA = index * ch, offB = next * ch
                    let a0 = Float(pcm[offA]), b0 = Float(pcm[offB])
                    dst[k] += (a0 + (b0 - a0) * fraction) * left
                    if ch1 == 0 {
                        dst[k + 1] += (a0 + (b0 - a0) * fraction) * right
                    } else {
                        let a1 = Float(pcm[offA + ch1]), b1 = Float(pcm[offB + ch1])
                        dst[k + 1] += (a1 + (b1 - a1) * fraction) * right
                    }
                    pos += step
                    k += 2
                }
                position = pos
            }
        }
    }
}

final class Mixer {
    static let rate = 48000
    static let shared = Mixer()
    let lock = NSLock()
    private var voices: [Voice] = []
    private var running = false
    private var active = false
    private let queue = DispatchQueue(label: "FrameSpace.audio", qos: .userInitiated)

    private init() {
        DispatchQueue.main.async {
            Space.shared.audioActivityChanged = { self.setActive($0) }
            self.setActive(Space.shared.active)
        }
    }

    private func setActive(_ value: Bool) {
        lock.withLock {
            active = value
            wake()
        }
    }

    func start(_ voice: Voice) {
        lock.withLock {
            guard !voice.playing else { return }
            voice.playing = true
            voice.remaining = voice.loops
            voices.append(voice)
            wake()
        }
    }

    func stop(_ voice: Voice) {
        lock.withLock {
            voice.playing = false
            voices.removeAll { $0 === voice }
        }
    }

    private func wake() {
        guard active, !voices.isEmpty, !running else { return }
        running = true
        queue.async { self.run() }
    }

    // Never hold the lock across blocking audio I/O. On exclusive VR close
    // the stream, leaving the playback positions intact for resume.
    private func run() {
        let name = ProcessInfo.processInfo.processName
        var stream: OpaquePointer?
        var buffer = [Float](repeating: 0, count: Self.rate * 12 / 1000 * 2)
        var output = [Int16](repeating: 0, count: buffer.count)
        defer { if let stream { fta_close(stream) } }
        while true {
            lock.lock()
            guard active && !voices.isEmpty else {
                running = false
                lock.unlock()
                return
            }
            lock.unlock()
            if stream == nil {
                stream = fta_open(name, Int32(Self.rate))
                if stream == nil {
                    // No server yet. Keep music queued, drop stale effects.
                    lock.withLock {
                        voices.removeAll {
                            if $0.loops < 0 { return false }
                            $0.playing = false
                            return true
                        }
                    }
                    Thread.sleep(forTimeInterval: 1)
                    continue
                }
            }
            buffer.withUnsafeMutableBufferPointer { $0.update(repeating: 0) }
            lock.withLock {
                guard active else { return }
                for voice in voices { voice.mix(into: &buffer) }
                voices.removeAll { !$0.playing }
            }
            buffer.withUnsafeBufferPointer { src in
                output.withUnsafeMutableBufferPointer { dst in
                    guard let s = src.baseAddress, let d = dst.baseAddress else { return }
                    for i in 0..<src.count {
                        let v = s[i]
                        d[i] = v >= 32767 ? 32767 : (v <= -32768 ? -32768 : Int16(v))
                    }
                }
            }
            if fta_write(stream, &output, Int32(output.count / 2)) < 0 {
                fta_close(stream)
                stream = nil
            }
        }
    }
}
