// swift-tools-version:6.0
// Viewer: a model from the app's bundle, as a Model3D in a window and as entities in a volume.
// Its sources are a visionOS app's, unchanged (space/samples/README.md). make-model.py writes
// the model, Sources/Lantern.usdz.
import PackageDescription

let package = Package(
    name: "Viewer",
    dependencies: [.package(path: "../../sdk")],
    targets: [
        .executableTarget(
            name: "Viewer",
            dependencies: [.product(name: "SwiftUI", package: "sdk"), .product(name: "RealityKit", package: "sdk")],
            path: "Sources",
            resources: [.copy("Lantern.usdz")],
            linkerSettings: [.unsafeFlags(["-Xlinker", "-rpath", "-Xlinker", "$ORIGIN/lib"])]),
    ],
    swiftLanguageModes: [.v5]
)
