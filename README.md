# The shared space (`space/`)

`ft-space` shows 3D models in the room, beside Frametop's panels, over SteamVR's home. Each model is a **volume**: it stands where you put it, at its own size, and both eyes see it with real depth. Any program can ask for one with a datagram on `@ft_space`. It's experimental, and this is the first of the steps below.

## Why it's built this way

Apple Vision Pro's Shared Space lets many apps put windows and 3D volumes side by side in one room. Apps don't draw their own pixels there. They describe their content to RealityKit, and a system render server draws every app's content together, so the apps share depth, lighting and a frame clock. Apps can't run their own shaders in that space, and they never see raw gaze or hand data: the system does hover and hit testing and hands the app semantic events. An app that wants the whole room (a Full Space) hides every other app, the way a SteamVR game does.

SteamVR on the Frame has the compositor half of this and not the renderer half:

| visionOS | SteamVR on the Frame |
|---|---|
| Full Space | A scene app (a VR game). It's exclusive, and Frametop hides its panels during one by default ([docs/design.md](../docs/design.md#visibility-and-vr-games)). |
| Shared Space, windows | Frametop's panels: overlays over the home environment, which isn't a scene app |
| Shared Space, volumes | Nothing. Overlays are flat or curved quads, ordered by sort order, never by depth. |
| The render server | Nothing. **Frametop has to be it.** |

The trick that makes a flat overlay hold a 3D model was already in Frametop: ft-avatars draws each eye's view of a body through a sheet as if the sheet were a window, from that eye's real position, and SteamVR shows the two views side by side on the sheet (`VROverlayFlags_SideBySide_Parallel`). The body then has true depth in front of the sheet and behind it. The mirror, your own body below you and the people in a shared room all work this way ([avatar/README.md](../avatar/README.md#the-mirror)). ft-space draws arbitrary models through the same sheets (`../avatar/view/sheet.h`, `../avatar/room/billboard.h`, `../avatar/view/windowview.h`).

## Running it

```
screens/build/ft-space [--side PX] [--seconds S] [--status S] [--socket NAME]
screens/build/ft-space --snapshot OUT.png MODEL [--away METRES] [--round DEGREES] [--yaw DEGREES] [--scale S] [--size PX]
```

It's built by `screens/build.sh`, next to ft-avatars, because it's drawn with the same parts. A model is a model file (`NAME.ftmodel`) with a body: `ft-model-import` writes one from a VRM, glTF or FBX avatar ([avatar/README.md](../avatar/README.md)). The model is drawn rigid, in its rest pose.

With no headset on, `--snapshot` writes what a volume looks like: the model standing in the room's middle, both eyes' views of it through its sheet side by side, clear where it isn't. `--round` walks the eyes round it, and `--yaw` turns the model instead.

## Commands

One datagram each on `@ft_space`, answered to the asker with `ok ...` or `error WHY` (`commands.h`):

| Command | What it does |
|---|---|
| `add NAME PATH` | Shows the model file at `PATH` (the rest of the line, spaces allowed) as a volume called `NAME`, 1.2 m in front of you on the floor, facing you |
| `move NAME X Y Z [YAW [SCALE]]` | Puts it where its floor point is at `X Y Z` (metres, SteamVR's standing space), turned `YAW` degrees from facing -z, at `SCALE` times its size. Omitted values keep their current setting. |
| `front NAME` | Puts it in front of you again |
| `remove NAME` | Takes it away |
| `list` | `ok N`, then one line per volume: name, X Y Z, yaw in degrees, scale, `shown` or `hidden`, path |
| `state` | `ok` and the last status line: volumes, how many are shown, draws a second, CPU |
| `quit` | Ends it |

```
echo -n 'add chair /home/steamos/.local/share/frametop/avatars/chair.ftmodel' | socat -t 1 - ABSTRACT-SENDTO:ft_space,bind=
```

Names follow model file names: lower-case letters, digits, `-` and `_`, up to 31. Places reach 20 m from the room's middle each way. Scales run from 0.05 to 10, and there are 8 volumes at most: each one is an overlay, out of SteamVR's 128.

## How it draws

- **One sheet per volume.** Each volume is one SteamVR overlay (`frametop.space.N`) with three buffers SteamVR reads with no copy (`../screens/vroutput.h`). The sheet stands upright through the model's middle, faces you, and is only as big as the model needs from where your eyes are (`volume.h`, `billboard::Around`).
- **Drawn only when something moved.** A volume is drawn at most 45 times a second (half the displays' rate), only while it is within 80 degrees of where you look, and only when your head moved enough to move your eyes half a millimetre, or the volume moved. A still head costs nothing. It goes by the head and not the eyes: the Frame's eye tracker moves each eye's place in the head by up to a millimetre at every sample, even with the head still.
- **Sorted with the overlays.** Volumes sort at 4: over a shared room's people (3) and the mirror (2), under the panels (5-21).

## What it doesn't do yet

These are the next steps on the path toward a shared space like visionOS's, in order:

1. **Props, not only avatars.** The importer writes a body only for a humanoid avatar. A `--prop` mode that writes any mesh as a rigid body (every vertex on the hips) would let ft-space show furniture, tools and other models.
2. **Volumes as panels.** A grab bar to move and resize them with the controllers, hands and 3D mouse, and a place in `ft-layout`'s layouts, profiles and dashboard pins.
3. **One shared pass.** All volumes drawn into one per-eye layer (`VROverlayTransform_Projection` / `SetOverlayTransformProjection`, in the pinned OpenVR header but not yet tried on the Frame), so volumes hide each other correctly and share lighting and ground shadows. Then the things that need the space to own its inputs: your tracked hands cutting through volumes, gaze and hand hover worked out inside ft-space, and taps sent to clients as events, so clients never see where you look.
4. **Scene graphs from clients.** Clients send nodes, transforms and animations as updates, instead of one model file per volume. Clients never send shaders: like visionOS, materials come from a fixed set.
5. **Unmodified OpenXR apps as volumes (research).** Run an OpenXR runtime (Monado) nested, with SteamVR's poses fed in, and draw its output into a volume, the way ft-screens nests KWin.

Limits that stay with SteamVR's overlays:

- Overlays don't depth-test against each other, the home environment or the room. Within ft-space, step 3 fixes this. Between a volume and a panel, sort order still decides: a panel always covers a volume.
- SteamVR reprojects an overlay as a flat plane, so parts of a model far from its sheet shift a little when a draw comes late. A sheet through the model's middle keeps that small.
- A VR game is exclusive. Volumes don't show inside one, the same as visionOS's Full Space.

## Tests

- `tests/volume-test.cpp` (in `just test-c`): where a volume stands and the matrices that stand it there, its sheet and what each eye sees through it, when a still head needs no new picture, and the commands.
- `tests/test_space_picture.py`: the built `ft-space --snapshot` on a made-up person the importer wrote. The person must appear in both eyes' views, look narrow from the side, grow when scaled up, and give an error with a reason for what can't be drawn. It is skipped where the programs aren't built or there's no GPU.
