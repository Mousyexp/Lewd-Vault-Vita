// Wi-Fi transfer: files from a phone or a PC straight into the vault, over the local network. While
// the screen is open the Vita serves a small page at http://<its address>:8080 (a QR code takes a phone
// there); the page sends each file chosen (or dropped on it) as the body of a POST, the Vita writes it
// to the card, makes a card-sized thumbnail for a picture, and adds it to the vault as a Browser save
// is added (its row appended; encrypted in an Untraceable vault).
// The Lewd Vault desktop app pairs with the code shown on the screen (new each time it opens): with
// it, GET /vault lists the items, GET /file and /thumb send one's file and thumbnail (decrypted), and
// an upload may carry its details (category, levels, tags, collection, when it was added). The page
// takes the same code to show the vault's items and download them. Without the code nothing of the
// vault can be read; ten wrong codes and none is taken until the screen opens again. While a browser
// has the page open (it asks every 2.5 s, and says goodbye when it's left) the screen says what's
// connected.
// Google Drive's key comes the same way (drive_ui.c): then the server has only that page (wf_drive), and
// tells nothing of the vault. Compiled inside main.c.
#include <arpa/inet.h>
#include <ctype.h>
#include <unistd.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <psp2/net/netctl.h>

#define WF_PORT 8080
#define WF_TMP DATA "/incoming.part"
enum { WF_ALL, WF_KEY, WF_NEAR }; // (what it's there for: the transfer; Google Drive's key; another Vita that sends: screens/near.c)
static int wf_for;
static volatile int wf_run;
static int wf_started;
static volatile int wf_ended; // (its thread has nothing left to do: joining it waits for nothing)
static pthread_t wf_thread;
static char wf_ip[32];
// (words one thread leaves for another, whole: what came last for the screen, the screen's code for the connections)
static pthread_mutex_t wf_wmx = PTHREAD_MUTEX_INITIALIZER;
static void wf_words(char *to, size_t cap, const char *from) { pthread_mutex_lock(&wf_wmx); snprintf(to, cap, "%s", from); pthread_mutex_unlock(&wf_wmx); }
static volatile int wf_got, wf_failed, wf_busy;
static volatile int64_t wf_bytes, wf_total; // (the file coming now)
typedef struct { LvNew nw; LvAdded added; char *words; int reads; } WfDone; // (words: what nw's point to)
static WfDone wf_done[8];
static volatile int nwf_done;
static pthread_mutex_t wfmx = PTHREAD_MUTEX_INITIALIZER;
static char wf_key[CV_N + 2][2048]; // (conversion keys pasted on the page, for the drawing thread)
static char wf_code[8]; // (the pairing code shown while the screen is open)
static volatile int wf_bad, wf_paired_n;
static volatile int wf_key_set[CV_N + 2]; // (the last two: Debrid's, The Movie Database's)

// (another Vita's files: asked, answered and counted in screens/near.c)
static void near_answer(int c, const char *method, const char *path, long long len, const char *body, size_t body_n);
static int near_socket(int direct), near_direct(void);
static void near_address(struct sockaddr_in *a, uint32_t ip, int direct);
static int near_said(char *out, size_t cap);
static uint8_t *near_thumb(const char *query, size_t *n);
static void near_came(long long bytes, int how), near_code(char code[8]);

static volatile int wf_drive_key; // (Drive's key has come and is kept: the drawing thread signs in with it)

#include "wifi_page.h" // (the pages a phone or PC opens: tools/wifi_page.html, tools/drive_page.html)
// (who has the page open: its last call, and what it is, from its browser's User-Agent)
static volatile uint64_t wf_peer_at;
static char wf_peer[32];


