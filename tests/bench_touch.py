#!/usr/bin/env python3
"""How many pokes reach an app, and how soon: a fake fingertip pokes the demo's ball over and over
at a hand's speed (30 cm/s, 60 sightings a second), each time a little elsewhere on it. The time
is from the sighting that has the finger well clear of the ball to the app saying it was tapped,
so it's the shared space's own: the cameras and the hand model come before it
(hands/quest/README.md has theirs).

It isn't a test: nothing runs it but you. Run: python3 tests/bench_touch.py [POKES]"""
import statistics
import sys
import time

import test_space_hands as hands

FACE, CLEAR = 0.07, 0.02   # the ball's, and how far outside it a fingertip lets go (touch.cpp's kOutSolid)
STEP = 0.005               # metres a sighting


class Bench(hands.SpaceHandsTest):
    pokes = 50
    test_a_fingertip_taps_the_ball = test_both_hands_at_once = test_what_is_in_front_of_a_hand_goes_over_it = None

    def sight(self, x, y, z):
        at = hands.handshape.hand('right', [0, 0, 0], hands.AHEAD, 'point')['pts'][hands.INDEX]
        point = self.room(x, y, z)
        self.hands.poses['right'] = ([point[k] - hands.HEAD[k] - at[k] for k in range(3)], hands.AHEAD, 'point')
        self.hands.write()
        return time.monotonic()

    def test_every_poke(self):
        """All over the ball's middle."""
        missed = 0
        way = [0.16 - STEP * k for k in range(21)]   # in to 1 cm: further is a drag
        for k in range(self.pokes):
            x, y = 0.02 * (k % 5 - 2), -0.11 + 0.02 * (k // 5 % 5 - 2)
            for z in way + way[::-1]:
                self.sight(x, y, z)
                time.sleep(1 / 60)
            try:
                self.said.wait(lambda line: line.startswith('tap 12'), 1)
            except AssertionError:
                missed += 1
        print(f'{self.pokes - missed} of {self.pokes} pokes told')

    def test_how_soon(self):
        """One poke at a time, the line waited for as the finger leaves."""
        waits = []
        for _ in range(self.pokes):
            for n in range(21):
                self.sight(0, -0.11, 0.16 - STEP * n)
                time.sleep(1 / 60)
            z = 0.06
            while z <= FACE + CLEAR - STEP:
                z += STEP
                self.sight(0, -0.11, z)
                time.sleep(1 / 60)
            at = self.sight(0, -0.11, 0.16)
            # Tracking smooths a sequence of sightings. A single clear sample
            # followed by silence looks like losing tracking mid-press.
            while True:
                try:
                    self.said.wait(lambda line: line == 'tap 12', 1 / 60)
                    break
                except AssertionError:
                    if time.monotonic() - at >= 1:
                        raise
                    self.sight(0, -0.11, 0.16)
            waits.append((time.monotonic() - at) * 1000)
        waits.sort()
        print(f'the app told {statistics.median(waits):.1f} ms after the finger let go (95%: {waits[int(len(waits) * 0.95)]:.1f} ms)')


if __name__ == '__main__':
    if len(sys.argv) > 1:
        Bench.pokes = int(sys.argv.pop(1))
    suite = hands.unittest.TestSuite([Bench('test_every_poke'), Bench('test_how_soon')])
    sys.exit(not hands.unittest.TextTestRunner().run(suite).wasSuccessful())
