#!/usr/bin/env python3
"""Writes Sources/Lantern.usdz, the model Viewer shows: a lantern of boxes, a cylinder and a cone
with UsdPreviewSurface materials, in metres with +y up, as a USDZ package (stored, each file on a
64-byte boundary). Run it again after changing the model: python3 make-model.py"""
import math
import struct
import zipfile
from pathlib import Path

OUT = Path(__file__).resolve().parent / 'Sources/Lantern.usdz'


def box(w, h, d, at):
    """Six faces, four corners each with the face's normal."""
    cx, cy, cz = at
    x, y, z = w / 2, h / 2, d / 2
    faces = [((1, 0, 0), [(x, -y, z), (x, -y, -z), (x, y, -z), (x, y, z)]),
             ((-1, 0, 0), [(-x, -y, -z), (-x, -y, z), (-x, y, z), (-x, y, -z)]),
             ((0, 1, 0), [(-x, y, z), (x, y, z), (x, y, -z), (-x, y, -z)]),
             ((0, -1, 0), [(-x, -y, -z), (x, -y, -z), (x, -y, z), (-x, -y, z)]),
             ((0, 0, 1), [(-x, -y, z), (x, -y, z), (x, y, z), (-x, y, z)]),
             ((0, 0, -1), [(x, -y, -z), (-x, -y, -z), (-x, y, -z), (x, y, -z)])]
    pts, nrm, idx = [], [], []
    for n, quad in faces:
        idx += [len(pts) + i for i in range(4)]
        pts += [(cx + a, cy + b, cz + c) for a, b, c in quad]
        nrm += [n] * 4
    return pts, nrm, [4] * 6, idx


def lathe(r0, r1, h, at, n=32):
    """A cylinder (or a cone, r1 = 0) standing on `at`: its side, and a cap at each end."""
    cx, cy, cz = at
    pts, nrm, counts, idx = [], [], [], []
    slope = (r0 - r1) / h
    for i in range(n):   # the side: a bottom and a top ring
        a = 2 * math.pi * i / n
        c, s = math.cos(a), math.sin(a)
        k = 1 / math.hypot(1, slope)
        pts += [(cx + r0 * c, cy, cz - r0 * s), (cx + r1 * c, cy + h, cz - r1 * s)]
        nrm += [(c * k, slope * k, -s * k)] * 2
    for i in range(n):
        j = (i + 1) % n
        counts.append(4)
        idx += [2 * i, 2 * j, 2 * j + 1, 2 * i + 1]
    for y, r, up in ((cy, r0, -1), (cy + h, r1, 1)):
        if r == 0:
            continue
        base = len(pts)
        ring = [(cx + r * math.cos(2 * math.pi * i / n), y, cz - r * math.sin(2 * math.pi * i / n)) for i in range(n)]
        pts += ring
        nrm += [(0, up, 0)] * n
        counts.append(n)
        idx += [base + i for i in (range(n) if up > 0 else reversed(range(n)))]
    return pts, nrm, counts, idx


def mesh(name, part, look):
    pts, nrm, counts, idx = part
    f = lambda v: '(' + ', '.join(f'{c:.5g}' for c in v) + ')'
    return f'''    def Mesh "{name}" (prepend apiSchemas = ["MaterialBindingAPI"])
    {{
        int[] faceVertexCounts = [{', '.join(map(str, counts))}]
        int[] faceVertexIndices = [{', '.join(map(str, idx))}]
        point3f[] points = [{', '.join(map(f, pts))}]
        normal3f[] normals = [{', '.join(map(f, nrm))}] (interpolation = "vertex")
        rel material:binding = </Lantern/Looks/{look}>
    }}
'''


def material(name, colour, metallic=0.0, roughness=0.5, emissive=(0, 0, 0)):
    f = lambda v: '(' + ', '.join(f'{c:g}' for c in v) + ')'
    return f'''        def Material "{name}"
        {{
            token outputs:surface.connect = </Lantern/Looks/{name}/S.outputs:surface>
            def Shader "S"
            {{
                uniform token info:id = "UsdPreviewSurface"
                color3f inputs:diffuseColor = {f(colour)}
                color3f inputs:emissiveColor = {f(emissive)}
                float inputs:metallic = {metallic:g}
                float inputs:roughness = {roughness:g}
                token outputs:surface
            }}
        }}
'''


def usda():
    parts = [mesh('Base', box(0.12, 0.02, 0.12, (0, 0.01, 0)), 'Iron'),
             mesh('Light', lathe(0.042, 0.042, 0.12, (0, 0.02, 0)), 'Glow')]
    for i, (x, z) in enumerate(((0.05, 0.05), (-0.05, 0.05), (-0.05, -0.05), (0.05, -0.05))):
        parts.append(mesh(f'Post{i}', box(0.012, 0.12, 0.012, (x, 0.08, z)), 'Iron'))
    parts += [mesh('Roof', lathe(0.08, 0.0, 0.06, (0, 0.14, 0)), 'Roof'),
              mesh('Knob', box(0.02, 0.02, 0.02, (0, 0.205, 0)), 'Iron')]
    looks = (material('Iron', (0.56, 0.57, 0.58), metallic=1, roughness=0.45)
             + material('Glow', (1, 0.8, 0.45), roughness=0.3, emissive=(1, 0.62, 0.2))
             + material('Roof', (0.55, 0.09, 0.07), roughness=0.6))
    return f'''#usda 1.0
(
    defaultPrim = "Lantern"
    metersPerUnit = 1
    upAxis = "Y"
)
def Xform "Lantern"
{{
{''.join(parts)}    def Scope "Looks"
    {{
{looks}    }}
}}
'''


def write_usdz(path, files):
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_STORED) as z:
        for name, data in files:
            info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            pad = -(z.fp.tell() + 30 + len(name.encode())) % 64
            if pad:
                pad += 64 if pad < 4 else 0
                info.extra = struct.pack('<HH', 0x1986, pad - 4) + bytes(pad - 4)
            z.writestr(info, data)


if __name__ == '__main__':
    write_usdz(OUT, [('Lantern.usda', usda().encode())])
    print(f'wrote {OUT}')
