#!/usr/bin/env python3
"""The docs name files that exist: every relative link in a Markdown file here, and every path
in backticks that reads as one of this repo's (a folder of it, then a file), is there. A doc is
where people start, and one that names a file that moved sends them nowhere.
Run: python3 tests/test_doc_links.py"""
import re
import subprocess
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
LINK = re.compile(r'\]\(([^)#\s]+)(?:#[^)]*)?\)')
TICKED = re.compile(r'`([A-Za-z0-9_./+-]+)`')
# what a build, a fetch or a run makes: named in docs, not in the repo
MADE = ('build/', '.build/', 'samples/HelloWorld/Apple/')


def docs():
    out = subprocess.run(['git', 'ls-files', '*.md'], cwd=REPO, capture_output=True, text=True, check=True).stdout
    return [REPO / line for line in out.splitlines() if not line.startswith('samples/HelloWorld/Apple/')]


def made(path):
    return any(part in path + '/' for part in MADE)


class DocLinksTest(unittest.TestCase):
    def test_links_lead_somewhere(self):
        missing = []
        for doc in docs():
            for target in LINK.findall(doc.read_text()):
                if re.match(r'[a-z]+:', target) or made(target):
                    continue
                if not (doc.parent / target).exists():
                    missing.append(f'{doc.relative_to(REPO)}: {target}')
        self.assertEqual(missing, [])

    def test_paths_in_backticks_exist(self):
        tops = {p.name for p in REPO.iterdir() if p.is_dir() and not p.name.startswith('.')}
        missing = []
        for doc in docs():
            for path in TICKED.findall(doc.read_text()):
                first = path.split('/')[0]
                if '/' not in path or first not in tops or made(path) or path.endswith('/'):
                    continue
                if not (REPO / path).exists() and not (doc.parent / path).exists():
                    missing.append(f'{doc.relative_to(REPO)}: {path}')
        self.assertEqual(missing, [])


if __name__ == '__main__':
    unittest.main()
