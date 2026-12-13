# FishSlop AR

Fish in a small garden pond on the floor of FrameSpace. The rod rest and catch height follow your eye height when you open the pond. Face the open floor where you want to fish, seated or standing.

From the FrameSpace checkout with the [SDK and server built](../../README.md#try-a-known-port-from-source), run:

```sh
FT_BUILD_JOBS=1 samples/bundle.sh samples/FishSlopAR
samples/run.sh FishSlopAR
```

Choose **Go fishing**. You can move the window aside by its bar. **Pack up** ends the current cast and brings back the shop. Open the pond again to recenter it. To add a shortcut in Frametop, use `samples/run.sh FishSlopAR menu`. Replace `menu` with `menu-remove` to remove the shortcut.

## Land a fish

Use a pinch on the object or point a controller at it and hold the trigger. You can switch hands between moves.

1. Grab the cork grip on the right. Flick forward or down and let go. A longer stroke casts farther. Sweep sideways as you cast to aim near a fish.
2. Watch the float. If the fish hesitates, give the rod a little twitch or turn the gold knob a quarter turn. Stop when the fish comes in. Too much movement or waiting too long scares it off.
3. The hook sets automatically. Grab the grip again. Sweep it in the direction the fish swims and hold it there until the fish turns. Matching tires the fish and relieves line tension. At full tension the fish escapes.
4. When the fish rests, let go of the grip and take the gold knob on the left. Turn it around the reel in either direction. Return to the grip when the fish swims again. You keep the distance you reeled in.
5. Grab the fish when it rises to you. Hold it up to see its length and rarity. Let go to return it to the water and collect gold.

## Tackle box

- **Ponds** sells permanent access. Harder ponds have larger fish, faster turns and shorter rests.
- **Lures** shows the fish that prefer each lure in the selected pond and your longest catch of each species. Casting near a fish and matching its favorite lure both help.
- **Reels** shows line retrieved per turn and how much slower tension builds.
- A common fish earns one gold per centimetre. Rare fish earn double and legendary fish earn four times as much. Gold, purchases, equipment and best lengths save locally in the app's preferences.

## Tests

From this directory run `../../scripts/in-sdk.sh swift test -c release -j 1` for bite, tension, winding, catch and shop rules. The [headless test](../../tests/test_space_fishslop.py) runs against the bundled app.
