#!/usr/bin/env python3
"""Says each argument to framespace's command socket and prints its answers: say.py state scenes"""
import os
import socket
import sys

s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
s.bind(f"\0framespace_say_{os.getpid()}")
s.settimeout(2)
for command in sys.argv[1:]:
    try:
        s.sendto(command.encode(), "\0framespace")
        print(s.recv(65536).decode())
    except OSError as e:
        sys.exit(f"say.py: framespace: {e}")
