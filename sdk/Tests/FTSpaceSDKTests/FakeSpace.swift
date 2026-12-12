// A stand-in for framespace: the other end of a socket pair the SDK adopts. It welcomes the app,
// reads what the app sends (the struct after each ft_head, ftspace_proto.h), and sends it events.
import CFTSpace
import Foundation
@testable import FTSpaceRuntime
#if canImport(Glibc)
import Glibc
#endif

struct Message {
    let type: UInt32
    let body: [UInt8]

    func read<T>(_: T.Type) -> T {
        precondition(body.count >= MemoryLayout<T>.size, "a \(T.self) is \(MemoryLayout<T>.size) bytes, this message \(body.count)")
        return body.withUnsafeBytes { $0.loadUnaligned(as: T.self) }
    }
    func `is`(_ t: ft_type) -> Bool { type == t.rawValue }
}

/// A C char array (a tuple) as a String.
func text<T>(_ tuple: T) -> String {
    withUnsafeBytes(of: tuple) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
}

/// A C float array (a tuple) as an Array.
func floats<T>(_ tuple: T) -> [Float] {
    withUnsafeBytes(of: tuple) { Array($0.bindMemory(to: Float.self)) }
}

@MainActor final class FakeSpace {
    private let fd: Int32

    /// Connects the SDK's Space to a new fake, as `app`.
    init(app: String = "Test", capabilities: UInt16 = 0) {
        var fds: [Int32] = [0, 0]
        precondition(socketpair(AF_UNIX, Int32(SOCK_SEQPACKET.rawValue) | Int32(SOCK_CLOEXEC.rawValue), 0, &fds) == 0)
        fd = fds[0]
        // the welcome waits in the socket for fts_adopt, which reads it before returning
        send(FT_EV_WELCOME, ft_ev_welcome(version: UInt32(FT_PROTO_VERSION)), capabilities: capabilities)
        precondition(Space.shared.adopt(fd: fds[1], app: app), "the SDK didn't take the welcome")
    }

    deinit { close(fd) }

    /// Hangs up, as framespace does when it ends.
    func hangUp() { shutdown(fd, Int32(SHUT_RDWR)) }

    func send<T>(_ type: ft_type, _ body: T, capabilities: UInt16 = 0) {
        var head = ft_head(type: UInt16(type.rawValue), pad: capabilities, size: UInt32(MemoryLayout<T>.size))
        var body = body
        var packet = [UInt8](withUnsafeBytes(of: &head) { Array($0) })
        packet += withUnsafeBytes(of: &body) { Array($0) }
        precondition(Glibc.send(fd, packet, packet.count, Int32(MSG_NOSIGNAL)) == packet.count)
    }

    /// Everything the app has sent and not yet read. Meshes' and textures' memfds are dropped.
    func take() -> [Message] {
        var out: [Message] = []
        var buf = [UInt8](repeating: 0, count: Int(FT_MAX_PACKET))
        while true {
            let n = recv(fd, &buf, buf.count, Int32(MSG_DONTWAIT))
            if n <= 0 { return out }
            let head = buf.withUnsafeBytes { $0.loadUnaligned(as: ft_head.self) }
            let start = MemoryLayout<ft_head>.size
            out.append(Message(type: UInt32(head.type), body: Array(buf[start..<n])))
        }
    }
}

/// Runs the main queue (where the SDK's commits, reads and Tasks go) until `done` or a second.
@MainActor func spin(until done: () -> Bool) {
    let end = Date().addingTimeInterval(1)
    while !done() && Date() < end { RunLoop.main.run(until: Date().addingTimeInterval(0.01)) }
}
