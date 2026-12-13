"""A fixed-angle bar chart sent through a real FrameSpace app socket. No headset controls."""
import array
import fcntl
import math
import os
import socket
import statistics
import struct

from bench_upload import packet

# The two orientations of the PNG y axis give the same three readings.
CYCLES = (20, 54, 90, 54, 20)
SIDE = 1024
RIM = 64
TEAL = (42, 132, 152)


def texture(flat=False):
    purple = bytes([255, 0, 255, 255])
    edge = purple * RIM
    image = bytearray(purple * SIDE * RIM)
    for i, cycles in enumerate(CYCLES):
        width = SIDE - 2 * RIM
        if flat:
            stripe = bytes([224, 168, 112, 255]) * width
        else:
            stripe = b''.join(bytes([255 * (2 * cycles * x // width % 2)] * 3 + [255])
                              for x in range(width))
        height = (i + 1) * width // len(CYCLES) - i * width // len(CYCLES)
        image.extend((edge + stripe + edge) * height)
    image.extend(purple * SIDE * RIM)
    return image


def resource(client, kind, header, data):
    fd = os.memfd_create('optical-card', os.MFD_ALLOW_SEALING)
    try:
        with os.fdopen(fd, 'wb', closefd=False) as stream:
            stream.write(data)
        fcntl.fcntl(fd, fcntl.F_ADD_SEALS, fcntl.F_SEAL_SHRINK | fcntl.F_SEAL_WRITE)
        client.sendmsg([packet(kind, struct.pack('4I', *header))],
                       [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array('i', [fd]))])
    finally:
        os.close(fd)


def show(client, name, text=False, flat_depth=None, full_field=False):
    client.settimeout(4)
    client.connect('\0' + name)
    client.send(packet(1, struct.pack('I64s', 1, b'OpticalCard')))
    event, features = struct.unpack_from('HH', client.recv(4096))
    if event != 101:
        raise RuntimeError('No welcome from FrameSpace')
    if text and not features & 1:
        raise RuntimeError('Server does not support text filtering')
    client.send(packet(2, struct.pack('IIfff64s', 1, 3, 8, 8, 8, b'Chart')))
    # At a standing eye height of 1.6 m. The wide black surround forces a
    # pixel-limited fit even at 2560 and keeps other content off the chart.
    vertices = []
    d = flat_depth or 1.
    for x, y, z in [(.36*d, .36*d, -d), (2.1*d, 1.3*d, -1.02*d)]:
        vertices.extend([-x, 1.6-y, z, x, 1.6-y, z, x, 1.6+y, z, -x, 1.6+y, z])
    uv = [0, 0, 1, 0, 1, 1, 0, 1] + [.070, .15] * 4
    mesh = struct.pack('64f15I', *vertices, *([0, 0, 1] * 8), *uv,
                       0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7, 0, 12, 0)
    resource(client, 4, (1, 8, 12, 1), mesh)
    # A turn takes the magenta reference rim out of the screenshot. Give
    # both the card and its wide surround the same opaque pond colour.
    pixels = bytes((*TEAL, 255)) * SIDE**2 if full_field else texture(flat_depth is not None)
    resource(client, 5, (1, SIDE, SIDE, 1), pixels)
    flags = 3 | (16 if text else 0)  # FT_MAT_UNLIT | FT_MAT_DOUBLE_SIDED, optionally FT_MAT_TEXT
    client.send(packet(6, struct.pack('II11f4I', 1, flags, *([1]*4), *([0]*7), 1, 0, 0, 0)))
    client.send(packet(8, struct.pack('3I64s', 1, 1, 0, b'Card')))
    client.send(packet(11, struct.pack('67I', 1, 1, 1, 1, *([0]*63))))
    client.send(packet(15))
    if struct.unpack_from('H', client.recv(4096))[0] != 102:
        raise RuntimeError('Card placement failed')


def interior(picture, eye):
    width, height, channels, rows = picture
    half = width // 2
    def rim(x, y):
        at = (eye * half + x) * channels
        r, g, b = rows[y][at:at+3]
        return r > 160 and b > 160 and g < 90

    # Inside the frame, each row sees a short purple line on either side.
    spans = []
    for y in range(height):
        marks = [x for x in range(0, half, 3) if rim(x, y)]
        if len(marks) < 6:
            continue
        lo, hi = marks[0], marks[-1]
        if hi-lo < 150 or len(marks)*3 > .24*(hi-lo):
            continue
        while lo < hi and rim(lo, y):
            lo += 1
        while hi > lo and rim(hi, y):
            hi -= 1
        if hi-lo >= 150:
            spans.append((y, lo, hi+1))
    # At the top and bottom of the rim, a single filtered scanline can
    # look like two side rails. Require a neighbour before checking that
    # the interior is continuous. Separate blocks still fail that check.
    lines = {y for y, _, _ in spans}
    spans = [s for s in spans if s[0]-1 in lines or s[0]+1 in lines]
    if len(spans) < 140 or spans[-1][0]-spans[0][0] > len(spans)*1.1:
        raise ValueError(f'eye {eye}: missing or obstructed chart')
    size = statistics.median(b-a for _, a, b in spans)
    if size < 2.2*max(CYCLES) or not .85 < size/len(spans) < 1.15:
        raise ValueError(f'eye {eye}: distorted or undersampled chart ({size} x {len(spans)})')
    return spans, size


def flat_range(picture, eye):
    """Measure the channel excursion inside the rim, leaving the border filter out."""
    spans, size = interior(picture, eye)
    return field_range(picture, eye, spans[12:-12:4], size, (224, 168, 112))


def pond_range(picture, eye):
    """Sample the central 80% of each eye, including both sides of the fade."""
    width, height, _, _ = picture
    half = width // 2
    spans = ((y, half//10, half*9//10) for y in range(height//10, height*9//10, 4))
    return field_range(picture, eye, spans, half*8//10, TEAL)


def field_range(picture, eye, spans, size, reference):
    width, _, channels, rows = picture
    offset = eye * (width // 2)
    values = [[], [], []]
    for y, a, b in spans:
        for c in range(3):
            values[c].extend(rows[y][(offset+a+12)*channels+c:(offset+b-12)*channels:4*channels])
    for v in values:
        v.sort()
    if any(abs(v[len(v)//2]-ref) > 50 for v, ref in zip(values, reference)):
        raise ValueError(f'eye {eye}: missing flat field')
    return {'width': size, 'rgb_range': [v[-1-len(v)//100]-v[len(v)//100] for v in values]}


def measure(picture, eye):
    """Locate the frame in one eye and measure the fundamental in each band."""
    spans, size = interior(picture, eye)
    width, _, channels, rows = picture
    half = width // 2
    scores = {}
    for i, cycles in enumerate(CYCLES):
        mid = int((i+.5)*len(spans)/len(CYCLES))
        values = []
        for y, a, b in spans[mid-5:mid+5]:
            # Estimate line contrast from the expected frequency. Arbitrary
            # phase is fine. Aliased stripes at another frequency get no credit.
            start = channels*(eye*half+a)
            grey = rows[y][start+1:start+channels*(b-a):channels]
            omega = 2*math.pi*cycles/len(grey)
            re = sum(v*math.cos(omega*x) for x, v in enumerate(grey))
            im = sum(v*math.sin(omega*x) for x, v in enumerate(grey))
            values.append(math.pi*math.hypot(re, im)/(255*len(grey)))
        scores.setdefault(cycles, []).extend(values)
    result = {str(k): round(statistics.median(v), 4) for k, v in scores.items()}
    if result['20'] < .45:
        raise ValueError(f'eye {eye}: coarse reference stripes missing')
    return {'width': size, 'modulation': result}
