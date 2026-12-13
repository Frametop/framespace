"""A standalone runtime can be replaced without taking ownership of an app pack."""
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "install/flatpak"))
import runtime_install as runtime  # noqa: E402


class RuntimeInstallerTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / "data"
        self.bin = self.root / "bin"
        self.source = Path(tmp.name) / "payload"
        (self.source / "actions").mkdir(parents=True)
        for name in runtime.ACTIONS:
            (self.source / "actions" / name).write_text("{}")
        for name in runtime.PROGRAMS:
            (self.source / name).write_text("old")
            (self.source / name).chmod(0o755)
        (self.source / "RUNTIME_VERSION").write_text("0.1.0")

    def test_install_update_and_remove(self):
        runtime.install(self.root, self.source)
        self.assertEqual(runtime.status(self.root), ("0.1.0", False))
        self.assertFalse((self.root / "apps").exists())
        (self.root / "keep").touch()
        (self.source / "RUNTIME_VERSION").write_text("0.1.1")
        (self.source / "framespace").write_text("new")
        runtime.install(self.root, self.source)
        self.assertEqual((self.bin / "framespace").read_text(), "new")
        self.assertEqual(runtime.status(self.root), ("0.1.1", False))
        runtime.remove(self.root)
        self.assertEqual([p.name for p in self.root.iterdir()], ["keep"])

    def test_existing_demo_pack_keeps_apps_and_removal(self):
        shutil.copytree(self.source, self.bin)
        (self.bin / "RUNTIME_VERSION").unlink()
        for name in ["menu-entries", "VERSION", "uninstall.sh"]:
            (self.root / name).write_text("pack")
        (self.root / "apps").mkdir()
        (self.root / "apps/Dicer").touch()
        self.assertEqual(runtime.status(self.root), ("pack", True))
        runtime.install(self.root, self.source)
        self.assertEqual(runtime.status(self.root), ("0.1.0", True))
        with self.assertRaises(ValueError):
            runtime.remove(self.root)
        self.assertTrue((self.root / "apps/Dicer").exists())
        self.assertEqual((self.root / "menu-entries").read_text(), "pack")
        self.assertEqual((self.root / "VERSION").read_text(), "pack")

    def test_failure_and_unknown_files_leave_old_version(self):
        runtime.install(self.root, self.source)
        (self.source / "framespace").write_text("new")
        with patch.object(runtime, "exchange", side_effect=OSError("interrupted")):
            with self.assertRaises(OSError):
                runtime.install(self.root, self.source)
        self.assertEqual((self.bin / "framespace").read_text(), "old")
        (self.bin / "other").touch()
        with self.assertRaises(ValueError):
            runtime.install(self.root, self.source)
        with self.assertRaises(ValueError):
            runtime.remove(self.root)
        self.assertTrue((self.bin / "other").exists())

    def test_does_not_follow_an_alias(self):
        self.root.mkdir()
        self.bin.symlink_to(self.source)
        with self.assertRaises(ValueError):
            runtime.install(self.root, self.source)
        self.assertTrue((self.source / "framespace").exists())
