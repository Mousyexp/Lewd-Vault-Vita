#include "vault.h"
#include "lvcrypt.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <strings.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

// Out of memory (the Vita's heap is fixed): nothing crashes on a failed allocation. Strings come back
// as a shared empty one (never freed: sfree knows it), buffers stop growing, and lv_oom is set so a
// load can say so instead of showing half a vault.
int lv_oom;
static char empty_[1];
static void sfree(char *p) { if (p && p != empty_) free(p); }
static char *dupn(const char *s, size_t n) {
  char *d = malloc(n + 1);
  if (!d) { lv_oom = 1; return empty_; }
  memcpy(d, s, n);
  d[n] = 0;
  return d;
}
static char *sdup(const char *s) { return dupn(s ? s : "", strlen(s ? s : "")); }

// The items' strings: thousands of small ones, made once and dropped together, so they go into a few
// big blocks instead of one malloc each (less time, no fragmentation of the Vita's fixed heap).
typedef struct LvArena { struct LvArena *next; size_t used, cap; void *with[2]; char data[]; } LvArena; // (with: other blocks that go when it goes)
// (room for n bytes more, for strings that all have to be there or none: 1, or 0 with no memory. A big block, or
//  what's needed when there isn't memory for that)
static int arena_room(LvArena **a, size_t n) {
  if (*a && (*a)->used + n <= (*a)->cap) return 1;
  size_t cap = 256 * 1024;
  LvArena *b = n < cap ? malloc(sizeof *b + cap) : NULL;
  if (!b) b = malloc(sizeof *b + (cap = n));
  if (!b) { lv_oom = 1; return 0; }
  b->next = *a; b->used = 0; b->cap = cap; b->with[0] = b->with[1] = NULL;
  *a = b;
  return 1;
}
static char *arena_dup(LvArena **a, const char *s) {
  size_t n = strlen(s) + 1;
  if (!arena_room(a, n)) return empty_;
  char *d = (*a)->data + (*a)->used;
  memcpy(d, s, n);
  (*a)->used += n;
  return d;
}
// room for n pointers (an item's cells), aligned
static char **arena_cells(LvArena **a, int n) {
  if (!arena_room(a, (size_t)(n + 1) * sizeof(char *))) return NULL;
  const size_t at = ((*a)->used + sizeof(char *) - 1) & ~(sizeof(char *) - 1);
  char **p = (char **)((*a)->data + at);
  (*a)->used = at + (size_t)n * sizeof(char *);
  return p;
}
// (a and b, malloc'ed, stay as long as the strings. 0: no memory to note it, and they're still the caller's)
static int arena_with(LvArena **to, void *a, void *b) {
  if (!arena_room(to, 0)) return 0;
  LvArena *n = malloc(sizeof *n);
  if (!n) { lv_oom = 1; return 0; }
  *n = (LvArena){.next = (*to)->next, .with = {a, b}};
  (*to)->next = n;
  return 1;
}
static void arena_free(LvArena *a) {
  while (a) { LvArena *n = a->next; free(a->with[0]); free(a->with[1]); free(a); a = n; }
}
void lv_vault_moved(LvVault *v) { static unsigned n; v->listed = __sync_add_and_fetch(&n, 1); }
int64_t lv_time_key(const char *s, int digits) {
  int64_t k = 0;
  int n = 0;
  for (; s && *s && n < digits; s++)
    if (*s >= '0' && *s <= '9') { k = k * 10 + (*s - '0'); n++; }
  while (n++ < digits) k *= 10;
  return k;
}
static unsigned id_hash(const char *s) {
  unsigned h = 2166136261u;
  for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
  return h ^ h >> 15;
}
uint64_t lv_hash64(const char *s) {
  uint64_t h = 1469598103934665603ull;
  for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull;
  return h;
}

// ---------- the hot fields (vault.h) ----------
// A comic is a collection whose pages are marked as one: the category Comics (or Manga, Doujinshi, Webtoon,
// Manhwa), or one of those words in its tags (any word of s, split at anything not a letter or digit)
static int comic_word(const char *s) {
  static const char *const W[] = {"comic", "comics", "manga", "doujinshi", "doujin", "webtoon", "manhwa", "manhua"};
  while (s && *s) {
    while (*s && !isalnum((unsigned char)*s)) s++;
    const char *b = s, c = (char)(*s | 32);
    while (isalnum((unsigned char)*s)) s++;
    const size_t n = (size_t)(s - b);
    if (n < 5 || n > 9 || (c != 'c' && c != 'm' && c != 'd' && c != 'w')) continue;
    for (size_t k = 0; k < sizeof W / sizeof *W; k++) if (strlen(W[k]) == n && !strncasecmp(b, W[k], n)) return 1;
  }
  return 0;
}
static void hot_page(LvVault *v, int i) {
  const LvItem *it = &v->items[i];
  LvHot *h = &v->hot[i];
  h->page = h->kind != LV_VIDEO && it->collection && it->collection[0] && (comic_word(it->category) || comic_word(it->tags));
  h->news = 1; h->found = 0;
  v->news++;
}
static uint8_t in_byte(int x) { return (uint8_t)(x < 0 ? 0 : x > 255 ? 255 : x); }
static void hot_shape(LvVault *v, int i) {
  const LvItem *it = &v->items[i];
  const int64_t shape = it->width > 0 && it->height > 0 ? it->width * (int64_t)4096 / it->height : 0;
  v->hot[i].shape = (uint16_t)(shape > 65535 ? 65535 : shape);
}
static uint8_t kind_of(const char *kind) { return !strcmp(kind, "video") ? LV_VIDEO : !strcmp(kind, "gif") ? LV_GIF : LV_IMAGE; }
static void hot_of(LvVault *v, int i, int cat) {
  const LvItem *it = &v->items[i];
  LvHot *h = &v->hot[i];
  h->cat = (int16_t)cat; h->left = 0;
  h->added = lv_time_key(it->added, 14);
  h->src = it->source && it->source[0] ? lv_hash64(it->source) : 0;
  h->view = it->view;
  hot_shape(v, i);
  h->kind = kind_of(it->kind);
  h->quality = in_byte(it->quality); h->nsfw = in_byte(it->nsfw);
  hot_page(v, i);
}

// ---------- CSV (the same rules as parse_csv / csv_text in lib.rs) ----------

// (bad: there was no memory for a piece of it. What's in it is never written to the card then: whole() lets go of it)
typedef struct { char *s; size_t n, cap; int bad; } Buf;
static int broom(Buf *b, size_t n) { // (room for n more and a 0)
  if (b->n + n + 1 <= b->cap) return 1;
  size_t cap = (b->n + n + 1) * 2;
  char *p = realloc(b->s, cap);
  if (!p) p = realloc(b->s, cap = b->n + n + 1);
  if (!p) { lv_oom = b->bad = 1; return 0; }
  b->s = p;
  b->cap = cap;
  return 1;
}
static char *whole(Buf *b) {
  if (!b->bad) return b->s;
  free(b->s);
  memset(b, 0, sizeof *b);
  return NULL;
}
static void bput(Buf *b, const char *s, size_t n) {
  if (!broom(b, n)) return;
  memcpy(b->s + b->n, s, n);
  b->n += n;
  b->s[b->n] = 0;
}
static void bstr(Buf *b, const char *s) { bput(b, s, strlen(s)); }

void lv_csv_take(char *text, LvCsv *out) {
  memset(out, 0, sizeof *out);
  // (no more cells and rows than separators, and one)
  size_t cells = 1, rows = 1;
  for (const char *p = text; *p; p++) if (*p <= ',') { if (*p == ',') cells++; else if (*p == '\n' || (*p == '\r' && p[1] != '\n')) { cells++; rows++; } }
  out->text = text;
  out->cells = malloc(cells * sizeof *out->cells);
  out->rows = malloc(rows * sizeof *out->rows);
  out->ncells = malloc(rows * sizeof *out->ncells);
  if (!out->cells || !out->rows || !out->ncells) { lv_csv_free(out); lv_oom = 1; return; }
  // (a cell and its 0 are never longer than it and what ends it: w stays behind p)
  char **at = out->cells, **row = at, *w = text, *begun = w;
#define CELL() (*w++ = 0, *at++ = begun, begun = w)
#define ROW() (out->rows[out->nrows] = row, out->ncells[out->nrows++] = (int)(at - row), row = at)
  int quoted = 0;
  const char *p = text;
  if (!strncmp(p, "\xEF\xBB\xBF", 3)) p += 3;
  for (char c; (c = *p); p++) {
    if ((unsigned char)c > ',') *w++ = c; // (nothing past the comma means anything)
    else if (quoted) {
      if (c != '"') *w++ = c;
      else if (p[1] == '"') { *w++ = c; p++; }
      else quoted = 0;
    } else if (c == '"') quoted = 1;
    else if (c == ',') CELL();
    else if (c == '\r' || c == '\n') { if (c == '\r' && p[1] == '\n') p++; CELL(); ROW(); }
    else *w++ = c;
  }
  if (w > begun || at > row) { CELL(); ROW(); }
#undef CELL
#undef ROW
}
void lv_csv_parse(const char *text, LvCsv *out) {
  const size_t n = strlen(text) + 1;
  char *t = malloc(n);
  if (!t) { memset(out, 0, sizeof *out); lv_oom = 1; return; }
  lv_csv_take(memcpy(t, text, n), out);
}
void lv_csv_free(LvCsv *c) {
  free(c->rows); free(c->ncells); free(c->cells); free(c->text);
  memset(c, 0, sizeof *c);
}

// Text is UTF-8. A long title cut to fit used to leave half a letter at its end (Japanese has three bytes each), and
// with one of those in it the PC can't read the whole index: half letters stay out of every file (csv_cell).
int lv_utf8(const char *p) {
  const unsigned char *s = (const unsigned char *)p;
  if (s[0] < 0x80) return s[0] != 0;
  const int n = s[0] >= 0xC2 && s[0] < 0xE0 ? 2 : (s[0] & 0xF0) == 0xE0 ? 3 : s[0] >= 0xF0 && s[0] < 0xF5 ? 4 : 0;
  for (int k = 1; k < n; k++) if ((s[k] & 0xC0) != 0x80) return 0;
  if ((s[0] == 0xE0 && s[1] < 0xA0) || (s[0] == 0xED && s[1] >= 0xA0) || (s[0] == 0xF0 && s[1] < 0x90) || (s[0] == 0xF4 && s[1] >= 0x90)) return 0; // (overlong, half a pair, past the last one)
  return n;
}
void lv_utf8_whole(char *s) {
  size_t k = strlen(s), n = k;
  while (k && n - k < 3 && ((unsigned char)s[k - 1] & 0xC0) == 0x80) k--; // (back to where the last letter begins)
  if (k && (unsigned char)s[k - 1] >= 0xC0 && !lv_utf8(s + k - 1)) s[k - 1] = 0;
}
// (a cell's length, and what it takes in the file besides: 0, or its quotes and one more for each in it)
static size_t cell_size(const char *s, size_t *more) {
  size_t quotes = 0;
  int q = 0;
  const char *p = s;
  for (unsigned char c; (c = (unsigned char)*p); p++)
    if (c <= ',') { if (c == '"') { quotes++; q = 1; } else if (c == ',' || c == '\r' || c == '\n') q = 1; }
  *more = q ? quotes + 2 : 0;
  return (size_t)(p - s);
}
static void csv_cell(Buf *b, const char *s) {
  if (!s) s = "";
  size_t more;
  const size_t n = cell_size(s, &more);
  if (!broom(b, n + more)) return;
  char *d = b->s + b->n;
  if (more) *d++ = '"';
  while (*s) {
    const char *p = s;
    if ((unsigned char)*s < 0x80) { while (*p && (unsigned char)*p < 0x80 && *p != '"') p++; if (*p == '"') p++; } // (plain letters at once)
    else { const int u = lv_utf8(s); if (!u) { s++; continue; } p += u; }
    memcpy(d, s, (size_t)(p - s));
    d += p - s;
    if (p[-1] == '"') *d++ = '"';
    s = p;
  }
  if (more) *d++ = '"';
  *d = 0;
  b->n = (size_t)(d - b->s);
}
// (NULL with no memory for all of it. Its size is counted first: one block, of what it takes)
char *lv_csv_text(char ***rows, const int *ncells, int nrows) {
  Buf b = {0};
  size_t n = 64, more;
  for (int r = 0; r < nrows; r++) {
    n += 2 + (size_t)ncells[r];
    for (int k = 0; k < ncells[r]; k++) { n += cell_size(__atomic_load_n(&rows[r][k], __ATOMIC_ACQUIRE), &more); n += more; }
  }
  if ((b.s = malloc(n))) b.cap = n; // (a longer cell put in one's place meanwhile: it grows)
  bstr(&b, "\xEF\xBB\xBF");
  for (int r = 0; r < nrows; r++) {
    if (r) bput(&b, "\r\n", 2);
    for (int k = 0; k < ncells[r]; k++) {
      if (k) bput(&b, ",", 1);
      csv_cell(&b, __atomic_load_n(&rows[r][k], __ATOMIC_ACQUIRE));
    }
  }
  bput(&b, "\r\n", 2);
  return whole(&b);
}

// Numbers the way JavaScript prints them (12 not 12.0), empty for 0 (num_or_empty in lib.rs).
void lv_num_or_empty(double f, char *out, size_t cap) {
  if (f == 0.0 || !isfinite(f)) { out[0] = 0; return; }
  if (f == floor(f) && fabs(f) < 9e15) { snprintf(out, cap, "%lld", (long long)f); return; }
  // shortest digits that read back the same, like Rust's Display
  for (int prec = 1; prec <= 17; prec++) {
    snprintf(out, cap, "%.*f", prec, f);
    if (strtod(out, NULL) == f) return;
  }
}

// (a plain number as the lists have it, "12" or "0.5": what strtod says of it, without all else it's ready for. Both
//  sides of the division are exact, so it rounds as strtod does)
static double number(const char *s, const char **end) {
  static const double TEN[] = {1, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15};
  long long m = 0;
  int n = 0, dec = 0;
  const char *p = s;
  for (; n < 15 && *p >= '0' && *p <= '9'; p++, n++) m = m * 10 + (*p - '0');
  if (n && *p == '.') for (p++; n < 15 && *p >= '0' && *p <= '9'; p++, n++, dec++) m = m * 10 + (*p - '0');
  if (!*p) { *end = p; return (double)m / TEN[dec]; } // (nothing at all: 0, and the end where it began)
  char *e;
  const double f = strtod(s, &e);
  *end = e;
  return f;
}
static long long int_of(const char *s) {
  const char *end;
  double f = number(s, &end);
  if (end == s || !isfinite(f)) return 0;
  return (long long)f;
}

// ---------- base64url (the ids of files in _app: thumbs-<name>, clips-<name>) ----------
int lv_b64url_decode(const char *in, char *out, size_t cap) {
  size_t o = 0;
  unsigned acc = 0;
  int bits = 0;
  for (const char *p = in; *p; p++) {
    int v;
    char c = *p;
    if (c >= 'A' && c <= 'Z') v = c - 'A';
    else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
    else if (c >= '0' && c <= '9') v = c - '0' + 52;
    else if (c == '-' || c == '+') v = 62;
    else if (c == '_' || c == '/') v = 63;
    else if (c == '=') break;
    else return -1;
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (o + 1 >= cap) return -1;
      out[o++] = (char)((acc >> bits) & 0xff);
    }
  }
  out[o] = 0;
  return (int)o;
}

void lv_b64url_encode(const char *in, char *out, size_t cap) {
  static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  size_t o = 0, n = strlen(in);
  for (size_t i = 0; i < n && o + 5 < cap; i += 3) {
    unsigned v = (unsigned char)in[i] << 16 | (i + 1 < n ? (unsigned char)in[i + 1] << 8 : 0) | (i + 2 < n ? (unsigned char)in[i + 2] : 0);
    out[o++] = A[v >> 18 & 63];
    out[o++] = A[v >> 12 & 63];
    if (i + 1 < n) out[o++] = A[v >> 6 & 63];
    if (i + 2 < n) out[o++] = A[v & 63];
  }
  out[o] = 0;
}

// A file name from an id must stay a plain name (plain_name in lib.rs).
static int plain_name(const char *s) {
  if (!*s || !strcmp(s, ".") || !strcmp(s, "..")) return 0;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++)
    if (*p == '/' || *p == '\\' || *p == ':' || *p < 0x20) return 0;
  return 1;
}

