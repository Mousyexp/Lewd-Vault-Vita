#include "vault.h"
#include "lvcrypt.h"
#include <ctype.h>
#include <dirent.h>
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
typedef struct LvArena { struct LvArena *next; size_t used, cap; char data[]; } LvArena;
static char *arena_dup(LvArena **a, const char *s) {
  size_t n = strlen(s) + 1;
  if (!*a || (*a)->used + n > (*a)->cap) {
    size_t cap = n > 256 * 1024 ? n : 256 * 1024;
    LvArena *b = malloc(sizeof *b + cap);
    if (!b) { lv_oom = 1; return empty_; }
    b->next = *a;
    b->used = 0;
    b->cap = cap;
    *a = b;
  }
  char *d = (*a)->data + (*a)->used;
  memcpy(d, s, n);
  (*a)->used += n;
  return d;
}
// room for n pointers (an item's cells), aligned
static char **arena_cells(LvArena **a, int n) {
  size_t need = (size_t)n * sizeof(char *) + sizeof(char *);
  if (!*a || (*a)->used + need > (*a)->cap) {
    size_t cap = need > 256 * 1024 ? need : 256 * 1024;
    LvArena *b = malloc(sizeof *b + cap);
    if (!b) { lv_oom = 1; return NULL; }
    b->next = *a; b->used = 0; b->cap = cap; *a = b;
  }
  size_t at = ((*a)->used + sizeof(char *) - 1) & ~(sizeof(char *) - 1);
  if (at + (size_t)n * sizeof(char *) > (*a)->cap) { (*a)->used = (*a)->cap; return arena_cells(a, n); }
  char **p = (char **)((*a)->data + at);
  (*a)->used = at + (size_t)n * sizeof(char *);
  return p;
}
static void arena_free(LvArena *a) {
  while (a) { LvArena *n = a->next; free(a); a = n; }
}
void lv_vault_moved(LvVault *v) { static unsigned n; v->listed = __sync_add_and_fetch(&n, 1); }
static int64_t time_key(const char *s) {
  int64_t k = 0;
  int digits = 0;
  for (; *s && digits < 14; s++)
    if (*s >= '0' && *s <= '9') { k = k * 10 + (*s - '0'); digits++; }
  while (digits++ < 14) k *= 10;
  return k;
}

// ---------- CSV (the same rules as parse_csv / csv_text in lib.rs) ----------

typedef struct { char *s; size_t n, cap; } Buf;
static void bput(Buf *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) {
    size_t cap = (b->n + n + 1) * 2;
    char *p = realloc(b->s, cap);
    if (!p) { lv_oom = 1; return; }
    b->s = p;
    b->cap = cap;
  }
  memcpy(b->s + b->n, s, n);
  b->n += n;
  b->s[b->n] = 0;
}
static void bstr(Buf *b, const char *s) { bput(b, s, strlen(s)); }

void lv_csv_parse(const char *text, LvCsv *out) {
  memset(out, 0, sizeof *out);
  if (!strncmp(text, "\xEF\xBB\xBF", 3)) text += 3;
  int caprows = 0, capcells = 0, ncells = 0;
  char **row = NULL;
  Buf cell = {0};
  bput(&cell, "", 0);
  if (!cell.s) return;
  int quoted = 0;
  // (out of memory: cells and rows stop being added, and lv_oom says so)
#define PUSH_CELL() do { if (ncells == capcells) { int c_ = capcells ? capcells * 2 : 16; char **r_ = realloc(row, c_ * sizeof *row); \
    if (r_) { row = r_; capcells = c_; } else lv_oom = 1; } if (ncells < capcells) row[ncells++] = sdup(cell.s); cell.n = 0; cell.s[0] = 0; } while (0)
#define PUSH_ROW() do { if (out->nrows == caprows) { int c_ = caprows ? caprows * 2 : 64; char ***r_ = realloc(out->rows, c_ * sizeof *out->rows); \
    if (r_) { out->rows = r_; } int *n_ = realloc(out->ncells, c_ * sizeof *out->ncells); if (n_) { out->ncells = n_; } \
    if (r_ && n_) caprows = c_; else lv_oom = 1; } if (out->nrows < caprows) { out->rows[out->nrows] = row; out->ncells[out->nrows++] = ncells; } \
    else { for (int k_ = 0; k_ < ncells; k_++) sfree(row[k_]); free(row); } row = NULL; ncells = 0; capcells = 0; } while (0)
  for (const char *p = text; *p; p++) {
    char ch = *p;
    if (quoted) {
      if (ch == '"') {
        if (p[1] == '"') { bput(&cell, "\"", 1); p++; }
        else quoted = 0;
      } else {
        size_t run = strcspn(p, "\"");
        bput(&cell, p, run);
        p += run - 1;
      }
    } else if (ch == '"') quoted = 1;
    else if (ch == ',') PUSH_CELL();
    else if (ch == '\r' || ch == '\n') {
      if (ch == '\r' && p[1] == '\n') p++;
      PUSH_CELL();
      PUSH_ROW();
    } else {
      // (a run of plain characters at once)
      size_t run = strcspn(p, "\",\r\n");
      bput(&cell, p, run);
      p += run - 1;
    }
  }
  if (cell.n || ncells) { PUSH_CELL(); PUSH_ROW(); }
  free(cell.s);
  free(row);
}
void lv_csv_free(LvCsv *c) {
  for (int r = 0; r < c->nrows; r++) {
    for (int k = 0; k < c->ncells[r]; k++) sfree(c->rows[r][k]);
    free(c->rows[r]);
  }
  free(c->rows);
  free(c->ncells);
  memset(c, 0, sizeof *c);
}

