// Two devices' lists made one (src/core/fold.c, lists.c): each of its rules by itself, then thousands of made-up days on
// which several devices save, edit, look at and delete things and sync in turn, some syncs cut short at any step, or with
// the app in use or another device at it meanwhile, with nothing to be lost and every device to have the same in the end;
// with memory running out at every place that asks for it; and with damaged lists.
// fold_test [FIXTURES]
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static long asked, fail_at, live;
static void *t_malloc(size_t n) { if (fail_at && ++asked == fail_at) return NULL; void *p = malloc(n); live += p != NULL; return p; }
static void *t_calloc(size_t n, size_t s) { if (fail_at && ++asked == fail_at) return NULL; void *p = calloc(n, s); live += p != NULL; return p; }
static void *t_realloc(void *o, size_t n) { if (fail_at && ++asked == fail_at) return NULL; void *p = realloc(o, n); live += p && !o; return p; }
static char *t_strdup(const char *s) { char *p = t_malloc(strlen(s) + 1); return p ? strcpy(p, s) : NULL; }
static void t_free(void *p) { live -= p != NULL; free(p); }
#include "../src/core/lvcrypt.h"
static int card_at, card_n, card_off; // (the change of the card that fails, 0: none; and all after it: its power's gone)
static int card_no(void) { return card_at && (++card_n == card_at || (card_off && card_n > card_at)); }
static int t_rename(const char *a, const char *b) { return card_no() ? -1 : rename(a, b); }
static int t_write_all(const char *p, const uint8_t *key, const void *d, size_t n) { return card_no() ? -1 : lv_write_all(p, key, d, n); }
#define rename t_rename
#define lv_write_all t_write_all
#define malloc t_malloc
#define calloc t_calloc
#define realloc t_realloc
#undef strdup
#define strdup t_strdup
#define free t_free
#include "../src/core/fold.c"
#include "../src/core/lists.c"
#define cell cell_in // (each has one of its own)
#include "../src/core/vault.c"
#undef cell
#define put_text card_put
#define col_of card_col
#define is_there card_there
#define text_of card_text
#include "../src/core/lists_card.c"
#undef put_text
#undef col_of
#undef is_there
#undef text_of
#undef rename
#undef lv_write_all
#undef malloc
#undef calloc
#undef realloc
#undef strdup
#undef free

static int bad, tests;
#define CHECK(c, ...) do { tests++; if (!(c)) { bad++; printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define IH "\xEF\xBB\xBFid,uid,file,original_name,category,kind,nsfw,quality,added,width,height,duration,preview_id,thumb,thumbhash,stream_id,thumb_size,collection,collection_cover,tags,source\r\n"
#define VH "\xEF\xBB\xBFid,uid,views,last_viewed,appreciations,last_appreciated,seconds_viewed\r\n"
#define DH "\xEF\xBB\xBFid,uid,deleted_at\r\n"
#define EH "\xEF\xBB\xBFid,column,value,at\r\n"
static char *row(char *out, int uid, const char *name, const char *cat, int quality, const char *added, const char *tags) {
  char b[80], id[40];
  sprintf(id, "%06d.jpg", uid);
  lv_b64url_encode(id, b, sizeof b);
  sprintf(out, "item-%06d,%06d,%06d_261201_i00%d_%s.webp,%s,%s,image,0,%d,%s,10,20,,,thumbs-%s,,,10x20,,,%s,\r\n", uid, uid, uid, quality, cat, name, cat, quality, added, b, tags);
  return out;
}
static char *cat_(char *out, const char *const *p) { *out = 0; for (; *p; p++) strcat(out, *p); return out; }
#define J(out, ...) cat_(out, (const char *const[]){__VA_ARGS__, NULL})
static int all_known(void *u, const char *rel, const char *uid) { (void)rel; (void)uid; return *(int *)u; }
static int its_moved(void *u, const char *rel, const char *uid) { (void)u; (void)rel; return uid ? FOLD_HERE | FOLD_STEP : 0; } // (not at its place: only found by its number)
// (a list's cell, by the id and the column)
static const char *at(const char *text, const char *id, const char *col) {
  static char out[4][4000];
  static int k;
  LvCsv c;
  lv_csv_parse(text, &c);
  char *o = out[k = (k + 1) % 4];
  strcpy(o, "(none)");
  for (int r = 1; r < c.nrows; r++) if (!strcmp(c.rows[r][0], id)) { snprintf(o, 4000, "%s", cell(&c, r, col_of(c.rows[0], c.ncells[0], col))); break; }
  lv_csv_free(&c);
  return o;
}
static int rows_in(const char *text) { LvCsv c; lv_csv_parse(text, &c); const int n = c.nrows - 1; lv_csv_free(&c); return n; }

static void rules(void) {
  static char a[9000], b[9000], w[9000], r1[900], r2[900], r3[900];
  int known = FOLD_HERE | FOLD_THERE | FOLD_STEP;
  LvFolded o;
#define FOLD(...) do { LvFoldIn in = {__VA_ARGS__}; in.file = in.file ? in.file : all_known; in.u = in.u ? in.u : &known; CHECK(lv_fold(&in, &o) == 0, "it folds"); } while (0)
  const char *T1 = "2026-12-01T10:00:00Z", *T2 = "2026-12-02T10:00:00.000Z";
  // the same on both sides: nothing's to be done
  J(a, IH, row(r1, 1, "one", "Photos", 5, T1, "x"));
  FOLD({a, VH}, {a, VH}, {a, VH});
  CHECK(!o.here[0] && !o.there[0] && !o.here[1] && !o.there[1] && !strcmp(o.text[0], a), "nothing to do");
  lv_fold_free(&o);
  // one more on each side
  J(w, IH, row(r1, 1, "one", "Photos", 5, T1, "x"));
  J(a, w, row(r2, 2, "ours", "Photos", 5, T1, "x"));
  J(b, w, row(r2, 3, "theirs", "Photos", 5, T1, "x"));
  FOLD({a}, {b}, {w});
  CHECK(o.here[0] && o.there[0] && rows_in(o.text[0]) == 3 && o.added == 1 && o.t_added == 1, "one more on each side: %s", o.text[0]);
  lv_fold_free(&o);
  // only theirs is new: theirs as it is, and the other way round
  FOLD({w}, {b}, {w}); CHECK(o.here[0] && !o.there[0] && !strcmp(o.text[0], b), "theirs as it is"); lv_fold_free(&o);
  FOLD({a}, {w}, {w}); CHECK(!o.here[0] && o.there[0] && !strcmp(o.text[0], a), "ours as it is"); lv_fold_free(&o);
  // two details of one item, one changed on each side
  J(a, IH, row(r1, 1, "one", "Photos", 9, T1, "x"));
  J(b, IH, row(r1, 1, "one", "Photos", 5, T1, "x y"));
  FOLD({a}, {b}, {w});
  CHECK(!strcmp(at(o.text[0], "item-000001", "quality"), "9") && !strcmp(at(o.text[0], "item-000001", "tags"), "x y"), "each detail by itself: %s", o.text[0]);
  lv_fold_free(&o);
  // the same detail on both: the later one of the log, whichever side it's on
  J(b, IH, row(r1, 1, "one", "Photos", 2, T1, "x"));
  FOLD({a, 0, 0, EH "item-000001,quality,9,2026-12-05T10:00:00.000Z\r\n"}, {b, 0, 0, EH "item-000001,quality,2,2026-12-06T10:00:00.000Z\r\n"}, {w});
  CHECK(!strcmp(at(o.text[0], "item-000001", "quality"), "2"), "theirs is later"); CHECK(!strcmp(o.text[3], EH "item-000001,quality,2,2026-12-06T10:00:00.000Z\r\n") && o.here[3] && !o.there[3], "the later edit's in both logs: %s", o.text[3]);
  lv_fold_free(&o);
  FOLD({a, 0, 0, EH "item-000001,quality,9,2026-12-07T10:00:00.000Z\r\n"}, {b, 0, 0, EH "item-000001,quality,2,2026-12-06T10:00:00.000Z\r\n"}, {0});
  CHECK(!strcmp(at(o.text[0], "item-000001", "quality"), "9"), "ours is later, without knowing what it was"); lv_fold_free(&o);
  // only they changed it, on a device whose clock is behind ours: theirs all the same
  J(a, IH, row(r1, 1, "one", "Photos", 5, T1, "x"));
  FOLD({a, 0, 0, EH "item-000001,quality,5,2026-12-07T10:00:00.000Z\r\n"}, {b, 0, 0, EH "item-000001,quality,5,2026-12-07T10:00:00.000Z\r\nitem-000001,quality,2,2026-12-07T09:00:00.000Z\r\n"}, {w});
  CHECK(!strcmp(at(o.text[0], "item-000001", "quality"), "2"), "a clock behind ours"); lv_fold_free(&o);
  // their list is an older one, put over ours by the PC: what was changed here stays
  J(b, IH, row(r1, 1, "one", "Photos", 5, T1, "z"));
  FOLD({a, 0, 0, EH "item-000001,tags,x,2026-12-07T10:00:00.000Z\r\n"}, {b, 0, 0, NULL}, {w});
  CHECK(!strcmp(at(o.text[0], "item-000001", "tags"), "x") && o.there[0] && !o.here[0], "an older list of theirs"); lv_fold_free(&o);
  // deleted there, and here
  J(a, IH, row(r1, 1, "one", "Photos", 5, T1, "x"), row(r2, 2, "two", "Photos", 5, T1, "x"), row(r3, 3, "three", "Photos", 5, T1, "x"));
  J(b, IH, row(r1, 1, "one", "Photos", 5, T1, "x"), row(r3, 3, "three", "Photos", 5, T1, "x"));
  FOLD({a, VH "item-000002,000002,4,,0,,\r\n", DH}, {b, VH "item-000002,000002,4,,0,,\r\n", DH "item-000002,000002,2026-12-05T10:00:00.000Z\r\n"}, {a});
  CHECK(rows_in(o.text[0]) == 2 && o.gone == 1 && !o.there[0] && rows_in(o.text[1]) == 0 && o.here[2] && !o.there[2], "deleted there: %s", o.text[0]); lv_fold_free(&o);
  FOLD({b, 0, DH "item-000002,000002,2026-12-05T10:00:00.000Z\r\n"}, {a, 0, DH}, {a});
  CHECK(rows_in(o.text[0]) == 2 && o.t_gone == 1 && !o.here[0] && o.there[2], "deleted here"); lv_fold_free(&o);
  // gone from there without a word, its file too; or its file still there
  known = FOLD_HERE | FOLD_STEP;
  FOLD({a}, {b}, {a}); CHECK(rows_in(o.text[0]) == 2 && o.gone == 1, "gone with its file"); lv_fold_free(&o);
  known = FOLD_HERE | FOLD_THERE | FOLD_STEP;
  FOLD({a}, {b}, {a}); CHECK(rows_in(o.text[0]) == 3 && o.there[0] && !o.here[0], "its file is there: it stays"); lv_fold_free(&o);
  // two devices saved something under one number
  known = FOLD_HERE;
  J(w, IH, row(r1, 1, "one", "Photos", 5, T1, "x"));
  J(a, w, row(r2, 2, "ours", "Photos", 5, T2, "x"));
  J(b, w, row(r2, 2, "theirs", "Clips", 5, T1, "x"));
  FOLD({a, VH "item-000002,000002,4,,0,,\r\n", 0, EH "item-000002,tags,x,2026-12-05T10:00:00.000Z\r\n", "{\"nextUid\":3}"}, {b, 0, 0, 0, "{\"nextUid\":7}"}, {w});
  CHECK(o.nnum == 1 && !strcmp(o.num[0].id, "item-000002") && !strcmp(o.num[0].nid, "item-000007") && !strcmp(o.num[0].file, "000007_261201_i005_Photos.webp"), "ours gets the next number");
  CHECK(o.nnum == 1 && o.num[0].moves && !strcmp(o.num[0].moves, "Photos/000002_261201_i005_Photos.webp\x01Photos/000007_261201_i005_Photos.webp\n_app/thumbs/000002.jpg\x01_app/thumbs/000007.jpg\n"), "its files: %s", o.nnum ? o.num[0].moves : "");
  {
    char *t[LV_LISTS] = {t_strdup(a), t_strdup(VH "item-000002,000002,4,,0,,\r\n"), NULL, t_strdup(EH "item-000002,tags,x,2026-12-05T10:00:00.000Z\r\n"), NULL};
    CHECK(lv_fold_renumber(t, o.num, o.nnum) == 0, "renumbered");
    CHECK(!strcmp(at(t[0], "item-000007", "original_name"), "ours") && !strcmp(at(t[1], "item-000007", "views"), "4") && !strcmp(at(t[3], "item-000007", "value"), "x"), "in all its lists: %s", t[0]);
    lv_fold_free(&o);
    FOLD({t[0], t[1], 0, t[3], "{\"nextUid\":3}"}, {b, 0, 0, 0, "{ \"a\":1, \"nextUid\": 7 ,\"b\":2}"}, {w});
    CHECK(!o.nnum && rows_in(o.text[0]) == 3 && !strcmp(o.text[4], "{ \"a\":1, \"nextUid\":8,\"b\":2}") && o.here[4] && o.there[4], "then both are in: %s", o.text[4]);
    for (int k = 0; k < LV_LISTS; k++) t_free(t[k]);
    lv_fold_free(&o);
  }
  // the PC found the two first, and gave ours the number
  known = FOLD_HERE | FOLD_THERE | FOLD_STEP;
  J(b, w, row(r2, 2, "theirs", "Clips", 5, T1, "x"), row(r3, 9, "ours", "Photos", 5, T2, "x y"));
  FOLD({a}, {b}, {a});
  CHECK(o.nnum == 1 && !strcmp(o.num[0].nid, "item-000009") && !strcmp(o.num[0].file, "000009_261201_i005_Photos.webp") && strstr(o.num[0].moves, "Photos/000002_261201_i005_Photos.webp\x01Photos/000009_"), "the number the PC gave it"); lv_fold_free(&o);
  // deleted there, what both had isn't known any more (a sync was stopped as its lists went up), and since then its category
  // was changed here: its file's still in the old one's folder, and both had it. It's that one: it goes
  J(a, IH, row(r1, 1, "one", "Photos", 5, T1, "x"), row(r2, 2, "ours", "Clips", 5, T1, "x"));
  J(b, IH, row(r1, 1, "one", "Photos", 5, T1, "x"));
  FOLD({a, 0, DH}, {b, 0, DH "item-000002,000002,2026-12-05T10:00:00.000Z\r\n"}, .file = its_moved, .synced = 1);
  CHECK(!o.nnum && rows_in(o.text[0]) == 1 && o.gone == 1, "deleted there, in another folder here: %s", o.text[0]); lv_fold_free(&o);
  // deleted there: another item that had the number of one of ours that never was in Drive
  known = FOLD_HERE;
  FOLD({a, 0, DH}, {w, 0, DH "item-000002,000002,2026-12-05T10:00:00.000Z\r\n"}, {w});
  CHECK(o.nnum == 1 && !strcmp(o.num[0].nid, "item-000003"), "not ours: it gets another number (%d)", o.nnum); lv_fold_free(&o);
  // one of ours was saved and deleted between two syncs; theirs has the number: ours is no word about it
  J(b, w, row(r2, 2, "theirs", "Clips", 5, T1, "x"));
  known = FOLD_THERE;
  FOLD({w, 0, DH "item-000002,000002,2026-12-05T10:00:00.000Z\r\n"}, {b, 0, DH}, {w});
  CHECK(rows_in(o.text[0]) == 2 && !o.there[0] && rows_in(o.text[2]) == 0 && o.here[2] && !o.there[2], "theirs stays: %s", o.text[2]); lv_fold_free(&o);
  // both knew that it was deleted, and another device's log went over that one: it's said again
  known = 0;
  FOLD({w, 0, DH "item-000002,000002,2026-12-05T10:00:00.000Z\r\n"}, {w, 0, DH}, {w, 0, DH "item-000002,000002,2026-12-05T10:00:00.000Z\r\n"});
  CHECK(rows_in(o.text[2]) == 1 && !o.here[2] && o.there[2], "it stays deleted: %s", o.text[2]); lv_fold_free(&o);
  // a detail changed and changed back here, after it was changed there
#define ED(v, at) "item-000001,tags," v "," at "\r\n"
  J(a, IH, row(r1, 1, "one", "Photos", 5, T1, "x"));
  J(b, IH, row(r2, 1, "one", "Photos", 5, T1, "y"));
  FOLD({a, 0, 0, EH ED("z", "2026-12-05T12:00:00.000Z") ED("x", "2026-12-05T12:00:01.000Z")}, {b, 0, 0, EH ED("y", "2026-12-05T11:00:00.000Z")}, {a});
  CHECK(!strcmp(at(o.text[0], "item-000001", "tags"), "x") && !o.here[0] && o.there[0], "the later word, ours: %s", o.text[0]); lv_fold_free(&o);
  FOLD({b, 0, 0, EH ED("y", "2026-12-05T11:00:00.000Z")}, {a, 0, 0, EH ED("z", "2026-12-05T12:00:00.000Z") ED("x", "2026-12-05T12:00:01.000Z")}, {a});
  CHECK(!strcmp(at(o.text[0], "item-000001", "tags"), "x") && o.here[0] && !o.there[0], "the later word, theirs: %s", o.text[0]); lv_fold_free(&o);
  FOLD({a, 0, 0, EH ED("z", "2026-12-05T10:00:00.000Z") ED("x", "2026-12-05T10:00:01.000Z")}, {b, 0, 0, EH ED("y", "2026-12-05T11:00:00.000Z")}, {a});
  CHECK(!strcmp(at(o.text[0], "item-000001", "tags"), "y") && o.here[0] && !o.there[0], "theirs was the later one: %s", o.text[0]); lv_fold_free(&o);
  // counts: what each side counted since; not known what it was, the larger; never less
  J(a, IH, row(r1, 1, "one", "Photos", 5, T1, "x"));
#define V(n, last, l, s) VH "item-000001,000001," n "," last "," l ",," s "\r\n"
  FOLD({a, V("7", "2026-12-05T10:00:00.000Z", "1", "12.5")}, {a, V("9", "2026-12-04T10:00:00.000Z", "2", "20")}, {a, V("5", "2026-12-01T10:00:00.000Z", "1", "10.2")});
  CHECK(!strcmp(at(o.text[1], "item-000001", "views"), "11") && !strcmp(at(o.text[1], "item-000001", "appreciations"), "2") && !strcmp(at(o.text[1], "item-000001", "seconds_viewed"), "22.3") && !strcmp(at(o.text[1], "item-000001", "last_viewed"), "2026-12-05T10:00:00.000Z") && o.here[1] && o.there[1], "counted together: %s", o.text[1]); lv_fold_free(&o);
  FOLD({a, V("7", "", "1", "")}, {a, V("9", "", "0", "")}, {0});
  CHECK(!strcmp(at(o.text[1], "item-000001", "views"), "9") && !strcmp(at(o.text[1], "item-000001", "appreciations"), "1"), "the larger of the two"); lv_fold_free(&o);
  FOLD({a, V("7", "", "1", "")}, {a, V("3", "", "1", "")}, {a, V("5", "", "1", "")});
  CHECK(!strcmp(at(o.text[1], "item-000001", "views"), "7") && !o.here[1] && o.there[1], "never less than ours"); lv_fold_free(&o);
  // a column that only one side has, and theirs with none of ours
  FOLD({IH "item-000001,000001,a.webp,n,Photos,image,0,5,2026-12-01T10:00:00Z,1,2,,,,,,,,,t,s\r\n"}, {"id,uid,file,category,added,stars\r\nitem-000001,000001,a.webp,Photos,2026-12-01T10:00:00Z,4\r\n"}, {0});
  CHECK(!strcmp(at(o.text[0], "item-000001", "stars"), "4") && !strcmp(at(o.text[0], "item-000001", "tags"), "t"), "the columns of both: %s", o.text[0]); lv_fold_free(&o);
  // none on one side, or what isn't a list
  FOLD({0}, {b, VH, DH, EH, "{\"nextUid\":7}"}, {0}); CHECK(!strcmp(o.text[0], b) && o.here[0] && !o.there[0] && !strcmp(o.text[4], "{\"nextUid\":7}") && o.here[4] && !o.there[4], "none here"); lv_fold_free(&o);
  FOLD({b, VH}, {0}, {0}); CHECK(!strcmp(o.text[0], b) && !o.here[0] && o.there[0] && o.there[1], "none there"); lv_fold_free(&o);
  { LvFoldIn in = {{b}, {"<html>"}}; CHECK(lv_fold(&in, &o) == -2 && !o.text[0], "not a list"); }
  // which files an index names
  {
    char got[900] = "";
    lv_fold_files(a, 0, (void (*)(void *, const char *, const char *))NULL == 0 ? ({ void f(void *u, const char *rel, const char *uid) { strcat(strcat(u, rel), uid ? "* " : " "); } f; }) : NULL, got);
    CHECK(!strcmp(got, "Photos/000001_261201_i005_Photos.webp* _app/thumbs/000001.jpg "), "the files: %s", got);
  }
}

