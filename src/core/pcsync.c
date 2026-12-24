// The desktop app's side of a sync over Wi-Fi, read and put into the vault: see pcsync.h.
#include "pcsync.h"
#include "json.h"
#include <stdlib.h>
#include <string.h>

// (a value as text, unescaped where it stands: never longer than it was, and the 0 at its end goes over its closing
//  quote or the comma after it. Read the numbers of the whole list first or not at all: they're looked up by place)
static const char *str_at(const Json *j, int x) {
  if (x < 0 || j->t[x].type == J_OBJ || j->t[x].type == J_ARR || j->t[x].type == J_NULL) return "";
  char *p = (char *)j->text + j->t[x].start;
  return json_str(j, x, p, (size_t)(j->t[x].end - j->t[x].start) + 1);
}
static int list(const Json *j, const char *key, int *n) {
  const int a = json_get(j, 0, key);
  *n = a >= 0 && j->t[a].type == J_ARR ? j->t[a].size : 0;
  return *n ? a : -1;
}
int lv_pc_read(LvPcSent *s, char *text, size_t n) {
  memset(s, 0, sizeof *s);
  s->text = text;
  Json j;
  if (json_parse(&j, text, n) != 0) return -1;
  const int e = list(&j, "edits", &s->nedits), c = list(&j, "views", &s->ncounts), p = list(&j, "resume", &s->nplaces), g = list(&j, "delete", &s->ngone);
  const int f = json_get(&j, 0, "favs");
  s->edit = malloc((s->nedits + 1) * sizeof *s->edit);
  s->count = malloc((s->ncounts + 1) * sizeof *s->count);
  s->place = malloc((s->nplaces + 1) * sizeof *s->place);
  s->gone = malloc((s->ngone + 1) * sizeof *s->gone);
  int r = s->edit && s->count && s->place && s->gone ? 0 : -1, k = 0;
  for (int x = r ? -1 : json_at(&j, e, 0); x >= 0; x = json_next(&j, e, x)) {
    const int val = json_at(&j, x, 2);
    if (val < 0) continue; // (no value: not one to make)
    s->edit[k++] = (LvPcEdit){str_at(&j, json_at(&j, x, 0)), str_at(&j, json_at(&j, x, 1)), str_at(&j, val)};
  }
  s->nedits = k; k = 0;
  for (int x = r ? -1 : json_at(&j, c, 0); x >= 0; x = json_next(&j, c, x)) {
    LvPcCount o = {.views = (long long)json_num(&j, json_at(&j, x, 1)), .likes = (long long)json_num(&j, json_at(&j, x, 3)), .secs = json_num(&j, json_at(&j, x, 5))};
    o.id = str_at(&j, json_at(&j, x, 0)); o.last = str_at(&j, json_at(&j, x, 2)); o.last_like = str_at(&j, json_at(&j, x, 4));
    s->count[k++] = o;
  }
  s->ncounts = k; k = 0;
  for (int x = r ? -1 : json_at(&j, p, 0); x >= 0; x = json_next(&j, p, x)) {
    LvPcPlace o = {.t = (int)json_num(&j, json_at(&j, x, 1)), .at = json_num(&j, json_at(&j, x, 2))};
    o.id = str_at(&j, json_at(&j, x, 0));
    s->place[k++] = o;
  }
  s->nplaces = k; k = 0;
  for (int x = r ? -1 : json_at(&j, g, 0); x >= 0; x = json_next(&j, g, x)) s->gone[k++] = str_at(&j, x);
  s->ngone = k;
  if (f >= 0 && j.t[f].type == J_STR) s->favs = str_at(&j, f);
  json_free(&j);
  return r;
}
void lv_pc_free(LvPcSent *s) {
  free(s->text); free(s->edit); free(s->count); free(s->place); free(s->gone);
  lv_ids_free(&s->ids);
  memset(s, 0, sizeof *s);
}
int lv_pc_apply(LvPcSent *s, LvVault *v, int most) {
  for (; most > 0 && s->at < s->nedits; most--, s->at++) {
    const LvPcEdit *e = &s->edit[s->at];
    const int i = lv_ids_find(&s->ids, v, e->id);
    if (i < 0) continue;
    lv_oom = 0;
    if (lv_item_set(v, i, e->col, e->val) == 0) s->edits++; else if (lv_oom) s->bad = 1; // (or a detail this vault doesn't have)
  }
  for (; most > 0 && s->at < s->nedits + s->ncounts; most--, s->at++) {
    const LvPcCount *c = &s->count[s->at - s->nedits];
    const int i = lv_ids_find(&s->ids, v, c->id);
    if (i < 0) continue;
    lv_view_merge(v, &v->items[i], c->views, c->last, c->likes, c->last_like, c->secs);
    s->counts++;
  }
  return s->at < s->nedits + s->ncounts;
}
unsigned char *lv_pc_drop(LvPcSent *s, const LvVault *v) {
  unsigned char *d = s->ngone ? calloc(v->n + 1, 1) : NULL;
  int n = 0;
  s->bad |= s->ngone && !d;
  for (int k = 0; d && k < s->ngone; k++) {
    const int i = lv_ids_find(&s->ids, v, s->gone[k]);
    if (i >= 0) { d[i] = 1; n++; }
  }
  if (!n) { free(d); d = NULL; }
  return d;
}
