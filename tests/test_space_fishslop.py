"""Cast with tracked fingers and steer a hooked fish by rotating a stationary controller."""
import os
import plistlib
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
        allowed = self.dir / 'permissions.json'
        allowed.write_text('{"hands":{"FishSlopAR":true}}')
        env = dict(os.environ, FRAMESPACE_SOCKET=self.apps, HOME=str(self.dir), XDG_CONFIG_HOME=str(self.dir),
                   FRAMESPACE_PERMISSIONS=str(allowed), PULSE_SERVER=f'unix:{self.dir}/no-audio')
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
        return self.said.wait(lambda line: line in ('FishSlop AR: watching', 'FishSlop AR: fighting'), 6)

    def test_pack_up_returns_to_shop(self):
        self.point(0, 1.5, True)
        self.point(0, 1.5, False)
        until = time.monotonic() + 4
        while 'immersive' in self.ask('scenes'):
            self.assertLess(time.monotonic(), until)
            time.sleep(0.05)
        self.assertIn('window', self.ask('scenes'))

        # The Sound page controls are independent and survive leaving the shop.
        _, y = map(float, self.ask('scenes').splitlines()[1].split()[3:5])
        for x, offset in [(0.08, 0.15), (-0.035, -0.033), (0.045, -0.096)]:
            self.point(x, y + offset, True)
            self.point(x, y + offset, False)
        prefs = plistlib.loads((self.dir / 'FishSlopAR.plist').read_bytes())
        self.assertEqual(prefs['FishSlopAR.music'], 'Off')
        self.assertEqual(prefs['FishSlopAR.effects'], 'Soft')

    def test_reopening_pond_leaves_no_lure_at_rest_when_grabbed(self):
        # Look at the solids by the hanging float with a stationary open hand.
        def at_tip(x=0.09, z=-1.606):
            self.show(0.32, left=([x, 1.29, z], [9], 'open'))
            return [p for _, p, _ in self.around()
                    if abs(p[0] - x) < 0.03 and abs(p[2] - z) < 0.04 and 1.23 < p[1] < 1.54]

        original = at_tip()
        self.assertTrue(original)
        self.show(0.12)
        for y in (1.5, 1.41):  # Pack up, then Go fishing again.
            self.point(0, y, True)
            self.point(0, y, False)
            self.ask('point 1 off')
            time.sleep(0.25)
        self.assertIn('immersive', self.ask('scenes'))
        reopened = at_tip()
        self.show(0.12)
        for x in (0.09, 0.18, 0.28, 0.38, 0.45):
            self.assertEqual(self.ask(f'point 1 {x} 1.17 -0.24 0 0 -1 down'), 'ok')
            time.sleep(0.06)
        self.assertEqual(at_tip(), [], 'the old float and line are still hanging at the parked tip')
        self.assertEqual(len(reopened), len(original))
        # The controller took the grip 36 cm right and 19 cm closer.
        self.assertEqual(len(at_tip(0.45, -1.416)), len(original))

    def test_controller_cast(self):
        # Keep the trigger held, tip the wrist down without moving the
        # controller. A point-only drag at this distance cannot cast.
        for pitch in (0, -0.32):
            self.assertEqual(self.ask(f'point 1 0.09 1.17 -0.24 0 {pitch} -1 down'), 'ok')
            time.sleep(0.11)
        if self.check_cast().endswith('watching'):
            self.ask('point 1 0.09 1.17 -0.24 0 -0.1 -1 down')  # one gentle twitch
            self.said.wait(lambda line: line == 'FishSlop AR: fighting', 5)
        # Match each turn while the controller stays at the same xyz.
        for _ in range(10):
            cue = self.said.wait(lambda line: line.startswith('FishSlop AR: '), 6)
            if cue.endswith('tired'):
                break
            self.assertIn(cue, ('FishSlop AR: left', 'FishSlop AR: right'))
            side = -0.45 if cue.endswith('left') else 0.45
            self.assertEqual(self.ask(f'point 1 0.09 1.17 -0.24 {side} -0.32 -1 down'), 'ok')
        else:
            self.fail('matching wrist turns did not tire the fish')
        self.ask('point 1 off')

    def hand_cast(self, shape):
        ends = [hands.INDEX, hands.THUMB]
        self.show(0.3, right=([0.09, 1.17, -0.43], ends, 'open'))
        self.show(0.3, right=([0.09, 1.17, -0.43], ends, shape))
        for i in range(1, 11):
            self.show(0.035, right=([0.09, 1.17, -0.43 - 0.023 * i], ends, shape))
        self.show(0.2, right=([0.09, 1.17, -0.66], ends, shape))
        self.check_cast()

    def test_fist_survives_occlusion_and_a_brief_open_sample(self):
        def pose(x, z, shape='fist'):
            return ([x, 1.17, z], [0, 9], shape)
        self.show(0.25, right=pose(0.09, -0.43, 'open'))
        self.show(0.3, right=pose(0.09, -0.43))
        for step in range(10):
            self.show(0.04, right=pose(0.09 + step * 0.024, -0.43))
        # Well away from the parked grip, so the hand cannot simply re-grab it.
        self.show(0.85)
        self.show(0.1, right=pose(0.306, -0.43, 'open'))
        self.show(0.3, right=pose(0.306, -0.43))
        for step in range(10):
            self.show(0.035, right=pose(0.306, -0.43 - step * 0.024))
        self.check_cast()

    def test_pinch_cast(self):
        self.hand_cast('pinch')

    def test_grasp_cast(self):
        # Fingertips straddle the cork without entering a pinch.
        self.hand_cast('reach')


if __name__ == '__main__':
    unittest.main()