// ---------- several devices ----------
static int talk; // (LV_TALK=1: what happens is told)
#define TELL(...) do { if (talk) { printf(__VA_ARGS__); printf("\n"); } } while (0)
static void tell_list(const char *who, const char *index) {
  LvCsv c;
  if (!talk) return;
  lv_csv_parse(index ? index : IH, &c);
  printf("    %s:", who);
  for (int r = 1; r < c.nrows; r++) printf(" %d=%s", atoi(c.rows[r][1]), cell(&c, r, 20));
  printf("\n");
  lv_csv_free(&c);
}
static void tell_views(const char *who, const char *views) {
  LvCsv c;
  if (!talk) return;
  lv_csv_parse(views ? views : VH, &c);
  printf("    %s:", who);
  for (int r = 1; r < c.nrows; r++) printf(" %d:%s", atoi(c.rows[r][1]), cell(&c, r, 2));
  printf("\n");
  lv_csv_free(&c);
}
static unsigned seed;
static unsigned rnd(unsigned n) { seed = seed * 1103515245u + 12345u; return (seed >> 8) % n; }
#define MOST 400
typedef struct { char path[64]; int g; unsigned id; } F; // (a file, and whose it is: the item it was made for; in Drive, its id: there two may have one name)
typedef struct { F f[MOST * 2]; int n; } Files;
static int find_file(const Files *s, const char *p) { for (int k = 0; k < s->n; k++) if (!strcmp(s->f[k].path, p)) return k; return -1; }
static int find_uid(const Files *s, const char *u) { for (int k = 0; k < s->n; k++) { const char *n = strchr(s->f[k].path, '/'); if (n && !strncmp(n + 1, u, strlen(u)) && n[1 + strlen(u)] == '_') return k; } return -1; }
static long top_file(const Files *s) { long t = 0; for (int k = 0; k < s->n; k++) { const long n = lv_name_number(strchr(s->f[k].path, '/') + 1); if (n > t) t = n; } return t; }
static void add_file_id(Files *s, const char *p, int g, unsigned id) { if (s->n < MOST * 2) { snprintf(s->f[s->n].path, 64, "%s", p); s->f[s->n].id = id; s->f[s->n++].g = g; } }
static void add_file(Files *s, const char *p, int g) { add_file_id(s, p, g, 0); }
static int find_id(const Files *s, unsigned id) { for (int k = 0; k < s->n; k++) if (id && s->f[k].id == id) return k; return -1; }
static void del_file(Files *s, int k) { s->f[k] = s->f[--s->n]; }
typedef struct { char md5[33], *t; } Kept;
typedef struct {
  char *t[LV_LISTS], *was[2]; Files files, both; int synced, clock, nr;
  char *half_ours[2]; unsigned half; // (another app's: half: a sync was cut short after Drive had its lists: what ours were then)
  char *note; Kept kept[LV_LISTS][6]; // (this app's: what lists.c keeps)
  char *moving; // (its files are getting new names)
  Files ids;    // (what it puts into Drive, by the ids it was given for that: written down before anything goes there)
  int another;  // (it isn't this app: its files go first, then its lists)
} Dev;
static char *drive_t[LV_LISTS], drive_m[LV_LISTS][33];
static Files drive_f;
static unsigned packs; // (each version there has another md5, also of the same words: they're encrypted)
static void there_is(int k, char *t, const char *md5) {
  t_free(drive_t[k]);
  drive_t[k] = t;
  if (md5) strcpy(drive_m[k], md5); else sprintf(drive_m[k], "%016llx%08x", (unsigned long long)lv_hash64(t), ++packs);
}
static long long now_; // (in milliseconds: no two things happen in the same one)
#define A_MINUTE 60000
static int gs, lost[MOST * 8], views_of[MOST * 8], edits, over[MOST * 40]; // (over: an edit that another one took the place of, by one who saw it)
static void when(char *out, const int clock) { // (from the 1st of December on, by a clock that's so many minutes off)
  const long long ms = ++now_ + 60ll * A_MINUTE + clock * A_MINUTE;
  time_t s = 1796083200 + (time_t)(ms / 1000);
  struct tm g;
  gmtime_r(&s, &g);
  sprintf(out + strftime(out, 40, "%Y-%m-%dT%H:%M:%S", &g), ".%03dZ", (int)(ms % 1000));
}
static void put_text(char **t, char *s) { t_free(*t); *t = s; }
static void append(char **t, const char *head, const char *line) {
  char *s = t_malloc(strlen(*t ? *t : head) + strlen(line) + 1);
  strcat(strcpy(s, *t ? *t : head), line);
  put_text(t, s);
}
static int g_of(const LvCsv *c, int r) { return atoi(cell(c, r, 20) + 1); }
static void save_one(Dev *d) {
  char r[600], tm[40], u[16], b[80], id[40], p[200];
  long n = next_of(d->t[LV_STATE]);
  if (n < 1) n = 1;
  LvCsv c;
  lv_csv_parse(d->t[LV_INDEX] ? d->t[LV_INDEX] : IH, &c);
  for (int k = 1; k < c.nrows; k++) if (number_of(c.rows[k][1]) >= n) n = number_of(c.rows[k][1]) + 1;
  lv_csv_free(&c);
  const int g = gs++, q = rnd(4);
  when(tm, d->clock);
  sprintf(u, "%06ld", n);
  sprintf(id, "%s.jpg", u);
  lv_b64url_encode(id, b, sizeof b);
  sprintf(r, "item-%s,%s,%s_261201_i000_%s.webp,n%d,%s,image,0,%d,%s,1,2,,,thumbs-%s,,,1x2,,,t,g%d\r\n", u, u, u, q & 1 ? "Clips" : "Photos", g, q & 1 ? "Clips" : "Photos", q, tm, b, g);
  append(&d->t[LV_INDEX], IH, r);
  sprintf(p, "%s/%s_261201_i000_%s.webp", q & 1 ? "Clips" : "Photos", u, q & 1 ? "Clips" : "Photos");
  add_file(&d->files, p, g);
  sprintf(p, "_app/thumbs/%s.jpg", u);
  add_file(&d->files, p, g);
  sprintf(r, "{\"nextUid\":%ld}", n + 1);
  put_text(&d->t[LV_STATE], t_strdup(r));
  views_of[g] = 0; lost[g] = 0;
}
static void rewrite(Dev *d, int which, int r, const char *id, const char *uid) { // (edited, deleted or looked at)
  LvCsv c;
  lv_csv_parse(d->t[LV_INDEX], &c);
  const int g = g_of(&c, r);
  char line[300], tm[40], v[16], file[80];
  when(tm, d->clock);
  TELL("   (device %d: %s %s, g%d)", d->nr, which == 0 ? "edits" : which == 1 ? "deletes" : which == 3 ? "deletes and brings back" : which == 4 ? "moves" : "looks at", uid, g);
  if (which == 4) { // (another category: its file gets another name)
    static const char *const CATS[3] = {"Photos", "Clips", "Art"};
    const char *to = CATS[rnd(3)];
    if (strcmp(to, c.rows[r][4])) {
      char p[200];
      media_of(c.rows[r][4], c.rows[r][2], 0, p, sizeof p);
      int k = find_file(&d->files, p);
      if (k < 0) k = find_uid(&d->files, uid);
      sprintf(file, "%s_261201_i000_%s.webp", uid, to);
      c.rows[r][4] = (char *)to;
      CHECK(k < 0 || d->files.f[k].g == g, "another category for an item's own file (%s)", p);
      if (k >= 0 && d->another) { c.rows[r][2] = file; sprintf(d->files.f[k].path, "%s/%s", to, file); } // (the PC renames it, the Vita doesn't)
      sprintf(line, "%s,category,%s,%s\r\n", id, to, tm);
      append(&d->t[LV_EDITS], EH, line);
    }
  } else if (which == 0) {
    if (c.rows[r][19][0] == 'e') over[atoi(c.rows[r][19] + 1)] = 1;
    sprintf(v, "e%d", ++edits);
    c.rows[r][19] = v;
    sprintf(line, "%s,tags,%s,%s\r\n", id, v, tm);
    append(&d->t[LV_EDITS], EH, line);
  } else if (which == 3) { // (deleted and brought back, by a version of the app that left it in the log: that one knew nothing whose file isn't here)
    sprintf(line, "%s,%s,%s\r\n", id, uid, tm);
    if (find_uid(&d->files, uid) >= 0) { append(&d->t[LV_DELETED], DH, line); if (lost[g]) lost[g] = 2; } // (deleted on another one before: which was later is for the two clocks to say)
  } else if (which == 1) {
    char p[200];
    sprintf(line, "%s,%s,%s\r\n", id, uid, tm);
    append(&d->t[LV_DELETED], DH, line);
    media_of(c.rows[r][4], c.rows[r][2], 0, p, sizeof p);
    int k = find_file(&d->files, p);
    if (k < 0) k = find_uid(&d->files, uid);
    CHECK(k < 0 || d->files.f[k].g == g, "a deleted item's own file (%s)", p); // (k < 0: it hasn't come yet)
    if (k >= 0) del_file(&d->files, k);
    sprintf(p, "_app/thumbs/%s.jpg", uid);
    if ((k = find_file(&d->files, p)) >= 0) del_file(&d->files, k);
    lost[g] = 1;
    memmove(c.rows + r, c.rows + r + 1, (size_t)(c.nrows - r - 1) * sizeof *c.rows);
    c.nrows--;
  } else {
    LvCsv w;
    lv_csv_parse(d->t[LV_VIEWS] ? d->t[LV_VIEWS] : VH, &w);
    int q = -1;
    for (int k = 1; k < w.nrows; k++) if (!strcmp(w.rows[k][0], id)) q = k;
    views_of[g]++;
    if (q < 0) { sprintf(line, "%s,%s,1,%s,0,,\r\n", id, uid, tm); append(&d->t[LV_VIEWS], VH, line); }
    else {
      char n[16];
      sprintf(n, "%d", atoi(w.rows[q][2]) + 1);
      w.rows[q][2] = n;
      if (strcmp(tm, w.rows[q][3]) > 0) w.rows[q][3] = tm;
      put_text(&d->t[LV_VIEWS], lv_csv_text(w.rows, w.ncells, w.nrows));
    }
    lv_csv_free(&w);
  }
  if (which < 2 || which == 4) put_text(&d->t[LV_INDEX], lv_csv_text(c.rows, c.ncells, c.nrows));
  lv_csv_free(&c);
}
static int skipped, back, stray; // (how many came back that had been deleted; files that are nobody's any more)
static int renames; // (items get other categories too)
static void use(Dev *d, int most) {
  for (int k = rnd(most); k >= 0; k--) {
    now_ += rnd(40) * A_MINUTE;
    LvCsv c;
    lv_csv_parse(d->t[LV_INDEX] ? d->t[LV_INDEX] : IH, &c);
    const int n = c.nrows - 1, what = rnd(10), r = n ? 1 + (int)rnd((unsigned)n) : 0;
    char id[40], uid[24];
    if (n) { strcpy(id, c.rows[r][0]); strcpy(uid, c.rows[r][1]); }
    lv_csv_free(&c);
    if (!n || (what < 4 && gs < MOST * 7)) { if (n < MOST / 3) save_one(d); } else rewrite(d, what < 6 ? (renames && rnd(2) ? 4 : 0) : what < 7 ? 1 : what < 8 && rnd(4) == 0 ? 3 : 2, r, id, uid);
  }
}
static void live_a_day(Dev *d) { use(d, 5); }
static int look(void *u, const char *rel, const char *uid) {
  const Dev *d = u;
  int b = 0;
#define IN(set, bit) if (find_file(set, rel) >= 0 || (uid && find_uid(set, uid) >= 0)) b |= bit
  IN(&d->files, FOLD_HERE); IN(&drive_f, FOLD_THERE); IN(&d->both, FOLD_STEP);
#undef IN
  const int h = find_file(&d->files, rel), t = find_file(&drive_f, rel);
  if (h >= 0 && t >= 0 && d->files.f[h].g != drive_f.f[t].g && find_file(&d->both, rel) < 0) b |= FOLD_OTHER;
  for (int k = 0; uid && k < drive_f.n; k++) {
    const char *n = strchr(drive_f.f[k].path, '/') + 1;
    if (!strncmp(n, uid, strlen(uid)) && n[strlen(uid)] == '_' && find_file(&d->files, drive_f.f[k].path) < 0 && find_file(&d->both, drive_f.f[k].path) < 0) b |= FOLD_OTHER;
  }
  return b;
}
static unsigned new_id_(void);
static int beyond; // (1: something came up that isn't made up here: this history says nothing)
static void want(void *u, const char *rel, const char *uid) { char **w = u; if (uid) { strcat(*w, "\n"); strcat(*w, uid); } else { strcat(*w, "\n"); strcat(*w, rel); } }
// Where an item's own file goes when it gets another number: it may be in another folder than its category's (the app
// doesn't move it), and stays there. moves' first line, put right; out: all of them
static void own_move(const Dev *d, const LvRenum *m, char *out, size_t cap) {
  const char *s = m->moves ? m->moves : "";
  char p[200], from[200], to[200];
  *out = 0;
  if (m->file && *s) {
    sscanf(s, "%199[^\x01]\x01%199[^\n]", from, to);
    s = strchr(s, '\n') + 1;
    int f = find_file(&d->files, from);
    if (f < 0 && (f = find_uid(&d->files, m->uid)) >= 0) {
      strcpy(from, d->files.f[f].path);
      if (!m->twin) { snprintf(p, sizeof p, "%.*s/%s", (int)strcspn(from, "/"), from, strchr(to, '/') + 1); strcpy(to, p); }
    }
    snprintf(out, cap, "%s\x01%s\n", from, to);
  }
  strcat(out, s);
}
// One sync as the app does it: numbers that clash, files, lists, deletions. cut: where it stops short (0: not)
static void sync_(Dev *d, int cut) {
  LvFolded o;
  char *was[2] = {d->was[0], d->was[1]};
  // (first of all: no new item gets a number that a file has there, whose row may come later)
  if (top_file(&drive_f) >= next_of(d->t[LV_STATE])) put_text(&d->t[LV_STATE], lv_fold_with_next(d->t[LV_STATE], top_file(&drive_f) + 1));
  TELL("sync, cut %d%s", cut, d->half ? ", after one cut short" : "");
  tell_views("our views", d->t[1]); tell_views("Drive's", drive_t[1]); tell_views("as they were", d->half ? d->half_ours[1] : d->was[1]);
  tell_list("ours", d->t[0]); tell_list("Drive's", drive_t[0]); tell_list("as it was", d->half ? d->half_ours[0] : d->was[0]);
  // (the last one ended after Drive had the lists, before ours were there: ours as they were then is what both come from)
  if (d->half) { was[0] = d->half_ours[0]; was[1] = d->half_ours[1]; }
  for (int round = 0;; round++) {
    LvFoldIn in = {{0}, {0}, {was[0], was[1]}, look, d, d->synced, 0, top_file(&d->files) > top_file(&drive_f) ? top_file(&d->files) : top_file(&drive_f)};
    for (int k = 0; k < LV_LISTS; k++) { in.ours[k] = d->t[k]; in.theirs[k] = drive_t[k]; }
    if (lv_fold(&in, &o) != 0 || round > 3) { CHECK(0, "a sync's fold (%d)", round); return; }
    if (!o.nnum) break;
    for (int k = 0; k < o.nnum; k++) TELL("  %s is now %s", o.num[k].id, o.num[k].nid);
    // (their files first, whichever can go: one may be in another's place)
    int left = 1;
    for (int pass = 0; left && pass < o.nnum + 1; pass++) {
      left = 0;
      for (int k = 0; k < o.nnum; k++) for (char mv[900], *p = (own_move(d, &o.num[k], mv, sizeof mv), mv); *p; p = strchr(p, '\n') + 1) {
        char from[200], to[200];
        sscanf(p, "%199[^\x01]\x01%199[^\n]", from, to);
        const int f = find_file(&d->files, from);
        if (f < 0 || !strcmp(from, to)) continue;
        // (is it still this one's? the one that comes here next has the name after)
        if (find_file(&d->files, to) >= 0) { left = 1; continue; }
        LvCsv c; int g = -1;
        lv_csv_parse(d->t[LV_INDEX], &c);
        for (int r = 1; r < c.nrows; r++) if (!strcmp(c.rows[r][0], o.num[k].id)) g = g_of(&c, r);
        lv_csv_free(&c);
        if (d->files.f[f].g == g) strcpy(d->files.f[f].path, to);
      }
    }
    CHECK(!left, "every file gets its new name");
    CHECK(lv_fold_renumber(d->t, o.num, o.nnum) == 0, "renumbered");
    // (what both had, or it was half way: that's by the old numbers)
    if (d->half) { char *t[LV_LISTS] = {d->half_ours[0], d->half_ours[1]}; lv_fold_renumber(t, o.num, o.nnum); d->half_ours[0] = was[0] = t[0]; d->half_ours[1] = was[1] = t[1]; t_free(t[LV_STATE]); }
    lv_fold_free(&o);
  }
  // the files: what one side has more goes to the other, what one side deleted goes there too, unless the lists still have it
  static char wanted[MOST * 200];
  char *w = wanted;
  *w = 0;
  if (o.text[0]) lv_fold_files(o.text[0], 0, want, &w);
  strcat(w, "\n");
  Files both = {.n = 0};
  for (int k = 0; k < d->files.n; k++) {
    const F f = d->files.f[k];
    const int t = find_file(&drive_f, f.path);
    char key[80];
    if (!strncmp(f.path, "_app/", 5)) sprintf(key, "\n%s\n", f.path); else { const char *n = strchr(f.path, '/') + 1; sprintf(key, "\n%.*s\n", (int)strcspn(n, "_"), n); }
    if (t >= 0 && drive_f.f[t].g != f.g) { if (d->another) beyond = 1; else CHECK(0, "one path, one file (%s: %d here, %d there)", f.path, f.g, drive_f.f[t].g); } // (another app would keep both now, one of them "(from Drive)": not made up here)
    if (t >= 0) { add_file(&both, f.path, f.g); continue; }
    if (find_file(&d->both, f.path) >= 0 && !strstr(w, key)) { if (cut) add_file(&both, f.path, f.g); else del_file(&d->files, k--); continue; } // (deleted there; and here once the lists have gone)
    add_file_id(&drive_f, f.path, f.g, new_id_());
    add_file(&both, f.path, f.g);
  }
  for (int k = 0; k < drive_f.n; k++) {
    const F f = drive_f.f[k];
    if (find_file(&d->files, f.path) >= 0) continue;
    char key[80];
    if (!strncmp(f.path, "_app/", 5)) sprintf(key, "\n%s\n", f.path); else { const char *n = strchr(f.path, '/') + 1; sprintf(key, "\n%.*s\n", (int)strcspn(n, "_"), n); }
    if (find_file(&d->both, f.path) >= 0 && !strstr(w, key)) { if (cut) add_file(&both, f.path, f.g); else del_file(&drive_f, k--); continue; }
    add_file(&d->files, f.path, f.g);
    add_file(&both, f.path, f.g);
  }
  d->both = both;
  d->synced = 1;
  if (cut != 1) { // (1: the files went, the lists didn't)
    for (int k = 0; k < LV_LISTS; k++) if (o.there[k]) there_is(k, t_strdup(o.text[k]), NULL);
    if (cut == 2) { // (Drive has them, this card hasn't)
      if (!d->half) for (int k = 0; k < 2; k++) put_text(&d->half_ours[k], d->t[k] ? t_strdup(d->t[k]) : NULL);
      if (d->half) for (int k = 0; k < 2; k++) put_text(&d->half_ours[k], d->t[k] ? t_strdup(d->t[k]) : NULL);
      d->half = 1;
    } else {
      // the steps for the open vault give the same as the text
      LvTake t;
      CHECK(lv_take_make(&t, d->t[0], o.text[0], d->t[1], o.text[1]) == 0, "steps");
      CHECK(t.nadd == o.added && t.ngone == o.gone, "steps: %d rows to add (%d), %d gone (%d)", t.nadd, o.added, t.ngone, o.gone);
      lv_take_free(&t);
      for (int k = 0; k < LV_LISTS; k++) if (o.here[k]) put_text(&d->t[k], t_strdup(o.text[k]));
      for (int k = 0; k < 2; k++) { put_text(&d->was[k], o.text[k] ? t_strdup(o.text[k]) : NULL); put_text(&d->half_ours[k], NULL); }
      d->half = 0;
    }
  }
  lv_fold_free(&o);
}

