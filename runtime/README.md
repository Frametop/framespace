# The server (`runtime/`)

`framespace` is the shared space's server: apps put windows and 3D volumes in the room, over SteamVR's home (and beside Frametop's panels, where Frametop runs), and it draws all of them together with real depth. The goal is that a visionOS app written for the Shared Space with SwiftUI and RealityKit builds on Linux and runs here. [DESIGN.md](../DESIGN.md) has the design, the protocol and the stages; this file covers running it. It's experimental.

## Why it's built this way

Apple Vision Pro's Shared Space lets many apps put windows and 3D volumes side by side in one room. Apps don't draw their own pixels there. They describe their content to RealityKit, and a system render server draws every app's content together, so the apps share depth, lighting and a frame clock. Apps can't run their own shaders in that space, and they never see raw gaze or hand data: the system does hover and hit testing and hands the app semantic events. An app that wants the whole room (a Full Space) hides every other app, the way a SteamVR game does.

SteamVR on the Frame has the compositor half of this and not the renderer half:

| visionOS | SteamVR on the Frame |
|---|---|
| Full Space | A scene app (a VR game). It's exclusive, and Frametop hides its panels during one by default. |
| Shared Space, windows | Frametop's panels: overlays over the home environment, which isn't a scene app |
| Shared Space, volumes | Nothing. Overlays are flat or curved quads, told apart by depth only as that. |
| The render server | Nothing. **`framespace` is it.** |

The trick that makes a flat overlay hold a 3D model came from Frametop: ft-avatars draws each eye's view of a body through a sheet as if the sheet were a window, from that eye's real position, and SteamVR shows the two views side by side on the sheet (`VROverlayFlags_SideBySide_Parallel`). The body then has true depth in front of the sheet and behind it. The mirror, your own body below you and the people in a shared room all work this way there. framespace draws every app's content in one pass through one such sheet (`twosheets.h`, `../lib/draw/mirror.h`), with a renderer of its own (`meshgpu.h`).

## Running it

```
runtime/build/framespace [--backend sheet|projection] [--demo] [--quality baseline|fitted|uniform|focus|shadow|gaze|inset|inset-head] [--debug-inset] [--side PX] [--order N] [--seconds S] [--status S] [--socket NAME] [--apps NAME] [--trace FILE] [--hands-from auto|feed|steamvr]
runtime/build/framespace --headless OUT.png [--demo] [--quality baseline|fitted|uniform|focus|inset-head] [--size PX] [--seconds S] [--socket NAME] [--apps NAME] [--hands DIR] [--bench N|--bench-motion N]
runtime/build/framespace --quality-test
runtime/build/framespace --eye-consent status|steam|shadow|steer|off
runtime/build/framespace --snapshot OUT.png MODEL [--away METRES] [--round DEGREES] [--yaw DEGREES] [--scale S] [--size PX]
```

`runtime/build.sh` builds it. On the headset it runs on SteamOS as it is, with no container. `runtime/framespace-open APP` opens an app's program in it, starting the shared server on demand and leaving it up for other clients (`samples/run.sh` and an installed app's menu entry both go through it). Apps connect on `@framespace_app` (`--apps`) with the C library in `sdk/` (../DESIGN.md). `--demo` puts up a scene of three shapes in front of you. `--backend projection` shows the picture on SteamVR's projection overlays, one per eye, instead of the sheet: it's untried by a person yet.

### Exclusive VR

FrameSpace draws changed pictures up to the display refresh rate. All open AR apps share the renderer. When there is too much work for one refresh, close an unused AR app to free GPU time. The server reports GPU timings and late submissions without changing the resolution ceiling or imposing half speed.

A SteamVR scene application takes priority. [The scene check](exclusive.h) runs on scene changes and every 100 ms. The runtime hides the sheets, detail region and interaction panes, releases input and stops rendering and tracking. It keeps app connections and scene placement. After half a second clear of exclusive VR it requests a fresh picture. The dashboard alone does not count as an exclusive game. For Steam Link the existing optional PC game signal distinguishes a game from a streaming session.

