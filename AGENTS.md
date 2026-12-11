# Working on FrameSpace

Rules for people and coding agents changing this repo. [README.md](README.md) says what FrameSpace is, [DESIGN.md](DESIGN.md) how it's built and why, and [runtime/README.md](runtime/README.md) how to run the server.

## What goes where

- **What an app gets comes from the server, the SDK or the kit**, never from code in a sample. A sample is a test case. If Blocks needs something another app would need too, it goes in `runtime/` or `sdk/`, or in `kit/` when it's something an app writes itself on visionOS.
- **A sample's sources stay a visionOS app's**: Apple's public SwiftUI, RealityKit and ARKit API and the kit's, no `#if os(Linux)`, nothing else of FrameSpace's own. The same files should go in an Xcode target.
- **The kit (`kit/`) is what apps would each write again**, in modules of our own names. Its sources call Apple's public API only, with no `#if os(Linux)` and nothing from `sdk/` that Apple's frameworks don't have, so the kit builds for Vision Pro too and an app that uses it runs on both. The rules a hand follows there were tuned in the headset: change a length in `kit/Sources/FrameSpaceHands/Grip.swift` only with a headset test.
- **The SDK is written from Apple's public documentation.** Never copy from Apple's SDK, headers or sample code into `sdk/`.
- **FrameSpace draws no hands.** A hand's look and its tracking are its tracker's. The server says what's round each hand (`hands/solids/`), and takes hands in (`hands/`).
- **No dependence on Frametop.** It has to run on a Steam Frame as it comes. Working with Frametop is through what's in `hands/` and SteamVR, and a change to `hands/solids/` or `hands/frametop/` needs the matching change in Frametop.

## Building and testing

- Build in the SDK container (`sdk/Containerfile`). The build scripts start it themselves (`scripts/in-sdk.sh`). Output goes in `build/` next to the sources, and `.build/` for Swift.
- Pin every input: the base image by digest, fetched sources by commit and sha256 (`scripts/openvr.sh`, `scripts/stb.sh`, `scripts/modeldeps.sh`, `sdk/build.sh`).
- Before calling a change done: `runtime/test.sh`, `python3 -m unittest discover -s tests -p 'test_*.py'`, and `sdk/test.sh` when the SDK changed, and `kit/test.sh` when the kit did. A new test that needs no headset goes in one of those.
- Docs name files that exist (`tests/test_doc_links.py`).

## The headset may be in use

A Steam Frame is someone's personal headset, and they may be wearing it.

- Don't kill or restart `steam`, `vrserver`, `vrcompositor` or the gamescope session without asking.
- No host `sudo`, `steamos-readonly disable`, pacman installs or reboots without approval.
- Builds are heavy for a headset: keep them to a few cores (`FT_BUILD_JOBS`), fewer while it's worn.
- Write only inside the repo and `/tmp`. `samples/run.sh NAME menu` puts a menu entry in `~/.local/share/applications`, and `menu-remove` takes it out. `install/install.sh` writes its prefix (`~/.local/share/framespace`) and menu entries there, and lists them for `install/uninstall.sh`: when it starts writing anything else, the uninstaller takes that away too, and `tests/test_install.py` checks both. Install for real only when asked: try a pack with `--prefix` under `/tmp` and `--no-menu`.

## Names

The project is FrameSpace. Its server is `framespace`, and its sockets `@framespace` and `@framespace_app`. The C libraries and the Swift package still carry their first names (`libftspace`, `ft_`, `FTSpace`).