// Connections are served side by side, each on its own thread: the page's calls and thumbnails go on while a
// big file comes in. At most WF_CONNS at once; more wait to be accepted.
// (keep: it takes another question after this one's answer: a page of thumbnails comes over a few connections,
//  not over one each. Only when all of what was asked has been read, or they'd run together. stays: the other
//  end is one for that, a browser)
enum { WF_CONNS = 4 };
static struct { volatile int c; int keep, stays; } wf_conn[WF_CONNS] = {{-1, 0, 0}, {-1, 0, 0}, {-1, 0, 0}, {-1, 0, 0}};
static int wf_place(int c) { int k = 0; while (k < WF_CONNS - 1 && wf_conn[k].c != c) k++; return k; } // (where that socket is served)
static void wf_keep(int c, int on) { wf_conn[wf_place(c)].keep = on; }
static int wf_send(int c, const char *b, size_t n) { // (all of it: 1, or 0: the other end is gone)
  while (n) { int s = send(c, b, n > 65536 ? 65536 : n, 0); if (s <= 0) { wf_keep(c, 0); return 0; } b += s; n -= (size_t)s; }
  return 1;
}
static int wf_head(int c, char *h, size_t cap, int code, const char *type, uint64_t n) {
  return snprintf(h, cap, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %llu\r\nConnection: %s\r\nCache-Control: no-store\r\n\r\n",
                  code, code == 200 ? "OK" : code == 404 ? "Not Found" : "Error", type, (unsigned long long)n, wf_conn[wf_place(c)].keep ? "keep-alive" : "close");
}
static void wf_reply(int c, int code, const char *type, const char *body, size_t n) {
  char h[256];
  int hn = wf_head(c, h, sizeof h, code, type, n);
  // (a short one in one go with its head: one packet, not two)
  char *both = n <= 48 * 1024 ? malloc((size_t)hn + n) : NULL;
  if (both) { memcpy(both, h, (size_t)hn); memcpy(both + hn, body, n); wf_send(c, both, (size_t)hn + n); free(both); return; }
  if (wf_send(c, h, (size_t)hn)) wf_send(c, body, n);
}
static void wf_text(int c, int code, const char *m) { wf_reply(c, code, "text/plain; charset=utf-8", m, strlen(m)); }
static int wf_hex(char x) { return x >= '0' && x <= '9' ? x - '0' : x >= 'a' && x <= 'f' ? x - 'a' + 10 : x >= 'A' && x <= 'F' ? x - 'A' + 10 : -1; }
// a name from the address, %-decoded, with no folders in it
static void wf_name(const char *q, char *out, size_t cap) {
  size_t o = 0;
  for (const char *p = q; *p && *p != '&' && *p != ' ' && o + 1 < cap; p++) {
    char ch = *p;
    if (ch == '%' && wf_hex(p[1]) >= 0 && wf_hex(p[2]) >= 0) { ch = (char)(wf_hex(p[1]) * 16 + wf_hex(p[2])); p += 2; }
    else if (ch == '+') ch = ' ';
    if (ch == '/' || ch == '\\' || ch == ':' || (unsigned char)ch < 32) ch = '_';
    out[o++] = ch;
  }
  out[o] = 0;
  if (!out[0] || !strcmp(out, ".") || !strcmp(out, "..")) snprintf(out, cap, "upload");
}
// a query field's value (%-decoded, as it is: may hold '/'), "" when it isn't there
static void wf_field(const char *path, const char *key, char *out, size_t cap) {
  out[0] = 0;
  const char *q = strchr(path, '?');
  size_t k = strlen(key);
  for (const char *p = q; p && *p; p = strchr(p + 1, '&')) {
    const char *f = p + 1;
    if (strncmp(f, key, k) || f[k] != '=') continue;
    size_t o = 0;
    for (const char *v = f + k + 1; *v && *v != '&' && o + 1 < cap; v++) {
      char ch = *v;
      if (ch == '%' && wf_hex(v[1]) >= 0 && wf_hex(v[2]) >= 0) { ch = (char)(wf_hex(v[1]) * 16 + wf_hex(v[2])); v += 2; }
      else if (ch == '+') ch = ' ';
      if ((unsigned char)ch < 32) ch = ' ';
      out[o++] = ch;
    }
    out[o] = 0;
    return;
  }
}
// 1: the request carries the code on the screen
static int wf_paired(const char *path) {
  char code[16], mine[sizeof wf_code];
  wf_field(path, "code", code, sizeof code);
  wf_words(mine, sizeof mine, wf_code);
  if (wf_bad >= 10 || !mine[0] || strcmp(code, mine)) { if (wf_bad < 10) wf_bad++; return 0; }
  return 1;
}
typedef struct { char *s; size_t n, cap; int bad; } WfBuf; // (bad: there was no memory for all of it)
static void wf_bput(WfBuf *b, const char *s, size_t n) {
  if (b->bad) return;
  if (b->n + n + 1 > b->cap) {
    size_t cap = b->cap ? b->cap * 2 : 4096;
    while (cap < b->n + n + 1) cap *= 2;
    char *x = realloc(b->s, cap);
    if (!x) { b->bad = 1; return; }
    b->s = x; b->cap = cap;
  }
  memcpy(b->s + b->n, s, n);
  b->n += n;
  b->s[b->n] = 0;
}
static void wf_bstr(WfBuf *b, const char *s) { wf_bput(b, s, strlen(s)); }
static void wf_json(WfBuf *b, const char *s) {
  wf_bput(b, "\"", 1);
  for (const unsigned char *p = (const unsigned char *)(s ? s : ""), *q = p;; q++) {
    if (*q >= 32 && *q < 0x80 && *q != '"' && *q != '\\') continue;
    const int u = *q >= 0x80 ? lv_utf8((const char *)q) : 0;
    if (u) { q += u - 1; continue; }
    if (q > p) wf_bput(b, (const char *)p, (size_t)(q - p)); // (as it is up to here, in one go)
    if (!*q) break;
    if (*q >= 0x80) { p = q + 1; continue; } // (half a letter: whoever reads this would refuse all of it)
    char t[8];
    if (*q >= 32) snprintf(t, sizeof t, "\\%c", *q);
    else if (*q == '\n' || *q == '\r' || *q == '\t') snprintf(t, sizeof t, "\\%c", *q == '\n' ? 'n' : *q == '\r' ? 'r' : 't');
    else snprintf(t, sizeof t, "\\u%04x", *q);
    wf_bstr(b, t);
    p = q + 1;
  }
  wf_bput(b, "\"", 1);
}
// (all of it, or that there was no memory for it; gone after)
static void wf_reply_json(int c, WfBuf *b) {
  if (b->bad || !b->s) wf_text(c, 500, "The Vita is out of memory");
  else wf_reply(c, 200, "application/json; charset=utf-8", b->s, b->n);
  free(b->s);
  memset(b, 0, sizeof *b);
}
// GET /vault: the items and their details, for the desktop app to see what it hasn't
static void wf_list(int c) {
  if (!loaded_vault) { wf_text(c, 409, "No vault is open on the Vita"); return; }
  WfBuf b = {0};
  for (Walk w = {.by = 32}; walk(&w);) {
   if (w.anew) { b.n = 0; wf_bstr(&b, "{\"items\":["); }
   for (int i = w.from; i < w.to; i++) {
    LvItem *it = &vault.items[i];
    if (i) wf_bstr(&b, ",");
    char num[96];
    wf_bstr(&b, "{\"id\":"); wf_json(&b, it->id);
    wf_bstr(&b, ",\"uid\":"); wf_json(&b, it->uid);
    wf_bstr(&b, ",\"name\":"); wf_json(&b, it->name);
    wf_bstr(&b, ",\"file\":"); wf_json(&b, it->file);
    wf_bstr(&b, ",\"category\":"); wf_json(&b, it->category);
    wf_bstr(&b, ",\"kind\":"); wf_json(&b, it->kind);
    wf_bstr(&b, ",\"added\":"); wf_json(&b, it->added);
    wf_bstr(&b, ",\"collection\":"); wf_json(&b, it->collection);
    wf_bstr(&b, ",\"tags\":"); wf_json(&b, it->tags);
    wf_bstr(&b, ",\"source\":"); wf_json(&b, it->source);
    snprintf(num, sizeof num, ",\"nsfw\":%d,\"quality\":%d,\"width\":%d,\"height\":%d,\"duration\":%.3f,\"here\":%d}",
             it->nsfw, it->quality, it->width, it->height, it->duration, it->path ? 1 : 0);
    wf_bstr(&b, num);
   }
  }
  wf_bstr(&b, "]}");
  wf_reply_json(c, &b);
}
// GET /file?id= (its bytes, decrypted, sent piece by piece) and /thumb?id=
static void wf_send_item(int c, const char *path, int thumb) {
  char id[128];
  wf_field(path, "id", id, sizeof id);
  if (!loaded_vault) { wf_text(c, 409, "No vault is open on the Vita"); return; }
  char p[1100] = "";
  uint8_t key[32];
  int has_key = 0;
  uint8_t *tb = NULL;
  size_t tn = 0;
  LvThumbAt th = {0};
  pthread_mutex_lock(&vmx);
  static LvIds ids; // (vmx held)
  const int i = lv_ids_find(&ids, &vault, id);
  if (i >= 0) {
    LvItem *it = &vault.items[i];
    if (thumb) th.path[0] = 0, lv_thumb_at(&vault, it, &th);
    else if (it->path) snprintf(p, sizeof p, "%s", it->path);
  }
  if (vault.has_key) { memcpy(key, vault.key, 32); has_key = 1; }
  pthread_mutex_unlock(&vmx);
  if (thumb) {
    if (th.path[0]) tb = lv_thumb_read(&th, has_key ? key : NULL, &tn);
    if (tb) wf_reply(c, 200, "application/octet-stream", (const char *)tb, tn); else wf_text(c, 404, "No thumbnail");
    free(tb);
    memset(key, 0, sizeof key);
    return;
  }
  LvFile lf; // (read in big pieces: straight from the file)
  if (!p[0] || lv_open_direct(&lf, p, has_key ? key : NULL) != 0) { memset(key, 0, sizeof key); wf_text(c, 404, "No such item"); return; }
  memset(key, 0, sizeof key);
  const size_t PIECE = 128 * 1024;
  char *buf = malloc(PIECE);
  if (!buf) { lv_close(&lf); wf_text(c, 500, "The Vita is out of memory"); return; }
  char h[256];
  int hn = wf_head(c, h, sizeof h, 200, "application/octet-stream", lf.len);
  int ok = wf_send(c, h, (size_t)hn);
  __sync_fetch_and_add(&wf_busy, 1);
  wf_total = (int64_t)lf.len;
  wf_bytes = 0;
  uint64_t at = 0;
  while (ok && at < lf.len && wf_run) {
    size_t n = lv_read_at(&lf, at, buf, lf.len - at > PIECE ? PIECE : (size_t)(lf.len - at));
    if (!n) break;
    ok = wf_send(c, buf, n);
    at += n;
    wf_bytes = (int64_t)at;
  }
  if (at < lf.len) wf_keep(c, 0); // (cut short: the other end must see it end here)
  __sync_fetch_and_sub(&wf_busy, 1);
  free(buf);
  lv_close(&lf);
  wf_paired_n++;
}
static const char *wf_kind(const char *name) {
  const char *d = strrchr(name, '.');
  if (!d) return NULL;
  if (!strcasecmp(d, ".jpg") || !strcasecmp(d, ".jpeg") || !strcasecmp(d, ".png") || !strcasecmp(d, ".webp")) return "image";
  if (!strcasecmp(d, ".gif")) return "gif";
  if (!strcasecmp(d, ".mp4") || !strcasecmp(d, ".m4v") || !strcasecmp(d, ".mov") || !strcasecmp(d, ".webm") || !strcasecmp(d, ".mkv")) return "video";
  return NULL;
}

