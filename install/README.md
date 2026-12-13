# FrameSpace demo pack

This pack includes the native FrameSpace server, launcher and demo apps for Steam Frame. The standalone FrameSpace Installer ships the runtime alone.

## Install and play

1. Open a terminal in the unpacked folder and run `./install.sh`. No password is needed.
2. Start SteamVR. Open a demo from your desktop menu, SteamVR dashboard or Frametop menu.
3. Point and click with a controller. A compatible tracker such as Frametop also lets you use your hands.

The first app starts the server. Other apps share it. The server stops ten seconds after the last app closes.

## Remove the pack

Close the apps. Run the uninstaller **from the installed folder**, even if you updated the runtime through the Flatpak.

```sh
"${XDG_DATA_HOME:-$HOME/.local/share}/framespace/uninstall.sh"
```

If you chose a custom `--prefix`, run `uninstall.sh` there instead. It stops the pack's services and removes the runtime, bundled apps and registered menu entries. Keep unrelated files outside the pack's `bin` and `apps` folders. Both folders are removed in full.

The downloaded archive, extracted installer, separate apps and FrameSpace Installer Flatpak stay in place. To reset all saved hand permissions, remove `~/.config/framespace/permissions.json` after closing the apps.

## Tracking and privacy

- **Eyes.** FrameSpace uses SteamVR eye tracking when allowed. Otherwise it sharpens the area in front of your head. Apps receive no gaze coordinates. Screenshots and mirrors may reveal the sharp area.
- **Hands.** The server can turn on SteamVR's **Enable global input from overlays** to read hands. Uninstalling leaves this shared setting alone.

To disable eye tracking for this installation until logout, run the following command. Replace `off` with `steam` to follow SteamVR again. Adjust the path for a custom install.

```sh
"${XDG_DATA_HOME:-$HOME/.local/share}/framespace/bin/framespace" --eye-consent off
```
