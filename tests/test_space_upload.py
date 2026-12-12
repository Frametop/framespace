"""A peer's redraw must not expose a partially uploaded texture."""
import array
import fcntl
import os
import socket
import struct
import unittest

import test_space_apps as apps
from bench_upload import packet


class UploadTest(apps.SpaceAppsTest):
    test_an_app_shows_in_both_eyes_and_goes_with_it = None
    test_refused_commands_draw_nothing = None

    def connect(self):
        client = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        self.addCleanup(client.close)
        client.settimeout(3)
        client.connect('\0' + self.apps)
        client.send(packet(1, struct.pack('I64s', 1, b'Peer')))
        self.assertEqual(struct.unpack_from('H', client.recv(4096))[0], 101)
        return client

    def resource(self, client, kind, header, data):
        fd = os.memfd_create('resource', os.MFD_ALLOW_SEALING)
        try:
            self.assertEqual(os.write(fd, data), len(data))
            fcntl.fcntl(fd, fcntl.F_ADD_SEALS, fcntl.F_SEAL_SHRINK | fcntl.F_SEAL_WRITE)
            client.sendmsg([packet(kind, header)], [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array('i', [fd]))])
        finally:
            os.close(fd)

    def test_texture_is_private_until_commit(self):
        app, peer = self.connect(), self.connect()
        app.send(packet(2, struct.pack('IIfff64s', 1, 2, .5, .5, .5, b'Card')))
        corners = [-.18, -.18, 0, .18, -.18, 0, .18, .18, 0, -.18, .18, 0]
        quad = struct.pack('32f9I', *corners, *([0, 0, 1] * 4), 0, 0, 1, 0, 1, 1, 0, 1,
                           0, 1, 2, 0, 2, 3, 0, 6, 0)
        self.resource(app, 4, struct.pack('4I', 1, 4, 6, 1), quad)
        # An unlit white card referencing a texture that hasn't arrived yet.
        app.send(packet(6, struct.pack('II11f4I', 1, 3, *([1] * 4), *([0] * 7), 7, 0, 0, 0)))
        app.send(packet(8, struct.pack('3I64s', 1, 1, 0, b'Card')))
        app.send(packet(11, struct.pack('67I', 1, 1, 1, 1, *([0] * 63))))
        app.send(packet(15))
        self.assertEqual(struct.unpack_from('H', app.recv(4096))[0], 102)
        _, white = self.picture_now()
        self.resource(app, 5, struct.pack('4I', 7, 2048, 2048, 1), bytes([255, 0, 0, 255]) * 2048**2)
        for _ in range(3):
            peer.send(packet(15))
            self.drawn.wait(lambda line: line.startswith('drew '))
            self.assertTrue(apps.read_png(self.picture)[3] == white[3], 'uncommitted pixels visible')
        app.send(packet(15))
        _, red = self.picture_now()
        self.assertGreater(sum(row.count(bytes([255, 0, 0, 255])) for row in red[3]), 5000)


if __name__ == '__main__':
    unittest.main()