// (one upload at a time onto the card: the page's other calls and downloads go on meanwhile)
static pthread_mutex_t wf_upmx = PTHREAD_MUTEX_INITIALIZER;
// (a piece-by-piece upload's file, by the token the page gave it: letters and digits only)
static int wf_part_path(const char *query, char *out, size_t cap) {
  char tok[40];
  wf_field(query, "up", tok, sizeof tok);
  if (!tok[0] || strlen(tok) > 32) return 0;
  for (const char *p = tok; *p; p++) if (!isalnum((unsigned char)*p)) return 0;
  snprintf(out, cap, DATA "/incoming-%s.part", tok);
  return 1;
}
static long long wf_file_size(const char *p) {
  SceIoStat st;
  return sceIoGetstat(p, &st) < 0 ? -1 : (long long)st.st_size;
}
// the body (len bytes, the first already_n of them read with the head) onto the end of f
static int wf_take_body(int c, FILE *f, long long len, const char *already, size_t already_n, long long base) {
  long long got = 0;
  if (already_n) { size_t k = already_n > (size_t)len ? (size_t)len : already_n; if (fwrite(already, 1, k, f) != k) return 0; got = (long long)k; }
  char *buf = malloc(65536);
  if (!buf) return 0;
  int ok = 1;
  while (got < len && wf_run) {
    int r = recv(c, buf, len - got > 65536 ? 65536 : (int)(len - got), 0);
    if (r <= 0) { ok = 0; break; }
    if (fwrite(buf, 1, (size_t)r, f) != (size_t)r) { ok = 0; break; }
    got += r;
    wf_bytes = base + got;
  }
  free(buf);
  return ok && got == len;
}
// (a body not wanted: read and dropped, so the connection stays in step)
static void wf_drop_body(int c, long long left) {
  char sink[4096];
  while (left > 0 && wf_run) { int rr = recv(c, sink, left > (long long)sizeof sink ? (int)sizeof sink : (int)left, 0); if (rr <= 0) break; left -= rr; }
}
// One file in: the body onto the card, then into the vault. Whole in one POST, or in pieces
// (up=<token>&at=<where this piece starts>&total=<the file's size>): a cut connection loses only the
// piece it was sending, and GET /upload-at?up= says how much is here to carry on from.
typedef struct { char *cat, *tags, *col, *added, *src, *orig; } WfTold; // (what came with it, as long as it is)
static void wf_upload_locked(int c, const char *query, long long len, const char *already, size_t already_n, const WfTold *m);
static void wf_upload(int c, const char *query, long long len, const char *already, size_t already_n) {
  static const char *const K[6] = {"category", "tags", "collection", "added", "source", "orig"};
  WfTold m;
  char **const to[6] = {&m.cat, &m.tags, &m.col, &m.added, &m.src, &m.orig};
  const size_t cap = strlen(query) + 8;
  char *words = malloc(cap), *d = words;
  if (!words) { wf_drop_body(c, len - (long long)already_n); wf_text(c, 500, "The Vita is out of memory"); return; }
  for (int k = 0; k < 6; k++) { *to[k] = d; wf_field(query, K[k], d, cap - (size_t)(d - words)); d += strlen(d) + 1; } // (never longer than they are in the address)
  pthread_mutex_lock(&wf_upmx);
  __sync_fetch_and_add(&wf_busy, 1);
  wf_upload_locked(c, query, len, already, already_n, &m);
  __sync_fetch_and_sub(&wf_busy, 1);
  pthread_mutex_unlock(&wf_upmx);
  free(words);
}
static void wf_upload_locked(int c, const char *query, long long len, const char *already, size_t already_n, const WfTold *m) {
  char name[1100];
  const char *nq = strstr(query, "name=");
  wf_name(nq ? nq + 5 : "upload", name, sizeof name);
  const char *kind = wf_kind(name);
  if (!kind) { wf_drop_body(c, len - (long long)already_n); wf_text(c, 415, "Not a picture or video the vault takes"); return; }
  if (len < 0 || len > 4000LL * 1024 * 1024) { wf_text(c, 411, "No size given"); return; }
  if (!loaded_vault) { wf_drop_body(c, len - (long long)already_n); wf_text(c, 409, "No vault is open on the Vita"); return; }
  // pieces: where this one goes, and whether it's the last
  char part[200], fv[32];
  int pieces = wf_part_path(query, part, sizeof part);
  long long at = 0, total = len;
  if (pieces) {
    wf_field(query, "at", fv, sizeof fv); at = atoll(fv);
    wf_field(query, "total", fv, sizeof fv); total = atoll(fv);
    if (total <= 0 || total > 4000LL * 1024 * 1024 || at < 0 || at + len > total) { wf_drop_body(c, len - (long long)already_n); wf_text(c, 400, "The pieces don't add up"); return; }
  } else if (len <= 0) { wf_text(c, 411, "No size given"); return; }
  // (details: from the paired desktop app, or typed on the page; the code isn't needed for those, as
  //  anyone on the Wi-Fi can send a file. One already here, by when it was added and its name, isn't
  //  taken twice: only the paired app sends "added")
  char m_n[8], m_q[8], m_d[32];
  int paired = strstr(query, "code=") && wf_paired(query);
  if (strstr(query, "code=") && !paired) { wf_drop_body(c, len - (long long)already_n); wf_text(c, 403, "Wrong pair code"); return; }
  wf_field(query, "nsfw", m_n, sizeof m_n);
  wf_field(query, "quality", m_q, sizeof m_q);
  wf_field(query, "duration", m_d, sizeof m_d);
  if (!paired) m->added[0] = m->src[0] = m->orig[0] = m_d[0] = 0;
  for (char *p = m->cat; *p; p++) if (*p == '/' || *p == '\\' || *p == ':' || (unsigned char)*p < 32) *p = '_'; // (a category is a folder)
  if (strlen(m->cat) > 190) { m->cat[190] = 0; lv_utf8_whole(m->cat); }
  if (paired && m->added[0] && at == 0) {
    int have = 0;
    const int64_t when = lv_time_key(m->added, 14); // (its time as a number first: that's the hot record's)
    pthread_mutex_lock(&vmx);
    for (int i = 0; i < vault.n && !have; i++) have = vault.hot[i].added == when && !strcmp(vault.items[i].added, m->added) && !strcmp(vault.items[i].name, m->orig[0] ? m->orig : name);
    pthread_mutex_unlock(&vmx);
    if (have) { wf_drop_body(c, len - (long long)already_n); if (pieces) remove(part); near_came(total, 0); wf_text(c, 200, "already there"); return; }
  }
  const char *tmp = pieces ? part : WF_TMP;
  if (at == 0) {
    char root[sizeof vault.root];
    pthread_mutex_lock(&vmx);
    memcpy(root, vault.root, sizeof root);
    const int twice = vault.untraceable; // (an encrypted copy of it is made)
    pthread_mutex_unlock(&vmx);
    long long room = free_room(root), need = total * (twice ? 2 : 1) + 16 * 1024 * 1024;
    if (room >= 0 && room < need) { wf_drop_body(c, len - (long long)already_n); wf_text(c, 507, "Not enough room on the memory card"); return; }
  } else if (wf_file_size(tmp) != at) { // (a piece out of step: the page asks where to carry on from)
    wf_drop_body(c, len - (long long)already_n);
    char here[48];
    snprintf(here, sizeof here, "%lld", wf_file_size(tmp) < 0 ? 0 : wf_file_size(tmp));
    wf_text(c, 409, here);
    return;
  }
  FILE *f = fopen(tmp, at == 0 ? "wb" : "ab");
  if (!f) { wf_drop_body(c, len - (long long)already_n); wf_text(c, 500, "The card can't be written"); return; }
  wf_total = total;
  wf_bytes = at;
  wf_words(wf_last, sizeof wf_last, name);
  char *vb = malloc(256 * 1024); // (onto the card in big pieces, not as it comes off the Wi-Fi, a kilobyte or two at a time)
  if (vb) setvbuf(f, vb, _IOFBF, 256 * 1024);
  int ok = wf_take_body(c, f, len, already, already_n, at);
  if (fclose(f) != 0) ok = 0;
  free(vb);
  wf_keep(c, ok && wf_conn[wf_place(c)].stays); // (all of the body's been read: another may follow)
  if (!ok) {
    if (!pieces) { remove(tmp); wf_failed++; }
    if (wf_run) wf_text(c, 500, "The file didn't all arrive");
    return;
  }
  if (at + len < total) { wf_text(c, 200, "piece"); return; } // (more to come)
  len = total;
  // a picture: its size and a card-sized thumbnail (as the Browser's saves have)
  WfDone d;
  memset(&d, 0, sizeof d);
  uint8_t *thumb = NULL;
  size_t tn = 0;
  int w = 0, h = 0, tw = 0, th = 0;
  if (paired) { char wv[16]; wf_field(query, "w", wv, sizeof wv); w = atoi(wv); wf_field(query, "h", wv, sizeof wv); h = atoi(wv); if (w < 0 || h < 0 || w > 65535 || h > 65535) w = h = 0; }
  if (wf_for == WF_NEAR && (thumb = near_thumb(query, &tn)) && !lv_image_size(thumb, tn, &tw, &th)) { free(thumb); thumb = NULL; tn = 0; tw = th = 0; } // (the other Vita's, as it has it)
  if (thumb && w && h) {}
  else if (!strcmp(kind, "image") && len < 48LL * 1024 * 1024) {
    size_t n = 0;
    uint8_t *b = lv_read_all(tmp, NULL, &n);
    if (b) {
      lv_image_size(b, n, &w, &h);
      if (!thumb) thumb = saved_thumb(b, n, &tn, &tw, &th);
      free(b);
    }
  }
  char when[40];
  if (!m->added[0]) now_iso(when, sizeof when);
  const char *ext = strrchr(name, '.') + 1;
  char e2[8];
  snprintf(e2, sizeof e2, "%s", ext);
  for (char *p = e2; *p; p++) *p = (char)tolower((unsigned char)*p);
  if (!strcmp(e2, "jpeg")) snprintf(e2, sizeof e2, "jpg");
  int nsfw = m_n[0] ? atoi(m_n) : 0, q = m_q[0] ? atoi(m_q) : 0;
  if (q > 3) q = 3; // (one to three stars, as on the PC)
  nsfw = nsfw < 0 ? 0 : nsfw > 10 ? 10 : nsfw;
  q = q < 0 ? 0 : q > 3 ? 3 : q;
  LvNew nw = {.name = m->orig[0] ? m->orig : name, .category = m->cat[0] ? m->cat : cfg.save_cat[0] ? cfg.save_cat : "Wi-Fi", .kind = kind, .tags = m->tags,
              .source = m->src, .added = m->added[0] ? m->added : when, .width = w, .height = h, .from = tmp, .spare = 1,
              .collection = m->col, .nsfw = nsfw, .quality = q, .duration = m_d[0] ? strtod(m_d, NULL) : 0};
  const char *why = NULL;
  int r = vault_bring_in(&nw, vault_no, NULL, (size_t)len, e2, thumb, tn, tw, th, &d.added, &d.reads, &why);
  free(thumb);
  remove(tmp);
  if (r != 0) { wf_failed++; wf_text(c, 500, why ? why : "It couldn't be added"); return; }
  d.nw = nw;
  d.words = lv_new_keep(&d.nw); // (no memory: it's on the card, and there when the vault's opened again)
  // (the loaded vault gets it on the drawing thread: wf_take)
  pthread_mutex_lock(&wfmx);
  for (int t = 0; t < 500 && nwf_done == 8 && wf_run; t++) { pthread_mutex_unlock(&wfmx); sceKernelDelayThread(10000); pthread_mutex_lock(&wfmx); } // (the screen hasn't taken the ones before)
  if (nwf_done < 8 && d.words) { wf_done[nwf_done++] = d; d.words = NULL; }
  pthread_mutex_unlock(&wfmx);
  free(d.words);
  wf_got++;
  near_came(total, 1);
  wf_text(c, 200, "ok");
}

