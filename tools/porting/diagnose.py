"""Builds a package the port made (package.py) in the SDK container, and reads the compiler's
errors as what the SDK doesn't have: a module, a type or a function, a member of a type, an
attribute, or a call whose arguments the SDK's version doesn't take."""
import os
import re
import subprocess
from dataclasses import dataclass, field
from pathlib import Path

from .package import REPO

_ERROR = re.compile(r'^(?P<file>/[^:\n]+):(?P<line>\d+):(?P<col>\d+): error: (?P<what>.*)$', re.M)
# what an error says is missing -> (kind, how it's named)
_MISSING = [
    (re.compile(r"no such module '(\w+)'"), 'module', r'\1'),
    (re.compile(r"cannot find type '([^']+)' in scope"), 'name', r'\1'),
    (re.compile(r"cannot find '([^']+)' in scope"), 'name', r'\1'),
    (re.compile(r"cannot find operator '([^']+)' in scope"), 'name', r'operator \1'),
    (re.compile(r"value of type '([^']+)' has no (?:member|subscripts|dynamic member)(?: '([^']+)')?"), 'member', r'\1.\2'),
    (re.compile(r"type '([^']+)' has no member '([^']+)'"), 'member', r'\1.\2'),
    (re.compile(r"module '(\w+)' has no member named '([^']+)'"), 'member', r'\1.\2'),
    (re.compile(r"'([^']+)' is not a member type of \w+ '([^']+)'"), 'member', r'\2.\1'),
    (re.compile(r"cannot infer contextual base in reference to member '([^']+)'"), 'member', r'.\1'),
    (re.compile(r"reference to member '([^']+)' cannot be resolved without a contextual type"), 'member', r'.\1'),
    (re.compile(r"unknown attribute '([^']+)'"), 'attribute', r'@\1'),
    (re.compile(r"no macro named '([^']+)'"), 'attribute', r'#\1'),
    (re.compile(r"external macro implementation type '([^']+)' could not be found"), 'attribute', r'macro \1'),
]
# a call that the SDK's version of something doesn't take
_CALL = re.compile(r"extra argument|incorrect argument label|missing argument|no exact matches in call|argument passed to call that takes no arguments"
                   r"|cannot convert value|extra trailing closure|cannot be applied to|has no member named|trailing closure passed to parameter"
                   r"|referencing (?:instance|static) method|requires that|initializer .* requires|cannot call value of non-function type")


@dataclass
class Finding:
    kind: str                    # module, name, member, attribute, call, other
    name: str
    places: list = field(default_factory=list)   # (the app's own file, line)
    said: str = ''               # the compiler's words, for a call or another error


def build(out, jobs=None, log=None, scratch=None):
    """`swift build` in the package's folder, in the SDK container. Its output, and whether it built.
    `scratch` is a folder for what the build makes, in place of the package's .build: one that
    several ports share builds the SDK once for them all."""
    out = Path(out).resolve()
    if not out.is_relative_to(REPO):
        raise SystemExit(f'{out} is outside {REPO}: the SDK container only sees this repo (build/port/ is the place)')
    env = {**os.environ, 'FT_BUILD_JOBS': str(jobs or os.environ.get('FT_BUILD_JOBS', 4))}
    cmd = [str(REPO / 'scripts/in-sdk.sh'), 'swift', 'build', '-j', env['FT_BUILD_JOBS'],
           '-Xswiftc', '-diagnostic-style=llvm', '-Xswiftc', '-continue-building-after-errors']
    if scratch:
        scratch = Path(scratch).resolve()
        if not scratch.is_relative_to(REPO):
            raise SystemExit(f'{scratch} is outside {REPO}')
        scratch.mkdir(parents=True, exist_ok=True)
        cmd += ['--scratch-path', '/src/' + scratch.relative_to(REPO).as_posix()]
    done = subprocess.run(cmd, cwd=out, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace')
    (Path(log) if log else out / 'build.log').write_text(done.stdout)
    return done.stdout, done.returncode == 0


def read(output, made):
    """The findings in a build's output, most places first."""
    out = Path(made.out)
    own = made.declared
    found, seen = {}, set()
    for m in _ERROR.finditer(output):
        copy = _copy_of(m['file'], out)
        if copy is None:
            continue   # an error in the SDK itself, or the toolchain: not the app's
        place = (made.files.get(copy, copy), int(m['line']))
        if (place, m['what']) in seen:
            continue   # (the compiler says some things once per job)
        seen.add((place, m['what']))
        kind, name, said = _classify(m['what'], own, _line(out / copy, int(m['line'])), int(m['col']))
        f = found.setdefault((kind, name), Finding(kind, name, said=said))
        f.places.append(place)
    return sorted(found.values(), key=lambda f: (-len(f.places), f.kind, f.name))


def _copy_of(path, out):
    """A file the compiler names, as the package has it: it sees the package at /src/... ."""
    path = Path(path)
    inside = REPO / path.relative_to('/src') if path.is_relative_to('/src') else path
    return inside.relative_to(out).as_posix() if inside.is_relative_to(out) else None


def _line(path, number):
    try:
        return path.read_text(errors='replace').splitlines()[number - 1].rstrip()
    except (OSError, IndexError):
        return ''


def _classify(what, own, source, col=1):
    for pattern, kind, name in _MISSING:
        m = pattern.search(what)
        if not m:
            continue
        named = m.expand(name).rstrip('.')
        base = _base(named.split('.')[0]) if kind == 'member' and not named.startswith('.') else None
        if kind == 'member' and base is not None:
            named = base + named[named.index('.'):] if '.' in named else base
        if kind == 'name' and named in own:
            return 'other', what, source.strip()   # one of the app's own that didn't resolve: it follows from another error
        if base in own:
            # a member one of the app's own types hasn't got is one it gets, at Apple's, from what it says it is
            named = own[base] + named[named.index('.'):]
        return kind, named, ''
    if _CALL.search(what):
        return 'call', _callee(what, source, col), f'{what}: {source.strip()[:120]}'
    return 'other', what, source.strip()


def _base(type_name):
    """A type's plain name: `some View` and `Binding<Bool>.Type` are View and Binding."""
    name = re.sub(r'^(?:some|any) ', '', type_name.strip())
    name = re.sub(r'<.*', '', name).removesuffix('.Type').removesuffix('?')
    return name.split('.')[-1] if name else type_name


def _callee(what, source, col):
    """What a call that doesn't fit is a call to: the compiler's name for it, or the call in the
    line of source that the error's column is in or follows."""
    m = re.search(r"(?:instance method|static method|initializer|subscript|function|operator function|global function) '([^']+)'", what)
    if m:
        return m.group(1)
    calls = list(re.finditer(r'(\.?\w+)\s*[({]|(\w+:)\s*\{', source))   # a call, or a labelled closure after one
    if not calls:
        return source.strip()[:100] or what
    before = [c for c in calls if c.start() <= col - 1]
    c = before[-1] if before else calls[0]
    return c.group(1) + '()' if c.group(1) else c.group(2) + ' {}'
