#!/usr/bin/env python3
"""ft-space (space/) on a made-up whole person, from the file to the pixels: the importer writes
the person's model file, and ft-space --snapshot stands it in the room as a volume and draws both
eyes' views of it through its sheet, side by side, clear where it isn't. The person is in both
views, narrow from the side, larger when scaled up; what can't be drawn (no file, a hand model, a
scale out of range) ends in an error.

It runs the built programs (avatar/build.sh, screens/build.sh) and is skipped where they aren't
built or there is no GPU to draw on.
Run: python3 space/tests/test_space_picture.py"""
import re
import subprocess
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / 'avatar/tests'))
import bodyfixtures  # noqa: E402
import fixtures  # noqa: E402
from importcase import ImportCase  # noqa: E402
from pngread import read_png  # noqa: E402

TOOL = REPO / 'screens/build/ft-space'
SOURCES = [*(REPO / 'space').glob('*.*'), *(REPO / 'space/sdk/Sources/CFTSpace').rglob('*.[ch]'), *(REPO / 'avatar/view').glob('*'),
           REPO / 'avatar/room/billboard.h', *(REPO / 'avatar').glob('bodyfile.*'), REPO / 'avatar/vec.h']


def built():
    """Skips the test class unless the program is there to run, newer than its sources, with a GPU to draw on."""
    if not TOOL.exists():
        raise unittest.SkipTest('screens/build/ft-space is not built (screens/build.sh)')
    if any(src.stat().st_mtime > TOOL.stat().st_mtime for src in SOURCES):
        raise unittest.SkipTest('screens/build/ft-space is older than its sources (screens/build.sh)')
    if not Path('/dev/dri/renderD128').exists():
        raise unittest.SkipTest('no GPU to draw on')


def imported(case, path):
    done = subprocess.run([str(REPO / 'avatar/build/ft-model-import'), str(path), '--to', str(case.dir / 'out')],
                          capture_output=True, text=True, timeout=120)
    return dict(line.split(' ', 1) for line in done.stdout.splitlines() if ' ' in line)['file']


class SpacePictureTest(ImportCase):
    @classmethod
    def setUpClass(cls):
        built()
        super().setUpClass()
        person = cls.dir / 'person.vrm'
        person.write_bytes(fixtures.glb(bodyfixtures.person('opaque', extras=False), vrm=1, meta={'name': 'x'}))
        cls.model = imported(cls, person)
        hands = cls.dir / 'hands.glb'
        hands.write_bytes(fixtures.glb(fixtures.make()))
        cls.hands = imported(cls, hands)

    def draw(self, *args, model=None, status=0, name='volume'):
        out = self.dir / f'{name}.png'
        done = subprocess.run([str(TOOL), '--snapshot', str(out), model or self.model, *args], capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, status, done.stderr)
        return (read_png(out), done.stdout) if status == 0 else done.stderr

    @staticmethod
    def drawn(picture, half):
        """The pixels of one eye's half (0 left, 1 right) that aren't clear, as (x, y) in that half."""
        width, height, channels, rows = picture
        each = width // 2
        return {(x, y) for y in range(height) for x in range(each) if rows[y][(half * each + x) * channels + 3] > 0}

    def test_both_eyes_see_the_volume(self):
        picture, said = self.draw('--size', '160')
        width, height, channels, rows = picture
        self.assertEqual((width, height, channels), (320, 160, 4))
        for x, y in ((0, 0), (width - 1, 0), (0, height - 1), (width - 1, height - 1)):
            self.assertEqual(rows[y][x * 4 + 3], 0, (x, y))   # clear where it isn't: SteamVR shows the room there
        halves = [self.drawn(picture, half) for half in (0, 1)]
        for half, there in enumerate(halves):
            self.assertGreater(len(there), 300, half)
            ys = [y for _, y in there]
            self.assertGreater(max(ys) - min(ys), 0.4 * height, half)
            self.assertGreater(min(ys), 0), self.assertLess(max(ys), height - 1)   # all of it on its sheet
        self.assertNotEqual(halves[0], halves[1])   # two eyes, two views: it has depth
        self.assertRegex(said, r'on a sheet [0-9.]+ m wide from 1\.[0-9]+ m, 160x160 an eye')

    def test_from_the_side_it_is_narrow(self):
        def span(*args):
            there = self.drawn(self.draw('--size', '160', *args)[0], 0)
            return max(x for x, _ in there) - min(x for x, _ in there)

        front = span()
        # arms out at rest: wide from in front, narrow from the side, however it is seen side on
        self.assertLess(span('--round', '90'), 0.5 * front)
        self.assertLess(span('--yaw', '90'), 0.5 * front)

    def test_scaled_up_its_sheet_grows(self):
        def width(*args):
            return float(re.search(r'on a sheet ([0-9.]+) m wide', self.draw(*args, '--away', '4')[1]).group(1))

        self.assertGreater(width('--scale', '2'), 1.6 * width())

    def test_what_cant_be_drawn_says_why(self):
        self.assertIn('hands and no body', self.draw(model=self.hands, status=1))
        self.assertIn('space:', self.draw(model=str(self.dir / 'missing.ftmodel'), status=1))
        self.assertIn('scale', self.draw('--scale', '20', status=1))
        self.assertIn('usage', self.draw('--away', 'far', status=2))
        self.assertIn('usage', self.draw('--side', '300', status=2))   # a live option, not a picture's


if __name__ == '__main__':
    unittest.main()
