# The shared space (`space/`)

`ft-space` is Frametop's shared space: apps put windows and 3D volumes in the room, beside Frametop's panels, over SteamVR's home, and ft-space draws all of them together with real depth. The goal is that a visionOS app written for the Shared Space with SwiftUI and RealityKit builds on Linux and runs here. [DESIGN.md](DESIGN.md) has the design, the protocol and the stages; this file covers running it. It's experimental.

## Why it's built this way

Apple Vision Pro's Shared Space lets many apps put windows and 3D volumes side by side in one room. Apps don't draw their own pixels there. They describe their content to RealityKit, and a system render server draws every app's content together, so the apps share depth, lighting and a frame clock. Apps can't run their own shaders in that space, and they never see raw gaze or hand data: the system does hover and hit testing and hands the app semantic events. An app that wants the whole room (a Full Space) hides every other app, the way a SteamVR game does.

SteamVR on the Frame has the compositor half of this and not the renderer half:

| visionOS | SteamVR on the Frame |
|---|---|
| Full Space | A scene app (a VR game). It's exclusive, and Frametop hides its panels during one by default ([docs/design.md](../docs/design.md#visibility-and-vr-games)). |
| Shared Space, windows | Frametop's panels: overlays over the home environment, which isn't a scene app |
| Shared Space, volumes | Nothing. Overlays are flat or curved quads, told apart by depth only as that. |
| The render server | Nothing. **Frametop has to be it.** |

