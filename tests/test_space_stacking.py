#!/usr/bin/env python3
"""Blocks stacked on a hand (samples/Blocks on framespace --headless): the testbench's right
hand takes one off the wall and puts it on the left hand's palm, or its back, where it stays as
that hand moves, as unsteadily as tracked hands do, and goes out of sight for a moment. Where the
blocks are is what framespace tells ft-handview.

Skipped where the programs aren't built, as test_space_blocks.py is.
Run: python3 tests/test_space_stacking.py"""
import math
import random
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_space_blocks as blocks  # noqa: E402  (as a module: its own tests aren't run twice)
from test_space_blocks import SIDE, hands  # noqa: E402
from test_space_hands import HEAD, fakes, handshape  # noqa: E402

UP, DOWN = [0, 0, 0, 1], [1, 0, 0, 0]   # which way the palm faces
ENDS = [hands.INDEX, hands.THUMB]
PALM = [0, 9]
UNSTEADY = 0.0004   # metres, as the recorded hands were


class SpaceStackingTest(blocks.SpaceBlocksTest):
    test_a_finger_pushes_a_block = None   # (these run in test_space_blocks.py)
    test_a_thumb_and_a_finger_take_one_by_its_sides = None
    test_a_pinch_picks_one_up_and_throws_it = None

    def setUp(self):
        super().setUp()
        self.wander = random.Random(1)

    def put(self, side, point, marks, shape, turn=DOWN, shake=0.0):
        """A hand's marks' middle at a point, `shake` metres unsteady, and now and then much more."""
        shake *= self.wander.choice([1] * 24 + [6])
        at = handshape.hand(side, [0, 0, 0], turn, shape)['pts']
        tip = [sum(at[m][k] for m in marks) / len(marks) for k in range(3)]
        self.hands.poses[side] = ([point[k] - HEAD[k] - tip[k] + self.wander.gauss(0, shake) for k in range(3)], turn, shape)

    def move(self, seconds, **ways):
        """Hands on their way: side -> (a point for a time from 0 to 1, marks, shape, turn, shake)."""
        start = time.monotonic()
        # Advance the same seeded path through the exact endpoint each run.
        # A wall-time loop skips the final pose and changes the noise sequence.
        frames = round(60 * seconds)
        for frame in range(1, frames + 1):
            t = frame / frames
            for side, (way, *how) in ways.items():
                self.put(side, way(t), *how)
            self.hands.write()
            time.sleep(max(0, start + t * seconds - time.monotonic()))

    def solids(self):
        return [middle for flags, middle, radius in self.around() if flags & 1 and abs(radius - SIDE / 2 * math.sqrt(3)) < 0.004]

    def on(self, x, z):
        """How high the blocks over a place are, lowest first."""
        return sorted(m[1] for m in self.solids() if math.hypot(m[0] - x, m[2] - z) < 0.05)

    def serve(self, turn):
        """The left hand held out flat, the wall's top block put on it. Where its palm is."""
        palm = self.room(-0.2, 1.13, -0.5)
        still = (lambda t: palm, PALM, 'open', turn, 0.0)
        top = self.block(4)
        ends = lambda a, b: (lambda t: [p + (q - p) * t for p, q in zip(a, b)])
        down = [palm[0], palm[1] + 0.11, palm[2]]
        over = [top[0], top[1] + 0.26, top[2]]
        grip = [top[0], top[1] + 0.035, top[2]]
        for tries in range(3):
            self.move(0.5, left=still, right=(ends(over, grip), ENDS, 'open'))
            # Pinch selection samples the first closed sighting. Let the
            # tracked fingertips reach the grip before closing.
            self.move(0.1, left=still, right=(ends(grip, grip), ENDS, 'open'))
            self.move(0.3, left=still, right=(ends(grip, grip), ENDS, 'pinch'))
            self.move(0.4, left=still, right=(ends(grip, over), ENDS, 'pinch'))
            if any(math.dist(m, over) < 0.12 for m in self.solids()):
                break
            self.move(0.2, left=still, right=(ends(over, over), ENDS, 'open'))
        self.said.wait(lambda line: line == 'picked up a block', 3)
        lift = [palm[0], over[1], palm[2]]
        self.move(0.6, left=still, right=(ends(over, lift), ENDS, 'pinch'))
        self.move(0.6, left=still, right=(ends(lift, down), ENDS, 'pinch'))
        self.move(0.3, left=still, right=(ends(down, down), ENDS, 'pinch'))
        self.move(0.2, left=still, right=(ends(down, down), ENDS, 'open'))
        self.said.wait(lambda line: line == 'let go of a block', 3)
        self.move(0.4, left=still, right=(ends(down, lift), ENDS, 'open'))
        del self.hands.poses['right']
        self.move(0.5, left=still)
        return palm

    def stays(self, turn):
        palm = self.serve(turn)
        self.assertEqual(len(self.on(palm[0], palm[2])), 1, 'it lies on the hand')
        high = self.on(palm[0], palm[2])[0] - palm[1]
        print('lies', round(high * 1000), 'mm over the middle of the hand', flush=True)
        self.assertGreater(high, SIDE / 2 + 0.005)
        self.assertLess(high, SIDE / 2 + 0.025)
        # as unsteady as a tracked hand
        self.move(3, left=(lambda t: palm, PALM, 'open', turn, UNSTEADY))
        self.assertEqual(len(self.on(palm[0], palm[2])), 1, 'unsteady')
        # out of sight for a moment
        del self.hands.poses['left']
        self.move(0.25)
        self.move(0.4, left=(lambda t: palm, PALM, 'open', turn, 0.0))
        self.assertEqual(len(self.on(palm[0], palm[2])), 1, 'lost and found')
        # carried about, half a metre a second at its fastest
        way = lambda t: [palm[0] - 0.12 * math.sin(2 * math.pi * t), palm[1] + 0.08 * math.sin(4 * math.pi * t), palm[2] + 0.05 * math.sin(2 * math.pi * t)]
        self.move(3, left=(way, PALM, 'open', turn, UNSTEADY))
        self.assertEqual(len(self.on(palm[0], palm[2])), 1, 'carried about')
        # and off it goes when the hand does
        self.move(0.5, left=(lambda t: [palm[0] - 0.5 * t * t, palm[1] - 0.6 * t, palm[2]], PALM, 'open', turn, 0.0))
        return palm

    def test_a_block_stays_on_the_palm(self):
        self.stays(UP)

    def test_a_block_stays_on_the_back_of_the_hand(self):
        self.stays(DOWN)


if __name__ == '__main__':
    unittest.main()
