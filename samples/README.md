# Sample apps (`space/samples/`)

visionOS apps for the shared space ([../runtime/README.md](../runtime/README.md)). Their sources use only Apple's public SwiftUI, RealityKit and AVFAudio APIs, with no `#if os(Linux)` and nothing from Frametop, so the same files go in a visionOS app target in Xcode. Blocks also uses FrameSpace's kit for its hands ([../kit/README.md](../kit/README.md)), a package that is itself Apple's API only and goes in Xcode beside it. [Hello World](HelloWorld/README.md) is Apple's own sample, the most complete thing here to try; six are Frametop's. Dicer comes from a separate visionOS project. Here each is a Swift package that builds them against the shared space's SDK ([../sdk/Package.swift](../sdk/Package.swift)) in the SDK container. Frametop's six haven't been built with Xcode yet: the claim rests on the API they call.

| App | What it shows | What it uses |
|---|---|---|
| [FishSlop AR](FishSlopAR/) | A garden lake with nine fish. Flick the rod, steer with your wrist and wind the side crank. | Mixed immersive space, hand grasps, controller poses, procedural meshes, stereo music and effects, and a SwiftUI tackle shop |
| [Dicer](https://github.com/Volorf/Dicer-VisionOS/tree/3ebb281e712c3191310628b96e55b008b9b31ab9) | Press and release the button to roll a die in a volume. | Seven bundled USDC models, zero-distance drag, animated 3D rotation and front padding |
| [Hello World](HelloWorld/README.md) | Apple's sample: a window with three parts, a globe in a volume, the Earth and what orbits it in the room. | Navigation, pickers, `Model3D`, Reality Composer Pro's packages, custom components and systems, `ImmersiveSpace` |
| [Shapes](Shapes/) | A window with a button that opens a volume: a shelf with a box, a ball and a cone. A tap changes the ball's colour, a drag moves the cone. | `WindowGroup` (one plain, one `.volumetric`), `openWindow`, `RealityView`, generated meshes, `SimpleMaterial`, `SpatialTapGesture` and `DragGesture` targeted to entities, hover |
| [Viewer](Viewer/) | A lantern from the app's own USDZ, in a window as a `Model3D` and in a volume as entities. It circles, and a tap puts its light out. | `Model3D`, `Entity(named:)` from the bundle, `OrbitAnimation`, `UnlitMaterial`, collision shapes from a model, `TapGesture`, state driving `RealityView`'s `update` |
| [Orbits](Orbits/) | A sun with planets in a volume. A SwiftUI panel above adds planets; a tap on one shows its name over it. | A custom `Component` and `System` (`registerComponent`, `registerSystem`, `EntityQuery`), `RealityView` attachments, a SwiftUI button and text in the room |
| [TouchBoard](TouchBoard/) | Ten keys, five for each hand, and buttons from 24 to 84 mm: which are down, the most at once, and how often each was pressed. | A `ButtonStyle` that shows `isPressed`, `onChange`, `ForEach` |
| [Blocks](Blocks/) | A table of blocks in the room: push them with your hands, take one between your thumb and a finger (or pinch it), let go to throw it. | `ImmersiveSpace`, the kit's `PlayHands` (`AnchorEntity` on a hand's joints) with `SpatialTrackingSession`, physics bodies and `CollisionEvents`, `DragGesture` with `handActivationBehavior(.pinch)` |

`Viewer/make-model.py` writes `Viewer/Sources/Lantern.usdz` (it's committed; run it again after changing the model).

## Dicer

Run [Dicer/build.sh](Dicer/build.sh) from this directory as `./Dicer/build.sh`. It checks the SHA-256 of the pinned MIT project, regenerates the Swift package with the importer and bundles the release with its license and upstream revision. The importer removes previews. There are no manual Swift changes. Run `python3 tests/test_space_dicer.py` from the repository root after building the server. The SDK approximates the spring on spatial content. The flat button changes color but does not scale.

## Opening one in the headset

On the Frame with SteamVR on, once it's bundled (below) and framespace is built (`runtime/build.sh`):

```
samples/run.sh HelloWorld          # opens it, starting framespace if it isn't up
samples/run.sh HelloWorld close
samples/run.sh HelloWorld menu     # add a desktop and SteamVR shortcut if the sample has a menu.desktop
```

It opens on the installed runtime's server when that speaks this checkout's protocol, so the sample shares one space with the menu's apps: their things hide each other properly, and the hands go behind both. Otherwise, or with `FRAMESPACE_OWN=1`, it starts this checkout's own server. `samples/runtime.sh` prints which, and why.

## Building and running one

In the SDK container (build it once: [../runtime/README.md](../runtime/README.md#building-apps)), from the app's folder:

```
cd samples/Shapes && ../../scripts/in-sdk.sh swift build
```

The program connects to framespace's apps' socket, `@framespace_app`, or the one `$FRAMESPACE_SOCKET` names.

```
samples/bundle.sh samples/Shapes && samples/Shapes/.build/bundle/Shapes
```

With no headset, `framespace --headless OUT.png --apps NAME` is a shared space to run it against, and its `point` command presses on what the app shows (../runtime/README.md, "Commands"). The app ends when its last window or volume closes, as on visionOS.

## A folder to hand round

```
samples/bundle.sh samples/Viewer [OUT]
```

`bundle.sh` builds the app for release and puts it in a folder (`PACKAGE/.build/bundle` unless `OUT` says otherwise): the program, its bundled files, and in `lib/` the Swift runtime it links (about 90 MB, most of it ICU). The complete folder runs directly on SteamOS on the Frame.

## Your own app

`tools/port.py` does this from an Xcode project ([../tools/README.md](../tools/README.md)). By hand: copy a sample's `Package.swift`, change the names, and put your visionOS app's Swift files in `Sources/`. What the SDK has of SwiftUI and RealityKit, and what it leaves out, is in [../DESIGN.md](../DESIGN.md#stages): a call it doesn't have fails to build, and says which.
