# A stand-in for the Vita's Wi-Fi Transfer server (src/screens/wifi.c), as far as the page uses it:
# the page, /hello, /bye, /vault, /file, /thumb (pair code 123456), and uploads sent whole or in pieces
# (/upload?...&up=&at=&total=, /upload-at). The first later piece of each upload is cut half-way, so
# the page's carrying on is tested. What arrived is written to <out>/done.json.
# With the page that takes a Google Drive key (tools/drive_page.html): /drive/key, /drive/state, /drive/again. Google is
# asked, gives a code, and says no the first time.
# Services' keys sent to it (/key?svc=) are written to <out>/keys.json.
# python3 stand_in.py <page.html> <port> <out dir>
import http.server, json, os, struct, sys, time, urllib.parse, zlib

PAGE, PORT, OUT = sys.argv[1], int(sys.argv[2]), sys.argv[3]


def png(r, g, b):  # a 2x2 PNG of one colour
    raw = b''.join(b'\x00' + bytes([r, g, b]) * 2 for _ in range(2))
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 2, 2, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b'')


ITEMS = [{"id": f"item-{k:06d}", "name": f"pic{k}.png", "file": f"{k:06d}.png", "category": ["Beach", "Cute"][k % 2],
          "kind": "image", "tags": "", "collection": "", "here": 1} for k in range(1, 7)]
FILES = {i["id"]: png(40 * k, 100, 200) for k, i in enumerate(ITEMS)}
parts, done, cut, said = {}, [], set(), []
sign = {"key": "", "n": 0, "at": 0}  # (n: how often it was tried, at: since when)


def signing():
    t = time.time() - sign["at"]
    if not sign["n"] or t > 3 and sign["n"] == 1:
        return {"at": "no", "say": "It wasn't allowed on the phone" if sign["n"] else ""}
    return {"at": "asking"} if t < 0.8 else {"at": "code", "code": "WXYZ-ABCD", "url": "https://www.google.com/device", "left": int(1800 - t)} if t < 3 else {"at": "in"}


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def send(self, code, typ, body):
        self.send_response(code)
        self.send_header('Content-Type', typ)
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        u = urllib.parse.urlparse(self.path)
        q = dict(urllib.parse.parse_qsl(u.query))
        if u.path == '/':
            return self.send(200, 'text/html; charset=utf-8', open(PAGE, 'rb').read())
        if u.path == '/hello':
            return self.send(200, 'application/json', json.dumps({"into": "Wi-Fi", "items": len(ITEMS), "untraceable": 0, "cats": ["Beach", "Cute"]}).encode())
        if u.path == '/upload-at':
            return self.send(200, 'text/plain', str(parts.get(q.get('up'), 0)).encode())
        if u.path in ('/vault', '/thumb', '/file', '/drive/state') and q.get('code') != '123456':
            return self.send(403, 'text/plain', b'Wrong pair code')
        if u.path == '/vault':
            return self.send(200, 'application/json', json.dumps({"items": ITEMS}).encode())
        if u.path == '/drive/state':
            return self.send(200, 'application/json', json.dumps(signing()).encode())
        if q.get('id') in FILES:
            return self.send(200, 'image/png', FILES[q['id']])
        self.send(404, 'text/plain', b'Nothing here')

    def do_POST(self):
        n = int(self.headers.get('Content-Length') or 0)
        u = urllib.parse.urlparse(self.path)
        q = dict(urllib.parse.parse_qsl(u.query))
        if u.path == '/bye':
            self.rfile.read(n)
            return self.send(200, 'text/plain', b'bye')
        if u.path == '/key':  # (a service's key, as src/screens/wifi.c takes it: which one, and what's in the box)
            said.append([q.get('svc'), self.rfile.read(n).decode()])
            with open(os.path.join(OUT, 'keys.json'), 'w') as f:
                json.dump(said, f)
            return self.send(200, 'text/plain', b'Saved')
        if u.path in ('/drive/key', '/drive/again'):
            key = self.rfile.read(n).decode()
            if q.get('code') != '123456':
                return self.send(403, 'text/plain', b'Wrong code')
            if u.path == '/drive/key' and '.apps.googleusercontent.com\n' not in key:
                return self.send(400, 'text/plain', b"There's no Client ID in it")
            sign.update(key=key if u.path == '/drive/key' else sign["key"], n=sign["n"] + 1, at=time.time())
            with open(os.path.join(OUT, 'key.txt'), 'w') as f:
                f.write(sign["key"])
            return self.send(200, 'text/plain', b'Saved')
        tok = q.get('up')
        if u.path != '/upload' or not tok:
            self.rfile.read(n)
            return self.send(404, 'text/plain', b'Nothing here')
        at, total = int(q['at']), int(q['total'])
        if at != parts.get(tok, 0):
            self.rfile.read(n)
            return self.send(409, 'text/plain', str(parts.get(tok, 0)).encode())
        if at > 0 and tok not in cut:  # (the connection cut half-way through this piece)
            cut.add(tok)
            self.rfile.read(n // 2)
            parts[tok] = at + n // 2
            self.close_connection = True
            self.connection.shutdown(2)
            return
        self.rfile.read(n)
        parts[tok] = at + n
        if parts[tok] < total:
            return self.send(200, 'text/plain', b'piece')
        done.append({k: q.get(k, '') for k in ('name', 'collection', 'category', 'tags', 'nsfw', 'quality')} | {"size": total})
        with open(os.path.join(OUT, 'done.part'), 'w') as f: # (moved into place whole: the page's test may be reading it)
            json.dump(done, f)
        os.replace(os.path.join(OUT, 'done.part'), os.path.join(OUT, 'done.json'))
        self.send(200, 'text/plain', b'ok')


http.server.ThreadingHTTPServer(('127.0.0.1', PORT), H).serve_forever()
