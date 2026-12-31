#!/usr/bin/env python3
# A site for tests/net_test.c on this PC, with the faults real ones have: stand_in.py PORT
# Every file is /WHAT/N/NAME: N bytes, each worked out from its place, so a wrong or missing one shows.
# NAME counts the requests for that file (each test has its own). /sent/0/PATH says how many bytes of it went out,
# /opened/0/ how many connections there have been.
# /hls/K/WHO/NAME: a file of the folder in LV_FILES (a video in pieces). K up to 999: the piece numbered 3 isn't answered the first K times (WHO is any word; dead: no piece ever is, slow: each takes 4.5 s);
# from 1000 on: K - 1000 pieces are given out, and from then on that address has run out.
import os, select, shutil, socket, socketserver, ssl, subprocess, sys, tempfile, threading, time

asked, sent, going, opened, lock = {}, {}, {}, [0], threading.Lock()
looked, tls, tls_lock = {}, {}, threading.Lock()  # (the names asked for over https; its own certificate, made when first wanted)
BLOCK = bytes((i * 167 + (i >> 8) * 31 + 7) & 255 for i in range(65536))


def piece(a, b):  # (bytes a to b, b not counted in: a block's every byte shifted by which block it is)
    out = bytearray()
    while a < b:
        k, off = divmod(a, 65536)
        n = min(b - a, 65536 - off)
        out += bytes((x + k) & 255 for x in BLOCK[off:off + n])
        a += n
    return bytes(out)


def certificate():
    with tls_lock:
        if not tls:
            d = tempfile.mkdtemp()
            subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes", "-days", "2", "-subj", "/CN=stand in", "-addext",
                            "subjectAltName=IP:127.0.0.1,DNS:far.test", "-keyout", d + "/key", "-out", d + "/pem"], check=True, capture_output=True)
            tls["pem"] = open(d + "/pem", "rb").read()
            tls["ctx"] = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            tls["ctx"].load_cert_chain(d + "/pem", d + "/key")
            shutil.rmtree(d)
    return tls


def named(q):  # (a question about a name over https, RFC 8484: every .test but one is here)
    at, words = 12, []
    while q[at]:
        words.append(q[at + 1:at + 1 + q[at]].decode())
        at += 1 + q[at]
    name = ".".join(words)
    is_a, there = q[at + 1:at + 3] == b"\0\1", name != "gone.test"
    if is_a:  # (a curl with IPv6 asks for that address beside it: the same question)
        with lock:
            looked[name] = looked.get(name, 0) + 1
    out = q[:2] + (b"\x81\x80" if there else b"\x81\x83") + b"\0\1\0" + (b"\1" if there and is_a else b"\0") + b"\0\0\0\0" + q[12:at + 5]
    return out + (b"\xc0\x0c\0\1\0\1\0\0\0\x3c\0\4\x7f\0\0\1" if there and is_a else b"")


