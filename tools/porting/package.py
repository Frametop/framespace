"""Writes a Swift package on FrameSpace's SDK from an Xcode project's app (xcode.py): copies of
its Swift files (sources.py says what a copy changes) and of what goes in its bundle, the
packages beside it as targets, and an empty module for each import the Frame has no module for,
so a build names what's used from it instead of stopping at the import."""
import json
import os
import re
import shutil
from dataclasses import asdict, dataclass, field
from pathlib import Path

from . import sources, xcode

REPO = Path(__file__).resolve().parents[2]
# what the Swift toolchain for Linux brings (the SDK container's)
TOOLCHAIN = {'Swift', 'Foundation', 'FoundationEssentials', 'FoundationInternationalization', 'FoundationNetworking', 'FoundationXML',
             'Dispatch', 'Observation', 'Synchronization', 'RegexBuilder', 'Distributed', 'Glibc', 'XCTest', 'Testing',
             '_Concurrency', '_StringProcessing', '_Differentiation'}


LEFT_BEHIND = 'left-behind.txt'


def sdk_modules():
    """The modules the SDK's products give an app (sdk/Package.swift)."""
    manifest = (REPO / 'sdk/Package.swift').read_text()
    found = set()
    for targets in re.findall(r'\.library\(name: "\w+", targets: \[([^\]]*)\]', manifest):
        found.update(re.findall(r'"(\w+)"', targets))
    return found


def sdk_products():
    return re.findall(r'\.library\(name: "(\w+)"', (REPO / 'sdk/Package.swift').read_text())


@dataclass
class Made:
    """What a package was made from, and what its copies changed (OUT/port.json)."""
    app: str
    project: str
    target: str
    module: str
    out: str
    sources_only: bool = False
    resources: list = field(default_factory=list)
    files: dict = field(default_factory=dict)          # a copy, from OUT -> the file it's a copy of
    stand_ins: dict = field(default_factory=dict)      # a module the Frame lacks -> how many files import it
    fetched: list = field(default_factory=list)        # packages the project fetches: (name, url, wants)
    other_code: list = field(default_factory=list)     # compiled in Xcode, not Swift: left out
    gone: list = field(default_factory=list)           # files the project names that aren't there
    implicit: list = field(default_factory=list)       # modules every file gets, as Apple's Foundation has what they hold
    previews: int = 0                                  # #Preview blocks taken out
    asked_vision: int = 0                              # `os(visionOS)` questions answered yes
    declared: dict = field(default_factory=dict)       # the app's own types -> what each says it is (sources.declared)
    platforms: list = field(default_factory=list)
    info: dict = field(default_factory=dict)

    def save(self):
        (Path(self.out) / 'port.json').write_text(json.dumps(asdict(self), indent=1, default=str) + '\n')

    @classmethod
    def load(cls, out):
        return cls(**json.loads((Path(out) / 'port.json').read_text()))


