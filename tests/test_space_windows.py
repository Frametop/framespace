#!/usr/bin/env python3
"""A window in the shared space (space/DESIGN.md, "Windows"), from an app's Cairo and Pango
drawing to the pixels and back: ft-space --headless runs the space, and ft-space-window puts up
a window through libftspace_ui. Both eyes must show its glass, its white text, its blue button
standing out of the glass and its orange ball. A press on the button taps it where it was
pressed, in the button's points, and the app's new text shows; the glass beside the button
stops a ray and taps nothing.

ft-space-window is built in the SDK container (space/sdk/build.sh there), ft-space by
screens/build.sh. It's skipped where either isn't built or is older than its sources, or there
is no GPU to draw on.
Run: python3 space/tests/test_space_windows.py"""
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_space_apps as apps  # noqa: E402  (as modules: their own tests aren't run twice)
import test_space_input as pointing  # noqa: E402

WINDOW = apps.REPO / 'space/sdk/build/ft-space-window'
UI_SOURCES = [*(apps.REPO / 'space/sdk/Sources').rglob('*.[ch]'), apps.REPO / 'space/demo/ft-space-window.c']

# where ft-space-window puts things, in its scene's space (metres): the button's middle, 12 mm
# out of the glass at the back of a window 0.12 m deep, and a bare part of the glass
BUTTON = (-0.148, -0.11, -0.046)
BARE = (0.15, -0.1, -0.06)


def window_built():
    if not WINDOW.exists():
        raise unittest.SkipTest('space/sdk/build/ft-space-window is not built (space/sdk/build.sh in the SDK container)')
    if any(src.stat().st_mtime > WINDOW.stat().st_mtime for src in UI_SOURCES):
        raise unittest.SkipTest('space/sdk/build/ft-space-window is older than its sources (space/sdk/build.sh in the SDK container)')


def counts(picture, half):
    """Pixels of one eye's half: glass (see-through grey), white, blue and orange."""
    width, height, channels, rows = picture
    each = width // 2
    glass = white = blue = orange = 0
    for y in range(height):
        for x in range(half * each, (half + 1) * each):
            r, g, b, a = rows[y][x * channels:x * channels + 4]
            if a == 0:
                continue
            glass += 100 < a < 220 and abs(r - g) < 16 and abs(g - b) < 24
            white += a > 200 and min(r, g, b) > 225
            blue += a > 200 and b > 200 and r < 80 and g < 200
            orange += a > 200 and r > 150 and g < r - 40 and b < 90
    return glass, white, blue, orange


class SpaceWindowsTest(pointing.Pointing):
    SIZE = 320   # big enough for the text

    def setUp(self):
        window_built()
        super().setUp()
        self.start('window', WINDOW)

    def test_a_window_shows_in_both_eyes(self):
        _, picture = self.picture_now()
        for half in (0, 1):
            glass, white, blue, orange = counts(picture, half)
            self.assertGreater(glass, 2000, half)   # the glass behind it all
            self.assertGreater(white, 150, half)    # the title and text
            self.assertGreater(blue, 300, half)     # the button, over the glass: not dimmed by it
            self.assertGreater(orange, 100, half)   # the ball, standing out of the window

    def test_the_button_takes_a_tap_and_the_window_changes(self):
        _, before = self.picture_now()
        self.point(BUTTON, False)
        self.settle()
        self.assertRegex(self.ask('input'), r'^ok\n1000001 \d+ 1 101 entity 0\n$')
        self.point(BUTTON, True)
        self.settle()
        self.point(BUTTON, False)
        line = self.said.wait(lambda line: line.startswith('tap button'))
        n, x, y = map(int, re.fullmatch(r'tap button (\d+) (-?\d+) (-?\d+)', line).groups())
        self.assertEqual(n, 1)
        self.assertLess(abs(x - 100), 4)   # the middle of a button 200 x 60 points
        self.assertLess(abs(y - 30), 4)
        self.assertEqual(self.ask('point 1 off'), 'ok')
        _, after = self.picture_now()
        self.assertNotEqual(counts(before, 0)[1], counts(after, 0)[1])   # "Not tapped yet" became "Tapped once"

    def test_the_glass_stops_a_ray_and_takes_nothing(self):
        self.point(BARE, False)
        self.settle()
        self.assertRegex(self.ask('input'), r'1000001 \d+ 1 0 glass 0')
        self.point(BARE, True)
        self.settle()
        self.point(BARE, False)
        with self.assertRaises(AssertionError):
            self.said.wait(lambda line: line.startswith('tap'), seconds=0.5)


if __name__ == '__main__':
    unittest.main()
