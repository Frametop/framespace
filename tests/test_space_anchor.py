#!/usr/bin/env python3
"""What tools/anchor.py makes of a trace (runtime/trace.h). No headset."""
import contextlib
import io
import math
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools'))
import anchor  # noqa: E402


def pose(x):
    return f'1 0 0 {x} 0 1 0 0 0 0 1 0'


def trace(aside, sheet, thing, seconds=1.0):
    """A head ASIDE metres from where each picture was drawn for, the sheet and a thing so far ahead."""
    eyes = '0 0 0 0 0 0'
    out = [f'E 100.000000 {eyes}']
    for n in range(int(seconds * 90)):
        t = 100.0001 + n / 90
        out.append(f'H {t:.6f} {pose(aside)}')
        out.append(f'V {t:.6f} {n} 0.0134 90.0')
        if n == 0:
            out.append(f'C {t:.6f} 0 0 {-thing} 0.1')
        out.append(f'D {t + .001:.6f} {t + 1 / 90 + .0134:.6f} {pose(0)} {eyes} 1 0 0 0 {-sheet} 0 0 1 1 1')
        out.append(f'U {t + .005:.6f} 0 0')
    return '\n'.join(out) + '\nH 10'   # cut off as it stopped


def report(text):
    with tempfile.NamedTemporaryFile('w', suffix='.trace') as f:
        f.write(text)
        f.flush()
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            anchor.report(f.name)
        return said.getvalue()


def off(text):
    line = next(x for x in report(text).splitlines() if x.startswith('off (degrees), a new picture'))
    return float(line.split('p50')[1].split()[0])


class Anchor(unittest.TestCase):
    def test_where_it_was_drawn_for(self):
        self.assertEqual(off(trace(0, 1, 2)), 0)

    def test_on_the_sheet_nothing_shifts(self):
        self.assertEqual(off(trace(0.01, 2, 2)), 0)

    def test_off_the_sheet_it_shifts_by_the_difference_of_the_distances(self):
        self.assertAlmostEqual(off(trace(0.01, 1, 2)), math.degrees(0.01 * (1 / 1 - 1 / 2)), delta=0.005)

    def test_no_picture_missed(self):
        said = report(trace(0, 1, 2))
        self.assertIn('0.0% of frames saw one again', said)
        self.assertIn('0.0% of pictures were seen later', said)
        self.assertIn('leapt 0 times', said)

    def test_reusing_the_first_face_takes_the_new_transform(self):
        t = {'D': [], 'U': [], 'V': []}
        for n, (face, changing, distance) in enumerate([(0, 0, 1), (0, 1, 2), (1, 1, 2),
                                                         (1, 0, 2), (1, 1, 3), (0, 1, 3)]):
            at = 1 + n/90
            t['D'].append([at] + [0]*21 + [0, 0, -distance, 0, 0, 1, 1, 1])
            t['U'].append([at+.001, face, changing])
            t['V'].append([at+.006, n, .0134, 90])
        t['V'].append([1.1, 6, .0134, 90])
        self.assertEqual([-sheet[2] for _, _, sheet, _ in anchor.frames(t)], [1, 1, 2, 2, 2, 3])

    def test_a_sheet_behind_the_eye_cannot_show_the_thing(self):
        self.assertIsNone(anchor.seen([0, 0, -2], [0, 0, 0], [0, 0, 1, 0, 0, 1], [0, 0, 0]))

    def test_unambiguous_target_required(self):
        with tempfile.NamedTemporaryFile('w') as f:
            f.write(trace(.01, 1, 2).replace('-2 0.1', '-2 0.1 0 0 -3 0.1'))
            f.flush()
            with self.assertRaisesRegex(ValueError, 'unique'):
                anchor.report(f.name, .1)

    def test_nothing_drawn(self):
        self.assertIn('nothing was drawn', report('H 1 2'))


if __name__ == '__main__':
    unittest.main()
