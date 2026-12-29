// From one Vita to another: a window over the Library or the Browser, the third choice under the Wi-Fi button. One Vita takes
// (it has the transfer's server on, wifi.c, for this alone), the other finds it, asks, and once somebody has said yes there sends:
// what was picked, what the Library shows, or all of it, but what's there already. Files go in pieces, carried on when the
// connection breaks, with their tags, levels, collections and small pictures (core/near.c).
// Over the Wi-Fi both are on; without one straight from Vita to Vita, the system joining the two in its own window (ad hoc: the
// addresses and the calls are the same then, only the sockets are of another sort).
// Compiled inside main.c, after wifi.c and debrid_ui.c.
#include <psp2/netcheck_dialog.h>
enum { NR_ID = 129, NR_W = 760, NR_H = 452, NR_X = (W - NR_W) / 2, NR_Y = (H - NR_H) / 2, NR_SEEN = 4, NR_PORT = 3658, NR_STREAM = 10, NR_PATIENCE = 90 }; // (the last ones: SCE_NET_ADHOC_PORT, SCE_NET_SOCK_STREAM_P2P; how many seconds the other may be away)
enum { NR_PICK, NR_JOIN, NR_FIND, NR_WAIT, NR_SORT, NR_SEND, NR_SENT, NR_OPEN, NR_ASK, NR_TAKE, NR_TAKEN, NR_FAIL }; // (where it is: sending up to NR_SENT, then taking)
enum { NR_CHOSEN, NR_SHOWN, NR_ALL };
typedef struct { uint32_t ip; int number; long long room; uint64_t at; } NrOther;
static pthread_mutex_t nr_mx = PTHREAD_MUTEX_INITIALIZER; // (ns.seen, its words)
// What the threads and the screen tell each other. at: where it is; stop: it's to end; on: the sender's thread is at work;
// pick: the one to ask; reply: 1 yes, 2 no
static struct {
  volatile int at, stop, on, reply, away, k, n, there, done, failed, from, asked_n;
  volatile uint32_t pick;
  volatile int64_t bytes, total, asked_bytes, room;
  volatile uint64_t heard;
  NrOther seen[NR_SEEN]; int nseen;
  char name[160], why[160], token[40];
  int number, direct; char code[8];
  char *ids; int nids; unsigned vault; long long known; // (the sender's thread's: what's to go)
} ns;
static struct { uint8_t *b; size_t n; char token[40]; } nr_small; // (the small picture of the file that's coming; nr_mx)
static struct {
  int up, was, role, what, row, sure, joining, joined, sel, count[3], frames; // (role: 1 sends, 2 takes)
  unsigned at, stage_at; uint64_t slow_at; int64_t slow_bytes, last_bytes; unsigned last_at; float rate;
  Input in;
  ObBtn yes, no, end, card[2];
  Spring go[2];
} nr;

static void nr_words(char *to, size_t cap, const char *s) { pthread_mutex_lock(&nr_mx); snprintf(to, cap, "%s", s); lv_utf8_whole(to); pthread_mutex_unlock(&nr_mx); }
static void nr_fail(const char *why) { nr_words(ns.why, sizeof ns.why, why); __atomic_store_n(&ns.at, NR_FAIL, __ATOMIC_RELEASE); }
static void nr_on_to(int at) { if (!ns.stop) __atomic_store_n(&ns.at, at, __ATOMIC_RELEASE); } // (the sender's thread's: not once it's been told to stop)
static int near_direct(void) { return ns.direct; }
static int near_socket(int direct) { return socket(AF_INET, direct ? NR_STREAM : SOCK_STREAM, 0); }
static void near_address(struct sockaddr_in *a, uint32_t ip, int direct) {
  memset(a, 0, sizeof *a);
  a->sin_family = AF_INET;
  a->sin_port = htons(direct ? NR_PORT : WF_PORT);
  a->sin_addr.s_addr = ip;
  if (direct) { const uint16_t v = htons(WF_PORT); memcpy((char *)a + 8, &v, 2); } // (sin_vport: straight from Vita to Vita there's one real port, and as many again behind it)
}
static int near_busy(void) { return ns.on; } // (the Vita stays awake)

