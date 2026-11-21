#!/usr/bin/env python3
"""DoIP/UDS tester + conformance checks for the ECU server.

Usage: tester.py [--host 127.0.0.1] [--port 13400] [--broadcast]
Exit code is non-zero if any check fails.
"""
import argparse
import socket
import struct
import sys

VER = 0x02
PT_VID_REQ, PT_VID_RESP = 0x0001, 0x0004
PT_ROUTE_REQ, PT_ROUTE_RESP = 0x0005, 0x0006
PT_DIAG, PT_ACK, PT_NACK = 0x8001, 0x8002, 0x8003
PT_GENERIC_NACK = 0x0000

TESTER_SA = 0x0E80
ECU_TA = 0x0001
VIN = b"TESTVIN0000000001"


def frame(ptype, payload=b""):
    return struct.pack(">BBHI", VER, VER ^ 0xFF, ptype, len(payload)) + payload


def key_for(seed):
    """Must match uds_compute_key() in core/uds.c."""
    x = (seed ^ 0xA5C3F00D) & 0xFFFFFFFF
    x = ((x << 7) | (x >> 25)) & 0xFFFFFFFF
    return (x + 0x13579BDF) & 0xFFFFFFFF


class Conn:
    def __init__(self, host, port, sa=TESTER_SA, timeout=2.0):
        self.sa = sa
        self.s = socket.create_connection((host, port), timeout=timeout)
        self.s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)

    def close(self):
        self.s.close()

    def send(self, data):
        self.s.sendall(data)

    def recv_exact(self, n):
        buf = b""
        while len(buf) < n:
            chunk = self.s.recv(n - len(buf))
            if not chunk:
                raise ConnectionError("closed by peer")
            buf += chunk
        return buf

    def recv_frame(self):
        h = self.recv_exact(8)
        _, _, ptype, plen = struct.unpack(">BBHI", h)
        return ptype, self.recv_exact(plen)

    def activate(self, sa=None, atype=0x00):
        sa = self.sa if sa is None else sa
        self.send(frame(PT_ROUTE_REQ, struct.pack(">HBI", sa, atype, 0)))
        ptype, p = self.recv_frame()
        assert ptype == PT_ROUTE_RESP, f"unexpected payload type {ptype:#06x}"
        return p[4]                                   # response code

    def exchange(self, req, ta=ECU_TA, expect_resp=True):
        """Send one UDS request. Returns ('ok', uds_resp) | ('ack', None) | ('nack', code)."""
        self.send(frame(PT_DIAG, struct.pack(">HH", self.sa, ta) + req))
        ptype, p = self.recv_frame()
        if ptype == PT_NACK:
            return "nack", p[4]
        assert ptype == PT_ACK, f"expected ack, got {ptype:#06x}"
        if not expect_resp:
            return "ack", None
        ptype, p = self.recv_frame()
        assert ptype == PT_DIAG, f"expected diag message, got {ptype:#06x}"
        return "ok", p[4:]


class Report:
    def __init__(self):
        self.passed = 0
        self.failed = 0

    def check(self, name, cond, detail=""):
        if cond:
            self.passed += 1
            print(f"  PASS  {name}")
        else:
            self.failed += 1
            print(f"  FAIL  {name}  {detail}")


def discovery(host, port, broadcast, r):
    print("[discovery]")
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    u.settimeout(2.0)
    target = "255.255.255.255" if broadcast else host
    if broadcast:
        u.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    u.sendto(frame(PT_VID_REQ), (target, port))
    data, _ = u.recvfrom(256)
    _, _, ptype, plen = struct.unpack(">BBHI", data[:8])
    p = data[8:]
    r.check("vehicle announcement received", ptype == PT_VID_RESP and plen == 33 == len(p))
    r.check("VIN matches", p[:17] == VIN, repr(p[:17]))
    r.check("logical address 0x0001", struct.unpack(">H", p[17:19])[0] == ECU_TA)
    u.close()


