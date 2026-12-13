#!/usr/bin/env python3
"""Bounded JSON client for the user's existing local AbletonMCP Remote Script."""
import json
import socket
import sys

def command(kind, **params):
    with socket.create_connection(('127.0.0.1',9877),timeout=10) as connection:
        connection.settimeout(20)
        connection.sendall(json.dumps(dict(type=kind,params=params)).encode())
        data=b''
        while len(data)<1048576:
            part=connection.recv(65536)
            if not part:break
            data+=part
            try:return json.loads(data)
            except json.JSONDecodeError:pass
    raise RuntimeError('Incomplete or oversized Ableton response')

if __name__=='__main__':
    print(json.dumps(command(sys.argv[1],**(json.loads(sys.argv[2]) if len(sys.argv)>2 else {})),indent=2))
