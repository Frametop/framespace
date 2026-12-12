# What open-source Vision Pro apps need (counted 2026-12-11)

`tools/port.py check` ([README.md](README.md)) over every Xcode project in 20 public repositories of visionOS apps and examples: 126 projects checked against the SDK with `--sources-only`. It's the order to add things to the SDK in: what the most apps need comes first.

- **20 of 126 passed a debug build with resources omitted.** This survey did not run the apps. Another 42 lack three things or fewer.
- **The first count's largest need is in**: SwiftUI's older way of keeping a model (`ObservableObject` in 27 apps, `@Published`, `@StateObject`, `@ObservedObject`, `@EnvironmentObject`). 16 apps built before it and 20 after: most of the 27 go on to stop at something below.
- **Now the most-needed**: where windows go and what hangs off them (`ToolbarItem`, `WindowPlacement` and `defaultWindowPlacement`, ornaments), text entry (`TextField`), and pictures and views from UIKit (`UIImage`, `UIViewRepresentable` and its `Context`).
- Sound (`AudioFileResource`, `Entity.playAudio`, `AVPlayer`), timers through Combine (`Timer.publish` with `onReceive`), and the room's shape (`MeshAnchor`, `PlaneAnchor`) follow.

## How to read it

- It counts apps, not uses: "Places" is how many lines in all.
- It's a floor. The compiler stops at the first thing it can't make sense of in each expression, so an app's list grows as the first things arrive. Count again after adding some.
- Two repositories are most of the projects (`satoshi0212/visionOS_30Days` with 40 and `radicalappdev/Step-Into-Example-Projects` with 52), both small examples of one feature each. Bigger apps need more of UIKit and AVFoundation than this shows.
- A member with no type before it (`.main`, `.zero`, `.white` and the like) is one the compiler couldn't place, mostly after another error on the same line. Those are left out of the table: `.bottomOrnament` (9), `.init` (8), `.main` (8), `.degrees` (8), `.zero` (8), `.common` (6), `.white` (6), `.bottom` (5), `.y` (5), `.clear` (4), `.enabled` (3), `.topBarLeading` (3), `.top` (3), `.now` (3), `.leftToRight` (3), `.periodic` (3), `.caption` (3), `.center` (3), `.colorMultiply` (3), `.default` (3), `.front` (3), `.gravityAligned` (3), `.increased` (3), `.japanese` (3), `.listRowSeparatorLeading` (3), `.roundedBorder` (3).
- A call listed by a name the SDK has (`Environment()`, `List()`) is one whose arguments it doesn't take: `report.json` has the compiler's words for each.
- It says what doesn't build, not what builds and does nothing ([../DESIGN.md](../DESIGN.md#the-swift-sdk)).

## Imports with no module on the Frame

| Module | Apps |
|---|---|
| `AVFoundation` | 8 |
| `AVKit` | 4 |
| `UIKit` | 4 |
| `GroupActivities` | 3 |
| `os` | 3 |
| `MapKit` | 3 |
| `WidgetKit` | 2 |
| `GameController` | 2 |
| `WebKit` | 2 |

One app each: `AVFAudio`, `MusicKit`, `PencilKit`, `BackgroundTasks`, `LightstreamerClient`, `RealityUI`, `CoreLocation`, `Speech`, `UniformTypeIdentifiers`, `Metal`, `MetalKit`, `MultipeerConnectivity`, `CoreTransferable`, `ConfettiSwiftUI`.

## Needed by three apps or more