// ---------- the one that takes ----------
static void near_code(char code[8]) { if (ns.code[0]) memcpy(code, ns.code, 8); else memcpy(ns.code, code, 8); }
static int near_said(char *out, size_t cap) { return snprintf(out, cap, "LVNEAR %d %d", WF_PORT, ns.number); }
static uint8_t *near_thumb(const char *query, size_t *n) {
  char t[40];
  uint8_t *b = NULL;
  wf_field(query, "up", t, sizeof t);
  pthread_mutex_lock(&nr_mx);
  if (nr_small.b && !strcmp(t, nr_small.token)) { b = nr_small.b; *n = nr_small.n; nr_small.b = NULL; }
  pthread_mutex_unlock(&nr_mx);
  return b;
}
static void near_came(long long bytes, int how) { // (a file's all here; how: 1 it's new, 0 it was here already)
  if (wf_for != WF_NEAR) return;
  if (how) __sync_fetch_and_add(&ns.done, 1); else __sync_fetch_and_add(&ns.there, 1);
  __sync_fetch_and_add(&ns.k, 1);
  __sync_fetch_and_add(&ns.bytes, bytes);
  wf_bytes = 0;
}
static long long nr_num(const char *path, const char *key) { char v[24]; wf_field(path, key, v, sizeof v); return atoll(v); }
static long long nr_room(void) {
  char root[sizeof vault.root];
  pthread_mutex_lock(&vmx);
  memcpy(root, vault.root, sizeof root);
  pthread_mutex_unlock(&vmx);
  return loaded_vault ? free_room(root) : 0;
}
// "May I?": the screen asks, the connection waits for it. (Gone meanwhile: the question's taken back)
static void nr_asked(int c, const char *path) {
  char t[40];
  wf_field(path, "up", t, sizeof t);
  if (ns.at == NR_TAKE && !strcmp(t, ns.token)) { wf_text(c, 200, ns.code); return; } // (it hadn't heard the yes)
  int open = NR_OPEN;
  if (!loaded_vault || !__atomic_compare_exchange_n(&ns.at, &open, NR_SORT, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) { wf_text(c, 403, "It's busy"); return; }
  ns.from = (int)nr_num(path, "from"); ns.asked_n = (int)nr_num(path, "n"); ns.asked_bytes = nr_num(path, "bytes"); ns.room = nr_room();
  snprintf(ns.token, sizeof ns.token, "%s", t);
  ns.reply = 0;
  ns.at = NR_ASK;
  int left = 600, gone = 0;
  while (wf_run && !ns.reply && !gone && left-- > 0) gone = lv_near_ready(c, 0, 100, NULL);
  if (ns.reply == 1 && !gone && wf_run) {
    ns.k = ns.done = ns.there = ns.failed = 0; ns.bytes = 0; ns.n = ns.asked_n; ns.total = ns.asked_bytes;
    ns.at = NR_TAKE;
    wf_text(c, 200, ns.code);
    return;
  }
  ns.at = NR_OPEN;
  if (!gone) wf_text(c, 403, ns.reply == 2 ? "No" : "Nobody answered");
}
// Which of these are here: by when they were added and their names, as wf_upload has it
typedef struct { int64_t when; const char *added, *name; int k; } NrLine;
static int nr_line_order(const void *a, const void *b) { const int64_t x = ((const NrLine *)a)->when, y = ((const NrLine *)b)->when; return x < y ? -1 : x > y; }
static int nr_same(const char *a, const char *b) { // (a's line ends and tabs came as spaces)
  for (; *a && *b; a++, b++) if (*a != *b && !((unsigned char)*b < 32 && *a == ' ')) return 0;
  return *a == *b;
}
static void nr_have(int c, long long len, const char *already, size_t already_n) {
  if (len <= 0 || len > 512 * 1024) { wf_drop_body(c, len > 0 ? len - (long long)already_n : 0); wf_text(c, 413, "Too much at once"); return; }
  enum { MOST = 256 };
  char *in = malloc((size_t)len + 1), a[MOST + 1];
  NrLine *l = malloc(MOST * sizeof *l);
  if (!in || !l) { free(in); free(l); wf_drop_body(c, len - (long long)already_n); wf_text(c, 500, "The Vita is out of memory"); return; }
  size_t have = already_n < (size_t)len ? already_n : (size_t)len;
  memcpy(in, already, have);
  while ((long long)have < len && wf_run) { const int r = recv(c, in + have, (size_t)len - have, 0); if (r <= 0) break; have += (size_t)r; }
  if ((long long)have < len) { free(in); free(l); wf_keep(c, 0); return; }
  in[have] = 0;
  int n = 0;
  for (char *p = in, *e; n < MOST && (e = strchr(p, '\n')); p = e + 1) {
    char *t = memchr(p, '\t', (size_t)(e - p));
    *e = 0;
    if (t) *t++ = 0;
    l[n] = (NrLine){lv_time_key(p, 14), p, t ? t : "", n};
    a[n++] = '0';
  }
  a[n] = 0;
  qsort(l, (size_t)n, sizeof *l, nr_line_order);
  for (Walk w = {.by = 256}; walk(&w);)
    for (int i = w.from; i < w.to; i++) {
      int lo = 0, hi = n;
      const int64_t when = vault.hot[i].added;
      while (lo < hi) { const int m = (lo + hi) / 2; if (l[m].when < when) lo = m + 1; else hi = m; }
      for (; lo < n && l[lo].when == when; lo++) if (!strcmp(l[lo].added, vault.items[i].added) && nr_same(l[lo].name, vault.items[i].name)) a[l[lo].k] = '1';
    }
  wf_reply(c, 200, "text/plain", a, (size_t)n);
  free(in); free(l);
}
static void near_answer(int c, const char *method, const char *path, long long len, const char *body, size_t body_n) {
  char m[96];
  const int post = !strcmp(method, "POST");
  ns.heard = sceKernelGetProcessTimeWide();
  // (what came has all been read once the body has: another question may follow on it)
  if (post && len <= 0 && strncmp(path, "/upload?", 8)) wf_keep(c, wf_conn[wf_place(c)].stays);
  if (!strcmp(path, "/near/hello")) {
    snprintf(m, sizeof m, "LVNEAR1 %d %d %lld", ns.number, loaded_vault && ns.at == NR_OPEN, nr_room());
    wf_text(c, 200, m);
  }
  else if (post && !strncmp(path, "/near/ask?", 10)) nr_asked(c, path);
  else if (!wf_paired(path) || ns.at != NR_TAKE) { wf_drop_body(c, len - (long long)body_n); wf_text(c, 403, "Not now"); }
  else if (post && !strncmp(path, "/near/have?", 11)) nr_have(c, len, body, body_n);
  else if (post && !strncmp(path, "/near/plan?", 11)) { ns.n = (int)nr_num(path, "n"); ns.total = nr_num(path, "bytes"); wf_text(c, 200, "ok"); }
  else if (post && !strncmp(path, "/near/end?", 10)) { ns.failed = (int)nr_num(path, "failed"); ns.at = NR_TAKEN; wf_text(c, 200, "ok"); }
  else if (post && !strncmp(path, "/near/thumb?", 12)) {
    uint8_t *b = len > 0 && len <= 1024 * 1024 ? malloc((size_t)len) : NULL;
    if (!b) { wf_drop_body(c, len - (long long)body_n); wf_text(c, 413, "Too much"); return; }
    size_t have = body_n < (size_t)len ? body_n : (size_t)len;
    memcpy(b, body, have);
    while ((long long)have < len && wf_run) { const int r = recv(c, b + have, (size_t)len - have, 0); if (r <= 0) break; have += (size_t)r; }
    if ((long long)have < len) { free(b); return; }
    pthread_mutex_lock(&nr_mx);
    uint8_t *old = nr_small.b;
    nr_small.b = b; nr_small.n = (size_t)len;
    wf_field(path, "up", nr_small.token, sizeof nr_small.token);
    pthread_mutex_unlock(&nr_mx);
    free(old);
    wf_keep(c, wf_conn[wf_place(c)].stays);
    wf_text(c, 200, "ok");
  }
  else if (post && !strncmp(path, "/upload?", 8)) wf_upload(c, path, len, body, body_n);
  else if (!strncmp(path, "/upload-at?", 11)) {
    char part[200];
    const long long have = wf_part_path(path, part, sizeof part) ? wf_file_size(part) : -1;
    snprintf(m, sizeof m, "%lld", have < 0 ? 0 : have);
    wf_text(c, 200, m);
  }
  else { wf_drop_body(c, len - (long long)body_n); wf_text(c, 404, "Nothing here"); }
}

// ---------- the one that sends: a thread of its own ----------
static int nr_open_to(void *u) {
  struct sockaddr_in a;
  near_address(&a, *(uint32_t *)u, ns.direct);
  const int s = near_socket(ns.direct);
  if (s < 0) return -1;
  int one = 1;
  for (int k = 0, big[2] = {192 * 1024, 96 * 1024}; k < 2; k++) if (setsockopt(s, SOL_SOCKET, SO_SNDBUF, &big[k], sizeof big[k]) == 0) break;
  lv_near_blocking(s, 0);
  connect(s, (struct sockaddr *)&a, sizeof a);
  if (!lv_near_connected(s, 4000, &ns.stop)) { close(s); return -1; }
  const struct timeval to = {20, 0};
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof to);
  if (!ns.direct) setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  return s;
}
static void nr_look_at(uint32_t ip) { // (one that may be a Vita waiting: is it?)
  LvNear n = {.open = nr_open_to, .u = &ip, .stop = &ns.stop, .s = -1};
  LvNearWho w;
  const int ok = lv_near_who(&n, &w) && w.open;
  lv_near_close(&n);
  pthread_mutex_lock(&nr_mx);
  int k = 0;
  while (k < ns.nseen && ns.seen[k].ip != ip) k++;
  if (ok && k == ns.nseen && k < NR_SEEN) ns.nseen++;
  if (ok && k < ns.nseen) ns.seen[k] = (NrOther){ip, w.number, w.room, sceKernelGetProcessTimeWide()};
  pthread_mutex_unlock(&nr_mx);
}
static void nr_find(void) {
  int u = -1;
  if (!ns.direct) {
    int one = 1;
    u = socket(AF_INET, SOCK_DGRAM, 0);
    if (u >= 0) setsockopt(u, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
  }
  while (!ns.stop && !ns.pick) {
    uint32_t ip[8]; int n = 0;
    const uint64_t since = sceKernelGetProcessTimeWide();
    if (ns.direct) { // (the system has joined them: it knows who's there)
      static SceNetCtlAdhocPeerInfo l[16];
      unsigned len = sizeof l;
      if (sceNetCtlAdhocGetPeerList(&len, l) >= 0) for (const SceNetCtlAdhocPeerInfo *p = len ? l : NULL; p && n < 8; p = p->next) memcpy(&ip[n++], &p->inet_addr, 4);
    } else if (u >= 0) { // (asked of everybody on this Wi-Fi)
      struct sockaddr_in a;
      memset(&a, 0, sizeof a);
      a.sin_family = AF_INET; a.sin_port = htons(WF_PORT + 1); a.sin_addr.s_addr = 0xFFFFFFFFu;
      sendto(u, "LVNEAR?", 7, 0, (struct sockaddr *)&a, sizeof a);
      uint32_t me = wf_ip[0] ? inet_addr(wf_ip) : 0xFFFFFFFFu; // (some routers pass on only what's meant for their own network)
      if (me != 0xFFFFFFFFu) { a.sin_addr.s_addr = me | htonl(255); sendto(u, "LVNEAR?", 7, 0, (struct sockaddr *)&a, sizeof a); }
      while (!ns.stop && !ns.pick && n < 8 && sceKernelGetProcessTimeWide() - since < 500000 && lv_near_ready(u, 0, 200, &ns.stop)) {
        char b[32]; struct sockaddr_in who; socklen_t wl = sizeof who;
        const int r = (int)recvfrom(u, b, sizeof b - 1, 0, (struct sockaddr *)&who, &wl);
        if (r < 7 || memcmp(b, "LVNEAR ", 7)) continue;
        int k = 0;
        while (k < n && ip[k] != who.sin_addr.s_addr) k++;
        if (k == n) ip[n++] = who.sin_addr.s_addr;
      }
    }
    for (int k = 0; k < n && !ns.stop && !ns.pick; k++) nr_look_at(ip[k]);
    pthread_mutex_lock(&nr_mx); // (those not heard of for a while: gone)
    for (int k = 0; k < ns.nseen; k++) if (sceKernelGetProcessTimeWide() - ns.seen[k].at > 5000000ull) { memmove(ns.seen + k, ns.seen + k + 1, (size_t)(--ns.nseen - k) * sizeof *ns.seen); k--; }
    pthread_mutex_unlock(&nr_mx);
    while (!ns.stop && !ns.pick && sceKernelGetProcessTimeWide() - since < 900000) sceKernelDelayThread(30000);
  }
  if (u >= 0) close(u);
}
static const char *nr_id(int k) { static const char *at; static int of; if (!k || k < of) { at = ns.ids; of = 0; } while (of < k) { at += strlen(at) + 1; of++; } return at; } // (the k-th; one after the other, on this thread only)
static int nr_find_item(const char *id) { static LvIds ids; return ns.vault == vault_no && loaded_vault ? lv_ids_find(&ids, &vault, id) : -1; } // (vmx held)
static long nr_read(void *u, uint64_t at, uint8_t *b, size_t n) { return (long)lv_read_at(u, at, b, n); }
// One item: as the vault has it now. 1 and up: as lv_near_send says; -9: it isn't in the vault any more
static int nr_send_one(LvNear *n, const char *id) {
  char path[1100] = "", token[24], why[160] = "";
  uint8_t key[32]; int has_key = 0, r = -9;
  char *w[7] = {0};
  LvNearFile f = {0};
  LvThumbAt th = {0};
  pthread_mutex_lock(&vmx);
  const int i = nr_find_item(id);
  if (i >= 0 && vault.items[i].path) {
    const LvItem *it = &vault.items[i];
    snprintf(path, sizeof path, "%s", it->path);
    const char *const from[7] = {it->file, it->name, it->category, it->tags, it->collection, it->added, it->source};
    for (int k = 0; k < 7; k++) w[k] = strdup(from[k] ? from[k] : "");
    f = (LvNearFile){.file = w[0], .name = w[1], .category = w[2], .tags = w[3], .collection = w[4], .added = w[5], .source = w[6],
                     .nsfw = it->nsfw, .quality = it->quality, .width = it->width, .height = it->height, .duration = it->duration};
    lv_thumb_at(&vault, it, &th);
  }
  if (vault.has_key) { memcpy(key, vault.key, 32); has_key = 1; }
  pthread_mutex_unlock(&vmx);
  int whole = path[0] != 0;
  for (int k = 0; k < 7; k++) whole &= w[k] != NULL;
  LvFile lf;
  if (whole && lv_open_direct(&lf, path, has_key ? key : NULL) == 0) {
    nr_words(ns.name, sizeof ns.name, w[1]);
    snprintf(token, sizeof token, "v%016llx", (unsigned long long)(lv_hash64(w[1]) ^ lv_hash64(w[5]) * 31 ^ (uint64_t)lf.len * 0x9E3779B97F4A7C15ull)); // (the same one another day: what had arrived of it is still good)
    size_t tn = 0;
    uint8_t *tb = th.path[0] ? lv_thumb_read(&th, has_key ? key : NULL, &tn) : NULL;
    f.size = (long long)lf.len; f.token = token; f.read = nr_read; f.u = &lf;
    if (tb && tn && tn < 1024 * 1024) { f.thumb = tb; f.thumb_n = tn; }
    r = lv_near_send(n, &f, why, sizeof why);
    free(tb);
    lv_close(&lf);
    if (r == LV_NEAR_REFUSED && why[0]) { nr_words(ns.why, sizeof ns.why, why); LOG("near: not taken: %s\n", why); }
  }
  memset(key, 0, sizeof key);
  for (int k = 0; k < 7; k++) free(w[k]);
  return r;
}
static void nr_go(void) {
  nr_find();
  if (ns.stop) return;
  uint32_t ip = ns.pick;
  LvNear n = {.open = nr_open_to, .u = &ip, .stop = &ns.stop, .patience = NR_PATIENCE, .s = -1, .sent = &ns.bytes, .away = &ns.away};
  nr_on_to(NR_WAIT);
  uint8_t rnd[8]; char token[20];
  lv_random(rnd, sizeof rnd);
  for (int k = 0; k < 8; k++) snprintf(token + k * 2, 3, "%02x", rnd[k]);
  const int yes = lv_near_ask(&n, ns.number, ns.nids, ns.known, token, 65);
  if (ns.stop) { lv_near_close(&n); return; }
  if (yes != 1) { lv_near_close(&n); nr_fail(yes ? "The other Vita didn't answer" : "The other Vita said no"); return; }
  // (which of them it hasn't got, a hundred at a time)
  nr_on_to(NR_SORT);
  uint8_t *need = calloc(1, (size_t)ns.nids + 1);
  char *lines = NULL, *paths[100], have[100];
  size_t cap = 0, used;
  int ok = need != NULL, todo = 0;
  long long bytes = 0;
  for (int k = 0; ok && k < ns.nids && !ns.stop; k += 100) {
    const int m = ns.nids - k < 100 ? ns.nids - k : 100;
    long long size[100];
    used = 0;
    pthread_mutex_lock(&vmx);
    for (int j = 0; j < m; j++) {
      const int i = nr_find_item(nr_id(k + j));
      const char *a = i >= 0 ? vault.items[i].added : "", *b = i >= 0 ? vault.items[i].name : "";
      const size_t na = strlen(a), nb = strlen(b);
      size[j] = i >= 0 && vault.items[i].path ? vault.items[i].bytes : -1;
      paths[j] = size[j] == 0 ? strdup(vault.items[i].path) : NULL; // (not known yet: looked at below)
      if (used + na + nb + 3 > cap) { char *x = realloc(lines, (used + na + nb + 3) * 2 + 8192); if (!x) { ok = 0; for (int q = j + 1; q < m; q++) paths[q] = NULL; break; } lines = x; cap = (used + na + nb + 3) * 2 + 8192; }
      for (size_t q = 0; q < na; q++) lines[used++] = (unsigned char)a[q] < 32 ? ' ' : a[q];
      lines[used++] = '\t';
      for (size_t q = 0; q < nb; q++) lines[used++] = (unsigned char)b[q] < 32 ? ' ' : b[q];
      lines[used++] = '\n';
    }
    pthread_mutex_unlock(&vmx);
    if (ok) ok = lv_near_have(&n, lines, used, have, m);
    for (int j = 0; j < m; j++) {
      if (ok && paths[j] && !have[j] && (size[j] = wf_file_size(paths[j])) < 0) size[j] = 0;
      free(paths[j]);
      if (!ok) continue;
      if (size[j] < 0) { ns.failed++; continue; }
      if (have[j]) { ns.there++; continue; }
      need[k + j] = 1; todo++; bytes += size[j];
    }
    ns.k = k + m;
  }
  free(lines);
  if (ns.stop) ok = 0;
  if (ok) {
    ns.k = 0; ns.n = todo; ns.total = bytes; ns.bytes = 0;
    ok = lv_near_plan(&n, todo, bytes);
  }
  if (ok) nr_on_to(NR_SEND);
  int r = LV_NEAR_SENT;
  for (int k = 0; ok && k < ns.nids && !ns.stop; k++) {
    if (!need[k]) { nr_id(k); continue; }
    r = nr_send_one(&n, nr_id(k));
    if (r == LV_NEAR_SENT) ns.done++;
    else if (r == LV_NEAR_THERE) ns.there++;
    else if (r == LV_NEAR_FULL || r == LV_NEAR_GONE || r == LV_NEAR_STOPPED) break;
    else ns.failed++;
    ns.k++;
  }
  LOG("near: %d of %d sent, %d there already, %d not (%d)\n", ns.done, todo, ns.there, ns.failed, r);
  if (ns.stop) {}
  else if (!ok || r == LV_NEAR_GONE) nr_fail("The other Vita is gone. What it has it keeps: start again and only the rest is sent");
  else if (r == LV_NEAR_FULL) { lv_near_end(&n, ns.done, todo - ns.done); nr_fail("The other Vita's memory card is full. What went over is there"); }
  else { lv_near_end(&n, ns.done, ns.failed); nr_on_to(NR_SENT); }
  free(need);
  lv_near_close(&n);
}
static void *nr_main(void *arg) {
  (void)arg;
  nr_go();
  free(ns.ids); ns.ids = NULL;
  __atomic_store_n(&ns.on, 0, __ATOMIC_RELEASE);
  return NULL;
}
static void nr_none(void *arg) { (void)arg; free(ns.ids); ns.ids = NULL; nr_fail("There's not enough memory just now"); __atomic_store_n(&ns.on, 0, __ATOMIC_RELEASE); }

// ---------- what's to go (on the drawing thread: it has the list) ----------
static int nr_u64(const void *a, const void *b) { const uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b; return x < y ? -1 : x > y; }
// For each item whether it goes (go NULL: only how many). A book on the shelf stands for all of its pages
static int nr_which(int what, uint8_t *go) {
  int n = 0;
  if (what == NR_ALL || (what == NR_CHOSEN && picked)) {
    for (int i = 0; i < vault.n; i++) { const int yes = vault.items[i].path && (what == NR_ALL || picked[i]); n += yes; if (go) go[i] = (uint8_t)yes; }
    return n;
  }
  if (what != NR_SHOWN) return 0;
  uint8_t *own = go ? go : malloc((size_t)vault.n + 1);
  uint64_t *book = malloc((size_t)(nshown + 1) * sizeof *book);
  int nb = 0;
  if (!own || !book) { if (own != go) free(own); free(book); return 0; }
  memset(own, 0, (size_t)vault.n);
  for (int k = 0; k < nshown; k++) {
    const int i = shown[k];
    own[i] = vault.items[i].path != NULL;
    if ((book_shelf || is_cover_in_all(i)) && vault.items[i].collection[0]) book[nb++] = lv_hash64(vault.items[i].collection);
  }
  if (nb) {
    qsort(book, (size_t)nb, sizeof *book, nr_u64);
    for (int i = 0; i < vault.n; i++) if (vault.hot[i].page && !own[i] && vault.items[i].path && vault.items[i].collection[0]) { const uint64_t h = lv_hash64(vault.items[i].collection); own[i] = bsearch(&h, book, (size_t)nb, sizeof *book, nr_u64) != NULL; }
  }
  for (int i = 0; i < vault.n; i++) n += own[i];
  free(book);
  if (own != go) free(own);
  return n;
}
static int nr_gather(int what) { // (their ids, for the thread. 0: nothing, or no memory)
  uint8_t *go = calloc(1, (size_t)vault.n + 1);
  size_t len = 0, at = 0;
  if (!go) return 0;
  const int n = nr_which(what, go);
  for (int i = 0; i < vault.n; i++) if (go[i]) len += strlen(vault.items[i].id) + 1;
  char *b = n ? malloc(len + 1) : NULL;
  ns.known = 0;
  for (int i = 0; b && i < vault.n; i++) if (go[i]) { const size_t l = strlen(vault.items[i].id) + 1; memcpy(b + at, vault.items[i].id, l); at += l; ns.known += vault.items[i].bytes; }
  free(go);
  if (!b) return 0;
  ns.ids = b; ns.nids = n; ns.vault = vault_no;
  return n;
}

// ---------- its window ----------
static void nr_to(int at) { ns.at = at; }
static void nr_open(int what) { // (what: NR_CHOSEN from the Library's choosing, -1 as it seems best)
  if (!loaded_vault) { sfx_nope(); say("Open your vault first"); return; }
  if (nr.joining) { sfx_nope(); return; }
  memset(&nr, 0, sizeof nr);
  nr.up = 1; nr.at = nr.stage_at = now_at();
  nr.was = NR_PICK;
  if (!ns.on) { ns.stop = 0; ns.at = NR_PICK; }
  for (int k = 0; k < 3; k++) nr.count[k] = nr_which(k, NULL);
  nr.what = what >= 0 ? what : nr.count[NR_CHOSEN] ? NR_CHOSEN : nr.count[NR_SHOWN] && nr.count[NR_SHOWN] < nr.count[NR_ALL] ? NR_SHOWN : NR_ALL;
  net_state_cached = -1;
  ns.direct = !online_now();
  uint8_t r[2];
  lv_random(r, sizeof r);
  ns.number = 1000 + (r[0] << 8 | r[1]) % 9000;
  sfx(SFX_OPEN);
}
static void *nr_part_main(void *arg) { (void)arg; sceNetCtlAdhocDisconnect(); return NULL; } // (the Vita goes back to its Wi-Fi)
static void nr_end(void) { // (whatever's going on ends; nothing's waited for)
  ns.stop = 1;
  if (wf_run && wf_for == WF_NEAR) wf_leave();
  if (nr.joined) { nr.joined = 0; aside(nr_part_main, NULL, 32); }
}
static void nr_shut(void) {
  if (!nr.up) return;
  if (nr.joining) sceNetCheckDialogAbort();
  nr_end();
  nr.up = 0; nr.sure = 0;
}
// (the Vita slept: the one that takes has its server on again, the one that sends tries again by itself. Joined straight to each other, that's over)
static void near_woke(void) {
  if (!nr.up) return;
  if (ns.direct) { nr.joined = 0; nr_fail("The Vita slept, and the two aren't joined any more. Start again: only the rest is sent"); return; }
  wf_start(WF_NEAR);
}
static void nr_begin(void) { // (joined, or on the same Wi-Fi: on to it)
  ns.stop = 0; ns.pick = 0; ns.reply = 0; ns.away = 0; ns.nseen = 0;
  ns.k = ns.n = ns.there = ns.done = ns.failed = 0; ns.bytes = ns.total = 0;
  nr_words(ns.name, sizeof ns.name, ""); nr_words(ns.why, sizeof ns.why, "");
  if (nr.role == 2) {
    ns.code[0] = 0;
    nr_to(NR_OPEN);
    wf_start(WF_NEAR);
    return;
  }
  if (!nr_gather(nr.what)) { nr_fail("There's nothing to send there"); return; }
  ns.on = 1;
  nr_to(NR_FIND);
  aside_big(nr_main, NULL, 256, nr_none);
}
static void nr_start(int role) {
  if (ns.on || (wf_started && !wf_ended)) { sfx_nope(); say("One moment: the last one's still ending"); return; }
  if (role == 1 && !nr.count[nr.what]) { sfx_nope(); say("There's nothing to send there"); return; }
  if (!ns.direct && !online_now()) { sfx_nope(); say("There's no Wi-Fi: choose Vita to Vita"); return; }
  nr.role = role;
  sfx(SFX_SELECT);
  lv_net_base();
  SceNetCtlInfo info;
  memset(&info, 0, sizeof info);
  if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) >= 0) snprintf(wf_ip, sizeof wf_ip, "%s", info.ip_address); else wf_ip[0] = 0;
  if (!ns.direct || nr.joined) { nr_begin(); return; }
  // (the system's own window joins the two)
  SceNetCheckDialogParam p;
  sceNetCheckDialogParamInit(&p);
  p.mode = SCE_NETCHECK_DIALOG_MODE_ADHOC_CONN;
  const int r = sceNetCheckDialogInit(&p);
  if (r < 0) { char m[96]; snprintf(m, sizeof m, "The Vita couldn't start its ad hoc mode (%08x)", (unsigned)r); LOG("near: %s\n", m); nr_fail(m); return; }
  nr.joining = 1;
  nr_to(NR_JOIN);
}
static void nr_join_step(void) {
  if (!nr.joining || sceNetCheckDialogGetStatus() != SCE_COMMON_DIALOG_STATUS_FINISHED) return;
  SceNetCheckDialogResult r;
  memset(&r, 0, sizeof r);
  sceNetCheckDialogGetResult(&r);
  sceNetCheckDialogTerm();
  nr.joining = 0;
  LOG("near: joined: %08x\n", (unsigned)r.result);
  if (!nr.up) { if (r.result == SCE_COMMON_DIALOG_RESULT_OK) aside(nr_part_main, NULL, 32); return; }
  if (r.result == SCE_COMMON_DIALOG_RESULT_OK) { nr.joined = 1; nr_begin(); }
  else if (r.result == SCE_COMMON_DIALOG_RESULT_USER_CANCELED || r.result == SCE_COMMON_DIALOG_RESULT_ABORTED) nr_to(NR_PICK);
  else { char m[96]; snprintf(m, sizeof m, "The two Vitas couldn't be joined (%08x)", (unsigned)r.result); nr_fail(m); }
}
static void nr_input(void) { // (before the page under it is drawn: what's pressed and touched is the window's)
  if (!nr.up) return;
  nr.in = in;
  in_none(); in.now = 0;
}