// ---------- a sync as this app does it (src/core/lists.c), cut short anywhere ----------
// (left: the step it ends at, 0: none. off: its power's gone then, so nothing's written any more; not off: something failed,
//  and what was done until then is noted still. in_use: the app's open, and used; others: another device syncs meanwhile)
// (closed: from the last look at Drive's lists to the last of ours sent. Two devices in that moment at once: see races)
typedef struct { Dev *d; int left, off, over, in_use, others, sending, packing, closed; Files seen, step, both; char *packed[LV_LISTS]; } Run;
static int cleaned; // (1: now and then what's kept on the card of the lists is gone)
static int races; // (1: another device comes then too)
static Dev *all_of;
static int all_n, within, visits; // (visits: how often another one still comes while this one's at it)
static void any_sync(Dev *d, int cut);
static void moves_mended(Dev *d);
static int ends(Run *r) {
  if (r->over) return 1;
  if (r->left && --r->left == 0) { TELL("  (it ends here)"); return r->over = 1; }
  if (r->in_use && !rnd(7)) use(r->d, 2);
  if (r->others && all_n > 1 && !within && visits > 0 && (!r->closed || races) && !rnd(9)) {
    visits--;
    int k = (int)rnd((unsigned)all_n);
    if (&all_of[k] == r->d) k = (k + 1) % all_n;
    TELL("  (device %d meanwhile)", k);
    within = 1;
    moves_mended(&all_of[k]); // (as the vault's opened: before anyone does anything with it)
    use(&all_of[k], 3);
    any_sync(&all_of[k], 0);
    within = 0;
    TELL("  (and on)");
  }
  return 0;
}
// (Drive's files as this device sees them. Of two with one name: the one it knows, if it still has it here; else one it
//  doesn't know, as its own was taken away here; of two of those the one with the smaller id, as the PC does)
static void listing(Run *r) {
  Files *out = &r->seen;
  out->n = 0;
  for (int k = 0; k < drive_f.n; k++) {
    const F *f = &drive_f.f[k];
    const int b = find_file(&r->both, f->path), here = find_file(&r->d->files, f->path) >= 0;
    int best = 1;
#define WORTH(x) (b >= 0 && r->both.f[b].id == (x)->id ? here ? 3 : 1 : 2)
    for (int j = 0; j < drive_f.n && best; j++) if (j != k && !strcmp(drive_f.f[j].path, f->path)) {
      const int w = WORTH(f), v = WORTH(&drive_f.f[j]);
      best = w > v || (w == v && f->id < drive_f.f[j].id);
    }
#undef WORTH
    if (best) add_file_id(out, f->path, f->g, f->id);
  }
}
static unsigned new_id_(void) { static unsigned last; if (!drive_f.n) last = 0; return (rnd(1 << 20) << 11) + (++last & 2047) + 1; }
static void drop_path(Files *s, const char *p) { const int k = find_file(s, p); if (k >= 0) del_file(s, k); }
static void set_path(Files *s, const char *p, int g, unsigned id) { const int k = find_file(s, p); if (k >= 0) { s->f[k].g = g; s->f[k].id = id; } else add_file_id(s, p, g, id); }
static int r_file(void *u, const char *rel, const char *uid) {
  const Run *r = u;
  const Dev *d = r->d;
  int b = 0;
#define IN(set, bit) if (find_file(set, rel) >= 0 || (uid && find_uid(set, uid) >= 0)) b |= bit
  IN(&d->files, FOLD_HERE); IN(&r->seen, FOLD_THERE); IN(&r->step, FOLD_STEP);
#undef IN
  const int h = find_file(&d->files, rel), t = find_file(&r->seen, rel);
  if (h >= 0 && t >= 0 && d->files.f[h].g != r->seen.f[t].g && find_file(&r->step, rel) < 0) b |= FOLD_OTHER;
  for (int k = 0; uid && k < r->seen.n; k++) {
    const char *n = strchr(r->seen.f[k].path, '/') + 1;
    if (!strncmp(n, uid, strlen(uid)) && n[strlen(uid)] == '_' && find_file(&d->files, r->seen.f[k].path) < 0 && find_file(&r->step, r->seen.f[k].path) < 0) b |= FOLD_OTHER;
  }
  return b;
}
static int r_raise(void *u, long next) {
  Run *r = u;
  if (ends(r)) return -1;
  if (next > next_of(r->d->t[LV_STATE])) put_text(&r->d->t[LV_STATE], lv_fold_with_next(r->d->t[LV_STATE], next));
  return 0;
}
// (a renaming that was cut short: back with those whose items don't have their new numbers. "new id\x01from\x01to\n" each)
static void moves_mended(Dev *d) {
  if (!d->moving) return;
  for (int left = 1, pass = 0; left && pass < 9; pass++) {
    left = 0;
    for (char *p = d->moving; *p; p = strchr(p, '\n') + 1) {
      char id[60], from[200], to[200];
      sscanf(p, "%59[^\x01]\x01%199[^\x01]\x01%199[^\n]", id, from, to);
      strcat(id, ",");
      const int f = find_file(&d->files, to);
      if (f < 0 || find_file(&d->files, from) >= 0 || strstr(d->t[LV_INDEX], id)) continue;
      strcpy(d->files.f[f].path, from);
      left = 1;
    }
  }
  put_text(&d->moving, NULL);
}
static int still_ours(const Dev *d, const char *p) { // (what this file belongs to hasn't been deleted since the plan was made)
  char id[24] = "\nitem-";
  strncat(id, strrchr(p, '/') + 1, 6);
  return d->t[LV_INDEX] && strstr(d->t[LV_INDEX], strcat(id, ",")) != NULL;
}
static int same_kind(const char *a, const char *b) { return !strncmp(a, "_app/", 5) == !strncmp(b, "_app/", 5); }
static void up(Run *r, const char *p) { // (one file to Drive: by its id if it has one there already)
  const int h = find_file(&r->d->files, p);
  if (h < 0) return; // (the app has taken it away or renamed it meanwhile)
  const int g = r->d->files.f[h].g, s = find_file(&r->seen, p);
  // (one of ours that has another name since: it gets that there)
  for (int k = 0; s < 0 && k < r->both.n; k++) {
    const F old = r->both.f[k];
    const int t = find_id(&drive_f, old.id), v = find_id(&r->seen, old.id);
    if (old.g != g || !same_kind(old.path, p) || find_file(&r->d->files, old.path) >= 0 || t < 0 || v < 0 || strcmp(r->seen.f[v].path, old.path)) continue;
    TELL("    (it was %s)", old.path);
    strcpy(drive_f.f[t].path, p);
    del_file(&r->seen, v); del_file(&r->both, k);
    set_path(&r->seen, p, g, old.id); set_path(&r->both, p, g, old.id);
    return;
  }
  unsigned id = s >= 0 ? r->seen.f[s].id : 0;
  int t = find_id(&drive_f, id);
  if (t < 0) { id = new_id_(); add_file_id(&r->d->ids, p, g, id); add_file_id(&drive_f, p, g, id); }
  else { CHECK(drive_f.f[t].g == g, "nothing of another item is overwritten (%s: %d, by %d)", p, drive_f.f[t].g, g); drive_f.f[t].g = g; }
  set_path(&r->seen, p, g, id); set_path(&r->both, p, g, id);
}
static void late(void *u, const char *rel, const char *uid) { // (what our list names, and isn't there yet: saved while the sync was at it)
  Run *r = u;
  char p[80];
  const int h = find_file(&r->d->files, rel) < 0 && uid ? find_uid(&r->d->files, uid) : find_file(&r->d->files, rel); // (another category doesn't move the file)
  if (r->over || h < 0) return;
  strcpy(p, r->d->files.f[h].path);
  if (find_file(&r->seen, p) >= 0) return;
  TELL("  up too: %s", p);
  if (!ends(r)) up(r, p);
}
static int r_ready(void *u, const char *index) { Run *r = u; r->closed = 0; if (ends(r)) return -1; lv_fold_files(index, 0, late, r); return r->over ? -1 : 0; }
static void tell_log(const char *who, const char *log) {
  if (!talk || !log) return;
  LvCsv c;
  lv_csv_parse(log, &c);
  printf("    %s deleted:", who);
  for (int r = 1; r < c.nrows; r++) printf(" %d", atoi(cell(&c, r, 1)));
  printf("\n");
  lv_csv_free(&c);
}
static int r_ours(void *u, char *t[LV_LISTS]) {
  Run *r = u;
  r->closed = 0;
  tell_list("ours now", r->d->t[LV_INDEX]); tell_list("Drive's now", drive_t[LV_INDEX]); tell_log("ours", r->d->t[LV_DELETED]); tell_log("Drive's", drive_t[LV_DELETED]);
  TELL("    the next: ours %ld, Drive's %ld", next_of(r->d->t[LV_STATE]), next_of(drive_t[LV_STATE]));
  if (ends(r)) return -1;
  for (int k = 0; k < LV_LISTS; k++) t[k] = r->d->t[k] ? t_strdup(r->d->t[k]) : NULL;
  return ends(r) ? -1 : 0;
}
static void box_renumber(const Dev *before, char *const t[LV_LISTS], const LvRenum *r, int n, const Dev *after);
static int r_renumber(void *u, const LvRenum *m, int n) {
  Run *r = u;
  Dev *d = r->d;
  if (ends(r)) return -1;
  static Dev before;
  for (int k = 0; k < LV_LISTS; k++) free(before.t[k]); // (not counted with what's made up here)
  before = *d;
  for (int k = 0; k < LV_LISTS; k++) before.t[k] = d->t[k] ? strdup(d->t[k]) : NULL;
  // (those that are as they were)
  static LvRenum now[MOST];
  static char all[MOST * 300];
  int nn = 0;
  long next = next_of(d->t[LV_STATE]);
  *all = 0;
  for (int k = 0; k < n; k++) {
    const char *from = m[k].moves ? m[k].moves : "\x01";
    char p[200];
    if (!strcmp(at(d->t[LV_INDEX], m[k].id, "file"), "(none)")) continue;
    media_of(at(d->t[LV_INDEX], m[k].id, "category"), at(d->t[LV_INDEX], m[k].id, "file"), 0, p, sizeof p);
    if (strncmp(from, p, strlen(p)) || from[strlen(p)] != 1) continue;
    if (!m[k].twin) { if (number_of(m[k].nuid) < next) continue; next = number_of(m[k].nuid) + 1; } // (something was saved under it meanwhile)
    TELL("  %s is now %s", m[k].id, m[k].nid);
    now[nn++] = m[k];
    char mv[900];
    own_move(d, &m[k], mv, sizeof mv);
    for (const char *q = mv; *q; q = strchr(q, '\n') + 1) sprintf(all + strlen(all), "%s\x01%.*s", m[k].nid, (int)(strchr(q, '\n') + 1 - q), q);
  }
  put_text(&d->t[LV_STATE], lv_fold_with_next(d->t[LV_STATE], next)); // (they're taken)
  put_text(&d->moving, t_strdup(all));
  if (r->left && --r->left == 0) return r->over = 1, -1;
  int left = 1;
  for (int pass = 0; left && pass < nn + 1; pass++) {
    left = 0;
    for (char *p = all; *p; p = strchr(p, '\n') + 1) {
      char id[60], from[200], to[200];
      sscanf(p, "%59[^\x01]\x01%199[^\x01]\x01%199[^\n]", id, from, to);
      const int f = find_file(&d->files, from);
      if (f < 0) continue;
      if (find_file(&d->files, to) >= 0) { left = 1; continue; }
      // (is it still this one's? the one that comes here next has the name after)
      LvCsv c; int g = -1;
      lv_csv_parse(d->t[LV_INDEX], &c);
      for (int k = 0; k < nn; k++) if (!strcmp(now[k].nid, id)) for (int q = 1; q < c.nrows; q++) if (!strcmp(c.rows[q][0], now[k].id)) g = g_of(&c, q);
      lv_csv_free(&c);
      if (d->files.f[f].g != g) continue;
      const int b = find_file(&r->both, from), t = b >= 0 ? find_id(&drive_f, r->both.f[b].id) : -1;
      if (t >= 0 && !strcmp(drive_f.f[t].path, from) && drive_f.f[t].g == g && r->both.f[b].g == g) {
        TELL("    (in Drive too: %s)", from);
        strcpy(drive_f.f[t].path, to);
        const unsigned i = r->both.f[b].id;
        if (find_id(&r->seen, i) >= 0) del_file(&r->seen, find_id(&r->seen, i));
        set_path(&r->seen, to, g, i); set_path(&r->both, to, g, i);
        if (r->left && --r->left == 0) return r->over = 1, -1;
      }
      strcpy(d->files.f[f].path, to);
      drop_path(&r->both, from);
      if (r->left && --r->left == 0) return r->over = 1, -1;
    }
  }
  CHECK(!left, "every file gets its new name");
  char *t[LV_LISTS];
  for (int k = 0; k < LV_LISTS; k++) t[k] = d->t[k] ? t_strdup(d->t[k]) : NULL;
  CHECK(lv_fold_renumber(t, now, nn) == 0, "renumbered");
  static const int ORDER[LV_LISTS] = {LV_EDITS, LV_INDEX, LV_VIEWS, LV_STATE, LV_DELETED};
  for (int k = 0; k < LV_LISTS; k++) {
    if (r->left && --r->left == 0) r->over = 1;
    if (r->over) t_free(t[ORDER[k]]); else put_text(&d->t[ORDER[k]], t[ORDER[k]]);
  }
  if (r->over) return -1;
  put_text(&d->moving, NULL);
  if (!within) box_renumber(&before, before.t, m, n, d);
  return 0;
}
static int says_the_same(int k, const char *a, const char *b) { // (whatever the order)
  LvFoldIn in = {.ours = {0}, .synced = 1};
  LvFolded o;
  in.ours[k] = a; in.theirs[k] = b;
  const int r = lv_fold(&in, &o) == 0 && !o.nnum && !o.here[k] && !o.there[k];
  lv_fold_free(&o);
  return r;
}
// (the app's rows changed as it does it itself: by the ids, each detail only if it's still what it was)
static char *index_with(const char *cur, const LvTake *t) {
  LvCsv c;
  lv_csv_parse(cur ? cur : IH, &c);
  char ***rows = malloc((size_t)(c.nrows + t->nadd + 1) * sizeof *rows), *vals = NULL;
  int *nc = malloc((size_t)(c.nrows + t->nadd + 1) * sizeof *nc), n = 0;
  for (int r = 0; r < c.nrows; r++) {
    int gone = 0;
    for (int k = 0; k < t->ngone; k++) gone |= !strcmp(t->gone[k], c.rows[r][0]);
    if (gone) continue;
    for (int k = 0; r && k < t->ncell; k++) if (!strcmp(t->cell[k].id, c.rows[r][0])) {
      const int col = col_of(c.rows[0], c.ncells[0], t->cell[k].col);
      if (col >= 0 && !strcmp(cell(&c, r, col), t->cell[k].was)) c.rows[r][col] = (char *)t->cell[k].now;
    }
    rows[n] = c.rows[r]; nc[n++] = c.ncells[r];
  }
  for (int k = 0; k < t->nadd; k++) { rows[n] = t->to.rows[t->add[k]]; nc[n++] = t->to.ncells[t->add[k]]; } // (one heading in all of this: the test's)
  char *s = lv_csv_text(rows, nc, n);
  lv_csv_free(&c); free(rows); free(nc); free(vals);
  return s;
}
static char *views_with(const char *cur, const LvTake *t, const char *index) {
  LvCsv c;
  char *s = t_strdup(cur ? cur : VH);
  for (int k = 0; k < t->nuncount; k++) { // (a deleted one's go with it)
    lv_csv_parse(s, &c);
    int w = 0;
    for (int r = 0; r < c.nrows; r++) if (!r || strcmp(c.rows[r][0], t->uncount[k])) { c.rows[w] = c.rows[r]; c.ncells[w++] = c.ncells[r]; }
    put_text(&s, lv_csv_text(c.rows, c.ncells, w));
    lv_csv_free(&c);
  }
  for (int k = 0; k < t->ncount; k++) {
    const LvTakeCount *m = &t->count[k];
    char id[60];
    sprintf(id, "%s,", m->id);
    if (!index || !strstr(index, id)) continue; // (deleted meanwhile)
    lv_csv_parse(s, &c);
    int q = -1;
    for (int r = 1; r < c.nrows; r++) if (!strcmp(c.rows[r][0], m->id)) q = r;
    if (q < 0) { char line[200]; sprintf(line, "%s,%s,%lld,%s,0,,\r\n", m->id, m->uid, m->views, m->last); append(&s, VH, line); }
    else {
      char n[24];
      const long long v = atoll(c.rows[q][2]) + m->views;
      sprintf(n, "%lld", v < 0 ? 0 : v);
      c.rows[q][2] = n;
      if (strcmp(m->last, c.rows[q][3]) > 0) c.rows[q][3] = (char *)m->last;
      put_text(&s, lv_csv_text(c.rows, c.ncells, c.nrows));
    }
    lv_csv_free(&c);
  }
  return s;
}
static void put_log(Dev *d, int k, const char *ours, char *merged) { // (and what was added to ours since)
  const char *cur = d->t[k], *more = cur ? cur : "";
  if (ours) { CHECK(cur && !strncmp(cur, ours, strlen(ours)), "a log only grows"); more = cur + strlen(ours); }
  else if (cur) more = strchr(cur, '\n') + 1;
  char *s = t_malloc(strlen(merged) + strlen(more) + 1);
  strcat(strcpy(s, merged), more);
  t_free(merged);
  put_text(&d->t[k], s);
}
// ---- the same by the app's own code (src/core/lists_card.c), on a real folder, with the vault closed or open in an app ----
static char box[200]; // (the folder. Empty: not wanted)
static long boxed;
static void box_empty(const char *dir, int depth) {
  DIR *d = opendir(dir);
  for (struct dirent *e; d && (e = readdir(d));) {
    char p[700];
    if (e->d_name[0] == '.' && (!e->d_name[1] || e->d_name[1] == '.')) continue;
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    if (remove(p) != 0) box_empty(p, depth + 1);
  }
  if (d) closedir(d);
  if (depth) remove(dir);
}
static void box_put(const char *rel, const char *text) {
  char p[700];
  snprintf(p, sizeof p, "%s/%s", box, rel);
  for (char *s = p + strlen(box) + 1; (s = strchr(s, '/')); *s++ = '/') { *s = 0; mkdir(p, 0777); }
  FILE *f = fopen(p, "wb");
  if (f) { fputs(text, f); fclose(f); }
}
static char *box_get(const char *rel) { char p[700]; snprintf(p, sizeof p, "%s/%s", box, rel); return (char *)lv_read_all(p, NULL, NULL); }
static void box_is(const Dev *d, char *const t[LV_LISTS]) {
  box_empty(box, 0);
  char g[16];
  for (int k = 0; k < d->files.n; k++) { sprintf(g, "%d", d->files.f[k].g); box_put(d->files.f[k].path, g); }
  for (int k = 0; k < LV_LISTS; k++) if (t[k]) box_put(LV_LIST[k], t[k]);
}
typedef struct { LvVault v; int open, busy; char edited[40]; int saved; } App; // (busy: something's done in it meanwhile)
static int app_hold(void *u, int on) { (void)on; return ((App *)u)->open; }
static int app_flush(void *u) {
  App *a = u;
  if (!a->open) return 0;
  int r = lv_vault_flush_logs(&a->v) | lv_vault_save_index(&a->v);
  if (a->v.views_dirty) r |= lv_vault_save_views(&a->v);
  if (!r) a->v.views_dirty = 0;
  return r;
}
static int app_step(void *u, int (*f)(void *a, LvVault *v), void *x) {
  App *a = u;
  if (!a->open) return 1;
  while (!f(x, &a->v)) {
    if (!a->busy || rnd(4) || !a->v.n) continue;
    const LvItem *it = &a->v.items[rnd((unsigned)a->v.n)];
    if (!a->edited[0]) { snprintf(a->edited, sizeof a->edited, "%s", it->id); lv_item_set(&a->v, (int)(it - a->v.items), "original_name", "Meanwhile"); }
    else if (!a->saved && a->v.nhead == 21) {
      char id[40], *row[21]; for (int k = 0; k < 21; k++) row[k] = (char *)"";
      sprintf(id, "item-%06ld", a->v.top + 500); row[0] = id; row[1] = id + 5; row[2] = (char *)"later.jpg"; row[4] = (char *)"Other"; row[5] = (char *)"image"; row[20] = (char *)"/9999";
      a->saved = lv_sync_item(&a->v, a->v.head, 21, row, 21, NULL, 0) >= 0;
    }
  }
  return 0;
}
static int app_room(void *u, int n) { (void)u; (void)n; return 1; }
static void app_news(void *u, int what, int i, const char *was) {
  const App *a = u;
  CHECK(what >= LV_GREW && what <= LV_CHANGED && i >= -1 && i < a->v.n && (what == LV_NUMBERED) == (was != NULL), "what the app's told (%d, %d)", what, i);
}
static const char *box_where(void *u, const char *rel, const char *uid, long long *bytes) {
  const Dev *d = u;
  int f = find_file(&d->files, rel);
  if (f < 0) f = find_uid(&d->files, uid);
  if (f >= 0 && bytes) *bytes = d->files.f[f].g + 7;
  return f >= 0 ? d->files.f[f].path : NULL;
}
static const char *said(const char *s) { return s ? s : "(none)"; }
// (the vault in memory is what it'd be if it were read from the card now)
static void same_vault(const LvVault *a) {
  LvVault b;
  const char *why;
  lv_vault_init(&b, box);
  CHECK(lv_vault_load(&b, &why) == 0, "the vault opens");
  CHECK(a->n == b.n && a->ncats >= b.ncats && a->top >= b.top, "as many items (%d, read anew %d)", a->n, b.n);
  LvIds ids = {0};
  for (int i = 0; i < a->n; i++) {
    const LvItem *x = &a->items[i];
    const int j = lv_ids_find(&ids, &b, x->id);
    CHECK(j >= 0, "%s is on the card too", x->id);
    if (j < 0) continue;
    const LvItem *y = &b.items[j];
    const char *const f[14][2] = {{x->uid, y->uid}, {x->file, y->file}, {x->name, y->name}, {x->category, y->category}, {x->kind, y->kind}, {x->added, y->added}, {x->preview_id, y->preview_id},
                                  {x->thumb, y->thumb}, {x->collection, y->collection}, {x->tags, y->tags}, {x->source, y->source}, {said(x->path), said(y->path)}, {a->cats[a->hot[i].cat], b.cats[b.hot[j].cat]}, {x->id, y->id}};
    for (int k = 0; k < 14; k++) CHECK(!strcmp(f[k][0], f[k][1]), "%s: field %d is \"%s\", read anew \"%s\"", x->id, k, f[k][0], f[k][1]);
    LvHot h = a->hot[i], g = b.hot[j];
    h.view = g.view = 0; h.cat = g.cat = 0; h.news = g.news = 0; h.found = g.found = 0; h.left = g.left = 0;
    CHECK(h.added == g.added && h.src == g.src && h.shape == g.shape && h.kind == g.kind && h.quality == g.quality && h.nsfw == g.nsfw && h.page == g.page, "%s: what's kept of it apart", x->id);
    CHECK(x->nsfw == y->nsfw && x->quality == y->quality && x->width == y->width && x->height == y->height && x->duration == y->duration && x->cover == y->cover, "%s: its numbers", x->id);
    CHECK(x->view == a->hot[i].view && (x->view < 0 || !strcmp(a->views[x->view].id, x->id)), "%s has its own counts", x->id);
    CHECK(lv_views_of(a, x) == lv_views_of(&b, y) && lv_likes_of(a, x) == lv_likes_of(&b, y), "%s: %lld views, read anew %lld", x->id, lv_views_of(a, x), lv_views_of(&b, y));
  }
  for (int c = 0; c < a->ncats; c++) { int n = 0; for (int i = 0; i < a->n; i++) n += a->hot[i].cat == c; CHECK(n == a->cat_counts[c], "%s: %d items, counted %d", a->cats[c], n, a->cat_counts[c]); }
  lv_ids_free(&ids);
  lv_vault_free(&b);
}
static int says_the_same(int k, const char *a, const char *b);
static int box_open(App *a, int how) { // (how: 0 closed, 1 open, 2 open and used)
  const char *why = NULL;
  memset(a, 0, sizeof *a);
  lv_vault_init(&a->v, box);
  a->busy = how == 2;
  return a->open = how && lv_vault_load(&a->v, &why) == 0;
}
static void box_over(App *a, const Dev *d, char *const want[LV_LISTS], const char *what) {
  if (a->open) CHECK(app_flush(a) == 0, "written");
  char *got[LV_LISTS];
  for (int k = 0; k < LV_LISTS; k++) got[k] = box_get(LV_LIST[k]);
  if (!a->edited[0] && !a->saved)
    for (int k = 0; k < LV_LISTS; k++) CHECK(k == LV_STATE ? next_of(got[k]) >= next_of(want[k]) : says_the_same(k, want[k], got[k]), "%s: %s by the app's own code%s: %s\n%s", what, LV_LIST[k], a->open ? ", open" : "", said(got[k]), said(want[k]));
  if (a->open) same_vault(&a->v);
  if (a->edited[0] && got[LV_INDEX]) { // (what was done meanwhile is there still, unless it was deleted)
    char id[48];
    sprintf(id, "%s,", a->edited);
    CHECK(!strstr(got[LV_INDEX], id) || !strcmp(at(got[LV_INDEX], a->edited, "original_name"), "Meanwhile"), "%s: an edit meanwhile stays (%s)", what, a->edited);
    CHECK(!strstr(got[LV_INDEX], id) || (got[LV_EDITS] && strstr(got[LV_EDITS], "Meanwhile")), "%s: and it's in the log", what);
  }
  if (a->saved) CHECK(got[LV_INDEX] && strstr(got[LV_INDEX], "later.jpg"), "%s: one saved meanwhile stays", what);
  for (int k = 0; k < d->files.n; k++) { // (each file's where the made-up device has it, and whose it was)
    char *g = box_get(d->files.f[k].path);
    CHECK(g && atoi(g) == d->files.f[k].g, "%s: %s is %s, not %d", what, d->files.f[k].path, said(g), d->files.f[k].g);
    t_free(g);
  }
  for (int k = 0; k < LV_LISTS; k++) t_free(got[k]);
  if (a->open) lv_vault_free(&a->v);
  boxed++;
}
static void box_take(const Dev *before, char *const ours[LV_LISTS], const LvFolded *to, char *const want[LV_LISTS]) {
  if (!box[0]) return;
  const long live0 = live; // (some of it's asked for elsewhere: the memory checker looks after that)
  box_is(before, ours);
  App a;
  box_open(&a, boxed % 3);
  const LvHost h = {&a, app_hold, app_flush, app_step, app_room, app_news};
  LvCard c = {.host = &h};
  strcpy(c.root, box);
  CHECK(lv_card_take(&c, ours, to, box_where, (void *)before) == 0, "taken in by the app's own code");
  box_over(&a, before, want, "taken");
  live = live0;
}
static void box_renumber(const Dev *before, char *const t[LV_LISTS], const LvRenum *r, int n, const Dev *after) {
  if (!box[0]) return;
  const long live0 = live;
  box_is(before, t);
  App a;
  box_open(&a, boxed % 3 == 1 ? 1 : 0);
  const LvHost h = {&a, app_hold, app_flush, app_step, app_room, app_news};
  LvCard c = {.host = &h};
  strcpy(c.root, box);
  CHECK(lv_card_renumber(&c, r, n, box_where, NULL, (void *)before) == 0, "new numbers by the app's own code");
  char *left = box_get(NUMBERS);
  CHECK(!left, "nothing's left to be done");
  t_free(left);
  box_over(&a, after, after->t, "renumbered");
  live = live0;
}
// (what's on the card as the app's opened again: every item has its own file, whatever was cut short)
static void box_whole(const char *what, int k, int items) {
  LvVault v;
  const char *why;
  CHECK(lv_card_mend(box, NULL) == 0, "%s %d: mended", what, k);
  lv_vault_init(&v, box);
  CHECK(lv_vault_load(&v, &why) == 0 && v.n >= items, "%s %d: it opens (%d items)", what, k, v.n);
  for (int i = 0; i < v.n; i++) {
    const LvItem *it = &v.items[i];
    char *g = it->path ? (char *)lv_read_all(it->path, NULL, NULL) : NULL;
    CHECK((!g && !strcmp(it->tags, "theirs")) || (g && atoi(g) == atoi(it->source + 1)), "%s %d: %s has its own file (%s, %s: %s)", what, k, it->id, it->file, said(it->path), said(g));
    t_free(g);
  }
  lv_vault_free(&v);
}
// New numbers and what's new from Drive, broken off at every change of the card and every bit of memory
static void box_breaks(void) {
  if (!box[0]) return;
  static char a[6000], b[6000], r[8][500];
  static Dev d;
  memset(&d, 0, sizeof d);
  const char *cats[5] = {"Photos", "Clips", "Photos", "Photos", "Clips"};
  strcpy(a, IH); strcpy(b, IH);
  for (int k = 0; k < 5; k++) { // (five of ours, numbers 1 to 5; three of theirs with 1 to 3)
    row(r[0], k + 1, "ours", cats[k], 1, "2026-12-01", "ours");
    char *s = strstr(r[0], "\r\n"); sprintf(s, "\r\n");
    strcat(a, r[0]);
    if (k < 3) { row(r[0], k + 1, "theirs", cats[k], 2, "2026-12-02", "theirs"); strcat(b, r[0]); }
  }
  LvCsv c;
  lv_csv_parse(a, &c);
  for (int k = 1; k <= 5; k++) { char *g = malloc(8); sprintf(g, "/%d", k); c.rows[k][20] = g; }
  char *ours[LV_LISTS] = {0}, *theirs[LV_LISTS] = {0};
  ours[LV_INDEX] = lv_csv_text(c.rows, c.ncells, c.nrows);
  for (int k = 1; k <= 5; k++) {
    char p[200];
    sprintf(p, "%s/%s", k == 2 ? "Elsewhere" : c.rows[k][4], c.rows[k][2]); // (one's in another folder than its category's)
    add_file(&d.files, p, k);
    free(c.rows[k][20]);
  }
  lv_csv_free(&c);
  theirs[LV_INDEX] = t_strdup(b);
  ours[LV_STATE] = t_strdup("{\"nextUid\":6}"); theirs[LV_STATE] = t_strdup("{\"nextUid\":4}");
  ours[LV_VIEWS] = t_strdup(VH "item-000001,000001,3,2026-12-03T00:00:00.000Z,0,,\r\n"); theirs[LV_VIEWS] = t_strdup(VH "item-000001,000001,2,2026-12-02T00:00:00.000Z,0,,\r\n");
  ours[LV_EDITS] = t_strdup(EH "item-000001,tags,ours,2026-12-03T00:00:00.000Z\r\n"); theirs[LV_DELETED] = t_strdup(DH "item-000044,000044,2026-12-02T00:00:00.000Z\r\n");
  int both = FOLD_HERE | FOLD_THERE;
  LvFoldIn in = {.synced = 1, .file = all_known, .u = &both, .top = 5};
  for (int k = 0; k < LV_LISTS; k++) { in.ours[k] = ours[k]; in.theirs[k] = theirs[k]; }
  LvFolded f, g;
  CHECK(lv_fold(&in, &f) == 0 && f.nnum == 3, "three get new numbers (%d)", f.nnum);
  int points = 0;
  for (int how = 0; how < 6; how++) { // (the vault closed, open; a change of the card fails, all from there on do, there's no memory)
    const int open = how & 1;
    for (int k = 1; k < 4000; k++) {
      App app;
      box_is(&d, ours);
      box_open(&app, open);
      const LvHost h = {&app, app_hold, app_flush, app_step, app_room, app_news};
      LvCard card = {.host = &h};
      strcpy(card.root, box);
      card_n = 0; asked = 0;
      if (how < 4) { card_at = k; card_off = how >= 2; } else fail_at = k;
      const int q = lv_card_renumber(&card, f.num, f.nnum, box_where, NULL, &d);
      const int over = how < 4 ? card_n < card_at : asked < fail_at;
      fail_at = 0;
      if (!card_off) card_at = 0;
      if (app.open) { if (!card_off) CHECK(app_flush(&app) == 0, "written"); if (!card_off && (q == 0 || how < 4)) same_vault(&app.v); lv_vault_free(&app.v); }
      card_at = 0;
      CHECK(q == 0 || !over, "%d, %d: done", how, k);
      box_whole("new numbers", how * 10000 + k, 5);
      points++;
      if (over) break;
    }
  }
  // (then theirs come: from there on, with those numbers)
  for (int k = 0; k < LV_LISTS; k++) in.ours[k] = ours[k];
  char *now[LV_LISTS];
  for (int k = 0; k < LV_LISTS; k++) now[k] = ours[k] ? t_strdup(ours[k]) : NULL;
  CHECK(lv_fold_renumber(now, f.num, f.nnum) == 0, "renumbered");
  Dev e = d;
  for (int k = 0; k < f.nnum; k++) { char mv[900], from[200], to[200]; own_move(&d, &f.num[k], mv, sizeof mv); sscanf(mv, "%199[^\x01]\x01%199[^\n]", from, to); strcpy(e.files.f[find_file(&d.files, from)].path, to); }
  for (int k = 0; k < LV_LISTS; k++) in.ours[k] = now[k];
  CHECK(lv_fold(&in, &g) == 0 && !g.nnum && g.added == 3, "three come (%d)", g.added);
  for (int how = 0; how < 6; how++) {
    const int open = how & 1;
    for (int k = 1; k < 4000; k++) {
      App app;
      box_is(&e, now);
      box_open(&app, open);
      const LvHost h = {&app, app_hold, app_flush, app_step, app_room, app_news};
      LvCard card = {.host = &h};
      strcpy(card.root, box);
      card_n = 0; asked = 0;
      if (how < 4) { card_at = k; card_off = how >= 2; } else fail_at = k;
      const int q = lv_card_take(&card, now, &g, box_where, &e);
      const int over = how < 4 ? card_n < card_at : asked < fail_at;
      fail_at = 0;
      if (!card_off) card_at = 0;
      if (app.open) { if (!card_off) { CHECK(app_flush(&app) == 0, "written"); same_vault(&app.v); } lv_vault_free(&app.v); }
      card_at = 0;
      CHECK(q == 0 || !over, "%d, %d: done", how, k);
      box_whole("taken", how * 10000 + k, 5);
      points++;
      if (over) break;
    }
  }
  CHECK(points > 100, "broken off %d times", points);
  lv_fold_free(&f); lv_fold_free(&g);
  for (int k = 0; k < LV_LISTS; k++) { t_free(ours[k]); t_free(theirs[k]); t_free(now[k]); }
}
static int r_take(void *u, char *const ours[LV_LISTS], const LvFolded *to) {
  Run *r = u;
  Dev *d = r->d;
  if (ends(r)) return -1;
  LvTake t;
  char *s = NULL;
  const int as_it_was = d->t[LV_INDEX] && ours[LV_INDEX] && !strcmp(d->t[LV_INDEX], ours[LV_INDEX]);
  int all_as_was = !within;
  for (int k = 0; k < LV_LISTS; k++) all_as_was &= d->t[k] && ours[k] ? !strcmp(d->t[k], ours[k]) : !d->t[k] && !ours[k];
#define CUT if (r->over || (r->left && --r->left == 0)) { r->over = 1; lv_take_free(&t); return -1; }
  CHECK(lv_take_make(&t, ours[LV_INDEX], to->text[LV_INDEX], ours[LV_VIEWS], to->text[LV_VIEWS]) == 0, "steps");
  CHECK(t.nadd == to->added && t.ngone == to->gone, "steps: %d rows to add (%d), %d gone (%d)", t.nadd, to->added, t.ngone, to->gone);
  // (a log of ours says something about one that comes now: that goes first)
  if (to->here[LV_DELETED] && ours[LV_DELETED]) CHECK(lv_fold_undeleted(ours[LV_DELETED], to->text[LV_DELETED], &s) == 0, "the log");
  char *const log0 = s ? t_strdup(s) : NULL;
  if (s) put_log(d, LV_DELETED, ours[LV_DELETED], s);
  if (r->left && --r->left == 0) { r->over = 1; t_free(log0); lv_take_free(&t); return -1; }
  if (to->here[LV_INDEX]) {
    put_text(&d->t[LV_INDEX], index_with(d->t[LV_INDEX], &t));
    if (as_it_was) CHECK(says_the_same(LV_INDEX, d->t[LV_INDEX], to->text[LV_INDEX]), "the steps give what the merge gave: %s\n%s", d->t[LV_INDEX], to->text[LV_INDEX]);
  }
  if (r->left && --r->left == 0) r->over = 1;
  if (!r->over && to->here[LV_DELETED]) put_log(d, LV_DELETED, s ? log0 : ours[LV_DELETED], t_strdup(to->text[LV_DELETED]));
  t_free(log0);
  CUT
  if (to->here[LV_EDITS]) put_log(d, LV_EDITS, ours[LV_EDITS], t_strdup(to->text[LV_EDITS]));
  CUT
  if (to->here[LV_VIEWS]) put_text(&d->t[LV_VIEWS], views_with(d->t[LV_VIEWS], &t, d->t[LV_INDEX]));
  CUT
  if (to->here[LV_STATE] && next_of(to->text[LV_STATE]) > next_of(d->t[LV_STATE])) put_text(&d->t[LV_STATE], lv_fold_with_next(d->t[LV_STATE] ? d->t[LV_STATE] : to->text[LV_STATE], next_of(to->text[LV_STATE])));
  CUT
#undef CUT
  lv_take_free(&t);
  if (all_as_was) box_take(d, ours, to, d->t);
  return ends(r) ? -1 : 0;
}
static int r_theirs(void *u, char md5[LV_LISTS][33]) {
  Run *r = u;
  if (!r->packing) r->closed = 0;
  if (ends(r)) return -1;
  r->closed = r->packing; r->packing = 0;
  listing(r);
  for (int k = 0; k < LV_LISTS; k++) strcpy(md5[k], drive_t[k] ? drive_m[k] : "");
  return 0;
}
static int r_fetch(void *u, int k, const char *md5, char **t) {
  if (ends(u)) return -1;
  if (!drive_t[k] || strcmp(drive_m[k], md5)) return 1;
  *t = t_strdup(drive_t[k]);
  return 0;
}
static int r_pack(void *u, int k, const char *t, char md5[33]) {
  Run *r = u;
  if (ends(r)) return -1;
  r->packing = 1;
  put_text(&r->packed[k], t_strdup(t));
  sprintf(md5, "%016llx%08x", (unsigned long long)lv_hash64(t), ++packs);
  return 0;
}
static int r_send(void *u, int k, const char *md5) {
  Run *r = u;
  if (ends(r)) return -1;
  there_is(k, t_strdup(r->packed[k]), md5);
  TELL("  sent: %s", LV_LIST[k]);
  return ends(r) ? -1 : 0; // (it's there, and we never got to know)
}
static char *r_note(void *u) { Run *r = u; return r->d->note ? t_strdup(r->d->note) : NULL; }
static int r_note_is(void *u, const char *t) { Run *r = u; if (ends(r)) return -1; put_text(&r->d->note, t_strdup(t)); return ends(r) ? -1 : 0; }
static char *r_kept(void *u, int k, const char *md5) {
  Run *r = u;
  for (int j = 0; j < 6; j++) if (r->d->kept[k][j].t && !strcmp(r->d->kept[k][j].md5, md5)) {
    if (!cleaned || rnd(40)) return t_strdup(r->d->kept[k][j].t);
    TELL("  (what both had of %s is gone from the card)", LV_LIST[k]);
    return NULL;
  }
  return NULL;
}
static int r_keep(void *u, int k, const char *md5, const char *t) {
  Run *r = u;
  if (ends(r)) return -1;
  int j = 0;
  while (j < 6 && r->d->kept[k][j].t && strcmp(r->d->kept[k][j].md5, md5)) j++;
  if (j == 6) { j = (int)rnd(6); } // (as if the card was full of them)
  put_text(&r->d->kept[k][j].t, t_strdup(t));
  strcpy(r->d->kept[k][j].md5, md5);
  return 0;
}
static void r_sweep(void *u, int k, const char *md5) { Run *r = u; for (int j = 0; j < 6 && !r->over; j++) if (r->d->kept[k][j].t && strcmp(r->d->kept[k][j].md5, md5)) put_text(&r->d->kept[k][j].t, NULL); }
static int on_either(void *u, const char *rel) { const Run *r = u; return find_file(&r->d->files, rel) >= 0 || find_file(&r->seen, rel) >= 0; }
static void sync2(Dev *d, int cut) { // (cut: the step it ends at; 0: none)
  static Run runs[2];
  Run *r = &runs[within];
  memset(r, 0, sizeof *r);
  if (!within) visits = 1 + (int)rnd(2);
  r->d = d; r->left = cut; r->off = (int)rnd(2); r->in_use = all_n && rnd(3); r->others = all_n && !rnd(3);
  TELL("sync of device %d, cut %d%s%s%s", d->nr, cut, cut && r->off ? " off" : "", r->in_use ? ", in use" : "", r->others ? ", others too" : "");
  tell_views("our views", d->t[1]); tell_views("Drive's", drive_t[1]);
  tell_list("ours", d->t[0]); tell_list("Drive's", drive_t[0]);
  moves_mended(d);
  r->step = r->both = d->both;
  for (int k = 0; k < d->ids.n; k++) { // (what got there by a sync that ended before the lists did: no list has it yet)
    const int t = find_id(&drive_f, d->ids.f[k].id);
    if (t < 0 || find_id(&r->both, d->ids.f[k].id) >= 0 || find_file(&r->both, drive_f.f[t].path) >= 0) continue;
    TELL("  (ours, from before: %s)", drive_f.f[t].path);
    add_file_id(&r->both, drive_f.f[t].path, drive_f.f[t].g, drive_f.f[t].id);
  }
  listing(r);
  LvListsDo o = {.u = r, .file = r_file, .synced = d->synced, .top = top_file(&d->files) > top_file(&drive_f) ? top_file(&d->files) : top_file(&drive_f), .raise = r_raise, .ours = r_ours,
                 .renumber = r_renumber, .take = r_take, .ready = r_ready, .theirs = r_theirs, .fetch = r_fetch, .pack = r_pack, .send = r_send, .note = r_note, .note_is = r_note_is, .kept = r_kept, .keep = r_keep, .sweep = r_sweep};
  LvListsDid did;
  int q = lv_lists_sync(&o, 0, &did);
  CHECK(q == 0 || r->over || ((r->others || r->in_use) && q == LISTS_BUSY), "Drive's lists come in (%d)", q);
  static struct { char p[64]; int act; } plan[2][MOST * 4];
  int n = 0;
  r->closed = 0;
  if (q == 0) {
    listing(r); // (some of ours may have other names now)
    LvSaid *s = lv_said(did.index, did.gone, 0, on_either, r);
    const Files *const all[3] = {&d->files, &r->seen, &r->both};
    for (int w = 0; w < 3; w++) for (int k = 0; k < all[w]->n; k++) {
      const char *p = all[w]->f[k].path;
      if ((w > 0 && find_file(all[0], p) >= 0) || (w > 1 && find_file(all[1], p) >= 0)) continue;
      const int h = find_file(&d->files, p), t = find_file(&r->seen, p), b = find_file(&r->both, p);
      const int nh = h >= 0 && b >= 0 && d->files.f[h].g != r->both.f[b].g, nt = t >= 0 && b >= 0 && r->seen.f[t].g != r->both.f[b].g;
      strcpy(plan[within][n].p, p);
      plan[within][n++].act = lv_file_act(h >= 0, t >= 0, b >= 0, nh, nt, lv_said_of(s, p));
    }
    lv_said_free(s);
    for (int k = 0; k < n; k++) {
      const char *p = plan[within][k].p;
      const int act = plan[within][k].act;
      if (act == FILE_FINE || act == FILE_LEFT || act == FILE_GONE_HERE || act == FILE_AWAY) continue;
      if (ends(r)) break;
      const int h = find_file(&d->files, p), s0 = find_file(&r->seen, p);
      int t = s0 >= 0 ? find_id(&drive_f, r->seen.f[s0].id) : -1;
      TELL("  %s: %s", act == FILE_UP ? "up" : act == FILE_DOWN ? "down" : act == FILE_GONE_THERE ? "gone there" : "two", p);
      if (act == FILE_UP) up(r, p);
      else if (act == FILE_DOWN) {
        const int mine = find_file(&r->both, p), m = mine >= 0 ? find_id(&drive_f, r->both.f[mine].id) : -1;
        if (t < 0 || !still_ours(d, p)) continue; // (gone meanwhile, there or here)
        if (m >= 0 && m != t && h < 0) { // (the one there that was ours: it was taken away here)
          TELL("    (another one than ours was, which goes)");
          const unsigned it = drive_f.f[t].id;
          del_file(&drive_f, m); del_file(&r->both, mine);
          if (ends(r)) break;
          if ((t = find_id(&drive_f, it)) < 0) continue;
        }
        // (one of those here that got another name there: it gets that here)
        const int b = find_id(&r->both, drive_f.f[t].id), o = b >= 0 && strcmp(r->both.f[b].path, p) ? find_file(&d->files, r->both.f[b].path) : -1;
        if (o >= 0 && h < 0 && d->files.f[o].g == drive_f.f[t].g && find_file(&r->seen, r->both.f[b].path) < 0) {
          TELL("    (it was %s)", d->files.f[o].path);
          strcpy(d->files.f[o].path, p);
          del_file(&r->both, b);
        } else set_path(&d->files, p, drive_f.f[t].g, 0);
        set_path(&r->both, p, drive_f.f[t].g, drive_f.f[t].id);
      }
      else if (act == FILE_GONE_THERE) { if (h >= 0) del_file(&d->files, h); drop_path(&r->both, p); }
      else if (h >= 0 && t >= 0 && d->files.f[h].g == drive_f.f[t].g) set_path(&r->both, p, d->files.f[h].g, drive_f.f[t].id);
      else TELL("    (another one's: left for the lists to settle)");
    }
    lv_lists_over(&did);
  }
  if (q == 0 && !r->over) {
    r->sending = 1;
    q = lv_lists_sync(&o, 1, &did);
    r->closed = 0;
    CHECK(q == 0 || r->over || ((r->others || r->in_use) && q == LISTS_BUSY), "ours go up (%d)", q);
    if (q == 0) {
      LvSaid *s = lv_said(did.index, did.gone, 0, on_either, r);
      for (int k = 0; k < n; k++) {
        const char *p = plan[within][k].p;
        if ((plan[within][k].act != FILE_GONE_HERE && plan[within][k].act != FILE_AWAY) || (lv_said_of(s, p) & FILE_WANTED)) continue;
        if (ends(r)) break;
        TELL("  gone here: %s", p);
        const int h = find_file(&d->files, p), s0 = find_file(&r->seen, p), t = s0 >= 0 ? find_id(&drive_f, r->seen.f[s0].id) : -1;
        if (plan[within][k].act == FILE_GONE_HERE && h >= 0) continue; // (it's here again)
        if (h >= 0) del_file(&d->files, h);
        if (t >= 0 && !strcmp(drive_f.f[t].path, p)) del_file(&drive_f, t);
        drop_path(&r->both, p); drop_path(&r->seen, p);
      }
      lv_said_free(s);
    }
    lv_lists_over(&did);
  }
  if (!r->over || !r->off) { d->both = r->both; d->synced = 1; }
  if (!r->over && q == 0) d->ids.n = 0;
  else for (int k = 0; k < d->ids.n; k++) { const int b = find_id(&d->both, d->ids.f[k].id); if (b >= 0) del_file(&d->both, b); } // (they're noted by their ids alone until the lists have them)
  for (int k = 0; k < LV_LISTS; k++) t_free(r->packed[k]);
}
static void any_sync(Dev *d, int cut) { if (d->another) sync_(d, cut ? 1 + cut % 2 : 0); else sync2(d, cut); }

