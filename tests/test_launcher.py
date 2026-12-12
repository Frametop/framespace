"""Drive the actual launcher with a private headless server and a stand-in unit manager."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_space_apps as apps


class LauncherTest(unittest.TestCase):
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
            script('systemctl', 'test -e "$TEST/started"')
            script('systemd-run', '''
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


if __name__ == '__main__':
    unittest.main()
