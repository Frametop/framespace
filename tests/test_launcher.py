"""Drive the actual launcher with a private headless server and a stand-in unit manager."""
import hashlib
import os
import re
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_space_apps as apps


class LauncherTest(unittest.TestCase):
    def test_identity_includes_the_bundle_path(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            ctl = root / 'systemctl'
            ctl.write_text('#!/bin/bash\necho "$3"\n')
            ctl.chmod(0o755)
            env = dict(os.environ, PATH=tmp + ':' + os.environ['PATH'])
            a, b = root / 'one', root / 'two'
            a.mkdir()
            b.mkdir()
            (root / 'alias').symlink_to(a)
            def unit(folder):
                return subprocess.check_output([apps.REPO / 'runtime/framespace-open',
                                                folder / 'App', 'close'], env=env)
            self.assertNotEqual(unit(a), unit(b))
            self.assertEqual(unit(a), unit(root / 'alias'))

    def test_socket_identity_is_stable_across_data_roots(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            primary = root / '.local/share'

            def probe(folder, data):
                bin_dir = folder / 'framespace/bin'
                bin_dir.mkdir(parents=True, exist_ok=True)
                launcher = bin_dir / 'framespace-open'
                shutil.copy(apps.REPO / 'runtime/framespace-open', launcher)
                server = bin_dir / 'framespace'
                server.write_text('#!/bin/bash\ntest "$1" = --ready && echo "$2"\n')
                server.chmod(0o755)
                app = root / 'Demo'
                app.write_text('#!/bin/bash\necho "$FRAMESPACE_SOCKET"\n')
                app.chmod(0o755)
                env = dict(os.environ, HOME=tmp, XDG_DATA_HOME=str(data))
                env.pop('FRAMESPACE_SERVER', None)
                answer = subprocess.check_output([launcher, app, 'serve'], env=env, text=True).splitlines()
                self.assertEqual(answer[0], answer[1])
                return answer[0]

            default = probe(primary, primary)
            a, b = root / 'a', root / 'b'
            self.assertEqual(default, 'framespace_app')
            self.assertEqual(probe(primary, b), default)
            one, two = probe(a, a), probe(b, b)
            self.assertEqual(probe(a, b), one)
            self.assertEqual(len({default, one, two}), 3)

    def test_probe_checks_welcome(self):
        apps.built()
        for reply, expected in [(struct.pack('I', 1), 0), (struct.pack('I', 2), 1), (b'', 1)]:
            with self.subTest(reply=reply), socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as server:
                name = f'fs_probe_{os.getpid()}'
                server.settimeout(3)
                server.bind('\0' + name)
                server.listen()
                with subprocess.Popen([apps.SPACE, '--ready', name]) as probe:
                    with server.accept()[0] as conn:
                        conn.recv(4096)
                        conn.send(struct.pack('HHI', 101, 0, len(reply)) + reply)
                        self.assertEqual(probe.wait(3), expected)

    def test_first_app_does_not_own_the_server(self):
        apps.built()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)

            def script(name, body):
                p = root / name
                p.write_text('#!/bin/bash\nset -eu\n' + body)
                p.chmod(0o755)
                return p

            # Only the systemd invocation is replaced. Run serve, the handshake,
            # idle exit, and both app connections using the built programs.
            script('systemctl', """
                if [[ -d $TEST/started ]]; then echo active
                elif [[ ! -e $TEST/closing ]]; then touch "$TEST/closing"; echo deactivating
                else echo inactive; fi
            """)
            script('systemd-run', '''
                # Two lost races must not consume the successful start limit.
                [[ -f $TEST/closing ]] || { touch "$TEST/too-early"; exit 1; }
                if [[ ! -e $TEST/race1 ]]; then touch "$TEST/race1"; exit 1; fi
                if [[ ! -e $TEST/race2 ]]; then touch "$TEST/race2"; exit 1; fi
                mkdir "$TEST/started" || exit 1
                echo "$@" > "$TEST/args"
                "$SERVER" --headless "$TEST/out.png" --size 96 --socket "$ADMIN" \
                    --apps "$(cat "$TEST/socket")" --idle 1.5 --seconds 15 > "$TEST/server.log" 2>&1 &
            ''')
            for name in ('First', 'Second'):
                script(name, 'exec "$DEMO" --still --seconds 12')
            env = dict(os.environ, PATH=tmp + ':' + os.environ['PATH'], TEST=tmp,
                       SERVER=str(apps.SPACE), DEMO=str(apps.DEMO), ADMIN=root.name)
            # Intercept the server probe so the fake manager learns the chosen socket.
            wrapper = script('probe', '''
                echo "$2" > "$TEST/socket"
                exec "$SERVER" "$@"
            ''')
            env['FRAMESPACE_SERVER'] = str(wrapper)

            def start(name):
                p = subprocess.Popen([apps.REPO / 'runtime/framespace-open', root / name, 'serve'],
                                     env=env, stdout=subprocess.PIPE, text=True)
                self.addCleanup(apps.stop, p)
                apps.Lines(p).wait(lambda line: line == 'placed', 6)
                return p

            a, b = start('First'), start('Second')
            self.assertFalse((root / 'too-early').exists())
            self.assertIn('-server ', (root / 'args').read_text())
            a.terminate()
            a.wait(3)
            time.sleep(1.8)
            self.assertIsNone(b.poll())
            self.assertEqual(subprocess.call([apps.SPACE, '--ready', (root / 'socket').read_text().strip()]), 0)
            b.terminate()
            b.wait(3)
            # Don't use readiness probes during the idle grace period.
            time.sleep(2)
            self.assertNotEqual(subprocess.call([apps.SPACE, '--ready', (root / 'socket').read_text().strip()]), 0)

    def test_protocol_says_version_and_capabilities(self):
        apps.built()
        header = (apps.REPO / 'sdk/Sources/CFTSpace/include/ftspace_proto.h').read_text()
        version = re.search(r'#define FT_PROTO_VERSION (\d+)', header).group(1)
        hands_stop = int(re.search(r'#define FT_CAP_HANDS_STOP (\d+)u', header).group(1))
        said = subprocess.check_output([apps.SPACE, '--protocol'], text=True).split()
        self.assertEqual(said[0], version)
        self.assertTrue(int(said[1]) & hands_stop)

    def test_samples_join_the_installed_runtime_when_it_speaks_theirs(self):
        """samples/runtime.sh: the installed launcher when its server speaks this checkout's
        protocol and offers at least its capabilities; the checkout's own otherwise."""
        apps.built()
        ours = subprocess.check_output([apps.SPACE, '--protocol'], text=True).split()
        version, caps = int(ours[0]), int(ours[1])
        checkout = str((apps.REPO / 'runtime/framespace-open').resolve())
        with tempfile.TemporaryDirectory() as tmp:
            installed = Path(tmp) / '.local/share/framespace/bin'
            installed.mkdir(parents=True)
            (installed / 'framespace-open').write_text('#!/bin/bash\n')
            (installed / 'framespace-open').chmod(0o755)

            def pick(said=None, **extra):
                server = installed / 'framespace'
                if said is None:
                    server.unlink(missing_ok=True)
                else:
                    server.write_text('#!/bin/bash\n' + said + '\n')
                    server.chmod(0o755)
                env = dict(os.environ, HOME=tmp, **extra)
                env.pop('FRAMESPACE_SERVER', None)
                env.pop('FRAMESPACE_OWN', None)
                env.update(extra)
                return subprocess.check_output([apps.REPO / 'samples/runtime.sh'], env=env, text=True,
                                               stderr=subprocess.DEVNULL).strip()

            same = f'echo {version} {caps}'
            self.assertEqual(pick(same), str(installed / 'framespace-open'))
            self.assertEqual(pick(f'echo {version} {caps | 1024}'), str(installed / 'framespace-open'))   # more is fine
            self.assertEqual(pick(same, FRAMESPACE_OWN='1'), checkout)
            self.assertEqual(pick(same, FRAMESPACE_SERVER='/x/framespace'), checkout)
            self.assertEqual(pick(f'echo {version + 1} {caps}'), checkout)
            self.assertEqual(pick(f'echo {version} {caps & ~(caps & -caps)}'), checkout)   # one capability short
            self.assertEqual(pick('exit 2'), checkout)   # older: no --protocol
            self.assertEqual(pick('echo nonsense'), checkout)
            self.assertEqual(pick(None), checkout)       # nothing installed

    def test_a_second_runtime_server_says_so(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)

            def script(name, body):
                p = root / name
                p.write_text('#!/bin/bash\n' + body)
                p.chmod(0o755)
                return p

            server = script('framespace', 'exit 0\n')
            script('notify-send', 'echo "$@" >> "$TEST/notified"\n')
            # the launcher keeps this server's trace in a folder of its own under /run/user: take it away after
            here, there = (hashlib.sha256(str(p).encode()).hexdigest()[:16] for p in ((apps.REPO / 'runtime').resolve(), server.resolve()))
            self.addCleanup(shutil.rmtree, f'/run/user/{os.getuid()}/frametop-space.{here}-{there}', True)

            def start(units):
                script('systemctl', 'printf "%s\\n" ' + ' '.join(f"'{u} loaded active running x'" for u in units) + '\n')
                (root / 'notified').unlink(missing_ok=True)
                env = dict(os.environ, PATH=tmp + ':' + os.environ['PATH'], TEST=tmp, FRAMESPACE_SERVER=str(server))
                done = subprocess.run([apps.REPO / 'runtime/framespace-open', root / 'App', 'server'], env=env,
                                      capture_output=True, text=True)
                self.assertEqual(done.returncode, 0, done.stderr)
                return done.stderr, (root / 'notified').exists()

            other = 'framespace-0123456789abcdef-0123456789abcdef-server.service'
            said, notified = start([other, 'active'])
            self.assertIn('another FrameSpace runtime', said)
            self.assertIn(other, said)
            self.assertTrue(notified)
            self.assertEqual(start([]), ('', False))
            self.assertEqual(start(['active', 'framespace-x-server.service']), ('', False))   # not a server's unit


if __name__ == '__main__':
    unittest.main()
