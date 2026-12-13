// swift-tools-version:6.0
// The shared space's Swift SDK (DESIGN.md, "The split"): modules named SwiftUI, RealityKit,
// ARKit, Combine and simd with the part of each that a visionOS app in the Shared Space uses, written from
// Apple's public documentation, over the C libraries beside them. An app's sources that import
// SwiftUI and RealityKit build against these unchanged, on Linux, in the SDK container
// (Containerfile).
//
// Run build.sh first: it fetches the pinned stb_image and cgltf headers and builds lightusd,
// which CFTSpaceAsset compiles and links against (build/), and Jolt, which CFTSpacePhysics does.
import PackageDescription

let here = Context.packageDirectory
let lightusd = "\(here)/build/lightusd-build/src/next"
let lightusdLibs = [
    "tydra_next_build/libtydra_next.a", "tydra_next_build/liblightusd_asset_import.a", "liblightusd_obj_import.a",
    "tydra_next_build/liblightusd_tinyvdb.a", "liblightusd_next.a", "liblightusd_core_c.a",
].map { "\(lightusd)/\($0)" }

let package = Package(
    name: "FTSpaceSDK",
    products: [
        .library(name: "SwiftUI", targets: ["SwiftUI"]),
        .library(name: "RealityKit", targets: ["RealityKit"]),
        .library(name: "AVFAudio", targets: ["AVFAudio"]),
        .library(name: "ARKit", targets: ["ARKit", "QuartzCore"]),
        .library(name: "simd", targets: ["simd"]),
        .library(name: "Combine", targets: ["Combine"]),
    ],
    targets: [
        // the protocol (ftspace.h) and its generated shapes
        .target(name: "CFTSpace"),
        // models from files (ftspace_asset.h): USD through lightusd, glTF through cgltf
        .target(
            name: "CFTSpaceAsset", dependencies: ["CFTSpace"],
            cxxSettings: [
                .headerSearchPath("../../build/deps"), .headerSearchPath("../../build/lightusd/src"),
                .headerSearchPath("../../build/lightusd/src/external/tinyvdb"),
                .define("LIGHTUSD_ENABLE_THREAD"), .define("LIGHTUSD_NATIVE_HOST_SERVICES", to: "1"),
            ],
            linkerSettings: [
                // each through -Xlinker, or the Swift driver moves them out of the group
                .unsafeFlags((["--start-group"] + lightusdLibs + ["--end-group"]).flatMap { ["-Xlinker", $0] }),
                .linkedLibrary("dl"), .linkedLibrary("pthread"),
            ]),
        // 2D layers drawn with Cairo and Pango (ftspace_ui.h)
        .systemLibrary(name: "CPangoCairo", pkgConfig: "pangocairo"),
        .target(name: "CFTSpaceUI", dependencies: ["CFTSpace", "CPangoCairo"]),
        // rigid bodies through Jolt (ftspace_physics.h). Jolt stops a program built with other options
        // than its library's: these are its own (build/jolt-build/build.ninja)
        .target(
            name: "CFTSpacePhysics",
            cxxSettings: [.headerSearchPath("../../build/jolt"), .define("JPH_OBJECT_LAYER_BITS", to: "16")],
            linkerSettings: [.unsafeFlags(["-Xlinker", "\(here)/build/jolt-build/libJolt.a"]), .linkedLibrary("pthread")]),
        // vectors, matrices and quaternions, as Apple's simd module names them
        .target(name: "simd"),
        // the connection to framespace, ids, commits and events: shared by SwiftUI and RealityKit, not for apps
        .target(name: "FTSpaceRuntime", dependencies: ["CFTSpace", "simd"]),
        .target(name: "CFTSpaceAudio", linkerSettings: [.linkedLibrary("dl")]),
        .target(name: "AVFAudio", dependencies: ["CFTSpaceAudio", "FTSpaceRuntime"]),
        // model objects that say when they change (ObservableObject, @Published): that part of Combine
        .target(name: "Combine"),
        // Swift 6.3.2 aborts in PerformanceSILLinker importing the tuple rotation3DEffect
        // overload into a Swift 5 app. Keep release optimization within this module.
        .target(name: "SwiftUI", dependencies: ["FTSpaceRuntime", "CFTSpace", "CFTSpaceAsset", "CFTSpaceUI", "CPangoCairo", "simd", "Combine"],
                swiftSettings: [.unsafeFlags(["-disable-cmo"], .when(configuration: .release))]),
        // the hands and the headset, for apps that ask (RealityKit's hand anchors name its joints)
        .target(name: "ARKit", dependencies: ["SwiftUI", "FTSpaceRuntime", "simd", "Combine"]),
        .target(name: "QuartzCore"),
        .target(name: "RealityKit", dependencies: ["SwiftUI", "ARKit", "FTSpaceRuntime", "CFTSpace", "CFTSpaceAsset", "CFTSpacePhysics", "simd", "Combine"]),
        .testTarget(name: "FTSpaceSDKTests", dependencies: ["AVFAudio", "SwiftUI", "RealityKit", "ARKit", "QuartzCore", "simd", "Combine", "FTSpaceRuntime", "CFTSpace"]),
    ],
    swiftLanguageModes: [.v5],
    cxxLanguageStandard: .cxx17
)
