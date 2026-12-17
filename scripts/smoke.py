"""Exercise real TCP and HTTP listeners on a clean, temporary database."""
import json
import os
import select
import socket
import subprocess
import sys
import tempfile
import urllib.request

with tempfile.TemporaryDirectory() as data:
    env = {**os.environ, "CACHEX_DATA": data, "CACHEX_BIND": "127.0.0.1", "CACHEX_PORT": "0"}
    process = subprocess.Popen([sys.argv[1]], env=env, stderr=subprocess.PIPE, text=True)
    try:
        if not select.select([process.stderr], [], [], 10)[0]:
            raise RuntimeError("server startup timed out")
        startup = process.stderr.readline().strip()
        prefix = "CacheX listening on 127.0.0.1:"
        if not startup.startswith(prefix):
            raise RuntimeError(f"server startup failed: {startup}")
        port = int(startup[len(prefix):])
        sock = socket.create_connection(("127.0.0.1", port), timeout=3)
        with sock, sock.makefile("rb") as stream:
            sock.sendall(b"*1\r\n$4\r\nPING\r\n")
            assert stream.readline() == b"+PONG\r\n"
        for command, expected in [(["SET", "smoke", "yes"], "OK"), (["GET", "smoke"], "yes"), (["SNAPSHOT"], "OK")]:
            request = urllib.request.Request(f"http://127.0.0.1:{port}/api/command", data=json.dumps(command).encode(),
                                             headers={"Content-Type": "application/json", "X-CacheX": "console"})
            with urllib.request.urlopen(request,timeout=3) as response:
                assert json.load(response) == expected
    finally:
        process.terminate()
        process.wait(timeout=5)
