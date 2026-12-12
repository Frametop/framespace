# Tools (`tools/`)

## `port.py`: an app for Apple Vision Pro, from its Xcode project

An app for the Frame is a Swift package on the SDK ([../samples/README.md](../samples/README.md#your-own-app)). An app for Vision Pro is an Xcode project. `port.py` reads the one and writes the other, builds it, and says what the app uses that the SDK doesn't have yet.

```
tools/port.py look  PROJECT             # what's in it, with no build
tools/port.py make  PROJECT [OUT]       # the Swift package, in build/port/NAME unless OUT says
tools/port.py check PROJECT [OUT]       # make it, build it in the SDK container, list what's missing
tools/port.py count REPORT.json...      # what several apps miss, the most-needed first
```

`PROJECT` is a `.xcodeproj` or the folder one is in, and `--target NAME` picks the app when it has several. It needs nothing of Xcode's and no Mac: it reads `project.pbxproj` itself. `check` needs the SDK container and the SDK's libraries (`sdk/build.sh`), and builds for a minute or more.

A successful `check` means the debug build passed. The JSON records the target, whether resources were omitted, the included resource paths and the source locations for each diagnostic. Check the list of missing files and stand-in modules before trying a release build. The compiler cannot tell whether an interaction works.

For a complete example, [Dicer's build script](../samples/Dicer/build.sh) downloads a pinned visionOS project, imports it, compares the seven models with the originals and produces a release bundle. [The interaction test](../tests/test_space_dicer.py) starts it outside the source tree, checks both eyes and presses the roll button.

### What it takes from the project

- **The app's Swift files**: the ones the target lists, or everything in the folders Xcode 16 keeps in step with the disk, less what the project takes out.
- **What goes in its bundle**: models, pictures, asset catalogs, Reality Composer Pro's `.rkassets`. Each is copied whole, as Xcode puts it in the app.
- **Packages beside the project**, such as the `RealityKitContent` package Xcode makes: each folder in its `Sources` becomes a target.
- **Its settings**: the Swift version, and the Info.plist, for what it warns about before building.

It warns of what it can't bring: a package the project fetches (its sources would have to build on the SDK too), code that isn't Swift (Metal shaders, Objective-C), files the project names that aren't there, and an app that asks for the room's shape, the cameras or the microphone.

### What a copy changes

The package holds copies. The app's own files aren't touched, and `port.json` in the package says which file each copy is of. A copy differs in two ways, both counted in what the tool prints:

- **`#Preview` blocks are taken out.** It's a macro only Xcode has.
The package also gives every file the modules it would otherwise have to import, since Apple's Foundation holds or passes on what's in them and Linux's doesn't: `Observation` (`@Observable`), `Combine` (`ObservableObject`), and `FoundationNetworking` (`URLSession`, `URLRequest`) when the app loads URLs.

- **`os(visionOS)` becomes `os(Linux)`.** The Swift compiler answers `#if os(visionOS)` by what it builds for, which here is Linux, so an app that asks would get its iPhone or Mac code. The copy says yes instead. This is the one place an app's sources can't be built as they are: see "Open" below.

### How it finds what's missing

It builds the package and reads the compiler's errors. So the list is what the SDK lacks for this app as the compiler sees it, not a guess from names:

| Listed as | The compiler said |
|---|---|
| Modules the Frame has no module for | the app imports it. An empty module stands in (`Stubs/`), so the build goes on and names what's used from it |
| Types and functions the SDK doesn't have | `cannot find 'X' in scope` |
| Members the SDK's types don't have | `value of type 'T' has no member 'm'`: listed as `T.m`, with `some View` as `View`. A member one of the app's own types lacks is listed under what that type says it is (`struct Card: View` gives `View.m`) |
| Attributes and macros | `unknown attribute`, `no macro named` |
| Calls the SDK's version doesn't take | the SDK has the name, with other arguments |
| Other errors | the rest, in the compiler's words |

Limits to know:

- The compiler stops at the first thing it can't make sense of in each expression, and SwiftUI code is long expressions. So the list is a floor: more shows once these are there.
- When a package beside the app doesn't build, the app that imports it isn't looked at.
- It says what doesn't build, not what builds and does nothing ([../DESIGN.md](../DESIGN.md#stages) lists those).

### Many apps at once

`check` writes `report.json` beside the package. `count` adds several up, by how many apps need each thing: that's the order to add them to the SDK in. [COUNT.md](COUNT.md) is the count over 126 open-source projects.

```
for p in ~/src/*/; do tools/port.py check "$p" "build/port/count/$(basename "$p")" --sources-only --scratch build/port/.scratch; done
tools/port.py count build/port/count/*/report.json
```

`--sources-only` leaves the apps' models and pictures behind (the build doesn't need them; a note stands in, so a target that had a bundle still has one), and `--scratch DIR` has every check build into one folder, so the SDK is compiled once and not once an app.

### Open

- `os(visionOS)`: a copy has to change it. The other way is to build with a Swift toolchain that takes visionOS as its target and FrameSpace's modules as its SDK; not tried.
- A package the project fetches isn't brought in.
- A package beside the project is read by its folders, not its `Package.swift`: targets that depend on each other in other ways than "the product's target uses the rest" won't build.

Its parts are in `tools/porting/`, one job each: `pbx.py` reads the project file's format, `xcode.py` what the project says, `sources.py` what a copy changes, `package.py` writes the package, `diagnose.py` builds and reads the errors, `report.py` prints and counts. `tests/test_port.py` covers all but the build.

## `anchor.py`: how steady the picture was

Reads a trace of what framespace drew and from where (`framespace --trace FILE`), and says how far off it looked. [../runtime/README.md](../runtime/README.md) has when to use it.

For a walk away from the Blocks table and back, run `python3 tools/anchor.py --radius .447 FILE`. The trace stores rounded radii. The current table has a radius of 0.447 m. The filter skips samples with a missing or ambiguous match. Check the worst jumps during overlay changes and how often the nearer eye came within 25 cm of the visible plane. These are estimates using recorded poses and a compositor deadline. A different object of the same size can invalidate this comparison. Keep motion traces private.