static const char *const MODES[8] = {"-", "r", "2", "r2", "-", "a", "r", "ra2"};
static int on_either_(void *u, const char *rel) { return find_file(&((const Dev *)u)->files, rel) >= 0 || find_file(&drive_f, rel) >= 0; }
static void days(int n, int devs, int cuts, unsigned sd) {
  static Dev d[4];
  memset(d, 0, sizeof d);
  memset(drive_t, 0, sizeof drive_t);
  memset(over, 0, sizeof over);
  drive_f.n = 0; gs = edits = 0; now_ = 0; seed = sd; packs = 0;
  all_of = d; all_n = devs; within = 0; cleaned = cuts && sd % 2;
  // (r: items get other categories, a: the first device isn't this app, 2: two of them send their lists in the same moment)
  const char *const more = getenv("LV_MORE") ? getenv("LV_MORE") : MODES[sd % 8];
  renames = strchr(more, 'r') != NULL; races = strchr(more, '2') != NULL; d[0].another = strchr(more, 'a') != NULL;
  const int before = bad;
  const long live0 = live;
  for (int k = 0; k < devs; k++) { d[k].clock = (int)rnd(7) - 3; d[k].nr = k; }
  beyond = 0;
  for (int day = 0; day < n && bad == before && !beyond; day++) {
    const int k = (int)rnd((unsigned)devs);
    moves_mended(&d[k]);
    live_a_day(&d[k]);
    TELL("day %d, device %d", day, k);
    if (rnd(3)) any_sync(&d[k], cuts && !rnd(3) ? 1 + (int)rnd(70) : 0);
  }
  all_n = 0; // (one at a time now, and nobody's using them)
  for (int r = 0; r < 3; r++) for (int k = 0; k < devs && bad == before && !beyond; k++) any_sync(&d[k], 0);
  if (beyond) { skipped++; devs = 0; }
  // everything that wasn't deleted is there, once, on all of them, with its own file, its last edit and all its views
  static int seen[MOST * 8];
  for (int k = 0; k < devs && bad == before; k++) {
    memset(seen, 0, sizeof seen);
    LvCsv c, w;
    lv_csv_parse(d[k].t[LV_INDEX] ? d[k].t[LV_INDEX] : IH, &c);
    lv_csv_parse(d[k].t[LV_VIEWS] ? d[k].t[LV_VIEWS] : VH, &w);
    for (int r = 1; r < c.nrows; r++) {
      const int g = g_of(&c, r);
      char p[200];
      seen[g]++;
      media_of(c.rows[r][4], c.rows[r][2], 0, p, sizeof p);
      int f = find_file(&d[k].files, p), f2 = find_file(&drive_f, p);
      if (f < 0) f = find_uid(&d[k].files, c.rows[r][1]); // (as the app finds it: another category doesn't move the file)
      if (f2 < 0) f2 = find_uid(&drive_f, c.rows[r][1]);
      CHECK(f >= 0 && d[k].files.f[f].g == g, "device %d: item g%d has its file (%s: %d)", k, g, p, f >= 0 ? d[k].files.f[f].g : -1);
      CHECK(f2 >= 0 && drive_f.f[f2].g == g, "in Drive: item g%d has its file (%s)", g, p);
      int slice;
      CHECK(helper_of(THUMB, c.rows[r][13], c.rows[r][1], p, sizeof p, &slice), "its thumbnail's name");
      const int ft = find_file(&d[k].files, p);
      CHECK(ft >= 0 && d[k].files.f[ft].g == g, "device %d: item g%d has its thumbnail (%s: %d)", k, g, p, ft >= 0 ? d[k].files.f[ft].g : -1);
      const char *e = c.rows[r][19];
      CHECK(*e == 't' || !over[atoi(e + 1)] || (cuts && lost[g]), "device %d: item g%d has an edit that was edited since (%s)", k, g, e);
      int v = 0;
      for (int q = 1; q < w.nrows; q++) if (!strcmp(w.rows[q][0], c.rows[r][0])) v += atoi(w.rows[q][2]);
      if (!cuts && !lost[g]) CHECK(v == views_of[g], "device %d: item g%d was seen %d times (%d)", k, g, views_of[g], v);
      else CHECK(v <= views_of[g] && v >= 0, "device %d: item g%d was seen %d times at most (%d)", k, g, views_of[g], v);
    }
    // (in doubt nothing's deleted: with what both had forgotten, or a sync cut off in the wrong moment, one may come back)
    for (int g = 0; g < gs; g++) if (cuts && lost[g] && seen[g] == 1) back += k == 0; else if (lost[g] < 2) CHECK(seen[g] == !lost[g], "device %d: item g%d %s (%d times there)", k, g, lost[g] ? "was deleted" : "isn't to be lost", seen[g]);
    if (k) for (int l = 0; l < 4; l++) { // (all of them say the same)
      LvFoldIn in = {{0}, {0}, {0}, NULL, NULL, 1, 0, 0};
      LvFolded o;
      for (int q = 0; q < LV_LISTS; q++) { in.ours[q] = d[k].t[q]; in.theirs[q] = d[0].t[q]; }
      CHECK(lv_fold(&in, &o) == 0 && !o.nnum && !o.here[l] && !o.there[l], "device %d and 0 have the same %s", k, LV_LIST[l]);
      if (talk && (o.here[l] || o.there[l])) printf("one:\n%s\nthe other:\n%s\n", d[k].t[l], d[0].t[l]);
      lv_fold_free(&o);
    }
    lv_csv_free(&c); lv_csv_free(&w);
  }
  // (no file's left over: found by the app, it would be an item again)
  LvSaid *said = beyond ? NULL : lv_said(d[0].t[LV_INDEX], NULL, 0, on_either_, &d[0]);
  for (int k = -1; k < devs && bad == before && said; k++) {
    const Files *const s = k < 0 ? &drive_f : &d[k].files;
    for (int j = 0; j < s->n; j++) if (!(lv_said_of(said, s->f[j].path) & FILE_OF_ITEM) || !(lv_said_of(said, s->f[j].path) & FILE_WANTED)) {
      stray++;
      TELL("left over %s: %s, g%d", k < 0 ? "in Drive" : "on a device", s->f[j].path, s->f[j].g);
      if (!cuts && !d[0].another) CHECK(0, "nothing's left over %s %d (%s, g%d)", k < 0 ? "in Drive" : "on device", k, s->f[j].path, s->f[j].g);
    }
  }
  lv_said_free(said);
  if (bad != before) printf("  (days %d, devices %d, cuts %d, seed %u)\n", n, devs, cuts, sd);
  for (int k = 0; k < 4; k++) { for (int l = 0; l < LV_LISTS; l++) t_free(d[k].t[l]); for (int l = 0; l < 2; l++) { t_free(d[k].was[l]); t_free(d[k].half_ours[l]); } t_free(d[k].note); t_free(d[k].moving); for (int l = 0; l < LV_LISTS; l++) for (int j = 0; j < 6; j++) t_free(d[k].kept[l][j].t); }
  for (int l = 0; l < LV_LISTS; l++) t_free(drive_t[l]);
  CHECK(live == live0, "nothing's left behind (%ld)", live - live0);
}

