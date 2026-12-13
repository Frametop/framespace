# Port a Vision Pro app

`tools/port.py` reads an Xcode project and generates a [Swift package](../samples/README.md#your-own-app) for Steam Frame. It reads `project.pbxproj` directly, so you can inspect the project without a Mac or Xcode.

## Start with one target

Run these commands from the FrameSpace checkout. Replace `PROJECT` with a `.xcodeproj` path or its parent folder. Add `--target NAME` if the project has several app targets.

```sh
tools/port.py look PROJECT
tools/port.py check PROJECT build/port/MyApp
```

**Look** lists the project contents and likely obstacles without compiling. **Check** generates a package and runs a debug build. It needs the [SDK container and libraries](../README.md#port-your-app).

To generate the package without compiling, use `tools/port.py make PROJECT [OUT]`. Both `make` and `check` default to `build/port/NAME`. Keep both the output and any `--scratch` folder inside the checkout so the container can see them. Regenerating it can overwrite edits to the copies.

## Read the results

| File in the output folder | What to check |
|---|---|
| `report.json` | Target, build result, included resources, missing files, stand-in modules and diagnostic locations |
| `build.log` | Compiler output, including errors in dependencies |
| `port.json` | Which originals the generated files came from |

**A passing check means the debug build compiled.** Compare the assets and code paths with the original app. Some [SDK calls](../DESIGN.md#the-swift-sdk) compile without visible behavior. Build a release bundle and test it on the Frame.

For an example, [Dicer's build script](../samples/Dicer/build.sh) imports a pinned project, verifies seven models and bundles the app. Its [interaction test](../tests/test_space_dicer.py) runs outside the source tree, checks both eyes and rolls the die.

## What gets copied

- **Sources.** The importer uses the selected target's Swift files, including Xcode 16 synchronized folders and exclusions it recognizes.
- **Resources.** It copies models, pictures, asset catalogs and Reality Composer Pro `.rkassets`.
- **Local packages.** It makes a target for each folder under `Sources`. It infers dependencies from the layout, so complex `Package.swift` arrangements can fail.
- **Settings.** It reads the Swift version and checks the property list for permissions such as room sensing, camera and microphone access.

Remote packages, missing files and non-Swift sources such as Objective-C or Metal need manual review. The importer reports them and leaves them out.

### Changes to generated Swift files

Your originals stay intact. The importer removes Xcode-only `#Preview` blocks and changes `os(visionOS)` to `os(Linux)` so the Linux compiler selects the Vision Pro branch. Check other platform conditions yourself.

The package also supplies imports when needed, including `Observation` for `@Observable`, `Combine` for `ObservableObject` and `FoundationNetworking` for URL loading.

## Fix build errors

Start with a failing local package. The compiler can stop there before it reaches your app. Rerun `check` after each fix because one error in a SwiftUI expression can hide others.

| Report entry | What it means |
|---|---|
| Module | An import is missing. An empty module in `Stubs/` lets the compiler report uses of that API. |
| Type or function | The compiler can't resolve a name in scope. |
| Member | The type lacks a member. A missing method on a view can appear as `View.method`. |
| Attribute or macro | A declaration uses an unrecognized attribute or macro. |
| Call | The name exists, but the available arguments differ. |
| Other | Read the compiler message and source location. |

## Compare several projects

```sh
for p in ~/src/*/; do
    tools/port.py check "$p" "build/port/count/$(basename "$p")" \\
        --sources-only --scratch build/port/.scratch
done
tools/port.py count build/port/count/*/report.json
```

`--sources-only` substitutes a placeholder for resources. `--scratch` reuses build output across checks. [The survey](COUNT.md) ranks gaps by the number of affected apps. These builds can't verify assets or interactions.

## Troubleshoot movement with anchor.py

For a walk away from the Blocks table and back, use a [runtime trace](../runtime/README.md) from a mode that permits tracing.

```sh
python3 tools/anchor.py --radius .447 FILE
```

The table radius is 0.447 m. The trace rounds radii, so another object of the same size can confuse the match. The tool skips missing or ambiguous matches. Check the largest jumps during overlay changes and how often the nearer eye came within 25 cm of the visible plane. These are estimates from recorded poses and a compositor deadline. Keep motion traces private.

## Tool internals

In `tools/porting/`, `pbx.py` parses the project file, `xcode.py` resolves targets, `sources.py` transforms copies and `package.py` writes the package. `diagnose.py` runs the build and reads errors. `report.py` formats and counts results. [Porting tests](../tests/test_port.py) cover the importer and diagnostics without a full build.
