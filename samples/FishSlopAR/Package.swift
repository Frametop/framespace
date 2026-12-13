// swift-tools-version:6.0
import PackageDescription

let package = Package(
    name: "FishSlopAR",
    dependencies: [.package(path: "../../sdk"), .package(path: "../../kit")],
    targets: [
        .target(name: "Fishery", path: "Core"),
        .executableTarget(
            name: "FishSlopAR",
            dependencies: [
                "Fishery", .product(name: "FrameSpaceHands", package: "kit"),
                .product(name: "AVFAudio", package: "sdk"),
                .product(name: "SwiftUI", package: "sdk"),
                .product(name: "RealityKit", package: "sdk"),
            ],
            path: "Sources", resources: [.copy("Audio")],
            linkerSettings: [.unsafeFlags(["-Xlinker", "-rpath", "-Xlinker", "$ORIGIN/lib"])]),
        .testTarget(name: "FisheryTests", dependencies: ["Fishery"], path: "Tests"),
    ],
    swiftLanguageModes: [.v5]
)
