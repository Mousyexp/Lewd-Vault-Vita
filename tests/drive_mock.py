#!/usr/bin/env python3
"""A stand-in for the bits of Google the Vita's Drive client uses (src/core/drive.c), for testing it
without a Google account (tests/drive_test.c, or a debug build in Vita3K): the device sign-in, tokens, and
Drive v3 (list in pages, folders, ids given out beforehand, uploads in one request or resumable ones,
downloads, trash), all in memory.

    python3 -I tests/drive_mock.py <port> <seed folder> [<dump folder>]

The seed folder plays the PC's vault, already in Drive as "Lewd Vault" (none there: one is made up). A debug build of the Vita app
talks to it when ux0:data/LWDV00001/debug_drive.txt holds http://127.0.0.1:<port>. GET /debug/dump
writes what Drive holds now into the dump folder (the paths below "Lewd Vault"). GET /debug/fault makes
it go wrong as Google and the Wi-Fi do (fault() below), /debug/slow?ms= gives each answer a round trip,
/debug/stats says what it was asked for since the last time (and how many at once).
"""
import hashlib
import json
import os
import random
import sys
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT = int(sys.argv[1])
SEED = sys.argv[2]
DUMP = sys.argv[3] if len(sys.argv) > 3 else None
FOLDER = "application/vnd.google-apps.folder"
PAGE = 7  # (small pages: the client must follow nextPageToken)

lock = threading.Lock()
files = {}  # id -> {name, parents, mimeType, data, trashed}
sessions = {}  # id -> {meta, existing, total, data}
polls = {"n": 0}
counter = [100]
faults = []  # [{on, what, n, after}]: see fault()
stats = {}  # kind of request -> how often
going = {"now": 0, "most": 0, "ms": 0, "bytes": 0}
reserved = set()  # (ids given out)


def new_id():
    counter[0] += 1
    return "f%06d" % counter[0]


def make_up():
    r = random.Random(5)
    odd = [("Pictures", "Comics/An album", "Clips' own")[k % 3] + "/" + ("plain", "It's \u2665 n\u00famber")[k % 2] + " %d.jpg" % k for k in range(43)]
    sizes = {"index.csv": 5000, "views.csv": 200, "_app/key/words.txt": 0, "Videos/a big one.mp4": 700011}
    for name, n in list(sizes.items()) + [(o, r.randrange(100, 200000)) for o in odd]:
        p = os.path.join(SEED, name)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(r.randbytes(n))


def seed():
    root = new_id()
    files[root] = {"name": "Lewd Vault", "parents": ["root"], "mimeType": FOLDER, "data": b"", "trashed": False}
    ids = {"": root}
    for d, dirs, names in os.walk(SEED):
        rel = os.path.relpath(d, SEED).replace(os.sep, "/")
        rel = "" if rel == "." else rel
        for n in sorted(dirs):
            fid = new_id()
            files[fid] = {"name": n, "parents": [ids[rel]], "mimeType": FOLDER, "data": b"", "trashed": False}
            ids[(rel + "/" if rel else "") + n] = fid
        for n in sorted(names):
            with open(os.path.join(d, n), "rb") as f:
                data = f.read()
            files[new_id()] = {"name": n, "parents": [ids[rel]], "mimeType": "application/octet-stream", "data": data, "trashed": False}
    return root


if not os.path.isdir(SEED):
    make_up()
ROOT = seed()


def info(fid):
    f = files[fid]
    o = {"id": fid, "name": f["name"], "mimeType": f["mimeType"], "parents": f["parents"], "trashed": f["trashed"]}
    if f["mimeType"] != FOLDER:
        o["md5Checksum"] = hashlib.md5(f["data"]).hexdigest()
        o["size"] = str(len(f["data"]))
    return o


def path_of(fid):
    parts = []
    while fid != ROOT:
        f = files.get(fid)
        if not f:
            return None
        parts.append(f["name"])
        fid = f["parents"][0]
    return "/".join(reversed(parts))


