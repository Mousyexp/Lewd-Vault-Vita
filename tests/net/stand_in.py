#!/usr/bin/env python3
# A site for tests/net_test.c on this PC, with the faults real ones have: stand_in.py PORT
# Every file is /WHAT/N/NAME: N bytes, each worked out from its place, so a wrong or missing one shows.
# NAME counts the requests for that file (each test has its own). /sent/0/PATH says how many bytes of it went out.
import socketserver, sys, threading, time

asked, sent, lock = {}, {}, threading.Lock()
BLOCK = bytes((i * 167 + (i >> 8) * 31 + 7) & 255 for i in range(65536))


def piece(a, b):  # (bytes a to b, b not counted in: a block's every byte shifted by which block it is)
    out = bytearray()
    while a < b:
        k, off = divmod(a, 65536)
        n = min(b - a, 65536 - off)
        out += bytes((x + k) & 255 for x in BLOCK[off:off + n])
        a += n
    return bytes(out)


class Site(socketserver.StreamRequestHandler):
    def handle(self):
        try:
            while self.one():
                pass
        except OSError:  # (let go of part way)
            pass

    def head(self, code, *lines):
        self.wfile.write(("HTTP/1.1 %d x\r\n%s\r\n" % (code, "".join(l + "\r\n" for l in lines))).encode())

    def one(self):
        line = self.rfile.readline().split()
        if len(line) < 2:
            return False
        hd = {}
        while True:
            l = self.rfile.readline().decode("latin1").strip()
            if not l:
                break
            k, v = l.split(":", 1)
            hd[k.lower()] = v.strip()
        path = line[1].decode()
        if path.startswith("/sent/0/"):
            s = b"%d" % sent.get(path[7:], 0)
            self.head(200, "Content-Length: %d" % len(s))
            self.wfile.write(s)
            return True
        what, size, *_ = path.strip("/").split("/") + ["0"]
        n = int(size)
        with lock:
            t = asked[path] = asked.get(path, 0) + 1
        rng = hd.get("range", "")
        a, b = 0, n
        if rng.startswith("bytes="):
            x, y = rng[6:].split("-")
            a, b = int(x), min(n, int(y) + 1) if y else n
        if what == "take":  # (sent to it: a file's last n bytes, n more before them)
            got = self.rfile.read(int(hd.get("content-length", 0)))
            s = b"%d %s" % (len(got), b"right" if got == piece(1000000 - n, 1000000) else b"wrong")
            self.head(200, "Content-Length: %d" % len(s))
            self.wfile.write(s)
            return True
        if what == "page":  # (a video's page, whose cookie its file wants)
            self.head(200, "Set-Cookie: k=v1; Path=/", "Content-Length: 4")
            self.wfile.write(b"page")
            return True
        if what == "cookie" and "k=v1" not in hd.get("cookie", ""):
            self.head(403, "Content-Length: 6")
            self.wfile.write(b"cookie")
            return True
        if what == "moved":
            self.head(302, "Location: /plain/%s/%s" % (size, path.rsplit("/", 1)[1] + "-to"), "Content-Length: 5")
            self.wfile.write(b"moved")
            return True
        if what == "missing" or (what == "expired" and t > 1):
            self.head(404 if what == "missing" else 403, "Content-Length: 900")
            self.wfile.write(b"<html>" * 150)
            return True
        if what == "busy" and t in (2, 3):
            self.head(503, "Content-Length: 4", "Connection: close")
            self.wfile.write(b"busy")
            return False
        if what in ("other", "swap") and t > 1:  # (another file there by now)
            b = b if b < n else n + 1000
            n += 1000
        if a >= n > 0:
            self.head(416, "Content-Range: bytes */%d" % n, "Content-Length: 3")
            self.wfile.write(b"416")
            return True
        if what == "short" and rng:
            b = min(b, a + 300000)
        ranged = rng and what != "whole"
        if not ranged:
            a, b = 0, n
        cut = {"cut": 1 if t <= 3 else 0, "expired": 1, "busy": t == 1, "other": t == 1, "whole": t == 1, "nosize": t == 1, "cookie": t == 1, "dead": 1}.get(what, 0)
        drip = what in ("hold", "swap") and t == 1  # (two fifths, then next to nothing: until it's let go of)
        lines = ["Content-Range: bytes %d-%d/%d" % (a, b - 1, n)] if ranged else []
        if what != "nosize":
            lines.append("Content-Length: %d" % (b - a))
        else:
            lines.append("Connection: close")
        if what == "dead" and t > 1:
            return False
        self.head(206 if ranged else 200, *lines)
        end = a + (b - a) * 2 // 5 if cut else b
        slow = a + (b - a) * 2 // 5 if drip else end
        while a < end:
            m = min(end, a + (65536 if a < slow else 50))
            self.wfile.write(piece(a, m))
            with lock:
                sent[path] = sent.get(path, 0) + m - a
            a = m
            if what == "slow":
                time.sleep(0.02)
            elif a >= slow and drip:
                time.sleep(0.005)
        self.wfile.flush()
        return not cut and what != "nosize"


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = daemon_threads = True


Server(("127.0.0.1", int(sys.argv[1])), Site).serve_forever()