// A category as a folder name: what Windows doesn't allow becomes "-" (safe_name in lib.rs).
static void safe_name(const char *s, char *out, size_t cap) {
  size_t o = 0;
  for (const unsigned char *p = (const unsigned char *)s; *p && o + 1 < cap; p++)
    out[o++] = (strchr("<>:\"/\\|?*", *p) && *p) || *p < 0x20 ? '-' : (char)*p;
  while (o && (out[o - 1] == '.' || out[o - 1] == ' ')) o--;
  out[o] = 0;
}

void lv_safe_name(const char *s, char *out, size_t cap) { safe_name(s, out, cap); }

static int exists(const char *p) {
  struct stat st;
  return stat(p, &st) == 0;
}

// (one of a vault's files: there, or set aside by a write of it that was cut short, which lv_vault_mend puts back. Without
//  the second, a vault whose power went at the wrong moment was no vault any more, and a new one was made over it)
static int there(const char *dir, const char *name) {
  static const char *const AS[3] = {"", ".old", ".drive.old"};
  char p[620];
  int is = 0;
  for (int k = 0; k < 3 && !is; k++) { snprintf(p, sizeof p, "%s/%s%s", dir, name, AS[k]); is = exists(p); }
  return is;
}
int lv_is_vault(const char *dir) { return there(dir, "index.csv"); }
// A new, empty vault at dir (its parents made): index.csv and views.csv with only their header rows,
// as the PC writes them (a BOM, CRLF; lib.rs HEADERS, VIEW_HEADERS), and _app/. The PC and the phones
// open it as it is. 0, or -1 (*why says).
int lv_vault_create(const char *dir, const char **why) {
  static const char IDX[] = "\xEF\xBB\xBFid,uid,file,original_name,category,kind,nsfw,quality,added,width,height,duration,"
                            "preview_id,thumb,thumbhash,stream_id,thumb_size,collection,collection_cover,tags,source\r\n";
  static const char VIEWS[] = "\xEF\xBB\xBFid,uid,views,last_viewed,appreciations,last_appreciated,seconds_viewed\r\n";
  char p[600];
  if (lv_is_vault(dir)) { *why = "There's a vault there already"; return -1; }
  // (each folder on the way)
  snprintf(p, sizeof p, "%s", dir);
  for (char *c = strchr(p, '/'); c; c = strchr(c + 1, '/')) { *c = 0; mkdir(p, 0777); *c = '/'; }
  mkdir(p, 0777);
  snprintf(p, sizeof p, "%s/_app", dir);
  mkdir(p, 0777);
  snprintf(p, sizeof p, "%s/views.csv", dir);
  int ok = there(dir, "views.csv") || lv_write_all(p, NULL, VIEWS, sizeof VIEWS - 1) == 0;
  // (index.csv last: the folder is a vault once it's there)
  snprintf(p, sizeof p, "%s/index.csv", dir);
  ok = ok && lv_write_all(p, NULL, IDX, sizeof IDX - 1) == 0;
  if (!ok) *why = "The memory card couldn't be written";
  return ok ? 0 : -1;
}
int lv_is_untraceable(const char *dir) { return there(dir, "_app/key.check"); }

void lv_vault_name(LvVault *v, const char *root, int untraceable) {
  memset(v, 0, sizeof *v);
  snprintf(v->root, sizeof v->root, "%s", root);
  size_t n = strlen(v->root);
  while (n > 1 && v->root[n - 1] == '/') v->root[--n] = 0;
  v->untraceable = untraceable;
}
void lv_vault_mend(const char *root) {
  static const char *files[] = {"index.csv", "views.csv", "_app/state.json", "_app/settings.json", "_app/deleted.csv", "_app/edits.csv", "_app/key.check", "_app/kv/resume.json"};
  for (size_t k = 0; k < sizeof files / sizeof *files; k++) {
    char f[700];
    snprintf(f, sizeof f, "%s/%s", root, files[k]);
    lv_write_mend(f);
  }
}
void lv_vault_init(LvVault *v, const char *root) {
  lv_vault_name(v, root, lv_is_untraceable(root));
  lv_vault_mend(v->root);
}

// A copy of index.csv, views.csv and settings.json in _app/backups/<today>, before the first change
// of the day, the 14 newest kept (backup_daily in lib.rs: the same folders, so the PC's restore finds
// them). Copied as they are, still encrypted in an Untraceable vault.
int lv_backup_days = 14;
static void backup_today(LvVault *v);
void lv_local_tm(time_t t, struct tm *out);
static void backup_daily(LvVault *v, const char *today) {
  char dir[700], from[700], to[1800];
  snprintf(dir, sizeof dir, "%s/_app/backups", v->root);
  mkdir(dir, 0777);
  snprintf(dir, sizeof dir, "%s/_app/backups/%.10s", v->root, today);
  struct stat st;
  if (stat(dir, &st) == 0 || mkdir(dir, 0777) != 0) return;
  static const char *names[][2] = {{"index.csv", "index.csv"}, {"views.csv", "views.csv"}, {"_app/settings.json", "settings.json"}};
  int ok = 1;
  for (int k = 0; k < 3; k++) {
    snprintf(from, sizeof from, "%s/%s", v->root, names[k][0]);
    snprintf(to, sizeof to, "%s/%s", dir, names[k][1]);
    if (stat(from, &st) == 0 && st.st_size) ok &= lv_copy_file(from, to, NULL) == 0;
  }
  if (!ok) { // (a full card: not half a backup. Tried again with the next change)
    for (int k = 0; k < 3; k++) { snprintf(to, sizeof to, "%s/%s", dir, names[k][1]); remove(to); }
    rmdir(dir);
    return;
  }
  // the oldest go
  char days[64][16];
  int nd = 0;
  snprintf(dir, sizeof dir, "%s/_app/backups", v->root);
  DIR *d = opendir(dir);
  struct dirent *e;
  while (d && (e = readdir(d)) && nd < 64)
    if (!strncmp(e->d_name, "20", 2) && strlen(e->d_name) == 10) snprintf(days[nd++], 16, "%s", e->d_name);
  if (d) closedir(d);
  while (nd > lv_backup_days) {
    int oldest = 0;
    for (int k = 1; k < nd; k++) if (strcmp(days[k], days[oldest]) < 0) oldest = k;
    for (int k = 0; k < 3; k++) {
      snprintf(to, sizeof to, "%s/%s/%s", dir, days[oldest], names[k][1]);
      remove(to);
    }
    snprintf(to, sizeof to, "%s/%s", dir, days[oldest]);
    rmdir(to);
    memcpy(days[oldest], days[--nd], 16);
  }
}
void lv_backup_today_root(const char *root) {
  // (the day's backup for the vault at root: a writer thread's way in, with no loaded vault to hand)
  static LvVault tmp;
  memset(&tmp, 0, sizeof tmp);
  snprintf(tmp.root, sizeof tmp.root, "%s", root);
  backup_today(&tmp);
}
static void backup_today(LvVault *v) {
  time_t t = time(NULL);
  struct tm l;
  lv_local_tm(t, &l);
  char d[16];
  strftime(d, sizeof d, "%Y-%m-%d", &l);
  backup_daily(v, d);
}

const uint8_t *lv_key(const LvVault *v) { return v->has_key ? v->key : NULL; }

// The local time; where the C library can't tell it (Vita3K's gives 1970), the UTC one instead.
void lv_local_tm(time_t t, struct tm *out) {
  if (!localtime_r(&t, out) || (out->tm_year < 100 && t > 946684800)) gmtime_r(&t, out);
}

int lv_vault_unlock(LvVault *v, const char *password) {
  char p[600];
  snprintf(p, sizeof p, "%s/_app/key.check", v->root);
  FILE *f = fopen(p, "rb");
  if (!f) return -1;
  uint8_t b[128];
  size_t n = fread(b, 1, sizeof b, f);
  fclose(f);
  uint8_t key[32];
  lv_derive(password, key);
  if (!lv_check_ok(key, b, n)) return 0;
  memcpy(v->key, key, 32);
  v->has_key = 1;
  return 1;
}

// ---------- finding files ----------

// Every file in the vault's own folders (not _app), by "<folder>/<name>" and by number ("000123"),
// listed once: an item is found where the index says, or by its number in any folder, as item_path
// does on the PC (a move cut short, a Discreet switch half done, a hand-made copy).
typedef struct { char **keys; char **vals; size_t cap, n; } Map; // (cap: a power of two, never full)
static unsigned long hash(const char *s) {
  unsigned long h = 5381;
  while (*s) h = h * 33 ^ (unsigned char)*s++;
  return h;
}
static size_t map_slot(const Map *m, const char *k) { // (where k is, or would go)
  size_t i = hash(k) & (m->cap - 1);
  while (m->keys[i] && strcmp(m->keys[i], k)) i = (i + 1) & (m->cap - 1);
  return i;
}
// (room for n, half full then. With no memory for it: nothing's ever found in it, and lv_oom says so)
static Map map_new(int n) {
  size_t cap = 64;
  while (cap < (size_t)n * 2 + 2) cap *= 2;
  Map m = {calloc(cap, sizeof(char *)), calloc(cap, sizeof(char *)), cap, 0};
  if (!m.keys || !m.vals) { free(m.keys); free(m.vals); memset(&m, 0, sizeof m); lv_oom = 1; }
  return m;
}
static void map_free(Map *m) {
  for (size_t i = 0; i < m->cap; i++) { sfree(m->keys[i]); sfree(m->vals[i]); }
  free(m->keys);
  free(m->vals);
  memset(m, 0, sizeof *m);
}
static void map_grow(Map *m) {
  Map b = {calloc(m->cap * 2, sizeof(char *)), calloc(m->cap * 2, sizeof(char *)), m->cap * 2, m->n};
  if (!b.keys || !b.vals) { free(b.keys); free(b.vals); return; } // (then fuller than it should be)
  for (size_t k = 0; k < m->cap; k++) {
    if (!m->keys[k]) continue;
    const size_t i = map_slot(&b, m->keys[k]);
    b.keys[i] = m->keys[k]; b.vals[i] = m->vals[k];
  }
  free(m->keys); free(m->vals);
  *m = b;
}
// (again: a value that's there already is replaced; otherwise the first one stays)
static void map_add(Map *m, const char *k, const char *val, int again) {
  if (!m->cap) return;
  size_t i = map_slot(m, k);
  if (m->keys[i] && !again) return;
  char *v = sdup(val);
  if (m->keys[i]) { sfree(m->vals[i]); m->vals[i] = v; return; }
  if (m->n * 4 >= m->cap * 3) { map_grow(m); i = map_slot(m, k); }
  if (m->n + 2 > m->cap) { sfree(v); lv_oom = 1; return; }
  m->keys[i] = sdup(k);
  m->vals[i] = v;
  m->n++;
}
static void map_put(Map *m, const char *k, const char *val) { map_add(m, k, val, 0); }
static void map_set(Map *m, const char *k, const char *val) { map_add(m, k, val, 1); }
static const char *map_get(const Map *m, const char *k) { return m->cap ? m->vals[map_slot(m, k)] : NULL; }

// (readdir, and *lost set to 1 when it ends because the card doesn't say more)
static struct dirent *next_in(DIR *d, int *lost) {
  errno = 0;
  struct dirent *e = readdir(d);
  if (!e && errno) *lost = 1;
  return e;
}
static int is_folder(const char *p) {
  struct stat st;
  return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}
long lv_name_number(const char *s) {
  int n = 0, k = 0;
  while (s[n] >= '0' && s[n] <= '9') n++;
  if (n < 6 || n > 9 || s[n] != '_') return 0;
  const char *p = s + n + 1;
  while (k < 6 && p[k] >= '0' && p[k] <= '9') k++;
  if (strncmp(p, "file.", 5) && !(k == 6 && p[6] == '_' && (p[7] == 'i' || p[7] == 'v' || p[7] == 'g'))) return 0;
  return strtol(s, NULL, 10);
}
// (0, 1: not all of it could be read, -1: none)
static int list_files(const char *root, Map *by_path, Map *by_uid) {
  int lost = 0;
  DIR *d = opendir(root);
  if (!d) return -1;
  struct dirent *e;
  while ((e = next_in(d, &lost))) {
    if (e->d_name[0] == '_' || e->d_name[0] == '.') continue;
    char sub[1024];
    snprintf(sub, sizeof sub, "%s/%s", root, e->d_name);
    DIR *s = opendir(sub);
    if (!s) { lost |= is_folder(sub); continue; }
    struct dirent *f;
    while ((f = next_in(s, &lost))) {
      if (f->d_name[0] == '.') continue;
      char rel[1024], full[1600];
      snprintf(rel, sizeof rel, "%s/%s", e->d_name, f->d_name);
      snprintf(full, sizeof full, "%s/%s", root, rel);
      map_put(by_path, rel, full);
      const char *us = strchr(f->d_name, '_');
      if (us && us != f->d_name) {
        char uid[64];
        size_t n = (size_t)(us - f->d_name);
        if (n < sizeof uid) { memcpy(uid, f->d_name, n); uid[n] = 0; map_put(by_uid, uid, full); }
      }
    }
    closedir(s);
  }
  closedir(d);
  return lost;
}

// (a file of the vault's. *lost, NULL for one that's no loss: lv_read_there)
static char *read_in(const char *root, const uint8_t *key, const char *name, int *lost) {
  char p[700];
  int l;
  snprintf(p, sizeof p, "%s/%s", root, name);
  return (char *)lv_read_there(p, key, NULL, lost ? lost : &l);
}
static char *read_text(LvVault *v, const char *name, int *lost) { return read_in(v->root, lv_key(v), name, lost); }

static int col(char **head, int n, const char *name) {
  for (int k = 0; k < n; k++) if (!strcmp(head[k], name)) return k;
  return -1;
}
static const char *cell(char **row, int n, int k) { return k >= 0 && k < n ? row[k] : ""; }

static LvVault *sort_ctx;
static int cmp_cats(const void *a, const void *b) {
  int ia = *(const int *)a, ib = *(const int *)b;
  int d = sort_ctx->cat_counts[ib] - sort_ctx->cat_counts[ia];
  return d ? d : strcmp(sort_ctx->cats[ia], sort_ctx->cats[ib]);
}

