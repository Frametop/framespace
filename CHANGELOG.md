# Changelog

FrameSpace is an early experimental project. Expect bugs, missing features and breaking changes.

## 0.1.1 (2026-12-14)

### Hands

- Drawn model hands stop at what they touch. The server works out how each hand bends around the solid things near it and sends the bends to the hand drawer, so a fingertip rests on a block and a fist wraps a rod's grip. A hand moving faster than 2 m/s, or one already well inside a thing, is drawn as tracked. Touches, pinches and held things still use the tracked hand.
- Apps can turn this off with the new `FT_HANDS_STOP` message (C: `fts_hands_stop`, Swift: `FrameSpace.handsStopAtThings`). It is on by default. Turned off, an app's things still hide the hand behind them.
- Things an app holds move with the hand as it is drawn, so a held rod no longer wobbles against the hand holding it.
- A hand stays whole in front of the sheet and the detail window, including in the gap between two apps, and no longer steps nearer and back as the detail window follows the eyes.
- Hand occlusion goes to the server in view. A server out of sight for two seconds lets go of the hand mesh folder, and a server that started while another was closing takes it over within a second.
- The bends and the drawn-hand filter need a Frametop with matching hand support (`hands/solids/handpose.h`, `hands/frametop/`). Without it, hands are drawn as tracked, as before.

### One server for every app

- `framespace --protocol` prints the protocol version and the features the server offers.
- `samples/run.sh` opens a sample on the installed runtime's server when that server speaks the same protocol and offers at least the same features, so samples and installed apps share one space and hide each other correctly. Set `FRAMESPACE_OWN=1` to keep a sample on the checkout's own server.
- A server that starts while another runtime's server is running says so in the journal and with a desktop notice.

### Gaze detail

- A separate high-density stereo inset draws more detail where the wearer looks. It now stands facing the gaze at the fixation depth, stays in front of the base sheet, and renders at 1536 x 1344 per eye with a 14 degree full-detail core and a 26 degree fade.
- Both eyes aim at one fixation, the nearest drawn thing along the mean gaze, instead of two parallel rays.
- The inset keeps drawing through handoffs and uses two samples a pixel instead of four, which cuts its GPU time.
- After eye steering has held for three seconds, a SteamVR notification suggests eye calibration once per eye tracker run.
- New `fs-gazecheck` tool measures eye tracker error against known targets.

### Rendering and pacing

- Picture pacing aims at about 1% late pictures instead of 6.7%.
- Shared AR runs at the display's cadence, and scene updates pause while an exclusive VR app runs.
- The sheet refits when growing toward floor content gives better density.
- A Zink stall after the inset and focus passes is fixed.

### SDK

- `AVAudioPlayer` plays file-backed clips through the SDK's mixer and pauses for exclusive VR apps.
- Immersive object grabs expose the controller pose and follow wrist roll. Both Frame grips are bound, and grabs no longer depend on laser focus.
- An opt-in fist grip waits for a sustained open hand before letting go.
- Reopening an immersive view creates fresh state.

### Samples

- New FishSlop AR sample: garden fishing with tracked hands or controllers, a handheld rod, wrist casting, a side reel, music and a shop with step-by-step tips.
- New demo pack download, `FrameSpaceDemo-v0.1.1.tar.gz`: the runtime with Blocks, Dicer and FishSlop AR, installed with its `install.sh`.

## 0.1.0 (2026-12-13)

First experimental developer preview: the native server, launcher and SteamVR actions in `FrameSpaceInstaller.flatpak`, the SDK, the kit, the importer and the samples.