char *lv_csv_text(char ***rows, const int *ncells, int nrows) {
  Buf b = {0};
  bstr(&b, "\xEF\xBB\xBF");
  for (int r = 0; r < nrows; r++) {
    if (r) bstr(&b, "\r\n");
    for (int k = 0; k < ncells[r]; k++) {
      if (k) bstr(&b, ",");
      const char *s = rows[r][k];
      if (strpbrk(s, "\",\r\n")) {
        bstr(&b, "\"");
        for (const char *p = s; *p; p++) {
          bput(&b, p, 1);
          if (*p == '"') bput(&b, "\"", 1);
        }
        bstr(&b, "\"");
      } else bstr(&b, s);
    }
  }
  bstr(&b, "\r\n");
  return b.s;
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

static long long int_of(const char *s) {
  char *end;
  double f = strtod(s, &end);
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

static int exists(const char *p) {
  struct stat st;
  return stat(p, &st) == 0;
}

int lv_is_vault(const char *dir) {
  char p[600];
  snprintf(p, sizeof p, "%s/index.csv", dir);
  return exists(p);
}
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
  FILE *f = fopen(p, "wb");
  if (!f || fwrite(VIEWS, 1, sizeof VIEWS - 1, f) != sizeof VIEWS - 1) { if (f) fclose(f); *why = "The memory card couldn't be written"; return -1; }
  fclose(f);
  // (index.csv last: the folder is a vault once it's there)
  snprintf(p, sizeof p, "%s/index.csv", dir);
  f = fopen(p, "wb");
  if (!f || fwrite(IDX, 1, sizeof IDX - 1, f) != sizeof IDX - 1) { if (f) fclose(f); remove(p); *why = "The memory card couldn't be written"; return -1; }
  fclose(f);
  return 0;
}
int lv_is_untraceable(const char *dir) {
  char p[600];
  snprintf(p, sizeof p, "%s/_app/key.check", dir);
  return exists(p);
}

void lv_vault_init(LvVault *v, const char *root) {
  memset(v, 0, sizeof *v);
  snprintf(v->root, sizeof v->root, "%s", root);
  size_t n = strlen(v->root);
  while (n > 1 && v->root[n - 1] == '/') v->root[--n] = 0;
  v->untraceable = lv_is_untraceable(v->root);
  // a write cut short (the battery, a crash): lv_write_all moves the old file aside as .old, the
  // new one in from .part, then drops .old. Whatever step it stopped at, this finishes or undoes it.
  static const char *files[] = {"index.csv", "views.csv", "_app/state.json", "_app/settings.json"};
  for (size_t k = 0; k < sizeof files / sizeof *files; k++) {
    char f[700], old[720], part[720];
    snprintf(f, sizeof f, "%s/%s", v->root, files[k]);
    snprintf(old, sizeof old, "%s.old", f);
    snprintf(part, sizeof part, "%s.part", f);
    struct stat st;
    if (stat(f, &st) != 0 && stat(old, &st) == 0) rename(old, f);
    else if (stat(old, &st) == 0) remove(old);
    remove(part);
  }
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
  for (int k = 0; k < 3; k++) {
    snprintf(from, sizeof from, "%s/%s", v->root, names[k][0]);
    snprintf(to, sizeof to, "%s/%s", dir, names[k][1]);
    if (stat(from, &st) != 0 || st.st_size == 0) continue;
    FILE *a = lv_fopen_big(from, "rb"), *b = a ? lv_fopen_big(to, "wb") : NULL;
    char small[1024];
    size_t bsz = 65536;
    char *buf = malloc(bsz);
    if (!buf) { buf = small; bsz = sizeof small; }
    size_t n;
    while (a && b && (n = fread(buf, 1, bsz, a)) > 0) fwrite(buf, 1, n, b);
    if (buf != small) free(buf);
    if (a) fclose(a);
    if (b) fclose(b);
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
typedef struct { char **keys; char **vals; size_t cap; } Map;
static unsigned long hash(const char *s) {
  unsigned long h = 5381;
  while (*s) h = h * 33 ^ (unsigned char)*s++;
  return h;
}
static void map_put(Map *m, const char *k, const char *val) {
  if (!m->keys || !m->vals) return; // (no memory for the table: nothing found later, nothing crashes)
  size_t i = hash(k) & (m->cap - 1), probes = 0;
  while (m->keys[i]) {
    if (!strcmp(m->keys[i], k)) return; // (the first one found wins)
    i = (i + 1) & (m->cap - 1);
    if (++probes >= m->cap) return; // (full: never round and round)
  }
  m->keys[i] = sdup(k);
  m->vals[i] = sdup(val);
}
// (the same, a value already there replaced)
static void map_set(Map *m, const char *k, const char *val) {
  if (!m->keys || !m->vals) return;
  size_t i = hash(k) & (m->cap - 1), probes = 0;
  while (m->keys[i]) {
    if (!strcmp(m->keys[i], k)) { char *nv = sdup(val); sfree(m->vals[i]); m->vals[i] = nv; return; }
    i = (i + 1) & (m->cap - 1);
    if (++probes >= m->cap) return;
  }
  m->keys[i] = sdup(k);
  m->vals[i] = sdup(val);
}
static const char *map_get(const Map *m, const char *k) {
  if (!m->keys || !m->vals) return NULL;
  size_t i = hash(k) & (m->cap - 1), probes = 0;
  while (m->keys[i]) {
    if (!strcmp(m->keys[i], k)) return m->vals[i];
    i = (i + 1) & (m->cap - 1);
    if (++probes >= m->cap) break;
  }
  return NULL;
}
static void map_free(Map *m) {
  for (size_t i = 0; m->keys && i < m->cap; i++) { sfree(m->keys[i]); sfree(m->vals[i]); }
  free(m->keys);
  free(m->vals);
}

static void list_files(const char *root, Map *by_path, Map *by_uid) {
  DIR *d = opendir(root);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (e->d_name[0] == '_' || e->d_name[0] == '.') continue;
    char sub[1024];
    snprintf(sub, sizeof sub, "%s/%s", root, e->d_name);
    DIR *s = opendir(sub);
    if (!s) continue;
    struct dirent *f;
    while ((f = readdir(s))) {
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
}

static char *read_in(const char *root, const uint8_t *key, const char *name) {
  char p[700];
  snprintf(p, sizeof p, "%s/%s", root, name);
  return (char *)lv_read_all(p, key, NULL);
}
static char *read_text(LvVault *v, const char *name) { return read_in(v->root, lv_key(v), name); }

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
// (no two lists of items ever have the same number)
int lv_vault_load(LvVault *v, const char **why) {
  static const char *msg;
  lv_oom = 0;
  if (v->untraceable && !v->has_key) { msg = "This vault is locked"; if (why) *why = msg; return -1; }
  char *text = read_text(v, "index.csv");
  if (!text) { msg = "index.csv could not be read"; if (why) *why = msg; return -1; }
  // Discreet names (_app/kv/storage.json {"discreet":true}) and the theme (_app/settings.json)
  char *kv = read_text(v, "_app/kv/storage.json");
  v->discreet = kv && strstr(kv, "\"discreet\":true");
  free(kv);
  char *settings = read_text(v, "_app/settings.json");
  v->theme[0] = 0;
  if (settings) {
    char *t = strstr(settings, "\"theme\"");
    if (t && (t = strchr(t + 7, '"'))) {
      char *e = strchr(t + 1, '"');
      if (e && e - t - 1 < (long)sizeof v->theme) { memcpy(v->theme, t + 1, e - t - 1); v->theme[e - t - 1] = 0; }
    }
    free(settings);
  }

  LvCsv c;
  lv_csv_parse(text, &c);
  free(text);
  if (c.nrows == 0) { lv_csv_free(&c); msg = "index.csv is empty"; if (why) *why = msg; return -1; }
  char **h = c.rows[0];
  int hn = c.ncells[0];
  int ci[19];
  const char *names[19] = {"id", "uid", "file", "original_name", "category", "kind", "nsfw", "quality", "added",
                           "width", "height", "duration", "preview_id", "thumb", "collection", "tags", "source", "collection_cover", ""};
  for (int k = 0; k < 18; k++) ci[k] = col(h, hn, names[k]);
  v->head = arena_cells(&v->arena, hn);
  v->nhead = v->head ? hn : 0;
  for (int k = 0; k < v->nhead; k++) v->head[k] = arena_dup(&v->arena, h[k]);

  Map by_path = {calloc(8192, sizeof(char *)), calloc(8192, sizeof(char *)), 8192};
  Map by_uid = {calloc(8192, sizeof(char *)), calloc(8192, sizeof(char *)), 8192};
  // (big vaults: room for the files at half load)
  if (c.nrows * 2 > 8192) {
    size_t cap = 1;
    while (cap < (size_t)c.nrows * 4) cap <<= 1;
    map_free(&by_path); map_free(&by_uid);
    by_path = (Map){calloc(cap, sizeof(char *)), calloc(cap, sizeof(char *)), cap};
    by_uid = (Map){calloc(cap, sizeof(char *)), calloc(cap, sizeof(char *)), cap};
  }
  list_files(v->root, &by_path, &by_uid);

  v->items = calloc(c.nrows, sizeof(LvItem));
  v->n = 0;
  for (int r = 1; r < c.nrows; r++) {
    char **row = c.rows[r];
    int n = c.ncells[r];
    if (n == 0 || !row[0][0]) continue;
    LvItem *it = &v->items[v->n++];
    // every cell kept (a rewrite gives back the same row); the fields are those same strings
    it->ncells = n;
    it->cells = arena_cells(&v->arena, n);
    if (!it->cells) { it->ncells = 0; v->n--; continue; }
    for (int k = 0; k < n; k++) it->cells[k] = arena_dup(&v->arena, row[k]);
    row = it->cells;
#define F(k) ((ci[k] >= 0 && ci[k] < n) ? row[ci[k]] : empty_)
    it->id = F(0); it->uid = F(1); it->file = F(2); it->name = F(3); it->category = F(4); it->kind = F(5);
    it->nsfw = (int)int_of(F(6));
    it->quality = (int)int_of(F(7));
    it->added = F(8);
    it->width = (int)int_of(F(9));
    it->height = (int)int_of(F(10));
    it->duration = strtod(F(11), NULL);
    it->preview_id = F(12); it->thumb = F(13); it->collection = F(14); it->tags = F(15); it->source = F(16);
    it->cover = !strcmp(F(17), "1");
#undef F
    it->view = -1;
    // its file: where the index says (Media/ with Discreet names), else by its number anywhere
    char dir[256], rel[1024];
    if (v->discreet) snprintf(dir, sizeof dir, "Media");
    else safe_name(it->category, dir, sizeof dir);
    snprintf(rel, sizeof rel, "%s/%s", dir, it->file);
    const char *found = map_get(&by_path, rel);
    if (!found && it->uid[0]) found = map_get(&by_uid, it->uid);
    it->path = found ? arena_dup(&v->arena, found) : NULL;
  }
  map_free(&by_path);
  map_free(&by_uid);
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

  // views.csv
  text = read_text(v, "views.csv");
  if (text) {
    lv_csv_parse(text, &c);
    free(text);
    if (c.nrows) {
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
        w->id = arena_dup(&v->arena, cell(row, n, k_id));
        w->uid = arena_dup(&v->arena, cell(row, n, k_uid));
        w->views = int_of(cell(row, n, k_views));
        w->last = arena_dup(&v->arena, cell(row, n, k_last));
        w->likes = int_of(cell(row, n, k_likes));
        w->last_like = arena_dup(&v->arena, cell(row, n, k_ll));
        const char *s = cell(row, n, k_secs);
        char *end;
        double sec = strtod(s, &end);
        w->seconds = end == s || !isfinite(sec) ? 0 : sec;
      }
    }
    lv_csv_free(&c);
  }
  lv_vault_moved(v);
  // each item's row
  {
    Map at = {calloc(8192, sizeof(char *)), calloc(8192, sizeof(char *)), 8192};
    if (v->nviews * 2 > 8192) {
      size_t cap = 1;
      while (cap < (size_t)v->nviews * 4) cap <<= 1;
      map_free(&at);
      at = (Map){calloc(cap, sizeof(char *)), calloc(cap, sizeof(char *)), cap};
    }
    for (int k = 0; k < v->nviews; k++) {
      char num[16];
      snprintf(num, sizeof num, "%d", k);
      map_put(&at, v->views[k].id, num);
    }
    for (int i = 0; i < v->n; i++) {
      const char *k = map_get(&at, v->items[i].id);
      v->items[i].view = k ? atoi(k) : -1;
    }
    map_free(&at);
  }
  // the hot fields, side by side
  v->hot = malloc((v->n + 1) * sizeof *v->hot);
  if (!v->hot || !v->items || lv_oom) {
    lv_vault_free(v);
    lv_oom = 0;
    msg = "Not enough memory for this vault";
    if (why) *why = msg;
    return -1;
  }
  for (int i = 0; i < v->n; i++) {
    LvItem *it = &v->items[i];
    LvHot *h = &v->hot[i];
    h->added = time_key(it->added);
    h->kind = !strcmp(it->kind, "video") ? LV_VIDEO : !strcmp(it->kind, "gif") ? LV_GIF : LV_IMAGE;
    h->quality = (uint8_t)(it->quality < 0 ? 0 : it->quality > 255 ? 255 : it->quality);
    h->view = it->view;
    h->cat = -1;
    for (int k = 0; k < v->ncats; k++) if (!strcmp(v->cats[k], it->category)) { h->cat = (int16_t)k; break; }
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
  v->items = NULL; v->views = NULL; v->cats = NULL; v->cat_counts = NULL;
  v->n = v->nviews = v->ncats = v->capviews = 0;
  lv_vault_moved(v);
}

// ---------- file ids (resolve in lib.rs) ----------
static const char *uid_of(const LvItem *it) { return it->uid[0] ? it->uid : it->id; }

static int app_file(LvVault *v, const char *id, char *out, size_t cap) {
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

uint8_t *lv_thumb_bytes(LvVault *v, const LvItem *it, size_t *n) {
  const char *t = it->thumb;
  if (!t[0]) return NULL;
  char path[1024];
  // "<pack id>:<offset>:<length>": a slice of a thumbnail pack
  const char *c2 = strrchr(t, ':');
  if (c2 && c2 != t) {
    const char *c1 = c2 - 1;
    while (c1 > t && *c1 != ':') c1--;
    if (*c1 == ':') {
      char pack[600];
      size_t pl = (size_t)(c1 - t);
      if (pl >= sizeof pack) return NULL;
      memcpy(pack, t, pl);
      pack[pl] = 0;
      unsigned long long off = strtoull(c1 + 1, NULL, 10), len = strtoull(c2 + 1, NULL, 10);
      if (!len || len > 16u * 1024 * 1024 || !app_file(v, pack, path, sizeof path)) return NULL;
      LvFile f;
      if (lv_open_direct(&f, path, lv_key(v)) != 0) return NULL; // (one read, the whole slice)
      uint8_t *b = malloc((size_t)len);
      size_t got = b ? lv_read_at(&f, off, b, (size_t)len) : 0;
      lv_close(&f);
      if (got != len) { free(b); return NULL; }
      if (n) *n = got;
      return b;
    }
  }
  // a file in _app/thumbs: its own id, or (a name like 000123.webp, a Drive id) by the item's number
  if (!app_file(v, t, path, sizeof path)) snprintf(path, sizeof path, "%s/_app/thumbs/%s.webp", v->root, uid_of(it));
  return lv_read_all(path, lv_key(v), n);
}

int lv_clip_path(LvVault *v, const LvItem *it, char *out, size_t cap) {
  if (!it->preview_id[0]) return 0;
  if (!app_file(v, it->preview_id, out, cap)) snprintf(out, cap, "%s/_app/clips/%s.mp4", v->root, uid_of(it));
  return exists(out);
}

// One more category (its name copied, its count 0): 1, or 0 with nothing changed when there's no memory.
static int grow_cats(LvVault *v, const char *name) {
  char **nc = realloc(v->cats, (v->ncats + 1) * sizeof *nc);
  if (!nc) return 0;
  v->cats = nc;
  int *nn = realloc(v->cat_counts, (v->ncats + 1) * sizeof *nn);
  if (!nn) return 0;
  v->cat_counts = nn;
  char *d = sdup(name);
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
void lv_viewed(LvVault *v, LvItem *it, const char *now) {
  LvView *w = row_for(v, it);
  w->views++;
  if (strcmp(now, w->last) > 0) w->last = arena_dup(&v->arena, now);
  v->views_dirty = 1;
}
void lv_liked(LvVault *v, LvItem *it, const char *now) {
  LvView *w = row_for(v, it);
  w->likes++;
  if (strcmp(now, w->last_like) > 0) w->last_like = arena_dup(&v->arena, now);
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
  if (last && strcmp(last, w->last) > 0) { w->last = arena_dup(&v->arena, last); ch = 1; }
  if (last_like && strcmp(last_like, w->last_like) > 0) { w->last_like = arena_dup(&v->arena, last_like); ch = 1; }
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

static void csv_cell(Buf *b, const char *s) {
  if (!s) s = "";
  if (strpbrk(s, "\",\r\n")) {
    bstr(b, "\"");
    for (const char *p = s; *p; p++) { bput(b, p, 1); if (*p == '"') bput(b, "\"", 1); }
    bstr(b, "\"");
  } else bstr(b, s);
}

// The next item number: state.json's nextUid, and never one already in the index.
static long next_uid(LvVault *v) {
  long next = 1;
  char *st = read_text(v, "_app/state.json");
  if (st) {
    char *k = strstr(st, "\"nextUid\"");
    if (k && (k = strchr(k, ':'))) next = strtol(k + 1, NULL, 10);
    free(st);
  }
  for (int i = 0; i < v->n; i++) {
    long u = strtol(v->items[i].uid, NULL, 10);
    if (u >= next) next = u + 1;
  }
  return next < 1 ? 1 : next;
}
static void save_next_uid(LvVault *v, long next) {
  char p[700], text[64];
  snprintf(p, sizeof p, "%s/_app/state.json", v->root);
  char *st = read_text(v, "_app/state.json");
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
    lv_write_all(p, lv_key(v), b.s, b.n);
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
  snprintf(b->path, sizeof b->path, "%s/_app", v->root);
  mkdir(b->path, 0777);
  snprintf(b->path, sizeof b->path, "%s/_app/coming-%d.part", v->root, b->place);
  b->has_key = lv_key(v) != NULL;
  if (b->has_key) memcpy(b->key, lv_key(v), 32);
}
static int copy_in(const LvNew *n, const char *to, const uint8_t *key) { return n->tell ? lv_copy_told(n->tell, n->u, to, key) : lv_copy_file(n->from, to, key); }
int lv_vault_bring(const LvBring *b, const LvNew *n, const uint8_t *data, size_t len) {
  if (!b->path[0] || (!data && !n->from && !n->tell)) return -1;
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

int lv_vault_add_files(LvVault *v, const LvNew *n, const uint8_t *data, size_t len, const char *ext,
                       const uint8_t *thumb, size_t tlen, int tw, int th, LvAdded *out, const char **why) {
  static const char *msg;
  if (!v || !n || !out) { if (why) *why = "Invalid save arguments"; return -1; }
  if (v->untraceable && !v->has_key) { msg = "The vault is locked"; if (why) *why = msg; return -1; }
  backup_today(v);
  long next = next_uid(v);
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
  tid[0] = 0;
  if (thumb && tlen) {
    snprintf(tpath, sizeof tpath, "%s/_app", v->root);
    mkdir(tpath, 0777);
    snprintf(tpath, sizeof tpath, "%s/_app/thumbs", v->root);
    mkdir(tpath, 0777);
    snprintf(tname, sizeof tname, "%s.jpg", uid);
    snprintf(tpath, sizeof tpath, "%s/_app/thumbs/%s", v->root, tname);
    if (lv_write_all(tpath, lv_key(v), thumb, tlen) == 0) {
      lv_b64url_encode(tname, tb, sizeof tb);
      snprintf(tid, sizeof tid, "thumbs-%s", tb);
    }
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
  for (int k = 0; k < 21; k++) { if (k) bstr(&row, ","); csv_cell(&row, cells[k]); }
  bstr(&row, "\r\n");
  char ip[700];
  snprintf(ip, sizeof ip, "%s/index.csv", v->root);
  int ok = lv_append(ip, lv_key(v), row.s, row.n) == 0;
  free(row.s);
  if (!ok) { remove(path); msg = "index.csv could not be written"; *why = msg; return -1; }
  out->ixw = lv_index_writes;
  save_next_uid(v, next + 1);
  snprintf(out->uid, sizeof out->uid, "%s", uid);
  snprintf(out->name, sizeof out->name, "%s", name);
  snprintf(out->path, sizeof out->path, "%s", path);
  snprintf(out->thumb, sizeof out->thumb, "%s", tid);
  snprintf(out->tsize, sizeof out->tsize, "%s", tsize);
  return 0;
}

// The new item into the loaded vault, without reading it all again.
int lv_vault_add_memory(LvVault *v, const LvNew *n, const LvAdded *a) {
  if (!v || !n || !a) return -1;
  char id[24];
  const char *uid = a->uid, *fname = a->name, *path = a->path, *tid = a->thumb;
  const char *orig = n->name ? n->name : "", *cat = n->category ? n->category : "", *kind = n->kind ? n->kind : "image";
  const char *added = n->added ? n->added : "", *coll = n->collection ? n->collection : "", *tags = n->tags ? n->tags : "", *src = n->source ? n->source : "";
  const char *tsize = a->tsize;
  if (a->ixw != lv_index_writes) v->index_dirty = 1; // (written whole since its row went in: again, with it)
  snprintf(id, sizeof id, "item-%s", uid);
  char kind_letter = !strcmp(kind, "video") ? 'v' : !strcmp(kind, "gif") ? 'g' : 'i';
  LvItem *items = realloc(v->items, (v->n + 1) * sizeof *items);
  LvHot *hot = realloc(v->hot, (v->n + 2) * sizeof *hot);
  if (!items || !hot) { if (items) v->items = items; if (hot) v->hot = hot; return -1; }
  v->items = items;
  v->hot = hot;
  LvItem *it = &v->items[v->n];
  memset(it, 0, sizeof *it);
  it->id = arena_dup(&v->arena, id); it->uid = arena_dup(&v->arena, uid); it->file = arena_dup(&v->arena, fname);
  it->name = arena_dup(&v->arena, orig); it->category = arena_dup(&v->arena, cat); it->kind = arena_dup(&v->arena, kind);
  it->added = arena_dup(&v->arena, added); it->preview_id = arena_dup(&v->arena, ""); it->thumb = arena_dup(&v->arena, tid);
  it->collection = arena_dup(&v->arena, coll); it->tags = arena_dup(&v->arena, tags); it->source = arena_dup(&v->arena, src);
  it->path = arena_dup(&v->arena, path);
  {
    // its cells, in the file's own column order (as the row appended was, by name)
    static const char *std[21] = {"id", "uid", "file", "original_name", "category", "kind", "nsfw", "quality", "added", "width", "height",
                                  "duration", "preview_id", "thumb", "thumbhash", "stream_id", "thumb_size", "collection", "collection_cover", "tags", "source"};
    char nsfw[8], q[8], w[16], h[16], d[32];
    snprintf(nsfw, sizeof nsfw, "%d", n->nsfw);
    snprintf(q, sizeof q, "%d", n->quality);
    lv_num_or_empty(n->width, w, sizeof w);
    lv_num_or_empty(n->height, h, sizeof h);
    lv_num_or_empty(n->duration, d, sizeof d);
    const char *val[21] = {it->id, it->uid, it->file, it->name, it->category, it->kind, nsfw, q, it->added, w, h, d, "", it->thumb, "", "", tsize, it->collection, "", it->tags, it->source};
    int nh = v->nhead ? v->nhead : 21;
    it->cells = arena_cells(&v->arena, nh);
    it->ncells = it->cells ? nh : 0;
    for (int c = 0; c < it->ncells; c++) {
      const char *name = v->nhead ? v->head[c] : std[c], *x = "";
      for (int k = 0; k < 21; k++) if (!strcmp(name, std[k])) { x = val[k]; break; }
      it->cells[c] = arena_dup(&v->arena, x);
    }
  }
  it->nsfw = n->nsfw; it->quality = n->quality; it->width = n->width; it->height = n->height; it->duration = n->duration;
  it->view = -1;
  int c;
  for (c = 0; c < v->ncats; c++) if (!strcmp(v->cats[c], cat)) break;
  if (c == v->ncats && !grow_cats(v, cat)) c = 0; // (no memory for one more: counted with the first)
  if (c < v->ncats) v->cat_counts[c]++;
  LvHot *hh = &v->hot[v->n];
  hh->added = time_key(added);
  hh->cat = (int16_t)c;
  hh->kind = kind_letter == 'v' ? LV_VIDEO : kind_letter == 'g' ? LV_GIF : LV_IMAGE;
  hh->quality = (uint8_t)n->quality;
  hh->view = -1;
  v->n++;
  lv_vault_moved(v);
  return 0;
}
int lv_vault_add(LvVault *v, const LvNew *n, const uint8_t *data, size_t len, const char *ext,
                 const uint8_t *thumb, size_t tlen, int tw, int th, const char **why) {
  LvAdded a;
  if (lv_vault_add_files(v, n, data, len, ext, thumb, tlen, tw, th, &a, why) != 0) return -1;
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
static void pend_row(Buf *b, const char **cells, int n);
static void log_deleted_item(const LvItem *it);
static Buf pend_deleted, pend_edits; // (rows, each "\r\n"-led)
int lv_item_set(LvVault *v, int i, const char *column, const char *value) {
  if (i < 0 || i >= v->n) return -1;
  int k = head_col(v, column);
  LvItem *it = &v->items[i];
  if (k < 0 || k >= it->ncells) return -1;
  if (is_editable(column) && strcmp(it->cells[k] ? it->cells[k] : "", value ? value : "") && it->id && it->id[0]) {
    char at[40];
    now_at(at, sizeof at);
    const char *c[4] = {it->id, column, value ? value : "", at};
    pend_row(&pend_edits, c, 4);
  }
  char *x = arena_dup(&v->arena, value);
  it->cells[k] = x;
  // the fields that are this cell
  if (!strcmp(column, "category")) {
    it->category = x;
    int c;
    for (c = 0; c < v->ncats; c++) if (!strcmp(v->cats[c], x)) break;
    if (c == v->ncats) {
      char **cats = realloc(v->cats, (v->ncats + 1) * sizeof *cats);
      int *counts = realloc(v->cat_counts, (v->ncats + 1) * sizeof *counts);
      if (cats) v->cats = cats;
      if (counts) v->cat_counts = counts;
      if (!cats || !counts) return -1;
      v->cats[c] = sdup(x);
      v->cat_counts[c] = 0;
      v->ncats++;
    }
    if (v->hot[i].cat >= 0 && v->hot[i].cat < v->ncats) v->cat_counts[v->hot[i].cat]--;
    v->cat_counts[c]++;
    v->hot[i].cat = (int16_t)c;
  } else if (!strcmp(column, "tags")) it->tags = x;
  else if (!strcmp(column, "collection")) it->collection = x;
  else if (!strcmp(column, "collection_cover")) it->cover = !strcmp(x, "1");
  else if (!strcmp(column, "original_name")) it->name = x;
  else if (!strcmp(column, "nsfw")) it->nsfw = (int)int_of(x);
  else if (!strcmp(column, "duration")) it->duration = strtod(x, NULL);
  else if (!strcmp(column, "quality")) { it->quality = (int)int_of(x); v->hot[i].quality = (uint8_t)(it->quality < 0 ? 0 : it->quality); }
  v->index_dirty = 1;
  return 0;
}

char *lv_index_csv(const LvVault *v) {
  int nrows = v->n + 1;
  char ***rows = malloc(nrows * sizeof *rows);
  int *nc = malloc(nrows * sizeof *nc);
  if (!rows || !nc) { free(rows); free(nc); return NULL; }
  rows[0] = v->head;
  nc[0] = v->nhead;
  for (int i = 0; i < v->n; i++) { rows[i + 1] = v->items[i].cells; nc[i + 1] = v->items[i].ncells; }
  char *t = lv_csv_text(rows, nc, nrows);
  free(rows);
  free(nc);
  return t;
}

volatile unsigned lv_index_writes;
int lv_vault_save_index(LvVault *v) {
  if (!v->index_dirty) return 0;
  if (!v->nhead) return -1; // (never write a file without its columns)
  backup_today(v);
  lv_vault_flush_logs(v);
  char *t = lv_index_csv(v);
  if (!t) return -1;
  char p[700];
  snprintf(p, sizeof p, "%s/index.csv", v->root);
  int r = lv_write_all(p, lv_key(v), t, strlen(t));
  free(t);
  lv_index_writes++;
  if (r == 0) v->index_dirty = 0;
  return r;
}

int lv_delete_for_good; // (1: a deleted item's files are removed, not kept in _trash)
static void trash_in(const char *root, const char *path, int for_good) {
  if (!path || !path[0]) return;
  struct stat st;
  if (stat(path, &st) != 0) return;
  if (for_good) { remove(path); return; }
  char bin[700], to[1400];
  snprintf(bin, sizeof bin, "%s/_trash", root);
  mkdir(bin, 0777);
  const char *name = strrchr(path, '/');
  snprintf(to, sizeof to, "%s/%s", bin, name ? name + 1 : path);
  remove(to);
  if (rename(path, to) != 0 && lv_copy_file(path, to, NULL) == 0) remove(path);
}
static void to_trash(LvVault *v, const char *path) { trash_in(v->root, path, lv_delete_for_good); }

// Many items out at once: the list closed up in one pass (one lv_vault_delete each moved the whole
// list along once per item), the files not touched; their paths noted in *trash (its first line "1"
// or "0": deleted for good, or to _trash), for lv_trash_lines to move later, off the drawing thread.
int lv_vault_remove(LvVault *v, const unsigned char *drop, char **trash, char **noted) {
  Buf b = {0}, before = pend_deleted;
  if (noted) memset(&pend_deleted, 0, sizeof pend_deleted);
  bstr(&b, lv_delete_for_good ? "1\n" : "0\n");
  int w = 0, gone = 0;
  for (int i = 0; i < v->n; i++) {
    if (!drop[i]) {
      if (w != i) { v->items[w] = v->items[i]; v->hot[w] = v->hot[i]; }
      w++;
      continue;
    }
    LvItem *it = &v->items[i];
    log_deleted_item(it);
    char p[1100];
    if (it->path && it->path[0]) { bstr(&b, it->path); bstr(&b, "\n"); }
    if (lv_clip_path(v, it, p, sizeof p)) { bstr(&b, p); bstr(&b, "\n"); }
    if (it->thumb[0] && !strchr(it->thumb, ':') && app_file(v, it->thumb, p, sizeof p)) { bstr(&b, p); bstr(&b, "\n"); }
    if (v->hot[i].cat >= 0 && v->hot[i].cat < v->ncats) v->cat_counts[v->hot[i].cat]--;
    gone++;
  }
  v->n = w;
  if (gone) { v->index_dirty = 1; lv_vault_moved(v); }
  if (noted) { *noted = pend_deleted.s; pend_deleted = before; }
  if (trash) *trash = b.s; else free(b.s);
  return gone;
}
void lv_vault_removed(char *noted) {
  if (noted) bstr(&pend_deleted, noted);
  free(noted);
}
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
    trash_in(root, p, for_good);
    if (lv_trash_left > 0) lv_trash_left--;
    if (!e) break;
    p = e;
  }
  lv_trash_left = 0;
}

int lv_vault_delete(LvVault *v, int i, int save) {
  if (i < 0 || i >= v->n) return -1;
  LvItem *it = &v->items[i];
  log_deleted_item(it);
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
static Map map_new(int n) {
  size_t cap = 64;
  while (cap < (size_t)n * 2 + 2) cap *= 2;
  Map m = {calloc(cap, sizeof(char *)), calloc(cap, sizeof(char *)), cap};
  if (!m.keys || !m.vals) { free(m.keys); free(m.vals); m.keys = m.vals = NULL; m.cap = 0; lv_oom = 1; }
  return m;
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
static void pend_row(Buf *b, const char **cells, int n) {
  bstr(b, "\r\n");
  for (int k = 0; k < n; k++) { if (k) bstr(b, ","); csv_cell(b, cells[k]); }
}
static void log_deleted_item(const LvItem *it) {
  char at[40];
  now_at(at, sizeof at);
  const char *c[3] = {it->id, it->uid, at};
  if (it->id && it->id[0]) pend_row(&pend_deleted, c, 3);
}
static const struct { const char *name, *head; } LOGS[2] = {{"_app/deleted.csv", "id,uid,deleted_at"}, {"_app/edits.csv", "id,column,value,at"}};
// rows (each "\r\n"-led) added to an _app log, made with its header when it isn't there
static int log_add(const char *root, const uint8_t *key, int which, const char *rows, size_t n) {
  if (!n) return 0;
  char p[700];
  snprintf(p, sizeof p, "%s/_app", root);
  mkdir(p, 0777);
  snprintf(p, sizeof p, "%s/%s", root, LOGS[which].name);
  char *old = read_in(root, key, LOGS[which].name);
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
  int r = b.s ? lv_write_all(p, key, b.s, b.n) : -1;
  free(b.s);
  return r;
}
char *lv_log_rows(int deleted) {
  const Buf *b = deleted ? &pend_deleted : &pend_edits;
  return b->n ? strdup(b->s) : NULL;
}
char *lv_log_text(const char *root, const uint8_t *key, int deleted, const char *rows) {
  const int w = deleted ? 0 : 1;
  char *t = read_in(root, key, LOGS[w].name);
  Buf b = {0};
  const char *s = t ? t : "";
  if (!strncmp(s, "\xEF\xBB\xBF", 3)) s += 3;
  bstr(&b, *s ? s : LOGS[w].head);
  free(t);
  if (rows) bstr(&b, rows);
  if (!b.s) bstr(&b, "");
  return b.s;
}
void lv_logs_take(char *rows[2]) {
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
  Buf *const b[2] = {&pend_deleted, &pend_edits};
  for (int k = 0; k < 2; k++) {
    if (!b[k]->n) continue;
    if (log_add(v->root, lv_key(v), k, b[k]->s, b[k]->n) == 0) { free(b[k]->s); memset(b[k], 0, sizeof *b[k]); } else r = -1;
  }
  return r;
}

// ---------- many items by their ids ----------
static unsigned id_hash(const char *s) {
  unsigned h = 2166136261u;
  for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
  return h ^ h >> 15;
}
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

// id -> when deleted (the latest; older than TOMBSTONE_DAYS left out)
static Map read_tombstones(LvVault *v, int *count) {
  *count = 0;
  char *t = read_text(v, "_app/deleted.csv");
  LvCsv c = {0};
  if (t) lv_csv_parse(t, &c);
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
  free(t);
  return m;
}
// "id\x01column" -> "at\x01value", the latest change to each
static Map read_edits(LvVault *v) {
  char *t = read_text(v, "_app/edits.csv");
  LvCsv c = {0};
  if (t) lv_csv_parse(t, &c);
  Map m = map_new(c.nrows + 8);
  if (c.nrows) {
    char **h = c.rows[0];
    int nh = c.ncells[0], ci = col(h, nh, "id"), cc = col(h, nh, "column"), cv = col(h, nh, "value"), ca = col(h, nh, "at");
    for (int r = 1; r < c.nrows; r++) {
      char **row = c.rows[r];
      int n = c.ncells[r];
      const char *id = cell(row, n, ci), *cn = cell(row, n, cc), *at = cell(row, n, ca);
      if (!*id || !is_editable(cn)) continue;
      char key[300], val[2048];
      snprintf(key, sizeof key, "%s\x01%s", id, cn);
      const char *o = map_get(&m, key);
      if (o) {
        char oat[64];
        snprintf(oat, sizeof oat, "%.*s", (int)strcspn(o, "\x01"), o);
        if (strcmp(at, oat) <= 0) continue;
      }
      snprintf(val, sizeof val, "%s\x01%s", at, cell(row, n, cv));
      map_set(&m, key, val);
    }
  }
  lv_csv_free(&c);
  free(t);
  return m;
}
// A copy of a log ("deleted (from Drive).csv" in _app): its rows joined to ours, the copy put away.
static void park_copy(LvVault *v, const char *from, const char *name);
static int fold_log_copies(LvVault *v) {
  char dir[700];
  snprintf(dir, sizeof dir, "%s/_app", v->root);
  DIR *d = opendir(dir);
  if (!d) return 0;
  char names[8][256];
  int n = 0, done = 0;
  struct dirent *e;
  while ((e = readdir(d)) && n < 8) {
    if ((is_conflict_copy(e->d_name, "deleted") || is_conflict_copy(e->d_name, "edits")) && strlen(e->d_name) < sizeof names[0])
      snprintf(names[n++], sizeof names[0], "%s", e->d_name);
  }
  closedir(d);
  for (int k = 0; k < n; k++) {
    int del = is_conflict_copy(names[k], "deleted");
    char p[1000];
    if ((size_t)snprintf(p, sizeof p, "%s/%s", dir, names[k]) >= sizeof p) continue;
    char *t = (char *)lv_read_all(p, lv_key(v), NULL);
    if (!t) continue;
    LvCsv c;
    lv_csv_parse(t, &c);
    Buf rows = {0};
    static const char *dh[] = {"id", "uid", "deleted_at"}, *eh[] = {"id", "column", "value", "at"};
    const char **h = del ? dh : eh;
    int nh = del ? 3 : 4;
    if (c.nrows) {
      int map[4];
      for (int j = 0; j < nh; j++) map[j] = col(c.rows[0], c.ncells[0], h[j]);
      for (int r = 1; r < c.nrows; r++) {
        const char *cells[4];
        for (int j = 0; j < nh; j++) cells[j] = cell(c.rows[r], c.ncells[r], map[j]);
        if (*cells[0]) pend_row(&rows, cells, nh);
      }
    }
    lv_csv_free(&c);
    free(t);
    int ok = rows.n ? log_add(v->root, lv_key(v), del ? 0 : 1, rows.s, rows.n) == 0 : 1;
    free(rows.s);
    if (ok) { park_copy(v, p, names[k]); done++; }
  }
  return done;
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
// lines for views.csv.
static int merge_index(LvVault *v, char **ours_text, const char *theirs_text, int *added, const Map *tomb, const Map *edits, Buf *renamed) {
  LvCsv a, b;
  lv_csv_parse(*ours_text, &a);
  lv_csv_parse(theirs_text, &b);
  int changed = 0;
  if (a.nrows && b.nrows) {
    char **ha = a.rows[0], **hb = b.rows[0];
    int na = a.ncells[0], nb = b.ncells[0];
    int ida = col(ha, na, "id"), uida = col(ha, na, "uid"), idb = col(hb, nb, "id"), uidb = col(hb, nb, "uid");
    int adda = col(ha, na, "added"), filea = col(ha, na, "file"), cata = col(ha, na, "category"), kinda = col(ha, na, "kind");
    int nsfwa = col(ha, na, "nsfw"), qa = col(ha, na, "quality");
    Map ids = map_new(a.nrows * 2 + b.nrows * 2);
    if (ida >= 0 && idb >= 0 && ids.cap) {
      long next = 1;
      char *st = read_text(v, "_app/state.json");
      if (st) {
        char *k = strstr(st, "\"nextUid\"");
        if (k && (k = strchr(k, ':'))) next = strtol(k + 1, NULL, 10);
        free(st);
      }
      for (int r = 1; r < a.nrows; r++) { long u = strtol(cell(a.rows[r], a.ncells[r], uida), NULL, 10); if (u >= next) next = u + 1; }
      for (int r = 1; r < b.nrows; r++) { long u = strtol(cell(b.rows[r], b.ncells[r], uidb), NULL, 10); if (u >= next) next = u + 1; }
      long next0 = next;
      int cap = a.nrows + b.nrows;
      char ***rows = malloc(cap * sizeof *rows);
      int *nc = malloc(cap * sizeof *nc);
      int *map = malloc((na + 1) * sizeof *map);
      // (strings made here: kept until the text is made)
      char **made = calloc((size_t)cap * 8 + 8, sizeof *made);
      int nmade = 0;
      int n = 0;
      if (rows && nc && map && made) {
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
        for (int r = 1; r < b.nrows; r++) {
          char **br = b.rows[r];
          int bn = b.ncells[r];
          const char *id = cell(br, bn, idb), *u = cell(br, bn, uidb);
          if (!*id || map_get(tomb, id)) continue;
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
            if (!mine) { free(row); continue; }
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
                  if (rename(from, to) == 0) { made[nmade] = sdup(nm); mine[filea] = made[nmade++]; }
                  else { free(mine); free(row); continue; } // (the file couldn't move: the row stays as it was)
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
            if (!same_path && stat(plain, &sst) == 0) snprintf(from, sizeof from, "%s", plain);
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
            if (rename(from, to) != 0) { free(row); continue; }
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
            bstr(renamed, id); bstr(renamed, "\x01"); bstr(renamed, nid); bstr(renamed, "\x01"); bstr(renamed, nuid); bstr(renamed, "\n");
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
        if (changed) {
          char *t = lv_csv_text(rows, nc, n);
          if (t) { sfree(*ours_text); *ours_text = t; } else changed = 0;
        }
        for (int r = first_new; r < n; r++) free(rows[r]);
        if (next > next0 && changed) save_next_uid(v, next);
      }
      for (int m = 0; m < nmade; m++) free(made[m]);
      free(made);
      free(rows); free(nc); free(map);
    }
    if (ids.cap) map_free(&ids);
  }
  lv_csv_free(&a);
  lv_csv_free(&b);
  return changed;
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
static int merge_views(char **ours_text, const char *theirs_text, int *counts, const Map *tomb, const char *renamed) {
  LvCsv a, b;
  lv_csv_parse(*ours_text, &a);
  lv_csv_parse(theirs_text, &b);
  int changed = 0;
  if (a.nrows && b.nrows && a.ncells[0] >= 7 && b.ncells[0] >= 7) {
    Map at = map_new(a.nrows + b.nrows);
    int cap = a.nrows + b.nrows;
    char ***rows = malloc(cap * sizeof *rows);
    int *nc = malloc(cap * sizeof *nc);
    char **mine = malloc((size_t)cap * 7 * sizeof *mine); // (rows rewritten: row k at mine + 7k)
    char (*nums)[3][32] = malloc((size_t)cap * sizeof *nums);
    if (at.cap && rows && nc && mine && nums) {
      int n = 0;
      for (int r = 0; r < a.nrows; r++) {
        rows[n] = a.rows[r];
        nc[n] = a.ncells[r];
        if (r && a.ncells[r] >= 7 && *a.rows[r][0]) { char ix[16]; snprintf(ix, sizeof ix, "%d", n); map_put(&at, a.rows[r][0], ix); }
        n++;
      }
      char (*ren)[2][24] = calloc((size_t)b.nrows + 1, sizeof *ren);
      for (int r = 1; r < b.nrows; r++) {
        if (b.ncells[r] < 7 || !*b.rows[r][0] || map_get(tomb, b.rows[r][0])) continue;
        char **t = b.rows[r];
        if (ren && renamed && *renamed && renamed_id(renamed, t[0], ren[r][0], ren[r][1])) { t[0] = ren[r][0]; t[1] = ren[r][1]; }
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
      if (changed) {
        char *text = lv_csv_text(rows, nc, n);
        if (text) { sfree(*ours_text); *ours_text = text; }
        else changed = 0;
      }
      free(ren);
    }
    free(rows); free(nc); free(mine); free(nums);
    if (at.cap) map_free(&at);
  }
  lv_csv_free(&a);
  lv_csv_free(&b);
  return changed != 0;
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

// What another copy deleted, out of index.csv and views.csv here (the files to _trash). How many.
static int sweep_tombstones(LvVault *v, const Map *tomb) {
  int gone = 0;
  char *t = read_text(v, "index.csv");
  if (t) {
    LvCsv c;
    lv_csv_parse(t, &c);
    if (c.nrows) {
      char **h = c.rows[0];
      int nh = c.ncells[0], ci = col(h, nh, "id"), cf = col(h, nh, "file"), cc = col(h, nh, "category");
      static const char *helpers[] = {"thumb", "preview_id", "stream_id"};
      char ***kept = malloc(c.nrows * sizeof *kept);
      int *kn = malloc(c.nrows * sizeof *kn);
      if (!kept || !kn) { free(kept); free(kn); lv_csv_free(&c); free(t); return 0; }
      kept[0] = c.rows[0]; kn[0] = c.ncells[0];
      int w = 1;
      for (int r = 1; r < c.nrows; r++) {
        const char *id = cell(c.rows[r], c.ncells[r], ci);
        if (!*id || !map_get(tomb, id)) { kept[w] = c.rows[r]; kn[w++] = c.ncells[r]; continue; }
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
        char *out = lv_csv_text(kept, kn, w);
        char p[700];
        snprintf(p, sizeof p, "%s/index.csv", v->root);
        if (out) lv_write_all(p, lv_key(v), out, strlen(out));
        free(out);
      }
      free(kept); free(kn);
    }
    lv_csv_free(&c);
    free(t);
  }
  t = read_text(v, "views.csv");
  if (t && gone) {
    LvCsv c;
    lv_csv_parse(t, &c);
    char ***kept = c.nrows ? malloc(c.nrows * sizeof *kept) : NULL;
    int *kn = c.nrows ? malloc(c.nrows * sizeof *kn) : NULL;
    int w = 0, out_n = 0;
    for (int r = 0; kept && kn && r < c.nrows; r++) {
      if (r && c.ncells[r] && map_get(tomb, c.rows[r][0])) { out_n++; continue; }
      kept[w] = c.rows[r]; kn[w++] = c.ncells[r];
    }
    if (out_n) {
      char *out = lv_csv_text(kept, kn, w);
      char p[700];
      snprintf(p, sizeof p, "%s/views.csv", v->root);
      if (out) lv_write_all(p, lv_key(v), out, strlen(out));
      free(out);
    }
    free(kept); free(kn);
    lv_csv_free(&c);
  }
  free(t);
  return gone;
}

// Conflict copies of index.csv, views.csv and the two logs (what a Drive sync leaves when both sides
// changed one) folded into the real ones, as vaultsync.rs folds them, then what another copy deleted
// taken out. How many copies were handled.
int lv_vault_merge_conflicts(LvVault *v, int *added, int *counts) {
  int a0 = 0, c0 = 0;
  if (!added) added = &a0;
  if (!counts) counts = &c0;
  lv_vault_flush_logs(v);
  int done = fold_log_copies(v);
  DIR *d = opendir(v->root);
  if (!d) return done ? done : -1;
  char names[16][256];
  int kinds[16], n = 0;
  struct dirent *e;
  while ((e = readdir(d)) && n < 16) {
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
  Map edits = n ? read_edits(v) : map_new(1);
  Buf renamed = {0};
  bstr(&renamed, "");
  for (int k = 0; k < n; k++) {
    char p[900];
    snprintf(p, sizeof p, "%s/%s", v->root, names[k]);
    char *theirs = (char *)lv_read_all(p, lv_key(v), NULL);
    if (!theirs) continue; // (unreadable: tried again next time)
    const char *base = kinds[k] == 1 ? "index.csv" : "views.csv";
    char *ours = read_text(v, base);
    if (!ours) ours = sdup("");
    int changed = kinds[k] == 1 ? merge_index(v, &ours, theirs, added, &tomb, &edits, &renamed) : merge_views(&ours, theirs, counts, &tomb, renamed.s);
    int ok = 1;
    if (changed) {
      backup_today(v);
      char to[700];
      snprintf(to, sizeof to, "%s/%s", v->root, base);
      ok = lv_write_all(to, lv_key(v), ours, strlen(ours)) == 0;
    }
    sfree(ours);
    free(theirs);
    if (!ok) continue;
    park_copy(v, p, names[k]);
    done++;
  }
  if (ntomb) sweep_tombstones(v, &tomb);
  free(renamed.s);
  if (tomb.cap) map_free(&tomb);
  if (edits.cap) map_free(&edits);
  return done;
}
