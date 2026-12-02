#!/usr/bin/env python3
"""Evaluate code in a running game over nREPL, with no editor: tools/nrepl-eval.py '(+ 1 2)' [port] [ns].
Reads .nrepl-port when the port is missing or 0. ns is the namespace to evaluate in, as an editor sends it. For the tracer's live-edit check (question 4)."""
import socket, sys, pathlib

def enc(x):
    if isinstance(x, int): return b"i%de" % x
    if isinstance(x, str): x = x.encode()
    if isinstance(x, bytes): return b"%d:%s" % (len(x), x)
    if isinstance(x, list): return b"l" + b"".join(map(enc, x)) + b"e"
    if isinstance(x, dict): return b"d" + b"".join(enc(k) + enc(v) for k, v in sorted(x.items())) + b"e"
    raise TypeError(x)

def dec(b, i=0):
    c = b[i:i+1]
    if c == b"i":
        j = b.index(b"e", i); return int(b[i+1:j]), j + 1
    if c in (b"l", b"d"):
        i += 1; items = []
        while b[i:i+1] != b"e":
            v, i = dec(b, i); items.append(v)
        return (items if c == b"l" else dict(zip(items[::2], items[1::2]))), i + 1
    j = b.index(b":", i); n = int(b[i:j]); return b[j+1:j+1+n].decode(), j + 1 + n

code = sys.argv[1]
port = int(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[2] != "0" else int(pathlib.Path(".nrepl-port").read_text())
msg = {"op": "eval", "code": code, "id": "1"}
if len(sys.argv) > 3:
    msg["ns"] = sys.argv[3]
s = socket.create_connection(("127.0.0.1", port), timeout=10)
s.sendall(enc(msg))
buf = b""
while True:
    buf += s.recv(65536)
    i = 0
    try:
        while i < len(buf):
            msg, i = dec(buf, i)
            for k in ("out", "err", "value", "ex"):
                if k in msg: print(f"{k}: {msg[k]}")
            if "done" in msg.get("status", []): sys.exit(0)
        buf = b""
    except (ValueError, IndexError):
        continue
