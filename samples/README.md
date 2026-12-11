# Sample apps (`space/samples/`)

visionOS apps for the shared space ([../README.md](../README.md)). Their sources use only Apple's public SwiftUI and RealityKit API, with no `#if os(Linux)` and nothing from Frametop, so the same files go in a visionOS app target in Xcode. [Hello World](HelloWorld/README.md) is Apple's own sample, the most complete thing here to try; the other five are Frametop's. Here each is a Swift package that builds them against the shared space's SDK ([../sdk/Package.swift](../sdk/Package.swift)) in the SDK container. Frametop's five haven't been built with Xcode yet: the claim rests on the API they call.

| App | What it shows | What it uses |
|---|---|---|
| [Hello World](HelloWorld/README.md) | Apple's sample: a window with three parts, a globe in a volume, the Earth and what orbits it in the room. | Navigation, pickers, `Model3D`, Reality Composer Pro's packages, custom components and systems, `ImmersiveSpace` |
| [Shapes](Shapes/) | A window with a button that opens a volume: a shelf with a box, a ball and a cone. A tap changes the ball's colour, a drag moves the cone. | `WindowGroup` (one plain, one `.volumetric`), `openWindow`, `RealityView`, generated meshes, `SimpleMaterial`, `SpatialTapGesture` and `DragGesture` targeted to entities, hover |
| [Viewer](Viewer/) | A lantern from the app's own USDZ, in a window as a `Model3D` and in a volume as entities. It circles, and a tap puts its light out. | `Model3D`, `Entity(named:)` from the bundle, `OrbitAnimation`, `UnlitMaterial`, collision shapes from a model, `TapGesture`, state driving `RealityView`'s `update` |
| [Orbits](Orbits/) | A sun with planets in a volume. A SwiftUI panel above adds planets; a tap on one shows its name over it. | A custom `Component` and `System` (`registerComponent`, `registerSystem`, `EntityQuery`), `RealityView` attachments, a SwiftUI button and text in the room |
| [TouchBoard](TouchBoard/) | Ten keys, five for each hand, and buttons from 24 to 84 mm: which are down, the most at once, and how often each was pressed. | A `ButtonStyle` that shows `isPressed`, `onChange`, `ForEach` |
| [Blocks](Blocks/) | A table of blocks in the room: push them with your hands, take one between your thumb and a finger (or pinch it), let go to throw it. | `ImmersiveSpace`, `AnchorEntity` on a hand's joints with `SpatialTrackingSession`, physics bodies and `CollisionEvents`, `DragGesture` with `handActivationBehavior(.pinch)` |

`Viewer/make-model.py` writes `Viewer/Sources/Lantern.usdz` (it's committed; run it again after changing the model).

## Opening one in the headset

On the Frame with SteamVR on, once it's bundled (below) and ft-space is built (`screens/build.sh`):

```
space/samples/run.sh HelloWorld          # opens it, starting ft-space if it isn't up
space/samples/run.sh HelloWorld close
space/samples/run.sh HelloWorld menu     # an entry in the Frametop menu's Recorders and tools (a sample with a menu.desktop)
```

## Building and running one

In the SDK container (build it once: [../README.md](../README.md#building-apps)), from the repo's root:

```
podman run --rm --userns=keep-id --user $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/src \
  -w /src/space/samples/Shapes localhost/ftspace-sdk swift build
```

The program connects to ft-space's apps' socket, `@ft_space_app`, or the one `$FT_SPACE_SOCKET` names. The socket is abstract, so a container reaches it when it shares the host's network (`--network host`):

```
podman run --rm --network host --userns=keep-id --user $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/src \
  -w /src/space/samples/Shapes localhost/ftspace-sdk .build/debug/Shapes
```

With no headset, `ft-space --headless OUT.png --apps NAME` is a shared space to run it against, and its `point` command presses on what the app shows (../README.md, "Commands"). The app ends when its last window or volume closes, as on visionOS.

## A folder to hand round

```
space/samples/bundle.sh space/samples/Viewer [OUT]
```

`bundle.sh` builds the app for release and puts it in a folder (`PACKAGE/.build/bundle` unless `OUT` says otherwise): the program, its bundled files, and in `lib/` the Swift runtime it links (about 90 MB, most of it ICU). Frametop's image starts from the same Fedora as the SDK container, so the folder runs there with nothing else:

```
podman run --rm --network host --userns=keep-id --user $(id -u):$(id -g) -e HOME=/tmp \
  -v "$PWD/space/samples/Viewer/.build/bundle":/app:ro localhost/frametop:VERSION /app/Viewer
```

## Your own app

Copy a sample's `Package.swift`, change the names, and put your visionOS app's Swift files in `Sources/`. What the SDK has of SwiftUI and RealityKit, and what it leaves out, is in [../DESIGN.md](../DESIGN.md#stages): a call it doesn't have fails to build, and says which.
