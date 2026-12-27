#!/usr/bin/env python3
"""A stand-in for the bits of Google the Vita's Drive client uses (src/core/drive*.c), for testing it without a
Google account (tests/drive_test.c, or a debug build in Vita3K): the device sign-in, tokens, and Drive v3 (lists
in pages, one file by its id, folders, ids given out beforehand, uploads in one request or resumable ones that say
how far they are, new names and places, downloads, trash, what has changed since), all in memory. It's as strict as
Drive is: a field that wasn't asked for isn't told, an id is used once, a file has one folder.

    python3 -I tests/drive_mock.py <port> <seed folder> [<dump folder>]

The seed folder plays the PC's vault, already in Drive as "Lewd Vault" (none there: one is made up; "-": nothing is in
Drive). A debug build of the Vita app talks to it when ux0:data/LWDV00001/debug_drive.txt holds http://127.0.0.1:<port>.
/debug/... is for the test: what goes wrong (fault() below), what another device does, what Drive holds, and what it was
asked for since the last time (debug() below).
"""
import base64
import collections
import hashlib
import json
import os
import random
import re
import sys
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT = int(sys.argv[1])
SEED = sys.argv[2]
DUMP = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3][0] != "-" else None
FOLDER = "application/vnd.google-apps.folder"
PLAIN = "application/octet-stream"
PAGE = 7  # (small pages: the client must follow nextPageToken)
MINE = "0AMyDrive9PVA"  # (My Drive's own id; "root" is another name for it)
PIECE = 256 * 1024  # (what a resumable upload keeps, and takes, goes by this)

lock = threading.RLock()
files = {}  # id -> {id, name, parents, mimeType, data, md5, trashed, made}
journal = []  # (when, id): each change, in order
was = []  # (what files said before: Drive keeps that for thirty days, under "Manage versions")
told = {"at": 0, "view": {}}  # (what the lists tell: the files as they were lag ms ago)
sessions = {}  # upload_id -> {meta, existing, total, data, done}
pages = {}  # a page's token -> what's left of that list
polls = {"n": 0}
counter = [100]
faults = []  # [{on, what, n, after}]: see fault()
stats = collections.Counter()  # kind of request -> how often
going = {"now": 0, "most": 0, "ms": 0, "bytes": 0, "lag": 0, "asked": 0}
google = {"key": 1, "api": 1, "signin": 1, "tokens": 1}
reserved = set()  # (ids given out, not used yet)
abusive = {}  # (name -> why it isn't given out)
hidden = set()  # (ids that no list tells of: one page of a list may be older than the next)


def new_id():
    counter[0] += 1
    return "f%06d" % counter[0]


def changed(fid):
    journal.append((time.monotonic(), fid))


def put_file(fid, name, parent, data=None, mime=PLAIN):
    files[fid] = {"id": fid, "name": name, "parents": [MINE if parent == "root" else parent], "mimeType": mime, "data": data or b"",
                  "md5": hashlib.md5(data or b"").hexdigest(), "trashed": False, "made": len(journal)}
    changed(fid)
    return fid


def set_data(fid, data):
    was.append("%d %s" % (len(files[fid]["data"]), files[fid]["data"][:8].hex()))
    files[fid]["data"] = data
    files[fid]["md5"] = hashlib.md5(data).hexdigest()
    changed(fid)


def set_trashed(fid):  # (a folder with all that's in it)
    files[fid]["trashed"] = True
    changed(fid)
    for k, f in files.items():
        if fid in f["parents"] and not f["trashed"]:
            set_trashed(k)


def info(f):
    o = {"kind": "drive#file", "id": f["id"], "name": f["name"], "mimeType": f["mimeType"], "parents": list(f["parents"]), "trashed": f["trashed"], "made": f["made"]}
    if f["mimeType"] != FOLDER:
        o["md5Checksum"] = f["md5"]
        o["size"] = str(len(f["data"]))
    return o


def seen():  # (the files as the lists tell of them)
    until = time.monotonic() - going["lag"] / 1000
    while told["at"] < len(journal) and journal[told["at"]][0] <= until:
        fid = journal[told["at"]][1]
        told["at"] += 1
        told["view"][fid] = info(files[fid])
    return told["view"]


