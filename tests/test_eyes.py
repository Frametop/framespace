"""Exercise the real command line in an isolated runtime directory without SteamVR."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import unittest

import test_space_apps as apps


class EyePermissionTest(unittest.TestCase):
    def setUp(self):
        if not apps.SPACE.exists():
            self.skipTest('build runtime first')
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.env = dict(os.environ, XDG_RUNTIME_DIR=directory.name)

    def command(self, *args, binary=apps.SPACE, code=0):
        call = subprocess.run([binary, *args], env=self.env, text=True, capture_output=True, timeout=4)
        self.assertEqual(call.returncode, code, call.stderr)
        return call.stdout.strip()

    def status(self, **kwargs):
        return self.command('--eye-consent', 'status', **kwargs)

    def test_steam_default_and_scoped_overrides(self):
        self.assertEqual(self.status(), 'steam')
        self.command('--eye-consent', 'shadow')
        self.assertEqual(self.status(), 'shadow')
        self.command('--eye-consent', 'steer')
        record, = self.root.glob('framespace-eyes-*')
        self.assertEqual(record.stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.status(), 'steer')
        copy = self.root / 'another-runtime'
        shutil.copy2(apps.SPACE, copy)
        self.assertEqual(self.status(binary=copy), 'steam')
        alias = self.root / 'same-runtime'
        alias.symlink_to(apps.SPACE)
        self.assertEqual(self.status(binary=alias), 'steer')
        self.command('--eye-consent', 'off')
        self.assertTrue(record.is_file())
        self.assertEqual(self.status(binary=alias), 'off')
        self.command('--eye-consent', 'off')
        self.assertEqual(self.status(), 'off')
        self.command('--eye-consent', 'steam')
        self.assertFalse(record.exists())
        self.assertEqual(self.status(), 'steam')

    def test_unsafe_or_expired_records_are_ignored(self):
        self.command('--eye-consent', 'steer')
        record, = self.root.glob('framespace-eyes-*')
        valid = record.read_text()
        now = int(time.clock_gettime(time.CLOCK_BOOTTIME))
        for value in [valid[:-1], valid + 'x', 'steer', '', valid.replace(str(apps.SPACE), '/other'),
                      *[f'{t}\nsteer\n{apps.SPACE}\n' for t in (now - 3601, now + 300)]]:
            record.write_text(value)
            self.assertEqual(self.status(), 'off')
        record.write_text(valid)
        record.chmod(0o644)
        self.assertEqual(self.status(), 'off')
        record.chmod(0o600)
        other = self.root / 'other'
        other.hardlink_to(record)
        self.assertEqual(self.status(), 'off')
        record.unlink()
        record.symlink_to(other)
        self.assertEqual(self.status(), 'off')
        self.command('--eye-consent', 'shadow')
        self.assertEqual(other.read_text(), valid)
        record.unlink()
        os.mkfifo(record)
        self.assertEqual(self.status(), 'off')
        self.root.chmod(0o755)
        self.command('--eye-consent', 'shadow', code=1)
        self.assertEqual(self.status(), 'off')

    def test_quality_cannot_grant_access(self):
        self.command('--eye-consent', 'off')
        for mode in ['shadow', 'gaze', 'inset', 'inset-head']:
            self.command('--headless', self.root / 'preview.png', '--quality', mode, code=2)
            self.command('--backend', 'projection', '--quality', mode, code=2)
            self.command('--quality', mode, '--eye-consent', 'steer', code=2)
            self.assertEqual(self.status(), 'off')
