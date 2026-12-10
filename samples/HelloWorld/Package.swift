// swift-tools-version:6.0
// Apple's "Hello World" for visionOS, built unchanged on the shared space's SDK (README.md).
// fetch.sh gets its sources first.
import PackageDescription

let sdk: [Target.Dependency] = [.product(name: "SwiftUI", package: "sdk"), .product(name: "RealityKit", package: "sdk")]

let package = Package(
    name: "HelloWorld",
    dependencies: [.package(path: "../../sdk")],
    targets: [
        .target(
            name: "WorldAssets", dependencies: sdk, path: "Apple/WorldAssets",
            resources: [.copy("WorldAssets.rkassets")]),
        .executableTarget(
            name: "HelloWorld", dependencies: ["WorldAssets"] + sdk, path: "Apple/World",
            exclude: ["Preview Content", "Info.plist"],
            resources: [.copy("Resources/Assets.xcassets"), .copy("Resources/Sunlight.skybox")],
            // Swift 6.3.2's optimiser stops on an assertion in this pass, on WorldApp.init
            swiftSettings: [.unsafeFlags(["-Xllvm", "-sil-disable-pass=existential-specializer"])],
            linkerSettings: [.unsafeFlags(["-Xlinker", "-rpath", "-Xlinker", "$ORIGIN/lib"])]),
    ],
    swiftLanguageModes: [.v5]
)