// A Vita, w wide: its body, what's lit on its screen, sticks and buttons
static void nr_vita(float cx, float cy, float w, unsigned lit) {
  const float h = w * 0.44f, x = cx - w / 2, y = cy - h / 2, d = w * 0.016f;
  const unsigned body = mix_col(SURF2, TEXT, 0.16f), mark = with_alpha(TEXT, 120);
  rrect_round(x, y + w * 0.02f, w, h, h * 0.44f, RGBA(0, 0, 0, 70));
  rrect_round(x, y, w, h, h * 0.44f, body);
  sheen(x, y, w, h, h * 0.44f, 0, 0.6f, 34);
  rrect_round(cx - w * 0.3f, cy - h * 0.38f, w * 0.6f, h * 0.76f, w * 0.018f, mix_col(BG, RGBA(0, 0, 0, 255), 0.5f));
  rrect_round(cx - w * 0.285f, cy - h * 0.34f, w * 0.57f, h * 0.68f, w * 0.012f, lit);
  for (int s = -1; s <= 1; s += 2) {
    const float bx = cx + s * w * 0.4f, by = cy - h * 0.12f, o = w * 0.036f;
    circle(bx, by - o, d, mark); circle(bx, by + o, d, mark); circle(bx - o, by, d, mark); circle(bx + o, by, d, mark);
    circle(bx - s * w * 0.012f, cy + h * 0.17f, w * 0.03f, with_alpha(TEXT, 60));
  }
}
static void nr_size(char out[24], long long b) {
  if (b >= 1000000000LL) snprintf(out, 24, "%.1f GB", b / 1e9); else if (b >= 1000000) snprintf(out, 24, "%.0f MB", b / 1e6); else snprintf(out, 24, "%.0f KB", b / 1e3);
}
static void nr_time(char out[32], float s) {
  if (s < 55) snprintf(out, 32, "less than a minute"); else if (s < 3300) snprintf(out, 32, "%d min", (int)(s / 60 + 0.7f)); else snprintf(out, 32, "%d h %d min", (int)(s / 3600), (int)(s / 60) % 60);
}
static void nr_mid(float cx, float y, unsigned col, int size, const char *s, int w) { text_fit(cx - fminf(w, text_w(size, s)) / 2, y, col, size, s, w); }
// A row of choices, one of them in a lens of glass that glides to the next (row: which of the window's rows)
static void nr_choices(int row, float x, float y, float w, const char *const *l, const int *there, int n, int *on, int *acts) {
  const float each = w / n, h = 40;
  rrect_round(x, y, w, h, h / 2, with_alpha(SURF2, 170));
  const float at = follow(key_of(56, 1, row), *on);
  SOFT(fabsf(at - *on) > 0.001f);
  glass(x + 3 + at * each, y + 3, each - 6, h - 6, 1);
  for (int k = 0; k < n; k++) {
    nr_mid(x + each * (k + 0.5f), y + 26, !there[k] ? with_alpha(TEXT, 70) : mix_col(DIM, TEXT, on_off(key_of(56, 2 + row, k), k == *on)), 14, l[k], (int)each - 16);
    if (hit((int)(x + k * each), (int)y, (int)each, (int)h)) { nr.row = row; if (there[k]) { *on = k; sfx(SFX_TICK); *acts = 1; } else sfx_nope(); in.tap = 0; }
  }
  if (nr.row == row && !touch_mode) focus_ring_round(x, y, w, h, h / 2);
}
static void nr_draw_pick(float x, float y) {
  static const char *const NAME[2] = {"Send", "Receive"}, *const SAYS[2] = {"from this Vita to the other", "what the other one sends"};
  int acts = 0;
  char l[3][48];
  const int only_wifi = online_now();
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) { const int r = nr.row + (in.pressed & SCE_CTRL_DOWN ? 1 : -1); if (r < 0 || r > 2) sfx_bump(); else { nr.row = r; sfx(SFX_TICK); } }
  const int d = in.pressed & SCE_CTRL_RIGHT ? 1 : in.pressed & SCE_CTRL_LEFT ? -1 : 0;
  if (d && nr.row == 0) { if (nr.sel + d < 0 || nr.sel + d > 1) sfx_bump(); else { nr.sel += d; sfx(SFX_TICK); } }
  if (d && nr.row == 1) { int k = nr.what + d; while (k >= 0 && k < 3 && !nr.count[k]) k += d; if (k < 0 || k > 2) sfx_bump(); else { nr.what = k; sfx(SFX_TICK); } }
  if (d && nr.row == 2) { if (ns.direct + d < 0 || ns.direct + d > 1 || (d < 0 && !only_wifi)) sfx_bump(); else { ns.direct += d; sfx(SFX_TICK); } }
  for (int k = 0; k < 2; k++) {
    const float e = win_item(k), w = 350, h = 172, cx = x + 20 + k * (w + 20), cy = y + 62, on = on_off(key_of(56, 8, k), nr.row == 0 && nr.sel == k && !touch_mode);
    GROUP(0, (1 - e) * 14, sink(key_of(56, 9, k), touch_on(cx, cy, w, h)) * (1 + 0.012f * on), cx + w / 2, cy + h / 2, e);
    rrect(cx, cy, w, h, 22, mix_col(mix_col(SURF, SURF2, 0.8f), ACC, 0.10f + 0.10f * on));
    sheen(cx, cy, w, h, 22, 0, 0.5f, 14);
    const float vx = cx + w / 2, vy = cy + 62, go = turning(110);
    nr_vita(vx, vy, 132, mix_col(ACC, BG, 0.25f));
    // (what goes, out of its screen or into it)
    SOFT(1);
    for (int j = 0; j < 3; j++) {
      const float u = fmodf(go + j / 3.0f, 1), way = k ? 1 - u : u, a = sinf(u * 3.14159f);
      const float px = vx + (k ? -1 : 1) * (12 + 116 * way), py = vy - 26 * sinf(way * 3.14159f) * 0.7f;
      rrect_round(px - 9, py - 7, 18, 14, 3, with_alpha(mix_col(ACC, TEXT, 0.25f), (int)(230 * a)));
    }
    title(vx - title_w(22, NAME[k]) / 2, cy + 128, TEXT, 22, NAME[k]);
    nr_mid(vx, cy + 151, DIM, 13, SAYS[k], (int)w - 24);
    if (on > 0.5f) focus_ring_box(cx, cy, w, h, 22);
    if (hit((int)cx, (int)cy, (int)w, (int)h)) { in.tap = 0; nr.row = 0; nr.sel = k; nr_start(k + 1); return; }
  }
  {
    const float e = win_item(3);
    GROUP(0, (1 - e) * 12, 1, 0, 0, e);
    text(x + 24, y + 262, DIM, 13, "What to send");
    snprintf(l[0], sizeof l[0], "Picked: %d", nr.count[0]);
    snprintf(l[1], sizeof l[1], "What the Library shows: %d", nr.count[1]);
    snprintf(l[2], sizeof l[2], "All of it: %d", nr.count[2]);
    nr_choices(1, x + 20, y + 270, NR_W - 40, (const char *const[]){l[0], l[1], l[2]}, nr.count, 3, &nr.what, &acts);
  }
  {
    const float e = win_item(4);
    GROUP(0, (1 - e) * 12, 1, 0, 0, e);
    text(x + 24, y + 334, DIM, 13, "How");
    int by = ns.direct;
    nr_choices(2, x + 20, y + 342, NR_W - 40, (const char *const[]){"Over the Wi-Fi both are on", "Vita to Vita, without Wi-Fi"}, (const int[]){only_wifi, 1}, 2, &by, &acts);
    ns.direct = by;
  }
  if (!only_wifi && !ns.direct) ns.direct = 1;
  nr_mid(x + NR_W / 2, y + 416, FAINT, 13, ns.direct ? "Open this on both, one to send and one to receive, a few steps apart. The Vita's own window joins the two." : "Open this on both: one to send, one to receive. Tags, levels and collections go along.", NR_W - 60);
  if ((in.pressed & SCE_CTRL_CROSS) && nr.row == 0) nr_start(nr.sel + 1);
}
// Rings going out from it, or closing in on it
static void nr_waves(float cx, float cy, float r, int out) {
  SOFT(1);
  for (int k = 0; k < 3; k++) {
    const float u = fmodf(turning(150) + k / 3.0f, 1), e = out ? cv_out2(u) : 1 - cv_out2(u);
    ring(cx, cy, 40 + (r - 40) * e, 1.5f + 1.5f * (1 - e), with_alpha(ACC, (int)(150 * sinf(u * 3.14159f))));
  }
}
static void nr_draw_find(float x, float y) {
  NrOther s[NR_SEEN]; int n;
  pthread_mutex_lock(&nr_mx);
  n = ns.nseen; memcpy(s, ns.seen, sizeof s);
  pthread_mutex_unlock(&nr_mx);
  const float cx = x + 190, cy = y + 226;
  nr_waves(cx, cy, 150, 1);
  nr_vita(cx, cy, 120, mix_col(ACC, BG, 0.25f));
  char m[120], a[24];
  title(x + 372, y + 112, TEXT, 20, n ? "Send to" : "Looking for the other Vita\u2026");
  if (!n) text_wrap((int)x + 372, (int)y + 142, DIM, 14, ns.direct ? "On the other one: the Wi-Fi button, Another Vita, Vita to Vita, Receive." : "On the other one: the Wi-Fi button, Another Vita, Receive. Both have to be on the same Wi-Fi.", 350, 20);
  if (!n && run(nr.stage_at, 720) >= 1) text_wrap((int)x + 372, (int)y + 212, FAINT, 13, ns.direct ? "Not there yet? Both have to be joined to the same group: go back and join again." : "Not there yet? Some routers keep their devices apart: go back and choose Vita to Vita.", 350, 18);
  if (nr.sel >= n) nr.sel = n ? n - 1 : 0;
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) { const int k = nr.sel + (in.pressed & SCE_CTRL_DOWN ? 1 : -1); if (k < 0 || k >= n) sfx_bump(); else { nr.sel = k; sfx(SFX_TICK); } }
  for (int k = 0; k < n; k++) {
    const float bx = x + 372, by = y + 130 + k * 66, e = follow_from(key_of(57, 1, s[k].number), 0, 1, 0.16f); // (it glides in as it's found)
    GROUP((1 - e) * 30, 0, sink(key_of(57, 2, k), touch_on(bx, by, 350, 58)), bx + 175, by + 29, e);
    rrect(bx, by, 350, 58, 18, mix_col(SURF, SURF2, 0.85f));
    nr_vita(bx + 44, by + 29, 58, mix_col(ACC, BG, 0.25f));
    snprintf(m, sizeof m, "Vita %d", s[k].number);
    text(bx + 84, by + 27, TEXT, 18, m);
    nr_size(a, s[k].room);
    snprintf(m, sizeof m, "%s free", a);
    text(bx + 84, by + 46, DIM, 13, m);
    icon_sc("chev_r", bx + 326, by + 29, 0.8f, DIM);
    if (k == nr.sel && !touch_mode) focus_ring_box(bx, by, 350, 58, 18);
    if (hit((int)bx, (int)by, 350, 58) || (k == nr.sel && in.pressed & SCE_CTRL_CROSS)) { in.tap = 0; in.pressed &= ~SCE_CTRL_CROSS; nr.sel = k; ns.from = s[k].number; ns.pick = s[k].ip; sfx(SFX_SELECT); }
  }
}
static void nr_draw_open(float x, float y) {
  const float cx = x + NR_W / 2, cy = y + 180;
  char m[80];
  nr_waves(cx, cy, 128, 0);
  nr_vita(cx, cy, 150, mix_col(ACC, BG, 0.25f));
  snprintf(m, sizeof m, "%d", ns.number);
  text_center(cx, cy + 9, TEXT, 26, m);
  snprintf(m, sizeof m, "This is Vita %d", ns.number);
  title(cx - title_w(22, m) / 2, y + 338, TEXT, 22, m);
  nr_mid(cx, y + 366, DIM, 14, "On the other one: the Wi-Fi button, Another Vita, Send. Then choose this number.", NR_W - 60);
  if (!ns.direct && wf_ended && !wf_run) nr_mid(cx, y + 392, ACC2, 13, wf_last[0] ? wf_last : "It couldn't be opened to the Wi-Fi", NR_W - 60);
}
// The two of them, and what goes from one to the other. f: how far it is (below 0: not known)
static void nr_draw_go(float x, float y, int going) {
  const int takes = ns.at == NR_TAKE, k = ns.k, n = ns.n;
  const float cx = x + NR_W / 2, vy = y + 142, lx = x + 146, rx = x + NR_W - 146;
  const int64_t bytes = ns.bytes + (takes ? wf_bytes : 0), total = ns.total;
  char m[200], a[24], b[32], c[24];
  // (how fast, evened out over a few seconds)
  const uint64_t now = sceKernelGetProcessTimeWide();
  if (!nr.slow_at) { nr.slow_at = now; nr.slow_bytes = bytes; }
  if (now - nr.slow_at > 1000000) {
    const float r = fmaxf(0, (float)(bytes - nr.slow_bytes)) * 1e6f / (float)(now - nr.slow_at);
    nr.rate = nr.rate <= 0 ? r : nr.rate + 0.25f * (r - nr.rate);
    nr.slow_at = now; nr.slow_bytes = bytes;
  }
  if (bytes != nr.last_bytes) { nr.last_bytes = bytes; nr.last_at = now_at(); }
  const int away = going && (takes ? !wf_busy && now - ns.heard > 8000000ull : ns.away);
  nr_vita(lx, vy, 150, mix_col(ACC, BG, takes ? 0.7f : 0.25f));
  nr_vita(rx, vy, 150, mix_col(ACC, BG, takes ? 0.25f : 0.7f));
  text_center(lx, vy + 62, DIM, 13, takes ? "The other Vita" : "This Vita");
  text_center(rx, vy + 62, DIM, 13, takes ? "This Vita" : "The other Vita");
  if (going && !away) {
    SOFT(1);
    for (int j = 0; j < 7; j++) {
      const float u = fmodf(turning(96) + j / 7.0f, 1), s = sinf(u * 3.14159f), px = lx + 62 + (rx - lx - 124) * u, py = vy - 46 * s;
      const float z = 0.75f + 0.35f * s;
      rrect_round(px - 9 * z, py - 7 * z, 18 * z, 14 * z, 3 * z, with_alpha(mix_col(ACC, TEXT, 0.15f + 0.3f * s), (int)(235 * fminf(1, s * 2.2f))));
    }
  }
  const float f = total > 0 ? fminf(1, (float)((double)bytes / (double)total)) : n ? (float)k / n : 0;
  snprintf(m, sizeof m, "%d %%", (int)(f * 100));
  if (going) roll_text(key_of(56, 20, 0), cx, vy + 14, TEXT, 34, m, 0.5f); else spinner(cx, vy, 22);
  const char *head = !going ? "Looking at what's missing there\u2026" : away ? "The other Vita can't be reached. Trying again\u2026" : takes ? "Receiving" : "Sending";
  title(cx - title_w(20, head) / 2, y + 252, away ? ACC2 : TEXT, 20, head);
  pill_progress(x + 60, y + 270, NR_W - 120, 16, going ? f : ns.nids ? (float)k / ns.nids : -1, 255);
  if (going) {
    if (takes) wf_words(m, sizeof m, wf_last); else nr_words(m, sizeof m, ns.name);
    nr_mid(cx, y + 312, TEXT, 14, m, NR_W - 140);
    nr_size(a, bytes); nr_size(c, total > bytes ? total : bytes);
    int o = snprintf(m, sizeof m, total > 0 ? "%d of %d \u00b7 %s of %s" : "%d of %d", k < n ? k + 1 : n, n, a, c);
    // (no guess from the first small files: they're mostly waiting for an answer)
    if (nr.rate > 50000 && !away) { o += snprintf(m + o, sizeof m - (size_t)o, " \u00b7 %.1f MB/s", nr.rate / 1e6f); if (total > bytes && run(nr.stage_at, 360) >= 1) { nr_time(b, (float)(total - bytes) / nr.rate); snprintf(m + o, sizeof m - (size_t)o, " \u00b7 %s left", b); } }
    nr_mid(cx, y + 336, DIM, 13, m, NR_W - 60);
  }
}
static int nr_button(ObBtn *b, float x, float y, float w, const char *l, int style, unsigned key) {
  float face;
  if (in.pressed & key) { in.pressed &= ~key; ob_btn_kick(b); }
  const int go = ob_press3d(b, x, y, w, 40, style, 255, 0, &face);
  text_center(x + w / 2, face + 26, style == 1 ? RGBA(16, 10, 14, 255) : TEXT, 16, l);
  return go;
}
static void nr_draw_over(float x, float y, int well) {
  const float cx = x + NR_W / 2, cy = y + 160, e = cv_back(run(nr.stage_at + 4, 22));
  char m[160];
  if (well) {
    if (nr.frames == 1) burst(cx, cy, 46, ACC, 0);
    GROUP(0, 0, e, cx, cy, 1);
    glow(cx, cy, 84, with_alpha(WC_GOOD, 60));
    circle(cx, cy, 44, WC_GOOD);
    icon_sc("check", cx, cy + 1, 2, RGBA(255, 255, 255, 255));
  } else {
    GROUP(0, 0, e, cx, cy, 1);
    circle(cx, cy, 44, with_alpha(ACC2, 60));
    icon_sc("alert", cx, cy, 2, ACC2);
  }
  const int took = ns.at == NR_TAKEN, moved = ns.done;
  if (moved == 1) snprintf(m, sizeof m, "1 file is %s", took ? "here now" : "there now");
  else snprintf(m, sizeof m, "%d files are %s", moved, took ? "here now" : "there now");
  const char *head = !well ? "That didn't work out" : !moved && ns.there ? "All of it was there already" : m;
  title(cx - title_w(22, head) / 2, y + 252, TEXT, 22, head);
  char l[200] = "";
  if (!well) { nr_words(l, sizeof l, ns.why); }
  else {
    int o = 0;
    if (ns.there && moved) o += snprintf(l + o, sizeof l - (size_t)o, "%d %s there already", ns.there, ns.there == 1 ? "was" : "were");
    if (ns.failed) snprintf(l + o, sizeof l - (size_t)o, "%s%d couldn't be sent", o ? " \u00b7 " : "", ns.failed);
  }
  nr_mid(cx, y + 282, DIM, 14, l, NR_W - 60);
  if (nr_button(&nr.end, cx - 110, y + 340, 220, well ? "Done" : "Back", 1, SCE_CTRL_CROSS)) {
    sfx(well ? SFX_CLOSE : SFX_BACK);
    if (well) nr_shut(); else { nr_end(); nr_to(NR_PICK); }
  }
}
static void nr_draw(void) {
  if (nr.joining) nr_join_step(); // (to its end, the window gone or not)
  if (!nr.up) return;
  if (screen == S_PIN || screen == S_COVER || screen == S_UNLOCKING) return; // (it goes on under it)
  const Input kept = in;
  in = nr.in;
  if ((screen != S_LIBRARY && screen != S_WEB) || (win_now.id && win_now.id != NR_ID) || going_away || !loaded_vault) { in = kept; nr_shut(); return; } // (the page has gone, or has a window of its own)
  if (nr.joining) in_none(); // (the system's window has what's pressed)
  int at = ns.at;
  if (at != nr.was) {
    if (at == NR_SENT || at == NR_TAKEN) { sfx(SFX_DONE); if (at == NR_TAKEN) wf_leave(); }
    else if (at == NR_FAIL) sfx(SFX_ERROR);
    else if (at == NR_ASK) sfx(SFX_OPEN);
    else if (at == NR_SEND || at == NR_TAKE) { sfx(SFX_START); nr.slow_at = 0; nr.rate = 0; }
    if (at == NR_FIND) nr.sel = 0;
    nr.was = at; nr.stage_at = now_at(); nr.frames = 0; nr.sure = 0;
  }
  nr.frames++;
  const int x = NR_X, y = NR_Y;
  SOFT(1);
  WINDOW(NR_ID, GO_UP, x, y, NR_W, NR_H);
  popup_backdrop(110, win_up);
  rrect(x, y + 4, NR_W, NR_H, 26, RGBA(0, 0, 0, 90));
  rrect(x, y, NR_W, NR_H, 26, SURF);
  icon("convert", x + 36, y + 33, ACC2);
  title(x + 56, y + 41, TEXT, 24, "Another Vita");
  const float xr = 22, xcx = x + NR_W - 18 - xr, xcy = y + 34;
  {
    GROUP(0, 0, sink(key_of(1, xcx, xcy), in.touching && hypotf(in.tx - xcx, in.ty - xcy) < xr + 6), xcx, xcy, 1);
    circle(xcx, xcy + 2, xr + 1, RGBA(0, 0, 0, 90));
    circle(xcx, xcy, xr + 1, with_alpha(TEXT, 34));
    circle(xcx, xcy, xr, with_alpha(mix_col(SURF2, ACC, 0.22f), 240));
    gloss(xcx, xcy, xr, with_alpha(TEXT, 50));
    icon("xmark", xcx, xcy + 1, TEXT);
  }
  const int going = at == NR_SEND || at == NR_TAKE || (at == NR_SORT && nr.role == 1);
  int back = (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) || (in.tap && (hypotf(in.tap_x - xcx, in.tap_y - xcy) < xr + 8 || (!going && (in.tap_y < y || in.tap_y > y + NR_H || in.tap_x < x || in.tap_x > x + NR_W))));
  if (back) { in.tap = 0; in.pressed &= ~(SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE); }
  {
    const float e = cv_out3(run(nr.stage_at, 16)), first = nr.stage_at == nr.at ? 1 : e;
    GROUP(0, (1 - first) * 12, 1, 0, 0, first);
    switch (at) {
      case NR_PICK: nr_draw_pick(x, y); break;
      case NR_JOIN: nr_waves(x + NR_W / 2, y + 200, 128, 1); nr_vita(x + NR_W / 2, y + 200, 150, mix_col(ACC, BG, 0.25f)); nr_mid(x + NR_W / 2, y + 366, DIM, 14, "The two are being joined\u2026", NR_W - 60); break;
      case NR_FIND: nr_draw_find(x, y); break;
      case NR_WAIT: {
        char m[96];
        nr_waves(x + NR_W / 2, y + 180, 128, 1);
        nr_vita(x + NR_W / 2, y + 180, 150, mix_col(ACC, BG, 0.25f));
        snprintf(m, sizeof m, "Asking Vita %d\u2026", ns.from);
        title(x + NR_W / 2 - title_w(22, m) / 2, y + 338, TEXT, 22, m);
        nr_mid(x + NR_W / 2, y + 366, DIM, 14, "Say yes on the other one, and it begins.", NR_W - 60);
        break;
      }
      case NR_SORT: if (nr.role == 1) nr_draw_go(x, y, 0); break;
      case NR_OPEN: nr_draw_open(x, y); break;
      case NR_ASK: {
        char m[160], a[24], b[24];
        const float cx = x + NR_W / 2;
        nr_vita(cx, y + 152, 150, mix_col(ACC, BG, 0.25f));
        snprintf(m, sizeof m, "Vita %d wants to send", ns.from);
        title(cx - title_w(22, m) / 2, y + 250, TEXT, 22, m);
        nr_size(a, ns.asked_bytes); nr_size(b, ns.room);
        snprintf(m, sizeof m, "%d %s%s%s. What's here already isn't sent. %s free on this card.", ns.asked_n, ns.asked_n == 1 ? "file" : "files", ns.asked_bytes ? ", " : "", ns.asked_bytes ? a : "", b);
        nr_mid(cx, y + 280, DIM, 14, m, NR_W - 60);
        if (ns.room >= 0 && ns.asked_bytes > ns.room) nr_mid(cx, y + 304, WC_FAIR, 13, "Not all of it fits: what does is taken.", NR_W - 60);
        if (nr_button(&nr.no, cx - 230, y + 340, 220, "\u25cb  No", 0, SCE_CTRL_CIRCLE) || back) { ns.reply = 2; sfx(SFX_BACK); }
        if (nr_button(&nr.yes, cx + 10, y + 340, 220, "\u2715  Take them", 1, SCE_CTRL_CROSS)) { ns.reply = 1; sfx(SFX_SELECT); }
        back = 0;
        break;
      }
      case NR_SEND: case NR_TAKE: nr_draw_go(x, y, 1); break;
      case NR_SENT: case NR_TAKEN: nr_draw_over(x, y, 1); break;
      default: nr_draw_over(x, y, 0);
    }
    if (going) {
      const float cx = x + NR_W / 2;
      if (nr.sure && run(nr.sure, 240) >= 1) nr.sure = 0; // (nobody meant it)
      if (nr.sure) nr_mid(cx, y + 366, DIM, 13, "What has gone over stays there; the rest can go another time.", NR_W - 60);
      if (nr.sure ? nr_button(&nr.yes, cx - 230, y + 384, 220, "\u2715  Stop", 1, SCE_CTRL_CROSS) : 0) { sfx(SFX_CLOSE); nr_shut(); back = 0; }
      else if (nr_button(&nr.end, nr.sure ? cx + 10 : cx - 110, y + 384, 220, nr.sure ? "\u25cb  Go on" : "Stop", 0, 0) || back) { nr.sure = nr.sure ? 0 : (int)now_at(); sfx(nr.sure ? SFX_OPEN : SFX_BACK); back = 0; }
    }
  }
  if (back && nr.up) {
    if (at == NR_PICK || at == NR_SENT || at == NR_TAKEN) { sfx(SFX_CLOSE); nr_shut(); }
    else { sfx(SFX_BACK); nr_end(); nr_to(NR_PICK); }
  }
  win_done(26);
  in_none();
}