| What | Kind | Apps | Places |
|---|---|---|---|
| `ToolbarItem` | name | 12 | 66 |
| `WindowPlacement` | name | 10 | 51 |
| `Context` | name | 10 | 20 |
| `Scene.defaultWindowPlacement` | member | 9 | 9 |
| `UIImage` | name | 8 | 28 |
| `TextField` | name | 8 | 16 |
| `Environment()` | call | 7 | 12 |
| `AudioFileResource` | name | 6 | 12 |
| `Timer.publish` | member | 6 | 7 |
| `AVPlayer` | name | 6 | 6 |
| `UIViewRepresentable` | name | 6 | 6 |
| `CACurrentMediaTime` | name | 5 | 9 |
| `GestureComponent` | name | 5 | 8 |
| `AVPlayerItem` | name | 5 | 7 |
| `ZStack.rotation3DLayout` | member | 5 | 5 |
| `buildExpression` | call | 5 | 5 |
| `spatialOverlay` | name | 5 | 5 |
| `LabeledContent` | name | 4 | 174 |
| `footer: {}` | call | 4 | 95 |
| `AVAudioSession` | name | 4 | 18 |
| `MeshAnchor.geometry` | member | 4 | 15 |
| `.environment()` | call | 4 | 10 |
| `PlaneAnchor.geometry` | member | 4 | 10 |
| `List()` | call | 4 | 8 |
| `Entity.playAudio` | member | 4 | 6 |
| `NSObject` | name | 4 | 5 |
| `GeometrySource` | name | 4 | 4 |
| `Scene.volumeWorldAlignment` | member | 4 | 4 |
| `UIViewControllerRepresentable` | name | 4 | 4 |
| `.init()` | call | 3 | 48 |
| `String()` | call | 3 | 40 |
| `@AppStorage` | attribute | 3 | 36 |
| `UIDevice` | name | 3 | 28 |
| `AVPlayerViewController` | name | 3 | 17 |
| `DispatchQueue` | name | 3 | 14 |
| `UIApplication` | name | 3 | 11 |
| `List.navigationBarTitle` | member | 3 | 8 |
| `MapCameraPosition` | name | 3 | 7 |
| `init(_:)` | call | 3 | 7 |
| `ARKit.MeshAnchor.Geometry` | member | 3 | 6 |
| `AVAudioPlayer` | name | 3 | 6 |
| `GroupActivityMetadata` | name | 3 | 6 |
| `GroupSession` | name | 3 | 6 |
| `Label.badge` | member | 3 | 6 |
| `Logger` | name | 3 | 6 |
| `UnevenRoundedRectangle` | name | 3 | 6 |
| `ParticleEmitterComponent` | name | 3 | 5 |
| `UIFont` | name | 3 | 5 |
| `UIPasteboard` | name | 3 | 5 |
| `init()` | call | 3 | 5 |
| `.progressive()` | call | 3 | 4 |
| `CLLocationCoordinate2D` | name | 3 | 4 |
| `EnvironmentValues.layoutDirection` | member | 3 | 4 |
| `PresentationComponent` | name | 3 | 4 |
| `TimelineView` | name | 3 | 4 |
| `URL` | name | 3 | 4 |
| `GroupActivity` | name | 3 | 3 |
| `GroupActivity.activate` | member | 3 | 3 |
| `GroupActivity.sessions` | member | 3 | 3 |
| `Map` | name | 3 | 3 |
| `ScrollView.navigationBarTitle` | member | 3 | 3 |
| `Section.headerProminence` | member | 3 | 3 |
| `String.aboutAppIcon` | member | 3 | 3 |
| `UIGraphicsEndImageContext` | name | 3 | 3 |
| `UIGraphicsGetImageFromCurrentImageContext` | name | 3 | 3 |
| `View.navigationBarTitle` | member | 3 | 3 |
| `View.onReceive` | member | 3 | 3 |
| `View.symbolRenderingMode` | member | 3 | 3 |
| `ViewAttachmentComponent` | name | 3 | 3 |
| `simd_quaternion()` | call | 3 | 3 |
| `simd_sign` | name | 3 | 3 |

497 more things are needed by one or two apps. To see them all, run the count again (below).

## The apps

Each at the commit that was its newest on 2026-12-11. Nothing of theirs is kept here.

| Repository | Commit |
|---|---|
| `amosgyamfi/OpenvisionOS` | `547b687f42c6` |
| `augmenos/AugmenosCode` | `740a1e67517c` |
| `daniloc/MyFirstECS` | `d3aa286b931d` |
| `dilmerv/VisionOSInspiration4` | `3e50a8d96a3b` |
| `FlipByBlink/HandsRuler` | `c0e4042d2703` |
| `FlipByBlink/PersonaChess` | `d93ece4236f8` |
| `FlipByBlink/SpatialClock` | `1f75a66c210d` |
| `iOmega8561/SimpleSpace` | `33bb3b27830a` |
| `IvanCampos/visionOS-examples` | `16ecfd45e65e` |
| `Jaennaet/pISSStream` | `11f73f186d1d` |
| `osV22/Spatial-Vacuum` | `dae38e8192d4` |
| `radicalappdev/Step-Into-Example-Projects` | `9c9583cd7474` |
| `satoshi0212/visionOS_30Days` | `b3d2cfb280aa` |
| `shu223/visionOS-Sampler` | `37fd829fa954` |
| `Sigil-Wen/VisionCraft` | `890974e35a0f` |
| `SimformSolutionsPvtLtd/SSBubblePop-VisionOS` | `d6014cd22a6f` |
| `vinothvino42/MusicPlayerUI-VisionOS` | `8d25a5c5e6aa` |
| `Volorf/Dicer-VisionOS` | `3ebb281e712c` |
| `XRealityZone/what-vision-os-can-do` | `eff7f9371de2` |
| `zhrispineda/Settings-visionOS` | `d3d5ca480271` |

## Counting again

```
n=0; find APPS -name "*.xcodeproj" | sort | while read -r p; do n=$((n+1))
  tools/port.py check "$p" "build/port/count/$n" --sources-only --scratch build/port/.scratch < /dev/null
done
tools/port.py count build/port/count/*/report.json
```

It took about 7 minutes on the Frame at four cores.
