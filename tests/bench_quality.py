"""Replay both release apps offscreen, snapshot the scene and time full stereo draws."""
import argparse
import contextlib
import os
import re
from pathlib import Path
import subprocess
import tempfile
import time

import test_space_apps as apps
import test_space_blocks as blocks


def trial(mode, motion):
    apps.built()
    with tempfile.TemporaryDirectory() as tmp, contextlib.ExitStack() as cleanup:
        case = blocks.SpaceBlocksTest()
        case.own = f'quality-{os.getpid()}'
        case.apps = case.own + '-apps'
        allowed = Path(tmp) / 'permissions.json'
        allowed.write_text('{"hands":{"Blocks":true}}')
        env = dict(os.environ, FRAMESPACE_SOCKET=case.apps, FRAMESPACE_PERMISSIONS=str(allowed))
        server = subprocess.Popen([apps.SPACE, '--headless', Path(tmp) / 'scene.png', '--quality', mode,
                                   '--socket', case.own, '--apps', case.apps, '--seconds', '45', '--bench-motion' if motion else '--bench', '900' if motion else '300'],
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        cleanup.callback(apps.stop, server)
        if not server.stdout.readline().startswith('framespace: headless'):
            raise RuntimeError(server.stdout.read())

        def start(name):
            path = apps.REPO / 'samples' / name / '.build/bundle' / name
            proc = subprocess.Popen([path], cwd=tmp, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
            cleanup.callback(proc.wait, 5)
            cleanup.callback(proc.kill)
            return proc

        table = start('Blocks')
        case.bring_out()
        dice = start('Dicer')
        deadline = time.monotonic() + 10
        while 'volume' not in case.scenes():
            assert dice.poll() is None and time.monotonic() < deadline
            time.sleep(.05)
        time.sleep(1)
        assert dice.poll() is None and table.poll() is None
        assert {'volume', 'immersive'} <= case.scenes().keys()
        scenes = case.ask('scenes')
        print(mode, scenes, flush=True)
        volume = next(row.split()[0] for row in scenes.splitlines() if row.endswith(' Dicer'))
        case.ask('quit')
        log = server.communicate(timeout=60)[0]
        print('\n'.join(line for line in log.splitlines() if not line.startswith('drew ')), flush=True)
        assert server.returncode == 0 and ('900 valid' if motion else '300 valid') in log
        if mode == 'focus':
            assert re.findall(r'bench: quality (\w+)', log) == ['fitted', 'uniform', 'focus']
            faces = re.search(r'bench: focus (\d+) stereo pairs, (\d+) base only', log)
            assert faces and int(faces[1]) > 0, 'No measured stereo detail'
            # Head forward in the initial fixture leaves Dicer's only text
            # panel outside the main crop. Both eyes must still get it.
            for eye in (0, 1):
                assert f'bench: eye {eye} native text for app {volume}' in log.splitlines()
            assert re.search(r'bench: [1-9]\d* extra stereo text crops', log)
            if motion:
                overlaps = re.findall(r'(\d+) overlap pictures', log)
                assert overlaps and int(overlaps[-1]) > 0, 'Replay did not exercise handoffs'
                # This fixture stays entirely on split sheets. Each overlap
                # needs a second complete stereo resolve at the old plane.
                assert int(faces[1]) == 900 + int(overlaps[-1]) and int(faces[2]) == 0, faces[0]


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--motion', action='store_true')
    args = parser.parse_args()
    # Focus repeats fitted and uniform on its exact scene snapshot.
    for quality in ['baseline', 'focus']:
        trial(quality, args.motion)