static void no_memory(void) {
  static char a[9000], b[9000], r1[900], r2[900], r3[900];
  const char *T1 = "2026-12-01T10:00:00Z", *T2 = "2026-12-02T10:00:00.000Z";
  J(a, IH, row(r1, 1, "one", "Photos", 5, T1, "x"), row(r2, 2, "ours", "Photos", 5, T2, "x"));
  J(b, IH, row(r1, 1, "one", "Photos", 6, T1, "y"), row(r3, 3, "theirs", "Clips", 5, T1, "x"));
  for (int two = 0; two < 2; two++) {
    if (two) J(b, IH, row(r1, 1, "one", "Photos", 6, T1, "y"), row(r3, 2, "theirs", "Clips", 5, T1, "x")); // (one number for two)
    LvFoldIn in = {{a, VH "item-000001,000001,3,,0,,\r\n", DH, EH "item-000001,tags,x,2026-12-05T10:00:00.000Z\r\n", "{\"nextUid\":3}"},
                   {b, VH "item-000001,000001,5,,0,,2.5\r\n", DH "item-000009,000009,2026-12-05T10:00:00.000Z\r\n", EH "item-000001,quality,6,2026-12-05T10:00:00.000Z\r\n", "{\"nextUid\":4}"}, {0}};
    LvFolded good, o;
    fail_at = 0;
    CHECK(lv_fold(&in, &good) == 0, "with memory");
    int done = 0, k;
    for (k = 1; k < 5000 && !done; k++) {
      const long was = live;
      asked = 0; fail_at = k;
      const int r = lv_fold(&in, &o);
      done = asked < k;
      fail_at = 0;
      if (r == 0) {
        CHECK(o.nnum == good.nnum, "the same, or nothing (ask %d)", k);
        for (int l = 0; l < LV_LISTS; l++) CHECK(!o.text[l] == !good.text[l] && (!o.text[l] || !strcmp(o.text[l], good.text[l])), "the same, or nothing: %s (ask %d)", LV_LIST[l], k);
        lv_fold_free(&o);
      } else CHECK(r == -1 && !o.text[0] && !o.num, "nothing without memory (ask %d: %d)", k, r);
      CHECK(live == was, "nothing left behind (ask %d: %ld)", k, live - was);
    }
    CHECK(done && k > 20, "every place was tried (%d)", k);
    for (k = 1, done = 0; !two && k < 5000 && !done; k++) {
      LvTake t;
      const long was = live;
      asked = 0; fail_at = k;
      const int r = lv_take_make(&t, a, good.text[0], in.ours[1], good.text[1]);
      done = asked < k;
      fail_at = 0;
      if (r == 0) { CHECK(t.nadd == 1 && t.ncell == 1 && t.ncount == 1, "the steps, or none (ask %d: %d %d %d)", k, t.nadd, t.ncell, t.ncount); lv_take_free(&t); }
      CHECK(live == was, "no steps left behind (ask %d)", k);
    }
    for (k = 1, done = 0; two && k < 5000 && !done; k++) {
      char *t[LV_LISTS] = {t_strdup(a), t_strdup(in.ours[1]), NULL, t_strdup(in.ours[3]), t_strdup("{\"nextUid\":3}")};
      const long was = live;
      asked = 0; fail_at = k;
      const int r = lv_fold_renumber(t, good.num, good.nnum);
      done = asked < k;
      fail_at = 0;
      CHECK(live == was, "nothing left behind (ask %d: %d, %ld)", k, r, live - was);
      CHECK(r == 0 ? strstr(t[0], "item-000010") && !strcmp(t[4], "{\"nextUid\":11}") : !strcmp(t[0], a) && !strcmp(t[4], "{\"nextUid\":3}"), "all of the new numbers, or none (ask %d: %d) %s", k, r, t[0]);
      for (int l = 0; l < LV_LISTS; l++) t_free(t[l]);
    }
    lv_fold_free(&good);
  }
}

