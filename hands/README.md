# Hands

FrameSpace draws no hands and tracks none. It takes the wearer's hands from a hand tracker, lets them touch, press and pinch what the apps show, and tells the tracker what's round each hand so the tracker can hide its drawn hand behind things.

## How hands get in

| Way | Where | Works when |
| --- | --- | --- |
| The open feed | `hands/frametop/` | Always: two files a tracker writes, read 90 times a second |
| SteamVR's hand skeletons | `hands/steamvr/` | Only while SteamVR gives apps input (below) |

`framespace --hands-from auto|feed|steamvr` picks one. `auto`, the default, takes the feed while a tracker publishes it and SteamVR's skeletons otherwise. The status line says which is in use (`hands from feed`, `hands from steamvr (...)`, `hands from none (...)`).

### The open feed

A tracker writes `/run/user/UID/frametop-hands/hands` and `gestures`: 21 joints a hand in the head's frame at the moment the cameras saw them, with a skeleton and pinches. [fh_hands.md](frametop/fh_hands.md) and [fh_gestures.md](frametop/fh_gestures.md) are the contract, and the two headers beside them the C layout, with nothing else to include. Frametop's tracker writes it today. It's the way to give FrameSpace hands with the cameras' own timing, and the one that works whatever SteamVR is showing.

### SteamVR's skeletons

Any tracker that shows its hands to SteamVR as controllers with a skeleton (Frametop's hand controllers, UmeFrame's `fht_hand` devices) can be read with no code of its own: `hands/steamvr/input.h` reads both skeletons through SteamVR's input system, `hands/steamvr/bones.h` turns them into the feed's joints, and `hands/steamvr/pinch.h` finds the pinches. A tracker whose devices have a controller type of their own needs a bindings file in `hands/steamvr/actions/` (two lines, as the ones there).

**SteamVR holds these back most of the time on the Frame.** It gives no app any input while its dashboard is open or its lasers are on, and its lasers are on whenever a window that takes them is in sight, which the shared space's own windows are. Measured on 2026-12-11: with a faked hand held up, no skeleton reached an overlay with the dashboard open, with it closed and Frametop's panels up, or with Frametop stopped and one of FrameSpace's windows up. So a tracker that only talks to SteamVR reaches FrameSpace's 3D things only while no window is shown. A tracker that should work everywhere writes the feed.

## What a tracker is told

`hands/solids/handsolids.h`: each time what's near a hand changes, FrameSpace sends the tracker's drawing program the shapes round that hand, in the room. A tracker that draws hands leaves out the parts behind them (`hands/solids/handfront.h` is the test Frametop's ft-handview uses). A tracker that ignores it draws its hands over everything. With each list comes `hands/solids/handpose.h`: how each hand's picture is to bend so it stops at those things, as moves of its joints in the palm's own frame. A tracker lays them on its own pose, or draws its hands as tracked.