Apps built with the current SDK also suspend RealityKit updates, systems, animation and physics. The first update after resume starts with a fresh delta time. Older apps keep working and may still advance their own simulation while hidden. Independent app timers and background tasks remain the app's responsibility.

### Trying sharper text

The first launch chooses the quality for every app in that server. The default follows [SteamVR eye tracking](#steamvr-eye-tracking). To try head-directed focus alone, run the following from the repository root with the release bundles already built.

```sh
FRAMESPACE_ARGS='--quality focus' runtime/framespace-open samples/Blocks/.build/bundle/Blocks
FRAMESPACE_ARGS='--quality focus' runtime/framespace-open samples/Dicer/.build/bundle/Dicer
```

To check where the live detail pass lands, launch a fresh server with the developer flag below. It replaces the detail image with a solid cyan disc covering the full-strength core in each eye. It follows the same eye permission and head fallback as normal. The marker disappears whenever the runtime skips the inset. It also works with `--quality inset-head` for a head-only check. The flag is off by default.

```sh
FRAMESPACE_ARGS='--debug-inset' samples/run.sh FishSlopAR
```

Close both apps and allow ten idle seconds for the server to exit before comparing modes. Omit the environment variable to return to the default. A server already running keeps its own settings.

- `inset` is the live sheet default. It draws a complete base up to 2048 pixels per eye and an independent 1024 × 896 stereo detail region. It follows the eyes when permitted and the head otherwise. A compact view that already has sufficient density uses direct rendering.
- `inset-head` uses the same independent output with no eye reads. It also works with `--headless` for `--bench` and `--bench-motion`.
- `gaze` selects the previous single-sheet renderer with eye steering. An explicit `--side` without a quality mode retains the previous single-sheet behavior.
- `baseline` keeps the broad sheet and a 2048 ceiling per eye.
- `fitted` also caps at 2048. It can recover spare area after a burst of refits and accepts tighter framing only when both eyes remain covered with at least 15% greater density. When a scene outgrows the sheet, the server also compares a new angle if the center of the content shifts by about 15 degrees or more. This keeps a floor scene from stretching the window's sheet far below the viewer.
- `uniform` keeps the fitted physical bounds and allows up to 2560 per eye.
- `focus` uses the same fitted plane and 2560 ceiling with head-directed foveated rendering. A 636 × 512 region at full detail follows the direction the headset faces. At the outer edges the image can look softer, particularly if you look sideways with just your eyes. The renderer uses a 1280-pixel peripheral view per eye and blends over 64 pixels. A sheet up to 2304 pixels on its longest side normally renders at full detail throughout.

For `uniform`, `focus`, `gaze` and `shadow` the server tests the larger buffers with a hidden overlay. Allocation, import, timing source and rendering failures can still cause a fallback to direct rendering. The projection backend keeps baseline. Only inset, gaze and shadow read eye data.

All fitted modes, including gaze, can tighten the picture 250 ms after a turn or a change in visible bounds settles. If closing a scene more than halves the visible area with the head steady, the check can run after 90 ms. Expansions remain immediate. The server only takes the tighter framing if it gives at least 60% more pixels per metre in the same plane and covers both lenses now and through a turn to either side. The next fast recovery must wait two seconds. Smaller savings still use the ordinary three- and six-second checks.

An explicit `--side` can lower the ceiling. The status line shows requested/effective mode, reason, cap, normal density, fit (0 broad, 1 smaller margin, 2 shorter look-ahead, 3 recovery after a turn), handoffs, recoveries, recent single-face GPU percentiles in milliseconds and late publications against the predicted compositor deadline. SteamVR can still miss a refresh after publication.

In focus mode look for `quality focus/focus` and `last detail`. The detail count advances once per stereo pair. Both overlays normally retain stereo detail during a handoff. `overlap detail/base` counts the faces drawn each way. `last base` means either a projection missed or drawing both overlays missed two consecutive deadlines during this handoff. `last direct` can mean a small sheet. `focus/fitted` or `gaze/fitted` means reduced quality. The density in the status line describes the final grid. In a split picture the main sharp region and one eligible text panel can reach that density. FrameSpace chooses the compact text layer with the most area outside the main sharp region and renders its surroundings at full resolution in both eyes. Large panels and other peripheral content keep the usual filtering.

`--quality-test` draws only synthetic letters, bars, translucent layers and sloped edges offscreen. It checks stereo registration, the blend, occlusion and reuse after an eye disappears. The chart compares five mip settings. In all fitted modes, an SDK layer with text and no images requests a slightly finer mip (−0.125). The server advertises support in the welcome header. Older servers receive the original material and older clients retain the original filtering. [The supervised optical test](../tests/OPTICS.md) compares the two filters through SteamVR. `--bench-motion N` replays a head turn and lean with the final app snapshot at 90 simulated samples per second. Both benchmarks use the standing sheet, a 1203 pixels-per-tangent reference and a separate target from the PNG preview. A focus benchmark above 2048 runs fitted and uniform first on the same frozen scene. It reports detail pairs and reduced-resolution faces separately after warmup. The direct preview remains square, 512 per eye by default and at most 1024. In headless runs `--size` and `--side` both limit the preview and benchmark.

Run `python3 -B tests/bench_quality.py` and repeat with `--motion` for the two release apps on private sockets. See [the measurements and remaining optical checks](FOVEATION.md).

### SteamVR eye tracking

Live sheet sessions default to `inset`. The shared server uses SteamVR's existing stereo foveation centers when SteamVR allows eye tracking and supplies valid readings. Apps need no code changes, tracker service or extra libraries. FrameSpace never opens the eye cameras or changes SteamVR settings. It uses head-directed focus when tracking is unavailable or stale. Small sheets render directly.

Use the same server binary as the launcher to check or change this login's preference. For a standard install use `~/.local/share/framespace/bin/framespace` in place of the checkout binary.

```sh
runtime/build/framespace --eye-consent status
runtime/build/framespace --eye-consent off
runtime/build/framespace --eye-consent steam
```

`steam` means follow SteamVR. The command reports local policy only. `off` stops reads on the next check. A submitted picture can finish before head-directed detail returns. Overrides live under the private XDG_RUNTIME_DIR and apply to one canonical executable path. An unsafe directory or an invalid or expired record disables reads. Processes running as your own user are trusted.

For an optional measurement, run `--eye-consent shadow` and start a fresh server with `FRAMESPACE_ARGS='--quality shadow --status 5'`. This counts how often both eyes fall inside the head-directed detail regions without moving them. A shadow grant cannot steer. The optional `steer` grant permits either test mode. Both trial grants expire after one hour and leave eye reads off until you restore `steam` or start a new login. SteamVR permission is always required.

Check the server log with `journalctl --user -t framespace-app -f`. For the independent renderer, look for `inset/focus`, an increasing `inset pairs` count during motion and `last detail`. The base still reports its own `px/tan`. The inset reports the lower local density of the two eyes in pixels per radian before composition. A standalone translucent surface stays on the base. The server reports `gaze/focus` or `shadow/focus` for the single-sheet focus renderer. `eyes tracking` means the source has acquired a valid pair. Every 30 seconds the `submitted stereo/steered/center/guard` counts distinguish accepted detail pictures, those redirected by gaze, and those containing both fixation centers or the whole angular margin. `--latch-stats` optionally measures the time from detecting an uncovered gaze point to observing SteamVR select a covering stereo picture and can start a later draw up to 0.2 ms earlier per confirmed delay, within the existing 1.5 ms limit. See [compositor feedback](FOVEATION.md#optional-compositor-feedback). A game, Steam Link, the dashboard, tracking loss, an unseen or small sheet, or unavailable permission stops sampling. The existing GPU fallback to fitted also stops it. Eye modes disable per-frame traces for the session. They keep no eye histories on disk and send no coordinates to apps. Screenshots or mirrors may reveal where the sharp patch was.

The [Vulkan lab](vrs/README.md) tests hardware variable-rate shading offline with Blocks and Dicer. Live sessions use the GLES focus renderer.

### SteamVR notices

SteamVR notifications report session failure or sustained eye tracking loss and its recovery. A compact view, a handoff or a gaze outside the sheet can use direct rendering silently. The periodic `inset skips` counters distinguish an already sharp base, a gaze outside the sheet, insufficient guard space, a busy buffer, an unseen view, lost tracking and handoffs. These counts reflect decisions by the renderer. They cannot establish which texture SteamVR displayed.

### Server commands and previews

The server can put model files up as volumes. A model is a model file (`NAME.ftmodel`) with a body: Frametop's `ft-model-import` writes one from a VRM, glTF or FBX avatar. The model is drawn rigid, in its rest pose.

With no headset on, `--headless` runs the whole shared space, apps and commands included, for a still head at the room's middle looking along -z, and draws every change to `OUT.png` (both eyes side by side, clear where nothing is), printing `drew N` each time. `runtime/build/framespace-demo` is an app to try it with ([../demo/framespace-demo.c](../demo/framespace-demo.c)): a textured base, a turning cube, a ball that changes colour when tapped and a cone that follows a drag.

`--hands-from` says where the wearer's hands are taken from: the feed a tracker publishes, SteamVR's hand skeletons, or (`auto`, the default) the feed while one is published and SteamVR's otherwise. [../hands/README.md](../hands/README.md) says what each can do; `runtime/build.sh` puts the action manifest SteamVR's need in `build/actions/` beside the program, and `FRAMESPACE_ACTIONS` names another folder.

`--hands DIR` reads hands from `DIR`, in the files ft-hands publishes: the testbench's fake hands write them (`../tests/test_space_hands.py`). `--bench N` ends by drawing what's there `N` times the way the live sheet does, and prints the milliseconds a picture takes (`bench.h`). Five sample apps at once, 2048 by 1920 an eye, on 2026-12-10: 2.04 ms of GPU and 0.27 of CPU. Of the GPU's, 0.8 goes on an empty picture that size, and edges smoothed with two samples a pixel instead of four take 0.99 in all.

`--snapshot` writes what a volume looks like, drawn as live: the model standing in the room's middle, both eyes' views of it through the sheet side by side, clear where it isn't. `--round` walks the eyes round it, and `--yaw` turns the model instead.

## Models from files

```
sdk/build.sh                                   # libftspace.a, libftspace_asset.a, framespace-view
sdk/build/framespace-view FILE [--fit METRES] [--seconds S] [--socket NAME]
sdk/build/framespace-view FILE --info
```

`framespace-view` is an app that shows a USD, USDA, USDC, USDZ, glTF or GLB file in a volume of its own, the way a visionOS app shows one with `Model3D` or `Entity(named:)` ([../demo/framespace-view.c](../demo/framespace-view.c)). It loads the file itself, through `libftspace_asset` (`../sdk/Sources/CFTSpaceAsset/include/ftspace_asset.h`), and sends framespace meshes, materials and textures over the apps' socket. The model shows at its own size, or smaller to fit 1.5 m; `--fit` sets its longest side. A drag turns it. `--info` only loads it and prints what it read.

USD is read with lightusd at a pinned commit (`../sdk/build.sh` fetches and builds it the first time, a few minutes on four cores, and Jolt for physics with it), glTF with cgltf, and textures are PNG or JPEG, halved until they fit 4096 pixels a side. A texture or buffer has to be inside the USDZ or the model's folder; one outside it is left out (a texture) or refused (a glTF buffer). What a model keeps and drops is listed in `ftspace_asset.h`: no animation, skinning or blend shapes yet.

These aren't part of a release. They're what apps build against.

## Building apps

Everything is built in the SDK container ([../sdk/Containerfile](../sdk/Containerfile)): Swift 6.3.2, the C compilers, and the headers for Cairo, Pango and the GPU, on Fedora by digest. What's built there runs on the headset's SteamOS as it is: SteamOS has Cairo, Pango and the C and C++ libraries, and an app brings the Swift runtime with it (`samples/bundle.sh`).

```
podman build -t localhost/framespace-sdk -f sdk/Containerfile sdk     # once, about 9 GB
runtime/build.sh     # the server
sdk/build.sh         # the C libraries apps link, and Jolt and lightusd the first time
```

The build scripts start the container themselves (`scripts/in-sdk.sh`).

A visionOS app written with SwiftUI and RealityKit builds here as a Swift package that depends on `sdk`: its sources stay as they are, and `import SwiftUI` and `import RealityKit` get the SDK's modules (what they have: [DESIGN.md](../DESIGN.md#the-swift-sdk)). [../samples/README.md](../samples/README.md) has six such apps, how to build and run one, and `../samples/bundle.sh`, which puts an app and the Swift runtime in a folder that runs in Frametop's image. `sdk/test.sh` runs `swift test` in the SDK container, which tests the SDK against a stand-in for framespace.

## Windows

```
sdk/build/framespace-window [--seconds S] [--socket NAME]
```

A window is a scene of the kind `FT_WINDOW`: framespace draws its glass, a frosted rounded panel at the back of its box, and the app puts flat layers on it. `libftspace_ui` (`../sdk/Sources/CFTSpaceUI/include/ftspace_ui.h`) makes a layer: the app draws it with Cairo and text with Pango, in points (a point is a millimetre) from its top left, and the library sends the picture as a texture on a quad, at the depth the app puts it. A layer can take taps of its own and light up on its own, so a button is a layer standing in front of the window's. `framespace-window` ([../demo/framespace-window.c](../demo/framespace-window.c)) puts up a window with a title, some text, a button 12 mm out of the glass that counts taps, and a ball standing out further.

A ray stops on a window's glass, so pointing at a window's bare part doesn't reach what's behind it.

## Commands

One datagram each on `@framespace`, answered to the asker with `ok ...` or `error WHY` (`commands.h`), from the user framespace runs as only (a datagram from anyone else is dropped):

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
echo -n 'add chair /home/steamos/.local/share/frametop/avatars/chair.ftmodel' | socat -t 1 - ABSTRACT-SENDTO:framespace,bind=
```

Names follow model file names: lower-case letters, digits, `-` and `_`, up to 31. Places reach 20 m from the room's middle each way. Scales run from 0.05 to 10, and there are 8 of these volumes at most.

## Pointing

Every pointer Frametop has reaches the shared space through SteamVR's laser: a controller's, the gaze pointer's and a hand's ray all drive it. The laser lands on clear overlays standing where the windows and volumes do (`panes.h`), and framespace turns the point it lands on and the pointing device's pose back into a ray through the room (`laser.h`). Anywhere else the laser passes through to the panels behind. With the hand tracker running, any fingertip or palm presses what it goes into, several at once, and a pinch within 2 cm of something picks it up. A hand that near has no laser of its own, though SteamVR's beam still shows ([DESIGN.md](../DESIGN.md#input) has the distances).

What a ray is on lights up, and a dot shows where it lands on a volume. A press let go near where it was pressed taps; one that moves more than that (1.4 degrees, or a centimetre for a fingertip) drags, and apps hear where in their scene. Each scene has a grab bar under it, drawn by framespace: press it and move to carry the scene, which turns to face you. The round button beside the bar closes the scene when a press is let go on it.

Pointing with the projection backend hasn't been tried: use the sheet (the default).

## How it draws

- **One pass for every app.** Every scene's meshes are drawn into one picture with one depth buffer (`meshgpu.h`), so volumes hide each other correctly and share one light. Materials are a fixed set, as in visionOS: physically based (base colour, metallic, roughness, emissive, normal map), unlit, see-through and cut-out. Apps never send shaders.
- **Only what shows, the cheap way.** What an eye can't see, or that lies outside its scene, isn't sent, and solid things go nearest first so the GPU skips what they hide (`drawlist.h`). Each kind of thing has a shader of its own (`program.h`): flat text and glass skip the lighting, and only what may be cut at its scene's edge asks each pixel.
- **One sheet.** The picture goes on one SteamVR overlay (`frametop.space`, and `frametop.space.spare` as it changes places) with buffers SteamVR reads with no copy (`../lib/draw/vroutput.h`). The sheet faces you through the middle of what's in sight, a bit bigger than what the eyes see of every scene, and so is its picture (`sheetplan.h`). It stands still till you've moved well away from where it was put (`standing.h`), and changes places without a jump (`twosheets.h`). ft-handview is told what's round the hands, and hides them behind it (`solids.h`).
- **Drawn only when something changed.** Once for each refresh of the displays, begun just in time for it (`pace.h`), and only when an app committed a change, a scene moved, or your head moved enough to move your eyes half a millimetre. A still head costs nothing. It goes by the head and not the eyes: the Frame's eye tracker moves each eye's place in the head by up to a millimetre at every sample, even with the head still.
- **Sorted with the overlays.** The sheet sorts at 4: over a shared room's people (3) and the mirror (2), under the panels (5-21). `--order N` puts it elsewhere, such as 23, over the panels. Depth determines which surface is visible. Draw order also matters for translucent edges. The independent detail overlay draws one order after the base, so in this mode the base stops at 98 and detail at 99, below the hands.

Limits that stay with SteamVR's overlays:

- The compositor knows an overlay only as the flat thing it is. It shows the nearer of two, pixel by pixel, whatever their sort order, so between the shared space and a panel it goes by where the sheet stands, even when the objects are closer. For flat, world-fixed Frametop screens, `screenfit.h` brings the sheet forward when a screen would hide foreground objects. This moves the whole picture, so a farther object can also appear in front.
- SteamVR reprojects an overlay as a flat plane, so parts of a scene far from the sheet shift a little when a draw comes late or your head isn't quite where it was expected. The projection backend, once a person has tried it, avoids that. In a non-eye mode such as `--quality focus`, `--trace FILE` writes down what was drawn and from where, and `anchor.py FILE` says how far off it looked. The primary install keeps one in `/run/user/UID/frametop-space/trace`, for you alone. Other launchers append their instance id to the directory name.
- A VR game is exclusive. The shared space doesn't show inside one, the same as visionOS's Full Space.

## Tests

- `tests/volume-test.cpp`: where a volume stands and the matrices that stand it there, the sheet and what each eye sees through it (`sheetplan.h`), when a still head needs no new picture, and the commands.
- `tests/pace-test.cpp`: when a picture is begun, so that it's up for the refresh it's drawn for.
- `tests/world-test.cpp` (under the sanitizers): an app over a socket through the C library, the scene graph its commits build, and every message the server refuses.
- `tests/input-test.cpp` (under the sanitizers): rays and fingertips against an app's target, its scene's bar and its close button: what's nearest, tap against drag, a drag's end when let go or when the ray goes, a scene carried and turned by its bar, closing only when let go on the button, and where the panes the laser lands on stand (`paneplan.h`).
- `tests/touch-test.cpp`: hands at a window's buttons and a ball: each fingertip presses what it goes into, once a poke and only through a button's front, and a pinch carries a scene by its bar.
- `tests/steamhands-test.cpp`: SteamVR's hands: a skeleton's bones as the feed's joints in the head's frame, pinches found from a thumb and a finger, and both read back through the one way hands come in.
- `tests/solids-test.cpp`: the things ft-handview is told are round the hands, and their meshes' files.
- `tests/place-test.cpp`, `tests/drawlist-test.cpp`, `tests/tracking-test.cpp`: where a new scene opens, what each eye's picture is drawn from and in what order, and which apps are told the head and hands.
- `../tests/test_space_anchor.py`: what `anchor.py` makes of a trace.
- `../tests/test_space_hands.py`: `framespace --headless` with the testbench's fake hands: a fingertip taps, a pinch drags, both hands at once, and what's round a hand is told.
- `../tests/test_space_blocks.py`: the Blocks sample, whose hands are the kit's (`../kit/README.md`), with the same fake hands: a finger pushes a block, a thumb and a finger take one by its sides, and a pinch picks one up and throws it. Skipped where the sample isn't bundled.
- `../tests/test_space_stacking.py`: the same sample: a block put on a palm, or the back of a hand, stays there as the hand moves.
- `../tests/bench_touch.py` isn't a test: it measures how many pokes an app is told of, and how soon.
- `../tests/test_space_input.py`: `framespace --headless` with `framespace-demo` and the `point` command: a press on the ball taps it, one that moves drags the cone, and the close button closes the scene. Skipped where the programs aren't built or there's no GPU.
- `../tests/test_space_windows.py`: `framespace --headless` with `framespace-window`: the glass, the text, the button (not dimmed by the glass behind it) and the ball must show in both eyes; a press on the button taps it at its middle and the window's text changes; the glass stops a ray and taps nothing. Skipped where `framespace-window` isn't built (it needs the SDK container) or there's no GPU.
- `../tests/test_space_apps.py`: `framespace --headless` with `framespace-demo` connected: the app's volume must show in both eyes, framespace's commands must see the app, and its volume must go when it does. Skipped where the programs aren't built or there's no GPU.
- `../tests/test_space_assets.py`: the same model written as USDA, USDZ and GLB must read the same with `framespace-view --info`, and show in both eyes through `framespace --headless`: its colours, its texture the right way up, its cube from outside. Files reaching outside their folder, and files that aren't models, are refused with a reason. Skipped where the programs aren't built; the pictures also need a GPU.
- `../sdk/Tests/FTSpaceSDKTests` (`../sdk/test.sh`: `swift test` in the SDK container): the Swift SDK against a stand-in framespace over a socket pair (../DESIGN.md, "The Swift SDK").
- `../tests/test_space_picture.py`: the built `framespace --snapshot` on a made-up person the importer wrote. The person must appear in both eyes' views, look narrow from the side, grow when scaled up, and give an error with a reason for what can't be drawn. It is skipped where the programs aren't built or there's no GPU.


## Opening several apps

`framespace-open` starts the server in a transient user unit independent of each app. It verifies a protocol handshake before running the app. The managed server exits ten seconds after its last client disconnects. A manual server stays up unless given `--idle SECONDS`. Run `framespace --ready SOCKET` to try the same handshake.

Only the install at `~/.local/share/framespace` uses the standard sockets and overlay keys. A custom `XDG_DATA_HOME` selects the install destination but cannot claim those names. A checkout, a different prefix or a server override has its own suffix derived from the launcher directory and server path. The canonical executable path distinguishes apps with the same filename. Hand input is available to each server. The first server to lock the shared hand mesh directory owns hand occlusion. Other servers leave those files alone and run without occlusion until they can lock it: when the owner exits, or when its space has been out of sight for two seconds and it lets the directory go. So the server in view gets occlusion, as when FishSlop runs from a checkout while the installed runtime's Blocks is hidden. Two servers both in view can't be made right: each draws its own picture, SteamVR depth-tests the two against each other as flat planes, and the hands go behind one server's things only. So `samples/run.sh` opens a sample with the installed runtime whenever its server speaks the checkout's protocol and offers at least its capabilities (`framespace --protocol` prints both; `samples/runtime.sh` makes the choice and says why), and a server that starts beside another runtime's says so in the journal and with a desktop notice. `FRAMESPACE_OWN=1` keeps a sample on the checkout's own server, for work on the server itself. The launcher supplies the app socket through `FRAMESPACE_SOCKET`. The server logs the socket names in the journal. For a non-eye mode, pass its trace path to `tools/anchor.py` when using a separate instance.

## Measuring app input during texture loads

Run `python3 tests/bench_upload.py 20` from the repository root after building the server. The benchmark times a simulated release through the demo's tap receipt, then waits for an ordered scene placement from the uploader. It reports the cost of deferring work as well as input latency. This excludes headset tracking and display time.

The listener rotates the first client each tick. It services up to 4096 packets per client and uses a shared 2 MiB, 1.5 ms soft allowance for resources. Textures of at least 1 MiB stream from sealed mappings in row groups of at most 1 MiB. While a transfer is pending, the server wakes after at most 1 ms of idle time to service input and resume copying. A commit waits behind its client's uploads. The renderer cannot resolve a new texture until that commit. A single allocation, mesh, row group or mipmap operation can exceed the allowance. Other clients can still send control packets and receive input.