static int grow_cats(LvVault *v, const char *name); // (below)
int lv_vault_told(LvVault *v, const char *rel, const char *text) {
  if (!strcmp(rel, LV_STORAGE)) {
    const int was = v->discreet;
    v->discreet = text && strstr(text, "\"discreet\":true");
    return v->discreet != was;
  }
  if (strcmp(rel, LV_SETTINGS)) return 0;
  char was[sizeof v->theme];
  memcpy(was, v->theme, sizeof was);
  v->theme[0] = 0;
  const char *t = text ? strstr(text, "\"theme\"") : NULL;
  if (t && (t = strchr(t + 7, '"'))) {
    const char *e = strchr(t + 1, '"');
    if (e && e - t - 1 < (long)sizeof v->theme) { memcpy(v->theme, t + 1, e - t - 1); v->theme[e - t - 1] = 0; }
  }
  return strcmp(was, v->theme) != 0;
}
// (no two lists of items ever have the same number)
int lv_vault_load(LvVault *v, const char **why) {
  static const char *msg;
  lv_oom = 0;
  if (v->untraceable && !v->has_key) { msg = "This vault is locked"; if (why) *why = msg; return -1; }
  int lost;
  char *text = read_text(v, "index.csv", NULL);
  if (!text) { msg = "index.csv could not be read"; if (why) *why = msg; return -1; }
  // Discreet names (_app/kv/storage.json {"discreet":true}) and the theme (_app/settings.json)
  char *kv = read_text(v, LV_STORAGE, &lost);
  if (lost) { free(text); msg = "The vault's settings could not be read"; if (why) *why = msg; return -1; } // (saved into, it'd give its names away)
  lv_vault_told(v, LV_STORAGE, kv);
  free(kv);
  char *settings = read_text(v, LV_SETTINGS, NULL);
  lv_vault_told(v, LV_SETTINGS, settings);
  free(settings);

  LvCsv c;
  lv_csv_take(text, &c);
  // (its cells are the vault's from here on, as they are, and the items point at them: nothing's copied)
  if (c.nrows && arena_with(&v->arena, c.text, c.cells)) { c.text = NULL; c.cells = NULL; }
  if (c.nrows == 0 || lv_oom) { lv_csv_free(&c); lv_vault_free(v); msg = lv_oom ? "Not enough memory for this vault" : "index.csv is empty"; lv_oom = 0; if (why) *why = msg; return -1; }
  char **h = c.rows[0];
  int hn = c.ncells[0];
  int ci[19];
  const char *names[19] = {"id", "uid", "file", "original_name", "category", "kind", "nsfw", "quality", "added",
                           "width", "height", "duration", "preview_id", "thumb", "collection", "tags", "source", "collection_cover", ""};
  for (int k = 0; k < 18; k++) ci[k] = col(h, hn, names[k]);
  v->head = h;
  v->nhead = hn;

  Map by_path = map_new(c.nrows), by_uid = map_new(c.nrows), by_name = {0};
  v->unlisted = list_files(v->root, &by_path, &by_uid) != 0;

  v->items = calloc(c.nrows, sizeof(LvItem));
  if (!v->items) lv_oom = 1;
  v->n = 0;
  v->room = c.nrows - 1;
  v->top = 0;
  for (int r = 1; v->items && r < c.nrows; r++) {
    char **row = c.rows[r];
    int n = c.ncells[r];
    if (n == 0 || !row[0][0]) continue;
    LvItem *it = &v->items[v->n++];
    // every cell kept (a rewrite gives back the same row); the fields are those same strings
    it->ncells = n;
    it->cells = row;
#define F(k) ((ci[k] >= 0 && ci[k] < n) ? row[ci[k]] : empty_)
    it->id = F(0); it->uid = F(1); it->file = F(2); it->name = F(3); it->category = F(4); it->kind = F(5);
    it->nsfw = (int)int_of(F(6));
    it->quality = (int)int_of(F(7));
    it->added = F(8);
    it->width = (int)int_of(F(9));
    it->height = (int)int_of(F(10));
    const char *to;
    it->duration = number(F(11), &to);
    it->preview_id = F(12); it->thumb = F(13); it->collection = F(14); it->tags = F(15); it->source = F(16);
    it->cover = !strcmp(F(17), "1");
#undef F
    it->view = -1;
    // its file: where the index says (Media/ with Discreet names). Else the one with its name in another folder (its
    // category was changed), else whichever has its number
    char dir[256], rel[1024];
    if (v->discreet) snprintf(dir, sizeof dir, "Media");
    else safe_name(it->category, dir, sizeof dir);
    snprintf(rel, sizeof rel, "%s/%s", dir, it->file);
    const char *found = map_get(&by_path, rel);
    if (!found && it->uid[0]) {
      if (!by_name.cap && (by_name = map_new((int)by_path.n)).cap)
        for (size_t k = 0; k < by_path.cap; k++) {
          const char *name = by_path.keys[k] ? strrchr(by_path.keys[k], '/') : NULL; // (one there was no memory for is "")
          if (name) map_put(&by_name, name + 1, by_path.vals[k]);
        }
      if (!(found = map_get(&by_name, it->file))) found = map_get(&by_uid, it->uid);
    }
    it->path = found ? arena_dup(&v->arena, found) : NULL;
  }
  map_free(&by_path);
  map_free(&by_uid);
  map_free(&by_name);
  lv_csv_free(&c);

  // categories, most items first
  v->cats = NULL; v->cat_counts = NULL; v->ncats = 0;
  for (int i = 0; i < v->n; i++) {
    int k;
    for (k = 0; k < v->ncats; k++) if (!strcmp(v->cats[k], v->items[i].category)) break;
    if (k == v->ncats && !grow_cats(v, v->items[i].category)) { lv_oom = 1; continue; }
    v->cat_counts[k]++;
  }
  if (v->ncats > 1) {
    int *order = malloc(v->ncats * sizeof *order);
    char **cats = malloc(v->ncats * sizeof *cats);
    int *counts = malloc(v->ncats * sizeof *counts);
    if (order && cats && counts) { // (no memory: they stay in the order found)
      for (int k = 0; k < v->ncats; k++) order[k] = k;
      sort_ctx = v;
      qsort(order, v->ncats, sizeof *order, cmp_cats);
      for (int k = 0; k < v->ncats; k++) { cats[k] = v->cats[order[k]]; counts[k] = v->cat_counts[order[k]]; }
      free(v->cats); free(v->cat_counts);
      v->cats = cats; v->cat_counts = counts;
      cats = NULL; counts = NULL;
    }
    free(order); free(cats); free(counts);
  }

  // views.csv (there, and not to be read: not opened, as what's written next would take its place)
  text = read_text(v, "views.csv", &lost);
  if (lost) {
    lv_vault_free(v);
    msg = "views.csv could not be read";
    if (why) *why = msg;
    return -1;
  }
  if (text) {
    lv_csv_take(text, &c);
    if (c.nrows && arena_with(&v->arena, c.text, NULL)) {
      c.text = NULL;
      char **vh = c.rows[0];
      int vn = c.ncells[0];
      int k_id = col(vh, vn, "id"), k_uid = col(vh, vn, "uid"), k_views = col(vh, vn, "views"),
          k_last = col(vh, vn, "last_viewed"), k_likes = col(vh, vn, "appreciations"),
          k_ll = col(vh, vn, "last_appreciated"), k_secs = col(vh, vn, "seconds_viewed");
      v->capviews = c.nrows + 64;
      v->views = calloc(v->capviews, sizeof(LvView));
      if (!v->views) { v->capviews = 0; lv_oom = 1; }
      for (int r = 1; r < c.nrows && v->views; r++) {
        char **row = c.rows[r];
        int n = c.ncells[r];
        if (n == 0 || !row[0][0]) continue;
        LvView *w = &v->views[v->nviews++];
        w->id = (char *)cell(row, n, k_id);
        w->uid = (char *)cell(row, n, k_uid);
        w->views = int_of(cell(row, n, k_views));
        w->last = (char *)cell(row, n, k_last);
        w->likes = int_of(cell(row, n, k_likes));
        w->last_like = (char *)cell(row, n, k_ll);
        const char *s = cell(row, n, k_secs);
        const char *end;
        double sec = number(s, &end);
        w->seconds = end == s || !isfinite(sec) ? 0 : sec;
      }
    }
    lv_csv_free(&c);
  }
  lv_vault_moved(v);
  // each item's row (of two with one id, the first)
  if (v->nviews) {
    unsigned cap = 64;
    while (cap < (unsigned)v->nviews * 2) cap *= 2;
    int *at = malloc(cap * sizeof *at);
    if (!at) lv_oom = 1;
    else {
      memset(at, 0xFF, cap * sizeof *at);
#define ROW_OF(x) unsigned h = id_hash(x) & (cap - 1); while (at[h] >= 0 && strcmp(v->views[at[h]].id, x)) h = (h + 1) & (cap - 1)
      for (int k = 0; k < v->nviews; k++) { ROW_OF(v->views[k].id); if (at[h] < 0) at[h] = k; }
      for (int i = 0; i < v->n; i++) { ROW_OF(v->items[i].id); v->items[i].view = at[h]; }
#undef ROW_OF
      free(at);
    }
  }
  // the hot fields, side by side
  v->hot = malloc((v->room + 1) * sizeof *v->hot);
  if (!v->hot || !v->items || lv_oom) {
    lv_vault_free(v);
    lv_oom = 0;
    msg = "Not enough memory for this vault";
    if (why) *why = msg;
    return -1;
  }
  for (int i = 0, k = 0; i < v->n; i++) { // (k: often the last one's)
    if (k >= v->ncats || strcmp(v->cats[k], v->items[i].category)) for (k = 0; k < v->ncats && strcmp(v->cats[k], v->items[i].category); k++) {}
    hot_of(v, i, k < v->ncats ? k : -1);
    const long no = strtol(v->items[i].uid, NULL, 10);
    if (no > v->top) v->top = no;
  }
  return 0;
}

void lv_vault_free(LvVault *v) {
  arena_free(v->arena);
  v->arena = NULL;
  free(v->items);
  free(v->hot);
  v->hot = NULL;
  free(v->views);
  for (int k = 0; k < v->ncats; k++) sfree(v->cats[k]);
  free(v->cats);
  free(v->cat_counts);
  v->items = NULL; v->views = NULL; v->cats = NULL; v->cat_counts = NULL; v->head = NULL;
  v->n = v->room = v->nviews = v->ncats = v->capviews = v->nhead = 0;
  lv_vault_moved(v);
}

// ---------- file ids (resolve in lib.rs) ----------
static const char *uid_of(const LvItem *it) { return it->uid[0] ? it->uid : it->id; }

static int app_file(const LvVault *v, const char *id, char *out, size_t cap) {
  static const char *folders[] = {"clips", "thumbs", "streams", "audio"};
  for (int k = 0; k < 4; k++) {
    size_t l = strlen(folders[k]);
    if (!strncmp(id, folders[k], l) && id[l] == '-') {
      char name[512];
      if (lv_b64url_decode(id + l + 1, name, sizeof name) <= 0 || !plain_name(name)) return 0;
      snprintf(out, cap, "%s/_app/%s/%s", v->root, folders[k], name);
      return 1;
    }
  }
  return 0;
}

int lv_thumb_at(const LvVault *v, const LvItem *it, LvThumbAt *o) {
  const char *t = it->thumb;
  o->path[0] = 0; o->off = o->len = 0;
  if (!t[0]) return 0;
  // "<pack id>:<offset>:<length>": a slice of a thumbnail pack
  const char *c2 = strrchr(t, ':');
  if (c2 && c2 != t) {
    const char *c1 = c2 - 1;
    while (c1 > t && *c1 != ':') c1--;
    if (*c1 == ':') {
      char pack[600];
      size_t pl = (size_t)(c1 - t);
      if (pl >= sizeof pack) return 0;
      memcpy(pack, t, pl);
      pack[pl] = 0;
      o->off = strtoull(c1 + 1, NULL, 10); o->len = strtoull(c2 + 1, NULL, 10);
      return o->len && o->len <= 16u * 1024 * 1024 && app_file(v, pack, o->path, sizeof o->path);
    }
  }
  // a file in _app/thumbs: its own id, or (a name like 000123.webp, a Drive id) by the item's number
  if (!app_file(v, t, o->path, sizeof o->path)) snprintf(o->path, sizeof o->path, "%s/_app/thumbs/%s.webp", v->root, uid_of(it));
  return 1;
}
uint8_t *lv_thumb_read(const LvThumbAt *a, const uint8_t *key, size_t *n) {
  if (!a->len) return lv_read_all(a->path, key, n);
  LvFile f;
  if (lv_open_direct(&f, a->path, key) != 0) return NULL; // (one read, the whole slice)
  uint8_t *b = malloc((size_t)a->len);
  size_t got = b ? lv_read_at(&f, a->off, b, (size_t)a->len) : 0;
  lv_close(&f);
  if (got != a->len) { free(b); return NULL; }
  if (n) *n = got;
  return b;
}
uint8_t *lv_thumb_bytes(LvVault *v, const LvItem *it, size_t *n) {
  LvThumbAt a;
  return lv_thumb_at(v, it, &a) ? lv_thumb_read(&a, lv_key(v), n) : NULL;
}

int lv_clip_name(const LvVault *v, const LvItem *it, char *out, size_t cap) {
  if (!it->preview_id[0]) return 0;
  if (!app_file(v, it->preview_id, out, cap)) snprintf(out, cap, "%s/_app/clips/%s.mp4", v->root, uid_of(it));
  return 1;
}
int lv_clip_path(const LvVault *v, const LvItem *it, char *out, size_t cap) { return lv_clip_name(v, it, out, cap) && exists(out); }

// One more category (its name copied, its count 0): 1, or 0 with nothing changed when there's no memory.
static int grow_cats(LvVault *v, const char *name) {
  char **nc = realloc(v->cats, (v->ncats + 1) * sizeof *nc);
  if (!nc) return 0;
  v->cats = nc;
  int *nn = realloc(v->cat_counts, (v->ncats + 1) * sizeof *nn);
  if (!nn) return 0;
  v->cat_counts = nn;
  char *d = strdup(name);
  if (!d) return 0;
  v->cats[v->ncats] = d;
  v->cat_counts[v->ncats] = 0;
  v->ncats++;
  return 1;
}

// ---------- views ----------
// (their strings are the vault's, as the items' are: a new time doesn't free the one before it, which the writer may
//  be making views.csv's text from)
static LvView scratch_view; // (out of memory: a row that's counted in nowhere, rather than a crash)
static LvView *row_for(LvVault *v, LvItem *it) {
  if (it->view >= 0) return &v->views[it->view];
  if (v->nviews == v->capviews) {
    int cap = v->capviews ? v->capviews * 2 : 64;
    LvView *nv = realloc(v->views, cap * sizeof *nv);
    if (!nv) { lv_oom = 1; memset(&scratch_view, 0, sizeof scratch_view); scratch_view.id = scratch_view.uid = scratch_view.last = scratch_view.last_like = empty_; return &scratch_view; }
    v->views = nv; v->capviews = cap;
  }
  LvView *w = &v->views[v->nviews];
  memset(w, 0, sizeof *w);
  w->id = it->id;
  w->uid = it->uid;
  w->last = w->last_like = empty_;
  it->view = v->nviews++;
  if (v->hot) v->hot[it - v->items].view = it->view;
  return w;
}
// (a later time in place of an earlier one, which stays with no memory for it. 1: put there)
static int later(LvVault *v, char **at, const char *now) {
  if (strcmp(now, *at) <= 0 || !arena_room(&v->arena, strlen(now) + 1)) return 0;
  *at = arena_dup(&v->arena, now);
  return 1;
}
void lv_viewed(LvVault *v, LvItem *it, const char *now) {
  LvView *w = row_for(v, it);
  w->views++;
  later(v, &w->last, now);
  v->views_dirty = 1;
}
void lv_liked(LvVault *v, LvItem *it, const char *now) {
  LvView *w = row_for(v, it);
  w->likes++;
  later(v, &w->last_like, now);
  v->views_dirty = 1;
}
void lv_add_seconds(LvVault *v, LvItem *it, double secs) {
  if (!(secs > 0) || !isfinite(secs)) return;
  row_for(v, it)->seconds += secs;
  v->views_dirty = 1;
}
// Counts from another device: each the larger, each time the later (as a fold of views.csv)
void lv_view_merge(LvVault *v, LvItem *it, long long views, const char *last, long long likes, const char *last_like, double secs) {
  LvView *w = row_for(v, it);
  int ch = 0;
  if (views > w->views) { w->views = views; ch = 1; }
  if (likes > w->likes) { w->likes = likes; ch = 1; }
  if (isfinite(secs) && secs > w->seconds) { w->seconds = secs; ch = 1; }
  if (last) ch |= later(v, &w->last, last);
  if (last_like) ch |= later(v, &w->last_like, last_like);
  if (ch) v->views_dirty = 1;
}
long long lv_views_of(const LvVault *v, const LvItem *it) { return it->view >= 0 ? v->views[it->view].views : 0; }
long long lv_likes_of(const LvVault *v, const LvItem *it) { return it->view >= 0 ? v->views[it->view].likes : 0; }

char *lv_views_csv(const LvVault *v) { return lv_views_text(v->views, v->nviews); }
char *lv_views_text(const LvView *views, int nviews) {
  int nrows = nviews + 1;
  char ***rows = malloc(nrows * sizeof *rows);
  int *ncells = malloc(nrows * sizeof *ncells);
  static char *head[] = {"id", "uid", "views", "last_viewed", "appreciations", "last_appreciated", "seconds_viewed"};
  char (*nums)[3][32] = malloc(nviews * sizeof *nums + 1);
  char **cells = malloc((size_t)nviews * 7 * sizeof *cells + 1);
  if (!rows || !ncells || !nums || !cells) { free(rows); free(ncells); free(nums); free(cells); lv_oom = 1; return NULL; }
  rows[0] = head;
  ncells[0] = 7;
  for (int k = 0; k < nviews; k++) {
    const LvView *w = &views[k];
    snprintf(nums[k][0], 32, "%lld", w->views);
    snprintf(nums[k][1], 32, "%lld", w->likes);
    // (the seconds to a tenth, as JavaScript prints them: whole tenths written straight, not found
    //  by printing and reading back as lv_num_or_empty does for any number)
    double t = round(w->seconds * 10.0);
    if (isfinite(t) && fabs(t) < 9e15) {
      long long tt = (long long)t;
      if (!tt) nums[k][2][0] = 0;
      else if (tt % 10 == 0) snprintf(nums[k][2], 32, "%lld", tt / 10);
      else snprintf(nums[k][2], 32, "%s%lld.%lld", tt < 0 ? "-" : "", llabs(tt) / 10, llabs(tt) % 10);
    } else lv_num_or_empty(t / 10.0, nums[k][2], 32);
    char **r = cells + k * 7;
    r[0] = w->id; r[1] = w->uid; r[2] = nums[k][0]; r[3] = w->last; r[4] = nums[k][1]; r[5] = w->last_like; r[6] = nums[k][2];
    rows[k + 1] = r;
    ncells[k + 1] = 7;
  }
  char *out = lv_csv_text(rows, ncells, nrows);
  free(rows); free(ncells); free(nums); free(cells);
  return out;
}

