#!/usr/bin/env python3
"""install/install.sh and uninstall.sh on a made-up pack, in a home of their own: what they put
where, that a second install replaces the first, and that uninstalling leaves nothing of it and
nothing else touched. No headset, no build.
Run: python3 tests/test_install.py"""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
ENTRY = """[Desktop Entry]
Type=Application
Name={name} (Vision Pro)
Exec=@RUN@ {name}
"""


def pack(root, apps):
    """A pack as pack.sh lays one out, with programs that only say their name."""
    (root / 'bin' / 'actions').mkdir(parents=True)
    for name in ('framespace', 'framespace-open'):
        (root / 'bin' / name).write_text(f'#!/bin/sh\necho {name}\n')
        (root / 'bin' / name).chmod(0o755)
    (root / 'bin' / 'actions' / 'framespace_actions.json').write_text('{}')
    (root / 'apps').mkdir()
    for name, menu in apps.items():
        (root / 'apps' / name / 'lib').mkdir(parents=True)
        (root / 'apps' / name / name).write_text(f'#!/bin/sh\necho {name}\n')
        (root / 'apps' / name / name).chmod(0o755)
        if menu:
            (root / 'apps' / name / 'menu.desktop').write_text(ENTRY.format(name=name))
    for name in ('install.sh', 'uninstall.sh', 'stop.sh', 'README.md'):
        shutil.copy(REPO / 'install' / name, root / name)
    shutil.copy(REPO / 'LICENSE', root / 'LICENSE')
    (root / 'VERSION').write_text('test-1\n')
    return root


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix='framespace-install-'))
        self.addCleanup(shutil.rmtree, self.tmp, ignore_errors=True)
        self.home = self.tmp / 'home'
        self.home.mkdir()
        self.prefix = self.home / '.local/share/framespace'
        self.entries = self.home / '.local/share/applications'

    def run_in_home(self, script, *args):
        env = {'HOME': str(self.home), 'PATH': os.environ['PATH']}
        return subprocess.run([str(script), *args], env=env, capture_output=True, text=True)

    def test_self_install_through_alias_preserves_pack(self):
        source = pack(self.tmp / 'pack', {'Dicer': True})
        alias = self.tmp / 'alias'
        alias.symlink_to(source)
        for start, dest in [(alias, alias), (source, alias), (alias, source), (source, source)]:
            with self.subTest(start=start, dest=dest):
                done = self.run_in_home(start / 'install.sh', '--prefix', dest, '--no-menu')
                self.assertEqual(done.returncode, 2, done.stderr)
                self.assertIn('pack itself', done.stderr)
                self.assertTrue(os.access(source / 'bin/framespace', os.X_OK))
                self.assertTrue(os.access(source / 'apps/Dicer/Dicer', os.X_OK))

    def test_only_units_from_this_install_stop(self):
        # Simulate the systemd user manager, including a legacy unit and a
        # second installation returned by the same list-units call.
        ctl = self.tmp / 'systemctl'
        ctl.write_text("""#!/bin/bash
case "$2" in
  list-units) printf '%s\n' mine-server.service framespace-app-A.service other-server.service ;;
  show)
    root=$TEST/mine
    if [[ ${!#} == other-server.service ]]; then root=$TEST/other; fi
    echo "{ path=$root/bin/framespace-open ; argv[]=... ; }" ;;
  stop) echo "$3" >> "$TEST/stops"; if [[ $3 == mine-server.service ]]; then exit 5; fi ;;
esac
""")
        ctl.chmod(0o755)
        # Uninstalling from a symlink must find the launcher's physical prefix.
        (self.tmp / 'mine').mkdir()
        (self.tmp / 'alias').symlink_to(self.tmp / 'mine')
        env = dict(os.environ, TEST=str(self.tmp), PATH=str(self.tmp) + ':' + os.environ['PATH'])
        pack(self.tmp / 'pack', {'A': True})
        subprocess.run([self.tmp / 'pack/install.sh', '--no-menu', '--prefix', self.tmp / 'alias'],
                       env=env, check=True, capture_output=True)
        subprocess.run([self.tmp / 'alias/uninstall.sh'], env=env, check=True, capture_output=True)
        self.assertEqual((self.tmp / 'stops').read_text().splitlines(), ['mine-server.service', 'framespace-app-A.service'])

    def test_pack_shares_only_identical_runtime_libraries(self):
        checkout = self.tmp / 'source'
        checkout.mkdir()
        shutil.copy(REPO / 'pack.sh', checkout)
        shutil.copy(REPO / 'LICENSE', checkout)
        shutil.copytree(REPO / 'install', checkout / 'install')
        runtime = checkout / 'runtime'
        (runtime / 'build/actions').mkdir(parents=True)
        shutil.copy(REPO / 'runtime/framespace-open', runtime / 'framespace-open')
        shutil.copy(REPO / 'runtime/grips.py', runtime / 'grips.py')
        shutil.copy(runtime / 'framespace-open', runtime / 'build/framespace')
        for name in ['A', 'B']:
            bundle = checkout / 'samples' / name / '.build/bundle'
            (bundle / 'lib').mkdir(parents=True)
            shutil.copy(runtime / 'framespace-open', bundle / name)
            (bundle / 'lib/shared.so').write_text('same')
            (bundle / 'lib/unique.so').write_text(name)
        subprocess.run([checkout / 'pack.sh', 'A', 'B'], check=True, capture_output=True)
        archive, = (checkout / 'build').glob('*.tar.gz')
        subprocess.run(['tar', 'xzf', archive, '-C', self.tmp], check=True)
        installed = self.run_in_home(self.tmp / 'FrameSpace/install.sh', '--prefix', self.prefix, '--no-menu')
        self.assertEqual(installed.returncode, 0, installed.stderr)
        self.assertTrue((self.prefix / 'bin/grips.py').is_file())
        a, b = (self.prefix / 'apps' / name / 'lib' for name in ['A', 'B'])
        self.assertTrue((a / 'shared.so').samefile(b / 'shared.so'))
        self.assertFalse((a / 'unique.so').samefile(b / 'unique.so'))
        self.assertFalse((a / 'shared.so').samefile(bundle / 'lib/shared.so'))

    def test_installs_and_uninstalls(self):
        first = pack(self.tmp / 'pack1', {'Blocks': True, 'Hidden': False, 'Gone': True})
        done = self.run_in_home(first / 'install.sh')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn('installed FrameSpace test-1', done.stdout)
        self.assertTrue(os.access(self.prefix / 'bin/framespace', os.X_OK))
        self.assertTrue(os.access(self.prefix / 'bin/framespace-open', os.X_OK))
        self.assertTrue((self.prefix / 'bin/actions/framespace_actions.json').exists(), 'the action manifest beside the server')
        self.assertTrue(os.access(self.prefix / 'apps/Blocks/Blocks', os.X_OK))
        entry = (self.entries / 'framespace-Blocks.desktop').read_text()
        self.assertIn(f'Exec="{self.prefix}/bin/framespace-open" "{self.prefix}/apps/Blocks/Blocks"\n', entry)
        self.assertIn('Name=Blocks (Vision Pro)', entry)
        self.assertFalse((self.entries / 'framespace-Hidden.desktop').exists(), 'an app with no menu.desktop has no entry')
        (self.entries / 'other.desktop').write_text('someone else\'s\n')

        # again, with an app fewer: the first one's files and entry are gone
        second = pack(self.tmp / 'pack2', {'Blocks': True})
        (second / 'VERSION').write_text('test-2\n')
        done = self.run_in_home(second / 'install.sh')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual((self.prefix / 'VERSION').read_text(), 'test-2\n')
        self.assertFalse((self.prefix / 'apps/Gone').exists())
        self.assertFalse((self.entries / 'framespace-Gone.desktop').exists())
        self.assertTrue((self.entries / 'framespace-Blocks.desktop').exists())

        done = self.run_in_home(self.prefix / 'uninstall.sh')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertFalse(self.prefix.exists(), 'the prefix is gone')
        self.assertEqual(sorted(p.name for p in self.entries.iterdir()), ['other.desktop'], 'only its own entries went')

    def test_no_menu(self):
        done = self.run_in_home(pack(self.tmp / 'pack', {'Blocks': True}) / 'install.sh', '--no-menu')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertFalse((self.entries / 'framespace-Blocks.desktop').exists())
        self.assertTrue((self.prefix / 'apps/Blocks/Blocks').exists())

    def test_refuses_a_folder_that_is_something_else(self):
        other = self.tmp / 'documents'
        other.mkdir()
        (other / 'thesis.txt').write_text('years of work\n')
        done = self.run_in_home(pack(self.tmp / 'pack', {'Blocks': True}) / 'install.sh', '--prefix', str(other))
        self.assertEqual(done.returncode, 1)
        self.assertIn('other things in it', done.stderr)
        self.assertEqual(sorted(p.name for p in other.iterdir()), ['thesis.txt'])

    def test_uninstall_keeps_what_is_not_its_own(self):
        done = self.run_in_home(pack(self.tmp / 'pack', {'Blocks': True}) / 'install.sh')
        self.assertEqual(done.returncode, 0, done.stderr)
        (self.prefix / 'notes.txt').write_text('mine\n')
        done = self.run_in_home(self.prefix / 'uninstall.sh')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(sorted(p.name for p in self.prefix.iterdir()), ['notes.txt'])
        self.assertIn('left', done.stdout)

    def test_refuses_what_is_no_pack(self):
        empty = self.tmp / 'empty'
        empty.mkdir()
        shutil.copy(REPO / 'install/install.sh', empty / 'install.sh')
        done = self.run_in_home(empty / 'install.sh')
        self.assertEqual(done.returncode, 1)
        self.assertIn('no FrameSpace pack', done.stderr)
        self.assertFalse(self.prefix.exists())


if __name__ == '__main__':
    unittest.main()
