"""Frame grip state while SteamVR's laser owns overlay input.

SteamVR's local controller binding UI gets component updates even when
OpenVR actions go inactive. Only publish grip state, over the private
socket to the parent. Never set or replace a SteamVR binding.
"""
import base64
import hashlib
import http.client
import json
import os
import select
import socket
import struct
import time

ADDRESS = ('127.0.0.1', 27062)
ORIGIN = 'http://127.0.0.1:27062'
PAGE = ORIGIN + '/dashboard/controllerbinding.html'
LIMIT = 1024 * 1024


class Grip:
    def __init__(self):
        self.down = self.click = False
        self.value = 0.0

    def update(self, parts):
        click = parts.get('/input/grip/click')
        if isinstance(click, bool):
            self.click = click
        value = parts.get('/input/grip/value')
        if type(value) in (float, int) and 0 <= value <= 1:
            self.value = value
        self.down = self.click or self.value >= (0.20 if self.down else 0.65)
        return self.down


def controllers():
    conn = http.client.HTTPConnection(*ADDRESS, timeout=0.5)
    try:
        conn.request('GET', '/input/getstate.json', headers={'Referer': PAGE})
        response = conn.getresponse()
        if response.status != 200:
            raise OSError('no controller state')
        devices = json.loads(response.read(4 * LIMIT))['devices']
        return {d['root_path']: d['serial_number'] for d in devices
                if d.get('controller_type') == 'frame_controller' and d.get('is_connected')
                and d.get('root_path') and d.get('serial_number')
                and not d.get('device_path', '').startswith('/devices/frametop/')}
    finally:
        conn.close()


def send(sock, data, opcode=1):
    mask = os.urandom(4)
    n = len(data)
    if n > 65535:
        raise ValueError('oversize request')
    size = bytes([128 + n]) if n < 126 else b'\xfe' + struct.pack('!H', n)
    sock.sendall(bytes([128 + opcode]) + size + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))


def connect(sock):
    key = base64.b64encode(os.urandom(16)).decode()
    sock.sendall((f'GET / HTTP/1.1\r\nHost: {ADDRESS[0]}:{ADDRESS[1]}\r\n'
                  f'Connection: Upgrade\r\nUpgrade: websocket\r\nOrigin: {ORIGIN}\r\nReferer: {PAGE}\r\n'
                  f'Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n').encode())
    response = http.client.HTTPResponse(sock)
    response.begin()
    accept = hashlib.sha1((key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').encode()).digest()
    if response.status != 101 or response.getheader('Sec-WebSocket-Accept') != base64.b64encode(accept).decode():
        raise OSError('no controller stream')
    response.close()


def messages(sock):
    buf, parts = bytearray(), bytearray()
    while True:
        if not select.select([sock], [], [], 0.15)[0]:
            yield {}
            continue
        chunk = sock.recv(65536)
        if not chunk:
            raise EOFError
        buf.extend(chunk)
        while len(buf) >= 2:
            first, size = buf[:2]
            if size & 128 or first & 112:
                raise ValueError('invalid server frame')
            head = 2 if size < 126 else 4 if size == 126 else 10
            if len(buf) < head:
                break
            if head > 2:
                size = int.from_bytes(buf[2:head], 'big')
            if size + len(parts) > LIMIT:
                raise ValueError('oversize message')
            if len(buf) < head + size:
                break
            data = buf[head:head + size]
            del buf[:head + size]
            opcode = first & 15
            if opcode == 8:
                raise EOFError
            if opcode == 9:
                send(sock, data, 10)
            elif opcode in (0, 1, 2):
                parts.extend(data)
                if first & 128:
                    yield json.loads(parts)
                    parts.clear()


def relay(sock, publish):
    connect(sock)
    mailbox = f'framespace_grips_{os.getpid()}'
    send(sock, f'mailbox_open {mailbox}'.encode())
    devices, grips, heard, sent = {}, {}, {}, {}
    refresh = 0
    for message in messages(sock):
        now = time.monotonic()
        if now >= refresh:
            current = controllers()
            for path, serial in current.items():
                if devices.get(path) != serial:
                    grips[path] = Grip()
                    sent.pop(path, None)
                if devices.get(path) != serial or now - heard.get(path, 0) >= 0.8:
                    request = dict(type='request_input_state_updates', device_path=path, returnAddress=mailbox)
                    send(sock, b'mailbox_send input_server ' + json.dumps(request).encode())
            if devices.keys() - current.keys():
                return  # reconnect without stale subscriptions
            devices, refresh = current, now + 0.8
        path = message.get('device')
        if path not in devices:
            continue
        heard[path] = now
        grip = grips[path]
        before = grip.down
        grip.update(message.get('components', {}))
        if grip.down != before or now - sent.get(path, 0) >= 0.15:
            publish(bytes([grip.down]) + devices[path].encode())
            sent[path] = now


if __name__ == '__main__':
    # The parent closes this socket when the last immersive grab target
    # disappears, the dashboard opens, or an exclusive game takes over.
    while not select.select([1], [], [], 0)[0]:
        try:
            with socket.create_connection(ADDRESS, timeout=0.5) as ws:
                relay(ws, lambda data: os.write(1, data))
        except (EOFError, OSError, ValueError, TypeError, KeyError, AttributeError, http.client.HTTPException):
            pass
        select.select([1], [], [], 1)