int lv_vault_save_views(LvVault *v) {
  if (!v->views_dirty) return 0;
  backup_today(v);
  char *text = lv_views_csv(v);
  if (!text) return -1;
  char p[700];
  snprintf(p, sizeof p, "%s/views.csv", v->root);
  int r = lv_write_all(p, lv_key(v), text, strlen(text));
  free(text);
  if (r == 0) v->views_dirty = 0;
  return r;
}

// ---------- adding an item (the Browser's saves) ----------

// The next item number: state.json's nextUid, and never one already in the index. (0: it can't be read. A number
// guessed at could be one that a deleted item had, and the new item would go with that one's deletion at the next sync)
static long next_uid(LvVault *v) {
  long next = 1;
  int lost;
  char *st = read_text(v, "_app/state.json", &lost);
  if (lost) return 0;
  if (st) {
    char *k = strstr(st, "\"nextUid\"");
    if (k && (k = strchr(k, ':'))) next = strtol(k + 1, NULL, 10);
    free(st);
  }
  if (v->top >= next) next = v->top + 1;
  return next < 1 ? 1 : next;
}
static void save_next_uid(LvVault *v, long next) {
  char p[700], text[64];
  snprintf(p, sizeof p, "%s/_app/state.json", v->root);
  int lost;
  char *st = read_text(v, "_app/state.json", &lost);
  if (lost) return; // (as it is: v->top knows better)
  // (keeps whatever else is in it: only the number changes)
  char *k = st ? strstr(st, "\"nextUid\"") : NULL;
  if (k && (k = strchr(k, ':'))) {
    char *e = k + 1;
    while (*e == ' ') e++;
    while (*e >= '0' && *e <= '9') e++;
    Buf b = {0};
    bput(&b, st, (size_t)(k + 1 - st));
    snprintf(text, sizeof text, "%ld", next);
    bstr(&b, text);
    bstr(&b, e);
    if (!b.bad) lv_write_all(p, lv_key(v), b.s, b.n);
    free(b.s);
  } else {
    snprintf(text, sizeof text, "{\"nextUid\":%ld}", next);
    lv_write_all(p, lv_key(v), text, strlen(text));
  }
  free(st);
}

// (the folder an item's file goes in, as the PC has it: Media/ with Discreet names, else its category's)
static void item_dir(const LvVault *v, const char *category, char *out, size_t cap) {
  if (v->discreet) snprintf(out, cap, "Media");
  else safe_name(category, out, cap);
}
// (".part": a sync passes it over, here and on the PC. One place for each that may be at it at once, the
//  same ones again: what a power cut left there is written over by the next)
static volatile int coming[8];
void lv_vault_bring_to(const LvVault *v, LvBring *b) {
  b->path[0] = 0;
  b->place = 0;
  while (b->place < 8 && __sync_lock_test_and_set(&coming[b->place], 1)) b->place++;
  if (b->place == 8) return;
  snprintf(b->path, sizeof b->path, "%s/_app/coming-%d.part", v->root, b->place);
  b->has_key = lv_key(v) != NULL;
  if (b->has_key) memcpy(b->key, lv_key(v), 32);
}
static int copy_in(const LvNew *n, const char *to, const uint8_t *key) { return n->tell ? lv_copy_told(n->tell, n->u, to, key) : lv_copy_file(n->from, to, key); }
int lv_vault_bring(const LvBring *b, const LvNew *n, const uint8_t *data, size_t len) {
  if (!b->path[0] || (!data && !n->from && !n->tell)) return -1;
  char dir[1100];
  snprintf(dir, sizeof dir, "%.*s", (int)(strrchr(b->path, '/') - b->path), b->path);
  mkdir(dir, 0777);
  remove(b->path);
  const uint8_t *key = b->has_key ? b->key : NULL;
  if (data) return lv_write_all(b->path, key, data, len);
  if (n->spare && !key && rename(n->from, b->path) == 0) return 0;
  return copy_in(n, b->path, key);
}
int lv_vault_bring_fits(const LvVault *v, const LvBring *b) {
  const uint8_t *k = lv_key(v);
  return !b->path[0] || (k ? b->has_key && !memcmp(k, b->key, 32) : !b->has_key);
}
void lv_vault_bring_end(LvBring *b) {
  if (!b->path[0]) return;
  remove(b->path);
  memset(b->key, 0, sizeof b->key);
  b->path[0] = 0;
  __sync_lock_release(&coming[b->place]);
}
void lv_vault_bring_clear(const char *root) {
  for (int k = 0; k < 8; k++) {
    if (__sync_lock_test_and_set(&coming[k], 1)) continue; // (on its way right now)
    char p[1100];
    for (int half = 0; half < 2; half++) { snprintf(p, sizeof p, "%s/_app/coming-%d.part%s", root, k, half ? ".part" : ""); remove(p); }
    __sync_lock_release(&coming[k]);
  }
}

void lv_vault_light(const LvVault *v, LvVault *w) {
  memset(w, 0, sizeof *w);
  memcpy(w->root, v->root, sizeof w->root);
  memcpy(w->key, v->key, sizeof w->key);
  w->untraceable = v->untraceable; w->has_key = v->has_key; w->discreet = v->discreet; w->top = v->top;
  size_t n = 0;
  for (int k = 0; k < v->nhead; k++) n += strlen(v->head[k]) + 1;
  w->head = n ? malloc(v->nhead * sizeof *w->head + n) : NULL;
  char *s = w->head ? (char *)(w->head + v->nhead) : NULL;
  for (int k = 0; s && k < v->nhead; k++) { const size_t l = strlen(v->head[k]) + 1; w->head[k] = memcpy(s, v->head[k], l); s += l; }
  if (s) w->nhead = v->nhead;
}
void lv_vault_light_end(LvVault *w) { free(w->head); memset(w, 0, sizeof *w); }
// (index.csv's columns as the PC writes them; a file with others, or in another order, has its own in LvVault.head)
static const char *const COLUMNS[21] = {"id", "uid", "file", "original_name", "category", "kind", "nsfw", "quality", "added", "width", "height",
                                        "duration", "preview_id", "thumb", "thumbhash", "stream_id", "thumb_size", "collection", "collection_cover", "tags", "source"};
static const char *in_column(const LvVault *v, int c, const char *const *val) { // (val: a row's cells, as COLUMNS has them)
  if (!v->nhead) return val[c];
  if (c < 21 && !strcmp(v->head[c], COLUMNS[c])) return val[c];
  for (int k = 0; k < 21; k++) if (!strcmp(v->head[c], COLUMNS[k])) return val[k];
  return "";
}
int lv_vault_add_files(LvVault *v, const LvNew *n, const uint8_t *data, size_t len, const char *ext,
                       const uint8_t *thumb, size_t tlen, int tw, int th, LvAdded *out, const char **why) {
  static const char *msg;
  if (!v || !n || !out) { if (why) *why = "Invalid save arguments"; return -1; }
  if (v->untraceable && !v->has_key) { msg = "The vault is locked"; if (why) *why = msg; return -1; }
  backup_today(v);
  long next = next_uid(v);
  if (!next) { msg = "The vault couldn't be read from the memory card"; if (why) *why = msg; return -1; }
  char uid[16], dir[300], name[400], path[1300], tname[64], tpath[800], tid[128], tb[96];
  snprintf(uid, sizeof uid, "%06ld", next);
  const char *kind = n->kind ? n->kind : "image";
  const char *cat = n->category ? n->category : "Saved";
  const char *added = n->added ? n->added : "";
  const char *orig = n->name ? n->name : "";
  const char *tags = n->tags ? n->tags : "";
  const char *src = n->source ? n->source : "";
  const char *ext_s = (ext && ext[0]) ? ext : "jpg";
  char kind_letter = !strcmp(kind, "video") ? 'v' : !strcmp(kind, "gif") ? 'g' : 'i';
  item_dir(v, cat, dir, sizeof dir);
  if (v->discreet) snprintf(name, sizeof name, "%s_file.%s", uid, ext_s);
  else {
    char ymd[8] = "000000";
    if (strlen(added) >= 10) snprintf(ymd, sizeof ymd, "%.2s%.2s%.2s", added + 2, added + 5, added + 8);
    snprintf(name, sizeof name, "%s_%s_%c%02d%d_%s.%s", uid, ymd, kind_letter, n->nsfw, n->quality > 9 ? 9 : n->quality, dir, ext_s);
  }
  snprintf(path, sizeof path, "%s/%s", v->root, dir);
  mkdir(path, 0777);
  snprintf(path, sizeof path, "%s/%s/%s", v->root, dir, name);
  // (data NULL: the file is here already, n->brought, or at n->from, copied in pieces: a big video never
  //  has to fit in memory)
  int put = data ? lv_write_all(path, lv_key(v), data, len) : n->brought ? (remove(path), rename(n->brought, path)) : copy_in(n, path, lv_key(v));
  if (put != 0) { msg = "The file could not be written (is the memory card full?)"; if (why) *why = msg; return -1; }
  // the thumbnail, made card-sized, in _app/thumbs (named the way the PC's are)
  tid[0] = tpath[0] = 0;
  if (thumb && tlen) {
    snprintf(tpath, sizeof tpath, "%s/_app", v->root);
    mkdir(tpath, 0777);
    snprintf(tpath, sizeof tpath, "%s/_app/thumbs", v->root);
    mkdir(tpath, 0777);
    snprintf(tname, sizeof tname, "%s.jpg", uid);
    snprintf(tpath, sizeof tpath, "%s/_app/thumbs/%s", v->root, tname);
    if (lv_write_all(tpath, lv_key(v), thumb, tlen) != 0) { remove(path); msg = "The thumbnail could not be written (is the memory card full?)"; if (why) *why = msg; return -1; }
    lv_b64url_encode(tname, tb, sizeof tb);
    snprintf(tid, sizeof tid, "thumbs-%s", tb);
  }
  // the row, in index.csv's columns (HEADERS in lib.rs), appended
  char id[24], nsfw[8], q[8], w[16], h[16], d[32], tsize[32];
  snprintf(id, sizeof id, "item-%s", uid);
  snprintf(nsfw, sizeof nsfw, "%d", n->nsfw);
  snprintf(q, sizeof q, "%d", n->quality);
  lv_num_or_empty(n->width, w, sizeof w);
  lv_num_or_empty(n->height, h, sizeof h);
  lv_num_or_empty(n->duration, d, sizeof d);
  if (tw && th) snprintf(tsize, sizeof tsize, "%dx%d", tw, th); else tsize[0] = 0;
  const char *cells[21] = {id, uid, name, orig, cat, kind, nsfw, q, added, w, h, d, "", tid, "", "", tsize, n->collection ? n->collection : "", "", tags, src};
  Buf row = {0};
  for (int k = 0; k < (v->nhead ? v->nhead : 21); k++) { if (k) bstr(&row, ","); csv_cell(&row, in_column(v, k, cells)); }
  bstr(&row, "\r\n");
  char ip[700];
  snprintf(ip, sizeof ip, "%s/index.csv", v->root);
  if (!whole(&row) || lv_append(ip, lv_key(v), row.s, row.n) != 0) {
    free(row.s);
    remove(path);
    if (tpath[0]) remove(tpath);
    msg = "index.csv could not be written"; if (why) *why = msg;
    return -1;
  }
  out->row = row.s;
  struct stat sb;
  out->size = data ? (long long)len : stat(path, &sb) == 0 ? (long long)sb.st_size : 0;
  save_next_uid(v, next + 1);
  if (v->top < next) v->top = next;
  snprintf(out->uid, sizeof out->uid, "%s", uid);
  snprintf(out->name, sizeof out->name, "%s", name);
  snprintf(out->path, sizeof out->path, "%s", path);
  snprintf(out->thumb, sizeof out->thumb, "%s", tid);
  snprintf(out->tsize, sizeof out->tsize, "%s", tsize);
  return 0;
}

char *lv_new_keep(LvNew *n) {
  const char **const s[] = {&n->name, &n->category, &n->kind, &n->tags, &n->source, &n->added, &n->collection};
  size_t all = 1;
  for (size_t k = 0; k < sizeof s / sizeof *s; k++) if (*s[k]) all += strlen(*s[k]) + 1;
  char *b = malloc(all), *d = b;
  for (size_t k = 0; b && k < sizeof s / sizeof *s; k++) {
    if (!*s[k]) continue;
    const size_t l = strlen(*s[k]) + 1;
    memcpy(d, *s[k], l);
    *s[k] = d;
    d += l;
  }
  return b;
}
static int items_room(LvVault *v) { // (for one more. An eighth more each time: one more each time moved the whole list, a megabyte and a half for a big vault)
  if (v->n < v->room) return 1;
  const int room = v->n + v->n / 8 + 32;
  LvItem *items = realloc(v->items, room * sizeof *items);
  LvHot *hot = realloc(v->hot, (room + 1) * sizeof *hot);
  if (items) v->items = items;
  if (hot) v->hot = hot;
  if (!items || !hot) return 0;
  v->room = room;
  return 1;
}
// The new item into the loaded vault, without reading it all again.
int lv_vault_add_memory(LvVault *v, const LvNew *n, const LvAdded *a) {
  if (!v || !n || !a) return -1;
  char id[24];
  const char *uid = a->uid, *fname = a->name, *path = a->path, *tid = a->thumb;
  const char *orig = n->name ? n->name : "", *cat = n->category ? n->category : "", *kind = n->kind ? n->kind : "image";
  const char *added = n->added ? n->added : "", *coll = n->collection ? n->collection : "", *tags = n->tags ? n->tags : "", *src = n->source ? n->source : "";
  const char *tsize = a->tsize;
  snprintf(id, sizeof id, "item-%s", uid);
  // (room for all of it first: an item that has lost a word for want of memory would lose it on the card too)
  int c;
  for (c = 0; c < v->ncats; c++) if (!strcmp(v->cats[c], cat)) break;
  if (c == v->ncats && !grow_cats(v, cat)) return -1;
  const int nh = v->nhead ? v->nhead : 21;
  const char *all[] = {id, uid, fname, orig, cat, kind, added, tid, coll, tags, src, path, tsize};
  size_t need = (size_t)(nh + 2) * sizeof(char *) + 512;
  for (size_t k = 0; k < sizeof all / sizeof *all; k++) need += 2 * (strlen(all[k]) + 1);
  if (!arena_room(&v->arena, need)) return -1;
  if (!items_room(v)) return -1;
  LvItem *it = &v->items[v->n];
  memset(it, 0, sizeof *it);
  it->id = arena_dup(&v->arena, id); it->uid = arena_dup(&v->arena, uid); it->file = arena_dup(&v->arena, fname);
  it->name = arena_dup(&v->arena, orig); it->category = arena_dup(&v->arena, cat); it->kind = arena_dup(&v->arena, kind);
  it->added = arena_dup(&v->arena, added); it->preview_id = arena_dup(&v->arena, ""); it->thumb = arena_dup(&v->arena, tid);
  it->collection = arena_dup(&v->arena, coll); it->tags = arena_dup(&v->arena, tags); it->source = arena_dup(&v->arena, src);
  it->path = arena_dup(&v->arena, path);
  {
    // its cells, in the file's own column order (as the row appended was, by name)
    char nsfw[8], q[8], w[16], h[16], d[32];
    snprintf(nsfw, sizeof nsfw, "%d", n->nsfw);
    snprintf(q, sizeof q, "%d", n->quality);
    lv_num_or_empty(n->width, w, sizeof w);
    lv_num_or_empty(n->height, h, sizeof h);
    lv_num_or_empty(n->duration, d, sizeof d);
    const char *val[21] = {it->id, it->uid, it->file, it->name, it->category, it->kind, nsfw, q, it->added, w, h, d, "", it->thumb, "", "", tsize, it->collection, "", it->tags, it->source};
    it->cells = arena_cells(&v->arena, nh);
    it->ncells = it->cells ? nh : 0;
    for (int c = 0; c < it->ncells; c++) it->cells[c] = arena_dup(&v->arena, in_column(v, c, val));
  }
  it->nsfw = n->nsfw; it->quality = n->quality; it->width = n->width; it->height = n->height; it->duration = n->duration;
  it->view = -1;
  it->bytes = a->size;
  const long no = strtol(uid, NULL, 10);
  if (no > v->top) v->top = no;
  v->cat_counts[c]++;
  hot_of(v, v->n, c);
  v->n++;
  lv_vault_moved(v);
  return 0;
}
int lv_vault_add(LvVault *v, const LvNew *n, const uint8_t *data, size_t len, const char *ext,
                 const uint8_t *thumb, size_t tlen, int tw, int th, const char **why) {
  LvAdded a;
  if (lv_vault_add_files(v, n, data, len, ext, thumb, tlen, tw, th, &a, why) != 0) return -1;
  free(a.row);
  lv_vault_add_memory(v, n, &a); // (out of memory: it's on the card all the same, and shows next time)
  return 0;
}

