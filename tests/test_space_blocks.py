#!/usr/bin/env python3
"""An app that plays with hands in the shared space, from the hands' files to what its physics
does: the Blocks sample (space/samples/Blocks), built with the SDK, on ft-space --headless. A
ray at its window brings out a table of blocks; the testbench's fake fingers push one,
and a pinch picks one up, carries it and throws it.

It runs the built programs (screens/build.sh, space/samples/bundle.sh space/samples/Blocks) and
is skipped where they aren't built, are older than their sources, or there is no GPU to draw on.
Run: python3 space/tests/test_space_blocks.py"""
import json
import os
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_space_hands as hands  # noqa: E402  (as a module: its own tests aren't run twice)
from test_space_hands import apps  # noqa: E402

SAMPLE = apps.REPO / 'space/samples/Blocks'
APP = SAMPLE / '.build/bundle/Blocks'
SOURCES = [*(SAMPLE / 'Sources').glob('*'), *(p for p in (apps.REPO / 'space/sdk/Sources').rglob('*') if p.is_file())]
SIDE, HEIGHT, AWAY = 0.045, 0.85, 0.55   # the blocks and the table (Table.swift)


class SpaceBlocksTest(hands.SpaceHandsTest):
    test_a_fingertip_taps_the_ball = None   # (these run in test_space_hands.py)
    test_both_hands_at_once = None
    test_what_is_in_front_of_a_hand_goes_over_it = None

    def setUp(self):
        apps.built()
        if not APP.exists() or any(src.stat().st_mtime > APP.stat().st_mtime for src in SOURCES):
            raise unittest.SkipTest(f'{APP.relative_to(apps.REPO)} is not built, or older than its sources (space/samples/bundle.sh space/samples/Blocks)')
        apps.SpaceAppsTest.setUp(self)
        self.hands = hands.fakes.Hands(fake_dir=self.hands_dir + '/fake', hands_dir=self.hands_dir)
        self.hands.started -= 10   # (nobody else writes these)
        self.addCleanup(self.hands.close)
        allowed = self.dir / 'permissions.json'
        allowed.write_text(json.dumps({'hands': {'Blocks': True}}))
        proc = apps.subprocess.Popen(['stdbuf', '-oL', str(APP)], stdout=apps.subprocess.PIPE, text=True,
                                     env={**os.environ, 'FT_SPACE_SOCKET': self.apps, 'FT_SPACE_PERMISSIONS': str(allowed)})
        self.addCleanup(apps.stop, proc)
        self.said = apps.Lines(proc)
        self.bring_out()
        self.show(1.2)

    def scenes(self):
        """kind -> (where it is, its box's corners)."""
        found = {}
        for line in self.ask('scenes').split('\n')[1:]:
            words = line.split()
            found[words[2]] = [float(v) for v in words[3:6]], [float(v) for v in words[7:10]], [float(v) for v in words[10:13]]
        return found

    def bring_out(self):
        """Presses down the middle of the window till the button that opens the table is met."""
        end = time.monotonic() + 10
        while 'window' not in self.scenes() and time.monotonic() < end:
            time.sleep(0.1)
        time.sleep(0.5)
        at, lo, hi = self.scenes()['window']
        glass, y = at[2] + lo[2], at[1] + hi[1]
        while y > at[1] + lo[1]:
            ray = f'point 1 {at[0]} {y} {glass + 0.3} 0 0 -1'
            for line in (ray, ray + ' down', ray, 'point 1 off'):
                self.ask(line)
                time.sleep(0.06)
            scenes = self.scenes()
            if 'immersive' in scenes:
                self.at = scenes['immersive'][0]
                return
            y -= 0.02
        self.fail('nothing on the window opens the table')

    def block(self, row, x=0.0, z=0.0, y=0.0):
        """By the middle of a row's wall, as far off as asked."""
        return self.room(x, HEIGHT + (row + 0.5) * SIDE + y, -AWAY + z)

    def test_a_finger_pushes_a_block(self):
        for k in range(14):
            self.show(0.03, right=(self.block(2, z=0.1 - 0.01 * k), [hands.INDEX], 'point'))
        self.said.wait(lambda line: line == 'pushed a block', 3)

    def test_a_thumb_and_a_finger_take_one_by_its_sides(self):
        ends = [hands.INDEX, hands.THUMB]
        for k in range(6):   # 5 cm apart: one above a block, one below it
            self.show(0.05, right=(self.block(4, z=0.2 - 0.04 * k), ends, 'reach'))
        self.said.wait(lambda line: line == 'picked up a block', 3)
        for k in range(10):
            self.show(0.03, right=(self.block(4, y=0.01 * k), ends, 'reach'))
        with self.assertRaises(AssertionError, msg='held all the while'):
            self.said.wait(lambda line: line == 'let go of a block', 0.05)
        self.show(0.1, right=(self.block(4, y=0.1), ends, 'open'))
        self.said.wait(lambda line: line == 'let go of a block', 3)

    def test_a_pinch_picks_one_up_and_throws_it(self):
        ends = [hands.INDEX, hands.THUMB]
        for k in range(12):   # from above, not to touch it: that would push it, or take it by its sides
            self.show(0.03, right=(self.block(4, y=0.09 - 0.005 * k), ends, 'open'))
        self.show(0.2, right=(self.block(4, y=0.035), ends, 'pinch'))
        for k in range(10):
            self.show(0.03, right=(self.block(4, y=0.035 + 0.01 * k), ends, 'pinch'))
        self.said.wait(lambda line: line == 'picked up a block', 3)
        self.show(0.1, right=(self.block(4, y=0.15), ends, 'open'))
        self.said.wait(lambda line: line == 'let go of a block', 3)


if __name__ == '__main__':
    unittest.main()
