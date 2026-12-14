# FrameSpace: design

FrameSpace lets apps written for Apple Vision Pro's Shared Space run on the Steam Frame, in SteamVR's home, and beside Frametop's panels where Frametop runs. The target is an app that puts windows and volumes with real 3D depth into the room. The developer rebuilds it on Linux and it runs. `framespace` is its server (`runtime/`), and `sdk/` what apps build against.

[runtime/README.md](runtime/README.md) covers running framespace and its admin commands. This file records what it has to do, how it's split up, what was measured on the Frame, and what each stage delivers.

## What an app in the Shared Space does

- It declares scenes. A `WindowGroup` is a window: 2D SwiftUI that can have depth (`.offset(z:)`, `Model3D`, `RealityView` inside it). A `WindowGroup` with `.windowStyle(.volumetric)` is a volume: a box of 3D content with a fixed size in metres.
- It describes its 3D content with RealityKit: an entity tree, where entities have transforms, meshes (generated, or loaded from USDZ), materials (`SimpleMaterial`, `UnlitMaterial`, `PhysicallyBasedMaterial`, `ShaderGraphMaterial` from MaterialX) and components (input target, collision, hover effect, opacity).
- It never draws pixels itself, never runs its own shaders, and never sees raw gaze or hand data. The system draws every app together, works out hover and hits, and hands the app semantic events: a tap or a drag on an entity.
- It may open an `ImmersiveSpace`, whose content goes anywhere round the viewer. Here it's always the mixed kind, with the room and the panels still in view, up to 20 m out.
- These are out of scope: the full and progressive immersion styles, ARKit, and anything that needs a scene app. On the Frame those are a SteamVR game's job.

## The split

```
 app (Swift, rebuilt on Linux)
   import SwiftUI, RealityKit         sdk: a clean-room subset of both, over...
   libftspace (C)                     sdk/Sources/CFTSpace: the protocol; CFTSpaceAsset: model files;
                                      CFTSpaceUI: 2D layers drawn with Cairo and Pango
        |  SOCK_SEQPACKET @framespace_app, meshes and textures in memfds
 framespace (render server)           runtime/: scene graph, one shared depth pass, hit testing
        |  SteamVR overlays
 SteamVR home, Frametop's panels
```

