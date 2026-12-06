#!/usr/bin/env python3
"""Pointing at an app in the shared space (space/DESIGN.md, "Input"), from a ray to what the app
hears: ft-space --headless runs the space with no headset, ft-space-demo builds its volume, and
ft-space's `point` command stands in for a controller's laser. A press let go on the ball taps it,
one on the cone that moves drags it, the `input` command says what the ray is on, and a press
let go on the scene's close button closes it.

It runs the built programs (screens/build.sh) and is skipped where they aren't built, are older
than their sources, or there is no GPU to draw on.
Run: python3 space/tests/test_space_input.py"""
import math
import subprocess
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_space_apps as apps  # noqa: E402  (as a module: its own test isn't run twice)


class Pointing(apps.SpaceAppsTest):
    """ft-space --headless with one app, and rays at its one scene through `point`."""

    def start(self, kind, program, *args):
        """Runs `program` (an app) with `args`, waits until its scene is placed, and reads where it stands."""
        self.proc = subprocess.Popen([str(program), *args, '--socket', self.apps, '--seconds', '30'], stdout=subprocess.PIPE, text=True)
        self.addCleanup(apps.stop, self.proc)
        self.said = apps.Lines(self.proc)
        self.said.wait(lambda line: line == 'placed')
        answer = self.ask('scenes').split('\n')
        self.assertEqual(answer[0], 'ok 1')
        words = answer[1].split()
        self.assertEqual(words[2], kind)
        x, y, z, yaw = map(float, words[3:7])
        self.lo, self.hi = list(map(float, words[7:10])), list(map(float, words[10:13]))
        self.at, self.yaw = (x, y, z), math.radians(yaw)

    def room(self, local):
        """A point in the scene's own space, in the room."""
        c, s = math.cos(self.yaw), math.sin(self.yaw)
        lx, ly, lz = local
        return (self.at[0] + c * lx + s * lz, self.at[1] + ly, self.at[2] - s * lx + c * lz)

    def point(self, local, down, aside=0.0):
        """The ray from 1 m in front of the scene at `local`, shifted `aside` along the scene's x."""
        front = (math.sin(self.yaw), 0, math.cos(self.yaw))
        tx, ty, tz = self.room(local)
        side = (math.cos(self.yaw) * aside, 0, -math.sin(self.yaw) * aside)
        origin = (tx + front[0] + side[0], ty, tz + front[2] + side[2])
        line = 'point 1 ' + ' '.join(f'{v:.4f}' for v in (*origin, -front[0], 0, -front[2]))
        self.assertEqual(self.ask(line + (' down' if down else '')), 'ok')

    def settle(self):
        """Lets ft-space take a few ticks with the ray as it is."""
        time.sleep(0.15)

    # the inherited tests run in test_space_apps.py
    test_an_app_shows_in_both_eyes_and_goes_with_it = None
    test_refused_commands_draw_nothing = None


class SpaceInputTest(Pointing):
    def setUp(self):
        super().setUp()
        self.start('volume', apps.DEMO, '--still')

    def test_a_press_let_go_on_the_ball_taps_it(self):
        ball = (0, -0.11, 0)
        self.point(ball, False)
        self.settle()
        self.assertRegex(self.ask('input'), r'^ok\n1000001 \d+ 1 12 entity 0\n$')
        self.point(ball, True)
        self.settle()
        self.point(ball, False)
        self.said.wait(lambda line: line == 'tap 12')
        self.assertEqual(self.ask('point 1 off'), 'ok')

    def test_a_press_that_moves_drags_the_cone(self):
        cone = (0.18, -0.1, 0)
        self.point(cone, True)
        self.settle()
        self.point(cone, True, aside=0.03)
        self.said.wait(lambda line: line == 'drag 13 begin')
        self.point(cone, True, aside=0.06)
        self.said.wait(lambda line: line == 'drag 13 change')
        self.point(cone, False, aside=0.06)
        self.said.wait(lambda line: line == 'drag 13 end')

    def test_the_close_button_closes_the_scene(self):
        close = (-0.1, self.lo[1] - 0.035, self.hi[2])
        self.point(close, False)
        self.settle()
        self.assertRegex(self.ask('input'), r'1000001 \d+ 1 0 close 0')
        self.point(close, True)
        self.settle()
        self.point(close, False)
        self.said.wait(lambda line: line == 'closed')
        self.assertEqual(self.ask('scenes'), 'ok 0')



if __name__ == '__main__':
    unittest.main()
