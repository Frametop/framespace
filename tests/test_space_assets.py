#!/usr/bin/env python3
"""Models from files in the shared space (space/sdk/Sources/CFTSpaceAsset, ftspace_asset.h): the
same small model written as USDA, USDZ and GLB, a cube with three red faces and three blue ones
(USD GeomSubsets, glTF primitives) beside a card with a picture on it (green on top, yellow and
black stripes below). ft-space-view --info must read each the same way; and through ft-space
--headless the picture must show the red, the blue and the card in both eyes, its green above its
stripes (so the texture isn't upside down), and the cube from outside (its winding kept).
Files that reach outside their folder, or aren't models, are refused with a reason.

It runs the built programs (space/sdk/build.sh, and screens/build.sh for ft-space) and is
skipped where they aren't built or are older than their sources; the pictures also need a GPU.
Run: python3 space/tests/test_space_assets.py"""
import json
import os
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(REPO / 'avatar/tests'))
from pngread import read_png  # noqa: E402
from test_space_apps import Lines, stop  # noqa: E402

SPACE = REPO / 'screens/build/ft-space'
VIEW = REPO / 'space/sdk/build/ft-space-view'
SDK = REPO / 'space/sdk'
VIEW_SOURCES = [*(SDK / 'Sources').rglob('*.[ch]*'), SDK / 'build.sh', REPO / 'space/demo/ft-space-view.c']
SPACE_SOURCES = [*(REPO / 'space').glob('*.*'), *(SDK / 'Sources/CFTSpace').rglob('*.[ch]')]


def fresh(tool, sources, how):
    if not tool.exists():
        raise unittest.SkipTest(f'{tool.relative_to(REPO)} is not built ({how})')
    if any(src.stat().st_mtime > tool.stat().st_mtime for src in sources):
        raise unittest.SkipTest(f'{tool.relative_to(REPO)} is older than its sources ({how})')


def png(width, height, pixel):
    """An RGBA PNG's bytes."""
    raw = b''.join(b'\0' + b''.join(bytes(pixel(x, y)) for x in range(width)) for y in range(height))

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))

    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw))
            + chunk(b'IEND', b''))