// ---------- a real vault's lists, and damaged ones ----------
static char *slurp(const char *dir, const char *name) {
  char p[600];
  snprintf(p, sizeof p, "%s/%s", dir, name);
  FILE *f = fopen(p, "rb");
  if (!f) return NULL;
  char *b = t_malloc(1 << 20);
  b[fread(b, 1, (1 << 20) - 1, f)] = 0;
  fclose(f);
  return b;
}
static int odd_known(void *u, const char *rel, const char *uid) { return (int)((lv_hash64(rel) ^ (uid ? lv_hash64(uid) : 0) ^ *(unsigned *)u) >> 7) & 15; }
static void real_ones(const char *fixtures) {
  const char *const names[2] = {"golden-vault", "golden-vault-discreet"};
  int known = FOLD_HERE | FOLD_THERE | FOLD_STEP;
  for (int k = 0; k < 2; k++) {
    char dir[500];
    snprintf(dir, sizeof dir, "%s/%s", fixtures, names[k]);
    char *t[LV_LISTS];
    for (int l = 0; l < LV_LISTS; l++) t[l] = slurp(dir, LV_LIST[l]);
    if (k && !t[0]) continue;
    CHECK(t[0] && t[1], "%s has its lists", names[k]);
    LvFolded o;
    LvFoldIn in = {{t[0], t[1], t[2], t[3], t[4]}, {t[0], t[1], t[2], t[3], t[4]}, {t[0], t[1]}, all_known, &known, 1, 0, 0};
    CHECK(lv_fold(&in, &o) == 0 && !o.nnum, "%s folds", names[k]);
    for (int l = 0; l < LV_LISTS; l++) CHECK(!o.here[l] && !o.there[l] && (!t[l] || !strcmp(o.text[l], t[l])), "%s: %s is as it was", names[k], LV_LIST[l]);
    lv_fold_free(&o);
    // (here for the first time: everything comes, byte for byte)
    LvFoldIn new_ = {{0}, {t[0], t[1], t[2], t[3], t[4]}, {0}, all_known, &known, 0, 0, 0};
    CHECK(lv_fold(&new_, &o) == 0 && o.here[0] && !o.there[0] && !strcmp(o.text[0], t[0]) && !strcmp(o.text[1], t[1]) && o.added == rows_in(t[0]), "%s comes whole", names[k]);
    lv_fold_free(&o);
    // (damaged: nothing breaks, and what comes out is a list that folds with itself to the same)
    seed = 5;
    static const char sp[] = ",\"\r\n;0129-:TZ.ax\0\xEF\xBB\xBF";
    for (int turn = 0; turn < 3000; turn++) {
      char *d[3][LV_LISTS] = {{0}};
      for (int s = 0; s < 3; s++) for (int l = 0; l < LV_LISTS; l++) {
        if (!t[l] || rnd(20) == 0) continue;
        d[s][l] = t_strdup(t[l]);
        const size_t n = strlen(d[s][l]);
        for (int f = rnd(3) ? (int)rnd(12) : 0; f > 0 && n; f--) d[s][l][rnd((unsigned)n)] = sp[rnd(sizeof sp - 1)];
      }
      unsigned salt = rnd(1 << 20);
      LvFoldIn bad_ = {{d[0][0], d[0][1], d[0][2], d[0][3], d[0][4]}, {d[1][0], d[1][1], d[1][2], d[1][3], d[1][4]}, {d[2][0], d[2][1]}, rnd(3) ? all_known : odd_known, &salt, (int)rnd(2), (int)rnd(2), rnd(3) ? 0 : 99999999};
      if (bad_.file == all_known) bad_.u = &known;
      int r = lv_fold(&bad_, &o);
      for (int tries = 0; r == 0 && o.nnum && tries < 4; tries++) {
        CHECK(lv_fold_renumber(d[0], o.num, o.nnum) == 0, "renumbered");
        lv_fold_free(&o);
        for (int l = 0; l < LV_LISTS; l++) bad_.ours[l] = d[0][l];
        r = lv_fold(&bad_, &o);
      }
      if (r == 0 && !o.nnum) {
        LvTake tk;
        const int tr = lv_take_make(&tk, d[0][0], o.text[0], d[0][1], o.text[1]);
        if (tr == 0) lv_take_free(&tk);
        LvFoldIn again_ = {{o.text[0], o.text[1], o.text[2], o.text[3], o.text[4]}, {o.text[0], o.text[1], o.text[2], o.text[3], o.text[4]}, {o.text[0], o.text[1]}, all_known, &known, 1, bad_.discreet, 0};
        LvFolded p;
        CHECK(lv_fold(&again_, &p) == 0 && !p.nnum, "what comes out folds (turn %d)", turn);
        for (int l = 0; l < 2; l++) CHECK(!p.here[l] && !p.there[l], "what comes out stays: %s (turn %d)", LV_LIST[l], turn);
        lv_fold_free(&p);
      }
      if (r == 0) lv_fold_free(&o);
      for (int s = 0; s < 3; s++) for (int l = 0; l < LV_LISTS; l++) t_free(d[s][l]);
    }
    for (int l = 0; l < LV_LISTS; l++) t_free(t[l]);
  }
}

