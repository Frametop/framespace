# Releasing FrameSpace 0.1

**Target** · Steam Frame running ARM64 SteamOS VR. See the [quick start](README.md) to install the runtime or port an app.

## What ships

| Audience | Download | Contents |
|---|---|---|
| Headset owners | `FrameSpaceInstaller.flatpak` and `SHA256SUMS` | Native server, launcher, SteamVR actions and notices |
| Demo players | `FrameSpaceDemo-vVERSION.tar.gz` and its `.sha256` | The runtime with Blocks, Dicer and FishSlop AR ([install/README.md](install/README.md)) |
| Developers | Matching source archive or checkout | SDK, container recipe, importer, bundler and tests |
| App users | A separate app bundle from its developer | Executable, libraries and resources |

The installer works offline once GNOME Platform 51 is available. It can write to the FrameSpace data folder and has no network or host command permission. Installed apps and the server run **outside the Flatpak sandbox** with the user's permissions. Build and run only trusted projects.

## Build a candidate

On a clean Frame checkout, [build the SDK container](README.md#port-your-app). The isolated test needs Xvfb and a system installation of GNOME Platform 51.

```sh
export FT_BUILD_JOBS=2
install/flatpak/build.sh 0.1.0-rc.1
appstreamcli validate --no-net install/flatpak/installer.metainfo.xml
(cd build/flatpak && sha256sum -c SHA256SUMS)
install/flatpak/smoke.sh
```

The test uses the installer buttons in a temporary home directory. It installs, reinstalls, checks stereo rendering on the native server and removes the runtime.

After [building Dicer](README.md#try-a-known-port-from-source), run `install/flatpak/smoke.sh --dicer`. Both interaction tests must run. A skip fails this check.

## Test the download

Open the Flatpak in Discover or run these commands in the download folder. Confirm the source first. The checksum verifies that the files match each other.

```sh
sha256sum -c SHA256SUMS
flatpak install --user --bundle --or-update ./FrameSpaceInstaller.flatpak
flatpak run io.github.frametop.FrameSpaceInstaller
```

Choose **Install runtime**. See [removal instructions](README.md#remove-framespace) to clean up after testing.

## Before publishing

- [ ] Rebuild the container from a clean checkout. Run the [test suites](README.md#tests), inspect skips and run the Dicer check above.
- [ ] [Import another project](tools/README.md). Compare target files, conditional branches, resources and dependencies with Xcode. Check text, scrolling, input and reopening on the headset.
- [ ] On a stock Frame without the SDK, test the first GNOME download, controller input, two apps on one server, restart, idle shutdown, update and removal. Confirm separate apps survive.
- [ ] Build the demo pack at the release commit: `samples/bundle.sh samples/Blocks`, `samples/bundle.sh samples/FishSlopAR`, `samples/Dicer/build.sh`, then `./pack.sh Blocks Dicer FishSlopAR`. Upload `build/FrameSpace-vVERSION.tar.gz` as `FrameSpaceDemo-vVERSION.tar.gz` with a `.sha256` file. Test the demo pack separately. Check that its uninstaller removes the bundled apps, runtime and menu entries.
- [ ] Add the release's changes to [CHANGELOG.md](CHANGELOG.md). Review sources, licenses and release notes. Build `install/flatpak/build.sh 0.1.0` at the release commit. Repeat the checksum and smoke tests. Record the commit and digest.

## Publish on GitHub

For a stable [FrameSpace release](https://github.com/Frametop/framespace/releases), use a tag such as `v0.1.0`. Upload both files from `build/flatpak/` with their exact names.

- `FrameSpaceInstaller.flatpak`
- `SHA256SUMS`

Download both published files and repeat [the install check](#test-the-download).

## Shipping an app

- Pin the SDK version and document which runtime your app supports.
- Start the executable name with an ASCII letter. Use only ASCII letters, digits, underscores and hyphens.
- Keep the executable, `lib` and resources together outside the runtime directory. Include a launcher and removal instructions.
- Review the distribution terms and notices for Swift libraries, native dependencies, code and assets before sharing binaries.

## Troubleshooting

**Failed update?** Close apps, wait for the server to exit and rerun the previous installer. A runtime update preserves an existing demo pack's apps and menu entries.

**App won't open?** Run `journalctl --user -t framespace-app`. Review logs for personal information before sharing.
