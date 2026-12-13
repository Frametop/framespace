# FishSlop AR

Fish in a garden lake about 6.75 m wide and 5 m deep on the floor of FrameSpace. The handle and landed fish appear within reach at your opening eye height minus about 40 cm. Face the open floor where you want to fish, seated or standing.

From the FrameSpace checkout with the [SDK and server built](../../README.md#try-a-known-port-from-source), run:

```sh
FT_BUILD_JOBS=1 samples/bundle.sh samples/FishSlopAR
samples/run.sh FishSlopAR
```

Choose **Go fishing**. You can move the window aside by its bar. **Pack up** ends the current cast and brings back the shop. Open the pond again to recenter it. To add a shortcut in Frametop, use `samples/run.sh FishSlopAR menu`. Replace `menu` with `menu-remove` to remove the shortcut.

## Land a fish

Allow hand tracking to wrap your fingers around the cork and turn the rod with your palm. You can also pinch the handle or point a controller at it and hold the trigger. On controllers that report a grip button to SteamVR overlays, the grip works too.

1. Keep holding the cork. Lift the rod, aim at a fish and flick forward or down. The line flies off the tip during the flick. A faster flick casts farther.
2. Watch the float. If a fish hesitates, twitch the rod a little or turn the gold knob a quarter turn. Stop when the fish comes in. Too much movement or waiting too long scares it off.
3. The hook sets automatically. Turn your wrist left or right to follow the fish. You can also roll the top of the rod toward the fish. Matching tires the fish and eases line tension. At full tension the fish escapes.
4. When the fish rolls over and splashes, the cue turns yellow. Grab the gold knob on the left with your free hand and circle it around the axle, moving up, forward, down and back. Either direction works. Resume steering when the fish swims again. You keep the distance you reeled in.
5. Grab the fish when it rises to you. Hold it up to see its length and rarity. Let go to return it to the water and collect gold.

To play one-handed, release the rod. It returns to its starting position, where you can take the crank. Releasing the handle during a cast keeps the line in the water.

## Tackle box

- **Ponds** sells permanent access. Harder ponds have larger fish, faster turns and shorter rests.
- **Lures** shows the fish that prefer each lure in the selected pond and your longest catch of each species. Casting near a fish and matching its favorite lure both help.
- **Reels** shows line retrieved per turn and how much slower tension builds.
- A common fish earns one gold per centimetre. Rare fish earn double and legendary fish earn four times as much. Gold, purchases, equipment and best lengths save locally in the app's preferences.

## Tests

From this directory run `../../scripts/in-sdk.sh swift test -c release -j 1` for bite, tension, winding, catch and shop rules. The [headless test](../../tests/test_space_fishslop.py) runs against the bundled app.