def make(project, target, out, resources=True):
    """Writes the package for `target` into the folder `out`, which it empties first. Without
    `resources` what goes in the app's bundle stays behind: enough to see what builds."""
    out = Path(out).resolve()
    if out.exists() and any(out.iterdir()) and not (out / 'port.json').exists():
        raise SystemExit(f"{out} has something else in it: the port tool only writes over a folder it made")
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    def short(p):
        return str(p.relative_to(project.root)) if p.is_relative_to(project.root) else str(p)

    made = Made(sources_only=not resources, app=target.name, project=str(project.file), target=target.name, module=target.module, out=str(out),
                platforms=target.platforms, info=target.info,
                other_code=[short(p) for p in target.other_code], gone=[short(p) for p in target.gone],
                fetched=[(p.name, p.url, p.wants) for _, p in target.products if p and p.url])
    imported, declared = {}, {}
    implicit = {'Observation', 'Combine'}   # @Observable and ObservableObject: Apple's Foundation passes them on, Linux's doesn't

    with_resources = resources

    def copy(files, resources, name):
        """A target's files into Sources/NAME, laid out as they were. Its resources, from there."""
        everything = [*files, *resources]
        base = Path(os.path.commonpath([p.parent for p in everything])) if everything else Path('.')
        folder = out / 'Sources' / name
        for src in files:
            dst = folder / src.relative_to(base)
            dst.parent.mkdir(parents=True, exist_ok=True)
            text = src.read_text(encoding='utf-8', errors='replace')
            ported, previews, asked = sources.port(text)
            dst.write_text(ported)
            made.files[dst.relative_to(out).as_posix()] = str(src)
            made.previews += previews
            made.asked_vision += asked
            if sources.loads_urls(ported):
                implicit.add('FoundationNetworking')   # URLSession and URLRequest: Foundation's own at Apple's
            for module in sources.imports(ported):
                imported[module] = imported.get(module, 0) + 1
            declared.update({k: v for k, v in sources.declared(ported).items() if k not in declared})
        made.resources.extend(short(p) for p in resources)
        kept = []
        if resources and not with_resources:
            # something in the bundle's place, so the target still has one (`Bundle.module`)
            folder.mkdir(parents=True, exist_ok=True)
            (folder / LEFT_BEHIND).write_text(f"{len(resources)} things that go in this target's bundle were left behind (tools/port.py --sources-only).\n")
            kept.append(LEFT_BEHIND)
        for src in (resources if with_resources else []):
            dst = folder / src.relative_to(base)
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copytree(src, dst) if src.is_dir() else shutil.copy2(src, dst)
            kept.append(dst.relative_to(folder).as_posix())
        folder.mkdir(parents=True, exist_ok=True)
        return kept

    targets = []   # (name, its resources, the targets of ours it depends on, whether it's the program)
    for product, package in target.products:
        if not package or not package.path:
            continue
        beside = xcode.package_targets(package)
        for name, folder in beside:
            files = sorted(folder.rglob('*.swift'))
            inside = [p for p in sorted(folder.iterdir()) if p.suffix != '.swift' and not p.name.startswith('.')
                      and (p.suffix in xcode.BUNDLES or p.is_file())]
            needs = [n for n, _ in beside if n != name] if name == product else []
            targets.append((name, copy(files, inside, name), needs, False))
    ours = [name for name, *_ in targets]
    targets.append((target.module, copy(target.sources, target.resources, target.module), ours, True))

    have = sdk_modules() | TOOLCHAIN | set(ours) | {target.module}
    made.stand_ins = {m: n for m, n in sorted(imported.items()) if m not in have}
    for module in made.stand_ins:
        stub = out / 'Stubs' / module
        stub.mkdir(parents=True)
        (stub / f'{module}.swift').write_text(
            f"// {module} has no module on the Frame. This empty one stands in for it, so a build names what the app\n"
            f"// uses from it (tools/port.py).\n")
    made.declared = dict(sorted(declared.items()))
    made.implicit = sorted(implicit)
    (out / 'Package.swift').write_text(_manifest(made, target, targets, out))
    made.save()
    return made


def _manifest(made, target, targets, out):
    sdk = os.path.relpath(REPO / 'sdk', out)
    mode = '.v6' if str(target.settings.get('SWIFT_VERSION', '5')).startswith('6') else '.v5'
    lines = [
        '// swift-tools-version:6.0',
        f'// {made.app}, an app for Apple Vision Pro, as a package on FrameSpace\'s SDK. tools/port.py made it from',
        f'// {Path(made.project).name}: Sources/ holds copies of the app\'s files (port.json says of which, and what a',
        '// copy changes), and Stubs/ an empty module for each import the Frame has no module for.',
        'import PackageDescription',
        '',
        'let sdk: [Target.Dependency] = [' + ', '.join(f'.product(name: "{p}", package: "sdk")' for p in sdk_products()) + ']',
        'let standIns: [Target.Dependency] = [' + ', '.join(f'"{m}"' for m in made.stand_ins) + ']',
        "// what Apple's Foundation holds, or passes on, that's a module of its own on Linux: every file gets it",
        'let asFoundation: [SwiftSetting] = [.unsafeFlags([' + ', '.join(f'"-Xfrontend", "-import-module", "-Xfrontend", "{m}"' for m in made.implicit) + '])]',
        '',
        'let package = Package(',
        f'    name: "{made.module}",',
        f'    dependencies: [.package(path: "{sdk}")],',
        '    targets: [',
    ]
    for module in made.stand_ins:
        lines.append(f'        .target(name: "{module}", path: "Stubs/{module}"),')
    for name, resources, needs, program in targets:
        kind = '.executableTarget' if program else '.target'
        deps = ', '.join(f'"{n}"' for n in needs)
        lines.append(f'        {kind}(')
        lines.append(f'            name: "{name}", dependencies: [{deps}] + sdk + standIns, path: "Sources/{name}",')
        if resources:
            lines.append('            resources: [' + ', '.join(f'.copy("{_quote(r)}")' for r in resources) + '],')
        if program:
            lines.append('            swiftSettings: asFoundation,')
            lines.append('            // the Swift runtime goes beside the app, in lib/ (samples/bundle.sh)')
            lines.append('            linkerSettings: [.unsafeFlags(["-Xlinker", "-rpath", "-Xlinker", "$ORIGIN/lib"])]),')
        else:
            lines.append('            swiftSettings: asFoundation),')
    lines += ['    ],', f'    swiftLanguageModes: [{mode}]', ')', '']
    return '\n'.join(lines)


def _quote(text):
    return text.replace('\\', '\\\\').replace('"', '\\"')
