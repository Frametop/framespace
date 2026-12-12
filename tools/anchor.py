#!/usr/bin/env python3
"""How far off the shared space's things looked, from a trace (trace.h; framespace --trace FILE).

Usage: anchor.py [--radius METRES] [FILE]    (the last run of a sample's when none is given)

A picture on the sheet is right from where the eyes were meant to be. For each frame of the
display this works out which picture was up, where the head really was, and by what angle each
thing seemed to be off from where it stands. A steady error can't be seen; what's seen is the
error changing from one frame to the next, so that's given too ("jump").
"""
import argparse
import bisect
import math
import os

COMPOSE = 0.003  # seconds before a vsync that a picture has to be up (handtiming.h)
HEADJUMP = 0.02  # metres in 1/50 s or less: more than anyone's head moves


def sub(a, b):
    return [x - y for x, y in zip(a, b)]


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def angle(a, b):
    c = [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
    return math.degrees(math.atan2(math.sqrt(dot(c, c)), dot(a, b)))


def apply(m, p):
    return [m[r * 4] * p[0] + m[r * 4 + 1] * p[1] + m[r * 4 + 2] * p[2] + m[r * 4 + 3] for r in range(3)]


def seen(thing, drawn, sheet, eye):
    """The way `eye` sees a thing that was drawn on a sheet for an eye at `drawn`; None if it can't be."""
    centre, out = sheet[0:3], sheet[3:6]
    way = sub(thing, drawn)
    through = dot(way, out)
    if through > -1e-6 or dot(sub(drawn, centre), out) <= 0 or dot(sub(eye, centre), out) <= 0:
        return None
    k = dot(sub(centre, drawn), out) / through
    return sub([drawn[i] + way[i] * k for i in range(3)], eye)


def read(path):
    t = {k: [] for k in 'HEVDUC'}
    with open(path) as f:
        for line in f:
            w = line.split()
            if len(w) > 2 and w[0] in t:
                try:
                    t[w[0]].append([float(x) for x in w[1:]])
                except ValueError:
                    pass  # cut off as it stopped
    return t


class Motion:
    """The head's poses, by time."""

    def __init__(self, lines):
        self.lines = [x for x in lines if len(x) == 13]
        self.at = [x[0] for x in self.lines]

    def pose(self, t):
        i = bisect.bisect_left(self.at, t)
        if i == 0 or i == len(self.at):
            return None
        a, b = self.lines[i - 1], self.lines[i]
        if b[0] - a[0] > 0.1:
            return None
        k = (t - a[0]) / max(b[0] - a[0], 1e-9)
        return [x + (y - x) * k for x, y in zip(a[1:], b[1:])]


def last(rows, at, t):
    i = bisect.bisect_right(at, t)
    return rows[i - 1] if i else None


def frames(t):
    """Every frame of the display: (its photons' time, the picture's D line, its sheet, changing)."""
    ups, prior, sheet = [], None, None
    draws = [d for d in t['D'] if len(d) == 30]
    at = [d[0] for d in draws]
    for u in t['U']:
        d = last(draws, at, u[0])
        if d is None or len(u) != 3:
            continue
        face, changing = int(u[1]), bool(u[2])
        # D describes the destination. U keeps naming the outgoing face
        # until takeover. A reused face number has a new transform by then.
        if not changing or face != prior:
            sheet = d[22:28]
        prior = face
        ups.append((u[0], d, sheet, changing))
    upAt = [u[0] for u in ups]
    for a, b in zip(t['V'], t['V'][1:]):
        if len(a) != 4 or len(b) != 4 or a[3] <= 0:
            continue
        for n in range(max(1, min(int(b[1] - a[1]), 9))):
            vsync = a[0] + n / a[3]
            up = last(ups, upAt, vsync - COMPOSE)
            if up and vsync - up[0] < 0.1:
                yield vsync + a[2], up[1], up[2], up[3]


def spread(name, xs, unit):
    if not xs:
        return print(f'{name:46} none')
    xs = sorted(xs)
    pick = lambda q: xs[min(len(xs) - 1, int(len(xs) * q))]
    print(f'{name:46} p50 {pick(.5):6.3f}  p90 {pick(.9):6.3f}  p99 {pick(.99):6.3f}  most {xs[-1]:6.3f} {unit}   ({len(xs)})')


def report(path, radius=None):
    t = read(path)
    t['V'] = [v for v in t['V'] if len(v) == 4]
    t['D'] = [d for d in t['D'] if len(d) == 30]
    head = Motion(t['H'])
    if not head.at or not t['D'] or not t['V']:
        if radius is not None:
            raise ValueError('no timed pictures in the trace')
        return print('anchor: nothing was drawn in it')
    start = head.at[0]
    if radius is not None:
        # A recorded object has no stable id. Only take a unique match.
        for row in t['C']:
            hits = [row[i:i+4] for i in range(1, len(row)-3, 4) if row[i+3] == radius]
            row[1:] = hits[0] if len(hits) == 1 else []
    eyes = [e for e in t["E"] if len(e) == 7]
    eyesAt = [e[0] for e in eyes]
    things, thingsAt = t['C'], [c[0] for c in t['C']]
    err = {k: [] for k in ('fresh', 'again', 'changing')}
    jump = {k: [] for k in err}
    leaps = [(b[0], 1000 * d) for a, b in zip(head.lines, head.lines[1:])
             if b[0] - a[0] < 0.02 and (d := math.dist([a[4], a[8], a[12]], [b[4], b[8], b[12]])) > HEADJUMP]
    moved, eyed, worst, before, up = [], [], [], {}, None
    late = repeats = total = 0
    previous = None
    clearance = []
    for T, d, sheet, changing in frames(t):
        pose, eye, c = head.pose(T), last(eyes, eyesAt, T), last(things, thingsAt, T)
        if pose is None or eye is None or c is None or any(abs(T - at) < 0.1 for at, _ in leaps):
            before = {}
            continue
        if previous is not None and T - previous > .025:
            before = {}
        previous = T
        total += 1
        repeats += up is d
        late += up is not d and T > d[1] + 0.004
        kind = 'changing' if changing else 'again' if up is d else 'fresh'
        up = d
        meant, off = d[2:14], d[14:20]
        moved.append(1000 * math.dist([meant[3], meant[7], meant[11]], [pose[3], pose[7], pose[11]]))
        eyed.append(1000 * max(math.dist(off[e * 3:e * 3 + 3], eye[1 + e * 3:4 + e * 3]) for e in range(2)))
        now = {}
        near = math.inf
        for e in range(2):
            there, drawn = apply(pose, eye[1 + e * 3:4 + e * 3]), apply(meant, off[e * 3:e * 3 + 3])
            for i in range(1, len(c) - 3, 4):
                p = c[i:i + 3]
                real = sub(p, there)
                ahead = -(pose[2] * real[0] + pose[6] * real[1] + pose[10] * real[2])
                if ahead < 0.2 or ahead < 0.6 * math.sqrt(dot(real, real)):
                    continue  # out of sight
                way = seen(p, drawn, sheet, there)
                if way is None or dot(way, real) <= 0:
                    continue
                near = min(near, dot(sub(there, sheet[:3]), sheet[3:6]))
                n, m = math.sqrt(dot(way, way)), math.sqrt(dot(real, real))
                now[e, (i - 1) // 4] = [x / n - y / m for x, y in zip(way, real)]
                err[kind].append(angle(way, real))
        if now:
            clearance.append(near)
        by = [math.degrees(math.dist(now[k], before[k])) for k in now if k in before]
        if by:
            jump[kind] += by
            worst.append((max(by), T - start, kind))
        before = now
    if radius is not None and not worst:
        raise ValueError('no consecutive frames with a unique visible target of this radius')
    if clearance:
        print(f'nearest eye to visible plane: {100*min(clearance):.1f} cm, '
              f'{sum(d < .25 for d in clearance)}/{len(clearance)} refreshes below 25 cm')
    seconds = max(head.at[-1] - start, .000001)
    hz = t['V'][-1][3]
    stood = t['D'][-1][20] - t['D'][0][20] if len(t['D'][-1]) == 30 else 0
    print(f'{seconds:.0f} s, {len(t["D"]) / seconds:.1f} pictures a second on a display of {hz:.0f}, {100 * repeats / max(1, total):.1f}% of frames saw one again')
    print(f'{100 * late / max(1, total - repeats):.1f}% of pictures were seen later than they were drawn for')
    print(f'the sheet was stood {stood:.0f} times')
    for k, what in ('fresh', 'a new picture'), ('again', 'one seen again'), ('changing', 'sheet changing over'):
        spread(f'off (degrees), {what}', err[k], '')
        spread(f'jump from the last frame, {what}', jump[k], '')
    spread("head from where it was meant to be", moved, 'mm')
    spread("eyes from where they were meant", eyed, 'mm')
    print(f'the headset\'s own tracking leapt {len(leaps)} times' + ''.join(f'; {mm:.0f} mm at {at - start:.1f} s' for at, mm in leaps[:8]))
    print('worst frames: ' + ', '.join(f'{j:.2f} at {s:.1f} s({k})' for j, s, k in sorted(worst, reverse=True)[:8]))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('path', nargs='?', default=f'/run/user/{os.getuid()}/frametop-space/trace')
    parser.add_argument('--radius', type=float, help='track only a unique object of this recorded radius in m')
    args = parser.parse_args()
    try:
        report(args.path, args.radius)
    except ValueError as error:
        parser.error(str(error))