// ---------- editing ----------

static int head_col(const LvVault *v, const char *name) {
  for (int k = 0; k < v->nhead; k++) if (!strcmp(v->head[k], name)) return k;
  return -1;
}

// (the sync logs: below, with the merge)
static int is_editable(const char *c);
static void now_at(char *out, size_t cap);
static int log_row(Buf *b, const char *const *cells, int n);
static int log_deleted_item(Buf *b, const LvItem *it);
static Buf pend_deleted, pend_edits; // (rows, each "\r\n"-led)
static int cat_for(LvVault *v, const char *name) { // (its place in cats, made if it's a new one. -1: no memory for that)
  int c = 0;
  while (c < v->ncats && strcmp(v->cats[c], name)) c++;
  return c < v->ncats || grow_cats(v, name) ? c : -1;
}
// Cell k of an item says x from here on (the vault's own string), and so do the fields that are this cell. cat: a category's place
static void cell_is(LvVault *v, int i, int k, char *x, int cat) {
  LvItem *it = &v->items[i];
  LvHot *h = &v->hot[i];
  const char *const column = v->head[k];
  __atomic_store_n(&it->cells[k], x, __ATOMIC_RELEASE); // (another thread may be at lv_csv_text: the old text or the new, whole)
  if (!strcmp(column, "category")) {
    it->category = x;
    if (h->cat >= 0 && h->cat < v->ncats) v->cat_counts[h->cat]--;
    v->cat_counts[cat]++;
    h->cat = (int16_t)cat;
  } else if (!strcmp(column, "tags")) it->tags = x;
  else if (!strcmp(column, "collection")) it->collection = x;
  else if (!strcmp(column, "collection_cover")) it->cover = !strcmp(x, "1");
  else if (!strcmp(column, "original_name")) it->name = x;
  else if (!strcmp(column, "nsfw")) { it->nsfw = (int)int_of(x); h->nsfw = in_byte(it->nsfw); }
  else if (!strcmp(column, "duration")) it->duration = strtod(x, NULL);
  else if (!strcmp(column, "width")) { it->width = (int)int_of(x); hot_shape(v, i); }
  else if (!strcmp(column, "height")) { it->height = (int)int_of(x); hot_shape(v, i); }
  else if (!strcmp(column, "quality")) { it->quality = (int)int_of(x); h->quality = in_byte(it->quality); }
  // (these change by a sync only)
  else if (!strcmp(column, "id")) it->id = x;
  else if (!strcmp(column, "uid")) it->uid = x;
  else if (!strcmp(column, "file")) it->file = x;
  else if (!strcmp(column, "preview_id")) it->preview_id = x;
  else if (!strcmp(column, "thumb")) it->thumb = x;
  else if (!strcmp(column, "source")) { it->source = x; h->src = *x ? lv_hash64(x) : 0; }
  else if (!strcmp(column, "added")) { it->added = x; h->added = lv_time_key(x, 14); }
  else if (!strcmp(column, "kind")) { it->kind = x; h->kind = kind_of(x); }
  if (!strcmp(column, "category") || !strcmp(column, "tags") || !strncmp(column, "collection", 10) || !strcmp(column, "original_name") || !strcmp(column, "kind")) hot_page(v, i);
  v->index_dirty = 1;
}
int lv_item_set(LvVault *v, int i, const char *column, const char *value) {
  if (i < 0 || i >= v->n) return -1;
  int k = head_col(v, column);
  LvItem *it = &v->items[i];
  if (k < 0 || k >= it->ncells) return -1;
  if (!value) value = "";
  // (room for all of it first, or nothing's changed)
  int cat = -1;
  if (!strcmp(column, "category") && (cat = cat_for(v, value)) < 0) return -1;
  if (!arena_room(&v->arena, strlen(value) + 1)) return -1;
  if (is_editable(column) && strcmp(it->cells[k] ? it->cells[k] : "", value) && it->id && it->id[0]) {
    char at[40];
    now_at(at, sizeof at);
    const char *const c[4] = {it->id, column, value, at};
    if (log_row(&pend_edits, c, 4) != 0) return -1;
  }
  cell_is(v, i, k, arena_dup(&v->arena, value), cat);
  return 0;
}

// ---------- what a sync with Google Drive brings into a vault that's open ----------
// (fold.h's steps, done by lists_card.c. None of it goes into the sync logs: both sides know of it)

// An item's row as long as the columns are (a line that ended early in the file has fewer cells). 0: no memory for it
static int row_whole(LvVault *v, int i, int n) {
  LvItem *it = &v->items[i];
  if (it->ncells >= n) return 1;
  char **c = arena_cells(&v->arena, n);
  if (!c) return 0;
  for (int k = 0; k < n; k++) c[k] = k < it->ncells ? it->cells[k] : empty_;
  it->cells = c; // (the row before is the arena's still: the writer may be at it)
  it->ncells = n;
  return 1;
}
int lv_sync_columns(LvVault *v, char **head, int n) {
  int more = 0;
  size_t words = 0;
  for (int k = 0; k < n; k++) if (head_col(v, head[k]) < 0) { more++; words += strlen(head[k]) + 1; }
  if (!more) return 0;
  const int all = v->nhead + more;
  if (!arena_room(&v->arena, (size_t)(all + 2) * sizeof(char *) + words)) return -1;
  for (int i = 0; i < v->n; i++) if (!row_whole(v, i, all)) return -1; // (longer rows than there are columns do no harm)
  char **h = arena_cells(&v->arena, all);
  if (!h) return -1;
  memcpy(h, v->head, (size_t)v->nhead * sizeof *h);
  int at = v->nhead;
  for (int k = 0; k < n; k++) if (head_col(v, head[k]) < 0) h[at++] = arena_dup(&v->arena, head[k]);
  v->head = h;
  v->nhead = at;
  v->index_dirty = 1;
  return 1;
}
int lv_sync_cell(LvVault *v, int i, const char *column, const char *was, const char *now) {
  const int k = i >= 0 && i < v->n ? head_col(v, column) : -1;
  if (k < 0) return 0;
  const LvItem *it = &v->items[i];
  if (strcmp(k < it->ncells ? it->cells[k] : "", was)) return 0; // (it's been changed here meanwhile: that stays, and goes with the next sync)
  int cat = -1;
  if (!row_whole(v, i, v->nhead) || (!strcmp(column, "category") && (cat = cat_for(v, now)) < 0) || !arena_room(&v->arena, strlen(now) + 1)) return -1;
  cell_is(v, i, k, arena_dup(&v->arena, now), cat);
  return 1;
}
// (an item's fields from its cells)
static void fields_of(const LvVault *v, LvItem *it) {
  static const char *const names[18] = {"id", "uid", "file", "original_name", "category", "kind", "added", "preview_id", "thumb", "collection", "tags", "source",
                                        "nsfw", "quality", "width", "height", "duration", "collection_cover"};
  char *f[18];
  for (int k = 0; k < 18; k++) { const int c = head_col(v, names[k]); f[k] = c >= 0 && c < it->ncells ? it->cells[c] : empty_; }
  it->id = f[0]; it->uid = f[1]; it->file = f[2]; it->name = f[3]; it->category = f[4]; it->kind = f[5]; it->added = f[6]; it->preview_id = f[7];
  it->thumb = f[8]; it->collection = f[9]; it->tags = f[10]; it->source = f[11];
  it->nsfw = (int)int_of(f[12]); it->quality = (int)int_of(f[13]); it->width = (int)int_of(f[14]); it->height = (int)int_of(f[15]);
  const char *end;
  it->duration = number(f[16], &end);
  it->cover = !strcmp(f[17], "1");
}
int lv_sync_item(LvVault *v, char **head, int nhead, char **row, int ncells, const char *path, long long bytes) {
  if (!v->nhead || !items_room(v)) return -1;
  size_t need = (size_t)(v->nhead + 2) * sizeof(char *) + (path ? strlen(path) + 1 : 0);
  for (int k = 0; k < v->nhead; k++) need += strlen(cell(row, ncells, col(head, nhead, v->head[k]))) + 1;
  if (!arena_room(&v->arena, need)) return -1;
  const int cat = cat_for(v, cell(row, ncells, col(head, nhead, "category")));
  if (cat < 0) return -1;
  LvItem *it = &v->items[v->n];
  memset(it, 0, sizeof *it);
  it->cells = arena_cells(&v->arena, v->nhead);
  it->ncells = v->nhead;
  for (int k = 0; k < v->nhead; k++) it->cells[k] = arena_dup(&v->arena, cell(row, ncells, col(head, nhead, v->head[k])));
  fields_of(v, it);
  it->path = path ? arena_dup(&v->arena, path) : NULL;
  it->bytes = bytes;
  it->view = -1;
  const long no = strtol(it->uid, NULL, 10);
  if (no > v->top) v->top = no;
  v->cat_counts[cat]++;
  hot_of(v, v->n, cat);
  v->index_dirty = 1;
  lv_vault_moved(v);
  return v->n++;
}
int lv_sync_path(LvVault *v, int i, const char *path, long long bytes) {
  LvItem *it = &v->items[i];
  if (path && (!it->path || strcmp(path, it->path))) {
    if (!arena_room(&v->arena, strlen(path) + 1)) return -1;
    it->path = arena_dup(&v->arena, path);
  } else if (!path) it->path = NULL;
  it->bytes = bytes;
  return 0;
}
void lv_sync_count(LvVault *v, int i, long long views, const char *last, long long likes, const char *last_like, double secs) {
  LvView *w = row_for(v, &v->items[i]);
  w->views = w->views + views < 0 ? 0 : w->views + views;
  w->likes = w->likes + likes < 0 ? 0 : w->likes + likes;
  if (isfinite(secs)) w->seconds = w->seconds + secs < 0 ? 0 : w->seconds + secs;
  if (last) later(v, &w->last, last);
  if (last_like) later(v, &w->last_like, last_like);
  v->views_dirty = 1;
}
int lv_sync_uncount(LvVault *v, const char *const *ids, int n) {
  if (!n || !v->nviews) return 0;
  Map gone = map_new(n);
  int *to = malloc((size_t)v->nviews * sizeof *to), w = 0;
  if (!to || !gone.cap) { free(to); map_free(&gone); return -1; }
  for (int k = 0; k < n; k++) map_put(&gone, ids[k], "");
  for (int k = 0; k < v->nviews; k++) {
    if (map_get(&gone, v->views[k].id)) { to[k] = -1; continue; }
    to[k] = w;
    v->views[w++] = v->views[k];
  }
  const int out = v->nviews - w;
  for (int i = 0; out && i < v->n; i++) if (v->items[i].view >= 0) v->hot[i].view = v->items[i].view = to[v->items[i].view];
  v->nviews = w;
  if (out) v->views_dirty = 1;
  map_free(&gone);
  free(to);
  return out;
}
// (rows of the edits' log that aren't on the card yet: with the item's new id. 0: no memory for it, they're as they were)
static int pending_renamed(const char *id, const char *nid) {
  if (!pend_edits.s || !strstr(pend_edits.s, id)) return 1;
  Buf b = {0};
  const size_t l = strlen(id);
  for (const char *p = pend_edits.s, *e; *p; p = e) { // ("\r\nid,column,value,at" each; a value may have line ends in it, in quotes)
    int quoted = 0;
    for (e = p + 2; *e && (quoted || *e != '\r'); e++) if (*e == '"') quoted ^= 1;
    if (!strncmp(p + 2, id, l) && p[2 + l] == ',') { bput(&b, p, 2); bstr(&b, nid); bput(&b, p + 2 + l, (size_t)(e - p) - 2 - l); }
    else bput(&b, p, (size_t)(e - p));
  }
  if (b.bad || !b.s) { free(b.s); return 0; }
  free(pend_edits.s);
  pend_edits = b;
  return 1;
}
int lv_vault_renumber(LvVault *v, int i, const LvNumber *to, const char *path) {
  LvItem *it = &v->items[i];
  const char *const names[6] = {"id", "uid", "file", "thumb", "preview_id", "stream_id"}, *const val[6] = {to->id, to->uid, to->file, to->thumb, to->clip, to->stream};
  size_t need = path ? strlen(path) + 1 : 0;
  for (int k = 0; k < 6; k++) need += val[k] ? strlen(val[k]) + 1 : 0;
  if (!row_whole(v, i, v->nhead) || !arena_room(&v->arena, need) || !pending_renamed(it->id, to->id)) return -1;
  for (int k = 0; k < 6; k++) {
    const int c = val[k] ? head_col(v, names[k]) : -1;
    if (c >= 0) cell_is(v, i, c, arena_dup(&v->arena, val[k]), -1);
  }
  if (path) it->path = arena_dup(&v->arena, path);
  if (it->view >= 0) { v->views[it->view].id = it->id; v->views[it->view].uid = it->uid; v->views_dirty = 1; }
  const long no = strtol(it->uid, NULL, 10);
  if (no > v->top) v->top = no;
  v->index_dirty = 1;
  lv_vault_moved(v);
  return 0;
}

char *lv_index_csv(const LvVault *v) {
  int nrows = v->n + 1;
  char ***rows = malloc(nrows * sizeof *rows);
  int *nc = malloc(nrows * sizeof *nc);
  if (!rows || !nc) { free(rows); free(nc); lv_oom = 1; return NULL; }
  rows[0] = v->head;
  nc[0] = v->nhead;
  for (int i = 0; i < v->n; i++) { rows[i + 1] = v->items[i].cells; nc[i + 1] = v->items[i].ncells; }
  char *t = lv_csv_text(rows, nc, nrows);
  free(rows);
  free(nc);
  return t;
}

int lv_vault_save_index(LvVault *v) {
  if (!v->index_dirty) return 0;
  if (!v->nhead) return -1; // (never write a file without its columns)
  backup_today(v);
  if (lv_vault_flush_logs(v) != 0) return -1;
  char *t = lv_index_csv(v);
  if (!t) return -1;
  char p[700];
  snprintf(p, sizeof p, "%s/index.csv", v->root);
  int r = lv_write_all(p, lv_key(v), t, strlen(t));
  free(t);
  if (r == 0) v->index_dirty = 0;
  return r;
}

int lv_delete_for_good; // (1: a deleted item's files are removed, not kept in _trash)
volatile unsigned lv_trashed;
void (*lv_trash_first)(const char *path);
int lv_trash(const char *root, const char *path, int for_good) {
  if (lv_trash_first) lv_trash_first(path);
  if (!path || !path[0]) return 0;
  struct stat st;
  if (stat(path, &st) != 0) return errno == ENOENT || errno == ENOTDIR ? 0 : -1;
  if (for_good) return remove(path) == 0 ? 0 : -1;
  char bin[700], to[1400];
  snprintf(bin, sizeof bin, "%s/_trash", root);
  mkdir(bin, 0777);
  const char *name = strrchr(path, '/');
  snprintf(to, sizeof to, "%s/%s", bin, name ? name + 1 : path);
  remove(to);
  return rename(path, to) == 0 || (lv_copy_file(path, to, NULL) == 0 && remove(path) == 0) ? 0 : -1;
}
static void to_trash(LvVault *v, const char *path) { lv_trashed++; lv_trash(v->root, path, lv_delete_for_good); }

