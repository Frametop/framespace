"""Install one native FrameSpace runtime in the user's data directory.

Flatpak grants access only to this prefix. Never execute a host command,
replace a user's apps, or edit a desktop entry from here.
"""
import ctypes
import fcntl
import os
from pathlib import Path
import shutil
import tempfile
from contextlib import contextmanager


PROGRAMS = {"framespace", "framespace-open"}
ACTIONS = {"bindings_fht_hand.json", "bindings_frame_controller.json", "framespace_actions.json"}
EXTRAS = {"grips.py", "RUNTIME_VERSION", "LICENSE", "NOTICES"}


def regular(path):
    return not path.is_symlink() and path.is_file()


def check_bin(folder, *, legacy=False):
    def matches(directory, required, optional=()):
        if directory.is_symlink() or not directory.is_dir():
            return False
        found = {p.name for p in directory.iterdir()}
        return required <= found <= required.union(optional)

    if (not matches(folder, PROGRAMS | {"actions"}, EXTRAS)
            or not matches(folder / "actions", ACTIONS)
            or any(not regular(p) for p in folder.rglob("*") if p != folder / "actions")
            or not all(os.access(folder / name, os.X_OK) for name in PROGRAMS)
            or not (legacy or regular(folder / "RUNTIME_VERSION"))):
        raise ValueError("Unexpected runtime files. Leave this folder intact and check your FrameSpace installation.")


def status(root):
    """Return installed version and whether the native app pack owns removal."""
    if root.is_symlink():
        raise ValueError("The FrameSpace folder is a symbolic link. Manage this custom install separately.")
    pack = regular(root / "menu-entries") and regular(root / "uninstall.sh")
    folder = root / "bin"
    if not folder.exists() and not folder.is_symlink():
        if pack or (root / "VERSION").exists():
            raise ValueError("Incomplete installation. Restore the original pack first.")
        return "", False
    check_bin(folder, legacy=pack)
    marker = folder / "RUNTIME_VERSION"
    if not marker.exists() and pack:
        marker = root / "VERSION"
    if not regular(marker):
        raise ValueError("The installed version is missing.")
    version = marker.read_text().strip()
    if not version:
        raise ValueError("The installed version is empty.")
    return version, pack


@contextmanager
def locked(root):
    root.mkdir(parents=True, exist_ok=True)
    fd = os.open(root, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield
    finally:
        os.close(fd)


def exchange(old, new):
    # Linux RENAME_EXCHANGE keeps bin complete and at its canonical path
    # even if the installer closes while an update is in progress.
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.renameat2(-100, os.fsencode(old), -100, os.fsencode(new), 2):
        err = ctypes.get_errno()
        raise OSError(err, os.strerror(err))


def install(root, source):
    check_bin(source)
    with locked(root):
        version, pack = status(root)
        dest = root / "bin"
        with tempfile.TemporaryDirectory(dir=root, prefix=".runtime-") as tmp:
            staged = Path(tmp) / "bin"
            shutil.copytree(source, staged)
            check_bin(staged)
            marker = Path(tmp) / "VERSION"
            if not pack:
                shutil.copyfile(staged / "RUNTIME_VERSION", marker)
            if version:
                exchange(dest, staged)
            else:
                staged.rename(dest)
            if not pack:
                # Make this prefix recognizable to the native pack installer.
                try:
                    marker.replace(root / "VERSION")
                except OSError:
                    if version:
                        exchange(dest, staged)
                    else:
                        dest.rename(staged)
                    raise


def remove(root):
    with locked(root):
        version, pack = status(root)
        if not version or pack:
            raise ValueError("Use the original pack's uninstaller to remove its apps and runtime together.")
        with tempfile.TemporaryDirectory(dir=root, prefix=".remove-") as tmp:
            (root / "bin").rename(Path(tmp) / "bin")
            (root / "VERSION").unlink(missing_ok=True)
