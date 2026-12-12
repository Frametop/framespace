"""Exercise the pinned upstream release from outside the source tree."""
import math
import os
import subprocess
import time
import unittest

import test_space_input as inputs


class DicerTest(inputs.Pointing):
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
        for _ in range(4):
            self.drawn.wait(lambda line: line.startswith('drew '))
        self.point(button, False)
        said.wait(lambda line: line == 'Up')
        for _ in range(4):
            self.drawn.wait(lambda line: line.startswith('drew '))
        self.assertIsNone(proc.poll())


if __name__ == '__main__':
    unittest.main()
