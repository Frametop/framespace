// swift-tools-version:6.0
// Blocks: a table of blocks to push, pick up and throw with your hands. Its sources are a visionOS
// app's, unchanged: in Xcode they build for Apple Vision Pro, and here they build against the
// shared space's SDK (sdk) for the Frame. Its hands are the kit's (kit), which builds for both
// too. See samples/README.md.
import PackageDescription

let package = Package(
    name: "Blocks",
    dependencies: [.package(path: "../../sdk"), .package(path: "../../kit")],
    targets: [
        .executableTarget(
            name: "Blocks",
            dependencies: [
                .product(name: "SwiftUI", package: "sdk"), .product(name: "RealityKit", package: "sdk"),
                .product(name: "FrameSpaceHands", package: "kit"),
            ],
            path: "Sources",
            // the Swift runtime goes beside the app, in lib/ (samples/bundle.sh)
            linkerSettings: [.unsafeFlags(["-Xlinker", "-rpath", "-Xlinker", "$ORIGIN/lib"])]),
    ],
    swiftLanguageModes: [.v5]
)