// ---------- syncing with the desktop app: /sync/state, /sync/apply, /sync/health ----------
// Done on the connection's own thread (wifi_sync.c), but what only the drawing thread may do with the vault and the
// favourites: a step at a time there (wf_sync_tick), until it says that's all (1; -1: not just now), a few milliseconds of a frame at
// most. Waited for here, asleep, up to twenty seconds. 0: it didn't come to it.
typedef int (*WfStep)(void *u);
static volatile WfStep wf_step; static void *wf_step_u; // (under wf_jmx, held while a step's made)
static pthread_mutex_t wf_jmx = PTHREAD_MUTEX_INITIALIZER, wf_smx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wf_jcv = PTHREAD_COND_INITIALIZER;
static int wf_there(WfStep step, void *u) {
  pthread_mutex_lock(&wf_jmx);
  wf_step = step; wf_step_u = u;
  for (int t = 0; t < 100 && wf_step && wf_run; t++) {
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_nsec += 200000000;
    if (until.tv_nsec >= 1000000000) { until.tv_nsec -= 1000000000; until.tv_sec++; }
    pthread_cond_timedwait(&wf_jcv, &wf_jmx, &until);
  }
  const int ok = !wf_step;
  wf_step = NULL;
  pthread_mutex_unlock(&wf_jmx);
  return ok;
}
static void sync_state(WfBuf *b), sync_health(WfBuf *b);
static void sync_apply(char *in, size_t n, WfBuf *b); // (wifi_sync.c: b left empty, it couldn't be done)
static void wf_sync_call(int c, int job, long long len, const char *already, size_t already_n) {
  char *in = NULL;
  if (job == 2) { // (the body, whole: up to 16 MB)
    if (len < 0 || len > 16 * 1024 * 1024) { wf_drop_body(c, len > 0 ? len - (long long)already_n : 0); wf_text(c, 413, "Too much at once"); return; }
    in = malloc((size_t)len + 1);
    if (!in) { wf_drop_body(c, len - (long long)already_n); wf_text(c, 500, "The Vita is out of memory"); return; }
    size_t have = already_n < (size_t)len ? already_n : (size_t)len;
    memcpy(in, already, have);
    while ((long long)have < len && wf_run) { int r = recv(c, in + have, (size_t)len - have > 65536 ? 65536 : (int)((size_t)len - have), 0); if (r <= 0) break; have += (size_t)r; }
    if ((long long)have < len) { free(in); return; }
    in[have] = 0;
  }
  WfBuf b = {0};
  pthread_mutex_lock(&wf_smx); // (one at a time)
  if (job == 1) sync_state(&b); else if (job == 2) sync_apply(in, (size_t)len, &b); else sync_health(&b);
  pthread_mutex_unlock(&wf_smx);
  if (b.s || b.bad) wf_reply_json(c, &b); else wf_text(c, 503, "The Vita is busy: try again");
}
// One request on a connection, answered. 1: another may follow.
static int wf_serve_one(int c, char **at, size_t cap);
static int wf_serve(int c) {
  // (its head, and maybe the start of its body: each connection has its own)
  const size_t cap = 8192;
  char *req = malloc(cap);
  wf_keep(c, 0);
  int more = req ? wf_serve_one(c, &req, cap) : 0;
  free(req);
  return more && wf_run;
}
static void wf_answer(int c, const char *method, const char *path, long long len, const char *body, size_t body_n);
static int wf_serve_one(int c, char **at, size_t cap) {
  size_t n = 0;
  char *end = NULL, *req = *at;
  while (!end && wf_run) {
    if (n == cap - 1) { // (a file's details are in the address, all of its tags too: as long as they are)
      if (cap >= 512 * 1024 || !(req = realloc(*at, cap * 2))) return 0;
      *at = req; cap *= 2;
    }
    int r = recv(c, req + n, cap - 1 - n, 0);
    if (r <= 0) return 0;
    const size_t from = n > 3 ? n - 3 : 0;
    n += r;
    req[n] = 0;
    end = strstr(req + from, "\r\n\r\n");
  }
  if (!end) return 0;
  *end = 0;
  const char *body = end + 4;
  size_t body_n = n - (size_t)(body - req);
  long long len = -1;
  const char *ua = "";
  int stay = strstr(req, " HTTP/1.1") != NULL;
  for (char *l = strstr(req, "\r\n"); l; l = strstr(l + 2, "\r\n")) {
    if (!strncasecmp(l + 2, "Content-Length:", 15)) len = atoll(l + 17);
    if (!strncasecmp(l + 2, "User-Agent:", 11)) ua = l + 13;
    if (!strncasecmp(l + 2, "Connection:", 11)) { const char *v = l + 13; while (*v == ' ') v++; if (!strncasecmp(v, "close", 5)) stay = 0; }
    if (!strncasecmp(l + 2, "Transfer-Encoding:", 18)) stay = 0;
  }
  // (what it asks for, and where: the first line's first two words, taken apart in place)
  const char *method = req;
  char *path = req + strcspn(req, " \r\n");
  if (*path != ' ') return 0;
  *path++ = 0;
  path[strcspn(path, " \r\n")] = 0;
  // (nothing came with it but its head: once it's answered, the next one may come. An upload says so itself)
  const int stays = wf_conn[wf_place(c)].stays = stay && (strstr(ua, "Mozilla") || strstr(ua, "LewdVault-Near"));
  wf_keep(c, stays && len <= 0 && !body_n);
  // (a browser with the page open: what it is, for the screen; the desktop app's calls aren't a browser's)
  if (strstr(ua, "Mozilla") && strcmp(path, "/bye")) {
    const char *k = strstr(ua, "iPhone") ? "An iPhone" : strstr(ua, "iPad") ? "An iPad" : strstr(ua, "Android") ? "An Android phone"
                  : strstr(ua, "Windows") ? "A Windows PC" : strstr(ua, "Macintosh") ? "A Mac" : strstr(ua, "Linux") ? "A Linux PC" : "A browser";
    pthread_mutex_lock(&wfmx);
    snprintf(wf_peer, sizeof wf_peer, "%s", k);
    pthread_mutex_unlock(&wfmx);
    wf_peer_at = sceKernelGetProcessTimeWide();
  }
  wf_answer(c, method, path, len, body, body_n);
  return wf_conn[wf_place(c)].keep;
}
static void wf_icon(int c) {
  static char *ico; static int ico_n; // (the bubble's icon, read once)
  if (!ico) {
    FILE *f = fopen("app0:sce_sys/icon0.png", "rb");
    if (f) {
      char *t = malloc(64 * 1024);
      int n = t ? (int)fread(t, 1, 64 * 1024, f) : 0;
      fclose(f);
      if (n > 0) { ico_n = n; ico = t; } else free(t);
    }
  }
  if (ico) wf_reply(c, 200, "image/png", ico, (size_t)ico_n); else wf_text(c, 404, "No icon");
}
// (a short body, all of it, as text. 0: it's too long, or it was cut off)
static int wf_words_in(int c, long long len, const char *body, size_t body_n, char *t, size_t cap) {
  size_t n = body_n < cap - 1 ? body_n : cap - 1;
  if (len < 0 || len >= (long long)cap) { wf_drop_body(c, len - (long long)body_n); return 0; }
  memcpy(t, body, n);
  while ((long long)n < len && wf_run) { const int r = recv(c, t + n, (size_t)len - n, 0); if (r <= 0) return 0; n += (size_t)r; }
  t[n] = 0;
  return (long long)n >= len;
}
static const char *wf_wrong(void) { return wf_bad >= 10 ? "Too many wrong codes: open the page on the Vita again" : "Wrong code"; }
// Google Drive's key, from a phone or a PC: its page, the key, and how the sign-in goes that begins with it
static void wf_drive(int c, const char *method, const char *path, long long len, const char *body, size_t body_n) {
  const int get = !strcmp(method, "GET");
  if (get && (!strcmp(path, "/") || !strncmp(path, "/?", 2))) wf_reply(c, 200, "text/html; charset=utf-8", WF_KEY_PAGE, sizeof WF_KEY_PAGE - 1);
  else if (get && !strcmp(path, "/hello")) wf_reply(c, 200, "application/json; charset=utf-8", "{}", 2);
  else if (get && !strcmp(path, "/icon.png")) wf_icon(c);
  else if (!strcmp(path, "/bye")) { wf_peer_at = 0; wf_text(c, 200, "bye"); }
  else if (strncmp(path, "/drive/", 7)) { wf_drop_body(c, len - (long long)body_n); wf_text(c, 404, "Nothing here"); }
  else if (!wf_paired(path)) { wf_drop_body(c, len - (long long)body_n); wf_text(c, 403, wf_wrong()); }
  else if (get && !strncmp(path, "/drive/state?", 13)) {
    char code[32], url[128], message[300], n[40];
    int left;
    const int st = wf_drive_key ? DRV_SYNCING : drive_sign_is(code, url, &left, message);
    WfBuf b = {0};
    wf_bstr(&b, "{\"at\":");
    wf_json(&b, st == DRV_SYNCING ? "asking" : st == DRV_CODE ? "code" : drive_signed_in() ? "in" : "no");
    if (st == DRV_CODE) {
      wf_bstr(&b, ",\"code\":"); wf_json(&b, code);
      wf_bstr(&b, ",\"url\":"); wf_json(&b, url);
      snprintf(n, sizeof n, ",\"left\":%d", left);
      wf_bstr(&b, n);
    } else if (st != DRV_SYNCING) { wf_bstr(&b, ",\"say\":"); wf_json(&b, message); }
    wf_bstr(&b, "}");
    wf_reply_json(c, &b);
  }
  else if (!get && !strncmp(path, "/drive/key?", 11)) {
    char t[4096];
    const char *why = wf_words_in(c, len, body, body_n, t, sizeof t) ? drive_key_from(t) : "That's no key from Google";
    memset(t, 0, sizeof t);
    if (!why) { wf_paired_n++; flag_set(wf_drive_key, 1); }
    wf_text(c, why ? 400 : 200, why ? why : "Saved");
  }
  else if (!get && !strncmp(path, "/drive/again?", 13)) { wf_drop_body(c, len - (long long)body_n); flag_set(wf_drive_key, 1); wf_text(c, 200, "Again"); }
  else { wf_drop_body(c, len - (long long)body_n); wf_text(c, 404, "Nothing here"); }
}
static void wf_answer(int c, const char *method, const char *path, long long len, const char *body, size_t body_n) {
  if (wf_for == WF_KEY) { wf_drive(c, method, path, len, body, body_n); return; }
  if (wf_for == WF_NEAR) { near_answer(c, method, path, len, body, body_n); return; }
#ifdef LV_TESTKIT
  // (the test kit's reports: a list, and each one to download; only names in the reports folder)
  if (!strcmp(method, "GET") && (!strcmp(path, "/reports") || !strcmp(path, "/reports/"))) {
    static char list[16384];
    size_t n = (size_t)snprintf(list, sizeof list, "<!doctype html><meta charset=utf-8><title>Test kit reports</title><body style=\"font:15px system-ui;background:#141014;color:#eee\"><h2>Lewd Vault test kit reports</h2>");
    SceUID d = sceIoDopen(DATA "/reports");
    if (d >= 0) {
      SceIoDirent e;
      memset(&e, 0, sizeof e);
      while (sceIoDread(d, &e) > 0 && n < sizeof list - 300)
        if (strstr(e.d_name, ".txt")) n += (size_t)snprintf(list + n, sizeof list - n, "<p><a style=\"color:#7fd\" href=\"/reports/%s\">%s</a> (%lld bytes)</p>", e.d_name, e.d_name, (long long)e.d_stat.st_size);
      sceIoDclose(d);
    }
    wf_reply(c, 200, "text/html; charset=utf-8", list, n);
    return;
  }
  if (!strcmp(method, "GET") && !strncmp(path, "/reports/", 9)) {
    const char *name = path + 9;
    if (!*name || strchr(name, '/') || strstr(name, "..") || !strstr(name, ".txt")) { wf_text(c, 404, "No such report"); return; }
    char p[300];
    snprintf(p, sizeof p, DATA "/reports/%s", name);
    FILE *f = fopen(p, "rb");
    if (!f) { wf_text(c, 404, "No such report"); return; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = sz > 0 && sz < (8 << 20) ? malloc((size_t)sz) : NULL;
    size_t got = b ? fread(b, 1, (size_t)sz, f) : 0;
    fclose(f);
    if (b) wf_reply(c, 200, "text/plain; charset=utf-8", b, got); else wf_text(c, 500, "It couldn't be read");
    free(b);
    return;
  }
#endif
  if (!strcmp(method, "GET") && (!strcmp(path, "/") || !strncmp(path, "/?", 2))) wf_reply(c, 200, "text/html; charset=utf-8", WF_PAGE, sizeof WF_PAGE - 1);
  else if (!strcmp(method, "GET") && !strcmp(path, "/hello")) {
    // (the page asks every 2.5 s while it's open: where its files go, and how many items there are)
    WfBuf b = {0};
    char n[48];
    wf_bstr(&b, "{\"into\":");
    wf_json(&b, cfg.save_cat[0] ? cfg.save_cat : "Wi-Fi");
    pthread_mutex_lock(&vmx);
    snprintf(n, sizeof n, ",\"items\":%d,\"untraceable\":%d,\"cats\":[", loaded_vault ? vault.n : 0, loaded_vault && vault.untraceable ? 1 : 0);
    wf_bstr(&b, n);
    // (the vault's categories, for the page's category field to suggest: the first forty that come up. Told
    //  apart by their numbers, not by comparing names: ten thousand items every 2.5 s)
    if (loaded_vault) {
      unsigned char seen[1024] = {0};
      int ns = 0;
      for (int i = 0; i < vault.n && ns < 40; i++) {
        const int k = vault.hot[i].cat;
        if (k < 0 || k >= (int)sizeof seen || seen[k]) continue;
        seen[k] = 1;
        if (!vault.items[i].category[0]) continue;
        if (ns++) wf_bstr(&b, ",");
        wf_json(&b, vault.items[i].category);
      }
    }
    pthread_mutex_unlock(&vmx);
    wf_bstr(&b, "]}");
    wf_reply_json(c, &b);
  }
  else if (!strcmp(method, "GET") && !strcmp(path, "/manifest.json")) { // (so a phone can put the page on its home screen)
    static const char M[] = "{\"name\":\"Lewd Vault · PS Vita\",\"short_name\":\"Lewd Vault\",\"start_url\":\"/\",\"display\":\"standalone\","
                            "\"background_color\":\"#1c0a15\",\"theme_color\":\"#1c0a15\",\"icons\":[{\"src\":\"/icon.png\",\"sizes\":\"128x128\",\"type\":\"image/png\"}]}";
    wf_reply(c, 200, "application/manifest+json", M, sizeof M - 1);
  }
  else if (!strcmp(method, "GET") && !strcmp(path, "/icon.png")) wf_icon(c);
  else if (!strcmp(path, "/bye")) { wf_peer_at = 0; wf_text(c, 200, "bye"); } // (the page was closed or left)
  else if (!strcmp(method, "POST") && !strncmp(path, "/upload?", 8)) wf_upload(c, path, len, body, body_n);
  else if (!strcmp(method, "GET") && !strncmp(path, "/upload-at?", 11)) { // (how much of a piece-by-piece upload is here)
    char part[200], m[32];
    long long have = wf_part_path(path, part, sizeof part) ? wf_file_size(part) : -1;
    snprintf(m, sizeof m, "%lld", have < 0 ? 0 : have);
    wf_text(c, 200, m);
  }
  else if (!strcmp(method, "GET") && (!strncmp(path, "/vault?", 7) || !strncmp(path, "/file?", 6) || !strncmp(path, "/thumb?", 7))) {
    if (!wf_paired(path)) { wf_text(c, 403, wf_bad >= 10 ? "Too many wrong codes: open Wi-Fi Transfer again" : "Wrong pair code"); return; }
    if (path[1] == 'v') { wf_list(c); wf_paired_n++; }
    else wf_send_item(c, path, path[1] == 't');
  }
  else if (!strncmp(path, "/sync/", 6)) {
    int job = !strcmp(method, "GET") && !strncmp(path, "/sync/state?", 12) ? 1 : !strcmp(method, "POST") && !strncmp(path, "/sync/apply?", 12) ? 2
            : !strcmp(method, "GET") && !strncmp(path, "/sync/health?", 13) ? 3 : 0;
    if (!job) wf_text(c, 404, "Nothing here");
    else if (!wf_paired(path)) { if (job == 2) wf_drop_body(c, len - (long long)body_n); wf_text(c, 403, wf_bad >= 10 ? "Too many wrong codes: open Wi-Fi Transfer again" : "Wrong pair code"); }
    else if (!loaded_vault) { if (job == 2) wf_drop_body(c, len - (long long)body_n); wf_text(c, 409, "No vault is open on the Vita"); }
    else { wf_paired_n++; wf_sync_call(c, job, len, body, body_n); }
  }
  else if (!strcmp(method, "POST") && !strncmp(path, "/key?svc=", 9)) {
    // a conversion service's key, pasted on the page: handed to the drawing thread (wf_take)
    int svc = atoi(path + 9);
    char key[2048];
    size_t have = body_n < sizeof key - 1 ? body_n : sizeof key - 1;
    memcpy(key, body, have);
    while (len > 0 && (long long)have < len && have < sizeof key - 1 && wf_run) { int r = recv(c, key + have, sizeof key - 1 - have, 0); if (r <= 0) break; have += (size_t)r; }
    key[have] = 0;
    while (have && (key[have - 1] == ' ' || key[have - 1] == '\n' || key[have - 1] == '\r')) key[--have] = 0;
    if (svc < 0 || svc > CV_N + 1 || len > (long long)sizeof key - 1) { wf_text(c, 400, "Not a key the Vita can keep"); return; }
    if ((svc == CV_N && have && !(have == 3 && key[2] == ':') && !lv_debrid_svc(key)) || (svc == CV_N + 1 && have && !lv_tmdb_fits(key))) { wf_text(c, 400, "That isn't the shape of such a key: a letter may be missing"); return; }
    pthread_mutex_lock(&wfmx);
    snprintf(wf_key[svc], sizeof wf_key[svc], "%s", key);
    wf_key_set[svc] = 1;
    pthread_mutex_unlock(&wfmx);
    wf_text(c, 200, !have || (svc == CV_N && have == 3) ? "\u2713 removed from the Vita" : svc >= CV_N ? "\u2713 saved on the Vita, which now checks it with the service" : "\u2713 saved on the Vita");
  }
  else wf_text(c, 404, "Nothing here");
}

static volatile int wf_workers;
static pthread_mutex_t wf_cmx = PTHREAD_MUTEX_INITIALIZER;
// (what comes next on a connection that stays open: waited for a few seconds, and not at all once every
//  place is taken: somebody else may be at the door)
static int wf_next(int c) {
  for (int k = 0; k < 40 && wf_run; k++) {
    fd_set rs;
    FD_ZERO(&rs);
    FD_SET(c, &rs);
    struct timeval tv = {0, 100000};
    int r = select(c + 1, &rs, NULL, NULL, &tv);
    if (r) return r > 0;
    if (wf_workers >= WF_CONNS) return 0;
  }
  return 0;
}
static void *wf_worker(void *arg) {
  int slot = (int)(intptr_t)arg, c = wf_conn[slot].c;
  while (wf_run && wf_serve(c) && wf_next(c)) {}
  pthread_mutex_lock(&wf_cmx);
  wf_conn[slot].c = -1;
  wf_workers--;
  pthread_mutex_unlock(&wf_cmx);
  close(c);
  return NULL;
}
static void *wf_main(void *arg) {
  pin_to_core(2); // (off the drawing thread's core)
  (void)arg;
  const int direct = wf_for == WF_NEAR && near_direct(); // (from Vita to Vita, with no Wi-Fi between them)
  int s = near_socket(direct);
  if (s < 0) { wf_words(wf_last, sizeof wf_last, "No network socket"); wf_run = 0; wf_ended = 1; return NULL; }
  int one = 1;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  // (room for what comes while the card is written, and for what goes while it's read: said before it
  //  listens, the connections have it from their first packet)
  for (int k = 0, big[2] = {256 * 1024, 128 * 1024}; k < 2; k++) if (setsockopt(s, SOL_SOCKET, SO_RCVBUF, &big[k], sizeof big[k]) == 0) break;
  for (int k = 0, big[2] = {192 * 1024, 96 * 1024}; k < 2; k++) if (setsockopt(s, SOL_SOCKET, SO_SNDBUF, &big[k], sizeof big[k]) == 0) break;
  struct sockaddr_in a;
  near_address(&a, htonl(INADDR_ANY), direct);
  if (bind(s, (struct sockaddr *)&a, sizeof a) != 0 || listen(s, 8) != 0) {
    { char m[40]; snprintf(m, sizeof m, "Port %d is taken", WF_PORT); wf_words(wf_last, sizeof wf_last, m); }
    close(s);
    wf_run = 0; wf_ended = 1;
    return NULL;
  }
  // (what was begun by some other device and never carried on: gone after a week)
  SceUID dir = sceIoDopen(DATA);
  if (dir >= 0) {
    SceIoDirent e;
    char p[320];
    memset(&e, 0, sizeof e);
    while (sceIoDread(dir, &e) > 0) {
      const size_t l = strlen(e.d_name);
      struct stat st;
      if (strncmp(e.d_name, "incoming-", 9) || l < 6 || strcmp(e.d_name + l - 5, ".part")) continue;
      snprintf(p, sizeof p, DATA "/%.255s", e.d_name);
      if (stat(p, &st) == 0 && time(NULL) - st.st_mtime > 7 * 86400) remove(p);
    }
    sceIoDclose(dir);
  }
  // (found by the desktop app: it asks the network "LVVITA?" on UDP 8081, the Vita answers with its port)
  // (and by another Vita, that asks "LVNEAR?")
  int u = wf_for == WF_ALL || (wf_for == WF_NEAR && !direct) ? socket(AF_INET, SOCK_DGRAM, 0) : -1;
  if (u >= 0) {
    struct sockaddr_in ua;
    memset(&ua, 0, sizeof ua);
    ua.sin_family = AF_INET; ua.sin_port = htons(WF_PORT + 1); ua.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(u, (struct sockaddr *)&ua, sizeof ua) != 0) { close(u); u = -1; }
  }
  while (wf_run) {
    if (wf_workers >= WF_CONNS) { sceKernelDelayThread(20000); continue; }
    fd_set rs;
    FD_ZERO(&rs);
    FD_SET(s, &rs);
    if (u >= 0) FD_SET(u, &rs);
    struct timeval tv = {0, 300000};
    if (select((u > s ? u : s) + 1, &rs, NULL, NULL, &tv) <= 0) continue;
    if (u >= 0 && FD_ISSET(u, &rs)) {
      char q[16];
      struct sockaddr_in who;
      socklen_t wl = sizeof who;
      int qn = (int)recvfrom(u, q, sizeof q - 1, 0, (struct sockaddr *)&who, &wl);
      if (qn >= 7 && !memcmp(q, wf_for == WF_NEAR ? "LVNEAR?" : "LVVITA?", 7)) {
        char a2[64];
        int an = wf_for == WF_NEAR ? near_said(a2, sizeof a2) : snprintf(a2, sizeof a2, "LVVITA %d %d", WF_PORT, loaded_vault ? vault.n : 0);
        sendto(u, a2, (size_t)an, 0, (struct sockaddr *)&who, wl);
      }
      if (!FD_ISSET(s, &rs)) continue;
    }
    struct sockaddr_in from;
    socklen_t fl = sizeof from;
    int c = accept(s, (struct sockaddr *)&from, &fl); // (with somewhere to put the address: NULL is refused)
    if (c < 0) continue;
    struct timeval to = {20, 0};
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one); // (an answer's last packet doesn't wait for word that the one before it came)
    pthread_mutex_lock(&wf_cmx);
    int slot = -1;
    for (int k = 0; k < WF_CONNS && slot < 0; k++) if (wf_conn[k].c < 0) slot = k;
    if (slot >= 0) { wf_conn[slot].c = c; wf_workers++; }
    pthread_mutex_unlock(&wf_cmx);
    if (slot < 0) { close(c); continue; }
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 512 * 1024); // (it makes thumbnails)
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &at, wf_worker, (void *)(intptr_t)slot) != 0) {
      pthread_mutex_lock(&wf_cmx); wf_conn[slot].c = -1; wf_workers--; pthread_mutex_unlock(&wf_cmx);
      close(c);
    }
    pthread_attr_destroy(&at);
  }
  close(s);
  if (u >= 0) close(u);
  // (the connections still being served: cut, and waited for, at most 3 s)
  for (int k = 0; k < 150 && wf_workers > 0; k++) {
    pthread_mutex_lock(&wf_cmx);
    for (int j = 0; j < WF_CONNS; j++) if (wf_conn[j].c >= 0) shutdown(wf_conn[j].c, SHUT_RDWR);
    pthread_mutex_unlock(&wf_cmx);
    sceKernelDelayThread(20000);
  }
  wf_ended = 1;
  return NULL;
}

