"""What an Xcode project says an app is made of: its targets, each one's Swift files, the files
that go in its bundle, the packages it uses and its build settings. It reads project.pbxproj
(pbx.py) and the folders the project names; it runs nothing of Xcode's."""
import os
import plistlib
import re
from dataclasses import dataclass, field
from pathlib import Path

from . import pbx

APP = 'com.apple.product-type.application'
# folders that are one file to Xcode: they go in the bundle whole
BUNDLES = {'.xcassets', '.rkassets', '.skybox', '.scnassets', '.lproj', '.xcdatamodeld', '.bundle', '.usdz', '.reality', '.realitycomposerpro'}
# what's compiled that isn't Swift
OTHER_CODE = {'.m', '.mm', '.c', '.cc', '.cpp', '.metal', '.intentdefinition', '.xcdatamodeld', '.storyboard', '.xib', '.mlmodel', '.mlpackage'}
# in a target's folder, but neither compiled nor put in its bundle
NOT_BUNDLED = {'.plist', '.entitlements', '.h', '.hpp', '.md', '.xcconfig', '.docc', '.xctestplan'}


@dataclass
class Package:
    """A Swift package the project uses: one beside it (`path`) or one fetched (`url`)."""
    name: str
    path: Path | None = None
    url: str | None = None
    wants: str = ''   # the version it asks for, as the project has it


@dataclass
class Target:
    name: str
    kind: str
    settings: dict
    sources: list = field(default_factory=list)      # Swift files
    resources: list = field(default_factory=list)    # what goes in its bundle
    other_code: list = field(default_factory=list)   # compiled, but not Swift
    gone: list = field(default_factory=list)         # named by the project, not on disk
    products: list = field(default_factory=list)     # (product's name, its Package or None)
    frameworks: list = field(default_factory=list)   # system frameworks it links by name
    info: dict = field(default_factory=dict)         # its Info.plist, with the settings' INFOPLIST_KEY_ entries

    @property
    def is_app(self):
        return self.kind == APP

    @property
    def platforms(self):
        s = self.settings
        named = f"{s.get('SUPPORTED_PLATFORMS', '')} {s.get('SDKROOT', '')}".split()
        found = {'visionOS' if p.startswith('xr') else p.removesuffix('simulator').removesuffix('os') for p in named if p != 'auto'}
        if '7' in re.split(r'[ ,]+', s.get('TARGETED_DEVICE_FAMILY', '')):
            found.add('visionOS')
        return sorted(found)

    @property
    def module(self):
        """The name its Swift module has."""
        name = self.settings.get('PRODUCT_MODULE_NAME') or self.settings.get('PRODUCT_NAME') or self.name
        name = name.replace('$(TARGET_NAME)', self.name).replace('$(TARGET_NAME:c99extidentifier)', self.name)
        name = re.sub(r'\W', '_', name)
        return '_' + name if name[:1].isdigit() else name


@dataclass
class Project:
    file: Path     # the .xcodeproj
    root: Path     # the folder its paths start from
    targets: list

    def app(self, name=None):
        """The target to port: the one named, or the app for visionOS, or the only app."""
        if name:
            found = [t for t in self.targets if t.name == name]
            if not found:
                raise SystemExit(f"{self.file.name} has no target {name!r}: it has {', '.join(t.name for t in self.targets)}")
            return found[0]
        apps = [t for t in self.targets if t.is_app]
        vision = [t for t in apps if 'visionOS' in t.platforms]
        if len(vision) == 1 or (not vision and len(apps) == 1):
            return (vision or apps)[0]
        if not apps:
            raise SystemExit(f'{self.file.name} has no app in it')
        raise SystemExit(f"{self.file.name} has several apps: say which with --target ({', '.join(t.name for t in vision or apps)})")