- **framespace** owns the GPU work and the input. It holds every app's scene graph and draws them all in one depth pass, so content from different apps hides itself correctly. It hit-tests controllers, gaze and hands against the entities apps marked as input targets, draws hover effects itself, and sends apps only taps and drags.
- **libftspace** is a small C library: connect, make meshes, textures and materials, build the entity tree, commit, read events. Beside it, `libftspace_asset` (`ftspace_asset.h`) loads USD, USDA, USDC, USDZ, glTF and GLB files into meshes, materials, textures and an entity tree, and sends them like anything else the app makes. USD goes through lightusd (tinyusdz's successor, pinned) and its converter to triangle meshes; glTF through cgltf. Files load in the app's process, so a malformed file can only crash that app, not the server, and framespace never opens an app's files.
- **The Swift SDK** provides modules named `SwiftUI` and `RealityKit` (and `simd`) with the subset of each API that Shared Space apps use. `import SwiftUI` and `import RealityKit` then compile unchanged. 2D views are laid out and drawn in the app with Cairo and Pango, and they reach framespace as textures on quads at their z offsets.

> **Open question for the audit:** shipping modules named `SwiftUI` and `RealityKit` is what makes unmodified sources compile. The API surface is written clean-room from public documentation, with no Apple SDK files. Google v. Oracle suggests reimplementing an API is fair use, but that isn't a guarantee. Renaming the modules (and asking developers to change two imports) is the fallback.

## Measured on the Frame (2026-12-05)

- **Overlays are flat to the compositor.** It tests them against each other by depth, pixel by pixel, but only as the planes they are, whatever their sort order (found on 2026-12-10; until then this said they sort by sort order). One overlay per volume (the first version) can't let one app's model pass in front of another's.
- **Projection overlays work.** `SetOverlayTransformProjection` (transform type 8) takes an eye pose and that eye's raw tangents from `GetProjectionRaw`. The Frame's tangents are y-down: eye 0 is `l -1.6591 r 1.2135 t -1.7428 b 1.1611`, and eye 1 is `l -1.2084 r 1.6708 t -1.7101 b 1.1819`. It needs **one overlay per eye**, each showing its half of the texture through `SetOverlayTextureBounds`. With one overlay, the last eye set wins for both eyes. The texture's first row is `fTop`.
- **Projection overlays swim on the Frame (2026-12-13).** A wearer ran FishSlopAR with `--backend projection --side 2048`: the whole scene moved with the head, so a fish couldn't be grabbed. SteamVR did not hold the pictures to the room as it does world-fixed overlays. An offline render of the same matrices (`build/scratch/probe3.cpp`) is correct, so the fault is in how the compositor places or reprojects them, not FrameSpace's maths as far as that shows. The sheet stays the only usable backend.
- **The eye tracker moves the eyes.** `GetEyeToHeadTransform` changes by up to about 0.8 mm per sample, even with a still head. Redraw decisions compare the head pose, not the eyes (`volume::Moved`).

## How framespace draws: the view sheet

[Sharper text and foveated rendering](runtime/FOVEATION.md) covers the opt-in fitted and uniform modes and the conditions for trying a split renderer. The behavior below describes baseline.

The default backend draws everything onto **one world-locked sheet**:

- The sheet is a plane facing the head, through the middle of what's in sight, as big as what the eyes see of every scene and somewhat more (`sheetplan.h`). What is behind you or out of sight doesn't count, and one scene can't make the sheet larger than the field of view plus a margin.
- **How far off it stands** is what decides how much a picture's error shows. The eyes are never quite where a picture was drawn for: the head's pose is predicted, a picture may be seen twice, and the eye tracker moves the eyes. Where they're off by `e`, a thing at `d` seen on a sheet at `D` shifts by about `e * |1/D - 1/d|`. A panel's picture lies on its own plane, so a panel doesn't move at all. Until 2026-12-11 the sheet went through the nearest thing, so one block by the hand made the table and all the others swim. Now `1/D` is the mean of what's in sight's `1/d`, bigger things counting for more. On a recording of a person at the Blocks sample, simulated, the shift in an ordinary frame fell from 0.128 to 0.050 degrees (99th percentile), and the worst as the sheet changed places from 1.24 to 0.31.
- **It stands still** (`standing.h`). A new picture changes only the picture: SteamVR doesn't always take an overlay's place, size and picture in the same frame, and the sheet that moved with each draw jumped and flashed (2026-12-10). It's made bigger when what's seen has outgrown it, in the plane it's in, so that nothing on it shifts. It's stood in another plane only when the viewer has come half as near, gone 2.2 times as far or 0.8 radians round it, or has turned away too far to see through it; and made smaller when it has long been far too big. `--status` counts the times.
- **Turning the head shouldn't move it.** It takes in what's out of sight too, as far as 66 degrees to each side of the middle of it all. Until 2026-12-11 it took in only what the eyes saw and a little more, and wherever there was more than that to see, which was a table and a window from 0.75 to 1.35 m, every small turn of the head outgrew it: it was stood afresh three times a second there, and the viewer saw the blocks jitter. Replaying that viewer's own head, it's stood afresh 45 times in 85 s now and was 140.
- **A desktop screen can cut through the sheet.** SteamVR compares the two planes, so even a block in front of the screen can disappear until the sheet moves. Every 100 ms the server checks SteamVR for visible, flat, world-fixed Frametop screens. On each draw it projects the boxes of foreground objects onto those screens from both eyes. If the sheet would cross the overlap, it brings the sheet forward with 10 cm to spare and fits both eyes again (`runtime/screenfit.h`). The sheet normally starts at least 0.8 m away. This correction can bring it to 0.45 m. It stays there when the overlap ends to avoid repeated changes.
- This favors foreground objects. The whole scene still shares one plane, so something farther away can show over the same screen too. A screen very close to the eyes may still hide a block. Curved screens and floating windows keep SteamVR's usual depth test.
- **It changes places without a jump** (`twosheets.h`, `changeover.h`). Stood afresh, its pictures go up on a second overlay, too small to see, which takes over from the first once SteamVR has surely taken them; the first goes a frame later, so no frame is without one. The two draws share a GPU fence. The server submits both textures to SteamVR after that fence passes and keeps the outgoing overlay's two most recent buffers until it is hidden. All the while the first goes on being drawn. A picture is only right from where the eyes were, and until 2026-12-11 the first one's stood still for three frames meanwhile: on a recording of a person at the Blocks sample the sheet was stood afresh 78 times in 110 s, and 19 of those times something leapt more than a degree, 4.4 at worst. Drawing both, none does (0.8 at worst); and it's stood afresh 56 times, no more being as big again. `--status` says how long a picture was seen for at most during a change.
- SteamVR gives the overlay owner no signal when it finishes reading a texture. Between changes the server rotates through all six buffers, choosing the least recently drawn free buffer. It leaves the multisample framebuffer before placing the fence. When a fence is still pending after 250 ms, both backends warn once, keep the previous frame and continue polling while serving clients. An EGL creation or wait error is terminal. The server closes without publishing that buffer. Launch an app again to restart the server.
- Each eye's half is drawn as a view through that sheet from the eye's real position (`mirror::Window`, an off-axis frustum). Content has true depth in front of and behind it, the same trick as ft-avatars' mirror.
- One depth buffer serves all scenes, so apps hide each other correctly.
- SteamVR reprojects the sheet as a plane, exactly as it would a projection layer, so a late draw under a turning head stays put. The views are from where the eyes will be when the picture is seen.
- Its picture is as many pixels as that size takes: twice what SteamVR would have an app draw for the same patch of view (what it asks for goes easy on the displays), in steps of 128, at most `--side`. The buffers stay at `--side`; a smaller picture fills a corner of one, and the overlay's texture bounds follow it. SteamVR cuts the bounds in half for the two eyes, so the eyes' pictures sit side by side with nothing between.
- Edges are smoothed with 2 samples a pixel, kept in the GPU's tile memory (`EXT_multisampled_render_to_texture`, `lib/draw/sheet.cpp`). The overlay counts as premultiplied, or smoothed edges would have dark rims. Textures get mipmaps and anisotropic filtering, so text doesn't crawl as the head moves.
- On the Frame (2026-12-10) Hello World's window takes 1280x896 an eye and about 1.6 ms of GPU a picture, 1.1 without the smoothing. `--status` prints both.
- The default sort order is 4. The launcher asks for 23. Depth still takes precedence.

`--backend projection` uses two projection overlays instead, one per eye with its half of the texture, at the eye's own raw tangents. It's opt-in until a person confirms it stays aligned.

Both backends redraw only when something changed: a scene committed, a hover changed, or the head moved enough to move an eye 0.5 mm. They draw up to once per display refresh. During exclusive VR the server hides its overlays and suspends rendering and input. Clients that see `FT_CAP_ACTIVITY` can subscribe with `FT_WATCH_ACTIVITY` and receive `FT_EV_ACTIVITY` immediately and on changes. The SDK pauses its RealityKit ticker and clears tracking samples while inactive. The GPU timer ends before the fence flushes the draw. Ending it after the flush counted idle time until the next submission, which could halve the draw rate. Each picture is begun just in time for its refresh (`pace.h`). The loop used to run free of the displays' clock, and in a trace of 2026-12-11 one refresh in seven had no new picture up in time, and showed the last one again with the head elsewhere.

## The protocol

`sdk/Sources/CFTSpace/include/ftspace_proto.h` defines it. In short:

- A connection is one app. Closing it removes everything the app made.
- One message per packet: a small header, then a fixed struct. Meshes and textures travel as memfds (`SCM_RIGHTS`), sealed against shrinking and writing so the app can't pull them from under the server; the server checks the seals, sizes and index ranges, uploads, and closes them.
- The app names its own ids. Changes are buffered per app and applied together on `COMMIT`, so a frame never shows half an update.
- The server answers `PLACED` (where a scene stands), `EVENT` (a tap or drag on an entity, with the hit point in the entity's and the scene's space) and `CLOSED`.
- Limits per app: 16 scenes, 16384 entities, 4096 meshes, 512 MB of meshes and textures. A texture is at most 4096 pixels a side. The ids of a scene the viewer closed, and those an app sends into it before it hears, count among its entities until it takes them back, sends `SCENE_GONE`, or makes a scene with that id again, so they can't pile up.
- At most 16 apps at once, all the user's own (framespace checks each connection's uid). What the server tells an app waits, in order, while its socket is full; an app that leaves 16384 messages unread is let go. Open: a connection that never says `HELLO` holds its place until it hangs up; a time limit for that is a follow-up.
- A scene is a box its app can't draw or be hit outside, as visionOS clips a volume: the renderer cuts what goes past the scene's box (a window's with its depth, 0.25 m either way), and rays and fingertips find nothing there. The cut stands 1 mm outside the box, so a face or a target lying on it in a scene placed turned isn't drawn torn or missed by float rounding.
- Open: a commit's budget is counted in messages, not bytes.

## Materials

The server has one shader family: physically based lite (base colour and texture, metallic and roughness, emissive, normal map, opacity and alpha cut-off, unlit). `SimpleMaterial`, `UnlitMaterial`, `PhysicallyBasedMaterial`, USD's `UsdPreviewSurface` and glTF's metallic-roughness map onto it exactly. From an OpenPBR surface the loader takes base colour and weight, metalness and roughness. Other MaterialX graphs (`ShaderGraphMaterial`) are left to the converter: what it can't turn into a preview surface shows grey. Texture transforms are dropped.

## Windows

A window is a scene of the kind `FT_WINDOW`, sized in metres like a volume, with a little depth for what stands out of it. framespace draws its glass: a frosted rounded panel (40 mm corners) across the back of its box, see-through and unlit, as visionOS's glass. A ray stops on the glass, and it takes nothing.

What's on a window is drawn in the app. `libftspace_ui` makes layers: flat pictures the app draws with Cairo, text with Pango, sent as textures on quads (unlit, see-through) at whatever depth the app gives them, as SwiftUI views sit on a window and stand out with `.offset(z:)`. Sizes are points, and a point is a millimetre, about what visionOS has at a window's usual distance; drawing is from the top left, y down, as SwiftUI lays out. Pictures are 1.5 pixels a point by default, sharp at a metre on the Frame's displays. A new picture goes up in place of the old at a commit: the library alternates two textures and frees the old one at the commit, and refuses a second picture of one layer before a commit. Each layer is its own entity with its own input target and hover highlight, so a button that lights up on its own is a layer of its own. An event's `local` maps back to the layer's points (`ftui_layer_point`).

See-through draws go scene by scene, farthest first, and within a scene from its back to its front along the way it faces, so a small layer to one side still draws over the big one behind it and the glass.

Apps are built in the SDK container (`sdk/Containerfile`), on Fedora by digest: it has Cairo's and Pango's headers, the compilers and Swift. SteamOS on the headset has Cairo, Pango, HarfBuzz and fontconfig themselves, as Frametop's image does, so an app built there runs on either.

## Input

- **Rays, through SteamVR's laser:** Steam reads the controllers itself, so an overlay process can't take their triggers (Frametop's `docs/design-input.md`). framespace puts up overlays that take SteamVR's laser mouse instead, the way Frametop's panels do, and every pointer Frametop has drives that laser: a controller's, the gaze pointer's (Frametop's gaze mode, where a pinch is the click), and a hand's ray. These are the **panes** (`panes.h`; `paneplan.h` says where): clear, one for each window, each volume and each input target of an immersive space, standing where that thing stands. A window's lies on its glass and reaches past its bar; a volume's goes through its middle and faces the viewer, standing still while the head sways. A pane only catches the laser: framespace turns the point on it and the pointing device's pose into a ray through the room and finds what that ray meets (`laser.h`). It keeps the ray in the device's own space, so it turns with the device between events, and while the button is down doesn't read it again, since the pane may be moving with the scene it carries. The left button is the press. While a VR game runs the panes don't turn SteamVR's laser on.

  The sheet itself takes no laser. It did at first, and buttons were nearly impossible to hit (user, 2026-12-10). The sheet stood at the nearest scene's depth then, and the ray goes on past it, so SteamVR's dot, lined up with a button by eye, was centimetres off it for a ray from the hand: a few for one window, 20 or more with a globe open nearer by. The sheet also moves with the head, between SteamVR's reading of a point and ours. Its mouse scale is nearly flat, so the 3D mouse's own ray test, which tries every overlay, passes it by.
- **Controller poses during a grab.** The Swift SDK opts in with `FT_DRAG_POSES` when the welcome advertises `FT_CAP_DRAG_POSES`. A physical controller pressing an immersive input target supplies its scene-relative transform for the press and drag through release. The SwiftUI drag value exposes the starting and current pose. A wrist roll can start a drag even when the laser stays still. The trigger uses SteamVR's laser button events. A side grip takes the nearest eligible solid within 55 mm of the controller, then falls back to the laser. A direct grip stays on the object even when its laser pane disappears. Windows, volumes, hands, virtual pointers and older clients keep their point input. The headless `point` command simulates a controller aiming down local -Z with a level right axis.
- **SteamVR grips.** The two analog grip actions in [the manifest](hands/steamvr/actions/framespace_actions.json) share an input update with the hand skeletons. SteamVR can suspend action delivery while overlays own the laser. In a live immersive scene with a physical controller, [the grip reader](runtime/grips.cpp) also starts [a local helper](runtime/grips.py) with the system Python. It subscribes to the controller binding UI's component updates on loopback port 27062. Only the grip state and matching serial pass over a private socket. Nothing is recorded or rebound. A click or 65% squeeze takes an object and the grip releases below 20%. After 750 ms without updates the runtime uses the OpenVR action or legacy button. The helper stops for the dashboard, exclusive VR or when immersive targets are gone. The binding UI protocol is undocumented. After a SteamVR update, check a squeeze near a handle while the other controller owns the laser.
- **Hands, direct** (`touch.h`, `reach.h`): every fingertip and both palms press what they go into, as many at once as there are. There's no mode to switch: a hand within 7.5 cm of something touches it, and has no laser until it's 11 cm off. A button is pressed only by going in through its front, however quick the poke; it rises to a finger about to touch it and sinks under one that does. A finger lets go 1.2 cm in front of a flat thing, or 2 cm outside a solid one. Moving along a face 1 cm (2 cm in a solid thing) drags. A hand that types, or that was already in something when it was first seen, presses nothing.
- **A pinch right at something** (within 2 cm) picks it up: an app's target, or a scene's grab bar, which comes along with the hand. It drags after 1 cm. The hand has to close there; one that closes in mid air and drifts onto something holds nothing. The app hears which it was: `FT_SRC_TOUCH` for a fingertip or palm, `FT_SRC_PINCH` for a pinch, `FT_SRC_CONTROLLER` for a laser.
- **Commands:** `point` and `touch` give rays and fingertips by hand, for tests and headless runs.

`input.h` finds what each ray meets first (`pick.h`): an input target, or a scene's bar or close button. A target is hit as the shape its app gave it (box, ball, capsule, or a mesh's own triangles), so a ray past a globe's edge misses it. A ray that just misses a button takes the nearest one within 1.1 degrees or 3.5 cm, whichever is less, and one already on a button holds on a little longer. Off something else that takes presses it reaches half as far.