static void wf_start(int what) {
  if (wf_run || (wf_started && !wf_ended)) return; // (left and opened again at once: when the last one's done, a moment)
  if (wf_started) { pthread_join(wf_thread, NULL); wf_started = 0; }
  wf_for = what;
  wf_drive_key = 0;
  if (what != WF_KEY) undo_commit(); // (a delete held for its Undo: made now. The PC would see the items gone, not told they're deleted, and send them again)
  lv_net_base(); // (the rest on the worker that fetches)
  SceNetCtlInfo info;
  memset(&info, 0, sizeof info);
  if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) >= 0) snprintf(wf_ip, sizeof wf_ip, "%s", info.ip_address);
  else wf_ip[0] = 0;
  wf_got = wf_failed = 0;
  wf_words(wf_last, sizeof wf_last, "");
  uint8_t rnd[4];
  lv_random(rnd, sizeof rnd);
  char code[sizeof wf_code];
  snprintf(code, sizeof code, "%06u", (unsigned)(((uint32_t)rnd[0] << 24 | (uint32_t)rnd[1] << 16 | (uint32_t)rnd[2] << 8 | rnd[3]) % 1000000u));
  if (what == WF_NEAR) near_code(code); // (the same one after a sleep: the other goes on where it was)
  wf_words(wf_code, sizeof wf_code, code);
  wf_bad = wf_paired_n = 0;
  wf_peer_at = 0;
  wf_run = 1; wf_ended = 0;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 64 * 1024); // (it only accepts: each connection has its own thread)
  wf_started = pthread_create(&wf_thread, &at, wf_main, NULL) == 0;
  if (!wf_started) wf_run = 0;
}
// (leaving the page: it's told to stop, not waited for. It looks up three times a second, and sees what it
//  was serving end, up to 3 s: the screen stood still for as long)
static void wf_leave(void) {
  wf_run = 0;
  wf_words(wf_code, sizeof wf_code, "");
  // (a transfer stalled mid-file: its connection cut, so leaving doesn't wait out its 20 s)
  pthread_mutex_lock(&wf_cmx);
  for (int k = 0; k < WF_CONNS; k++) if (wf_conn[k].c >= 0) shutdown(wf_conn[k].c, SHUT_RDWR);
  pthread_mutex_unlock(&wf_cmx);
}
// (and before a sleep's fresh start or another vault: ended for certain)
static void wf_stop(void) {
  if (wf_run) wf_leave();
  if (wf_started) { pthread_join(wf_thread, NULL); wf_started = 0; }
}
// (on the drawing thread: what came in, into the loaded vault)
static void wf_take(void) {
  // (nothing from the Wi-Fi page: back at once, no lock: most frames, and every one while it's off)
  int keys = 0;
  for (int s = 0; s <= CV_N + 1; s++) keys |= wf_key_set[s];
  if (!nwf_done && !keys) return;
  // (the vault taken by a thread writing a file with it: these wait for the next frame, the screen not
  //  held up meanwhile)
  int vlock = nwf_done && pthread_mutex_trylock(&vmx) == 0;
  pthread_mutex_lock(&wfmx);
  if (keys && !conv_loaded) conv_keys_load(); // (the others kept: saving writes them all)
  if (wf_key_set[CV_N]) { wf_key_set[CV_N] = 0; debrid_key_set(wf_key[CV_N]); }
  if (wf_key_set[CV_N + 1]) { wf_key_set[CV_N + 1] = 0; tmdb_key_set(wf_key[CV_N + 1]); }
  for (int s = 0; s < CV_N; s++)
    if (wf_key_set[s]) { wf_key_set[s] = 0; snprintf(conv_keys[s], sizeof conv_keys[s], "%s", wf_key[s]); conv_keys_save(); sfx(SFX_DONE); say(conv_keys[s][0] ? "A conversion key came from the Wi-Fi page" : "A conversion key was removed"); }
  int n = vlock ? nwf_done : 0;
  WfDone got[8];
  memcpy(got, wf_done, n * sizeof *got);
  if (vlock) nwf_done = 0;
  pthread_mutex_unlock(&wfmx);
  int before = vault.n;
  for (int k = 0; k < n; k++) {
    WfDone *d = &got[k];
    if (d->reads == index_reads && loaded_vault) { vault_join(&d->nw, &d->added); if (wf_for != WF_NEAR) sfx(SFX_SAVED); }
    free(d->words);
  }
  if (vlock) pthread_mutex_unlock(&vmx);
  if (vault.n > before) library_grew(before);
}

