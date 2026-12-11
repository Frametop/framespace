# FrameSpace

Vision Pro style apps on the Steam Frame: windows and 3D things side by side in your room, over SteamVR's home. This folder is a built FrameSpace: the shared space's server, a launcher, and a few apps.

```
./install.sh          # into ~/.local/share/framespace, with a menu entry for each app
```

It needs no password and changes nothing of SteamVR's or SteamOS's. Open an app from the menu (the desktop's, SteamVR's dashboard's list of programs, or Frametop's), with SteamVR on. `~/.local/share/framespace/uninstall.sh` takes it all away again.

Your hands come from a hand tracker that publishes the open feed, as Frametop's does. With none, SteamVR's laser from a controller still points and clicks.
