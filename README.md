# FrameSpace

FrameSpace rebuilds Apple Vision Pro Shared Space apps from Swift source into native Linux apps for **Steam Frame (ARM64 SteamOS VR)**. Windows and volumes share depth and input in SteamVR Home. You need the app's source to port it. An App Store download or an IPA won't run.

**0.1 developer preview.** Start with a small SwiftUI window or a RealityKit volume. Only part of SwiftUI, RealityKit and ARKit is implemented. Expect to adapt some apps and retest them when the SDK or protocol changes.

## Install the runtime on Steam Frame

1. Get `FrameSpaceInstaller.flatpak` from a [FrameSpace release](https://github.com/Frametop/framespace/releases) that includes it. Open it in Discover and install **FrameSpace Installer**. The first install may download GNOME Platform 51.
2. Open **FrameSpace Installer** and select **Install runtime**. It puts the native server and launcher in `~/.local/share/framespace/bin`. No password, SDK, development container or [Frametop](https://github.com/Frametop/frametop) is required for the runtime.
3. With SteamVR running, open a separately installed FrameSpace app. The launcher starts one server for all your apps. It exits after ten idle seconds. The installer includes no apps.

The Frametop installer also offers **FrameSpace runtime…** as an optional shortcut to this same installer. It downloads from the latest stable FrameSpace release on request. Until the first public release, use a [local build](RELEASE.md). Either project works independently.

To update, close FrameSpace apps, wait for the server to exit, install the new Flatpak and choose **Replace runtime**. To remove, use **Remove runtime** first, then uninstall the installer in Discover. Removing the Flatpak alone leaves the native runtime in place. If you have a demo pack, use its own [uninstaller](install/README.md) instead.

SteamVR [eye tracking](runtime/README.md#steamvr-eye-tracking) sharpens the view when available and permitted. Apps receive no gaze coordinates. Screenshots and mirrors can show the sharp region. Controllers work without a hand tracker. Trackers such as Frametop can provide hands through the [open feed](hands/README.md).

## What works

- Windows, volumes and mixed immersive spaces, several apps at once, each hiding what's behind it.
- [Dicer](samples/README.md#dicer), Apple's [Hello World](samples/HelloWorld/README.md) and [five examples](samples/README.md) from this project.
- Pointing with SteamVR's laser from a controller or a hand; touching, pressing and pinching with tracked hands.
- Physics and collisions (Jolt), hand anchors, models from USD, USDZ and glTF files.
- Hands that push things, hold them up and pick them up, for any app to use ([kit/README.md](kit/README.md)).

The [SDK coverage notes](DESIGN.md#the-swift-sdk) list partial implementations. Some calls compile with no visible effect, including toolbars and sheets. Text entry, UIKit views, media playback, external Swift packages and room sensing are common porting obstacles. Full immersion and Metal renderers are outside this preview.

In a [survey of 126 Xcode projects](tools/COUNT.md), 20 passed a debug build with resources omitted. The survey did not run the apps. Use the importer on your own project and test its behavior before planning a release.

## Port your app

Work in a FrameSpace source checkout on Steam Frame. The SDK comes with the source. The build scripts use Podman and need network access to fetch dependencies on the first build. Start by inspecting the Xcode target. Use only projects and dependencies you trust.

```sh
tools/port.py look /path/to/MyApp.xcodeproj
podman build -t localhost/framespace-sdk -f sdk/Containerfile sdk
sdk/build.sh
tools/port.py check /path/to/MyApp.xcodeproj build/port/MyApp
```

Review `build/port/MyApp/report.json` for missing files, stand-ins and compiler diagnostics. [The importer](tools/README.md) works on generated copies, strips previews and rewrites visionOS conditionals. Keep edits in your own sources because regenerating the package can replace those copies. Check that the expected target, code paths and assets made it through.

Once the debug build passes, make a release bundle. Use the executable name printed by the bundler in the second command. This example assumes the runtime above is installed.

```sh
samples/bundle.sh build/port/MyApp
"$HOME/.local/share/framespace/bin/framespace-open" "$PWD/build/port/MyApp/.build/bundle/MyApp"
```

Ship the whole bundle, including its libraries and resources. Provide a launcher or menu entry that passes the absolute executable path to `framespace-open`. Test from outside the checkout, with a second app open, after closing and reopening, and on the headset. See the [release checklist](RELEASE.md) for what to verify.

## Try a known port from source

With the SDK built as above, use the checkout's server to try [Dicer](samples/README.md#dicer). Its script verifies a pinned upstream archive and seven models. This path works without installing the runtime.

```sh
runtime/build.sh
samples/Dicer/build.sh
python3 -B tests/test_space_dicer.py -v
samples/run.sh Dicer
```

To try a second app, run `samples/bundle.sh samples/Shapes` and `samples/run.sh Shapes`. With no headset on, `runtime/build/framespace --headless OUT.png` draws to a picture ([runtime guide](runtime/README.md)). The optional [demo pack](install/README.md) built by `./pack.sh` includes apps and menu entries.

## Where things are

| Folder | What's in it |
|---|---|
| `runtime/` | The server, and its tests ([runtime/README.md](runtime/README.md)) |
| `sdk/` | The Swift package apps depend on, its C libraries, and the SDK container |
| `kit/` | What apps that play with hands would each write again: hands that push things and pick them up ([kit/README.md](kit/README.md)). It builds for Vision Pro too |
| `samples/` | Seven apps, and the scripts that bundle one and open it |
| `install/` | Standalone runtime installer and demo pack scripts |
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
