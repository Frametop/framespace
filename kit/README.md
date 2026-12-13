# FrameSpace's kit (`kit/`)

What apps that play with hands would each write again, written once. It's a Swift package beside the SDK ([../sdk/Package.swift](../sdk/Package.swift)), in modules of FrameSpace's own names.

Its sources call Apple's public RealityKit API and nothing else. So the kit builds for Apple Vision Pro against Apple's RealityKit as it is, and for the Frame against FrameSpace's SDK, and an app that uses it runs on both. It hasn't been built with Xcode yet: that claim rests on the API it calls, as the samples' does.

## FrameSpaceHands

Hands that things bump into and rest on, and that pick things up. [Blocks](../samples/Blocks/) plays with them.

```swift
import FrameSpaceHands

extension CollisionGroup {
    static let things = CollisionGroup(rawValue: 1 << 1)
    static let fingers = CollisionGroup(rawValue: 1 << 2)
}

// what hands can pick up says so, with the box their fingers close on
thing.components.set(HoldableComponent(size: [0.045, 0.045, 0.045]))

let hands = PlayHands(group: .fingers, meets: .things)
hands.add(to: root)                                   // the things are under root too
hands.picked = { thing in ... }
hands.dropped = { thing in ... }
_ = content.subscribe(to: SceneEvents.Update.self) { hands.update($0.deltaTime) }
```

The app asks for the hands as any visionOS app does (`SpatialTrackingSession` with `.hand`); until the viewer allows them the hands are nowhere.

| | What it is |
|---|---|
| `PlayHand` | One hand: a ball at each joint and a box for the palm, as kinematic bodies anchored to the hand. They push what's in their collision mask and hold up what lies on them. A thumb and a finger that come together on nothing go through things, so what they're about to pinch isn't squirted out from between them. It can be used alone. |
| `PlayHands` | Both hands, and the thing each holds. A thumb and a finger (index or middle) on two sides of a thing that face apart hold it: it turns kinematic and goes and turns with the palm. Once the fingers open past its sides it's dynamic again, and goes on as fast as the hand was going. |
| `HoldableComponent` | Marks an entity that hands pick up, with its box's size in its own space. |
| `HandPartComponent` | On each of a hand's bodies, so a `CollisionEvents.Began` with one is a hand touching a thing. |

A pinch picks a thing up too, through the app's own gesture, since the gesture says which thing was pinched. The app's `DragGesture().handActivationBehavior(.pinch)` calls `hands.pinch(thing, at:)` when it begins and `hands.letGo(thing)` when it ends (`samples/Blocks/Sources/TableView.swift`). `pinch` answers false when no hand is at that point, which is a laser's pull on the Frame.

For a tool that stays in a fist, set `HoldableComponent(size: size, powerGrip: true)`. Three curled fingers and a palm within 65 mm of its box can take it. Once held, even by a pinch, the tool waits for an open hand for 240 ms or two seconds out of view. Use `hands.tracks(tool)` to avoid treating the correction after a tracking gap as a throw. The [power grip rules](Sources/FrameSpaceHands/PowerGrip.swift) are separate from the default fingertip rules.

The default rules of holding are in `Sources/FrameSpaceHands/Grip.swift`, with the lengths they were tuned to in the headset: how near a side a fingertip is to be on it (18 mm from its middle), how far the fingers open to let go (14 mm more than the closest they've been, and 3 mm past the thing's sides), and for how long a hand that isn't seen keeps what it held (half a second).

Open: a thing is held as its box, whatever its shape, and by two fingers only (not in a fist, nor between two hands).

## Using it

In an app's `Package.swift`, beside the SDK:

```swift
dependencies: [.package(path: "../../sdk"), .package(path: "../../kit")],
...
dependencies: [..., .product(name: "FrameSpaceHands", package: "kit")],
```

In Xcode, for Apple Vision Pro, add this folder as a local package and `FrameSpaceHands` to the app's target.

## Tests

```
kit/test.sh     # the rules of holding, in the SDK container
```

The hands themselves are tested through Blocks on a headless server, with the testbench's fake fingers (`tests/test_space_blocks.py`, `tests/test_space_stacking.py`).
