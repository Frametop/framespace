"""Cast into FishSlop AR's pond with a controller ray and with the fake tracker's fingertips."""
import os
import subprocess
import time
import unittest

import test_space_hands as hands


class FishingTest(hands.SpaceHandsTest):
    test_a_fingertip_taps_the_ball = None
    test_both_hands_at_once = None
    test_what_is_round_a_hand_is_told = None

    def setUp(self):
        sample = hands.apps.REPO / 'samples/FishSlopAR'
        app = sample / '.build/bundle/FishSlopAR'
        sources = [p for folder in ('Core', 'Sources') for p in (sample / folder).glob('*.swift')]
        if not app.exists() or any(p.stat().st_mtime > app.stat().st_mtime for p in sources):
            self.skipTest('run samples/bundle.sh samples/FishSlopAR')
        hands.apps.SpaceAppsTest.setUp(self)
        self.hands = hands.fakes.Hands(fake_dir=self.hands_dir + '/fake', hands_dir=self.hands_dir)
        self.hands.started -= 10
        self.addCleanup(self.hands.close)
        env = dict(os.environ, FRAMESPACE_SOCKET=self.apps, HOME=str(self.dir), XDG_CONFIG_HOME=str(self.dir))
        proc = subprocess.Popen(['stdbuf', '-oL', app], cwd=self.dir, env=env, stdout=subprocess.PIPE, text=True)
        self.addCleanup(hands.apps.stop, proc)
        self.said = hands.apps.Lines(proc)
        until = time.monotonic() + 8
        while 'window' not in self.ask('scenes'):
            self.assertIsNone(proc.poll())
            self.assertLess(time.monotonic(), until)
            time.sleep(0.05)
        time.sleep(0.3)
        # Go fishing, below the gear in the initial window.
        self.point(0, 1.41, True)
        self.point(0, 1.41, False)
        self.ask('point 1 off')
        while 'immersive' not in self.ask('scenes'):
            self.assertIsNone(proc.poll())
            self.assertLess(time.monotonic(), until)
            time.sleep(0.05)
        self.show(1.2)

    def point(self, x, y, down):
        self.assertEqual(self.ask(f'point 1 {x} {y} 0.3 0 0 -1' + (' down' if down else '')), 'ok')
        time.sleep(0.15)

    def check_cast(self):
        self.said.wait(lambda line: line == 'FishSlop AR: casting', 3)
        self.said.wait(lambda line: line == 'FishSlop AR: approach', 3)
        self.said.wait(lambda line: line in ('FishSlop AR: watching', 'FishSlop AR: fighting'), 6)

    def test_controller_cast(self):
        for y, down in [(1.17, True), (1.07, True), (1.07, False)]:
            self.point(0.09, y, down)
        self.check_cast()

    def test_pinch_cast(self):
        ends = [hands.INDEX, hands.THUMB]
        self.show(0.3, right=([0.09, 1.17, -0.43], ends, 'open'))
        self.show(0.3, right=([0.09, 1.17, -0.43], ends, 'pinch'))
        for i in range(1, 13):
            self.show(0.04, right=([0.09, 1.17, -0.43 - 0.01 * i], ends, 'pinch'))
        self.show(0.2, right=([0.09, 1.17, -0.55], ends, 'open'))
        self.check_cast()


if __name__ == '__main__':
    unittest.main()