The trick that makes a flat overlay hold a 3D model was already in Frametop: ft-avatars draws each eye's view of a body through a sheet as if the sheet were a window, from that eye's real position, and SteamVR shows the two views side by side on the sheet (`VROverlayFlags_SideBySide_Parallel`). The body then has true depth in front of the sheet and behind it. The mirror, your own body below you and the people in a shared room all work this way ([avatar/README.md](../avatar/README.md#the-mirror)). ft-space draws every app's content in one pass through one such sheet (`twosheets.h`, `../avatar/view/mirror.h`), with a renderer of its own (`meshgpu.h`).

## Running it

```
screens/build/ft-space [--backend sheet|projection] [--demo] [--side PX] [--order N] [--seconds S] [--status S] [--socket NAME] [--apps NAME]
screens/build/ft-space --headless OUT.png [--demo] [--size PX] [--seconds S] [--socket NAME] [--apps NAME] [--hands DIR] [--bench N]
screens/build/ft-space --snapshot OUT.png MODEL [--away METRES] [--round DEGREES] [--yaw DEGREES] [--scale S] [--size PX]
```

It's built by `screens/build.sh`, next to ft-avatars, because it shows its picture on the same parts. Apps connect on `@ft_space_app` (`--apps`) with the C library in `sdk/` (DESIGN.md). `--demo` puts up a scene of three shapes in front of you. `--backend projection` shows the picture on SteamVR's projection overlays, one per eye, instead of the sheet: it's untried by a person yet (`~/Desktop/Projects/HEADSET-TESTS.md`).

Its own commands below put model files up as volumes. A model is a model file (`NAME.ftmodel`) with a body: `ft-model-import` writes one from a VRM, glTF or FBX avatar ([avatar/README.md](../avatar/README.md)). The model is drawn rigid, in its rest pose.

With no headset on, `--headless` runs the whole shared space, apps and commands included, for a still head at the room's middle looking along -z, and draws every change to `OUT.png` (both eyes side by side, clear where nothing is), printing `drew N` each time. `screens/build/ft-space-demo` is an app to try it with ([demo/ft-space-demo.c](demo/ft-space-demo.c)): a textured base, a turning cube, a ball that changes colour when tapped and a cone that follows a drag.

`--hands DIR` reads hands from `DIR`, in the files ft-hands publishes: the testbench's fake hands write them (`tests/test_space_hands.py`). `--bench N` ends by drawing what's there `N` times the way the live sheet does, and prints the milliseconds a picture takes (`bench.h`). Five sample apps at once, 2048 by 1920 an eye, on 2026-12-10: 2.04 ms of GPU and 0.27 of CPU. Of the GPU's, 0.8 goes on an empty picture that size, and edges smoothed with two samples a pixel instead of four take 0.99 in all.

`--snapshot` writes what a volume looks like, drawn as live: the model standing in the room's middle, both eyes' views of it through the sheet side by side, clear where it isn't. `--round` walks the eyes round it, and `--yaw` turns the model instead.

## Models from files

```
space/sdk/build.sh                                   # libftspace.a, libftspace_asset.a, ft-space-view
space/sdk/build/ft-space-view FILE [--fit METRES] [--seconds S] [--socket NAME]
space/sdk/build/ft-space-view FILE --info
```

`ft-space-view` is an app that shows a USD, USDA, USDC, USDZ, glTF or GLB file in a volume of its own, the way a visionOS app shows one with `Model3D` or `Entity(named:)` ([demo/ft-space-view.c](demo/ft-space-view.c)). It loads the file itself, through `libftspace_asset` (`sdk/Sources/CFTSpaceAsset/include/ftspace_asset.h`), and sends ft-space meshes, materials and textures over the apps' socket. The model shows at its own size, or smaller to fit 1.5 m; `--fit` sets its longest side. A drag turns it. `--info` only loads it and prints what it read.

USD is read with lightusd at a pinned commit (`sdk/build.sh` fetches and builds it the first time, a few minutes on four cores, and Jolt for physics with it), glTF with cgltf, and textures are PNG or JPEG, halved until they fit 4096 pixels a side. A texture or buffer has to be inside the USDZ or the model's folder; one outside it is left out (a texture) or refused (a glTF buffer). What a model keeps and drops is listed in `ftspace_asset.h`: no animation, skinning or blend shapes yet.

These aren't part of a release. They're what apps build against.

## Building apps

Apps are built in the SDK container ([sdk/Containerfile](sdk/Containerfile)): Swift 6.3.2, the C compilers, and the headers for Cairo and Pango, on the same Fedora base (by digest) as Frametop's image. An app built there links the libraries Frametop's image already has, so it runs beside ft-space.

```
podman build -t localhost/ftspace-sdk -f space/sdk/Containerfile space/sdk     # once, about 5 GB
podman run --rm --userns=keep-id --user $(id -u):$(id -g) -e FRAME_IN_BOX=1 -e HOME=/tmp \
  -v "$PWD":/src -w /src localhost/ftspace-sdk space/sdk/build.sh
```

`space/sdk/build.sh` builds everything it can where it runs: in Frametop's image it leaves out what needs Pango's headers.

A visionOS app written with SwiftUI and RealityKit builds here as a Swift package that depends on `space/sdk`: its sources stay as they are, and `import SwiftUI` and `import RealityKit` get the SDK's modules (what they have: [DESIGN.md](DESIGN.md#the-swift-sdk)). [samples/README.md](samples/README.md) has six such apps, how to build and run one, and `samples/bundle.sh`, which puts an app and the Swift runtime in a folder that runs in Frametop's image. `space/sdk/test.sh` runs `swift test` in the SDK container, which tests the SDK against a stand-in for ft-space.

## Windows

```
space/sdk/build/ft-space-window [--seconds S] [--socket NAME]
```

A window is a scene of the kind `FT_WINDOW`: ft-space draws its glass, a frosted rounded panel at the back of its box, and the app puts flat layers on it. `libftspace_ui` (`sdk/Sources/CFTSpaceUI/include/ftspace_ui.h`) makes a layer: the app draws it with Cairo and text with Pango, in points (a point is a millimetre) from its top left, and the library sends the picture as a texture on a quad, at the depth the app puts it. A layer can take taps of its own and light up on its own, so a button is a layer standing in front of the window's. `ft-space-window` ([demo/ft-space-window.c](demo/ft-space-window.c)) puts up a window with a title, some text, a button 12 mm out of the glass that counts taps, and a ball standing out further.

A ray stops on a window's glass, so pointing at a window's bare part doesn't reach what's behind it.

## Commands

One datagram each on `@ft_space`, answered to the asker with `ok ...` or `error WHY` (`commands.h`), from the user ft-space runs as only (a datagram from anyone else is dropped):

| Command | What it does |
|---|---|
| `add NAME PATH` | Shows the model file at `PATH` (the rest of the line, spaces allowed) as a volume called `NAME`, 1.2 m in front of you on the floor, facing you |
| `move NAME X Y Z [YAW [SCALE]]` | Puts it where its floor point is at `X Y Z` (metres, SteamVR's standing space), turned `YAW` degrees from facing -z, at `SCALE` times its size. Omitted values keep their current setting. |
| `front NAME` | Puts it in front of you again |
| `remove NAME` | Takes it away |
| `list` | `ok N`, then one line per volume: name, X Y Z, yaw in degrees, scale, path |
| `state` | `ok` and the last status line: apps, scenes, whether the picture is shown, draws a second, CPU |
| `scenes` | `ok N`, then one line per scene, apps' and the volumes': app, scene, `window` or `volume`, X Y Z, yaw in degrees, its box's low and high corners (its own space), title |
| `point ID X Y Z DX DY DZ [down]` | A ray from `X Y Z` along `DX DY DZ`, pressing with `down`, as a controller's laser would be: it lights up what it's on, and presses tap, drag, move a scene by its bar or close it. It stays until changed or `point ID off`. For tests and trying apps with no controller. |
| `touch ID X Y Z` | An index fingertip at `X Y Z`, until `touch ID off`: touching an app's input target taps it, moving while touching drags |
| `input` | `ok`, then one line per ray: its id, then what it's on (app, scene, entity, and `entity`, `bar` or `close`) or `none`, and 1 while pressing |
| `quit` | Ends it |

```
echo -n 'add chair /home/steamos/.local/share/frametop/avatars/chair.ftmodel' | socat -t 1 - ABSTRACT-SENDTO:ft_space,bind=
```

Names follow model file names: lower-case letters, digits, `-` and `_`, up to 31. Places reach 20 m from the room's middle each way. Scales run from 0.05 to 10, and there are 8 of these volumes at most.

## Pointing

Every pointer Frametop has reaches the shared space through SteamVR's laser: a controller's, the gaze pointer's and a hand's ray all drive it. The laser lands on clear overlays standing where the windows and volumes do (`panes.h`), and ft-space turns the point it lands on and the pointing device's pose back into a ray through the room (`laser.h`). Anywhere else the laser passes through to the panels behind. With the hand tracker running, any fingertip or palm presses what it goes into, several at once, and a pinch within 2 cm of something picks it up. A hand that near has no laser of its own, though SteamVR's beam still shows ([DESIGN.md](DESIGN.md#input) has the distances).

What a ray is on lights up, and a dot shows where it lands on a volume. A press let go near where it was pressed taps; one that moves more than that (1.4 degrees, or a centimetre for a fingertip) drags, and apps hear where in their scene. Each scene has a grab bar under it, drawn by ft-space: press it and move to carry the scene, which turns to face you. The round button beside the bar closes the scene when a press is let go on it.

Pointing with the projection backend hasn't been tried: use the sheet (the default).

## How it draws

- **One pass for every app.** Every scene's meshes are drawn into one picture with one depth buffer (`meshgpu.h`), so volumes hide each other correctly and share one light. Materials are a fixed set, as in visionOS: physically based (base colour, metallic, roughness, emissive, normal map), unlit, see-through and cut-out. Apps never send shaders.
- **Only what shows, the cheap way.** What an eye can't see, or that lies outside its scene, isn't sent, and solid things go nearest first so the GPU skips what they hide (`drawlist.h`). Each kind of thing has a shader of its own (`program.h`): flat text and glass skip the lighting, and only what may be cut at its scene's edge asks each pixel.
- **One sheet.** The picture goes on one SteamVR overlay (`frametop.space`, and `frametop.space.spare` as it changes places) with buffers SteamVR reads with no copy (`../screens/vroutput.h`). The sheet faces you through the middle of what's in sight, a bit bigger than what the eyes see of every scene, and so is its picture (`sheetplan.h`). It stands still till you've moved well away from where it was put (`standing.h`), and changes places without a jump (`twosheets.h`). ft-handview is told what's round the hands, and hides them behind it (`solids.h`).
- **Drawn only when something changed.** Once for each refresh of the displays (every other when a picture takes the GPU over 2 ms), begun just in time for it (`pace.h`), and only when an app committed a change, a scene moved, or your head moved enough to move your eyes half a millimetre. A still head costs nothing. It goes by the head and not the eyes: the Frame's eye tracker moves each eye's place in the head by up to a millimetre at every sample, even with the head still.
- **Sorted with the overlays.** The sheet sorts at 4: over a shared room's people (3) and the mirror (2), under the panels (5-21). `--order N` puts it elsewhere, such as 23, over the panels. That only counts between overlays at the same depth: the compositor shows the nearer one.

Limits that stay with SteamVR's overlays:

- The compositor knows an overlay only as the flat thing it is. It shows the nearer of two, pixel by pixel, whatever their sort order, so between the shared space and a panel it goes by where the sheet stands, not by where the things in it are.
- SteamVR reprojects an overlay as a flat plane, so parts of a scene far from the sheet shift a little when a draw comes late or your head isn't quite where it was expected. The projection backend, once a person has tried it, avoids that. `--trace FILE` writes down what was drawn and from where, and `anchor.py FILE` says how far off it looked. A sample's `run.sh` keeps one in `/run/user/UID/frametop-space/trace`, for you alone.
- A VR game is exclusive. The shared space doesn't show inside one, the same as visionOS's Full Space.

## Tests

- `tests/volume-test.cpp` (in `just test-c`): where a volume stands and the matrices that stand it there, the sheet and what each eye sees through it (`sheetplan.h`), when a still head needs no new picture, and the commands.
- `tests/pace-test.cpp` (in `just test-c`): when a picture is begun, so that it's up for the refresh it's drawn for.
- `tests/world-test.cpp` (in `just test-c`, under the sanitizers): an app over a socket through the C library, the scene graph its commits build, and every message the server refuses.
- `tests/input-test.cpp` (in `just test-c`, under the sanitizers): rays and fingertips against an app's target, its scene's bar and its close button: what's nearest, tap against drag, a drag's end when let go or when the ray goes, a scene carried and turned by its bar, closing only when let go on the button, and where the panes the laser lands on stand (`paneplan.h`).
- `tests/touch-test.cpp` (in `just test-c`): hands at a window's buttons and a ball: each fingertip presses what it goes into, once a poke and only through a button's front, and a pinch carries a scene by its bar.
- `tests/solids-test.cpp` (in `just test-c`): the things ft-handview is told are round the hands, and their meshes' files.
- `tests/place-test.cpp`, `tests/drawlist-test.cpp`, `tests/tracking-test.cpp` (in `just test-c`): where a new scene opens, what each eye's picture is drawn from and in what order, and which apps are told the head and hands.
- `tests/test_space_anchor.py`: what `anchor.py` makes of a trace.
- `tests/test_space_hands.py`: `ft-space --headless` with the testbench's fake hands: a fingertip taps, a pinch drags, both hands at once, and what's round a hand is told.
- `tests/test_space_blocks.py`: the Blocks sample with the same fake hands: a finger pushes a block, a thumb and a finger take one by its sides, and a pinch picks one up and throws it. Skipped where the sample isn't bundled.
- `tests/test_space_stacking.py`: the same sample: a block put on a palm, or the back of a hand, stays there as the hand moves.
- `tests/bench_touch.py` isn't a test: it measures how many pokes an app is told of, and how soon.
- `tests/test_space_input.py`: `ft-space --headless` with `ft-space-demo` and the `point` command: a press on the ball taps it, one that moves drags the cone, and the close button closes the scene. Skipped where the programs aren't built or there's no GPU.
- `tests/test_space_windows.py`: `ft-space --headless` with `ft-space-window`: the glass, the text, the button (not dimmed by the glass behind it) and the ball must show in both eyes; a press on the button taps it at its middle and the window's text changes; the glass stops a ray and taps nothing. Skipped where `ft-space-window` isn't built (it needs the SDK container) or there's no GPU.
- `tests/test_space_apps.py`: `ft-space --headless` with `ft-space-demo` connected: the app's volume must show in both eyes, ft-space's commands must see the app, and its volume must go when it does. Skipped where the programs aren't built or there's no GPU.
- `tests/test_space_assets.py`: the same model written as USDA, USDZ and GLB must read the same with `ft-space-view --info`, and show in both eyes through `ft-space --headless`: its colours, its texture the right way up, its cube from outside. Files reaching outside their folder, and files that aren't models, are refused with a reason. Skipped where the programs aren't built; the pictures also need a GPU.
- `sdk/Tests/FTSpaceSDKTests` (`sdk/test.sh`: `swift test` in the SDK container): the Swift SDK against a stand-in ft-space over a socket pair (DESIGN.md, "The Swift SDK").
- `tests/test_space_picture.py`: the built `ft-space --snapshot` on a made-up person the importer wrote. The person must appear in both eyes' views, look narrow from the side, grow when scaled up, and give an error with a reason for what can't be drawn. It is skipped where the programs aren't built or there's no GPU.
