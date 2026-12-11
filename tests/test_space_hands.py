#!/usr/bin/env python3
"""Hands in the shared space (space/DESIGN.md), from the files ft-hands publishes to what an app
hears and what's drawn: ft-space --headless reads the hands the testbench's fake tracker writes
in a folder of the test's own. A fingertip that goes into the ball taps it, a pinch at the cone
drags it, both hands at once, and what's round a hand is told as ft-handview is told it.

It runs the built programs (screens/build.sh) and is skipped where they aren't built, are older
than their sources, or there is no GPU to draw on.
Run: python3 space/tests/test_space_hands.py"""
import socket
import struct
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_space_apps as apps  # noqa: E402  (as a module: its own test isn't run twice)

sys.path.insert(0, str(apps.REPO / 'testbench'))
from frame_testbench import fakes, handshape  # noqa: E402

HEAD = (0, 1.6, 0)   # the headless head: level, looking along -z
INDEX, THUMB = 8, 4
AHEAD = [1, 0, 0, 0]


class SpaceHandsTest(apps.SpaceAppsTest):
    test_an_app_shows_in_both_eyes_and_goes_with_it = None   # (these run in test_space_apps.py)
    test_refused_commands_draw_nothing = None

    def options(self):
        made = tempfile.TemporaryDirectory(prefix='ft-space-hands-')
        self.addCleanup(made.cleanup)
        self.hands_dir = made.name
        self.heard = None
        self.handview = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
        self.addCleanup(self.handview.close)
        self.addCleanup(self.handview.shutdown, socket.SHUT_RD)
        self.handview.bind('\0ft_space_hands_test_' + made.name.rsplit('-', 1)[1])
        threading.Thread(target=self.listen, daemon=True).start()
        return ['--hands', made.name, '--solids', self.handview.getsockname()[1:].decode()]

    def listen(self):
        """Keeps the last of what ft-handview would be told."""
        try:
            while True:
                self.heard = self.handview.recv(1 << 16)
        except OSError:   # closed
            pass

    def setUp(self):
        super().setUp()
        self.hands = fakes.Hands(fake_dir=self.hands_dir + '/fake', hands_dir=self.hands_dir)
        self.hands.started -= 10   # (nobody else writes these)
        self.addCleanup(self.hands.close)
        proc = apps.subprocess.Popen([str(apps.DEMO), '--still', '--socket', self.apps, '--seconds', '60'], stdout=apps.subprocess.PIPE, text=True)
        self.addCleanup(apps.stop, proc)
        self.said = apps.Lines(proc)
        self.said.wait(lambda line: line == 'placed')
        words = self.ask('scenes').split('\n')[1].split()
        self.at = [float(v) for v in words[3:6]]   # (straight ahead: not turned)
        self.show(1.2)   # the hands files are looked for once a second

    def show(self, seconds, **hands):
        """The hands given (side -> (point, landmark or landmarks' middle, shape)) for a while, as ft-hands writes them."""
        for side in ('left', 'right'):
            if side not in hands:
                self.hands.poses.pop(side, None)
                continue
            point, marks, shape = hands[side]
            at = handshape.hand(side, [0, 0, 0], AHEAD, shape)['pts']
            tip = [sum(at[m][k] for m in marks) / len(marks) for k in range(3)]
            self.hands.poses[side] = ([point[k] - HEAD[k] - tip[k] for k in range(3)], AHEAD, shape)
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.hands.write()
            time.sleep(1 / 60)

    def room(self, x, y, z):
        return [self.at[0] + x, self.at[1] + y, self.at[2] + z]

    def test_a_fingertip_taps_the_ball(self):
        for z in (0.2, 0.12, 0.055, 0.12, 0.2):   # the ball's face is 7 cm in front of its middle
            self.show(0.1, right=(self.room(0, -0.11, z), [INDEX], 'point'))
        self.said.wait(lambda line: line == 'tap 12')

    def test_both_hands_at_once(self):
        ball, cone = lambda z: (self.room(0, -0.11, z), [INDEX], 'point'), lambda x, shape: (self.room(x, -0.14, 0.05), [INDEX, THUMB], shape)
        self.show(0.2, right=cone(0.18, 'open'))
        self.show(0.2, right=cone(0.18, 'pinch'), left=ball(0.12))
        self.show(0.1, right=cone(0.20, 'pinch'), left=ball(0.055))
        self.show(0.2, right=cone(0.24, 'pinch'), left=ball(0.055))
        self.said.wait(lambda line: line == 'drag 13 begin')
        self.show(0.2, right=cone(0.24, 'pinch'), left=ball(0.2))
        self.said.wait(lambda line: line == 'tap 12')
        self.show(0.2, right=cone(0.24, 'open'))
        self.said.wait(lambda line: line == 'drag 13 end')

    def around(self):
        """The shared space's things as ft-handview would have them now: (flags, the middle, the radius) each."""
        heard = self.heard
        self.assertIsNotNone(heard)
        word, session, count, size = struct.unpack_from('<8sQII', heard)
        self.assertEqual((word, size, len(heard)), (b'solids \0', 152, 24 + count * 152))
        things = [struct.unpack_from('<4I34f', heard, 24 + k * 152) for k in range(count)]
        for mesh, first, number, *_ in things:   # ...each with its shape there to be read
            shape = Path(self.hands_dir, 'solids', f'{session}-{mesh}').read_bytes()
            self.assertEqual(shape[:8], b'FTSOLID1')
            self.assertLessEqual(first + number, struct.unpack_from('<2I', shape, 8)[1])
        return [(thing[3], thing[-4:-1], thing[-1]) for thing in things]

    def test_what_is_round_a_hand_is_told(self):
        self.show(0.4, right=(self.room(0, -0.1, 0.2), [9], 'open'))
        balls = [radius for flags, middle, radius in self.around() if flags & 1 and abs(middle[0] - self.at[0]) < 0.02]
        self.assertTrue(balls)   # (by the ball, and as solid as it is)
        self.show(0.4, right=(self.room(0.9, 0.3, 0.2), [9], 'open'))
        self.assertEqual(self.around(), [])
        self.show(0.4, right=(self.room(0, -0.1, 0.2), [9], 'open'))
        self.assertTrue(self.around())
        self.show(1.2)
        self.assertEqual(self.around(), [])   # once there are no hands


if __name__ == '__main__':
    unittest.main()