// Many items out at once: the list closed up in one pass (one lv_vault_delete each moved the whole
// list along once per item), the files not touched; their paths noted in *trash (its first line "1"
// or "0": deleted for good, or to _trash), for lv_trash_lines to move later, off the drawing thread.
int lv_vault_remove(LvVault *v, const unsigned char *drop, char **trash, char **noted) {
  // (what's to be said of them first: with no memory for all of that nothing's changed, -1. One missing from the log
  //  would come back from the PC)
  Buf b = {0}, rows = {0};
  if (trash) *trash = NULL;
  if (noted) *noted = NULL;
  bstr(&b, lv_delete_for_good ? "1\n" : "0\n");
  int w = 0, gone = 0, bad = 0;
  for (int i = 0; i < v->n; i++) {
    if (!drop[i]) continue;
    const LvItem *it = &v->items[i];
    bad |= log_deleted_item(&rows, it) != 0;
    char p[1100];
    if (it->path && it->path[0]) { bstr(&b, it->path); bstr(&b, "\n"); }
    if (lv_clip_name(v, it, p, sizeof p)) { bstr(&b, p); bstr(&b, "\n"); } // (not looked for here: lv_trash_lines passes over what isn't there)
    if (it->thumb[0] && !strchr(it->thumb, ':') && app_file(v, it->thumb, p, sizeof p)) { bstr(&b, p); bstr(&b, "\n"); }
    gone++;
  }
  if (!whole(&b) || bad) { free(b.s); free(rows.s); return -1; }
  for (int i = 0; i < v->n; i++) {
    if (!drop[i]) {
      if (w != i) { v->items[w] = v->items[i]; v->hot[w] = v->hot[i]; }
      w++;
    } else if (v->hot[i].cat >= 0 && v->hot[i].cat < v->ncats) v->cat_counts[v->hot[i].cat]--;
  }
  v->n = w;
  if (gone) { v->index_dirty = 1; lv_vault_moved(v); }
  if (noted) *noted = rows.s; else lv_vault_removed(rows.s);
  if (trash) *trash = b.s; else free(b.s);
  return gone;
}
// (rows that couldn't be put with the ones before them, for want of memory: tried again as they're written)
static char *aside[8];
static int rows_on(Buf *b, char *rows) { // (rows, malloc'd, on b's end; 0 with no memory for it: they're still the caller's)
  if (!rows || !rows[0]) { free(rows); return 1; }
  const size_t n = strlen(rows);
  if (!b->n) { free(b->s); *b = (Buf){.s = rows, .n = n, .cap = n + 1}; return 1; }
  if (!broom(b, n)) { b->bad = 0; return 0; }
  bput(b, rows, n);
  free(rows);
  return 1;
}
void lv_vault_removed(char *noted) {
  if (rows_on(&pend_deleted, noted)) return;
  for (int k = 0; k < 8; k++) if (!aside[k]) { aside[k] = noted; return; }
  free(noted);
}
static void aside_in(void) { for (int k = 0; k < 8; k++) if (aside[k] && rows_on(&pend_deleted, aside[k])) aside[k] = NULL; }
volatile int lv_trash_left, lv_trash_good;
void lv_trash_lines(const char *root, char *lines) {
  if (!lines) return;
  int for_good = lines[0] == '1', n = 0;
  for (char *q = strchr(lines, '\n'); q && q[1]; q = strchr(q + 1, '\n')) n++;
  lv_trash_good = for_good;
  lv_trash_left = n;
  char *p = strchr(lines, '\n');
  while (p && *++p) {
    char *e = strchr(p, '\n');
    if (e) *e = 0;
    lv_trashed++;
    lv_trash(root, p, for_good);
    if (lv_trash_left > 0) lv_trash_left--;
    if (!e) break;
    p = e;
  }
  lv_trash_left = 0;
}

int lv_vault_delete(LvVault *v, int i, int save) {
  if (i < 0 || i >= v->n) return -1;
  LvItem *it = &v->items[i];
  if (log_deleted_item(&pend_deleted, it) != 0) return -1;
  // its file, its clip, and its thumbnail when that's a file of its own (not a slice of a pack)
  to_trash(v, it->path);
  char p[1100];
  if (lv_clip_path(v, it, p, sizeof p)) to_trash(v, p);
  if (it->thumb[0] && !strchr(it->thumb, ':') && app_file(v, it->thumb, p, sizeof p)) to_trash(v, p);
  if (v->hot[i].cat >= 0 && v->hot[i].cat < v->ncats) v->cat_counts[v->hot[i].cat]--;
  memmove(&v->items[i], &v->items[i + 1], (size_t)(v->n - i - 1) * sizeof *v->items);
  memmove(&v->hot[i], &v->hot[i + 1], (size_t)(v->n - i - 1) * sizeof *v->hot);
  v->n--;
  v->index_dirty = 1;
  lv_vault_moved(v);
  return save ? lv_vault_save_index(v) : 0;
}

// ---------- searching ----------

void lv_search_compile(const char *q, LvSearch *s) {
  memset(s, 0, sizeof *s);
  const char *p = q;
  while (*p && s->n < 24) {
    while (*p == ' ') p++;
    const char *e = p;
    while (*e && *e != ' ') e++;
    if (e > p) {
      char mode = '+';
      if (*p == '-' || *p == '~') { mode = *p; p++; }
      size_t n = (size_t)(e - p);
      if (n > 0 && n < 64) {
        for (size_t k = 0; k < n; k++) s->words[s->n][k] = (char)((p[k] >= 'A' && p[k] <= 'Z') ? p[k] + 32 : p[k]);
        s->words[s->n][n] = 0;
        s->mode[s->n++] = mode;
      }
    }
    p = e;
  }
}

static int ci_contains(const char *hay, const char *needle) {
  size_t n = strlen(needle);
  for (; *hay; hay++) {
    size_t k = 0;
    while (k < n && hay[k] && ((hay[k] >= 'A' && hay[k] <= 'Z') ? hay[k] + 32 : hay[k]) == needle[k]) k++;
    if (k == n) return 1;
  }
  return 0;
}
// a tag in the item's tags (exactly, or up to a * at the end; case doesn't matter)
static int has_tag(const char *tags, const char *w) {
  size_t wl = strlen(w);
  int star = wl && w[wl - 1] == '*';
  if (star) wl--;
  const char *p = tags;
  while (*p) {
    while (*p == ' ') p++;
    const char *e = p;
    while (*e && *e != ' ') e++;
    size_t n = (size_t)(e - p);
    if (n && (star ? n >= wl : n == wl)) {
      size_t k = 0;
      while (k < wl && ((p[k] >= 'A' && p[k] <= 'Z') ? p[k] + 32 : p[k]) == w[k]) k++;
      if (k == wl) return 1;
    }
    p = e;
  }
  return 0;
}
static int word_matches(const char *w, const LvItem *it) {
  if (has_tag(it->tags, w)) return 1;
  if (strchr(w, '*') || strchr(w, ':')) return 0;
  return ci_contains(it->name, w) || ci_contains(it->category, w) || ci_contains(it->collection, w);
}
int lv_search_match(const LvSearch *s, const LvItem *it) {
  int any = 0, any_ok = 0;
  for (int k = 0; k < s->n; k++) {
    int m = word_matches(s->words[k], it);
    if (s->mode[k] == '+' && !m) return 0;
    if (s->mode[k] == '-' && m) return 0;
    if (s->mode[k] == '~') { any = 1; any_ok |= m; }
  }
  return !any || any_ok;
}

// ---------- copies from a Drive sync ----------

// "index (from Drive).csv" is a copy of index.csv (is_conflict_copy in lib.rs): the name starts with
// the base, then something that isn't a letter, digit or dot, and ends in .csv.
static int is_conflict_copy(const char *name, const char *base) {
  size_t n = strlen(name), b = strlen(base);
  if (n <= b + 4 || strncasecmp(name, base, b) || strcasecmp(name + n - 4, ".csv")) return 0;
  unsigned char c = (unsigned char)name[b];
  return !(isalnum(c) || c == '.' || c >= 0x80);
}
static double num_of(const char *s) { return s && *s ? atof(s) : 0; }

// ---------- the sync logs (docs/VAULT_FORMAT.md in the main repository; vaultsync.rs there) ----------
// _app/deleted.csv (id,uid,deleted_at): items deleted here, never brought back by a fold and taken out
// where another copy still lists them. _app/edits.csv (id,column,value,at): the last change to each
// of an item's details; on a fold the latest change wins, column by column. Rows noted here are kept
// in memory and written with the index (lv_vault_flush_logs).
static const char *const EDITABLE[] = {"category", "nsfw", "quality", "collection", "collection_cover", "tags", "original_name"};
#define NEDITABLE 7
#define TOMBSTONE_DAYS 365
static int is_editable(const char *c) {
  for (int k = 0; k < NEDITABLE; k++) if (!strcmp(c, EDITABLE[k])) return 1;
  return 0;
}
static void now_at(char *out, size_t cap) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  time_t t = tv.tv_sec;
  struct tm g;
  gmtime_r(&t, &g);
  char d[24];
  strftime(d, sizeof d, "%Y-%m-%dT%H:%M:%S", &g);
  snprintf(out, cap, "%s.%03dZ", d, (int)(tv.tv_usec / 1000));
}
// (the row whole, or -1 and b as it was)
static int log_row(Buf *b, const char *const *cells, int n) {
  const size_t n0 = b->n;
  bstr(b, "\r\n");
  for (int k = 0; k < n; k++) { if (k) bstr(b, ","); csv_cell(b, cells[k]); }
  if (!b->bad) return 0;
  b->n = n0; b->bad = 0;
  if (b->s) b->s[n0] = 0;
  return -1;
}
static int log_deleted_item(Buf *b, const LvItem *it) {
  char at[40];
  now_at(at, sizeof at);
  const char *const c[3] = {it->id, it->uid, at};
  return it->id && it->id[0] ? log_row(b, c, 3) : 0;
}
static const struct { const char *name, *head; } LOGS[2] = {{"_app/deleted.csv", "id,uid,deleted_at"}, {"_app/edits.csv", "id,column,value,at"}};
// rows (each "\r\n"-led) added to an _app log, made with its header when it isn't there
static int log_add(const char *root, const uint8_t *key, int which, const char *rows, size_t n) {
  if (!n) return 0;
  char p[700];
  snprintf(p, sizeof p, "%s/_app", root);
  mkdir(p, 0777);
  snprintf(p, sizeof p, "%s/%s", root, LOGS[which].name);
  int lost;
  char *old = read_in(root, key, LOGS[which].name, &lost);
  if (lost) return -1; // (never written anew without what's in it)
  Buf b = {0};
  if (old && old[0]) {
    size_t k = strlen(old);
    while (k && (old[k - 1] == '\r' || old[k - 1] == '\n')) k--;
    bput(&b, old, k);
  } else {
    bstr(&b, "\xEF\xBB\xBF");
    bstr(&b, LOGS[which].head);
  }
  free(old);
  bput(&b, rows, n);
  int r = whole(&b) ? lv_write_all(p, key, b.s, b.n) : -1;
  free(b.s);
  return r;
}
char *lv_log_rows(int deleted) {
  if (deleted) aside_in();
  const Buf *b = deleted ? &pend_deleted : &pend_edits;
  return strdup(b->n ? b->s : "");
}
char *lv_log_text(const char *root, const uint8_t *key, int deleted, const char *rows) {
  const int w = deleted ? 0 : 1;
  int lost;
  char *t = read_in(root, key, LOGS[w].name, &lost);
  if (lost) return NULL;
  Buf b = {0};
  const char *s = t ? t : "";
  if (!strncmp(s, "\xEF\xBB\xBF", 3)) s += 3;
  bstr(&b, *s ? s : LOGS[w].head);
  free(t);
  if (rows) bstr(&b, rows);
  return whole(&b);
}
void lv_logs_take(char *rows[2]) {
  aside_in();
  Buf *const b[2] = {&pend_deleted, &pend_edits};
  for (int k = 0; k < 2; k++) {
    rows[k] = b[k]->n ? b[k]->s : NULL;
    if (!rows[k]) free(b[k]->s);
    memset(b[k], 0, sizeof *b[k]);
  }
}
int lv_logs_put(const char *root, const uint8_t *key, char *rows[2]) {
  int r = 0;
  for (int k = 0; k < 2; k++) {
    if (!rows[k]) continue;
    if (log_add(root, key, k, rows[k], strlen(rows[k])) == 0) { free(rows[k]); rows[k] = NULL; } else r = -1;
  }
  return r;
}
int lv_vault_flush_logs(LvVault *v) {
  int r = 0;
  aside_in();
  Buf *const b[2] = {&pend_deleted, &pend_edits};
  for (int k = 0; k < 2; k++) {
    if (!b[k]->n) continue;
    if (log_add(v->root, lv_key(v), k, b[k]->s, b[k]->n) == 0) { free(b[k]->s); memset(b[k], 0, sizeof *b[k]); } else r = -1;
  }
  return r;
}

// ---------- many items by their ids ----------
int lv_ids_find(LvIds *t, const LvVault *v, const char *id) {
  if (!id[0]) return -1;
  if (!t->at || t->listed != v->listed || t->n != v->n) {
    unsigned cap = 64;
    while (cap < (unsigned)v->n * 2) cap *= 2;
    int *at = cap == t->mask + 1 && t->at ? t->at : realloc(t->at, cap * sizeof *at);
    if (!at) { // (no room for it: looked through one by one after all)
      for (int i = 0; i < v->n; i++) if (!strcmp(v->items[i].id, id)) return i;
      return -1;
    }
    t->at = at; t->mask = cap - 1; t->n = v->n; t->listed = v->listed;
    memset(at, 0xFF, cap * sizeof *at);
    for (int i = v->n - 1; i >= 0; i--) { // (backwards: of two with one id the first is found, as ever)
      unsigned h = id_hash(v->items[i].id) & t->mask;
      while (at[h] >= 0 && strcmp(v->items[at[h]].id, v->items[i].id)) h = (h + 1) & t->mask;
      at[h] = i;
    }
  }
  for (unsigned h = id_hash(id) & t->mask; t->at[h] >= 0; h = (h + 1) & t->mask) if (!strcmp(v->items[t->at[h]].id, id)) return t->at[h];
  return -1;
}
void lv_ids_free(LvIds *t) { free(t->at); memset(t, 0, sizeof *t); }