class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    disable_nagle_algorithm = True  # (an answer's head and body go out one after the other: neither waits for the other's receipt)

    lose = False

    def log_message(self, *a):
        if "--quiet" not in sys.argv:
            sys.stderr.write("mock: %s %s\n" % (self.command, self.path[:120]))

    def handle(self):
        try:
            super().handle()
        except (BrokenPipeError, ConnectionResetError):  # (the client let go of it)
            pass

    def handle_one_request(self):
        self.lose = False
        super().handle_one_request()

    def hang_up(self):
        self.close_connection = True
        try:
            self.connection.shutdown(2)
        except OSError:
            pass
        return True

    def fault(self, kind):
        """Whether this request, of that kind, goes wrong: 401, 429, 500, "rate" (403, too fast), "full"
        (403, no room), "drop" (hung up on, nothing done) or "lost" (done, and then hung up on)."""
        with lock:
            stats[kind] = stats.get(kind, 0) + 1
            hit = None
            for f in faults:
                if f["on"] in (kind, "all"):
                    if f["after"] > 0:
                        f["after"] -= 1
                    elif f["n"] > 0:
                        f["n"] -= 1
                        hit = f["what"]
                    break
        if hit is None or hit == "cut":
            self.cut = hit == "cut"
            return False
        if hit == "lost":
            self.lose = True
            return False
        if hit == "drop":
            return self.hang_up()
        if hit in ("rate", "full"):
            why = {"rate": "userRateLimitExceeded", "full": "storageQuotaExceeded"}[hit]
            self.send(403, {"error": {"code": 403, "errors": [{"reason": why}]}})
        else:
            self.send(int(hit), {"error": {"code": int(hit)}})
        return True

    def send(self, code, body=b"", headers=None, ctype="application/json"):
        if self.lose:
            return self.hang_up()
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode()
        self.send_response(code)
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        return self.rfile.read(n) if n else b""

    def media(self, fid):  # (a file's bytes, all of them or from where it's asked)
        d, a = files[fid]["data"], 0
        r = self.headers.get("Range")
        if r:
            a = int(r.split("=")[1].split("-")[0])
            if a >= len(d):
                return self.send(416, b"")
        part = d[a:]
        self.send_response(206 if r else 200)
        if r:
            self.send_header("Content-Range", "bytes %d-%d/%d" % (a, len(d) - 1, len(d)))
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(len(part)))
        self.end_headers()
        if self.cut:
            part = part[: len(part) // 2]
        with lock:
            going["bytes"] += len(part)
        self.wfile.write(part)
        if self.cut:
            self.wfile.flush()
            self.hang_up()

    def busy(self, on):  # (how many are on their way together; each a round trip long)
        with lock:
            going["now"] += 1 if on else -1
            going["most"] = max(going["most"], going["now"])
        if on and going["ms"]:
            time.sleep(going["ms"] / 1000)

    def do_POST(self):
        self.busy(True)
        try:
            self.post()
        finally:
            self.busy(False)

    def do_PATCH(self):
        self.busy(True)
        try:
            self.patch()
        finally:
            self.busy(False)

    def do_PUT(self):
        self.busy(True)
        try:
            self.put()
        finally:
            self.busy(False)

    def do_GET(self):
        if self.path.startswith("/debug/"):
            return self.debug()
        self.busy(True)
        try:
            self.get()
        finally:
            self.busy(False)

    def debug(self):
        global PAGE
        u = urllib.parse.urlparse(self.path)
        q = {k: v[0] for k, v in urllib.parse.parse_qs(u.query).items()}
        with lock:
            if u.path == "/debug/fault":
                faults.append({"on": q["on"], "what": q["what"], "n": int(q.get("n", "1")), "after": int(q.get("after", "0"))})
                return self.send(200, {})
            if u.path == "/debug/calm":
                faults.clear()
                return self.send(200, {})
            if u.path == "/debug/slow":
                going["ms"] = int(q["ms"])
                return self.send(200, {})
            if u.path == "/debug/page":  # (how many files a list's page has)
                PAGE = int(q["n"])
                return self.send(200, {})
            if u.path == "/debug/touch":  # (every file whose name starts like that changed on another device)
                hit = [f for f in files.values() if f["name"].startswith(q["pre"]) and not f["trashed"] and f["mimeType"] != FOLDER]
                for f in hit:
                    f["data"] += b"!"
                return self.send(200, {"files": len(hit)})
            if u.path == "/debug/stats":  # ("list 3\nput 20\n…")
                o = "".join("%s %d\n" % kv for kv in sorted(stats.items())) + "most %d\nbytes %d\n" % (going["most"], going["bytes"])
                paths = [path_of(fid) for fid, f in files.items() if f["mimeType"] != FOLDER and not f["trashed"]]
                o += "files %d\ntwice %d\n" % (len(paths), len(paths) - len(set(paths)))
                stats.clear()
                going["most"] = going["bytes"] = 0
                return self.send(200, o.encode(), ctype="text/plain")
            if u.path == "/debug/empty":  # (all of the vault deleted there)
                for f in files.values():
                    f["trashed"] |= f["name"] != "Lewd Vault"
                return self.send(200, {})
            if u.path == "/debug/trash":  # (a file deleted on another device)
                for fid, f in files.items():
                    if f["name"] == q["name"] and not f["trashed"]:
                        f["trashed"] = True
                        for x in files.values():  # (a folder's with what's in it)
                            x["trashed"] |= fid in x["parents"]
                        return self.send(200, {})
                return self.send(404, {})
        self.get()

    def authed(self):
        if self.headers.get("Authorization") != "Bearer at-1":
            self.send(401, {"error": {"code": 401}})
            return False
        return True

    def post(self):
        u = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(u.query)
        raw = self.body()
        kind = {"/drive/v3/files": "folder", "/upload/drive/v3/files": "start" if q.get("uploadType") == ["resumable"] else "put"}.get(u.path)
        if kind and self.fault(kind):
            return
        with lock:
            if u.path == "/debug/set":  # (a file's bytes replaced, by its name: another device's change)
                name = q.get("name", [""])[0]
                for fid, f in files.items():
                    if f["name"] == name and not f["trashed"]:
                        f["data"] = raw
                        return self.send(200, {"id": fid})
                return self.send(404, {})
            if u.path == "/device/code":
                form = urllib.parse.parse_qs(raw.decode())
                if form.get("client_id", [""])[0] != "test-client":
                    return self.send(401, {"error": "invalid_client"})
                return self.send(200, {"device_code": "dev-1", "user_code": "WXYZ-ABCD", "verification_url": "https://www.google.com/device", "expires_in": 1800, "interval": 5})
            if u.path == "/token":
                form = urllib.parse.parse_qs(raw.decode())
                g = form.get("grant_type", [""])[0]
                if g.endswith("device_code"):
                    polls["n"] += 1
                    if polls["n"] < 2:
                        return self.send(428, {"error": "authorization_pending"})
                    return self.send(200, {"access_token": "at-1", "refresh_token": "rt-1", "expires_in": 3599})
                if g == "refresh_token" and form.get("refresh_token", [""])[0] == "rt-1":
                    return self.send(200, {"access_token": "at-1", "expires_in": 3599})
                return self.send(400, {"error": "invalid_grant"})
            if u.path == "/revoke":
                return self.send(200, {})
            if not self.authed():
                return
            if u.path == "/drive/v3/files":
                meta = json.loads(raw or b"{}")
                fid = meta.get("id") or new_id()
                if fid in files:
                    return self.send(409, {"error": {"code": 409}})
                files[fid] = {"name": meta["name"], "parents": meta.get("parents", ["root"]), "mimeType": meta.get("mimeType", "application/octet-stream"), "data": b"", "trashed": False}
                return self.send(200, {"id": fid})
            if u.path == "/upload/drive/v3/files" and q.get("uploadType") == ["multipart"]:
                edge = self.headers.get("Content-Type").split("boundary=")[1].encode()
                parts = raw.split(b"--" + edge)
                if parts[0] != b"" or len(parts) != 4 or parts[3] != b"--":
                    return self.send(400, {"error": "not multipart"})
                about, data = (x[2:-2].split(b"\r\n\r\n", 1) for x in parts[1:3])
                meta = json.loads(about[1])
                fid = meta.get("id") or new_id()
                if fid in files:
                    return self.send(409, {"error": {"code": 409}})
                if meta.get("id") and fid not in reserved:
                    return self.send(400, {"error": "an id Drive never gave out"})
                files[fid] = {"name": meta["name"], "parents": meta["parents"], "mimeType": data[0].decode().split(": ")[1], "data": data[1], "trashed": False}
                return self.send(200, {"id": fid, "md5Checksum": info(fid)["md5Checksum"]})
            if u.path == "/upload/drive/v3/files" and q.get("uploadType") == ["resumable"]:
                sid = new_id()
                sessions[sid] = {"meta": json.loads(raw or b"{}"), "existing": None, "total": int(self.headers.get("X-Upload-Content-Length")), "data": b""}
                return self.send(200, {}, {"Location": "http://127.0.0.1:%d/upload/session/%s" % (PORT, sid)})
        self.send(404, {"error": "not here"})

    def patch(self):
        u = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(u.query)
        raw = self.body()
        if self.fault("trash" if not u.path.startswith("/upload/") else "start" if q.get("uploadType") == ["resumable"] else "put"):
            return
        with lock:
            if not self.authed():
                return
            parts = u.path.split("/")
            if u.path.startswith("/upload/drive/v3/files/"):
                fid = parts[-1]
                if fid not in files:
                    return self.send(404, {})
                if q.get("uploadType") == ["media"]:
                    files[fid]["data"] = raw
                    return self.send(200, {"id": fid, "md5Checksum": info(fid)["md5Checksum"]})
                sid = new_id()
                sessions[sid] = {"meta": {}, "existing": fid, "total": int(self.headers.get("X-Upload-Content-Length")), "data": b""}
                return self.send(200, {}, {"Location": "http://127.0.0.1:%d/upload/session/%s" % (PORT, sid)})
            if u.path.startswith("/drive/v3/files/"):
                fid = parts[-1]
                if fid not in files:
                    return self.send(404, {})
                meta = json.loads(raw or b"{}")
                if meta.get("trashed"):
                    files[fid]["trashed"] = True
                return self.send(200, info(fid))
        self.send(404, {})

    def put(self):
        u = urllib.parse.urlparse(self.path)
        raw = self.body()
        if self.fault("piece"):
            return
        with lock:
            sid = u.path.split("/")[-1]
            s = sessions.get(sid)
            if not s or not u.path.startswith("/upload/session/"):
                return self.send(404, {})
            rng = self.headers.get("Content-Range", "")
            if rng != "bytes */0":
                a = int(rng.split(" ")[1].split("-")[0])
                if a != len(s["data"]):
                    return self.send(400, {"error": "out of order"})
                s["data"] += raw
            if len(s["data"]) < s["total"]:
                return self.send(308, b"", {"Range": "bytes=0-%d" % (len(s["data"]) - 1)})
            if s["existing"]:
                fid = s["existing"]
                files[fid]["data"] = s["data"]
            else:
                fid = new_id()
                m = s["meta"]
                files[fid] = {"name": m["name"], "parents": m["parents"], "mimeType": "application/octet-stream", "data": s["data"], "trashed": False}
            del sessions[sid]
            o = info(fid)
            return self.send(200, {"id": fid, "md5Checksum": o["md5Checksum"]})

    def get(self):
        u = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(u.query)
        if u.path.startswith("/drive/") and self.fault("list" if u.path == "/drive/v3/files" else "ids" if u.path.endswith("/generateIds") else "get" if "alt" in q else "about"):
            return
        if q.get("alt") == ["media"]:  # (not under the lock: several at once)
            if not self.authed():
                return
            fid = u.path.split("/")[-1]
            return self.media(fid) if fid in files else self.send(404, {})
        with lock:
            if u.path == "/debug/file":  # (a file by its name, wherever it is: the Vita's own files)
                name = q.get("name", [""])[0]
                for fid, f in files.items():
                    if f["name"] == name and not f["trashed"]:
                        return self.send(200, f["data"], ctype="application/octet-stream")
                return self.send(404, {})
            if u.path == "/debug/dump":
                n = 0
                for fid, f in files.items():
                    p = path_of(fid) if f["parents"][0] != "root" else None
                    if p is None or f["trashed"] or f["mimeType"] == FOLDER:
                        continue
                    # (a file in a trashed folder doesn't count either)
                    up, gone = f["parents"][0], False
                    while up != ROOT:
                        gone |= files[up]["trashed"]
                        up = files[up]["parents"][0]
                    if gone:
                        continue
                    out = os.path.join(DUMP, p)
                    os.makedirs(os.path.dirname(out), exist_ok=True)
                    with open(out, "wb") as w:
                        w.write(f["data"])
                    n += 1
                return self.send(200, {"files": n})
            if not self.authed():
                return
            if u.path == "/drive/v3/files/generateIds":
                ids = [new_id() for _ in range(int(q.get("count", ["10"])[0]))]
                reserved.update(ids)
                return self.send(200, {"ids": ids})
            if u.path == "/drive/v3/files":
                query = q.get("q", [""])[0]
                live = [fid for fid, f in files.items() if not f["trashed"]]
                if "name = '" in query:
                    name = query.split("name = '")[1].split("' and")[0].replace("\\'", "'")
                    if "' in parents" in query:  # (a file or folder by its name in a folder: the Vita's own files)
                        parent = query.split("' in parents")[0].rsplit("'", 1)[1]
                        hits = [fid for fid in live if files[fid]["name"] == name and files[fid]["parents"] == [parent]]
                        return self.send(200, {"files": [{"id": h} for h in hits]})
                    hits = [fid for fid in live if files[fid]["name"] == name and files[fid]["mimeType"] == FOLDER and files[fid]["parents"] == ["root"]]
                    return self.send(200, {"files": [{"id": h} for h in hits]})
                start = int(q.get("pageToken", ["0"])[0])
                page = live[start:start + PAGE]
                o = {"files": [info(fid) for fid in page]}
                if start + PAGE < len(live):
                    o["nextPageToken"] = str(start + PAGE)
                return self.send(200, o)
            if u.path.startswith("/drive/v3/files/"):
                fid = u.path.split("/")[-1]
                if fid not in files:
                    return self.send(404, {"error": {"code": 404}})
                return self.send(200, info(fid))
        self.send(404, {})


ThreadingHTTPServer(("127.0.0.1", PORT), H).serve_forever()
