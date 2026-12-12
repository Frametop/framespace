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
        print(mode, case.ask('scenes'), flush=True)
        case.ask('quit')
        log = server.communicate(timeout=60)[0]
        print('\n'.join(line for line in log.splitlines() if not line.startswith('drew ')), flush=True)
        assert server.returncode == 0 and ('900 valid' if motion else '300 valid') in log
        if mode == 'focus':
            assert re.findall(r'bench: quality (\w+)', log) == ['fitted', 'uniform', 'focus']
            assert re.search(r'bench: focus [1-9]\d* stereo pairs', log), 'No measured stereo detail'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--motion', action='store_true')
    args = parser.parse_args()
    # Focus repeats fitted and uniform on its exact scene snapshot.
    for quality in ['baseline', 'focus']:
        trial(quality, args.motion)