// (What's missing here for want of memory, or as the card can't be read, would pass for "not deleted", "not changed",
//  "not there": lv_oom then says so, and nothing of the merge is done, the copies kept for the next time.)
static char *read_or_stop(LvVault *v, const char *name) {
  int lost;
  char *t = read_text(v, name, &lost);
  if (lost) lv_oom = 1;
  return t;
}
// id -> when deleted (the latest; older than TOMBSTONE_DAYS left out)
// (1: the item with that number, added then, was deleted: not another that has its number since, added days after. As fold.c)
static int its_tomb(const Map *tomb, const char *id, const char *added) {
  const char *at = map_get(tomb, id);
  return at && !(*at && *added && lv_time_key(added, 8) > lv_time_key(at, 8) + 1);
}
static Map read_tombstones(LvVault *v, int *count) {
  *count = 0;
  char *t = read_or_stop(v, "_app/deleted.csv");
  LvCsv c = {0};
  if (t) lv_csv_take(t, &c);
  Map m = map_new(c.nrows + 8);
  time_t cutt = time(NULL) - (time_t)TOMBSTONE_DAYS * 86400;
  struct tm g;
  gmtime_r(&cutt, &g);
  char cut[32];
  strftime(cut, sizeof cut, "%Y-%m-%dT%H:%M:%S", &g);
  if (c.nrows) {
    int ci = col(c.rows[0], c.ncells[0], "id"), ca = col(c.rows[0], c.ncells[0], "deleted_at");
    for (int r = 1; r < c.nrows; r++) {
      const char *id = cell(c.rows[r], c.ncells[r], ci), *at = cell(c.rows[r], c.ncells[r], ca);
      if (!*id || (*at && strcmp(at, cut) < 0)) continue;
      const char *o = map_get(&m, id);
      if (!o) (*count)++;
      if (!o || strcmp(at, o) > 0) map_set(&m, id, at);
    }
  }
  lv_csv_free(&c);
  return m;
}
// "id\x01column" -> "at\x01value", the latest change to each
static Map read_edits(LvVault *v) {
  char *t = read_or_stop(v, "_app/edits.csv");
  LvCsv c = {0};
  if (t) lv_csv_take(t, &c);
  Map m = map_new(c.nrows + 8);
  Buf val = {0};
  if (c.nrows) {
    char **h = c.rows[0];
    int nh = c.ncells[0], ci = col(h, nh, "id"), cc = col(h, nh, "column"), cv = col(h, nh, "value"), ca = col(h, nh, "at");
    for (int r = 1; r < c.nrows; r++) {
      char **row = c.rows[r];
      int n = c.ncells[r];
      const char *id = cell(row, n, ci), *cn = cell(row, n, cc), *at = cell(row, n, ca);
      if (!*id || !is_editable(cn)) continue;
      char key[300];
      snprintf(key, sizeof key, "%s\x01%s", id, cn);
      const char *o = map_get(&m, key);
      if (o) {
        char oat[64];
        snprintf(oat, sizeof oat, "%.*s", (int)strcspn(o, "\x01"), o);
        if (strcmp(at, oat) <= 0) continue;
      }
      val.n = 0; // (as long as it is: a picture can have more words than fit two thousand letters)
      bstr(&val, at); bstr(&val, "\x01"); bstr(&val, cell(row, n, cv));
      if (!val.bad) map_set(&m, key, val.s);
    }
  }
  free(val.s);
  lv_csv_free(&c);
  return m;
}
// A copy of a log ("deleted (from Drive).csv" in _app): its rows joined to ours, the copy put away.
static void park_copy(LvVault *v, const char *from, const char *name);
// (how many, or -1: one of them couldn't be, and is still there)
static int fold_log_copies(LvVault *v) {
  char dir[700];
  snprintf(dir, sizeof dir, "%s/_app", v->root);
  errno = 0;
  DIR *d = opendir(dir);
  if (!d) return errno == ENOENT ? 0 : -1;
  char names[8][256];
  int n = 0, done = 0, lost = 0;
  struct dirent *e;
  while (n < 8 && (e = next_in(d, &lost))) {
    if ((is_conflict_copy(e->d_name, "deleted") || is_conflict_copy(e->d_name, "edits")) && strlen(e->d_name) < sizeof names[0])
      snprintf(names[n++], sizeof names[0], "%s", e->d_name);
  }
  closedir(d);
  lost |= n == 8; // (there may be more: the next time)
  for (int k = 0; k < n; k++) {
    int del = is_conflict_copy(names[k], "deleted");
    char p[1000];
    if ((size_t)snprintf(p, sizeof p, "%s/%s", dir, names[k]) >= sizeof p) continue;
    int gone;
    char *t = (char *)lv_read_there(p, lv_key(v), NULL, &gone);
    lost |= gone;
    if (!t) continue;
    LvCsv c, own = {0};
    lv_csv_take(t, &c);
    char *mine = read_or_stop(v, LOGS[del ? 0 : 1].name);
    if (mine) lv_csv_take(mine, &own);
    Map had = map_new(own.nrows + c.nrows + 8); // (a row that's in ours already isn't put there again)
    Buf rows = {0};
    static const char *dh[] = {"id", "uid", "deleted_at"}, *eh[] = {"id", "column", "value", "at"};
    const char **h = del ? dh : eh;
    int nh = del ? 3 : 4;
    for (int its = 0; its < 2; its++) {
      const LvCsv *l = its ? &c : &own;
      int map[4];
      for (int j = 0; j < nh && l->nrows; j++) map[j] = col(l->rows[0], l->ncells[0], h[j]);
      for (int r = 1; r < l->nrows && !lv_oom; r++) {
        const char *cells[4];
        Buf one = {0};
        for (int j = 0; j < nh; j++) { cells[j] = cell(l->rows[r], l->ncells[r], map[j]); bstr(&one, cells[j]); bstr(&one, "\x01"); }
        if (one.bad) lv_oom = 1;
        else if (*cells[0] && !map_get(&had, one.s)) { map_put(&had, one.s, ""); if (its && log_row(&rows, cells, nh) != 0) lv_oom = 1; }
        free(one.s);
      }
    }
    map_free(&had);
    lv_csv_free(&own);
    lv_csv_free(&c);
    int ok = !lv_oom && (!rows.n || log_add(v->root, lv_key(v), del ? 0 : 1, rows.s, rows.n) == 0);
    free(rows.s);
    if (ok) { park_copy(v, p, names[k]); done++; } else lost = 1;
  }
  return lost ? -1 : done;
}

// The files a merge renames, "from\x01to\n" each. They're noted on the card before the first one is, and that goes once the
// index.csv with their new names is there: when it can't be written after all, or the app was stopped in between (seen
// to by the next merge), they're renamed back, the last first. A file under a name no list has would be lost to it.
#define MOVES "_app/moves.part"
static void moves_note(const LvVault *v, const Buf *moved) { // (moved NULL: over and done)
  char p[700];
  snprintf(p, sizeof p, "%s/" MOVES, v->root);
  if (!moved) { remove(p); return; }
  if (moved->n && lv_write_all(p, lv_key(v), moved->s, moved->n) != 0) lv_oom = 1; // (no renaming then, nor merging)
}
static void moves_back(const LvVault *v, char *s, const char *index) { // (index: only those it doesn't have)
  for (size_t n = strlen(s); n;) {
    s[--n] = 0; // (its line's end)
    char *from = strrchr(s, '\n');
    from = from ? from + 1 : s;
    char *to = strchr(from, '\x01');
    n = (size_t)(from - s);
    if (to) {
      *to++ = 0;
      const char *name = strrchr(to, '/');
      if ((!index || !name || !strstr(index, name + 1)) && !exists(from)) rename(to, from);
    }
    *from = 0;
  }
  moves_note(v, NULL);
}
static void moves_settle(LvVault *v) { // (a merge that was cut short: 0 lv_oom, or nothing's to be merged now)
  char *s = read_or_stop(v, MOVES);
  if (!s) return;
  char *index = read_or_stop(v, "index.csv");
  if (index) moves_back(v, s, index);
  free(index); free(s);
}

// An item's file name with a new category or levels: the PC's file_name (uid_yymmdd_cNNQ_Category.ext),
// its day kept from the old name. 0 when the old name isn't one of those (Discreet names, odd ones).
static int renamed_file(const char *old, const char *uid, const char *kind, const char *category, int nsfw, int quality, char *out, size_t cap) {
  size_t u = strlen(uid);
  if (!u || strncmp(old, uid, u) || old[u] != '_' || strlen(old) < u + 13) return 0;
  const char *day = old + u + 1;
  for (int k = 0; k < 6; k++) if (!isdigit((unsigned char)day[k])) return 0;
  if (day[6] != '_') return 0;
  const char *dot = strrchr(old, '.');
  char safe[256];
  safe_name(category, safe, sizeof safe);
  char code = !strcmp(kind, "video") ? 'v' : !strcmp(kind, "gif") ? 'g' : 'i';
  snprintf(out, cap, "%s_%.6s_%c%02d%d_%s%s", uid, day, code, nsfw < 0 ? 0 : nsfw, quality > 9 ? 9 : quality < 0 ? 0 : quality, safe, dot ? dot : "");
  return 1;
}

// Our rows plus theirs (by column name), folded the way vaultsync.rs folds them: a row deleted on
// either side stays out; one we also have takes, detail by detail, the change made last (the edit log;
// ours when neither logged it); one numbered like a different item of ours gets the next free number
// (its file renamed); the rest are added. 1: changed. *renamed gets "their id\x01new id\x01new uid"
// lines for views.csv, *moved the files renamed. -1: no memory for it, or the card can't be read: nothing of it is to be written.
// (row k's file, at moved + line. Renamed for a change to our row: was, nc, the row before; for theirs that got another number: id, the one it had)
typedef struct { int k, nc; char **was; const char *id; size_t line; } Moved;
static int merge_index(LvVault *v, char **ours_text, const char *theirs_text, int *added, const Map *tomb, const Map *edits, Buf *renamed, Buf *moved) {
  LvCsv a, b;
  lv_csv_parse(*ours_text, &a);
  lv_csv_parse(theirs_text, &b);
  int changed = 0;
  if (a.nrows && b.nrows && !lv_oom) {
    char **ha = a.rows[0], **hb = b.rows[0];
    int na = a.ncells[0], nb = b.ncells[0];
    int ida = col(ha, na, "id"), uida = col(ha, na, "uid"), idb = col(hb, nb, "id"), uidb = col(hb, nb, "uid");
    int adda = col(ha, na, "added"), filea = col(ha, na, "file"), cata = col(ha, na, "category"), kinda = col(ha, na, "kind");
    int nsfwa = col(ha, na, "nsfw"), qa = col(ha, na, "quality");
    Map ids = map_new(a.nrows * 2 + b.nrows * 2);
    if (ida >= 0 && idb >= 0 && ids.cap) {
      long next = next_uid(v);
      if (!next) lv_oom = 1;
      for (int r = 1; r < a.nrows; r++) { long u = strtol(cell(a.rows[r], a.ncells[r], uida), NULL, 10); if (u >= next) next = u + 1; }
      for (int r = 1; r < b.nrows; r++) { long u = strtol(cell(b.rows[r], b.ncells[r], uidb), NULL, 10); if (u >= next) next = u + 1; }
      long next0 = next;
      int cap = a.nrows + b.nrows;
      char ***rows = malloc(cap * sizeof *rows);
      int *nc = malloc(cap * sizeof *nc);
      int *map = malloc((na + 1) * sizeof *map);
      // (strings made here: kept until the text is made)
      char **made = calloc((size_t)cap * 8 + 8, sizeof *made);
      Moved *mv = malloc((size_t)cap * sizeof *mv);
      int nmade = 0, nmv = 0;
      int n = 0;
      if (!rows || !nc || !map || !made || !mv) lv_oom = 1;
      if (!lv_oom) {
        for (int k = 0; k < na; k++) map[k] = col(hb, nb, ha[k]);
        for (int r = 0; r < a.nrows; r++) {
          rows[n] = a.rows[r]; nc[n] = a.ncells[r];
          if (r) {
            char ix[16], k[80];
            snprintf(ix, sizeof ix, "%d", n);
            const char *id = cell(a.rows[r], a.ncells[r], ida), *u = cell(a.rows[r], a.ncells[r], uida);
            if (*id) map_put(&ids, id, ix);
            if (*u) { snprintf(k, sizeof k, "\x01%s", u); map_put(&ids, k, id); }
          }
          n++;
        }
        int first_new = n;
        for (int r = 1; r < b.nrows && !lv_oom; r++) {
          char **br = b.rows[r];
          int bn = b.ncells[r];
          const char *id = cell(br, bn, idb), *u = cell(br, bn, uidb);
          if (!*id || its_tomb(tomb, id, cell(br, bn, col(hb, nb, "added")))) continue;
          char **row = malloc((na + 1) * sizeof *row);
          if (!row) { lv_oom = 1; break; }
          for (int c = 0; c < na; c++) row[c] = (char *)cell(br, bn, map[c]);
          const char *at = map_get(&ids, id);
          char uk[80];
          snprintf(uk, sizeof uk, "\x01%s", u);
          const char *uid_owner = *u ? map_get(&ids, uk) : NULL;
          int k = at ? atoi(at) : -1;
          if (k >= first_new) { free(row); continue; } // (twice in their copy)
          // (one id, two items when they were added at different times: two devices took one number)
          const char *oa = k >= 0 ? cell(rows[k], nc[k], adda) : "", *ta = adda >= 0 ? row[adda] : "";
          int same = k >= 0 && (!*oa || !*ta || !strcmp(oa, ta));
          if (same) {
            // folded, detail by detail
            char **o = rows[k];
            int on = nc[k], any = 0;
            char **mine = malloc((na + 1) * sizeof *mine);
            if (!mine) { lv_oom = 1; free(row); break; }
            for (int c = 0; c < na; c++) mine[c] = (char *)cell(o, on, c);
            for (int e = 0; e < NEDITABLE; e++) {
              int c = col(ha, na, EDITABLE[e]);
              if (c < 0 || !strcmp(mine[c], row[c])) continue;
              char key[300];
              snprintf(key, sizeof key, "%s\x01%s", id, EDITABLE[e]);
              const char *ed = map_get(edits, key);
              const char *val = ed ? strchr(ed, '\x01') : NULL;
              if (val && strcmp(val + 1, mine[c])) { mine[c] = (char *)val + 1; any = 1; }
            }
            if (any && filea >= 0 && cata >= 0 && *cell(o, on, uida)) {
              // a new category or level: the file renamed as an edit here would
              const char *cat = mine[cata], *ocat = cell(o, on, cata);
              int nsfw = nsfwa >= 0 ? atoi(mine[nsfwa]) : 0, q = qa >= 0 ? atoi(mine[qa]) : 0;
              char nm[400];
              if (renamed_file(cell(o, on, filea), cell(o, on, uida), kinda >= 0 ? mine[kinda] : "image", cat, nsfw, q, nm, sizeof nm) && strcmp(nm, cell(o, on, filea))) {
                char d0[256], d1[256], from[1300], to[1300];
                item_dir(v, ocat, d0, sizeof d0);
                item_dir(v, cat, d1, sizeof d1);
                snprintf(from, sizeof from, "%s/%s/%s", v->root, d0, cell(o, on, filea));
                snprintf(to, sizeof to, "%s/%s", v->root, d1);
                mkdir(to, 0777);
                snprintf(to, sizeof to, "%s/%s/%s", v->root, d1, nm);
                struct stat sst;
                if (stat(to, &sst) != 0 && stat(from, &sst) == 0) {
                  mv[nmv++] = (Moved){k, on, o, NULL, moved->n};
                  bstr(moved, from); bstr(moved, "\x01"); bstr(moved, to); bstr(moved, "\n");
                  made[nmade] = sdup(nm); mine[filea] = made[nmade++];
                }
              }
            }
            free(row);
            if (any) { made[nmade++] = (char *)mine; rows[k] = mine; nc[k] = na; changed = 1; }
            else free(mine);
            continue;
          }
          if (k >= 0 || (uid_owner && strcmp(uid_owner, id))) {
            // numbered like a different item of ours: theirs gets the next number, its file renamed
            const char *file = cell(br, bn, col(hb, nb, "file")), *cat = cell(br, bn, col(hb, nb, "category"));
            char d[256], plain[1300], from[1300] = "";
            item_dir(v, cat, d, sizeof d);
            snprintf(plain, sizeof plain, "%s/%s/%s", v->root, d, file);
            struct stat sst;
            int same_path = 0;
            if (k >= 0) {
              char d0[256];
              item_dir(v, cell(rows[k], nc[k], cata), d0, sizeof d0);
              same_path = !strcmp(d0, d) && !strcmp(cell(rows[k], nc[k], filea), file);
            }
            if (*file && !same_path && stat(plain, &sst) == 0) snprintf(from, sizeof from, "%s", plain);
            else if (*file) {
              const char *dot = strrchr(file, '.');
              int stem = dot && dot != file ? (int)(dot - file) : (int)strlen(file);
              snprintf(from, sizeof from, "%s/%s/%.*s (from Drive)%s", v->root, d, stem, file, dot && dot != file ? dot : "");
              if (stat(from, &sst) != 0) from[0] = 0;
            }
            if (!from[0] || filea < 0) { free(row); continue; } // (its file isn't here (yet))
            char nuid[16], nid[24], nm[400];
            snprintf(nuid, sizeof nuid, "%06ld", next);
            snprintf(nid, sizeof nid, "item-%s", nuid);
            const char *kind = kinda >= 0 ? row[kinda] : "image";
            const char *dot = strrchr(file, '.');
            if (v->discreet) snprintf(nm, sizeof nm, "%s_file%s", nuid, dot ? dot : "");
            else if (!renamed_file(file, cell(br, bn, uidb), kind, cat, nsfwa >= 0 ? atoi(row[nsfwa]) : 0, qa >= 0 ? atoi(row[qa]) : 0, nm, sizeof nm)) {
              char safe[256];
              safe_name(cat, safe, sizeof safe);
              const char *ad = adda >= 0 ? row[adda] : "";
              char ymd[8] = "000000";
              if (strlen(ad) >= 10) snprintf(ymd, sizeof ymd, "%.2s%.2s%.2s", ad + 2, ad + 5, ad + 8);
              char code = !strcmp(kind, "video") ? 'v' : !strcmp(kind, "gif") ? 'g' : 'i';
              snprintf(nm, sizeof nm, "%s_%s_%c%02d%d_%s%s", nuid, ymd, code, nsfwa >= 0 ? atoi(row[nsfwa]) : 0, qa >= 0 ? atoi(row[qa]) % 10 : 0, safe, dot ? dot : "");
            } else {
              // (renamed_file kept their number: ours goes in front)
              char t2[420];
              snprintf(t2, sizeof t2, "%s%s", nuid, nm + strlen(cell(br, bn, uidb)));
              if (strlen(t2) >= sizeof nm) { free(row); continue; }
              memcpy(nm, t2, strlen(t2) + 1);
            }
            char to[1300];
            snprintf(to, sizeof to, "%s/%s/%s", v->root, d, nm);
            mv[nmv++] = (Moved){n, 0, NULL, id, moved->n};
            bstr(moved, from); bstr(moved, "\x01"); bstr(moved, to); bstr(moved, "\n");
            next++;
            made[nmade] = sdup(nuid); row[uida] = made[nmade++];
            made[nmade] = sdup(nid); row[ida] = made[nmade++];
            made[nmade] = sdup(nm); row[filea] = made[nmade++];
            static const char *helpers[] = {"thumb", "thumb_size", "thumbhash", "preview_id", "stream_id"};
            for (int h = 0; h < 5; h++) { int c = col(ha, na, helpers[h]); if (c >= 0) row[c] = (char *)""; }
            char ix[16];
            snprintf(ix, sizeof ix, "%d", n);
            map_put(&ids, nid, ix);
            snprintf(uk, sizeof uk, "\x01%s", nuid);
            map_put(&ids, uk, nid);
            rows[n] = row; nc[n++] = na;
            (*added)++;
            changed = 1;
            continue;
          }
          char ix[16];
          snprintf(ix, sizeof ix, "%d", n);
          map_put(&ids, id, ix);
          if (*u) map_put(&ids, uk, id);
          rows[n] = row; nc[n++] = na;
          (*added)++;
          changed = 1;
        }
        if (!lv_oom) moves_note(v, moved);
        for (int m = 0; m < nmv && !lv_oom; m++) {
          char *from = moved->s + mv[m].line, *to = strchr(from, '\x01'), *e = strchr(to, '\n');
          *to = *e = 0;
          const int ok = rename(from, to + 1) == 0, k = mv[m].k;
          *to = '\x01'; *e = '\n';
          if (ok && mv[m].id) { const char *l[] = {mv[m].id, "\x01", rows[k][ida], "\x01", rows[k][uida], "\n"}; for (int q = 0; q < 6; q++) bstr(renamed, l[q]); }
          if (ok) continue;
          if (mv[m].was) { rows[k] = mv[m].was; nc[k] = mv[m].nc; } // (the file couldn't move: the row stays as it was)
          else { free(rows[k]); rows[k] = NULL; nc[k] = 0; (*added)--; } // (or doesn't come)
        }
        for (int r = first_new; r < n; r++) if (!rows[r]) { memmove(rows + r, rows + r + 1, (size_t)(n - r - 1) * sizeof *rows); memmove(nc + r, nc + r + 1, (size_t)(n - r - 1) * sizeof *nc); n--; r--; }
        if (changed && !lv_oom) {
          char *t = lv_csv_text(rows, nc, n);
          if (t) { sfree(*ours_text); *ours_text = t; }
        }
        for (int r = first_new; r < n; r++) free(rows[r]);
        if (next > next0 && changed && !lv_oom) save_next_uid(v, next);
      }
      for (int m = 0; m < nmade; m++) sfree(made[m]);
      free(made); free(mv);
      free(rows); free(nc); free(map);
    }
    map_free(&ids);
  }
  lv_csv_free(&a);
  lv_csv_free(&b);
  return lv_oom ? -1 : changed;
}