// ---------- the pieces of both its screens (the transfer's, and Google Drive's for its key) ----------
// (a phone or PC with the page open: said once as it comes and goes, and a pill at the top right while it's there. 1: it is)
static char wf_who[32];
static int wf_guest(void) {
  static int was;
  const uint64_t at = wf_peer_at, now = sceKernelGetProcessTimeWide();
  const int on = wf_run && at && (now - at < 7000000ull || wf_busy);
  if (on) { pthread_mutex_lock(&wfmx); snprintf(wf_who, sizeof wf_who, "%s", wf_peer); pthread_mutex_unlock(&wfmx); }
  if (!wf_run) was = 0; // (a new visit starts quiet)
  if (on != was) {
    char m[64];
    snprintf(m, sizeof m, on ? "%s connected" : "%s left the page", wf_who);
    sfx(on ? SFX_OPEN : SFX_BACK);
    say(m);
    was = on;
  }
  const float e = follow_from(key_of(51, 1, 1), 0, on, 0.26f); // (it comes in from the side, and goes the same way)
  if (e > 0 && wf_who[0]) {
    char m[64];
    snprintf(m, sizeof m, "%s is connected", wf_who);
    int pw = text_w(15, m) + 44, px = W - 20 - pw;
    const float g = 0.5f + 0.5f * wave(0.048f, 0);
    GROUP((1 - e) * (pw + 24), 0, 1, 0, 0, cv_01(e * 1.5f));
    rrect_round(px, 44, pw, 32, 16, RGBA(255, 255, 255, 26));
    sheen(px, 44, pw, 32, 16, 0, 0.6f, 32);
    { SOFT(1); circle(px + 14, 60, 3 + 3 * g, RGBA(111, 227, 167, (int)(70 * (1 - g)))); }
    circle(px + 14, 60, 3, RGBA(111, 227, 167, 255));
    text(px + 26, 65, TEXT, 15, m);
  }
  return on;
}
// (the code to scan, on a glass card, coming up)
static void wf_scan_card(const char *what, unsigned at) {
  GROUP(0, 0, 0.88f + 0.12f * cv_back(run(at, 24)), 178, 250, cv_out3(run(at, 18)));
  ob_glass(20, 92, 316, 316, 24, 255);
  draw_qr(what, 28, 100, 300);
}
// (the address: a pill of the accent, a light breathing round it)
static void wf_address(const char *url, float x, float y) {
  const int uw = text_w(28, url) + 40;
  const float g = 0.5f + 0.5f * wave(0.038f, 0);
  glow_box(x, y, uw, 44, 22, 12, with_alpha(ACC, (int)(60 + 60 * g)));
  rrect_round(x, y, uw, 44, 22, ACC);
  sheen(x, y, uw, 44, 22, 0, 0.6f, 80);
  text((int)x + 20, (int)y + 32, RGBA(20, 12, 16, 255), 28, url);
}
// (the code it asks for: a label, and its digits in two groups on a small glass pill)
static void wf_code_pill(const char *label, float x, float y, unsigned at) {
  char pc[16];
  snprintf(pc, sizeof pc, "%.3s %.3s", wf_code, wf_code + 3);
  const int pw = text_w(22, pc) + 28, tx = (int)x + 30 + text_w(15, label) + 12;
  icon("key", x + 10, y + 16, ACC);
  text((int)x + 30, (int)y + 22, DIM, 15, label);
  rrect_round(tx, y, pw, 32, 16, RGBA(255, 255, 255, 30));
  code_text(at, tx + 14, y + 24, TEXT, 22, pc);
}
static int wf_offline(void) { // (no Wi-Fi: asked once a second, not every frame)
  static int online = 1; static unsigned seen;
  if (fresh(&seen) || every(60)) online = lv_net_online();
  return !online && !wf_ip[0];
}

