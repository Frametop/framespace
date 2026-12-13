# FrameSpace 0.1 developer preview

The release target is Steam Frame on ARM64 SteamOS VR. The supported developer workflow builds from Swift source on the Frame with Podman. Users only need the native runtime and an app. See the [quick start](README.md) for each path.

## Distribution

- **Headset owners** get `FrameSpaceInstaller.flatpak` and `SHA256SUMS`. The installer includes the server, launcher, SteamVR action files and notices. Once GNOME Platform 51 is installed, the installer itself works offline. It has access to the FrameSpace data directory, with no network or host command permission. The installed runtime and apps run natively outside the sandbox.
- **Developers** use the matching GitHub source archive or checkout. It includes the SDK sources, container recipe, importer, bundler and tests. Pin the version used to build each app. Use trusted source projects. Any generated Linux executable runs with the user's permissions.
- **Apps** ship independently. Keep a bundle's executable, `lib` and resource folders together. Use an executable name starting with an ASCII letter followed by letters, digits, underscores or hyphens. Keep app files outside the runtime prefix. Provide an app launcher, removal instructions and the supported runtime version. Review distribution terms and notices for Swift libraries, native dependencies, code and assets before sharing a binary. The demo pack is optional and outside the runtime release.

## Build a candidate

Use a clean checkout on a Frame. Install the GNOME 51 platform for the system before the isolated smoke test. The smoke test also uses Xvfb. Use the SDK container build command in the [quick start](README.md#port-your-app) first.

```sh
export FT_BUILD_JOBS=2
install/flatpak/build.sh 0.1.0-rc.1
appstreamcli validate --no-net install/flatpak/installer.metainfo.xml
(cd build/flatpak && sha256sum -c SHA256SUMS)
install/flatpak/smoke.sh
```

The smoke test installs the bundle into a temporary Flatpak user directory, uses the GTK controls to install and reinstall, runs the installed server's stereo quality checks and removes the runtime. It leaves the usual user installation alone. After building Dicer, run `install/flatpak/smoke.sh --dicer` to exercise the installed server with the upstream port. Skipped interaction tests fail this check.

For a manual install, open the bundle in Discover or run the following commands from the directory containing the downloads. Check that the files came from the intended release. A checksum from the same release verifies consistency only.

```sh
sha256sum -c SHA256SUMS
flatpak install --user --bundle --or-update ./FrameSpaceInstaller.flatpak
flatpak run io.github.frametop.FrameSpaceInstaller
```

## Before publishing

1. Rebuild the SDK container and run the [test suites](README.md#tests) and the Dicer build from a clean tree. Inspect skips. Require the two Dicer tests to execute. Use the [importer guide](tools/README.md) to port a separate project. Compare target membership, conditional branches, resources and dependencies with the original. Verify interactions, scrolling, text and lifecycle manually wherever the SDK only implements part of an API.
2. Test a new user installation on a stock Frame without Frametop or an SDK. Check the initial GNOME download, controller input, two apps sharing one server, app restart, idle shutdown, runtime replacement and removal. Repeat the optional Frametop handoff. Check that existing apps and Frametop survive removal. For a demo pack, use its own uninstaller.
3. Build again with `install/flatpak/build.sh 0.1.0` at the intended release commit, rerun the smoke and checksum checks and record the commit and digest. Review source, licensing and release notes before public distribution. Keep the SDK and native app bundles out of the installer.
4. For the Frametop integration, the first public **stable** GitHub release in `Frametop/framespace` needs a tag such as `v0.1.0` and both files from `build/flatpak/` named exactly `FrameSpaceInstaller.flatpak` and `SHA256SUMS`. Drafts and prereleases are excluded from the shortcut. Verify the published download with the Frametop installer before distributing that build. Frametop and FrameSpace have separate release schedules.

If an update fails, close the apps, allow the server to exit and rerun the previous installer bundle. An existing demo pack keeps its apps and menu entries during a runtime update. To diagnose a launch failure use `journalctl --user -t framespace-app`. Review logs for personal information before sharing them.
