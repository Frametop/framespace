"""Capture the same bar chart at two sheet caps or two filtering settings during a guarded, unworn Frametop run."""
import argparse
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import time
import uuid

import optical_card
import test_space_apps as apps


FLAT_DEPTHS = {'near': .4, 'far': 2.}
OFF_AXIS = {'left': (165, 10), 'right': (195, -10)}


def status(name):
    with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as s:
        s.bind('')
        s.settimeout(2)
        s.sendto(b'state', '\0' + name)
        return s.recv(4096).decode()


def check_mode(mode, line):
    cap = 2048 if mode in ('fitted', 'inset-head') else 2560
    found = re.search(r'shown, (\d+)x(\d+) an eye;', line)
    reason = 'head forward' if mode in ('focus', 'inset-head') else 'direct'
    effective = 'focus' if mode == 'inset-head' else mode
    if mode == 'inset-head' and not re.search(r'inset pairs [1-9]\d*, last detail, local px/rad [1-9]\d+', line):
        raise RuntimeError(f'No active independent inset. {line}')
    if mode == 'focus' and (not re.search(r'focus pairs [1-9]\d*,', line) or 'last detail' not in line):
        raise RuntimeError(f'No active stereo crop. {line}')
    if (not found or max(map(int, found.groups())) != cap or
            f'quality {mode}/{effective} cap {cap} ({reason})' not in line):
        raise RuntimeError(f'Cannot credit {mode} for this capture. {line}')


def capture(verify, label, mode, turn=None, order=90, tilted=False):
    name = 'card-' + uuid.uuid4().hex[:12]
    env = dict(os.environ, FRAMESPACE_INSTANCE='.' + name)
    verify('guard')
    with subprocess.Popen([apps.SPACE, '--socket', name, '--apps', name+'-apps', '--quality', mode,
                           '--order', str(order), '--seconds', '40', '--hands-from', 'feed', '--status', '.25'],
                          stdout=subprocess.DEVNULL, env=env) as server:
        try:
            until = time.monotonic() + 8
            while True:
                if server.poll() is not None or time.monotonic() >= until:
                    raise RuntimeError('Chart server did not start')
                try:
                    status(name)
                    break
                except (ConnectionRefusedError, FileNotFoundError):
                    time.sleep(.05)
            verify('guard')
            with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as client:
                optical_card.show(client, name+'-apps', text=label == 'text', flat_depth=FLAT_DEPTHS.get(label.partition('-')[0]),
                                  full_field=tilted)
                time.sleep(.8)
                if turn:
                    turn(name, label)
                before = status(name)
                check_mode(mode, before)
                result = json.loads(verify('snapshot', label, '--capture'))
                time.sleep(.3)
                after = status(name)
                check_mode(mode, after)
                folder = Path(result['snapshot'])
                (folder/'sheet.txt').write_text(before + '\n' + after + '\n')
                return folder/'capture/stereo.png'
        finally:
            if server.poll() is None:
                server.terminate()
                try:
                    server.wait(timeout=4)
                except subprocess.TimeoutExpired:
                    server.kill()


def compare(shots, flat=False, tilted=False):
    measure = optical_card.flat_range if flat else optical_card.measure
    if tilted:
        measure = optical_card.pond_range
    results = {}
    for mode, path in shots.items():
        image = apps.read_png(path)
        results[mode] = [measure(image, eye) for eye in (0, 1)]
    if flat:
        return results
    for eye in (0, 1):
        a, b = (results[k][eye]['width'] for k in shots)
        if abs(a/b - 1) > .02:
            raise ValueError(f'eye {eye}: chart moved between captures')
    return results


def relocations(shot):
    lines = (shot.parents[1]/'sheet.txt').read_text().splitlines()
    counts = [re.search(r'relocations (\d+)', line) for line in lines]
    if len(counts) != 2 or not all(counts):
        raise RuntimeError('Missing relocation counts')
    return min(int(count.group(1)) for count in counts)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument('--frametop', type=Path, help='existing verification run, fixed 1.6 m pose, headset off')
    source.add_argument('--read', type=Path, help='measure a previous verification run offline')
    experiment = parser.add_mutually_exclusive_group()
    experiment.add_argument('--inset', action='store_true', help='compare fitted and independent head-directed inset')
    experiment.add_argument('--tint', action='store_true', help='check inset colour on flat fields at 40 cm and 2 m')
    experiment.add_argument('--focus', action='store_true', help='compare fitted and head-forward foveation')
    experiment.add_argument('--text', action='store_true', help='compare untagged and tagged filtering at fixed fitted resolution')
    parser.add_argument('--turn', action='store_true', help='capture off-axis colour with --tint, or return after turns with --inset')
    parser.add_argument('--order', type=int, default=90, help='base overlay order (launcher 23, default server 4)')
    args = parser.parse_args()
    if args.turn and not (args.inset or args.tint):
        parser.error('--turn requires --inset or --tint')
    tilted = args.tint and args.turn
    modes = {'plain': 'fitted', 'text': 'fitted'} if args.text else {'fitted': 'fitted', 'uniform': 'uniform'}
    if args.tint:
        modes = dict.fromkeys(FLAT_DEPTHS, "inset-head")
    if tilted:
        modes = {f'{depth}-{side}': 'inset-head' for depth in FLAT_DEPTHS for side in OFF_AXIS}
    if args.inset:
        modes = {'fitted': 'fitted', 'inset': 'inset-head'}
    if args.focus:
        modes = {'fitted': 'fitted', 'focus': 'focus'}
    if args.read:
        shots = {}
        for label, mode in modes.items():
            folder = args.read / label
            before, after = (folder/'sheet.txt').read_text().splitlines()
            check_mode(mode, before)
            check_mode(mode, after)
            shots[label] = folder/'capture/stereo.png'
    else:
        root = args.frametop.resolve()
        tool = root/'.claude/skills/verify-frametop/scripts/verify-frametop'

        def verify(*command):
            return subprocess.check_output([tool, *command], cwd=root, text=True, timeout=80)

        def pose(yaw, pitch):
            verify('guard')
            subprocess.run([root/'testbench/frame-testbench', 'pose', 'set', '--position', '0', '1.6', '0',
                            '--rotation', str(yaw), str(pitch), '0'], check=True, cwd=root, stdout=subprocess.DEVNULL)
            time.sleep(.5)

        def turn(name, label):
            angles = [OFF_AXIS[label.partition('-')[2]]] if tilted else [(160, 0), (200, 0), (180, 0)]
            for yaw, pitch in angles:
                pose(yaw, pitch)
                check_mode('inset-head', status(name))

        apps.built()
        shots = {}
        for label, mode in modes.items():
            if tilted:
                pose(180, 0)
            move = args.turn and (tilted or label == 'inset')
            shots[label] = capture(verify, label, mode, turn if move else None, args.order, tilted)
    if args.turn:
        # A turn can refit the entire sheet. Require at least one actual
        # inset move at each depth, in addition to checking all four fields.
        if tilted:
            for depth in FLAT_DEPTHS:
                if not any(relocations(shots[f'{depth}-{side}']) for side in OFF_AXIS):
                    raise RuntimeError(f'No off-centre inset at {depth} depth')
        elif relocations(shots['inset']) < 2:
            raise RuntimeError('Inset did not relocate and return')
    results = compare(shots, args.tint, tilted)
    print(json.dumps(results, indent=2))
    if args.tint and any(max(eye['rgb_range']) > 4 for pair in results.values() for eye in pair):
        raise ValueError('Flat field changed colour across the inset')


if __name__ == '__main__':
    main()