def main_flow(host, port, r):
    print("[routing activation]")
    c = Conn(host, port)
    kind, code = c.exchange(bytes([0x3E, 0x00]))
    r.check("diag message before activation -> NACK 0x02", (kind, code) == ("nack", 0x02), (kind, code))
    r.check("routing activation OK (0x10)", c.activate() == 0x10)

    print("[UDS basics]")
    r.check("TesterPresent", c.exchange(bytes([0x3E, 0x00])) == ("ok", bytes([0x7E, 0x00])))
    k, resp = c.exchange(bytes([0x22, 0xF1, 0x90]))
    r.check("read VIN (F190)", k == "ok" and resp == b"\x62\xF1\x90" + VIN, resp)
    k, resp = c.exchange(bytes([0x22, 0xF1, 0x90, 0xF1, 0x95]))
    r.check("read two DIDs in one request", k == "ok" and resp == b"\x62\xF1\x90" + VIN + b"\xF1\x95" + b"1.0.0", resp)
    r.check("unknown service -> NRC 0x11", c.exchange(bytes([0x99])) == ("ok", bytes([0x7F, 0x99, 0x11])))
    r.check("unknown DID -> NRC 0x31", c.exchange(bytes([0x22, 0xDE, 0xAD])) == ("ok", bytes([0x7F, 0x22, 0x31])))
    r.check("bad length 0x22 -> NRC 0x13", c.exchange(bytes([0x22, 0xF1])) == ("ok", bytes([0x7F, 0x22, 0x13])))
    r.check("wrong target address -> NACK 0x03", c.exchange(bytes([0x3E, 0x00]), ta=0x0099) == ("nack", 0x03))

    print("[session + security]")
    r.check("SecurityAccess in default session -> NRC 0x7F", c.exchange(bytes([0x27, 0x01])) == ("ok", bytes([0x7F, 0x27, 0x7F])))
    k, resp = c.exchange(bytes([0x10, 0x03]))
    r.check("extended session, P2/P2*", k == "ok" and resp == bytes([0x50, 0x03, 0x00, 0x32, 0x01, 0xF4]), resp)
    r.check("protected DID locked -> NRC 0x33", c.exchange(bytes([0x22, 0x12, 0x34])) == ("ok", bytes([0x7F, 0x22, 0x33])))
    r.check("sendKey without seed -> NRC 0x24", c.exchange(bytes([0x27, 0x02, 0, 0, 0, 0])) == ("ok", bytes([0x7F, 0x27, 0x24])))

    k, resp = c.exchange(bytes([0x27, 0x01]))
    seed = struct.unpack(">I", resp[2:6])[0] if k == "ok" and resp[:2] == b"\x67\x01" else None
    r.check("requestSeed returns 4-byte seed", seed is not None and seed != 0, resp)
    bad = struct.pack(">I", (key_for(seed) + 1) & 0xFFFFFFFF)
    r.check("wrong key -> NRC 0x35", c.exchange(bytes([0x27, 0x02]) + bad) == ("ok", bytes([0x7F, 0x27, 0x35])))
    r.check("seed is single use (retry same key -> 0x24)", c.exchange(bytes([0x27, 0x02]) + bad) == ("ok", bytes([0x7F, 0x27, 0x24])))

    k, resp = c.exchange(bytes([0x27, 0x01]))
    seed2 = struct.unpack(">I", resp[2:6])[0]
    r.check("fresh seed differs from previous", seed2 != seed)
    good = struct.pack(">I", key_for(seed2))
    r.check("correct key -> unlocked", c.exchange(bytes([0x27, 0x02]) + good) == ("ok", bytes([0x67, 0x02])))
    r.check("protected DID readable after unlock", c.exchange(bytes([0x22, 0x12, 0x34])) == ("ok", bytes([0x62, 0x12, 0x34, 0, 0, 0, 0x64])))
    k, resp = c.exchange(bytes([0x27, 0x01]))
    r.check("requestSeed when unlocked -> zero seed", resp == bytes([0x67, 0x01, 0, 0, 0, 0]), resp)
    c.exchange(bytes([0x10, 0x01]))
    r.check("session change relocks security", c.exchange(bytes([0x22, 0x12, 0x34])) == ("ok", bytes([0x7F, 0x22, 0x33])))

    print("[suppressPositiveResponse]")
    r.check("3E 80 -> ack only", c.exchange(bytes([0x3E, 0x80]), expect_resp=False) == ("ack", None))
    # if a stray response had been queued, the next exchange would read it first and fail
    r.check("stream still in sync afterwards", c.exchange(bytes([0x3E, 0x00])) == ("ok", bytes([0x7E, 0x00])))

    print("[TCP stream handling]")
    msg = frame(PT_DIAG, struct.pack(">HH", TESTER_SA, ECU_TA) + bytes([0x3E, 0x00]))
    for i in range(0, len(msg), 3):                  # 3-byte fragments
        c.send(msg[i:i + 3])
    ptype, _ = c.recv_frame()
    ptype2, p2 = c.recv_frame()
    r.check("fragmented request reassembled", (ptype, ptype2) == (PT_ACK, PT_DIAG) and p2[4:] == b"\x7E\x00")
    c.send(msg + msg)                                # two requests in one segment
    seq = [c.recv_frame()[0] for _ in range(4)]
    r.check("coalesced requests both answered", seq == [PT_ACK, PT_DIAG, PT_ACK, PT_DIAG], seq)
    c.close()