class Site(socketserver.StreamRequestHandler):
    def setup(self):
        try:
            if self.request.recv(1, socket.MSG_PEEK) == b"\x16":  # (https, on the same port)
                self.request = certificate()["ctx"].wrap_socket(self.request, server_side=True)
        except OSError:
            pass
        super().setup()

    def handle(self):
        with lock:
            opened[0] += 1
        self.deaf = False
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
        if self.deaf:  # (gone, and nobody told whoever's at the other end)
            self.rfile.read(1)
            return False
        if path.startswith("/sent/0/") or path.startswith("/opened/0/"):
            s = b"%d" % (sent.get(path[7:], 0) if path[1] == "s" else opened[0])
            self.head(200, "Content-Length: %d" % len(s))
            self.wfile.write(s)
            return True
        if path == "/dns-query":
            s = named(self.rfile.read(int(hd.get("content-length", 0))))
            self.head(200, "Content-Type: application/dns-message", "Content-Length: %d" % len(s))
            self.wfile.write(s)
            return True
        if path.startswith("/cert/0/") or path.startswith("/looked/0/"):
            s = certificate()["pem"] if path[1] == "c" else b"%d" % looked.get(path[10:], 0)
            self.head(200, "Content-Length: %d" % len(s))
            self.wfile.write(s)
            return True
        what, size, *_ = path.strip("/").split("/") + ["0"]
        n = int(size)
        with lock:
            t = asked[path] = asked.get(path, 0) + 1
        if what == "hls":
            who, name = path.strip("/").split("/")[2:4]
            part = name.endswith(".ts")
            if part and n < 1000 and name.endswith("p3.ts") and t <= n:
                self.rfile.read(1)
                return False
            if part and who == "dead":
                self.rfile.read(1)
                return False
            with lock:
                key = "/hls/" + size + "/" + who
                sent[key] = sent.get(key, 0) + (1 if part else 0)
                out = part and n >= 1000 and sent[key] > n - 1000
            f = os.path.join(os.environ.get("LV_FILES", "/nowhere"), os.path.basename(name))
            s = b"gone" if out or not os.path.isfile(f) else open(f, "rb").read()
            self.head(403 if out else 200 if s != b"gone" else 404, "Content-Length: %d" % len(s))
            for k in range(0, len(s), len(s) // 10 + 1) if part and who == "slow" else ():
                self.wfile.write(s[k:k + len(s) // 10 + 1])
                self.wfile.flush()
                time.sleep(.45)
            if not (part and who == "slow"):
                self.wfile.write(s)
            return True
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
        if what == "said":  # (what it was asked with)
            got = self.rfile.read(int(hd.get("content-length", 0))).decode("latin1")
            s = ("%s|%s|%s|%s" % (line[0].decode(), hd.get("content-type", ""), hd.get("authorization", ""), got)).encode()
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
        if what == "moves":  # (to somewhere else each time)
            self.head(302, "Location: /once/%s/%s-to%d" % (size, path.rsplit("/", 1)[1], t), "Content-Length: 5")
            self.wfile.write(b"moved")
            return True
        if what == "thinks":  # (it says nothing for 12 seconds, and then all of it)
            time.sleep(12)
        if what == "missing" or (what in ("expired", "once") and t > 1):
            self.head(404 if what == "missing" else 403, "Content-Length: 900")
            self.wfile.write(b"<html>" * 150)
            return True
        if what == "wait" and t == 1:
            self.head(429, "Content-Length: 4", "Retry-After: 2")
            self.wfile.write(b"wait")
            return True
        self.deaf = what == "deaf"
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
        ranged = rng and what not in ("whole", "nosize", "slowwhole")
        if what == "fromstart" and (a == 0 or t in (2, 3)):  # (all of it, asked for from its start; and twice, in passing, asked for a part)
            ranged = False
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
        if what == "one":  # (one at a time, and no more)
            with lock:
                many = going[path] = going.get(path, 0) + 1
            for _ in range(10):  # (the one before may just have been let go of: a site sees that within a round trip)
                if many > 1:
                    time.sleep(0.01)
                    with lock:
                        many = going[path]
            if many > 1:
                with lock:
                    going[path] -= 1
                self.head(403, "Content-Length: 3")
                self.wfile.write(b"one")
                return True
        try:
            return self.send(what, path, t, ranged, lines, a, b, n, cut, drip)
        finally:
            if what == "one":
                with lock:
                    going[path] -= 1

    def send(self, what, path, t, ranged, lines, a, b, n, cut, drip):
        self.head(206 if ranged else 200, *lines)
        end = a + (b - a) * 2 // 5 if cut else b
        slow = a + (b - a) * 2 // 5 if drip else end
        mute = a + (b - a) * 2 // 5 if what == "mute" and t == 1 else n + 1
        while a < end:
            if a >= mute:  # (nothing more, and nothing said: until it's let go of)
                self.rfile.read(1)
                return False
            m = min(end, mute, a + (65536 if a < slow else 50))
            out = piece(a, m)
            if what == "mp4" and a < 24:  # (its index after everything else: the last 100000 bytes)
                out = ((16).to_bytes(4, "big") + b"ftypisom\0\0\0\0" + (n - 100016).to_bytes(4, "big") + b"mdat")[a:] + out[24 - a:]
            self.wfile.write(out)
            with lock:
                sent[path] = sent.get(path, 0) + m - a
            a = m
            if what in ("slow", "once", "one", "mp4", "slowwhole", "fromstart"):
                time.sleep(0.02)
            if what == "one" and select.select([self.connection], [], [], 0)[0]:  # (let go of)
                return False
            elif a >= slow and drip:
                time.sleep(0.005)
        self.wfile.flush()
        return not cut and what != "nosize"


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = daemon_threads = True


Server(("127.0.0.1", int(sys.argv[1])), Site).serve_forever()
