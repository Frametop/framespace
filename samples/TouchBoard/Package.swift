// swift-tools-version:6.0
// TouchBoard: a key for every finger, and buttons of every size, to see what fingers press. Its sources are a visionOS
// app's, unchanged: in Xcode they build for Apple Vision Pro, and here they build against the
// shared space's SDK (space/sdk) for the Frame. See space/samples/README.md.
import PackageDescription

let package = Package(
    name: "TouchBoard",
    dependencies: [.package(path: "../../sdk")],
    targets: [
        .executableTarget(
            name: "TouchBoard",
            dependencies: [.product(name: "SwiftUI", package: "sdk"), .product(name: "RealityKit", package: "sdk")],
            path: "Sources",
            // the Swift runtime goes beside the app, in lib/ (space/samples/bundle.sh)
            linkerSettings: [.unsafeFlags(["-Xlinker", "-rpath", "-Xlinker", "$ORIGIN/lib"])]),
    ],
    swiftLanguageModes: [.v5]
)