def lockout_flow(host, port, r):
    print("[security lockout]")
    c = Conn(host, port)
    c.activate()
    c.exchange(bytes([0x10, 0x03]))
    codes = []
    for _ in range(3):
        k, resp = c.exchange(bytes([0x27, 0x01]))
        seed = struct.unpack(">I", resp[2:6])[0]
        wrong = struct.pack(">I", (key_for(seed) ^ 1) & 0xFFFFFFFF)
        codes.append(c.exchange(bytes([0x27, 0x02]) + wrong)[1][2])
    r.check("3 wrong keys -> 0x35, 0x35, 0x36", codes == [0x35, 0x35, 0x36], codes)
    r.check("locked out -> requestSeed NRC 0x37", c.exchange(bytes([0x27, 0x01])) == ("ok", bytes([0x7F, 0x27, 0x37])))
    c.close()
    c = Conn(host, port)
    c.activate()
    c.exchange(bytes([0x10, 0x03]))
    k, resp = c.exchange(bytes([0x27, 0x01]))
    r.check("new connection resets lockout", k == "ok" and resp[:2] == b"\x67\x01")
    c.close()


def routing_errors(host, port, r):
    print("[routing activation errors]")
    c = Conn(host, port)
    r.check("unknown source address -> 0x00", c.activate(sa=0x0100) == 0x00)
    try:
        closed = c.s.recv(1) == b""
    except (ConnectionError, socket.timeout):
        closed = True
    r.check("connection closed after rejection", closed)
    c.close()

    c = Conn(host, port)
    r.check("unsupported activation type -> 0x06", c.activate(atype=0x55) == 0x06)
    c.close()

    c = Conn(host, port)
    c.send(b"\x01\x02\x00\x01\x00\x00\x00\x00")      # wrong version/inverse pattern
    ptype, p = c.recv_frame()
    r.check("bad header -> generic NACK 0x00", ptype == PT_GENERIC_NACK and p == b"\x00")
    c.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=13400)
    ap.add_argument("--broadcast", action="store_true", help="send discovery as UDP broadcast")
    a = ap.parse_args()

    r = Report()
    try:
        discovery(a.host, a.port, a.broadcast, r)
        main_flow(a.host, a.port, r)
        lockout_flow(a.host, a.port, r)
        routing_errors(a.host, a.port, r)
    except (AssertionError, ConnectionError, socket.timeout, OSError) as e:
        r.failed += 1
        print(f"  ERROR {type(e).__name__}: {e}")

    print(f"\n{r.passed} passed, {r.failed} failed")
    return 1 if r.failed else 0


if __name__ == "__main__":
    sys.exit(main())
