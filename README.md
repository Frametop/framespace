# FrameSpace

FrameSpace runs apps written for Apple Vision Pro's Shared Space on the Steam Frame. An app that puts windows and 3D volumes in the room with SwiftUI and RealityKit is rebuilt from its source on Linux, and opens in SteamVR's home with real depth, beside other apps and whatever else is there.

It's two things:

- **A runtime** (`runtime/`): `framespace`, one server that draws every app's content together, as visionOS's render server does, and turns lasers, fingertips and pinches into the taps and drags apps hear.
- **An SDK** (`sdk/`): Swift modules with the part of SwiftUI, RealityKit and ARKit that Shared Space apps use, written from Apple's public documentation, over small C libraries. An app's sources build against them unchanged.

It works on a Steam Frame as it comes. It works with [Frametop](https://github.com/Frametop/frametop), the VR desktop it began in, and takes hands from any tracker that publishes the open feed ([hands/README.md](hands/README.md)), as Frametop's hand tracking does. How your hands look, and how well they're tracked, is the hand tracker's.

> **Early and experimental.** It's private while it's split out of Frametop. Nothing about its API or its protocol is promised yet: that starts when it's public.

## What works

- Windows, volumes and mixed immersive spaces, several apps at once, each hiding what's behind it.
- Apple's own Hello World sample, built from its unchanged sources ([samples/HelloWorld](samples/HelloWorld/README.md)), and five samples of ours ([samples/README.md](samples/README.md)).
- Pointing with SteamVR's laser from a controller or a hand; touching, pressing and pinching with tracked hands.
- Physics and collisions (Jolt), hand anchors, models from USD, USDZ and glTF files.
- Hands that push things, hold them up and pick them up, for any app to use ([kit/README.md](kit/README.md)).

What the SDK has of Apple's API, and what it leaves out, is in [DESIGN.md](DESIGN.md#the-swift-sdk). Full immersive apps and apps that draw with Metal are out of scope for now: on the Frame those are SteamVR games.

## Trying it

On a Steam Frame, with podman (SteamOS has it):

```
podman build -t localhost/framespace-sdk -f sdk/Containerfile sdk   # once: the SDK container, about 9 GB
runtime/build.sh                    # the server
sdk/build.sh                        # the apps' libraries (the first time: a few minutes)
samples/bundle.sh samples/Shapes    # an app
samples/run.sh Shapes               # opens it in the headset, with SteamVR on
```

For an upstream visionOS app, run `samples/Dicer/build.sh` followed by `samples/run.sh Dicer`. The [Dicer guide](samples/README.md#dicer) includes its headless interaction test. Open Shapes beside Dicer to try two independent apps.

With no headset on, `runtime/build/framespace --headless OUT.png` is a shared space that draws to a picture ([runtime/README.md](runtime/README.md)).

## Installing it

```
./pack.sh                      # build/FrameSpace/ and a .tar.gz of it: the server, the launcher and the bundled samples
build/FrameSpace/install.sh    # into ~/.local/share/framespace, with a menu entry for each app
```

FrameSpace automatically uses [SteamVR eye tracking](runtime/README.md#steamvr-eye-tracking) for foveated rendering when available and permitted. Apps need no extra software and receive no gaze coordinates.

The pack is all a headset needs: unpacked there, its `install.sh` asks for no password and changes nothing of SteamVR's or SteamOS's, and `~/.local/share/framespace/uninstall.sh` takes it away again ([install/README.md](install/README.md)). An installed app opens from the menu, or with `~/.local/share/framespace/bin/framespace-open APP`.

## Your own app

From an Xcode project, `tools/port.py check PROJECT` makes the Swift package, builds it, and lists what the app uses that the SDK doesn't have yet ([tools/README.md](tools/README.md)). By hand: copy a sample's `Package.swift`, change the names, and put your visionOS app's Swift files in `Sources/` ([samples/README.md](samples/README.md#your-own-app)). A call the SDK doesn't have fails to build, and says which.

## Where things are

| Folder | What's in it |
|---|---|
| `runtime/` | The server, and its tests ([runtime/README.md](runtime/README.md)) |
| `sdk/` | The Swift package apps depend on, its C libraries, and the SDK container |
| `kit/` | What apps that play with hands would each write again: hands that push things and pick them up ([kit/README.md](kit/README.md)). It builds for Vision Pro too |
| `samples/` | Six apps, and the scripts that bundle one and open it |
| `install/` | What a pack installs with (`pack.sh` makes the pack) |
| `demo/` | Three small apps in C, on the C libraries alone |
| `lib/` | What the server draws and shows with: sheets, GPU buffers, SteamVR |
| `hands/` | Hands in from a tracker: the open feed (`hands/frametop/`) and SteamVR's skeletons (`hands/steamvr/`); what a tracker is told is round them (`hands/solids/`). [hands/README.md](hands/README.md) |
| `tests/` | The built programs run together, with no headset |
| `tools/` | `port.py` makes an app's package from its Xcode project and lists what it's missing; `anchor.py` reads a trace of what was drawn and from where ([tools/README.md](tools/README.md)) |

[DESIGN.md](DESIGN.md) has how it's built and why, and [AGENTS.md](AGENTS.md) the rules for changing it.

## Tests

```
runtime/test.sh                                      # the server's unit tests, under the sanitizers
sdk/test.sh                                          # the Swift SDK against a stand-in server
kit/test.sh                                          # the kit's rules of holding
python3 -m unittest discover -s tests -p 'test_*.py' # the built programs, on the machine's own GPU
```

## License

MIT ([LICENSE](LICENSE)). The SDK's modules are written from Apple's public documentation and contain none of Apple's code. Apple's Hello World sample is fetched, not included, under Apple's own license.
