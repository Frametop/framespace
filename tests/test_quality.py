"""Exercise mode selection at the actual executable and launcher boundaries."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

import test_space_apps as apps


class QualityTest(unittest.TestCase):
    def test_benchmark_cap_is_independent_of_canvas(self):
        apps.built()
        with tempfile.TemporaryDirectory() as tmp:
            picture = Path(tmp) / 'picture.png'
            for args, canvas, cap, fitted in [
                (['--quality', 'uniform'], 512, 2560, 1920),
                (['--size', '1536', '--quality', 'uniform'], 1024, 1536, 1280),
                (['--quality', 'baseline', '--quality', 'uniform', '--side', '640'], 640, 640, 640),
            ]:
                with self.subTest(args=args):
                    cmd = [apps.SPACE, '--headless', picture, '--demo', '--seconds', '.2', '--bench', '3',
                           '--socket', f'qcmd-{os.getpid()}', '--apps', f'qapp-{os.getpid()}', *args]
                    out = subprocess.check_output(cmd, text=True, timeout=15)
                    self.assertIn(f'headless, {canvas}x{canvas} an eye', out)
                    self.assertIn(f'quality uniform cap {cap} ', out)
                    self.assertIn('3 valid', out)
                    self.assertIn(f'bench: {fitted}x', out)

    def test_optical_reference(self):
        apps.built()
        log = subprocess.check_output([apps.SPACE, '--quality-test'], text=True, timeout=20)
        self.assertIn('edge: 2 samples', log)
        self.assertRegex(log, r'inset: [24]x stereo bars, alpha and feather passed')
        self.assertEqual(log.count('eyes: synthetic stereo glance and withdrawal passed'), 2)
        self.assertIn('focus: stereo bars, alpha, occlusion, seam and reuse passed', log)
        self.assertEqual(log.count('focus: off-axis text, occlusion and removal passed'), 2)
        cards = {}
        for line in log.splitlines():
            if line.startswith('chart: eye '):
                fields = line.split()
                cards[int(fields[2]), int(fields[4]), float(fields[6]), float(fields[8])] = (
                    float(fields[10]), float(fields[12]), float(fields[14]))
        self.assertEqual(len(cards), 60)
        for eye in [0, 1]:
            for ink, height in [(14, 8.1), (20, 5.7), (20, 4.)]:
                old = cards[eye, ink, height, 0.]
                label = cards[eye, ink, height, -.125]
                self.assertGreater(label[0], old[0] * 1.08)
                self.assertLess(label[1], old[1])
                self.assertLessEqual(label[2], old[2])
        for eye in [0, 1]:
            for ink, height in [(14, 8.1), (20, 5.7)]:
                normal = cards[eye, ink, height, 0.]
                large = cards[eye, ink, height*1.25, 0.]
                self.assertGreater(large[0], 1.1 * normal[0])
                self.assertLess(large[1], normal[1])
                self.assertLessEqual(large[2], normal[2])

    def test_launcher_preserves_server_default_and_explicit_quality(self):
        with tempfile.TemporaryDirectory() as tmp:
            stub = Path(tmp) / 'server'
            stub.write_text('#!/bin/bash\necho "$@"\n')
            stub.chmod(0o755)
            for flags, modes in [('', []), ('--quality uniform', ['uniform'])]:
                env = dict(os.environ, FRAMESPACE_SERVER=str(stub), FRAMESPACE_ARGS=flags)
                args = subprocess.check_output([apps.REPO / 'runtime/framespace-open', 'Demo', 'server'],
                                               env=env, text=True).split()
                self.assertEqual([args[i+1] for i, a in enumerate(args) if a == '--quality'], modes)
                self.assertNotIn('--side', args)
                self.assertNotIn('--eye-consent', args)
                # The private server creates only an empty trace directory for this stub.
                Path(args[args.index('--trace') + 1]).parent.rmdir()

    def test_inset_requires_a_submitted_detail_layer(self):
        from bench_optics import check_mode
        line = ('shown, 2048x1664 an eye; quality inset-head/focus cap 2048 (head forward), '
                'inset pairs 12, last detail, local px/rad 1203, relocations 1')
        check_mode('inset-head', line)
        for key, value in [('last detail', 'last direct'), ('pairs 12', 'pairs 0'),
                           ('rad 1203', 'rad 0'), ('/focus', '/fitted')]:
            with self.assertRaises(RuntimeError):
                check_mode('inset-head', line.replace(key, value))

    def test_optical_capture_must_use_the_requested_grid(self):
        from bench_optics import check_mode
        check_mode('uniform', 'shown, 2560x1792 an eye; quality uniform/uniform cap 2560 (direct)')
        for line in ('shown, 2048x1792 an eye; quality uniform/fitted cap 2048 (late frames)',
                     'hidden, 2560x1792 an eye; quality uniform/uniform cap 2560 (direct)',
                     'shown, 2048x1792 an eye; quality uniform/uniform cap 2560 (direct)'):
            with self.assertRaises(RuntimeError):
                check_mode('uniform', line)

    def test_focus_capture_requires_an_active_pair(self):
        from bench_optics import check_mode
        line = ('shown, 2560x2080 an eye; quality focus/focus cap 2560 (head forward), '
                'focus pairs 2, base only 3, last detail')
        check_mode('focus', line)
        for change in ('last base', 'last direct'):
            with self.assertRaises(RuntimeError):
                check_mode('focus', line.replace('last detail', change))
        for bad in (line.replace('pairs 2', 'pairs 0'), line.replace('focus/focus', 'focus/fitted')):
            with self.assertRaises(RuntimeError):
                check_mode('focus', bad)

    def test_flat_field_rejects_obstructions_but_ignores_isolated_rim_rows(self):
        from optical_card import flat_range
        rim = bytes([255, 0, 255])
        field = rim*24 + bytes([224, 168, 112])*256 + rim*24
        border = rim*304
        rows = [field] + [border]*23 + [field]*256 + [border]*23 + [field]
        picture = (608, len(rows), 3, [row*2 for row in rows])
        self.assertEqual(flat_range(picture, 0)['rgb_range'], [0, 0, 0])
        picture[3][120:170] = [border*2]*50
        with self.assertRaisesRegex(ValueError, 'obstructed'):
            flat_range(picture, 0)

    def test_off_axis_field_detects_a_dark_rim_in_one_eye(self):
        from optical_card import pond_range
        water, rim = bytes((42, 132, 152)), bytes((45, 45, 109))
        row = water * 320
        # Sample across the same colour step seen at the edge of the pond.
        shaded = water * 140 + rim * 40 + water * 140
        picture = (640, 320, 3, [row + shaded] * 320)
        self.assertEqual(pond_range(picture, 0)['rgb_range'], [0, 0, 0])
        self.assertEqual(pond_range(picture, 1)['rgb_range'], [3, 87, 43])
        with self.assertRaisesRegex(ValueError, 'missing flat field'):
            pond_range((640, 320, 3, [bytes(640 * 3)] * 320), 1)

    def test_optical_capture_rejects_a_blank_eye(self):
        from optical_card import measure
        with self.assertRaisesRegex(ValueError, 'missing'):
            measure((1024, 512, 3, [bytes(1024*3)]*512), 1)