def make_up():
    r = random.Random(5)
    odd = [("Pictures", "Comics/An album", "Clips' own")[k % 3] + "/" + ("plain", "It's \u2665 n\u00famber")[k % 2] + " %d.jpg" % k for k in range(43)]
    sizes = {"_app/key/words.txt": 0, "Videos/a big one.mp4": 700011}
    out = {name: r.randbytes(n) for name, n in list(sizes.items()) + [(o, r.randrange(100, 200000)) for o in odd]}
    head = "id,uid,file,original_name,category,kind,nsfw,quality,added,width,height,duration,preview_id,thumb,thumbhash,stream_id,thumb_size,collection,collection_cover,tags,source\r\n"
    index, views = "\ufeff" + head, "\ufeffid,uid,views,last_viewed,appreciations,last_appreciated,seconds_viewed\r\n"
    for k in range(1, 9):
        uid, cat = "%06d" % k, ("Photos", "Clips")[k % 2]
        name = "%s_261201_i005_%s.jpg" % (uid, cat)
        thumb = base64.urlsafe_b64encode(("%s.jpg" % uid).encode()).decode().rstrip("=")
        out["%s/%s" % (cat, name)] = r.randbytes(r.randrange(2000, 60000))
        out["_app/thumbs/%s.jpg" % uid] = r.randbytes(900)
        index += "item-%s,%s,%s,\"No. %d, of the PC's\",%s,image,0,5,2026-12-01T10:00:%02dZ,800,600,,,thumbs-%s,,,300x200,,,one two,\r\n" % (uid, uid, name, k, cat, k, thumb)
        views += "item-%s,%s,%d,2026-12-02T10:00:00.000Z,0,,\r\n" % (uid, uid, k)
    out.update({"index.csv": index.encode(), "views.csv": views.encode(), "_app/state.json": b'{"nextUid":9}'})
    for name, data in out.items():
        p = os.path.join(SEED, name)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)


def seed():
    root = put_file(new_id(), "Lewd Vault", "root", mime=FOLDER)
    ids = {"": root}
    for d, dirs, names in os.walk(SEED):
        rel = os.path.relpath(d, SEED).replace(os.sep, "/")
        rel = "" if rel == "." else rel
        for n in sorted(dirs):
            ids[(rel + "/" if rel else "") + n] = put_file(new_id(), n, ids[rel], mime=FOLDER)
        for n in sorted(names):
            with open(os.path.join(d, n), "rb") as f:
                put_file(new_id(), n, ids[rel], f.read())


if SEED != "-":
    if not os.path.isdir(SEED):
        make_up()
    seed()


def root_of(name="Lewd Vault"):  # (the vault's folder: the oldest of that name)
    r = [f for f in files.values() if f["name"] == name and f["mimeType"] == FOLDER and f["parents"] == [MINE] and not f["trashed"]]
    return min(r, key=lambda f: f["made"])["id"] if r else None


def path_of(fid, root):  # (None: it isn't in there, or it, or what it's in, is in the trash)
    parts = []
    while fid != root:
        f = files.get(fid)
        if not f or f["trashed"] or len(parts) > 40:
            return None
        parts.append(f["name"])
        fid = f["parents"][0]
    return "/".join(reversed(parts))


def tree(name="Lewd Vault"):  # [(path, id)], each file in the vault
    root = root_of(name)
    return sorted((path_of(k, root), k) for k, f in files.items() if f["mimeType"] != FOLDER and path_of(k, root) is not None) if root else []


def find(path, name="Lewd Vault"):  # (a file or a folder by its path in the vault, or by its name alone wherever it is; of two the one with the smaller id)
    root = root_of(name)
    for by_path in (True, False):
        for k in sorted(files):
            f = files[k]
            if not f["trashed"] and k != root and ((root and path_of(k, root) == path) if by_path else f["name"] == path):
                return k
    return None


def folders_twice(root):  # (how many have the path of another one that counts, and still hold something)
    first, n = {}, 0
    for k in sorted(k for k, f in files.items() if f["mimeType"] == FOLDER and k != root and path_of(k, root)):
        p = path_of(k, root).lower()
        if p in first:
            n += any(f["parents"] == [k] and not f["trashed"] for f in files.values())
        first.setdefault(p, k)
    return n


