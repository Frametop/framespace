# Hello World: Apple's sample for Vision Pro

Apple's [Hello World](https://developer.apple.com/documentation/visionos/world), the sample Apple ships to show what a visionOS app is made of, rebuilt for the Frame. Its Swift and its models are Apple's own, unchanged: `fetch.sh` gets them from [a mirror](https://github.com/XRealityZone/Apple_HelloWord) at a pinned commit into `Apple/` here, which isn't committed (`Apple/LICENSE.txt` is its license). Two things are taken out so it builds without Xcode: the `#Preview` blocks, and the Earth's 4K clouds and bumps, which the SDK doesn't draw.

## Opening it

On the Frame, with SteamVR on: **Hello World (Vision Pro)** in the menu (the desktop's, the SteamVR dashboard's list of programs, or the Frametop menu's *Recorders and tools*) once `run.sh HelloWorld menu` has put it there, or

```
samples/run.sh HelloWorld
```

It opens in front of you. Point at something and pull the trigger to press it (a controller, the gaze pointer or a hand's ray), or press it with a fingertip. The bar under a window moves it, and the dot beside the bar closes it. Closing the main window ends the app.

Building it, once and after a change to the SDK:

```
samples/HelloWorld/fetch.sh
samples/bundle.sh samples/HelloWorld
samples/run.sh HelloWorld menu        # the menu entry; menu-remove takes it out
```

framespace has to be built too (`runtime/build.sh`).

## What there is to try

| In the app | What it does | Where it's made |
|---|---|---|
| The first window | Three cards, over the Earth from space | `Apple/World/Modules/` |
| Planet Earth, **View Globe** | A 60 cm globe in a volume of its own: drag to turn it. The buttons under it: sunlight, poles, turning, and the Earth's tilt by the time of year. | `Apple/World/Globe/`, `Apple/World/Entities/EarthEntity.swift` |
| Objects in Orbit | A satellite, the Moon or a telescope in 3D inside the window: drag to turn it, the picker changes it | `Apple/World/Orbit/OrbitDetail.swift` |
| Objects in Orbit, **View Orbits** | An immersive space: the Earth in the room, with a satellite and its trail, and the Moon, going round it. Drag the Earth to move it. | `Apple/World/Orbit/Orbit.swift` |
| The Solar System, **View Outer Space** | An immersive space: a big Earth ahead of you, with what orbits it. The window becomes its controls. | `Apple/World/Solar System/` |

`Apple/World/WorldApp.swift` is the app itself: one `WindowGroup` for the window, one volumetric for the globe, and an `ImmersiveSpace` each for the orbits and the solar system.

## What's different from a Vision Pro

- Every immersive space is a mixed one: the room stays in view. Solar System asks for a full one, so its sky of stars doesn't show, and neither does the Sun, which is 700 m off (framespace draws 20 m).
- Solar System's controls keep the window's glass behind them.
- Nothing is animated between two states: a window's content changes at once.
- Pinching with two hands to make the globe bigger does nothing.
- SteamVR's dashboard covers the app while it's open.
