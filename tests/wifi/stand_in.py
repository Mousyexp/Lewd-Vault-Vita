# A stand-in for the Vita's Wi-Fi Transfer server (src/screens/wifi.c), as far as the page uses it:
# the page, /hello, /bye, /vault, /file, /thumb (pair code 123456), and uploads sent whole or in pieces
# (/upload?...&up=&at=&total=, /upload-at). The first later piece of each upload is cut half-way, so
# the page's carrying on is tested. What arrived is written to <out>/done.json.
# python3 stand_in.py <page.html> <port> <out dir>
import http.server, json, os, struct, sys, urllib.parse, zlib

PAGE, PORT, OUT = sys.argv[1], int(sys.argv[2]), sys.argv[3]


def png(r, g, b):  # a 2x2 PNG of one colour
    raw = b''.join(b'\x00' + bytes([r, g, b]) * 2 for _ in range(2))
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 2, 2, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b'')


ITEMS = [{"id": f"item-{k:06d}", "name": f"pic{k}.png", "file": f"{k:06d}.png", "category": ["Beach", "Cute"][k % 2],
          "kind": "image", "tags": "", "collection": "", "here": 1} for k in range(1, 7)]
FILES = {i["id"]: png(40 * k, 100, 200) for k, i in enumerate(ITEMS)}
parts, done, cut = {}, [], set()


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
        if u.path in ('/vault', '/thumb', '/file') and q.get('code') != '123456':
            return self.send(403, 'text/plain', b'Wrong pair code')
        if u.path == '/vault':
            return self.send(200, 'application/json', json.dumps({"items": ITEMS}).encode())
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