def folder_for(path, name="Lewd Vault"):  # (the folder that a file with this path is in, made if there's none)
    at = root_of(name) or put_file(new_id(), name, "root", mime=FOLDER)
    for part in path.split("/")[:-1]:
        nxt = [k for k, f in files.items() if f["name"] == part and f["parents"] == [at] and f["mimeType"] == FOLDER and not f["trashed"]]
        at = nxt[0] if nxt else put_file(new_id(), part, at, mime=FOLDER)
    return at


# ---- what's asked for: q, and fields ----
WORD = re.compile(r"\s*(\(|\)|!=|=|'(?:[^'\\]|\\.)*'|[A-Za-z]+)")


def query(q):  # (a function that says whether a file is meant. Anything Drive wouldn't take: ValueError)
    words, at = [], 0
    while at < len(q.rstrip()):
        m = WORD.match(q, at)
        if not m:
            raise ValueError(q[at:])
        words.append(m.group(1))
        at = m.end()

    def text(w):
        if w[0] != "'":
            raise ValueError(w)
        return re.sub(r"\\(.)", r"\1", w[1:-1])

    def one():
        w = words.pop(0)
        if w == "(":
            e = either()
            if words.pop(0) != ")":
                raise ValueError(")")
            return e
        if w == "not":
            e = one()
            return lambda f: not e(f)
        if w[0] == "'":
            if words.pop(0) != "in" or words.pop(0) != "parents":
                raise ValueError("in parents")
            who = MINE if text(w) == "root" else text(w)
            return lambda f: who in f["parents"]
        if w not in ("name", "mimeType", "trashed"):
            raise ValueError(w)
        op, v = words.pop(0), words.pop(0)
        if op not in ("=", "!="):
            raise ValueError(op)
        if w == "trashed":
            if v not in ("true", "false"):
                raise ValueError(v)
            v = v == "true"
        else:
            v = text(v)
        return lambda f: (f[w] == v) == (op == "=")

    def both():
        e = [one()]
        while words and words[0] == "and":
            words.pop(0)
            e.append(one())
        return lambda f: all(x(f) for x in e)

    def either():
        e = [both()]
        while words and words[0] == "or":
            words.pop(0)
            e.append(both())
        return lambda f: any(x(f) for x in e)

    try:
        r = either()
    except IndexError:
        raise ValueError("cut short") from None
    if words:
        raise ValueError(" ".join(words))
    return r


def fields(s, usual):  # ("a,b(c,d)" -> {"a": None, "b": {"c": None, "d": None}})
    s = s or usual
    out, at = {}, [0]

    def level(o):
        while at[0] < len(s):
            m = re.compile(r"[A-Za-z0-9*]+").match(s, at[0])
            if not m:
                raise ValueError(s[at[0]:])
            at[0] = m.end()
            o[m.group()] = None
            if s[at[0]: at[0] + 1] == "(":
                at[0] += 1
                o[m.group()] = level({})
                if s[at[0]: at[0] + 1] != ")":
                    raise ValueError(")")
                at[0] += 1
            if s[at[0]: at[0] + 1] != ",":
                break
            at[0] += 1
        return o

    level(out)
    if at[0] != len(s):
        raise ValueError(s[at[0]:])
    return out


def only(o, want):
    if want is None:
        return o
    if isinstance(o, list):
        return [only(x, want) for x in o]
    return {k: only(v, want[k]) for k, v in o.items() if k in want}


USUAL = "kind,id,name,mimeType"


def odd(why, code=400, reason="badRequest"):
    return code, {"error": {"code": code, "message": why, "errors": [{"domain": "global", "reason": reason, "message": why}]}}