// The counts: the larger of the two, the later times; their rows we haven't, added. 1: changed.
static const char *renamed_id(const char *renamed, const char *id, char *nid, char *nuid) {
  size_t n = strlen(id);
  for (const char *p = renamed; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL) {
    if (!strncmp(p, id, n) && p[n] == '\x01') {
      const char *a = p + n + 1, *b = strchr(a, '\x01'), *e = b ? strchr(b, '\n') : NULL;
      if (!b || !e) return NULL;
      snprintf(nid, 24, "%.*s", (int)(b - a), a);
      snprintf(nuid, 16, "%.*s", (int)(e - b - 1), b + 1);
      return nid;
    }
  }
  return NULL;
}
static int merge_views(char **ours_text, const char *theirs_text, int *counts, const Map *tomb, const char *renamed) { // (-1 as in merge_index)
  LvCsv a, b;
  lv_csv_parse(*ours_text, &a);
  lv_csv_parse(theirs_text, &b);
  int changed = 0;
  if (a.nrows && b.nrows && !lv_oom && a.ncells[0] >= 7 && b.ncells[0] >= 7) {
    Map at = map_new(a.nrows + b.nrows);
    int cap = a.nrows + b.nrows;
    char ***rows = malloc(cap * sizeof *rows);
    int *nc = malloc(cap * sizeof *nc);
    char **mine = malloc((size_t)cap * 7 * sizeof *mine); // (rows rewritten: row k at mine + 7k)
    char (*nums)[3][32] = malloc((size_t)cap * sizeof *nums);
    char (*ren)[2][24] = calloc((size_t)b.nrows + 1, sizeof *ren);
    if (!rows || !nc || !mine || !nums || !ren) lv_oom = 1;
    if (!lv_oom) {
      int n = 0;
      for (int r = 0; r < a.nrows; r++) {
        rows[n] = a.rows[r];
        nc[n] = a.ncells[r];
        if (r && a.ncells[r] >= 7 && *a.rows[r][0]) { char ix[16]; snprintf(ix, sizeof ix, "%d", n); map_put(&at, a.rows[r][0], ix); }
        n++;
      }
      for (int r = 1; r < b.nrows; r++) {
        if (b.ncells[r] < 7 || !*b.rows[r][0] || map_get(tomb, b.rows[r][0])) continue;
        char **t = b.rows[r];
        if (*renamed && renamed_id(renamed, t[0], ren[r][0], ren[r][1])) { t[0] = ren[r][0]; t[1] = ren[r][1]; }
        const char *ix = map_get(&at, t[0]);
        if (!ix) { // (a row only they have)
          char nx[16];
          snprintf(nx, sizeof nx, "%d", n);
          map_put(&at, t[0], nx);
          rows[n] = t;
          nc[n++] = 7;
          changed++;
          (*counts)++;
          continue;
        }
        int k = atoi(ix);
        if (nc[k] < 7) continue;
        char **o = rows[k];
        long long v0 = (long long)num_of(o[2]), l0 = (long long)num_of(o[4]), v1 = (long long)num_of(t[2]), l1 = (long long)num_of(t[4]);
        double s0 = num_of(o[6]), s1 = num_of(t[6]);
        int more = v1 > v0 || l1 > l0 || s1 > s0, later = strcmp(t[3], o[3]) > 0 || strcmp(t[5], o[5]) > 0;
        if (!more && !later) continue;
        char **row = mine + (size_t)k * 7;
        if (row != o) for (int c = 0; c < 7; c++) row[c] = o[c];
        if (more) {
          snprintf(nums[k][0], 32, "%lld", v1 > v0 ? v1 : v0);
          snprintf(nums[k][1], 32, "%lld", l1 > l0 ? l1 : l0);
          lv_num_or_empty(round((s1 > s0 ? s1 : s0) * 10.0) / 10.0, nums[k][2], 32);
          row[2] = nums[k][0];
          row[4] = nums[k][1];
          row[6] = nums[k][2];
          (*counts)++;
        }
        if (strcmp(t[3], row[3]) > 0) row[3] = t[3];
        if (strcmp(t[5], row[5]) > 0) row[5] = t[5];
        rows[k] = row;
        nc[k] = 7;
        changed++;
      }
      if (changed && !lv_oom) {
        char *text = lv_csv_text(rows, nc, n);
        if (text) { sfree(*ours_text); *ours_text = text; }
      }
    }
    free(rows); free(nc); free(mine); free(nums); free(ren);
    map_free(&at);
  }
  lv_csv_free(&a);
  lv_csv_free(&b);
  return lv_oom ? -1 : changed != 0;
}

static void park_copy(LvVault *v, const char *from, const char *name) {
  // (kept, out of the way, as the PC keeps it)
  char dir[700], to[1300];
  snprintf(dir, sizeof dir, "%s/_app/backups", v->root);
  mkdir(dir, 0777);
  snprintf(dir, sizeof dir, "%s/_app/backups/conflicts", v->root);
  mkdir(dir, 0777);
  time_t t = time(NULL);
  struct tm l;
  lv_local_tm(t, &l);
  char stamp[32];
  strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &l);
  snprintf(to, sizeof to, "%s/%s_%s", dir, stamp, name);
  if (rename(from, to) != 0) remove(from);
}

// What another copy deleted, out of index.csv and views.csv here (the files to _trash). How many. (With no memory for
// it, or the card not to be read: not now. They're still in deleted.csv the next time.)
// (views.csv without them first, index.csv last: stopped in between, the next time finds them there still, and does it all)
static int sweep_views(LvVault *v, const Map *tomb, const Map *others) { // (others: numbers that others have since)
  char *t = read_or_stop(v, "views.csv");
  if (!t) return !lv_oom; // (none)
  LvCsv c;
  lv_csv_take(t, &c);
  char ***kept = c.nrows ? malloc(c.nrows * sizeof *kept) : NULL;
  int *kn = c.nrows ? malloc(c.nrows * sizeof *kn) : NULL;
  int w = 0, ok = !lv_oom && (!c.nrows || (kept && kn));
  for (int r = 0; ok && r < c.nrows; r++) {
    if (r && c.ncells[r] && map_get(tomb, c.rows[r][0]) && !map_get(others, c.rows[r][0])) continue;
    kept[w] = c.rows[r]; kn[w++] = c.ncells[r];
  }
  if (ok && w < c.nrows) {
    char *out = lv_csv_text(kept, kn, w);
    char p[700];
    snprintf(p, sizeof p, "%s/views.csv", v->root);
    ok = out && lv_write_all(p, lv_key(v), out, strlen(out)) == 0;
    free(out);
  }
  free(kept); free(kn);
  lv_csv_free(&c);
  return ok;
}
static int sweep_tombstones(LvVault *v, const Map *tomb) {
  int gone = 0;
  char *t = read_or_stop(v, "index.csv");
  if (t) {
    LvCsv c;
    lv_csv_take(t, &c);
    if (c.nrows && !lv_oom) {
      char **h = c.rows[0];
      int nh = c.ncells[0], ci = col(h, nh, "id"), cf = col(h, nh, "file"), cc = col(h, nh, "category"), ca = col(h, nh, "added");
      static const char *helpers[] = {"thumb", "preview_id", "stream_id"};
      Map others = map_new(8);
      char ***kept = malloc(c.nrows * sizeof *kept);
      int *kn = malloc(c.nrows * sizeof *kn);
      if (!kept || !kn) { free(kept); free(kn); map_free(&others); lv_csv_free(&c); return 0; }
      kept[0] = c.rows[0]; kn[0] = c.ncells[0];
      int w = 1;
      for (int r = 1; r < c.nrows; r++) {
        const char *id = cell(c.rows[r], c.ncells[r], ci);
        if (!*id || !its_tomb(tomb, id, cell(c.rows[r], c.ncells[r], ca))) {
          if (*id && map_get(tomb, id)) map_put(&others, id, "");
          kept[w] = c.rows[r]; kn[w++] = c.ncells[r];
          continue;
        }
        char d[256], p[1300];
        item_dir(v, cell(c.rows[r], c.ncells[r], cc), d, sizeof d);
        snprintf(p, sizeof p, "%s/%s/%s", v->root, d, cell(c.rows[r], c.ncells[r], cf));
        to_trash(v, p);
        for (int k = 0; k < 3; k++) {
          const char *hid = cell(c.rows[r], c.ncells[r], col(h, nh, helpers[k]));
          if (*hid && !strchr(hid, ':') && app_file(v, hid, p, sizeof p)) to_trash(v, p);
        }
        gone++;
      }
      if (gone) {
        backup_today(v);
        char *out = !lv_oom && sweep_views(v, tomb, &others) ? lv_csv_text(kept, kn, w) : NULL;
        char p[700];
        snprintf(p, sizeof p, "%s/index.csv", v->root);
        if (out) lv_write_all(p, lv_key(v), out, strlen(out));
        free(out);
      }
      free(kept); free(kn);
      map_free(&others);
    }
    lv_csv_free(&c);
  }
  return gone;
}

int lv_vault_copies(const LvVault *v) {
  static const char *const OF[2][2] = {{"index", "views"}, {"deleted", "edits"}};
  int n = 0, lost = 0;
  for (int k = 0; k < 2; k++) {
    char p[700];
    snprintf(p, sizeof p, "%s%s", v->root, k ? "/_app" : "");
    DIR *d = opendir(p);
    struct dirent *e;
    while (d && (e = next_in(d, &lost))) n += is_conflict_copy(e->d_name, OF[k][0]) || is_conflict_copy(e->d_name, OF[k][1]);
    if (d) closedir(d);
  }
  return n;
}
// Conflict copies of index.csv, views.csv and the two logs (what the PC's Drive sync leaves when both sides
// changed one, and this app's did up to 1.0) folded into the real ones, as vaultsync.rs folds them, then what another copy deleted
// taken out. How many copies were handled. Each one is folded in whole or, with no memory for it or a card that can't be
// read or written just then, left there for the next time, everything as it was.
int lv_vault_merge_conflicts(LvVault *v, int *added, int *counts) {
  int a0 = 0, c0 = 0;
  int lost = 0;
  if (!added) added = &a0;
  if (!counts) counts = &c0;
  lv_oom = 0;
  char *kv = read_text(v, LV_STORAGE, &lost);
  if (lost) return -1;
  lv_vault_told(v, LV_STORAGE, kv); // (where its files are)
  free(kv);
  if (lv_vault_flush_logs(v) != 0) return -1;
  moves_settle(v);
  int done = lv_oom ? -1 : fold_log_copies(v);
  if (done < 0) { lv_oom = 0; return -1; } // (who deleted and changed what isn't all known yet)
  DIR *d = opendir(v->root);
  if (!d) return done ? done : -1;
  char names[16][256];
  int kinds[16], n = 0;
  struct dirent *e;
  while (n < 16 && (e = next_in(d, &lost))) {
    int k = is_conflict_copy(e->d_name, "index") ? 1 : is_conflict_copy(e->d_name, "views") ? 2 : 0;
    if (!k || strlen(e->d_name) >= sizeof names[0]) continue;
    snprintf(names[n], sizeof names[n], "%s", e->d_name);
    kinds[n++] = k;
  }
  closedir(d);
  // (the index first: views follow its new numbers)
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && kinds[j] < kinds[j - 1]; j--) {
      char t[256]; int tk = kinds[j];
      memcpy(t, names[j], 256); memcpy(names[j], names[j - 1], 256); memcpy(names[j - 1], t, 256);
      kinds[j] = kinds[j - 1]; kinds[j - 1] = tk;
    }
  int ntomb = 0;
  Map tomb = read_tombstones(v, &ntomb);
  Map edits = n ? read_edits(v) : (Map){0};
  Buf renamed = {0}, moved = {0};
  bstr(&renamed, "");
  bstr(&moved, "");
  for (int k = 0; k < n && !lv_oom && !lost; k++) {
    char p[900];
    snprintf(p, sizeof p, "%s/%s", v->root, names[k]);
    char *theirs = (char *)lv_read_there(p, lv_key(v), NULL, &lost);
    if (!theirs) continue; // (unreadable: tried again next time)
    const char *base = kinds[k] == 1 ? "index.csv" : "views.csv";
    char *ours = read_or_stop(v, base);
    if (!ours) { // (none here, or not to be read)
      if (!lv_oom && kinds[k] == 2) { ours = theirs; theirs = NULL; }
      else { free(theirs); lost = 1; break; }
    }
    int more = 0;
    const int changed = !theirs ? 1 : kinds[k] == 1 ? merge_index(v, &ours, theirs, &more, &tomb, &edits, &renamed, &moved)
                                                    : merge_views(&ours, theirs, &more, &tomb, renamed.s);
    int ok = changed >= 0 && !renamed.bad;
    if (ok && changed) {
      backup_today(v);
      char to[700];
      snprintf(to, sizeof to, "%s/%s", v->root, base);
      ok = lv_write_all(to, lv_key(v), ours, strlen(ours)) == 0;
    }
    if (ok && moved.n) moves_note(v, NULL);
    else if (moved.n) moves_back(v, moved.s, NULL);
    moved.n = 0;
    sfree(ours);
    free(theirs);
    if (!ok) { lost = 1; break; } // (the views' copies wait too: they'd go by numbers that weren't given)
    *(kinds[k] == 1 ? added : counts) += more;
    park_copy(v, p, names[k]);
    done++;
  }
  if (ntomb && !lv_oom && !lost) sweep_tombstones(v, &tomb);
  free(renamed.s); free(moved.s);
  map_free(&tomb);
  map_free(&edits);
  lv_oom = 0;
  return done;
}