static void debrid_told(char *o, size_t cap, unsigned *col), tmdb_told(char *o, size_t cap, unsigned *col); // (screens/debrid_ui.c, tmdb_ui.c)
static void draw_wifi(void) {
  // (styled as the vault picker: its sliding stripes, Settings's title, glass cards; the address in a pill)
  static unsigned seen, born;
  if (fresh(&seen)) born = now_at();
  #define WF_IN(d) cv_out3(run(born + (d), 18))
  pk_stripes(pk_t(), 255);
  { const float e = WF_IN(0); GROUP((e - 1) * 20, 0, 1, 0, 0, e); page_title2(30, 66, "Wi-Fi Transfer", 1, 4, 0, 255); } // (a heart on each i)
  char last[sizeof wf_last];
  wf_words(last, sizeof last, wf_last);
  if (!wf_run && !last[0]) wf_start(WF_ALL);
  wf_guest();
  char url[64];
  snprintf(url, sizeof url, "http://%s:%d", wf_ip[0] ? wf_ip : "?", WF_PORT);
  int qr = wf_ip[0] && wf_run;
  char lead[80];
  snprintf(lead, sizeof lead, "%s/#%s", url, wf_debrid == 2 ? "tmdb" : "debrid");
  if (qr) wf_scan_card(wf_debrid ? lead : url, born + 4);
  const int x = qr ? 356 : 20, cw = W - x - 20;
  const float e = WF_IN(8), cx = x;
  enum { a = 255 };
  GROUP_AS(card, grp_with((1 - e) * 40, 0, 1, 0, 0, e));
  ob_glass(cx, 92, cw, 316, 24, a);
  float lx = cx + 22;
  if (wf_offline()) { icon("wifi", lx + 10, 132, with_alpha(ACC2, a)); text((int)lx + 30, 138, with_alpha(ACC2, a), 18, "Not connected: turn on Wi-Fi in the Vita's settings"); }
  else if (!wf_run) text((int)lx, 138, with_alpha(ACC2, a), 18, last[0] ? last : wf_started ? "One moment\u2026" : "It couldn't start");
  else {
    text((int)lx, 130, with_alpha(DIM, a), 17, "On a phone or PC on the same Wi-Fi, open");
    wf_address(url, lx, 146);
    text((int)lx, 222, with_alpha(DIM, a), 17, wf_debrid ? wf_debrid == 2 ? "(or scan the code) and paste your TMDB key there." : "(or scan the code) and paste your Debrid API key there." : "(or scan the code) and send pictures and videos.");
    char b[200];
    if (wf_debrid) { // (how it is with that key)
      unsigned col = TEXT;
      if (wf_debrid == 2) tmdb_told(b, sizeof b, &col); else debrid_told(b, sizeof b, &col);
      icon("key", lx + 10, 258, with_alpha(col, a));
      text_fit((int)lx + 30, 264, TEXT, 17, b, cw - 60);
    }
    else {
    snprintf(b, sizeof b, "They go into “%s”  ·  %d in so far%s", cfg.save_cat[0] ? cfg.save_cat : "Wi-Fi", wf_got, wf_failed ? ", some didn't" : "");
    { // (one more in: the count rolls on, and the mark pops)
      static int got_was; static unsigned got_at;
      if (wf_got != got_was) { if (wf_got > got_was) got_at = now_at(); got_was = wf_got; }
      pop_ring_at(got_at, lx + 10, 258, 12, ACC);
      { GROUP(0, 0, pop_sc_at(got_at), lx + 10, 258, 1); icon("save", lx + 10, 258, ACC); }
      if (text_w(17, b) <= cw - 60) roll_text(key_of(51, 2, 1), lx + 30, 264, TEXT, 17, b, 0); else text_fit((int)lx + 30, 264, TEXT, 17, b, cw - 60);
    }
    }
    const int64_t all = wf_total, here = wf_bytes;
    if (wf_busy && all > 0) {
      pill_progress(lx, 282, cw - 44, 20, cv_01((float)here / (float)all), a);
      text_fit((int)lx, 326, with_alpha(FAINT, a), 15, last, cw - 44);
    } else if (last[0]) {
      snprintf(b, sizeof b, "Last: %s", last);
      text_fit((int)lx, 300, with_alpha(FAINT, a), 15, b, cw - 44);
    }
    wf_code_pill(wf_paired_n ? "Paired · code" : "Pair code · desktop app or Browse", lx, 336, born + 16);
    icon("lock", lx + 10, 388, with_alpha(FAINT, a));
    text_fit((int)lx + 30, 394, with_alpha(FAINT, a), 14, "Only with this code can the vault be read. The Vita stays awake.", cw - 60);
  }
  grp_back_to(&card);
  { // (○ stops it, shown as the pad's button)
    int bw = text_w(15, "Stop and go back");
    text(W - 30 - bw, 436, with_alpha(DIM, a), 15, "Stop and go back");
    pad_badge(W - 30 - bw - 18, 431, 11, PB_CIRCLE, a);
  }
  #undef WF_IN
  if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_BACK); wf_leave(); wf_words(wf_last, sizeof wf_last, ""); screen = wf_return; }
  draw_bar();
}