static void box_away(void) { box_empty(box, 0); remove(box); }
int main(int argc, char **argv) {
  talk = getenv("LV_TALK") != NULL;
  if (!getenv("LV_NO_BOX")) {
    snprintf(box, sizeof box, "%s/lv-fold-%d", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
    mkdir(box, 0777);
    atexit(box_away);
  }
  if (argc == 3) { // (from this seed to that one; LV_DAYS: "days devices cuts", all of them so)
    int n = 0, devs = 0, cuts = 0;
    if (getenv("LV_DAYS")) sscanf(getenv("LV_DAYS"), "%d %d %d", &n, &devs, &cuts);
    for (int k = atoi(argv[1]); k <= atoi(argv[2]) && bad < 12; k++) days(n ? n : 4 + k % 90, n ? devs : 1 + k % 4, n ? cuts : k % 3 == 0, (unsigned)k);
    printf("%d failed, %d came back, %d left over, %d say nothing\n", bad, back, stray, skipped);
    return bad != 0;
  }
  if (argc > 3) { days(atoi(argv[1]), atoi(argv[2]), atoi(argv[3]), argc > 4 ? (unsigned)atoi(argv[4]) : 1); printf("%d failed\n", bad); return bad != 0; }
  rules();
  no_memory();
  box_breaks();
  if (argc > 1) real_ones(argv[1]);
  for (unsigned k = 1; k <= (getenv("LV_ALL") ? 20000 : 72) && !bad; k++) days(4 + (int)(k % (getenv("LV_ALL") ? 40 : 9)), 1 + (int)(k % 4), k % 3 == 0, k);
  if (bad) { printf("fold: %d of %d FAILED\n", bad, tests); return 1; }
  printf("fold: ok (%d checks, %ld of them on a real folder)\n", tests, boxed);
  return 0;
}
