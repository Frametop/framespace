#!/usr/bin/env python3
"""Ports an app for Apple Vision Pro to FrameSpace, from its Xcode project: says what the project
is made of, makes a Swift package on the SDK from it, builds that in the SDK container, and lists
what the app uses that the SDK doesn't have yet.

  tools/port.py look PROJECT                 what's in it, with no build
  tools/port.py make PROJECT [OUT]           the Swift package (OUT: build/port/NAME)
  tools/port.py check PROJECT [OUT]          make it, build it, and list what's missing
  tools/port.py count REPORT.json...         what several apps miss, the most-needed first

PROJECT is a .xcodeproj or the folder one is in; --target names the app when it has several.
`check` writes OUT/report.json (for `count`) and OUT/build.log; --sources-only and --scratch DIR
make a run over many apps quicker. It needs the SDK container and
the SDK's C libraries (sdk/build.sh), and builds for a minute or more: FT_BUILD_JOBS says on how
many cores (4). The package is a copy: the app's own files aren't touched. tools/README.md has more."""
import argparse
import json
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from porting import diagnose, package, report, xcode  # noqa: E402


def _made(args, resources=True):
    project = xcode.read(args.project)
    target = project.app(args.target)
    out = Path(args.out) if args.out else package.REPO / 'build/port' / target.module
    return project, target, package.make(project, target, out, resources=resources)


def look(args):
    project = xcode.read(args.project)
    target = project.app(args.target)
    with tempfile.TemporaryDirectory() as tmp:
        made = package.make(project, target, Path(tmp) / target.module, resources=False)
        print('\n'.join(report.before_building(made, target)))


def make(args):
    _, target, made = _made(args)
    print('\n'.join(report.before_building(made, target)))
    print(f'  the package: {made.out}')


def check(args):
    _, target, made = _made(args, resources=not args.sources_only)
    print('\n'.join(report.before_building(made, target)), flush=True)
    output, built = diagnose.build(made.out, jobs=args.jobs, scratch=args.scratch)
    findings = diagnose.read(output, made)
    if not built and not findings:
        print(f"  ! the build failed with no error in the app's files: see {made.out}/build.log")
    print('\n'.join(report.after_building(made, findings, built)))
    (Path(made.out) / 'report.json').write_text(json.dumps(report.as_json(made, findings, built), indent=1) + '\n')
    print(f'  the package: {made.out}  (report.json, build.log)')
    return 0 if built else 1


def count(args):
    print(report.counted([report.load(p) for p in args.reports]))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    for name, run in (('look', look), ('make', make), ('check', check)):
        p = sub.add_parser(name)
        p.add_argument('project')
        if name != 'look':
            p.add_argument('out', nargs='?')
        p.add_argument('--target')
        if name == 'check':
            p.add_argument('--jobs', type=int)
            p.add_argument('--sources-only', action='store_true', help="leave what goes in the app's bundle behind: enough to see what builds")
            p.add_argument('--scratch', help="a folder inside this repo for what the build makes, shared by several checks so the SDK builds once")
        p.set_defaults(run=run)
    p = sub.add_parser('count')
    p.add_argument('reports', nargs='+')
    p.set_defaults(run=count)
    args = parser.parse_args()
    return args.run(args) or 0


if __name__ == '__main__':
    sys.exit(main())
