"""Exercise the pinned upstream release from outside the source tree."""
import math
import os
import subprocess
import time
import unittest

import test_space_input as inputs


class DicerTest(inputs.Pointing):
    def test_peer_drag_survives_restart(self):
        app = inputs.apps.REPO / 'samples/Dicer/.build/bundle/Dicer'
        if not app.exists():
            self.skipTest('run samples/Dicer/build.sh')
        self.start('volume', inputs.apps.DEMO, '--still')
        cone = (.18, -.1, 0)
        self.point(cone, True)
        self.settle()
        self.point(cone, True, aside=.03)
        self.said.wait(lambda line: line == 'drag 13 begin')

        def scenes(n):
            end = time.monotonic() + 5
            while self.ask('scenes').splitlines()[0] != f'ok {n}':
                self.assertLess(time.monotonic(), end)
                time.sleep(.02)

        for i in range(2):
            with subprocess.Popen([app], cwd=self.dir, env=dict(os.environ, FRAMESPACE_SOCKET=self.apps)) as peer:
                try:
                    scenes(2)
                    self.point(cone, True, aside=.04 + .02 * i)
                    self.said.wait(lambda line: line == 'drag 13 change')
                    self.assertIsNone(peer.poll())
                finally:
                    peer.kill()
            scenes(1)
            self.point(cone, True, aside=.05 + .02 * i)
            self.said.wait(lambda line: line == 'drag 13 change')
        self.point(cone, False, aside=.07)
        self.said.wait(lambda line: line == 'drag 13 end')

    def test_roll(self):
        bundle = inputs.apps.REPO / 'samples/Dicer/.build/bundle'
        if not (bundle / 'Dicer').exists():
            self.skipTest('run samples/Dicer/build.sh')
        for name in ['LICENSE', 'UPSTREAM', 'Dicer']:
            self.assertTrue((bundle / name).stat().st_size)
        models = sorted(p.stem for p in bundle.glob('*.resources/*.usdc'))
        self.assertEqual(models, ['Body'] + [f'Dots{i}' for i in range(1, 7)])
        cwd = self.dir / 'empty'
        cwd.mkdir()
        proc = subprocess.Popen(['stdbuf', '-oL', bundle / 'Dicer'], cwd=cwd,
                                env=dict(os.environ, FRAMESPACE_SOCKET=self.apps),
                                stdout=subprocess.PIPE, text=True)
        self.addCleanup(inputs.apps.stop, proc)
        said = inputs.apps.Lines(proc)
        end = time.monotonic() + 10
        while time.monotonic() < end:
            self.assertIsNone(proc.poll())
            scenes = self.ask('scenes').splitlines()
            if scenes[0] == 'ok 1':
                break
            time.sleep(0.05)
        self.assertEqual(scenes[0], 'ok 1')
        words = scenes[1].split()
        self.assertEqual(words[2], 'volume')
        self.at = tuple(map(float, words[3:6]))
        self.yaw = math.radians(float(words[6]))
        # Upstream adds the die only after all seven ModelEntity loads succeed.
        # The button and window controls alone do not fill the center of either eye.
        while True:
            _, pic = self.picture_now()
            if all(self.colours(pic, eye)[2] > 3000 for eye in range(2)):
                break
            self.assertLess(time.monotonic(), end, 'die missing')
        button = (0, -0.435, 0)
        self.point(button, True)
        said.wait(lambda line: line == 'Down')

        def animation(minimum):
            start = last = time.monotonic()
            count = 0
            while time.monotonic() - start < 5:
                try:
                    self.drawn.wait(lambda line: line.startswith('drew '), seconds=.4)
                except AssertionError:
                    break
                last = time.monotonic()
                count += 1
            self.assertGreater(count, 4)
            self.assertGreater(last - start, minimum, 'animation ended too soon')
            self.assertLess(last - start, 4, 'animation did not settle')

        animation(1.4)
        self.point(button, False)
        said.wait(lambda line: line == 'Up')
        animation(.4)
        self.assertIsNone(proc.poll())


if __name__ == '__main__':
    unittest.main()
