# FrameSpace

Vision Pro style apps on the Steam Frame: windows and 3D things side by side in your room, over SteamVR's home. This folder is a built FrameSpace: the shared space's server, a launcher, and a few apps.

```
./install.sh          # into ~/.local/share/framespace, with a menu entry for each app
```

It needs no password and changes nothing of SteamVR's or SteamOS's. Open an app from the menu (the desktop's, SteamVR's dashboard's list of programs, or Frametop's), with SteamVR on. `~/.local/share/framespace/uninstall.sh` takes it all away again.

FrameSpace uses SteamVR's eye tracking automatically when allowed and available. The server keeps the area you look at sharp and falls back to the direction of your head. Apps receive no gaze coordinates. Screenshots and mirrors can reveal where the sharp area was.

To disable eye tracking for this install until logout, run `~/.local/share/framespace/bin/framespace --eye-consent off`. Use `--eye-consent steam` to follow SteamVR again.

Your hands come from a hand tracker that publishes the open feed, as Frametop's does. With none, SteamVR's laser from a controller still points and clicks.
