#!/usr/bin/env python3
"""A stand-in for the Discord app's local IPC socket, for testing the
engine's Discord code (client/cl_discord.c) without Discord.

Listens on <dir>/discord-ipc-0, answers the handshake with READY, and logs
every frame it receives to <log>, one line each: "<opcode> <json>".  When the
client subscribes to ACTIVITY_JOIN_REQUEST it sends, in order: a PING, a Join
with a good secret, a Join with a secret that tries to inject a command, and
an Ask to Join request (once per run).  When the client accepts the request, it closes the
connection, so the test also covers reconnecting.

Unix only (Linux, macOS).  Usage: mock_discord.py <dir> <log>
"""
import json
import os
import socket
import struct
import sys
import threading


def frame(op, obj):
    body = json.dumps(obj).encode() if not isinstance(obj, bytes) else obj
    return struct.pack("<II", op, len(body)) + body


def dispatch(evt, data):
    return frame(1, {"cmd": "DISPATCH", "evt": evt, "data": data, "nonce": None})


def serve(conn, log, lock, state):
    buf = b""
    with conn:
        while True:
            try:
                chunk = conn.recv(65536)
            except OSError:
                return
            if not chunk:
                return
            buf += chunk
            while len(buf) >= 8:
                op, n = struct.unpack("<II", buf[:8])
                if len(buf) < 8 + n:
                    break
                body = buf[8:8 + n].decode()
                buf = buf[8 + n:]
                with lock:
                    log.write("%d %s\n" % (op, body))
                    log.flush()
                msg = json.loads(body)
                if op == 0:
                    state["handshakes"] += 1
                    if not str(msg.get("client_id", "")).isdigit():
                        conn.sendall(frame(2, {"code": 4000, "message": "Invalid Client ID"}))
                        return
                    conn.sendall(dispatch("READY", {"v": 1, "user": {"id": "1", "username": "tester"}}))
                elif op == 1:
                    cmd = msg.get("cmd")
                    conn.sendall(frame(1, {"cmd": cmd, "data": None, "evt": msg.get("evt"), "nonce": msg.get("nonce")}))
                    if cmd == "SUBSCRIBE" and msg.get("evt") == "ACTIVITY_JOIN_REQUEST" and not state["script_sent"]:
                        state["script_sent"] = True
                        conn.sendall(frame(3, {"ping": 1}))
                        conn.sendall(dispatch("ACTIVITY_JOIN", {"secret": "q2m1:198.51.100.7:27911"}))
                        conn.sendall(dispatch("ACTIVITY_JOIN", {"secret": "q2m1:1.2.3.4:27910;quit"}))
                        conn.sendall(dispatch("ACTIVITY_JOIN_REQUEST", {"user": {
                            "id": "4242", "username": "ranger", "global_name": "Ranger ★"}}))
                    elif cmd == "SEND_ACTIVITY_JOIN_INVITE":
                        conn.sendall(frame(2, {"code": 1000, "message": "test: closing"}))
                        return


def serve_quietly(conn, log, lock, state):
    try:
        serve(conn, log, lock, state)
    except OSError:
        pass  # the client went away mid-reply


def main():
    d, logpath = sys.argv[1], sys.argv[2]
    path = os.path.join(d, "discord-ipc-0")
    if os.path.exists(path):
        os.unlink(path)
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(path)
    srv.listen(4)
    log = open(logpath, "w")
    lock = threading.Lock()
    state = {"handshakes": 0, "script_sent": False}
    while True:
        conn, _ = srv.accept()
        threading.Thread(target=serve_quietly, args=(conn, log, lock, state), daemon=True).start()


if __name__ == "__main__":
    main()
