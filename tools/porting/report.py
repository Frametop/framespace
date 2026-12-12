"""What the port found, for a person to read (text) and for counting over many apps (JSON)."""
import json
from pathlib import Path

KINDS = [
    ('module', 'Modules the Frame has no module for'),
    ('name', "Types and functions the SDK doesn't have"),
    ('member', "Members the SDK's types don't have"),
    ('attribute', "Attributes and macros it doesn't have"),
    ('call', "Calls the SDK's version doesn't take"),
    ('other', 'Other errors'),
]


def as_json(made, findings, built):
    return {
        'app': made.app, 'project': made.project, 'built': built,
        'sources_only': made.sources_only, 'resources': made.resources, 'target': made.target,
        'stand_ins': made.stand_ins, 'fetched': made.fetched, 'other_code': made.other_code, 'gone': made.gone,
        'previews': made.previews, 'asked_vision': made.asked_vision,
        'findings': [{'kind': f.kind, 'name': f.name, 'places': len(f.places), 'said': f.said,
                      'locations': [{'file': _short(path, made), 'line': line} for path, line in f.places]} for f in findings],
    }


def before_building(made, target):
    """What reading the project alone says: lines of text."""
    lines = [f'{made.app}: {len([f for f in made.files if f.startswith("Sources/" + made.module + "/")])} Swift files'
             f' ({", ".join(target.platforms) or "no platform named"})']
    if 'visionOS' not in target.platforms:
        lines.append("  ! it isn't said to be for visionOS: an app for another platform won't fit")
    for name, package in target.products:
        if package and package.path:
            lines.append(f'  package beside it: {name} ({package.path.name}/), brought in as a target')
        elif package:
            lines.append(f'  ! package it fetches: {name} from {package.url} ({package.wants}): not brought in. Its sources would have to build on the SDK too')
        else:
            lines.append(f"  ! package product {name}: its package wasn't found")
    if made.gone:
        lines.append(f"  ! {len(made.gone)} files the project names aren't there: " + ', '.join(made.gone[:6]) + (' ...' if len(made.gone) > 6 else ''))
    if made.other_code:
        lines.append(f"  ! {len(made.other_code)} files Xcode compiles that aren't Swift, left out: " + ', '.join(made.other_code[:6]) + (' ...' if len(made.other_code) > 6 else ''))
    if made.stand_ins:
        lines.append('  imports with no module on the Frame (an empty one stands in): ' + ', '.join(f'{m} ({n} files)' for m, n in made.stand_ins.items()))
    if made.previews:
        lines.append(f'  {made.previews} #Preview blocks taken out of the copies (a macro only Xcode has)')
    if made.asked_vision:
        lines.append(f'  {made.asked_vision} places ask os(visionOS): the copies say yes there (os(Linux))')
    scenes = target.info.get('UIApplicationSceneManifest', {})
    role = scenes.get('UIApplicationPreferredDefaultSceneSessionRole') if isinstance(scenes, dict) else None
    if role and 'Immersive' in role:
        lines.append('  ! it opens straight into an immersive space: the SDK shows every immersive space as a mixed one')
    for key, what in (('NSWorldSensingUsageDescription', "the room's shape (planes, the scene's mesh)"), ('NSCameraUsageDescription', 'the cameras'),
                      ('NSMicrophoneUsageDescription', 'the microphone')):
        if key in target.info:
            lines.append(f"  ! it asks for {what}, which the SDK doesn't give")
    return lines


def after_building(made, findings, built):
    lines = []
    if built:
        lines.append('  debug build passed (resources omitted)' if made.sources_only else '  debug build passed')
        lines.append('  release bundle and behavior untested')
    for kind, title in KINDS:
        some = [f for f in findings if f.kind == kind]
        if not some:
            continue
        lines.append(f'  {title}:')
        for f in some:
            file, line = f.places[0]
            more = f' and {len(f.places) - 1} more' if len(f.places) > 1 else ''
            where = f'{_short(file, made)}:{line}{more}'
            said = f'  ({f.said})' if f.said and kind == 'call' else ''
            lines.append(f'    {f.name}  [{where}]{said}')
    if not built:
        lines.append('  A build stops at the first thing it can\'t make sense of in each expression, so more may show once these are there.')
    return lines


def _short(file, made):
    root = Path(made.project).parent
    path = Path(file)
    return path.relative_to(root).as_posix() if path.is_relative_to(root) else file


def count(reports):
    """Over several apps' reports: (kind, name, how many apps, how many places), most apps first."""
    tally = {}
    for r in reports:
        for f in r['findings']:
            if f['kind'] in ('other',):
                continue
            apps, places = tally.get((f['kind'], f['name']), (set(), 0))
            tally[(f['kind'], f['name'])] = (apps | {(r.get('project'), r.get('target', r['app']))}, places + f['places'])
    return sorted(((k, n, len(a), p) for (k, n), (a, p) in tally.items()), key=lambda row: (-row[2], -row[3], row[1]))


def counted(reports):
    """`count` as a Markdown table, after a line on how many of the apps build."""
    built = [r['app'] for r in reports if r['built']]
    lines = [f'{len(reports)} apps, {len(built)} passed a debug build' + (f' ({", ".join(built)})' if built else '') + '.', '',
             '| What | Kind | Apps | Places |', '|---|---|---|---|']
    lines += [f'| `{name}` | {kind} | {apps} | {places} |' for kind, name, apps, places in count(reports)]
    return '\n'.join(lines)


def load(path):
    return json.loads(Path(path).read_text())
