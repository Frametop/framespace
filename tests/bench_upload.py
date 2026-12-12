#!/usr/bin/env python3
"""Headless ray release to demo receipt during a second client's texture burst.

Run python3 tests/bench_upload.py [trials] [side]. A second handshake is not
a barrier for the uploading peer. Use an ordered reply on the same socket
to verify that the entire burst drained successfully before ending a trial.
"""
import array
import fcntl
import math
import os
import socket
import statistics
import struct
import sys
import time

from test_space_input import SpaceInputTest


def packet(code, body=b''):
    return struct.pack('HHI', code, 0, len(body)) + body


def measure(n, side, fd):
    test = SpaceInputTest()
    try:
        test.setUp()
        with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as client:
            client.settimeout(8)
            client.connect('\0' + test.apps)
            client.send(packet(1, struct.pack('I64s', 1, b'Upload')))
            test.assertEqual(struct.unpack_from('H', client.recv(4096))[0], 101)
            ball = (0, -0.11, 0)
            test.point(ball, False)
            test.settle()
            test.point(ball, True)
            test.settle()
            test.ask('state')
            start = time.monotonic()
            for i in range(n):
                texture = packet(5, struct.pack('IIII', i + 1, side, side, 1))
                client.sendmsg([texture], [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array('i', [fd]))])
            client.send(packet(15))
            at = time.monotonic()
            test.point(ball, False)
            test.said.wait(lambda s: s == 'tap 12', 3)
            elapsed = 1000 * (time.monotonic() - at)
            # A new scene's PLACED proves all earlier work made it through.
            client.send(packet(2, struct.pack('IIfff64s', 1, 2, 0.2, 0.2, 0.2, b'Barrier')))
            client.send(packet(15))
            reply = client.recv(4096)
            test.assertEqual(struct.unpack_from('H', reply)[0], 102, reply)
            print(f'{n} uploads, tap {elapsed:.2f} ms, drained {(time.monotonic() - start)*1000:.2f} ms', flush=True)
            return elapsed
    finally:
        test.doCleanups()


def main(trials=5, side=2048):
    if trials < 1 or not 1 <= side <= 4096:
        raise ValueError('positive trial count and a side of 1 to 4096 required')
    fd = os.memfd_create('pixels', os.MFD_ALLOW_SEALING)
    try:
        os.write(fd, b'\x88\x77\x22\xff' * (side ** 2))
        fcntl.fcntl(fd, fcntl.F_ADD_SEALS, fcntl.F_SEAL_GROW | fcntl.F_SEAL_SHRINK | fcntl.F_SEAL_WRITE | fcntl.F_SEAL_SEAL)
        for n in (0, 8):
            samples = sorted(measure(n, side, fd) for _ in range(trials))
            print(f'{n} x {side}², median {statistics.median(samples):.2f} ms, '
                  f'p95 {samples[math.ceil(.95*trials)-1]:.2f}, p99 {samples[math.ceil(.99*trials)-1]:.2f}, '
                  f'worst {max(samples):.2f}', flush=True)
    finally:
        os.close(fd)


if __name__ == '__main__':
    main(*map(int, sys.argv[1:]))