# The card's picture: its top quarter green, then yellow and black stripes.
CARD = png(32, 32, lambda x, y: (20, 200, 40, 255) if y < 8 else (240, 200, 20, 255) if (y // 4) % 2 == 0 else (20, 20, 20, 255))

# Centimetres, +z up: the converter has to scale it and stand it up. The cube's first three faces
# (bottom, top, front) are red and the others blue; each face winds counter-clockwise from outside.
USDA = '''#usda 1.0
(
    defaultPrim = "World"
    metersPerUnit = 0.01
    upAxis = "Z"
)
def Xform "World"
{
    def Mesh "Cube" (prepend apiSchemas = ["MaterialBindingAPI"])
    {
        int[] faceVertexCounts = [4, 4, 4, 4, 4, 4]
        int[] faceVertexIndices = [2, 3, 1, 0, 5, 7, 6, 4, 1, 5, 4, 0, 6, 7, 3, 2, 4, 6, 2, 0, 3, 7, 5, 1]
        point3f[] points = [(-10, -10, -10), (10, -10, -10), (-10, 10, -10), (10, 10, -10), (-10, -10, 10), (10, -10, 10), (-10, 10, 10), (10, 10, 10)]
        double3 xformOp:translate = (-15, 0, 10)
        uniform token[] xformOpOrder = ["xformOp:translate"]
        def GeomSubset "red" (prepend apiSchemas = ["MaterialBindingAPI"])
        {
            uniform token elementType = "face"
            uniform token familyName = "materialBind"
            int[] indices = [0, 1, 2]
            rel material:binding = </World/Looks/Red>
        }
        def GeomSubset "blue" (prepend apiSchemas = ["MaterialBindingAPI"])
        {
            uniform token elementType = "face"
            uniform token familyName = "materialBind"
            int[] indices = [3, 4, 5]
            rel material:binding = </World/Looks/Blue>
        }
    }
    def Mesh "Card" (prepend apiSchemas = ["MaterialBindingAPI"])
    {
        int[] faceVertexCounts = [4]
        int[] faceVertexIndices = [0, 1, 2, 3]
        point3f[] points = [(0, 0, 0), (20, 0, 0), (20, 0, 20), (0, 0, 20)]
        texCoord2f[] primvars:st = [(0, 0), (1, 0), (1, 1), (0, 1)] (interpolation = "vertex")
        double3 xformOp:translate = (10, 0, 0)
        uniform token[] xformOpOrder = ["xformOp:translate"]
        uniform bool doubleSided = 1
        rel material:binding = </World/Looks/Card>
    }
    def Scope "Looks"
    {
        def Material "Red"
        {
            token outputs:surface.connect = </World/Looks/Red/S.outputs:surface>
            def Shader "S"
            {
                uniform token info:id = "UsdPreviewSurface"
                color3f inputs:diffuseColor = (0.8, 0.02, 0.02)
                token outputs:surface
            }
        }
        def Material "Blue"
        {
            token outputs:surface.connect = </World/Looks/Blue/S.outputs:surface>
            def Shader "S"
            {
                uniform token info:id = "UsdPreviewSurface"
                color3f inputs:diffuseColor = (0.02, 0.05, 0.8)
                token outputs:surface
            }
        }
        def Material "Card"
        {
            token outputs:surface.connect = </World/Looks/Card/S.outputs:surface>
            def Shader "S"
            {
                uniform token info:id = "UsdPreviewSurface"
                color3f inputs:diffuseColor.connect = </World/Looks/Card/Tex.outputs:rgb>
                token outputs:surface
            }
            def Shader "Reader"
            {
                uniform token info:id = "UsdPrimvarReader_float2"
                token inputs:varname = "st"
                float2 outputs:result
            }
            def Shader "Tex"
            {
                uniform token info:id = "UsdUVTexture"
                asset inputs:file = @card.png@
                float2 inputs:st.connect = </World/Looks/Card/Reader.outputs:result>
                token inputs:sourceColorSpace = "sRGB"
                float3 outputs:rgb
            }
        }
    }
}
'''


def write_usdz(path, files):
    """A USDZ package: stored, not compressed, each file's data on a 64-byte boundary."""
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_STORED) as z:
        for name, data in files:
            info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            pad = -(z.fp.tell() + 30 + len(name.encode())) % 64
            if pad:
                pad += 64 if pad < 4 else 0
                info.extra = struct.pack('<HH', 0x1986, pad - 4) + bytes(pad - 4)
            z.writestr(info, data)


def write_glb(path):
    """The same model as glTF in metres, +y up: the cube's red and blue faces as two primitives of
    one mesh, the card's picture in the GLB's own buffer."""
    faces = [  # a face's outward normal and its corners, counter-clockwise from outside
        ((0, -1, 0), [(-1, -1, 1), (-1, -1, -1), (1, -1, -1), (1, -1, 1)]),
        ((0, 1, 0), [(-1, 1, -1), (-1, 1, 1), (1, 1, 1), (1, 1, -1)]),
        ((0, 0, 1), [(-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)]),
        ((0, 0, -1), [(1, -1, -1), (-1, -1, -1), (-1, 1, -1), (1, 1, -1)]),
        ((-1, 0, 0), [(-1, -1, -1), (-1, -1, 1), (-1, 1, 1), (-1, 1, -1)]),
        ((1, 0, 0), [(1, -1, 1), (1, -1, -1), (1, 1, -1), (1, 1, 1)]),
    ]
    pos, nrm, red, blue = [], [], [], []
    for f, (n, corners) in enumerate(faces):
        base = len(pos)
        pos += [tuple(0.1 * c for c in p) for p in corners]
        nrm += [n] * 4
        (red if f < 3 else blue).extend([base, base + 1, base + 2, base, base + 2, base + 3])
    card_pos = [(0, 0, 0), (0.2, 0, 0), (0.2, 0.2, 0), (0, 0.2, 0)]
    card_uv = [(0, 1), (1, 1), (1, 0), (0, 0)]   # glTF's UVs start at the picture's top left
    card_idx = [0, 1, 2, 0, 2, 3]

    blob, views, accessors = bytearray(), [], []

    def add(data, target=None):
        while len(blob) % 4:
            blob.append(0)
        views.append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': len(data), **({'target': target} if target else {})})
        blob.extend(data)
        return len(views) - 1

    def floats(rows, kind):
        flat = [v for row in rows for v in row]
        acc = {'bufferView': add(struct.pack(f'<{len(flat)}f', *flat), 34962), 'componentType': 5126, 'count': len(rows), 'type': kind}
        if kind == 'VEC3':
            acc['min'] = [min(r[k] for r in rows) for k in range(3)]
            acc['max'] = [max(r[k] for r in rows) for k in range(3)]
        accessors.append(acc)
        return len(accessors) - 1

    def indices(values):
        accessors.append({'bufferView': add(struct.pack(f'<{len(values)}H', *values), 34963), 'componentType': 5123, 'count': len(values),
                          'type': 'SCALAR'})
        return len(accessors) - 1

    p, n = floats(pos, 'VEC3'), floats(nrm, 'VEC3')
    red_i, blue_i = indices(red), indices(blue)
    cp, cn, cu, ci = floats(card_pos, 'VEC3'), floats([(0, 0, 1)] * 4, 'VEC3'), floats(card_uv, 'VEC2'), indices(card_idx)
    image_view = add(CARD)
    doc = {
        'asset': {'version': '2.0'},
        'scene': 0,
        'scenes': [{'nodes': [0]}],
        'nodes': [{'name': 'World', 'children': [1, 2]}, {'name': 'Cube', 'mesh': 0, 'translation': [-0.15, 0.1, 0]},
                  {'name': 'Card', 'mesh': 1, 'translation': [0.1, 0, 0]}],
        'meshes': [{'primitives': [{'attributes': {'POSITION': p, 'NORMAL': n}, 'indices': red_i, 'material': 0},
                                   {'attributes': {'POSITION': p, 'NORMAL': n}, 'indices': blue_i, 'material': 1}]},
                   {'primitives': [{'attributes': {'POSITION': cp, 'NORMAL': cn, 'TEXCOORD_0': cu}, 'indices': ci, 'material': 2}]}],
        'materials': [{'pbrMetallicRoughness': {'baseColorFactor': [0.8, 0.02, 0.02, 1], 'metallicFactor': 0}},
                      {'pbrMetallicRoughness': {'baseColorFactor': [0.02, 0.05, 0.8, 1], 'metallicFactor': 0}},
                      {'pbrMetallicRoughness': {'baseColorTexture': {'index': 0}, 'metallicFactor': 0}, 'doubleSided': True}],
        'textures': [{'source': 0}],
        'images': [{'bufferView': image_view, 'mimeType': 'image/png'}],
        'accessors': accessors,
        'bufferViews': views,
        'buffers': [{'byteLength': len(blob)}],
    }
    js = json.dumps(doc).encode()
    js += b' ' * (-len(js) % 4)
    blob += bytes(-len(blob) % 4)
    body = struct.pack('<II', len(js), 0x4E4F534A) + js + struct.pack('<II', len(blob), 0x004E4942) + bytes(blob)
    path.write_bytes(struct.pack('<III', 0x46546C67, 2, 12 + len(body)) + body)


def write_models(folder):
    (folder / 'card.png').write_bytes(CARD)
    (folder / 'model.usda').write_text(USDA)
    write_usdz(folder / 'model.usdz', [('model.usda', USDA.encode()), ('card.png', CARD)])
    write_glb(folder / 'model.glb')
    return {kind: folder / f'model.{kind}' for kind in ('usda', 'usdz', 'glb')}


def classify(rgba):
    r, g, b, _ = rgba
    if r > g + 80 and r > b + 50 and g < 190:
        return 'red'
    if b > r + 80 and b > g + 30:
        return 'blue'
    if g > r + 60 and g > b + 60:
        return 'green'
    if r > 150 and g > 110 and b < 100:
        return 'yellow'
    return None


class AssetInfoTest(unittest.TestCase):
    """What each file reads as, with no space to show it in."""

    def setUp(self):
        fresh(VIEW, VIEW_SOURCES, 'space/sdk/build.sh')
        made = tempfile.TemporaryDirectory(prefix='ft-space-assets-')
        self.addCleanup(made.cleanup)
        self.dir = Path(made.name)

    def info(self, path):
        return subprocess.run([str(VIEW), str(path), '--info'], capture_output=True, text=True, timeout=60)

    def test_each_format_reads_the_same(self):
        for kind, path in write_models(self.dir).items():
            with self.subTest(kind):
                done = self.info(path)
                self.assertEqual(done.returncode, 0, done.stderr)
                # the root, World, Cube and Card: USD's Looks, materials and shaders aren't entities
                self.assertIn('loaded 4 entities, 2 meshes, 3 materials, 1 textures, 14 triangles, 0.550 x 0.200 x 0.200 m', done.stdout)

    def test_a_texture_outside_the_folder_is_left_out(self):
        inner = self.dir / 'inner'
        inner.mkdir()
        (self.dir / 'card.png').write_bytes(CARD)
        model = inner / 'model.usda'
        model.write_text(USDA.replace('@card.png@', '@../card.png@'))
        done = self.info(model)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn('2 meshes, 3 materials, 0 textures', done.stdout)

    def test_a_buffer_outside_the_folder_is_refused(self):
        inner = self.dir / 'inner'
        inner.mkdir()
        (self.dir / 'data.bin').write_bytes(bytes(36))
        model = inner / 'model.gltf'
        model.write_text(json.dumps({'asset': {'version': '2.0'}, 'buffers': [{'uri': '../data.bin', 'byteLength': 36}]}))
        done = self.info(model)
        self.assertEqual(done.returncode, 1)
        self.assertIn('a buffer outside its folder', done.stderr)

    def test_files_that_arent_models_are_refused(self):
        for name, data, why in [('notes.txt', b'hello', 'not a model file'), ('broken.glb', b'glTF\x02\0\0\0', 'not a glTF file it can read'),
                                ('empty.usda', b'#usda 1.0\n', 'nothing in it to draw')]:
            with self.subTest(name):
                (self.dir / name).write_bytes(data)
                done = self.info(self.dir / name)
                self.assertEqual(done.returncode, 1, done.stdout)
                self.assertIn(why, done.stderr)


class AssetPictureTest(unittest.TestCase):
    """Each file shown in a volume of its own, in both eyes."""

    def setUp(self):
        fresh(VIEW, VIEW_SOURCES, 'space/sdk/build.sh')
        fresh(SPACE, SPACE_SOURCES, 'screens/build.sh')
        if not Path('/dev/dri/renderD128').exists():
            raise unittest.SkipTest('no GPU to draw on')
        made = tempfile.TemporaryDirectory(prefix='ft-space-assets-')
        self.addCleanup(made.cleanup)
        self.dir = Path(made.name)
        self.models = write_models(self.dir)

    def show(self, model):
        """The picture while `model` is up, from a space of its own."""
        tag = f'{os.getpid()}_{id(self)}_{model.suffix[1:]}'
        picture = self.dir / f'{model.suffix[1:]}.png'
        space = subprocess.Popen([str(SPACE), '--headless', str(picture), '--size', '200', '--seconds', '60', '--socket', f'ft_space_test_{tag}',
                                  '--apps', f'ft_space_app_test_{tag}'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.addCleanup(stop, space)
        drawn = Lines(space)
        drawn.wait(lambda line: line.startswith('ft-space: headless'))
        view = subprocess.Popen([str(VIEW), str(model), '--socket', f'ft_space_app_test_{tag}', '--seconds', '30'], stdout=subprocess.PIPE, text=True)
        self.addCleanup(stop, view)
        Lines(view).wait(lambda line: line == 'placed', seconds=30)
        drawn.wait(lambda line: line.startswith('drew '))
        while True:   # until it has drawn everything so far
            try:
                drawn.wait(lambda line: line.startswith('drew '), seconds=0.3)
            except AssertionError:
                break
        return read_png(picture)

    def test_each_format_shows_in_both_eyes(self):
        for kind, model in self.models.items():
            with self.subTest(kind):
                width, height, channels, rows = self.show(model)
                each = width // 2
                for half in (0, 1):
                    found = {}
                    for y in range(height):
                        for x in range(half * each, (half + 1) * each):
                            colour = classify(rows[y][x * channels:x * channels + 4])
                            if colour:
                                found.setdefault(colour, []).append(y)
                    counts = {colour: len(ys) for colour, ys in found.items()}
                    # From in front and above, the red front and top show and the blue back doesn't
                    # crowd them out: an inside-out cube would show mostly blue.
                    self.assertGreater(counts.get('red', 0), 200, (kind, half, counts))
                    self.assertGreater(counts.get('blue', 0), 50, (kind, half, counts))
                    self.assertGreater(counts.get('red', 0), counts.get('blue', 0), (kind, half, counts))
                    self.assertGreater(counts.get('green', 0), 50, (kind, half, counts))
                    self.assertGreater(counts.get('yellow', 0), 50, (kind, half, counts))
                    mean = {colour: sum(ys) / len(ys) for colour, ys in found.items()}
                    self.assertLess(mean['green'], mean['yellow'], (kind, half))   # rows go down the picture


if __name__ == '__main__':
    unittest.main()