What a ray is on reacts without its app (`glow.h`): a glow round the pointer and a slight lift, eased in and out, and a dip and a brighter glow from the moment of the press until it's let go. The app hears `PRESS` and `RELEASE`, which is how a SwiftUI `ButtonStyle` sees `isPressed`.

Besides those, apps get `TAP` and `DRAG_BEGIN`/`DRAG_CHANGE`/`DRAG_END` only, never a ray or where you look, and hands only as [Hands and depth](#hands-and-depth) says.

Where a ray lands on a volume or in an immersive space, framespace draws a dot, since SteamVR's would be at the pane's depth; on a window SteamVR's shows. A press let go near where it was pressed taps; past 1 cm, or for a ray 1.4 degrees (a hand turns as it presses), it drags, beginning where it was pressed. The SDK takes a drag nothing wanted for the tap it was meant as when it's let go still on what it pressed, so a button needs no steadier a hand than that. An event's `local` is in the entity's space, `point` in the scene's, and a drag's `translation` is how far it moved in the scene's space. A drag's `local` and `point` stay in the entity and scene as they stood at its press, to its end. Open: a ray's drag follows a sphere at the press distance rather than the target's plane, so a view seen at an angle moves less than the laser's point on it (about a fifth at 60 degrees). A ray that goes mid-drag ends the drag where it was, and taps nothing.

Every scene has a grab bar under it, drawn by framespace (`chrome.h`): press it and move to carry the scene. The point pressed stays under the ray at the distance it was pressed, and the scene turns about +y to face where the ray comes from; the app hears `PLACED`. The round button beside the bar closes the scene (`CLOSED`) when a press is let go on it.

Open: the panes don't depend on the backend, but pointing with the projection one hasn't been tried, and gaze with a pinch reaches the shared space only through Frametop's gaze mode, not from `ft-gazed` directly.

## Hands and depth

**A hand hides what's behind it, and is hidden by what's in front**, pixel by pixel. The hands are ft-handview's, over the sheet as they are over Frametop's displays, so they look the same on both. Two overlays have no depth in common, so framespace tells ft-handview what's round the hands (`solids.h`, `hands/solids/handsolids.h`): which meshes, and where. ft-handview draws those with the hand's own depth (`screens/handsolidgpu.h`) and leaves the hand out wherever one is nearer the eyes, so the sheet's picture of it shows there: a block on a palm covers the palm, fingers go into a block, and a hand goes through a table's top and under it. A hand goes 3 mm into a thing before it's hidden, as the tracking knows no better. What's see-through hides no hand.

**A drawn hand stops at what it meets.** Since 2026-12-14 framespace also says how a model hand is to bend so it stops there (`handcontact.h`, `hands/solids/handpose.h`): the palm is pushed out of a thing, by 2 cm at most, then each finger, from its knuckle out, turns back about the joint it hangs from until its joints and the middles of its bones are clear. A fingertip rests on a block, and a fist closed on a rod's grip wraps it instead of going through. ft-handview lays the bend on its own newest pose, in the palm's frame, easing it in and out over 30 ms (`screens/handbend.h`). Only the picture bends: touches, pinches and what an app holds go by the tracked hand, so the bend never feeds back into what moves a thing. It bends round solid things drawn one-sided, whose insides their triangles' winding gives. A hand faster than 2 m/s, a palm still 1 cm in after its push, and a joint 4 cm in have gone through, and are drawn as tracked. Camera hands are a picture of the real hand, so they don't bend. Both ends can turn it off. The wearer does it for every app in Frametop Settings (`HANDS_VIEW_BEND=0`). An app does it for its own things, at any time, with `FT_HANDS_STOP` (`fts_hands_stop`, Swift's `FrameSpace.handsStopAtThings`, FrameSpace-only, so wrap it in `#if os(Linux)` in an app that also builds for Apple Vision Pro); its things are still told and still hide the hand behind them, but aren't marked `kStops`, so no hand bends round them. A server without the word (no `FT_CAP_HANDS_STOP`) never hears it. The planes go with the hands whether or not anything is near them: a hand in the gap between two apps still comes in front of the detail window standing at what's looked at. All of this holds within one server. Apps on two servers side by side (two runtimes) each have their own picture and depth, so samples open on the installed runtime's server when it can take them (`runtime/README.md`, "Opening several apps").

That needs the hands over the sheet, and sort order doesn't do it: SteamVR hides whichever overlay is farther off, pixel by pixel, and a hand often reaches past the plane the sheet stands in. So framespace says where that is too, and ft-handview draws a hand that reaches past it on a square nearer the eyes (`hands/solids/handfront.h`). The detail window (`runtime/insetplan.h`) is an overlay too, standing at what's looked at, often the rod in the hand, so framespace says where it stands as well, after the sheet (`hands/solids/handsolids.h`). Without that (2026-12-13 to 12-14) the window's plane cut through a hand holding the rod and hid the part behind it, even where nothing was drawn. Only one server writes the meshes and talks to ft-handview: the one holding a lock on `/run/user/<uid>/frametop-space`. A server started while another still holds it (one in its 10 s idle exit, say) keeps every mesh's shape and tries the lock once a second, taking over as soon as it's free. Until 2026-12-14 it tried once at start, so a sample opened within 10 s of closing another had no hand occlusion all session (`runtime/solids.cpp`).

With Room View on, ft-handview draws a hand only where something hides the room's own picture of it, and fading out up to 24 mm past its edge. The same list says where the shared space does. The hand's picture is moved along with the hand between camera frames, and an outline drawn just where a thing was let its edge show through a moving hand (2026-12-11).

**A held thing goes where the hand is seen.** The camera hands' picture is 36 ms old when it's seen, so framespace tells an app how late its viewer sees their hands (`ft_ev_tracked`), and the SDK's predicted anchors take that off. Without it a block led the hand that held it, by 18 mm at half a metre a second. With Frametop's model hands, a held thing goes with the hand ft-handview draws, not one of its own: until 2026-12-14 apps were told the steadied hand as the cameras saw it and moved its palm on, while ft-handview drew its own (moved on, the fingers carried on and each new frame's jump faded in, `hands/frametop/handhold.h`), and the rod held in FishSlopAR wobbled against the hand holding it. framespace now runs ft-handview's own filter with its settings for them, and tells apps the hand as drawn by each tick, every 11 ms while it moves, stamped with that tick (`handsin.h`, `tracking.h`).

Until 2026-12-10 the sheet itself went over the hands whenever one was near a scene, with the hand's shape cut out of it as capsules. That looked worse than the hands over the displays, and the change of order flashed. For a day after, what stood between a hand and the eyes was drawn again on an overlay over the hands, cut by capsules too: it only counted as in front from 1.5 cm, so blocks hardly ever covered a hand.

**Hands are held steady for touching** (`steady.h`): a fingertip at rest wanders 0.75 mm rather than 2.26, and one that jumps isn't believed until it's seen there twice. A pinch ends as soon as its fingers part, and outlasts half a second out of sight (`pinching.h`).

**Apps see hands as on Vision Pro:** only while they have an immersive space, and only once the viewer has said yes (`tracking.h`, `FT_TRACK`, `FT_EV_TRACKED`). The SDK asks in a window of the app's and keeps the answer in `~/.config/framespace/permissions.json`, which the viewer can edit. That answer is a courtesy, not a barrier: framespace tells hands to any app of this user's that asks, and an `AnchorEntity` follows a hand whether or not the app asked the viewer. Two ways to have them:

- `ARKitSession` with `HandTrackingProvider`: 27 joints a hand, made from the tracker's 21 points. `WorldTrackingProvider` gives the head.
- `AnchorEntity(.hand(...))`, which RealityKit moves by itself, with `SpatialTrackingSession` for the question.

> **Not checked against a Vision Pro:** which way each joint's axes run. Ours come from Apple's forums ([thread 752795](https://developer.apple.com/forums/thread/752795)), and `HandJoints.swift` has them in one place. An app that only uses where joints are doesn't care.

There are no room planes or meshes, so `PlaneDetectionProvider` and `SceneReconstructionProvider` aren't supported, as in visionOS's simulator. The floor of an immersive space is at y = 0.

## Physics

RealityKit's physics and collision events run in the app, on [Jolt](https://github.com/jrouwe/JoltPhysics) (pinned, MIT; `sdk/build.sh` builds it, `CFTSpacePhysics` is a C face on it). `PhysicsWorld.swift` follows the entity trees and steps at the app's 90 Hz ticks; framespace only sees entities move. It costs nothing until an app has a physics body or listens for collisions, and stops again when everything rests.

What it does: static, kinematic and dynamic bodies; boxes, balls, capsules, hulls and meshes; friction, bounce, damping, locked axes, gravity, forces and impulses; `CollisionEvents`; collision groups, filters and triggers; `Scene.raycast`.

- A `CollisionComponent` with no body is passed through, and still tells its collisions. A body with no `CollisionComponent` meets nothing.
- A hand anchor has a simulation of its own unless its `physicsSimulation` is `.none`, as on visionOS: an app sets that for fingers to push things.
- A body that goes from kinematic to dynamic keeps the speed it was carried at over the last tenth of a second, so letting go throws.
- A kinematic body that jumps 25 cm or more in a tick is put there rather than swept through what's between. Under a hand anchor, so is one that goes faster than 5 m/s: the tracker has mistaken it, and it would knock what's there flying.
- A hand anchor whose tracking is `.predicted` (the default) is where the hand will be when it shows, as `fh_predict.h` has it. On a recording of a person at the Blocks sample, a fast fingertip is then 20 mm (median) from where it turns out to be, and 49 without.
- The default material (friction 0.6, bounce 0.2) and damping (0.05) are our choice: Apple doesn't publish its own.

Not there: joints, `inertia` and `centerOfMass` (kept and not used), and turning a held thing with the hand. Measured on the Frame: 200 blocks in a heap take 0.76 ms a step (worst 2.17).

## The Swift SDK

`sdk` builds as a Swift package of the modules an app imports, `SwiftUI`, `RealityKit`, `ARKit`, `QuartzCore`, `Combine`, `AVFAudio` and `simd`, over a runtime the app doesn't see (`FTSpaceRuntime`: the connection, ids, commits and events) and the C libraries. It runs on the main dispatch queue, which is the main actor's: framespace's events come in through a read source on it, and everything a turn of the queue changed goes out in one commit at its end. SwiftUI lays its windows out and draws their layers first, then RealityKit sends what changed in its entity trees (`Sync.swift`), so a picture never shows half an update.

When only transforms change, the SDK collects the entities that moved and sends each final local transform at most once. The server composes child transforms with their parents. Moving a parent therefore leaves its children's meshes, materials and collision shapes alone. A change to the tree, components or resources still triggers the full walk, including any pending moves.

What it has, from Apple's public documentation:

- **Scenes.** `App`, `WindowGroup` and `Window`, `.volumetric`, `defaultSize` (in points or metres), `openWindow` and `dismissWindow`, `ImmersiveSpace` with `openImmersiveSpace` and `dismissImmersiveSpace` (one at a time). The first scene opens at launch. The app ends with its last scene.
- **2D views.** Text, images (an SF Symbol name draws the nearest Unicode character), shapes and paths, colours and gradients, stacks, grids and alignment guides, `NavigationStack` with its links, title and back button, `Picker`, `ForEach`, `Spacer`, `Divider`, Button, Toggle, Slider, Stepper and ProgressView, glass, padding, frames, `.offset(z:)`, and SwiftUI's layout as its documentation describes it. State: `@State`, `@Binding`, `@Observable` with `@Bindable`, `@Environment`. Lifecycle: `onAppear`, `onDisappear`, `task`, `onChange`.
- **3D content.** `RealityView` (make, update, attachments, placeholder), `Model3D` with `resizable` and `scaledToFit` (fitting width and height, as visionOS's does), entities and their tree, transforms and `look(at:)`, coordinate conversion, `ModelEntity`, generated meshes (box, sphere, cone, cylinder, plane), `SimpleMaterial`, `UnlitMaterial`, `PhysicallyBasedMaterial` with textures, opacity, enabled.
- **Models from files.** `Entity(named:in:)`, `Entity(contentsOf:)`, `Entity.load` and `loadModel`, and `Model3D(named:)`, from the app's bundle or a path: USD, USDA, USDC, USDZ, glTF, GLB (`libftspace_asset`).
- **Input.** `SpatialTapGesture`, `TapGesture` and `DragGesture` on views, and on entities with `targetedToAnyEntity` and `targetedToEntity`, with `InputTargetComponent`, `CollisionComponent` (and `generateCollisionShapes`) and `HoverEffectComponent`. `DragGesture.handActivationBehavior(.pinch)` leaves pokes alone, `InputTargetComponent`'s `allowedInputTypes` tells a hand at something from a laser, and a drag has a `velocity`. A drag on a view goes from where it began by how far it has moved, so a view that changes size while dragged (and is drawn again) keeps its drag.
- **Hands and physics.** As the two sections above say.
- **Frames.** Custom components and systems (`registerComponent`, `registerSystem`, `EntityQuery`), `SceneEvents.Update`, `move(to:)`, and `FromToByAnimation` and `OrbitAnimation`, stepped at 90 Hz while something wants frames.
- **Stereo playback.** [AVAudioPlayer](https://developer.apple.com/documentation/avfaudio/avaudioplayer) supports local files, volume, pan, seeking and loops. The SDK decodes each clip once with SteamOS's libsndfile (mono or stereo, 8 to 48 kHz, up to 32 million samples). One worker mixes the app's players at 48 kHz and sends them to PipeWire through libpulse-simple. Exclusive VR suspends that stream with the simulation. File decoding fails if libsndfile is absent. If the audio service is down, the mixer retries music and discards missed one-shot sounds.
- **Model objects.** Both ways of keeping one: `@Observable` classes with `@State`, `@Bindable` and `@Environment(Type.self)`, and the older `ObservableObject` with `@Published`, `@StateObject`, `@ObservedObject` and `@EnvironmentObject`. The older way's types are Combine's at Apple's, so there's a small `Combine` module with them, the publisher an object tells through (`objectWillChange`, with `send` and `sink`), a `@Published` property's own `sink`, and `AnyCancellable`. Combine's publishers and operators aren't there (`Timer.publish`, `onReceive`, `map`, `debounce`). Either way, a change builds the object's window again.

For 3D hosts, `.animation(.bouncy(duration:), value:)` samples a damped spring for angle-based rotations, scale and the center shift from front or back padding. It preserves turns beyond 360 degrees. Flat layers keep their size. `padding3D` does not renegotiate the volume depth.

What builds and does nothing yet, so apps compile: lights and shadows, anchors to planes and images, physics joints, spatial audio, particles, text meshes, a model file's own animations, two-handed gestures and long presses, toolbars, ornaments, sheets, most SwiftUI animations, scrolling (a ScrollView lays its content out at full length), tabs (the first one), and `MagnifyGesture`. An immersive space's style is taken and shown as `.mixed`. A call that isn't there at all fails to build, which says which.

`swift test` (`Tests/FTSpaceSDKTests`; `sdk/test.sh` runs it in the SDK container, and the check workflow runs that and builds the samples) runs the SDK against a stand-in for framespace on the other end of a socket pair: what a RealityKit tree sends and in what order, only what changed after that, what goes taking its resources, a volume opening through SwiftUI and a tap reaching its gesture, a drag whose layer went going on to its end, gestures only for entities leaving their view untappable, an attachment running each build's handlers, and hang-ups.

Open: `TapGesture(count:)` takes every tap as one, and `simultaneousGesture` and `highPriorityGesture` are `gesture`.

## A project of its own

FrameSpace began as a folder of [Frametop](https://github.com/Frametop/frametop), the VR desktop for the Steam Frame, and became this repository on 2026-12-11. It's an SDK and a runtime that work without Frametop, with Frametop, and with any hand tracker for the Frame. What an app gets has to come from the server, the SDK or the kit, never from code in a sample. Where that stands:

| What an app gets | Where it is |
|---|---|
| One picture of every app, its depth, where it stands | the server |
| Presses, pinches, drags, lasers, grab bars, hand permission | the server and the SDK |
| Physics, hand anchors, throwing, hands that jump | the SDK (`RealityKit` over Jolt) |
| Hands hiding things and hidden by them | the server tells the hand tracker what's round each hand, and a tracker that draws hands leaves them out behind those. Frametop's ft-handview does. An app has no code for it |
| A hand that things bump into and rest on | the kit: `FrameSpaceHands`' `PlayHand` puts a ball on each joint and a box on the palm (`kit/Sources/FrameSpaceHands/PlayHand.swift`) |
| Picking a thing up between a thumb and a finger | the kit: `PlayHands` (`kit/Sources/FrameSpaceHands/PlayHands.swift`) |

The last two are the app's on visionOS, and Blocks first did them itself, with Apple's API alone. Every app that plays with hands would write them again, so they were the first things to go in a module of our own name (not one of Apple's), beside the API that matches Apple's: the kit ([kit/README.md](kit/README.md)). The kit calls Apple's public API and nothing else, as Blocks did, so it builds for Vision Pro as well, and an app that uses it still runs on both.

What was decided for it (2026-12-11):

- **One server draws every app** launched through the same FrameSpace installation.
- **Hands come from any tracker.** A feed any tracker can write, with the cameras' timing (`hands/frametop/fh_hands.md`), and SteamVR's hand skeletons, which every tracker for the Frame gives (Frametop's, UmeFrame's), for one that doesn't (`hands/steamvr/`). Both are read ([hands/README.md](hands/README.md)). The second turned out to be much the weaker on the Frame: SteamVR gives apps no skeletons while its dashboard or its lasers are up, and its lasers are up whenever one of our windows is in sight. So the feed is the way that works everywhere, and a tracker that only talks to SteamVR (UmeFrame today) needs a bridge onto the feed, or to write it itself: open.
- **FrameSpace draws no hands.** How a hand looks is its tracker's. What's round each hand goes to the tracker (`hands/solids/handsolids.h`), for it to hide its hand behind.
- **No hand modes.** A hand close to something in the shared space touches it; anywhere else it has SteamVR's laser, for Steam's menu, SteamVR's panels and Frametop's.
- **Modules of our own names**, which a build maps Apple's onto (`-module-alias SwiftUI=...`), so an app's sources stay as they are. Today the modules still have Apple's names (the open question above).
- **An app that asks `#if os(visionOS)` can't build as it is.** The compiler answers by what it builds for, which is Linux, so the app would get its iPhone or Mac code. `tools/port.py` builds a copy that asks `os(Linux)` there (3 of 126 open-source projects ask). Open: a toolchain that takes visionOS as its target, with FrameSpace's modules as its SDK.
- **Apps open from menu entries** (`samples/run.sh NAME menu`): the desktop menu and SteamVR dashboard both read them.
- **Built on a Mac or the Frame**, in one container. Other PCs later.

What's Frametop's still, as copies here:

- `lib/draw/`, `lib/model/`, `lib/steamvr/`, `lib/sys/`: drawing through a sheet, model files, and SteamVR and socket plumbing, from Frametop's `avatar/`, `screens/` and `conf/`. They're FrameSpace's own from here.
- `hands/frametop/`: Frametop's hands as ft-hands publishes them, and the reading of them. It becomes one of the feeds.
- `hands/solids/`: what a hand tracker is told. Frametop's ft-handview reads the same two headers, so a change to them is a change to both until they have a version.
- The overlays are still called `frametop.space...`, and the things round the hands are still told in `/run/user/UID/frametop-space` and on `@ft_handview`, as Frametop 0.4.2's ft-handview expects.

## Stages

| Stage | What it delivers | Tested by |
|---|---|---|
| 1. Volumes from model files | `framespace`, admin commands, per-volume sheets | `volume-test`, `test_space_picture.py`, live captures |
| 2. One shared pass | Scene graph, PBR-lite renderer, view sheet and projection backends; model files become scenes | `scene-test`, offline snapshot, live captures |
| 3. Apps | The protocol, per-app sessions with limits, `libftspace`, `framespace-demo` | `proto-test` (a server core and a client over a socket pair), live captures |
| 4. Assets | USD/USDZ and glTF loading in `libftspace_asset`, `framespace-view FILE` | `test_space_assets.py` on files written by the test, live captures |
| 5. Input | Hit testing, hover highlight, taps and drags, grab bar, close; SteamVR's laser, fingertips, palms and pinches | `input-test`, `touch-test`, `test_space_input.py` (`point` on `framespace --headless`), live with the laser |
| 6. Windows | 2D layers drawn in the app (Cairo, Pango) at z offsets, glass; the SDK container | `test_space_windows.py` (`framespace-window` on `framespace --headless`), `input-test`, live captures |
| 7. Swift SDK | `SwiftUI`, `RealityKit`, `simd` modules (above) | `swift test` in the SDK container (`sdk/test.sh`: a stand-in framespace over a socket pair), the samples |
| 8. Sample apps | Shapes, Viewer and Orbits (`samples/`), and Apple's Hello World, visionOS sources unchanged; `samples/run.sh` opens one in the headset and `samples/bundle.sh` makes a folder that runs there | Each run on `framespace --headless` and pressed on with `point`, live captures |
| 9. Hands and physics | Depth between hands and scenes, hands for apps (`ARKit`, `AnchorEntity`), collisions and physics | `tracking-test`, `test_space_hands.py`, `test_space_blocks.py` (an app played with by fake hands), `swift test` |

What comes next is by count: `tools/port.py` builds real apps' Xcode projects against the SDK and lists what each lacks, and [tools/COUNT.md](tools/COUNT.md) adds that up over 126 open-source projects (20 passed a sources-only debug build, with no run checks; toolbars, window placement, ornaments and text fields are what the most apps stop at now).

**Tier A** (this work): windows and volumes, `RealityView`, `Model3D`, generated meshes, USDZ, the four material types, transforms, tap and drag gestures, simple SwiftUI controls and stacks.
**Tier B** (partly here): transform animations, custom systems, `RealityView` attachments, hands and physics are in; particles, spatial audio, a model file's animations, ornaments and text meshes are later.
**Tier C** (needs Apple): Apple services (SharePlay, StoreKit, iCloud), Metal and `LowLevelMesh`, custom shaders.
