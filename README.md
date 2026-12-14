# FrameSpace

FrameSpace runs apps ported from Apple Vision Pro on **Steam Frame (ARM64 SteamOS VR)**. Windows and 3D objects share the same space in SteamVR Home.

> [!WARNING]
> **FrameSpace is an early experimental project.** Expect bugs, missing features and breaking changes. Please [report bugs](https://github.com/Frametop/framespace/issues/new?template=bug_report.md) and [request features](https://github.com/Frametop/framespace/issues/new?template=feature_request.md) through [GitHub Issues](https://github.com/Frametop/framespace/issues).
>
> Contributions and pull requests are welcome.

**0.1 developer preview.** Porting requires Swift source. IPA files won't run. The SDK supports a subset of SwiftUI, RealityKit and ARKit.

- **Headset owners** · [Install](#install-the-runtime-on-steam-frame) or [remove FrameSpace](#remove-framespace)
- **Developers** · [Check compatibility](#what-works), [port an app](#port-your-app) or [try Dicer](#try-a-known-port-from-source)
- **Publishers** · [Ship an app](RELEASE.md#shipping-an-app) or [build a release](RELEASE.md#build-a-candidate)

## Install the runtime on Steam Frame

1. Get `FrameSpaceInstaller.flatpak` from [FrameSpace releases](https://github.com/Frametop/framespace/releases) or [build it locally](RELEASE.md#build-a-candidate). Open it in Discover and install **FrameSpace Installer**. The first install may download GNOME Platform 51.
2. Open **FrameSpace Installer** and select **Install runtime**. This installs the native server and launcher. You don't need a password or the developer SDK.
3. Start SteamVR and open a separately installed FrameSpace app. The server starts with the first app and stops ten seconds after the last one closes.

**To try it with apps**, get `FrameSpaceDemo-v0.1.1.tar.gz` from the same release instead. It holds the runtime with Blocks, Dicer and FishSlop AR. Unpack it and run its `install.sh` ([install/README.md](install/README.md)).

**To update**, close FrameSpace apps, wait ten seconds, install the new Flatpak and choose **Replace runtime**. Existing demo pack apps and menu entries stay in place.

## Remove FrameSpace

Close your apps and wait ten seconds. Removing the runtime keeps separate apps and saved hand permissions.

| Installation | What to do | What it removes |
|---|---|---|
| Standalone runtime | Open **FrameSpace Installer** → **Remove runtime…** → **Remove runtime** | Native server, launcher, bindings and version files |
| [Demo pack](install/README.md#remove-the-pack) | Run the installed `uninstall.sh` | Pack runtime, bundled apps and pack menu entries |
| Sample launched from a checkout | Run `samples/run.sh Dicer close` and `samples/run.sh Dicer menu-remove`, substituting the sample name | Stops that sample and removes its menu shortcut |

**Remove the runtime first**, then uninstall FrameSpace Installer in Discover. Already deleted the Flatpak? Reinstall it to access **Remove runtime**.

<details>
<summary>Remove installer data and check what stays behind</summary>

For a per-user install, this command removes the Flatpak and its private data. Run it in place of the Discover step, after removing the runtime.

```sh
flatpak uninstall --user --delete-data io.github.frametop.FrameSpaceInstaller
```

- **Apps and developer files.** Remove independent apps through their own installers. Your source checkout, SDK container and downloads stay where you put them.
- **Hand permissions.** To reset saved choices for every app, remove `~/.config/framespace/permissions.json` after closing the apps. A custom `FRAMESPACE_PERMISSIONS` path overrides this location.
- **Runtime folder.** Remove `~/.local/share/framespace` only if empty. Session files such as eye tracking overrides clear at logout.
- **SteamVR settings.** Uninstalling leaves **Enable global input from overlays** unchanged, even if FrameSpace turned it on for hand tracking.

</details>

## What works

| Feature | Supported in this preview |
|---|---|
| Shared space | Multiple windows, volumes and mixed immersive spaces with shared depth |
| Input | Controller pointing, tracked touches, presses and pinches |
| 3D | USD, USDZ and glTF models, Jolt physics, collisions and hand anchors |
| Examples | [Dicer](samples/README.md#dicer), [Hello World](samples/HelloWorld/README.md), [FishSlop AR](samples/FishSlopAR/) and [five more samples](samples/README.md) |

Controllers work without a hand tracker. Compatible trackers can provide hands through the [open feed](hands/README.md). The optional [hands kit](kit/README.md) lets apps push, hold and pick up objects.

Drawn hands stop at an app's solid things instead of going through them. An app that wants them to pass through sets `FrameSpace.handsStopAtThings = false`. This is FrameSpace-only, so wrap it in `#if os(Linux)` when the app also builds for Apple Vision Pro. See [DESIGN.md](DESIGN.md#hands-and-depth).

[SteamVR eye tracking](runtime/README.md#steamvr-eye-tracking) sharpens the view when available and permitted. Apps receive no gaze coordinates. Screenshots and mirrors may show the sharp area.

### Current limits

- Some [SDK calls](DESIGN.md#the-swift-sdk) compile without visible effects, including toolbars and sheets.
- Text entry, UIKit, media playback, remote packages and room sensing often require changes. Full immersion and Metal rendering are outside this preview.
- In a [survey of 126 projects](tools/COUNT.md), 20 passed a debug build with resources omitted. The survey didn't run the apps.

## Port your app

Run these commands from the checkout on Steam Frame. Use trusted sources. The first build downloads dependencies. Keep build output inside the checkout for Podman.

### 1. Inspect the project and build the SDK

```sh
tools/port.py look /path/to/MyApp.xcodeproj
export FT_BUILD_JOBS=2
podman build -t localhost/framespace-sdk -f sdk/Containerfile sdk
sdk/build.sh
```

### 2. Check the app

```sh
tools/port.py check /path/to/MyApp.xcodeproj build/port/MyApp
```

Read `build/port/MyApp/report.json` for missing files, stand-ins and compiler errors. The [importer](tools/README.md) replaces generated copies on each run. Edit your originals. Verify that the selected target, code paths and assets match your Xcode project.

### 3. Bundle and launch

Install the runtime and start SteamVR. In the second command, replace the final `MyApp` with the executable name printed by the first command.

```sh
samples/bundle.sh build/port/MyApp
"$HOME/.local/share/framespace/bin/framespace-open" "$PWD/build/port/MyApp/.build/bundle/MyApp"
```

Executable names must match `[A-Za-z][A-Za-z0-9_-]*`. Launch apps through the same runtime to [share a server](runtime/README.md).

Test the bundle outside the checkout, alongside a second app and after reopening. See the [shipping checklist](RELEASE.md#shipping-an-app).

## Try a known port from source

After building the SDK, try [Dicer](samples/README.md#dicer) with the checkout's server. The build verifies the upstream archive and seven models.

```sh
runtime/build.sh
samples/Dicer/build.sh
python3 -B tests/test_space_dicer.py -v
```

The test uses the Frame's GPU without a wearer. For a live test, start SteamVR and run `samples/run.sh Dicer`. To add a second app, run `samples/bundle.sh samples/Shapes` and `samples/run.sh Shapes`.

## Tests

```sh
runtime/test.sh
sdk/test.sh
kit/test.sh
python3 -m unittest discover -s tests -p 'test_*.py'
```

## Project guide

- [Runtime](runtime/README.md) · Server, stereo rendering and headless testing
- [Swift SDK](sdk/Package.swift) · Swift modules and C libraries
- [Samples](samples/README.md) · Example apps and bundling scripts
- [Tools](tools/README.md) · Xcode import, compatibility reports and motion checks
- [Design](DESIGN.md) · Architecture and protocol
- [Contributor guide](AGENTS.md) · Build and test rules

## License

[MIT](LICENSE). The SDK uses Apple's public documentation and contains no Apple code. The Hello World sample downloads separately under Apple's license.
