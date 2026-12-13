"""Local controller binding reader. No SteamVR, network or real input."""
import json
import socket
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'runtime'))
import grips


class GripTests(unittest.TestCase):
    def test_light_squeeze_stays_held_until_release(self):
        grip = grips.Grip()
        for value, held in [(0.4, False), (0.7, True), (0.35, True), (0.2, True), (0.1, False)]:
            self.assertEqual(grip.update({'/input/grip/value': value}), held)
        self.assertTrue(grip.update({'/input/grip/click': True}))
        self.assertTrue(grip.update({'/input/trigger/click': False}))
        self.assertFalse(grip.update({'/input/grip/click': False}))

    def test_only_grip_and_device_reach_the_server(self):
        def event(path, value):
            return {'device': path, 'components': {'/input/grip/value': value}}
        feed = [{}, event('virtual', 1), event('real', 0.9), event('real', 0.25), event('real', 0.1)]
        packets = []
        with patch.object(grips, 'connect'), patch.object(grips, 'send'), \
                patch.object(grips, 'controllers', return_value={'real': 'unit'}), \
                patch.object(grips, 'messages', return_value=feed), patch.object(grips.time, 'monotonic', return_value=1):
            grips.relay(None, packets.append)
        self.assertEqual(packets, [b'\x01unit', b'\x00unit'])

    def test_read_fragmented_state_and_ping(self):
        a, b = socket.socketpair()
        with a, b:
            a.settimeout(1)
            b.settimeout(1)
            msg = {'device': 'local', 'components': {'/input/grip/click': True}}
            text = json.dumps(msg).encode()
            a.sendall(b'\x01\x04' + text[:4] + b'\x89\x01a' + bytes([128, len(text) - 4]) + text[4:])
            self.assertEqual(next(grips.messages(b)), msg)
            self.assertEqual(a.recv(7)[0], 138)

    def test_refuse_unbounded_frame(self):
        a, b = socket.socketpair()
        with a, b:
            a.sendall(b'\x81\x7f' + (grips.LIMIT + 1).to_bytes(8, 'big'))
            with self.assertRaises(ValueError):
                next(grips.messages(b))


if __name__ == '__main__':
    unittest.main()