class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    disable_nagle_algorithm = True  # (an answer's head and body go out one after the other: neither waits for the other's receipt)

    lose = False
    hit = None

    def log_message(self, *a):
        if "--quiet" not in sys.argv:
            sys.stderr.write("mock: %s %s\n" % (self.command, self.path[:160]))

    def handle(self):
        try:
            super().handle()
        except (BrokenPipeError, ConnectionResetError):  # (the client let go of it)
            pass

    def handle_one_request(self):
        self.lose = False
        self.hit = None
        super().handle_one_request()

    def hang_up(self):
        self.close_connection = True
        try:
            self.connection.shutdown(2)
        except OSError:
            pass
        return True

    def fault(self, kind):
        """Whether this request, of that kind, goes wrong: 401, 429, 500, "rate" (403, too fast), "full" (403, no
        room), "no" (403, not allowed), "drop" (hung up on, nothing done) or "lost" (done, and then hung up on). Others
        go on, and aren't right: "cut" (a download's second half never comes), "broken" (a byte's another one, up or
        down), "part" (an upload keeps only part of a piece), "gone" (its session is over)."""
        with lock:
            stats[kind] += 1
            going["asked"] += 1
            hit = None
            for f in faults:
                if f["on"] in (kind, "all"):
                    if f["after"] > 0:
                        f["after"] -= 1
                    elif f["n"] > 0:
                        f["n"] -= 1
                        hit = f["what"]
                    break
        if hit is None:
            return False
        if hit in ("cut", "broken", "part", "gone"):
            self.hit = hit
            return False
        if hit == "lost":
            self.lose = True
            return False
        if hit == "drop":
            return self.hang_up()
        if hit in ("rate", "full", "no"):
            self.send(*odd("no", 403, {"rate": "userRateLimitExceeded", "full": "storageQuotaExceeded", "no": "insufficientFilePermissions"}[hit]))
        else:
            self.send(*odd("no", int(hit), "backendError"))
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

    def media(self, f, sure):  # (a file's bytes, all of them or from where it's asked)
        if self.lose:
            return self.hang_up()
        if f["name"] in abusive and not (sure and abusive[f["name"]] == "cannotDownloadAbusiveFile"):
            return self.send(*odd("It can't be downloaded.", 403, abusive[f["name"]]))
        d, a, b = f["data"], 0, None
        r = re.fullmatch(r"bytes=(\d+)-(\d*)", self.headers.get("Range") or "")
        if r:
            a, b = int(r.group(1)), int(r.group(2)) + 1 if r.group(2) else None
            if a >= len(d):
                return self.send(416, b"", {"Content-Range": "bytes */%d" % len(d)})
        part = d[a:b]
        self.send_response(206 if r else 200)
        if r:
            self.send_header("Content-Range", "bytes %d-%d/%d" % (a, a + len(part) - 1, len(d)))
        self.send_header("Content-Type", PLAIN)
        self.send_header("Content-Length", str(len(part)))
        self.end_headers()
        if self.hit == "cut":
            part = part[: len(part) // 2]
        if self.hit == "broken" and part:
            k = len(part) // 2
            part = part[:k] + bytes([part[k] ^ 1]) + part[k + 1:]
        with lock:
            going["bytes"] += len(part)
        self.wfile.write(part)
        if self.hit == "cut":
            self.wfile.flush()
            self.hang_up()

    def busy(self, on):  # (how many are on their way together; each a round trip long)
        with lock:
            going["now"] += 1 if on else -1
            going["most"] = max(going["most"], going["now"])
        if on and going["ms"]:
            time.sleep(going["ms"] / 1000)

    def one(self, how):
        self.busy(True)
        try:
            how()
        except ValueError as e:  # (Drive would say no to it: it's shown, as it's never to happen)
            sys.stderr.write("mock: %s %s: not to be made out: %s\n" % (self.command, self.path[:300], e))
            self.send(*odd(str(e)))
        finally:
            self.busy(False)

    def do_POST(self):
        if self.path.startswith("/debug/"):
            return self.debug()
        self.one(self.post)

    def do_PATCH(self):
        self.one(self.patch)

    def do_PUT(self):
        self.one(self.put)

    def do_GET(self):
        if self.path.startswith("/debug/"):
            return self.debug()
        self.one(self.get)

    def debug(self):
        global PAGE
        u = urllib.parse.urlparse(self.path)
        q = {k: v[0] for k, v in urllib.parse.parse_qs(u.query, keep_blank_values=True).items()}
        raw = self.body()
        what = u.path[7:]
        name = q.get("name", "")
        with lock:
            if what == "fault":
                faults.append({"on": q["on"], "what": q["what"], "n": int(q.get("n", "1")), "after": int(q.get("after", "0"))})
            elif what == "calm":
                faults.clear()
                going["lag"] = going["ms"] = 0
                google.update(key=1, api=1, signin=1)
                abusive.clear()
                hidden.clear()
            elif what == "slow":
                going["ms"] = int(q["ms"])
            elif what == "lag":  # (the lists tell of the files as they were that long ago)
                going["lag"] = int(q["ms"])
            elif what == "page":  # (how many files a list's page has)
                PAGE = int(q["n"])
            elif what == "google":  # (key, api, signin: 0 or 1)
                google.update({k: int(v) for k, v in q.items()})
                google["tokens"] += 1  # (the tokens given out so far are over)
            elif what == "stats":  # ("list 3\nput 20\n…", in=: the vault's folder)
                of = q.get("in", "Lewd Vault")
                paths = [p for p, _ in tree(of)]
                o = "".join("%s %d\n" % kv for kv in sorted(stats.items())) + "most %d\nbytes %d\nasked %d\n" % (going["most"], going["bytes"], going["asked"])
                o += "files %d\ntwice %d\n" % (len(paths), len(paths) - len({p.lower() for p in paths}))
                dirs = [path_of(k, root_of(of)) for k, f in files.items() if f["mimeType"] == FOLDER and root_of(of) and path_of(k, root_of(of))]
                o += "folders %d\nfolderstwice %d\nroots %d\n" % (len(dirs), folders_twice(root_of(of)) if root_of(of) else 0, len([f for f in files.values() if f["name"] == of and not f["trashed"] and f["parents"] == [MINE]]))
                stats.clear()
                going["most"] = going["bytes"] = going["asked"] = 0
                return self.send(200, o.encode(), ctype="text/plain")
            elif what == "tree":  # ("md5 size path\n", each file in the vault, or in another folder of My Drive)
                return self.send(200, "".join("%s %d %s%s\n" % (files[k]["md5"], len(files[k]["data"]), k + " in " + files[k]["parents"][0] + " " if q.get("ids") else "", p) for p, k in tree(q.get("in", "Lewd Vault"))).encode(), ctype="text/plain")
            elif what == "file":  # (a file's bytes, by its path in the vault or its name wherever it is)
                k = find(name, q.get("in", "Lewd Vault"))
                return self.send(200, files[k]["data"], ctype=PLAIN) if k else self.send(404, {})
            elif what == "was":  # ("size first8bytes\n", each version that another one has gone over)
                return self.send(200, "".join(w + "\n" for w in was).encode(), ctype="text/plain")
            elif what == "dump":
                for p, k in tree():
                    out = os.path.join(DUMP, p)
                    os.makedirs(os.path.dirname(out), exist_ok=True)
                    with open(out, "wb") as w:
                        w.write(files[k]["data"])
            # what another device does
            elif what == "set":  # (a file's bytes: another device's change)
                k = find(name)
                if not k:
                    return self.send(404, {})
                set_data(k, raw)
            elif what == "add":  # (a new file; twin=1: in another folder of the same name, beside the one there is)
                at = folder_for(name, q.get("in", "Lewd Vault"))
                if q.get("twin"):
                    at = put_file(new_id(), files[at]["name"], files[at]["parents"][0], mime=FOLDER)
                put_file(new_id(), name.split("/")[-1], at, raw)
            elif what == "folder":  # (another folder of that name in My Drive; gone=1: the youngest of those there are, and all in it)
                if q.get("gone"):
                    set_trashed([k for k, f in files.items() if f["name"] == name and f["mimeType"] == FOLDER and not f["trashed"]][-1])
                else:
                    put_file(new_id(), name, "root", mime=FOLDER)
            elif what == "touch":  # (every file whose name starts like that has changed)
                for k, f in files.items():
                    if f["name"].startswith(q["pre"]) and not f["trashed"] and f["mimeType"] != FOLDER:
                        set_data(k, f["data"] + b"!")
            elif what == "trash":
                k = find(name)
                if not k:
                    return self.send(404, {})
                set_trashed(k)
            elif what == "untrash":
                files[q["id"]]["trashed"] = False
                changed(q["id"])
            elif what == "empty":  # (all that's in the vault's folder; pre=: whose path begins like that)
                for p, k in tree(q.get("in", "Lewd Vault")):
                    if p.startswith(q.get("pre", "")):
                        set_trashed(k)
            elif what == "rename":  # (its name, and its folder if that's another; name=: the vault's own folder)
                k = find(name) if name else root_of()
                if not k:
                    return self.send(404, {})
                files[k]["name"] = q["to"].split("/")[-1]
                if "/" in q["to"]:
                    files[k]["parents"] = [folder_for(q["to"])]
                changed(k)
            elif what == "hide":  # (a file or a folder that no list tells of for now, by its id)
                hidden.add(q["id"])
            elif what == "folders":  # ("id parent name\n", each folder there is)
                return self.send(200, "".join("%s %s %s\n" % (k, f["parents"][0], f["name"]) for k, f in sorted(files.items()) if f["mimeType"] == FOLDER and not f["trashed"]).encode(), ctype="text/plain")
            elif what == "keep":  # (a file that isn't given out: Drive takes it for harmful, which can be put up with; or never=1)
                abusive[name] = "cannotDownloadFile" if q.get("never") else "cannotDownloadAbusiveFile"
            else:
                return self.send(404, {})
        self.send(200, {})

    def authed(self):
        if self.headers.get("Authorization") != "Bearer at-%d" % google["tokens"]:
            self.send(*odd("Invalid Credentials", 401, "authError"))
            return False
        if not google["api"]:
            self.send(*odd("Google Drive API has not been used in project 1 before or it is disabled.", 403, "accessNotConfigured"))
            return False
        return True

    def made(self, meta, data=None, mime=PLAIN):  # (a new file's id, or None and it's been answered)
        fid = meta.get("id") or new_id()
        if fid in files:
            self.send(*odd("A file already exists with the provided ID.", 409, "fileIdInUse"))
        elif meta.get("id") and fid not in reserved:
            self.send(*odd("The provided file ID is not usable.", 400, "invalid"))
        elif meta["parents"][0] not in ("root", MINE) and (meta["parents"][0] not in files or files[meta["parents"][0]]["mimeType"] != FOLDER):
            self.send(*odd("File not found: %s." % meta["parents"][0], 404, "notFound"))
        else:
            reserved.discard(fid)
            return put_file(fid, meta["name"], meta["parents"][0], data, meta.get("mimeType", mime))
        return None

    def kept(self, data):  # (what gets there of an upload's bytes)
        return data[:-1] + bytes([data[-1] ^ 1]) if self.hit == "broken" and data else data

    def begin(self, meta, existing):
        up = "ABPtcPp" + "%032x" % random.getrandbits(128) * 6 + "-_%d" % len(sessions)
        total = self.headers.get("X-Upload-Content-Length")
        sessions[up] = {"meta": meta, "existing": existing, "total": int(total) if total else None, "data": b"", "done": None}
        self.send(200, b"", {"Location": "http://127.0.0.1:%d/upload/drive/v3/files?uploadType=resumable&upload_id=%s" % (PORT, up)})

    def post(self):
        u = urllib.parse.urlparse(self.path)
        q = {k: v[0] for k, v in urllib.parse.parse_qs(u.query).items()}
        raw = self.body()
        kind = {"/drive/v3/files": "folder", "/upload/drive/v3/files": "start" if q.get("uploadType") == "resumable" else "put", "/token": "token"}.get(u.path)
        if kind and self.fault(kind):
            return
        with lock:
            if u.path in ("/device/code", "/token"):
                form = {k: v[0] for k, v in urllib.parse.parse_qs(raw.decode()).items()}
                if form.get("client_id") not in ("test-client", "123-standin.apps.googleusercontent.com") or not google["key"]:
                    return self.send(401, {"error": "invalid_client", "error_description": "The OAuth client was not found."})
                if u.path == "/device/code":
                    polls["n"] = 0
                    return self.send(200, {"device_code": "dev-1", "user_code": "WXYZ-ABCD", "verification_url": "https://www.google.com/device", "expires_in": 1800, "interval": 5})
                g = form.get("grant_type", "")
                now = {"access_token": "at-%d" % google["tokens"], "expires_in": 3599, "token_type": "Bearer", "scope": "https://www.googleapis.com/auth/drive.file"}
                if g.endswith("device_code"):
                    polls["n"] += 1
                    if polls["n"] < 2:
                        return self.send(428, {"error": "authorization_pending"})
                    return self.send(200, {**now, "refresh_token": "rt-1"})
                if g == "refresh_token" and form.get("refresh_token") == "rt-1" and google["signin"]:
                    return self.send(200, now)
                return self.send(400, {"error": "invalid_grant", "error_description": "Token has been expired or revoked."})
            if u.path == "/revoke":
                return self.send(200, {})
            if not self.authed():
                return
            if u.path == "/drive/v3/files":
                fid = self.made(json.loads(raw))
                return fid and self.send(200, only(info(files[fid]), fields(q.get("fields"), USUAL)))
            if u.path == "/upload/drive/v3/files" and q.get("uploadType") == "multipart":
                edge = self.headers.get("Content-Type").split("boundary=")[1].encode()
                parts = raw.split(b"--" + edge)
                if parts[0] != b"" or len(parts) != 4 or parts[3] != b"--" or len(raw) > 5 << 20:
                    return self.send(*odd("Malformed multipart body."))
                about, data = (x[2:-2].split(b"\r\n\r\n", 1) for x in parts[1:3])
                fid = self.made(json.loads(about[1]), self.kept(data[1]), data[0].decode().split(": ")[1])
                return fid and self.send(200, only(info(files[fid]), fields(q.get("fields"), USUAL)))
            if u.path == "/upload/drive/v3/files" and q.get("uploadType") == "resumable":
                meta = json.loads(raw)
                if meta.get("id") in files:
                    return self.send(*odd("A file already exists with the provided ID.", 409, "fileIdInUse"))
                return self.begin(meta, None)
        self.send(*odd("not here", 404, "notFound"))

    def patch(self):
        u = urllib.parse.urlparse(self.path)
        q = {k: v[0] for k, v in urllib.parse.parse_qs(u.query).items()}
        raw = self.body()
        up = u.path.startswith("/upload/")
        meta = {} if up else json.loads(raw)
        if self.fault("start" if q.get("uploadType") == "resumable" else "put" if up else "trash" if meta.get("trashed") else "move"):
            return
        with lock:
            if not self.authed():
                return
            fid = u.path.split("/")[-1]
            if fid not in files:
                return self.send(*odd("File not found: %s." % fid, 404, "notFound"))
            if up and q.get("uploadType") == "resumable":
                return self.begin({}, fid)
            if up:
                if len(raw) > 5 << 20:
                    return self.send(*odd("Request Too Large", 413, "uploadTooLarge"))
                set_data(fid, self.kept(raw))
            else:
                f = files[fid]
                parents = [p for p in f["parents"] if p not in q.get("removeParents", "").split(",")]
                parents += [MINE if p == "root" else p for p in q.get("addParents", "").split(",") if p and p not in parents]
                if len(parents) != 1:
                    return self.send(*odd("Increasing the number of parents is not allowed", 403, "cannotAddParent"))
                if parents[0] != MINE and (parents[0] not in files or files[parents[0]]["mimeType"] != FOLDER):
                    return self.send(*odd("File not found: %s." % parents[0], 404, "notFound"))
                f["parents"] = parents
                f["name"] = meta.get("name", f["name"])
                if meta.get("trashed"):
                    set_trashed(fid)
                else:
                    changed(fid)
            return self.send(200, only(info(files[fid]), fields(q.get("fields"), USUAL)))

    def put(self):  # (a piece of a resumable upload, or how much of it there is)
        u = urllib.parse.urlparse(self.path)
        q = {k: v[0] for k, v in urllib.parse.parse_qs(u.query).items()}
        raw = self.body()
        m = re.fullmatch(r"bytes (?:\*|(\d+)-(\d+))/(\d+)", self.headers.get("Content-Range", ""))
        if self.fault("piece" if m and m.group(1) else "far"):
            return
        with lock:
            s = sessions.get(q.get("upload_id"))
            if s and self.hit == "gone":
                del sessions[q["upload_id"]]
                s = None
            if not s or u.path != "/upload/drive/v3/files":
                return self.send(404, b"Not Found", ctype="text/plain")
            if not m or (s["total"] is not None and int(m.group(3)) != s["total"]):
                return self.send(400, b"Invalid Content-Range", ctype="text/plain")
            s["total"] = int(m.group(3))
            if s["done"] is None:
                if m.group(1):
                    a, b = int(m.group(1)), int(m.group(2)) + 1
                    if a != len(s["data"]) or b - a != len(raw) or b > s["total"] or (b != s["total"] and len(raw) % PIECE):
                        sys.stderr.write("mock: a piece out of order: %s, %d bytes of it, %d there\n" % (self.headers["Content-Range"], len(raw), len(s["data"])))
                        return self.send(400, b"out of order", ctype="text/plain")
                    s["data"] += self.kept(raw if self.hit != "part" else raw[: len(raw) // 2 // PIECE * PIECE])
                if len(s["data"]) < s["total"]:
                    return self.send(308, b"", {"Range": "bytes=0-%d" % (len(s["data"]) - 1)} if s["data"] else None)
                if s["existing"]:
                    set_data(s["existing"], s["data"])
                    s["done"] = s["existing"]
                else:
                    s["done"] = self.made(s["meta"], s["data"])
                    if not s["done"]:
                        del sessions[q["upload_id"]]
                        return None
                s["data"] = b""
            return self.send(200, only(info(files[s["done"]]), {"id": None, "md5Checksum": None}))

    def get(self):
        u = urllib.parse.urlparse(self.path)
        q = {k: v[0] for k, v in urllib.parse.parse_qs(u.query).items()}
        fid = u.path.split("/")[-1]
        kind = {"/drive/v3/files": "list", "/drive/v3/files/generateIds": "ids", "/drive/v3/changes": "changes", "/drive/v3/changes/startPageToken": "changes"}.get(u.path, "get" if "alt" in q else "about")
        if u.path.startswith("/drive/") and self.fault(kind):
            return
        with lock:
            if not self.authed():
                return
            if q.get("alt") == "media":
                f = dict(files[fid]) if fid in files else None
            elif kind == "ids":
                n = int(q.get("count", "10"))
                if not 1 <= n <= 1000:
                    return self.send(*odd("Invalid value for count"))
                ids = [new_id() for _ in range(n)]
                reserved.update(ids)
                return self.send(200, only({"kind": "drive#generatedIds", "space": "drive", "ids": ids}, fields(q.get("fields"), "kind,space,ids")))
            elif kind == "list":
                if "pageToken" in q:
                    if q["pageToken"] not in pages:
                        return self.send(*odd("Invalid Value"))
                    left = pages.pop(q["pageToken"])
                else:
                    want = query(q["q"]) if q.get("q") else lambda f: True
                    left = [f for f in seen().values() if want(f) and f["id"] not in hidden]
                    left.sort(key=lambda f: f["made"], reverse=q.get("orderBy") != "createdTime")
                n = min(PAGE, int(q.get("pageSize", "100")))
                o = {"kind": "drive#fileList", "incompleteSearch": False, "files": left[:n]}
                if len(left) > n:
                    o["nextPageToken"] = "~!!~" + "%032x" % random.getrandbits(128) * 12 + "=="
                    pages[o["nextPageToken"]] = left[n:]
                return self.send(200, only(o, fields(q.get("fields"), "kind,nextPageToken,incompleteSearch,files(%s)" % USUAL)))
            elif u.path == "/drive/v3/changes/startPageToken":
                seen()
                return self.send(200, only({"kind": "drive#startPageToken", "startPageToken": str(told["at"] + 7)}, fields(q.get("fields"), "kind,startPageToken")))
            elif u.path == "/drive/v3/changes":
                view = seen()
                at = int(q["pageToken"]) - 7
                if not 0 <= at <= told["at"]:
                    return self.send(*odd("Invalid Value"))
                n = min(PAGE, int(q.get("pageSize", "100")))
                some = journal[at: min(at + n, told["at"])]
                late = {k: i for i, (_, k) in enumerate(some)}
                o = {"kind": "drive#changeList", "changes": [{"kind": "drive#change", "changeType": "file", "removed": False, "fileId": k, "file": view[k]} for i, (_, k) in enumerate(some) if late[k] == i]}
                o["newStartPageToken" if at + n >= told["at"] else "nextPageToken"] = str(min(at + n, told["at"]) + 7)
                return self.send(200, only(o, fields(q.get("fields"), "kind,nextPageToken,newStartPageToken,changes(kind,removed,fileId,file(%s))" % USUAL)))
            elif u.path.startswith("/drive/v3/files/") and fid in files:
                return self.send(200, only(info(files[fid]), fields(q.get("fields"), USUAL)))
            else:
                return self.send(*odd("File not found: %s." % fid, 404, "notFound"))
        # (not under the lock: several at once)
        if f is None:
            return self.send(*odd("File not found: %s." % fid, 404, "notFound"))
        self.media(f, q.get("acknowledgeAbuse") == "true")


class Server(ThreadingHTTPServer):
    daemon_threads = True
    request_queue_size = 64


Server(("127.0.0.1", PORT), H).serve_forever()
