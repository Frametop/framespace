// The one part of QuartzCore that apps with hand tracking use: the clock ARKit's timestamps and
// the frames' times are on.
import Dispatch

/// Seconds since the machine started, as ARKit's timestamps count them.
public func CACurrentMediaTime() -> Double { Double(DispatchTime.now().uptimeNanoseconds) / 1e9 }