def find(path):
    """The .xcodeproj at `path` or in that folder."""
    path = Path(path)
    if path.suffix == '.xcodeproj':
        return path
    found = sorted(p for p in path.glob('*.xcodeproj') if not p.name.startswith('.'))
    if not found:
        found = sorted(p for p in path.glob('*/*.xcodeproj') if not p.name.startswith('.'))
    if len(found) != 1:
        raise SystemExit(f'{path}: ' + ('no .xcodeproj there' if not found else 'several .xcodeproj: name one (' + ', '.join(str(p) for p in found) + ')'))
    return found[0]


def read(path):
    file = find(path).resolve()
    try:
        objects = pbx.loads((file / 'project.pbxproj').read_text(encoding='utf-8', errors='replace'))
    except pbx.PbxError as e:
        raise SystemExit(f'{file}: its project.pbxproj does not read: {e}')
    return _Reader(file, objects).project()


class _Reader:
    def __init__(self, file, plist):
        self.file = file
        self.objects = plist['objects']
        self.top = self.objects[plist['rootObject']]
        self.root = (file.parent / self.top.get('projectDirPath', '')).resolve()
        self.parent = {}   # a group's child -> the group
        for key, obj in self.objects.items():
            if obj.get('isa') in ('PBXGroup', 'PBXVariantGroup', 'XCVersionGroup'):
                for child in obj.get('children', []):
                    self.parent[child] = key

    def project(self):
        base = self._settings(self.top.get('buildConfigurationList'))
        targets = [self._target(self.objects[key], base) for key in self.top.get('targets', []) if self.objects[key].get('isa') == 'PBXNativeTarget']
        return Project(self.file, self.root, targets)

    def _settings(self, key):
        """A configuration list's Release settings (or its first's)."""
        configs = [self.objects[k] for k in self.objects.get(key, {}).get('buildConfigurations', [])]
        named = [c for c in configs if c.get('name') == 'Release'] or configs
        return dict(named[0].get('buildSettings', {})) if named else {}

    def _where(self, key):
        """Where a file reference or group is on disk; None for what's the system's or a build's."""
        obj = self.objects[key]
        tree, path = obj.get('sourceTree', '<group>'), obj.get('path')
        if tree == '<absolute>':
            return Path(path) if path else None
        if tree == 'SOURCE_ROOT':
            return self.root / path if path else self.root
        if tree != '<group>':
            return None
        up = self.parent.get(key)
        base = self._where(up) if up else self.root
        if base is None:
            return None
        return base / path if path else base

    def _target(self, obj, base):
        settings = {**base, **self._settings(obj.get('buildConfigurationList'))}
        t = Target(obj.get('name', ''), obj.get('productType', ''), settings)
        named = settings.get('DEVELOPMENT_ASSET_PATHS', [])   # previews' own files: not the app's
        if isinstance(named, str):
            named = re.findall(r'"[^"]+"|\S+', named)
        skipped = [self.root / p.strip('"') for p in named]

        def preview(path):
            return any(path == s or s in path.parents for s in skipped)

        for phase in (self.objects[k] for k in obj.get('buildPhases', [])):
            for build in (self.objects[k] for k in phase.get('files', [])):
                if 'productRef' in build:
                    continue   # a package's product: with the others, below
                ref = build.get('fileRef')
                path = self._where(ref) if ref else None
                if phase['isa'] == 'PBXFrameworksBuildPhase':
                    if ref:
                        t.frameworks.append(Path(self.objects[ref].get('path', '')).stem)
                    continue
                if path is None or preview(path):
                    continue
                kids = self.objects[ref].get('children')   # a variant group: one file per language
                for one in ([self._where(k) for k in kids] if kids else [path]):
                    self._sort(t, one, compiled=phase['isa'] == 'PBXSourcesBuildPhase')
        for key in obj.get('fileSystemSynchronizedGroups', []):
            self._folder(t, obj, key, preview)
        packages = self._packages()
        for key in obj.get('packageProductDependencies', []):
            dep = self.objects[key]
            name = dep.get('productName', '')
            package = packages.get(dep.get('package')) or self._beside(name)
            t.products.append((name, package))
        t.info = self._info(t)
        return t

    def _sort(self, t, path, compiled):
        # A PBXGroup may be virtual. Collapse its parent segments before
        # asking the filesystem to walk a directory that never existed.
        path = Path(os.path.normpath(path))
        if not path.exists():
            t.gone.append(path)
        elif path.suffix == '.swift':
            t.sources.append(path)
        elif path.suffix in OTHER_CODE or (compiled and path.suffix not in NOT_BUNDLED):
            t.other_code.append(path)
        elif path.suffix not in NOT_BUNDLED:
            t.resources.append(path)

    def _folder(self, t, target, key, preview):
        """A folder Xcode 16 keeps in step with the disk: everything in it is the target's, but
        what its exceptions take out."""
        group = self.objects[key]
        base = self._where(key)
        if base is None or not base.is_dir():
            return
        out = set()
        for k in group.get('exceptions', []):
            e = self.objects[k]
            if e.get('target') in (None, _key_of(self.objects, target)):
                out.update(e.get('membershipExceptions', []))

        def walk(folder):
            for path in sorted(folder.iterdir()):
                rel = path.relative_to(base).as_posix()
                if path.name.startswith('.') or rel in out or preview(path) or (path / 'Package.swift').exists():
                    continue   # (a package in the folder is brought in as a package, if the app uses it)
                if path.is_dir() and path.suffix not in BUNDLES and path.suffix not in OTHER_CODE:
                    walk(path)
                else:
                    self._sort(t, path, compiled=False)
        walk(base)

    def _packages(self):
        found = {}
        for key, obj in self.objects.items():
            if obj.get('isa') == 'XCRemoteSwiftPackageReference':
                url = obj.get('repositoryURL', '')
                wants = ' '.join(f'{k} {v}' for k, v in sorted(obj.get('requirement', {}).items()))
                found[key] = Package(Path(url.removesuffix('.git')).name, url=url, wants=wants)
            elif obj.get('isa') == 'XCLocalSwiftPackageReference':
                path = (self.root / obj.get('relativePath', '')).resolve()
                found[key] = Package(path.name, path=path)
        return found

    def _beside(self, product):
        """A package in the project's own folders with a target of this name: how projects from
        before Xcode 15 have theirs (a folder in the file list, and a product with no package)."""
        for key, obj in self.objects.items():
            if obj.get('isa') != 'PBXFileReference' or obj.get('lastKnownFileType') not in ('wrapper', 'folder', 'text'):
                continue
            path = self._where(key)
            if path and (path / 'Package.swift').exists() and (path / 'Sources' / product).is_dir():
                return Package(path.name, path=path.resolve())
        for manifest in sorted(self.root.glob('*/Package.swift')) + sorted(self.root.glob('*/*/Package.swift')):
            if (manifest.parent / 'Sources' / product).is_dir():
                return Package(manifest.parent.name, path=manifest.parent.resolve())
        return None

    def _info(self, t):
        info = {k.removeprefix('INFOPLIST_KEY_'): v for k, v in t.settings.items() if k.startswith('INFOPLIST_KEY_')}
        named = t.settings.get('INFOPLIST_FILE')
        if named:
            path = self.root / named.replace('$(TARGET_NAME)', t.name).replace('$(SRCROOT)/', '').replace('$(PROJECT_DIR)/', '')
            try:
                info.update(plistlib.loads(path.read_bytes()))
            except (OSError, plistlib.InvalidFileException, ValueError):
                pass
        return info


def _key_of(objects, obj):
    return next((k for k, v in objects.items() if v is obj), None)


def package_targets(package):
    """A package beside the project, as (target's name, its folder) for each folder in its Sources."""
    sources = package.path / 'Sources'
    return [(d.name, d) for d in sorted(sources.iterdir()) if d.is_dir()] if sources.is_dir() else []
