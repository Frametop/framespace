// swift-tools-version:6.0
// FrameSpace's kit: what apps that play with hands would each write again, written once. Its
// sources call Apple's public RealityKit API and nothing else, so they build for Apple Vision Pro
// against Apple's RealityKit as they are, and for the Frame against FrameSpace's SDK (sdk). An
// app that uses it runs on both. See README.md.
import PackageDescription

// On the Frame the SDK is where RealityKit comes from; on Apple's platforms it's the system's.
#if os(Linux)
let sdk: [Package.Dependency] = [.package(path: "../sdk")]
let realityKit: [Target.Dependency] = [.product(name: "RealityKit", package: "sdk")]
#else
let sdk: [Package.Dependency] = []
let realityKit: [Target.Dependency] = []
#endif

let package = Package(
    name: "FrameSpaceKit",
    platforms: [.visionOS(.v2)],
    products: [
        .library(name: "FrameSpaceHands", targets: ["FrameSpaceHands"]),
    ],
    dependencies: sdk,
    targets: [
        // hands that things meet, and that pick them up
        .target(name: "FrameSpaceHands", dependencies: realityKit),
        .testTarget(name: "FrameSpaceHandsTests", dependencies: ["FrameSpaceHands"]),
    ],
    swiftLanguageModes: [.v5]
)
