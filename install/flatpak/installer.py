#!/usr/bin/python3
"""The standalone FrameSpace installer. The payload is inside the bundle."""
from pathlib import Path
import platform
import sys

import gi
gi.require_version("Gtk", "4.0")
from gi.repository import Gtk

import runtime_install as runtime

APP_ID = "io.github.frametop.FrameSpaceInstaller"
SOURCE = Path(__file__).parent / "runtime"
ROOT = Path.home() / ".local/share/framespace"


def supported():
    os_release = Path("/run/host/os-release")
    if not os_release.exists():
        os_release = Path("/etc/os-release")
    info = dict(line.split("=", 1) for line in os_release.read_text().splitlines() if "=" in line)
    return (platform.machine() == "aarch64" and info.get("ID", "").strip('"') == "steamos"
            and info.get("VARIANT_ID", "").strip('"') == "vr")


class Window(Gtk.ApplicationWindow):
    def __init__(self, app):
        super().__init__(application=app, title="FrameSpace Installer", default_width=480)
        self.page()

    def page(self, note="", confirm=False):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=16, margin_top=26,
                      margin_bottom=26, margin_start=28, margin_end=28)
        self.set_child(box)

        def label(text, style=None):
            item = Gtk.Label(label=text, wrap=True, xalign=0, max_width_chars=50)
            if style:
                item.add_css_class(style)
            box.append(item)

        def button(text, fn, style=None):
            item = Gtk.Button(label=text)
            item.connect("clicked", lambda _: fn())
            if style:
                item.add_css_class(style)
            box.append(item)

        label("FrameSpace Runtime", "title-1")
        label("Run apps ported from Apple Vision Pro on Steam Frame. The server starts with the first app. "
              "Apps, the developer SDK and Frametop are separate.")
        try:
            if not supported():
                return label("This installer needs a Steam Frame running SteamOS.", "error")
            installed, pack = runtime.status(ROOT)
            version = (SOURCE / "RUNTIME_VERSION").read_text().strip()
        except (OSError, ValueError) as exc:
            return label(str(exc), "error")
        label(f"Included version   {version}\nInstalled version   {installed or 'None'}", "heading")
        if note:
            label(note)
        if confirm:
            label("Close your FrameSpace apps first. Removing the runtime leaves those apps installed, "
                  "but they cannot open until you reinstall it.")
            button("Remove runtime", lambda: self.change(False), "destructive-action")
            button("Cancel", self.page)
            return
        label("Close FrameSpace apps before updating. SteamVR eye tracking helps sharpen the view when "
              "permitted. Apps receive no gaze coordinates.", "dim-label")
        action = "Install runtime" if not installed else ("Reinstall runtime" if installed == version else "Replace runtime")
        button(action, lambda: self.change(True), "suggested-action")
        if pack:
            label("Your demo pack stays installed. Use the pack's uninstall.sh to remove it with its runtime.")
        elif installed:
            button("Remove runtime…", lambda: self.page(confirm=True))
        button("Close", self.close)

    def change(self, adding):
        try:
            if adding:
                runtime.install(ROOT, SOURCE)
                self.page("Ready. Open a FrameSpace app with SteamVR running.")
            else:
                runtime.remove(ROOT)
                self.page("Runtime removed. You can now uninstall FrameSpace Installer in Discover.")
        except (OSError, ValueError) as exc:
            self.page(str(exc))


if __name__ == "__main__":
    app = Gtk.Application(application_id=APP_ID)
    app.connect("activate", lambda a: (a.get_active_window() or Window(a)).present())
    sys.exit(app.run(sys.argv))
