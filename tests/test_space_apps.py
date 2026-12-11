#!/usr/bin/env python3
"""framespace's apps (DESIGN.md), from an app's process to the pixels: framespace --headless
runs the shared space with no headset, framespace-demo connects through the apps' C library and
builds its volume, and the picture framespace draws must show it in both eyes: the blue cube, the
green cone and the checkered base. framespace's own commands see the app, and when the app goes
its volume goes with it.

It runs the built programs (runtime/build.sh) and is skipped where they aren't built, are older
than their sources, or there is no GPU to draw on.
Run: python3 tests/test_space_apps.py"""
import os
import queue
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / 'tests/support'))
from pngread import read_png  # noqa: E402

SPACE = REPO / 'runtime/build/framespace'
DEMO = REPO / 'runtime/build/framespace-demo'
SOURCES = [*(REPO / 'runtime').glob('*.*'), *(REPO / 'sdk/Sources/CFTSpace').rglob('*.[ch]'), *(REPO / 'demo').glob('*')]


def built():
    for tool in (SPACE, DEMO):
        if not tool.exists():
            raise unittest.SkipTest(f'{tool.relative_to(REPO)} is not built (runtime/build.sh)')
        if any(src.stat().st_mtime > tool.stat().st_mtime for src in SOURCES):
            raise unittest.SkipTest(f'{tool.relative_to(REPO)} is older than its sources (runtime/build.sh)')
    if not Path('/dev/dri/renderD128').exists():
        raise unittest.SkipTest('no GPU to draw on')


def stop(proc):
    proc.kill()
    proc.wait()
    proc.stdout.close()


class Lines:
    """A program's stdout, a line at a time, waited for."""

    def __init__(self, proc):
        self.q = queue.Queue()
        def read():
            try:
                for line in proc.stdout:
                    self.q.put(line.rstrip('\n'))
            except ValueError:   # closed by stop()
                pass

        threading.Thread(target=read, daemon=True).start()

    def wait(self, test, seconds=10):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            try:
                line = self.q.get(timeout=max(0.01, end - time.monotonic()))
            except queue.Empty:
                break
            if test(line):
                return line
        raise AssertionError('timed out')


class SpaceAppsTest(unittest.TestCase):
    SIZE = 160   # each eye's picture, pixels square

    def setUp(self):
        built()
        made = tempfile.TemporaryDirectory(prefix='framespace-apps-')
        self.addCleanup(made.cleanup)
        self.dir = Path(made.name)
        self.picture = self.dir / 'space.png'
        tag = f'{os.getpid()}_{id(self)}'
        self.own, self.apps = f'framespace_test_{tag}', f'framespace_app_test_{tag}'
        self.space = subprocess.Popen([str(SPACE), '--headless', str(self.picture), '--size', str(self.SIZE), '--seconds', '60', '--socket', self.own,
                                       '--apps', self.apps, *self.options()], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.addCleanup(stop, self.space)
        self.drawn = Lines(self.space)
        self.drawn.wait(lambda line: line.startswith('framespace: headless'))

    def options(self):
        """More of framespace's options."""
        return []

    def ask(self, line):
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as s:
            s.bind('')   # an address of its own, for the answer
            s.settimeout(5)
            s.sendto(line.encode(), '\0' + self.own)
            return s.recv(4096).decode()

    def demo(self):
        proc = subprocess.Popen([str(DEMO), '--still', '--socket', self.apps, '--seconds', '30'], stdout=subprocess.PIPE, text=True)
        self.addCleanup(stop, proc)
        said = Lines(proc)
        said.wait(lambda line: line == 'placed')
        return proc

    def picture_now(self):
        """The picture after everything so far was drawn."""
        version = int(self.drawn.wait(lambda line: line.startswith('drew ')).split()[1])
        while True:
            try:
                version = int(self.drawn.wait(lambda line: line.startswith('drew '), seconds=0.3).split()[1])
            except AssertionError:
                break
        return version, read_png(self.picture)

    @staticmethod
    def colours(picture, half):
        """How many pixels of one eye's half are blue, green and grey, and how many aren't clear."""
        width, height, channels, rows = picture
        each = width // 2
        blue = green = grey = drawn = 0
        for y in range(height):
            for x in range(half * each, (half + 1) * each):
                r, g, b, a = rows[y][x * channels:x * channels + 4]
                if a == 0:
                    continue
                drawn += 1
                blue += b > r + 80 and b > g + 30
                green += g > r + 60 and g > b + 40
                grey += abs(r - g) < 12 and b >= g and 60 < r < 245
        return blue, green, grey, drawn

    def test_an_app_shows_in_both_eyes_and_goes_with_it(self):
        proc = self.demo()
        _, picture = self.picture_now()
        width, height, _, _ = picture
        self.assertEqual((width, height), (320, 160))
        for half in (0, 1):
            blue, green, grey, drawn = self.colours(picture, half)
            self.assertGreater(blue, 100, half)    # the cube
            self.assertGreater(green, 100, half)   # the cone
            self.assertGreater(grey, 100, half)    # the base's checks, and the metal ball
        self.assertIn('1 apps, 1 scenes', self.ask('state'))

        stop(proc)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline and '0 apps' not in self.ask('state'):
            time.sleep(0.05)
        self.assertIn('0 apps, 0 scenes', self.ask('state'))
        _, picture = self.picture_now()
        self.assertEqual(self.colours(picture, 0)[3] + self.colours(picture, 1)[3], 0)   # nothing left: the room shows through

    def test_refused_commands_draw_nothing(self):
        self.demo()
        self.picture_now()
        self.assertEqual(self.ask('list'), 'ok 0')
        self.assertIn('error', self.ask('front nothing'))
        self.assertIn('error', self.ask('add x /nonexistent.ftmodel'))
        with self.assertRaises(AssertionError):   # a refused command changes nothing, and nothing is drawn again for it
            self.drawn.wait(lambda line: line.startswith('drew '), seconds=0.5)


if __name__ == '__main__':
    unittest.main()
