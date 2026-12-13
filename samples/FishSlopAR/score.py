"""Render FishSlop AR's original score and foley. Optional, needs NumPy and flac."""
from pathlib import Path
import subprocess

import numpy as np

OUT = Path(__file__).parent / 'Sources' / 'Audio'
RATE = 24000
rng = np.random.default_rng(723)
tau = 2 * np.pi


def save(name, mix, peak):
    pcm = np.rint(mix * (32767 * peak / np.max(np.abs(mix)))).astype('<i2')
    subprocess.run(['flac', '--silent', '-f', '--no-padding', '--force-raw-format',
                    '--endian=little', '--sign=signed', '--bps=16', f'--channels={mix.ndim}',
                    f'--sample-rate={RATE}', '-o', OUT / (name + '.flac'), '-'],
                   input=pcm.tobytes(), check=True)


def clock(length):
    return np.arange(round(length * RATE)) / RATE


def noise(t, lo, hi):
    bins = np.fft.rfftfreq(len(t), 1 / RATE)
    shape = (1 - np.exp(-(bins / lo)**2)) * np.exp(-(bins / hi)**2)
    n = np.fft.irfft(np.fft.rfft(rng.normal(size=len(t))) * shape, n=len(t))
    return n / np.std(n)


def edge(t, attack=.003, release=.025):
    return np.minimum(1, t / attack) * np.minimum(1, (t[-1] - t) / release)


def place(track, start, sample, pan=0):
    # Wrap tails through the downbeat of the next pass.
    i = round(start * RATE) % len(track)
    if track.ndim == 2:
        sample = sample[:, None] * np.sqrt([1 - pan, 1 + pan])
    n = min(len(sample), len(track) - i)
    track[i:i+n] += sample[:n]
    track[:len(sample)-n] += sample[n:]


def tone(note, length, instrument):
    t = clock(length)
    phase = tau * 440 * 2**((note - 69) / 12) * t
    if instrument == 'bass':
        signal = np.sin(phase) + .42*np.sin(2*phase) + .12*np.sin(3*phase)
        return edge(t, .016, .18) * signal * np.exp(-1.4*t)
    if instrument == 'keys':
        tine = .5*np.exp(-5*t) * np.sin(2*phase)
        signal = np.sin(phase + tine) + .43*np.sin(phase*1.002)
        return edge(t, .018, .35) * signal * np.exp(-1.15*t)
    if instrument == 'flute':
        phase += .24 * np.minimum(1, 3*t) * np.sin(tau*4.8*t)
        return edge(t, .105, .2) * (np.sin(phase) + .13*np.sin(phase*2)) * np.exp(-.7*t)
    if instrument == 'bell':
        signal = np.sin(phase) + .31*np.sin(phase*2.01)*np.exp(-6*t) + .19*np.sin(phase*4.15)*np.exp(-10*t)
        return edge(t, .005, .09) * signal * np.exp(-3.2*t)
    signal = sum(a*np.sin(phase*k) * np.exp(-2*k*t) for k, a in enumerate([0, 1, .52, .21, .09]))
    return edge(t, .004, .12) * (signal + .055*noise(t, 600, 3200)*np.exp(-80*t))


def lily_waltz():
    # 32 bars in D, 3/4 at 80 bpm. Pass the tune from mallets to flute
    # at the bridge, leaving gaps for the plucked strings to answer.
    beat = .75
    mix = np.zeros((round(32 * 3 * beat * RATE), 2))
    chords = {
        'D': (38, 54, 57, 61, 64), 'F': (42, 57, 61, 64, 69),
        'B': (35, 54, 57, 62, 66), 'A': (33, 55, 59, 62, 64),
        'G': (31, 54, 59, 62, 69), 'E': (40, 55, 59, 62, 66),
        'C': (37, 52, 57, 61, 67), 'H': (35, 54, 59, 64, 67),
    }
    bars = 'DFBAGEEA' 'DCBFGHAD' 'GAFBEHAA' 'DFBAGEAD'
    # Each slot is an eighth note, a dot sustains the preceding note.
    melody = [
        'a..b.d', 'c.a.e.', 'f..e.d', 'e.....', 'b..a.f', 'g.b.d.', 'f..g.b', 'a.....',
        'd..f.a', 'g.e.c.', 'b..d.f', 'e..a..', 'b.a.f.', 'g.e.d.', 'e..c..', 'd.....',
        'b..d.g', 'f.e.d.', 'c..e.a', 'f..d..', 'g..f.e', 'd.b.g.', 'a..b.c', 'e.....',
        'a..b.d', 'c.a.e.', 'f..e.d', 'e..a..', 'b..a.f', 'g.b.d.', 'e..c.e', 'd.....',
    ]
    notes = dict(zip('abcdefg', [69, 71, 73, 74, 76, 78, 79]))
    for bar, chord in enumerate(bars):
        root, *voicing = chords[chord]
        start = bar * 3 * beat
        place(mix, start, .49 * tone(root, 1.65, 'bass'))
        for j, pitch in enumerate(voicing):
            place(mix, start + .015*j, .108*tone(pitch, 2.55, 'keys'), .32 - j*.16)
        pattern = [(.55, 1), (1, 3), (2, 2)] if bar % 2 == 0 else [(1, 2), (1.55, 0), (2, 1), (2.55, 3)]
        for at, j in pattern:
            place(mix, start + at*beat + rng.uniform(-.014, .014),
                  rng.uniform(.115, .17)*tone(voicing[j]+12, 1.2, 'string'), -.42)
        if 7 < bar < 30:
            for at in (.56, 1.56, 2.56):
                t = clock(.11)
                place(mix, start + at*beat, .023*noise(t, 4700, 7000)*edge(t, .018)*np.exp(-28*t), .48)
        for slot, letter in enumerate(melody[bar]):
            if letter == '.':
                continue
            at = start + (slot*.5 + .055*(slot % 2))*beat
            if 16 <= bar < 24:
                span = len(melody[bar][slot+1:]) - len(melody[bar][slot+1:].lstrip('.')) + 1
                place(mix, at, .32*tone(notes[letter], span*beat/2 + .065, 'flute'), .15)
            else:
                volume = (.32 if slot == 0 else .23) * (1 if bar < 30 else .8)
                place(mix, at, volume*tone(notes[letter], 1.6, 'bell'), .22)
    # Short stereo reflections, then a quiet dotted-eighth echo.
    dry = mix.copy()
    for delay, gain in [(.033, .13), (.059, .09), (.097, .064), (.5625, .12), (1.125, .045)]:
        mix += gain*np.roll(dry[:, ::-1], round(delay*RATE), axis=0)
    save('lily', mix, .53)


def splash(name, weight, peak):
    t = clock(.64)
    water = noise(t, 150, 1500)*np.exp(-12*t) + .55*noise(t, 1200, 6600)*np.exp(-8*t)
    water += weight*np.sin(tau*(95*t+40*t*t))*np.exp(-23*t)
    water *= edge(t, .012)
    for _ in range(26):
        u = clock(.09)
        f = rng.uniform(330, 2650) / weight
        drop = np.sin(tau*f*(u + 3.6*u*u)) * edge(u, .001) * np.exp(-54*u)
        place(water, rng.uniform(.014, .34), rng.uniform(.13, .62)*drop)
    save(name, water, peak)


def effects():
    splash('landing', 1.35, .62)
    splash('slap', 1.85, .43)
    splash('flick', 1.12, .35)
    splash('dart', .87, .32)
    for name, length, peak in [('cast', .6, .43), ('spook', .44, .26)]:
        t = clock(length)
        air = noise(t, 230, 1950)*np.sin(np.pi*(t/length)**.63)**3
        thread = np.sin(tau*(1400*t - 810*t*t))*np.exp(-5*t)
        save(name, edge(t)*(air + .43*thread), peak)
    for name, f, peak in [('grip', 310, .29), ('crank', 1550, .36), ('snap', 690, .57)]:
        t = clock(.18)
        hit = (.54*noise(t, f, 5800) + np.sin(tau*f*t) + .44*np.sin(tau*1.72*f*t))
        hit *= edge(t, .0007)*np.exp(-t*(38 if name == 'snap' else 85))
        save(name, hit + .46*np.roll(hit, int(RATE*.027)), peak)
    t = clock(.41)
    taut = np.sin(tau*(415*t + 220*t*t) + .26*np.sin(tau*21*t))
    save('strain', edge(t, .08, .16)*taut*(.65+.35*np.sin(tau*17*t)), .16)
    for name, sequence, peak in [('hook', [74, 81], .44), ('gold', [74, 78, 81, 86], .4),
                                 ('rare', [78, 81, 86, 88, 90], .32), ('shop', [74, 81, 85], .28),
                                 ('nibble', [81, 78], .23), ('lift', [69, 74, 78], .3)]:
        chime = clock(1.48)*0
        for i, note in enumerate(sequence):
            place(chime, i*.092, tone(note, 1.1, 'bell'))
        save(name, chime, peak)


if __name__ == '__main__':
    lily_waltz()
    effects()
