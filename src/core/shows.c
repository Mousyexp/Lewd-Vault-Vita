#include "shows.h"
#include "json.h"
#include "logos.h"
#include "names.h"
#include "booru.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- names ----------
int lv_alt_name(const char *alts, int k, char *out, size_t cap) {
  if (cap) out[0] = 0;
  for (; alts && *alts; k--) {
    const size_t n = strcspn(alts, "|");
    if (!k) { snprintf(out, cap, "%.*s", (int)n, alts); return out[0] != 0; }
    alts += n; if (*alts) alts++;
  }
  return 0;
}
void lv_name_plain(const char *s, char *out, size_t cap) {
  // (U+00C0-U+017F, the letter each is without its accent)
  static const char PLAIN[] =
    "aaaaaaaceeeeiiiidnooooo ouuuuytsaaaaaaaceeeeiiiidnooooo ouuuuyty"
    "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
  size_t n = 0;
  int gap = 0;
  if (!cap) return;
  while (*s) {
    unsigned c = (unsigned char)*s++;
    char p = ' ';
    if (c < 0x80) p = isalnum((int)c) ? (char)tolower((int)c) : c == '\'' || c == '`' ? 0 : ' ';
    else {
      int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
      unsigned u = more == 3 ? c & 7 : more == 2 ? c & 15 : c & 31;
      while (more-- && (*s & 0xC0) == 0x80) u = u << 6 | (*s++ & 0x3F);
      if (u >= 0xC0 && u < 0x180) p = PLAIN[u - 0xC0];
      else if (u == 0x2019 || u == 0x2018 || u == 0x2BC) p = 0;
    }
    if (!p) continue;
    if (p == ' ') { gap = n > 0; continue; }
    if (n + 2 >= cap) break;
    if (gap) out[n++] = ' ';
    gap = 0;
    out[n++] = p;
  }
  out[n] = 0;
}
static size_t last_word(const char *s, size_t n) { while (n && s[n - 1] != ' ') n--; return n; } // (where it begins)
int lv_name_num(const char *w, size_t n) { if (!n || n > 3) return 0; for (size_t k = 0; k < n; k++) if (!isdigit((unsigned char)w[k])) return 0; return 1; }
static int one_of(const char *w, size_t n, const char *const *l) { for (; *l; l++) if (strlen(*l) == n && !strncmp(*l, w, n)) return 1; return 0; }

static const char *const NOISE[] = {"english", "eng", "en", "sub", "subs", "subbed", "subtitled", "subtitles", "dub", "dubbed", "raw", "uncensored", "censored", "hd", "fhd",
                                    "4k", "1080p", "720p", "480p", "online", "free", "hentai", "video", "preview", "ova", "oad", "special", NULL};
static const char *const WORD[] = {"episode", "ep", "eps", "part", "vol", "volume", NULL};
int lv_show_key(const char *title, int bare, char *key, size_t cap, int *ep) {
  char t[256];
  *ep = 0;
  if (cap) key[0] = 0;
  lv_name_plain(title, t, sizeof t);
  size_t n = strlen(t);
  // (what follows "episode 3" isn't its name)
  for (size_t a = 0; a < n;) {
    size_t b = a; while (b < n && t[b] != ' ') b++;
    if (a && one_of(t + a, b - a, WORD) && b < n) {
      size_t c = b + 1, d = c; while (d < n && t[d] != ' ') d++;
      if (lv_name_num(t + c, d - c)) { *ep = atoi(t + c); n = a - 1; break; }
    }
    a = b + 1;
  }
  if (!strncmp(t, "watch ", 6) && n > 8) { memmove(t, t + 6, n - 6); n -= 6; }
  // (words about the file or its kind at its end, then its number, then more of them)
  int season = 0;
  for (int again = 1; again; ) {
    again = 0;
    const size_t a = last_word(t, n);
    if (!a) break;
    const size_t c = last_word(t, a - 1); // (the word before it)
    if (one_of(t + a, n - a, NOISE)) { n = a - 1; again = 1; }
    else if (c && lv_name_num(t + a, n - a) && a - 1 - c == 6 && !strncmp(t + c, "season", 6)) { season = atoi(t + a); n = c - 1; again = 1; }
    else if (!*ep && bare && lv_name_num(t + a, n - a)) { *ep = atoi(t + a); n = a - 1; again = 1; bare = 0; }
  }
  if (season > 1) n += (size_t)snprintf(t + n, sizeof t - n, " %d", season); // (the second's another show)
  t[n] = 0;
  if (n < 3 || n >= cap) return 0;
  memcpy(key, t, n + 1);
  return 1;
}

// (one of a name's letters, or of several bytes that make one: not a space, a dash, a bracket. How many bytes; 0: it isn't)
static int in_word(const char *s) {
  const unsigned char c = (unsigned char)s[0];
  if (c < 0x80) return isalnum(c) || c == '\'';
  return c == 0xE2 && (unsigned char)s[1] == 0x80 && (unsigned char)s[2] != 0x99 ? 0 : 1; // (U+2010 to U+203F: dashes, quotes, dots; but U+2019's an apostrophe)
}
static int low_word(const char *t, int a, int b, char *o, int cap) { int n = 0; while (a < b && n + 1 < cap) o[n++] = (char)tolower((unsigned char)t[a++]); o[n] = 0; return n; }
int lv_show_split(const char *name, char *show, size_t cap) {
  static const char *const FILES[] = {"mp4", "webm", "mkv", "m4v", "mov", "avi", NULL};
  char t[256], lw[32];
  if (!cap) return 0;
  snprintf(t, sizeof t, "%s", name);
  char *dot = strrchr(t, '.');
  if (dot && dot > t) { const int l = low_word(dot, 1, (int)strlen(dot), lw, sizeof lw); if (one_of(lw, (size_t)l, FILES)) *dot = 0; }
  for (char *c = t; *c; c++) if (*c == '_') *c = ' ';
  int from = 0;
  if (t[0] == '[') { const char *e = strchr(t, ']'); if (e && e[1] && e[2]) from = (int)(e - t) + 1; } // ("[who made it] ...")
  struct { short a, b; } w[48];
  int n = 0, ep = 0;
  for (int i = from; t[i] && n < 48; ) {
    if (!in_word(t + i)) { i += (unsigned char)t[i] == 0xE2 && t[i + 1] && t[i + 2] ? 3 : 1; continue; }
    w[n].a = (short)i;
    while (t[i] && in_word(t + i)) i++;
    w[n++].b = (short)i;
  }
  int keep = n;
  for (int k = 1; k < n && !ep; k++) { // ("Episode 3", "Ep.3", "E03", "S01E03": what's before it is the show)
    const int l = low_word(t, w[k].a, w[k].b, lw, sizeof lw);
    if (k + 1 < n && one_of(lw, (size_t)l, WORD) && lv_name_num(t + w[k + 1].a, (size_t)(w[k + 1].b - w[k + 1].a))) { ep = atoi(t + w[k + 1].a); keep = k; break; }
    int c = 0;
    if (lw[0] == 's' && isdigit((unsigned char)lw[1])) { c = 2; while (isdigit((unsigned char)lw[c])) c++; }
    if (lw[c] != 'e') continue;
    c += lw[c + 1] == 'p' ? 2 : 1;
    if (lv_name_num(lw + c, (size_t)(l - c))) { ep = atoi(lw + c); keep = k; }
  }
  for (int again = 1; again && keep > 1; ) { // (words about the file at its end, then its number, then more of them)
    const int l = low_word(t, w[keep - 1].a, w[keep - 1].b, lw, sizeof lw);
    char before[32]; low_word(t, w[keep - 2].a, w[keep - 2].b, before, sizeof before);
    again = 0;
    if (one_of(lw, (size_t)l, NOISE)) { keep--; again = 1; }
    else if (!ep && lv_name_num(lw, (size_t)l) && strcmp(before, "season")) { ep = atoi(lw); keep--; again = 1; }
  }
  int a = n ? w[0].a : 0, b = n ? w[keep - 1].b : 0;
  if (keep == 1 && ep) { const int l = low_word(t, a, b, lw, sizeof lw); if (one_of(lw, (size_t)l, WORD)) { ep = 0; b = w[n - 1].b; } } // (all it says is "Episode 4")
  while (b > a && (t[b] == '!' || t[b] == '?')) b++;
  if (b - a < 2) { a = 0; b = (int)strlen(t); ep = 0; }
  if ((size_t)(b - a) >= cap) { b = a + (int)cap - 1; while (b > a && ((unsigned char)t[b] & 0xC0) == 0x80) b--; }
  memcpy(show, t + a, (size_t)(b - a));
  show[b - a] = 0;
  return ep;
}

// ("... the animation", as half of these are called in one place and not in the other)
static void bare_name(char *s) {
  static const char *const END[] = {" the animation", " animation", " ova", " the motion anime", " motion anime", NULL};
  for (int k = 0; END[k]; k++) { size_t n = strlen(s), l = strlen(END[k]); if (n > l + 2 && !strcmp(s + n - l, END[k])) { s[n - l] = 0; k = -1; } }
}
// (a name in Latin letters, as different people write the same Japanese: "ou", "oo" and "o", "wo" and "o", "tu" and
//  "tsu"; and "II" for 2. Without its spaces)
static void as_spoken(const char *s, char *o) {
  static const char *const ROMAN[] = {"ii", "2", "iii", "3", "iv", "4", "vi", "6", "wo", "o", "and", "", "to", "", "the", "", NULL};
  static const char *const SAME[] = {"ou", "o", "oo", "o", "oh", "o", "uu", "u", "ei", "e", "ee", "i", "ii", "i", "aa", "a", "shi", "si", "tsu", "tu", "chi", "ti", "fu", "hu", "ji", "zi", "dzu", "zu", "ja", "zya", "ju", "zyu", "jo", "zyo", "l", "r", "mb", "nb", "mp", "np", NULL};
  while (*s) {
    size_t n = strcspn(s, " ");
    int done = 0;
    for (int k = 0; ROMAN[k]; k += 2) if (strlen(ROMAN[k]) == n && !strncmp(ROMAN[k], s, n)) { for (const char *c = ROMAN[k + 1]; *c; c++) *o++ = *c; done = 1; }
    for (size_t i = 0; !done && i < n; ) {
      int k = 0;
      for (; SAME[k]; k += 2) { const size_t l = strlen(SAME[k]); if (l <= n - i && !strncmp(SAME[k], s + i, l)) { for (const char *c = SAME[k + 1]; *c; c++) *o++ = *c; i += l; break; } }
      if (!SAME[k]) *o++ = s[i++];
    }
    s += n; while (*s == ' ') s++;
  }
  *o = 0;
}
// (a season, in Roman numerals: "Some Show II" -> "some show 2")
static void roman_last(char *s) {
  static const char *const R[] = {"ii", "iii", "iv", NULL};
  const size_t a = last_word(s, strlen(s));
  for (int k = 0; a && R[k]; k++) if (!strcmp(s + a, R[k])) { s[a] = (char)('2' + k); s[a + 1] = 0; return; }
}
static int squash(const char *s, char *o) { int n = 0; for (; *s; s++) if (*s != ' ') o[n++] = *s; o[n] = 0; return n; }
float lv_show_alike(const char *x, const char *y) { return lv_names_near(x, y, 1); }
float lv_names_near(const char *x, const char *y, int longer) {
  enum { M = 128 };
  char a[M], b[M], sa[M], sb[M];
  lv_name_plain(x, a, sizeof a); lv_name_plain(y, b, sizeof b);
  bare_name(a); bare_name(b);
  roman_last(a); roman_last(b);
  const int n = squash(a, sa), m = squash(b, sb);
  if (!n || !m) return 0;
  if (!strcmp(sa, sb)) return 1;
  if (n < 6 || m < 6) return 0; // (short ones: the same or not)
  // (a second season isn't the first)
  const size_t la = last_word(a, strlen(a)), lb = last_word(b, strlen(b));
  const int na = la && lv_name_num(a + la, strlen(a + la)) ? atoi(a + la) : 1, nb = lb && lv_name_num(b + lb, strlen(b + lb)) ? atoi(b + lb) : 1;
  { char ta[2 * M], tb[2 * M]; as_spoken(a, ta); as_spoken(b, tb); if (strlen(ta) >= 5 && !strcmp(ta, tb)) return 0.96f; }
  if (na != nb) return 0.5f;
  // (the one with a subtitle, the other without)
  const char *s = strlen(a) < strlen(b) ? a : b, *l = s == a ? b : a;
  const size_t sl = strlen(s);
  if (longer && sl >= 8 && !strncmp(s, l, sl) && l[sl] == ' ') return 0.9f;
  if (abs(n - m) > (n > m ? n : m) * (1 - LV_SHOW_SAME) + 1) return 0; // (too many letters more: no need to count)
  // (letters to change to make the one the other)
  int row[M];
  for (int j = 0; j <= m; j++) row[j] = j;
  for (int i = 1; i <= n; i++) {
    int up = row[0];
    row[0] = i;
    for (int j = 1; j <= m; j++) {
      int d = up + (sa[i - 1] != sb[j - 1]);
      up = row[j];
      if (row[j] + 1 < d) d = row[j] + 1;
      if (row[j - 1] + 1 < d) d = row[j - 1] + 1;
      row[j] = d;
    }
  }
  return 1 - (float)row[m] / (n > m ? n : m);
}

// ---------- the answers ----------
static void plain(char *s) { for (; *s; s++) if ((unsigned char)*s < 32) *s = ' '; } // (kept a line each, tabs between)
// (cut to the room there is, never inside a letter)
void lv_text_put(char *out, size_t cap, const char *s) {
  size_t n = strlen(s);
  if (n >= cap) { n = cap - 1; while (n && (s[n] & 0xC0) == 0x80) n--; }
  memcpy(out, s, n);
  out[n] = 0;
  plain(out);
}
void lv_text_url(char *out, size_t cap, const char *s) { out[0] = 0; if (!strncmp(s, LV_SHOWS_FROM, sizeof LV_SHOWS_FROM - 1) && strlen(s) < cap && !strpbrk(s, " \t\r\n\"")) strcpy(out, s); }
// (one whose name, tags or story carries a never-shown word: known, and not to be shown)
// The words of folded text, looked for one by one: any of these there?
int lv_name_has(const char *t, const char *const *l) {
  while (*t) { const size_t n = strcspn(t, " "); if (one_of(t, n, l)) return 1; t += n; while (*t == ' ') t++; }
  return 0;
}
// (this page is the app's own choice of what to offer, so it's stricter than a search: nothing set among school
//  pupils or teenagers either, by its tags or its name, in Japanese too)
int lv_never_name(const char *s) {
  static const char *const PUPILS[] = {"school", "schools", "schoolgirl", "schoolgirls", "schoolboy", "schoolboys", "student", "students", "pupil", "pupils", "teen", "teens", "teenage", "teenager", "teenagers",
                                       "juvenile", "juveniles", "kid", "kids", "children", "baby", "infant", "kindergarten", "preschool", "puberty", "minor", "minors", "tween",
                                       "gakuen", "gakuin", "jk", "jc", "js", "joshikousei", "kousei", "koukousei", "kokosei", "koukou", "kodomotachi", "shougaku", "shougakkou", "syougakusei", "chugakusei", "tyuugakusei", "chuugaku", "shojo", "joji", "chuugakusei", "shougakusei", "seito", "seitokai", "seitokaichou", "houkago", "youjo", "youji", "shoujo", "shoutacon", "shoutakon", "syotakon", "rorikon", "roricon", "lolita", "lolis", "shotas", "toddlers", "underaged", "prepubescent", "jailbait", "pedophilia", "paedophilia", "pedophile", "otokonoko", NULL};
  char t[1024];
  lv_name_plain(s, t, sizeof t);
  return lv_booru_never_tags(t) || strstr(t, "cute and funny") || strstr(t, "little girl") || strstr(t, "little boy") || lv_name_has(t, PUPILS); // (the second: hentaidb's other word for it)
}
// (a story in sentences: a "young wife" is a grown one; what says somebody isn't is enough)
int lv_never_story(const char *s) {
  static const char *const W[] = {"loli", "lolis", "lolita", "lolicon", "shota", "shotas", "shotacon", "toddler", "toddlers", "child", "children", "underage", "preteen", "preteens", "teen", "teens", "teenage", "teenager", "teenagers",
                                  "schoolgirl", "schoolgirls", "schoolboy", "schoolboys", "schooler", "schoolers", "elementary", "kindergarten", "pupil", "pupils", NULL};
  char t[4096];
  lv_name_plain(s, t, sizeof t);
  return lv_name_has(t, W) || strstr(t, "high school") || strstr(t, "middle school") || strstr(t, "junior high");
}
// (a story: its tags and line ends out, who wrote it left off, cut after a whole word)
void lv_text_story(char *out, size_t cap, const char *s) {
  size_t n = 0;
  int gap = 0;
  for (; *s && n + 6 < cap; s++) {
    if (*s == '<') { // (one that's within a line, "<i>", parts no words)
      const char *e = strchr(s, '>'), *t = s + 1 + (s[1] == '/');
      if (!e) break;
      const size_t l = strcspn(t, " />");
      if (!((l == 1 && strchr("biua", *t)) || (l == 2 && !strncmp(t, "em", 2)) || (l == 4 && !strncmp(t, "span", 4)) || (l == 6 && !strncmp(t, "strong", 6)))) gap = n > 0;
      s = e;
      continue;
    }
    if (!strncmp(s, "(Source", 7) || !strncmp(s, "[Written", 8)) break;
    if ((unsigned char)*s <= ' ') { gap = n > 0; continue; }
    if (gap) out[n++] = ' ';
    gap = 0;
    out[n++] = *s;
  }
  if (*s && *s != '(' && *s != '[' && *s != '<') { while (n && out[n - 1] != ' ') n--; while (n && (out[n - 1] == ' ' || out[n - 1] == ',')) n--; memcpy(out + n, "\xe2\x80\xa6", 3); n += 3; }
  out[n] = 0;
}
static void set_never(LvShow *o) { memset(o, 0, sizeof *o); o->id = LV_SHOW_NEVER; }
void lv_text_genre(char *out, size_t cap, const char *g, int *n) {
  if (*n >= 3 || !g[0] || !strcmp(g, "Hentai") || strlen(out) + strlen(g) + 6 > cap) return;
  if ((*n)++) strcat(out, " \xc2\xb7 ");
  strcat(out, g);
  plain(out);
}
static float best_name(const Json *j, int arr, const char *key, float best) {
  char s[256];
  for (int k = json_at(j, arr, 0); k >= 0; k = json_next(j, arr, k)) { const float a = lv_show_alike(key, json_str(j, k, s, sizeof s)); if (a > best) best = a; }
  return best;
}
static float better(const char *key, const char *s, float best) { const float a = s[0] ? lv_show_alike(key, s) : 0; return a > best ? a : best; }

size_t lv_anilist_ask(char *out, size_t cap, const char *const *keys, int n) {
  size_t at = 0;
#define ADD(...) do { int w_ = snprintf(out + at, cap - at, __VA_ARGS__); if (w_ < 0 || (size_t)w_ >= cap - at) return 0; at += (size_t)w_; } while (0)
  if (!cap || n < 1) return 0;
  ADD("{\"query\":\"query(");
  for (int k = 0; k < n; k++) ADD("%s$s%d:String", k ? "," : "", k);
  ADD("){");
  for (int k = 0; k < n; k++) ADD("a%d:Page(perPage:6){media(search:$s%d,type:ANIME,isAdult:true){...f}}", k, k);
  ADD("}fragment f on Media{id title{romaji english}synonyms episodes averageScore startDate{year}genres tags{name}description(asHtml:false)coverImage{extraLarge large}bannerImage externalLinks{url}relations{edges{relationType(version:2)node{bannerImage}}}}\",\"variables\":{");
  for (int k = 0; k < n; k++) {
    ADD("%s\"s%d\":\"", k ? "," : "", k);
    for (const char *c = keys[k]; *c; c++) if ((unsigned char)*c >= 32 && *c != '"' && *c != '\\') ADD("%c", *c);
    ADD("\"");
  }
  ADD("}}");
#undef ADD
  return at;
}
int lv_anilist_read(const char *text, size_t len, const char *const *keys, int n, LvShow *out) {
  Json j;
  if (json_parse(&j, text, len)) return -1;
  const int data = j.n ? json_get(&j, 0, "data") : -1;
  int seen = 0;
  for (int k = 0; k < n; k++) {
    char a[16], s[256];
    memset(&out[k], 0, sizeof out[k]);
    snprintf(a, sizeof a, "a%d", k);
    const int page = data >= 0 && j.t[data].type == J_OBJ ? json_get(&j, data, a) : -1, list = page >= 0 && j.t[page].type == J_OBJ ? json_get(&j, page, "media") : -1;
    if (list < 0 || j.t[list].type != J_ARR) continue;
    seen++;
    float best = LV_SHOW_SAME - 0.0001f;
    int it = -1;
    for (int m = json_at(&j, list, 0); m >= 0; m = json_next(&j, list, m)) {
      if (j.t[m].type != J_OBJ) continue;
      float sc = 0;
      const int t = json_get(&j, m, "title"), syn = json_get(&j, m, "synonyms");
      if (t >= 0 && j.t[t].type == J_OBJ) { sc = better(keys[k], json_gs(&j, t, "romaji", s, sizeof s), sc); sc = better(keys[k], json_gs(&j, t, "english", s, sizeof s), sc); }
      if (syn >= 0 && j.t[syn].type == J_ARR) sc = best_name(&j, syn, keys[k], sc);
      if (sc > best) { best = sc; it = m; }
    }
    if (it < 0) continue;
    LvShow *o = &out[k];
    const int t = json_get(&j, it, "title"), c = json_get(&j, it, "coverImage"), d = json_get(&j, it, "startDate"), g = json_get(&j, it, "genres");
    o->id = (int)json_gn(&j, it, "id");
    if (t >= 0 && j.t[t].type == J_OBJ) { // (in the language the site has it in: the one that's most like what it calls it)
      char e[256];
      json_gs(&j, t, "english", e, sizeof e); json_gs(&j, t, "romaji", s, sizeof s);
      const int en = e[0] && strcmp(e, "null") && (!s[0] || !strcmp(s, "null") || lv_show_alike(keys[k], e) > lv_show_alike(keys[k], s));
      lv_text_put(o->title, sizeof o->title, en ? e : s);
      if (strcmp(en ? s : e, "null")) lv_text_put(o->alt, sizeof o->alt, en ? s : e);
      for (char *c = o->alt; *c; c++) if (*c == '|') *c = ' ';
    }
    { // (and those it's known by besides: in Latin letters only, no two alike)
      const int syn = json_get(&j, it, "synonyms");
      if (syn >= 0 && j.t[syn].type == J_ARR) for (int x = json_at(&j, syn, 0); x >= 0; x = json_next(&j, syn, x)) {
        char q[128], w[128], pl[128];
        if (j.t[x].type != J_STR) continue;
        lv_text_put(q, sizeof q, json_str(&j, x, s, sizeof s));
        lv_name_plain(q, pl, sizeof pl);
        size_t latin = 0; for (const char *c = pl; *c; c++) latin += *c != ' ';
        if (latin < 5 || latin * 2 < strlen(q) || strchr(q, '|')) continue;
        int known = lv_show_alike(o->title, q) >= 0.97f;
        for (int i = 0; !known && lv_alt_name(o->alt, i, w, sizeof w); i++) known = lv_show_alike(w, q) >= 0.97f;
        const size_t have = strlen(o->alt);
        if (!known && have + strlen(q) + 2 < sizeof o->alt) snprintf(o->alt + have, sizeof o->alt - have, "%s%s", have ? "|" : "", q);
      }
    }
    int bad = 0;
    { // (its story: longer than a name. One that says too much about somebody's age is the show's end here)
      const int at = json_get(&j, it, "description");
      char *d = at >= 0 && j.t[at].type == J_STR ? malloc(4096) : NULL;
      if (d) { json_str(&j, at, d, 4096); lv_unent(d); bad = lv_never_story(d); lv_text_story(o->story, sizeof o->story, d); free(d); }
    }
    if (c >= 0 && j.t[c].type == J_OBJ) { lv_text_url(o->poster, sizeof o->poster, json_gs(&j, c, "extraLarge", s, sizeof s)); if (!o->poster[0]) lv_text_url(o->poster, sizeof o->poster, json_gs(&j, c, "large", s, sizeof s)); }
    lv_text_url(o->banner, sizeof o->banner, json_gs(&j, it, "bannerImage", s, sizeof s));
    { // (its own website: the one that has its logo)
      const int ln = json_get(&j, it, "externalLinks");
      if (ln >= 0 && j.t[ln].type == J_ARR) for (int x = json_at(&j, ln, 0); x >= 0 && !o->site[0]; x = json_next(&j, ln, x)) if (j.t[x].type == J_OBJ && lv_logo_page(json_gs(&j, x, "url", s, sizeof s)) && strlen(s) < sizeof o->site) strcpy(o->site, s);
    }
    // (none of its own: that of what it goes on from, or was made of. It's the same people in it)
    const int rel = o->banner[0] ? -1 : json_get(&j, it, "relations"), eds = rel >= 0 && j.t[rel].type == J_OBJ ? json_get(&j, rel, "edges") : -1;
    int far = 99;
    if (eds >= 0 && j.t[eds].type == J_ARR) for (int x = json_at(&j, eds, 0); x >= 0; x = json_next(&j, eds, x)) {
      static const char *const KIN[] = {"PREQUEL", "SEQUEL", "PARENT", "ALTERNATIVE", "SIDE_STORY", "SOURCE", "ADAPTATION"};
      if (j.t[x].type != J_OBJ) continue;
      json_gs(&j, x, "relationType", s, sizeof s);
      int kin = 0; while (kin < 7 && strcmp(s, KIN[kin])) kin++;
      const int nd = json_get(&j, x, "node");
      if (kin >= 7 || kin >= far || nd < 0 || j.t[nd].type != J_OBJ) continue;
      char u[sizeof o->banner];
      lv_text_url(u, sizeof u, json_gs(&j, nd, "bannerImage", s, sizeof s));
      if (u[0]) { strcpy(o->banner, u); far = kin; }
    }
    o->episodes = (int)json_gn(&j, it, "episodes"); o->score = (int)json_gn(&j, it, "averageScore");
    if (d >= 0 && j.t[d].type == J_OBJ) o->year = (int)json_gn(&j, d, "year");
    int ng = 0;
    if (g >= 0 && j.t[g].type == J_ARR) for (int x = json_at(&j, g, 0); x >= 0; x = json_next(&j, g, x)) lv_text_genre(o->genres, sizeof o->genres, json_str(&j, x, s, sizeof s), &ng);
    if (o->id <= 0 || !o->title[0]) memset(o, 0, sizeof *o);
    const int tg = json_get(&j, it, "tags");
    bad |= lv_never_name(o->title) || lv_never_name(o->alt);
    if (tg >= 0 && j.t[tg].type == J_ARR) for (int x = json_at(&j, tg, 0); x >= 0; x = json_next(&j, tg, x)) if (j.t[x].type == J_OBJ) bad |= lv_never_name(json_gs(&j, x, "name", s, sizeof s));
    if (bad) set_never(o);
  }
  json_free(&j);
  return seen == n ? 0 : -1;
}

void lv_hmama_show_url(char *out, size_t cap, const char *key) {
  size_t n = (size_t)snprintf(out, cap, "%s/?s=", LV_HMAMA);
  for (; *key && n + 4 < cap; key++) {
    if (isalnum((unsigned char)*key)) out[n++] = *key;
    else n += (size_t)snprintf(out + n, cap - n, "%%%02X", (unsigned char)*key);
  }
  if (n < cap) out[n] = 0;
}
// (what's between `from`, after its tag's end, and the next tag; "" if it isn't there before `end`)
static const char *inner(const char *p, const char *end, const char *from, char *out, size_t cap) {
  out[0] = 0;
  const char *a = strstr(p, from);
  if (!a || a >= end || !(a = strchr(a + strlen(from), '>')) || ++a >= end) return NULL;
  const char *e = strchr(a, '<');
  if (!e || e > end) return NULL;
  size_t n = (size_t)(e - a);
  if (n >= cap) n = cap - 1;
  memcpy(out, a, n);
  out[n] = 0;
  lv_unent(out);
  plain(out);
  return e;
}
// (a site made for people: a card for each series, <article class="series-card"> ... </article>. A page with
// no place for them isn't an answer)
int lv_hmama_show_read(const char *html, const char *key, LvShow *o) {
  static const char CARD[] = "<article class=\"series-card";
  char s[1024], g[96];
  memset(o, 0, sizeof *o);
  const char *p = strstr(html, "dt-series-cards"), *best_at = NULL, *best_end = NULL;
  if (!p) return -1;
  float best = LV_SHOW_SAME - 0.0001f;
  for (p = strstr(p, CARD); p; ) {
    const char *next = strstr(p + 1, CARD), *end = next ? next : p + strlen(p);
    float sc = 0;
    const char *t = strstr(p, "class=\"sc-title\"");
    if (t && t < end && !strncmp(p + sizeof CARD - 1, "\">", 2)) { // (not an advertisement, made to look like one)
      if (inner(t, end, "<a ", s, sizeof s)) sc = better(key, s, sc);
      if (inner(p, end, "class=\"sc-alt\"", s, sizeof s)) sc = better(key, s, sc);
    }
    if (sc > best) { best = sc; best_at = p; best_end = end; }
    p = next;
  }
  if (!best_at) return 0;
  const char *t = strstr(best_at, "class=\"sc-title\""), *q;
  inner(t, best_end, "<a ", s, sizeof s);
  lv_text_put(o->title, sizeof o->title, s);
  int bad = lv_never_name(s), ng = 0;
  if ((q = strstr(best_at, "data-post-id=\"")) && q < best_end) o->id = atoi(q + 14);
  if (o->id <= 0) o->id = 1;
  if ((q = strstr(best_at, "<img src=\"")) && q < best_end) {
    q += 10;
    const size_t n = strcspn(q, "\"");
    if (n < sizeof s) { memcpy(s, q, n); s[n] = 0; lv_unent(s); lv_text_url(o->poster, sizeof o->poster, s); }
  }
  if (inner(best_at, best_end, "class=\"icon-star2\"></span", s, sizeof s)) { const double r = atof(s); if (r > 0 && r <= 10) o->score = (int)(r * 10 + 0.5); }
  for (q = best_at; (q = inner(q, best_end, "class=\"sc-tag\"", s, sizeof s)); ) {
    char *e; const long v = strtol(s, &e, 10);
    if (!*e && v > 1950 && v < 2200) o->year = (int)v;
    else if (!strncmp(e, " Episode", 8) && v > 0 && v < 1000) o->episodes = (int)v;
  }
  // (its story: enough of it, whatever tags are in it)
  if ((q = strstr(best_at, "class=\"sc-desc\"")) && q < best_end) {
    const char *e = strstr(q, "</p>");
    while (e && e < best_end && q < e) { size_t n = (size_t)(e - q); if (n >= sizeof s) { n = sizeof s - 1; while (n > 1 && q[n] != ' ') n--; } memcpy(s, q, n); s[n] = 0; lv_unent(s); bad |= lv_never_story(s); if (!o->story[0]) lv_text_story(o->story, sizeof o->story, s); q += n; }
  }
  if ((q = strstr(best_at, "class=\"sc-genres\"")) && q < best_end) {
    for (const char *e = strstr(q, "</div>"); (q = inner(q, e && e < best_end ? e : best_end, "<a ", g, sizeof g)); ) { bad |= lv_never_name(g); lv_text_genre(o->genres, sizeof o->genres, g, &ng); }
  }
  if (!o->title[0]) memset(o, 0, sizeof *o);
  if (bad) set_never(o);
  return 0;
}

// ---------- hentaidb.xyz's catalogue: every series it has, in one script of 700 KB (150 on the way) ----------
// Its address, from the site's front page (it changes with what's in it)
int lv_hdb_cat(const char *html, char *url, size_t cap) {
  for (const char *p = strstr(html, "src=\"/cat-"); p; p = strstr(p + 1, "src=\"/cat-")) {
    p += 5;
    const size_t n = strcspn(p, "\"");
    if (n < 5 || n > 80 || strncmp(p + n - 3, ".js", 3) || strcspn(p, " \t\r\n<>'") < n) continue;
    if ((size_t)snprintf(url, cap, "%s%.*s", LV_HDB, (int)n, p) < cap) return 0;
  }
  return -1;
}
// (what's worth saying of a show, of the 700 tags they have)
static int told(const char *g) {
  static const char *const G[] = {"Fantasy", "Romance", "Comedy", "Harem", "School Life", "Vanilla", "NTR", "Netorare", "Horror", "Supernatural", "Action", "Monster", "Office Lady", "Milf", "Maid",
                                  "Elf", "Demons", "Magic", "Science Fiction", "Drama", "Nurse", "Teacher", "Yuri", "Mystery", "Tentacle", "Sports", "Historical", "Adventure", "Swimsuit", "Gyaru", "Femdom", "Mind Control", "Parody", NULL};
  for (int k = 0; G[k]; k++) if (!strcmp(G[k], g)) return 1;
  return 0;
}
// (those with a row of their own, by their tags)
const struct LvSection LV_SECTION[LV_SECTIONS] = {
  {"Fantasy", "Fantasy"}, {"Romance", "Romance"}, {"Comedy", "Comedy"}, {"Harem", "Harem"}, {"MILF", "Milf"}, {"Maids", "Maid"}, {"Vanilla", "Vanilla"}, {"Yuri", "Yuri"},
  {"Monsters", "Monster"}, {"Office", "Office Lady"}, {"Elves", "Elf"}, {"Nurses", "Nurse"}, {"Action", "Action"}, {"Supernatural", "Supernatural"}, {"Horror", "Horror"}, {"Sci-Fi", "Science Fiction"},
};
// (one category under several names: they're one here)
static const char *tag_name(const char *t) {
  static const char *const SAME[][2] = {{"Netorare", "NTR"}, {"Fellatio", "Blow Job"}, {"Oral", "Blow Job"}, {"Paizuri", "Boob Job"}, {"Mammary Intercourse", "Boob Job"}, {"Tits Fuck", "Boob Job"},
    {"Large Breasts", "Big Boobs"}, {"Big Breasts", "Big Boobs"}, {"Big Tits", "Big Boobs"}, {"Huge Breasts", "Gigantic Breasts"}, {"Sci Fi", "Science Fiction"}, {"Golden Shower", "Watersports"},
    {"Point Of View", "POV"}, {"Cosplaying", "Cosplay"}, {"Megane", "Glasses"}, {"Rimming", "Rimjob"}, {"Sex Toys", "Toys"}, {"Dark Skinned Girl", "Dark Skin"}, {"Brainwashed", "Brainwashing"},
    {"Slaves", "Slavery"}, {"Cops", "Police"}, {"Whipping", "Whip"}, {"Strappado", "Strappado Bondage"}, {"3D CG Animation", "3D"}, {"Sex", "Hentai"}, {NULL, NULL}};
  for (int k = 0; SAME[k][0]; k++) if (!strcmp(SAME[k][0], t)) return SAME[k][1];
  return t;
}
// (how long its longest episode is, in seconds: "d" has the length of each, 0 for one not known. It was taken for how many days
//  ago each came out: the shortest of all, trailers of what isn't out yet, were the newest shows there were)
static int longest(const Json *j, int l) {
  int best = 0;
  if (l >= 0 && j->t[l].type == J_ARR) for (int x = json_at(j, l, 0); x >= 0; x = json_next(j, l, x)) { const double d = json_num(j, x); if (d >= 1 && d < 30000 && d > best) best = (int)d; }
  return best;
}
// (when its picture was put there, which is when it came into the catalogue, in days since 1970: "/poster.webp?v=1788727833")
static int put_there(const char *path) { const char *v = strstr(path, "?v="); const double s = v ? strtod(v + 3, NULL) : 0; return s > 1.5e9 && s < 4e9 ? (int)(s / 86400) : 0; }
int lv_cat_soon(const LvCatShow *s) { return s->secs > 0 && s->secs < 200; } // (of 2112 there, eight: trailers and bonus clips. The shortest real episodes have over 200)
static int in_range(double v, int most) { return v >= 0 && v <= most ? (int)v : 0; }
// Made small: a line for each (its name, its other name, year, episodes, genres, picture, how popular, its newest
// age there, its categories, how long its longest episode is; "!" for the genres of one that's never to be shown), after a line of the categories'
// names, malloc'd. NULL: it isn't the catalogue, or no memory
char *lv_hdb_pack(const char *js, int *count) {
  enum { TAGS = 2048 };
  *count = 0;
  const char *t = strstr(js, "\"tags\":["), *p = strstr(js, "\"rows\":[");
  if (!t || !p || p < t) return NULL;
  t += 7;
  Json jt;
  const char *te = strstr(t, "],");
  if (!te || te > p || json_parse(&jt, t, (size_t)(te + 1 - t))) return NULL;
  unsigned char *kind = calloc(TAGS, 1); // (1: a never-shown word; 2: worth saying)
  short *place = calloc(TAGS, sizeof *place);  // (in the line of names; -1: not one to be named)
  int named = 0; size_t cap = 1 << 18, n = 1;
  char *out = malloc(cap);
  if (out) out[0] = '#';
  char (*name)[24] = calloc(TAGS, sizeof *name), s[256], g[80];
  int nt = 0;
  for (int x = kind && name && place && out && jt.n ? json_at(&jt, 0, 0) : -1; x >= 0 && nt < TAGS; x = json_next(&jt, 0, x), nt++) {
    json_str(&jt, x, s, sizeof s);
    kind[nt] = lv_never_name(s) ? 1 : told(s) ? 2 : 0;
    place[nt] = -1;
    if (kind[nt] != 1 && s[0] && n + 300 < cap) {
      char one[48]; lv_text_put(one, sizeof one, s);
      const char *as = tag_name(one);
      // (there already, under this name?)
      int at = 0; const char *p_ = out + 1, *end = out + n;
      for (; p_ < end; at++) { const char *q = ++p_; while (p_ < end && *p_ != '\t') p_++; if ((size_t)(p_ - q) == strlen(as) && !memcmp(q, as, (size_t)(p_ - q))) break; }
      if (at >= named) { at = named++; n += (size_t)sprintf(out + n, "\t%s", as); }
      place[nt] = (short)at;
    }
    if (kind[nt] == 2) lv_text_put(name[nt], sizeof name[nt], s);
  }
  json_free(&jt);
  if (out) out[n++] = '\n';
  int newest = 0, year = 0; // (the day the last one came, and its latest year: what "new" goes by, whatever day it is here)
  for (const char *q = p; (q = strstr(q, "?v=")); q += 3) { const int d = put_there(q); if (d > newest) newest = d; }
  for (const char *q = p; (q = strstr(q, "\"y\":")); q += 4) { const int y = atoi(q + 4); if (y > year && y < 2200) year = y; }
  for (p += 8; nt && out && *p; ) {
    while (*p == ',' || *p == ' ' || *p == '\n') p++;
    if (*p != '{') break;
    const char *e = p; // (to its end: a brace in a name isn't one)
    int depth = 0, in = 0;
    for (; *e; e++) {
      if (in) { if (*e == '\\' && e[1]) e++; else if (*e == '"') in = 0; }
      else if (*e == '"') in = 1;
      else if (*e == '{') depth++;
      else if (*e == '}' && !--depth) break;
    }
    if (!*e) break; // (cut short)
    Json j;
    if (!json_parse(&j, p, (size_t)(e + 1 - p))) {
      char slug[200], path[200], title[200];
      json_gs(&j, 0, "t", s, sizeof s); lv_unent(s); lv_text_put(title, sizeof title, s);
      int bad = lv_never_name(s), ng = 0;
      json_gs(&j, 0, "s", s, sizeof s); lv_text_put(slug, sizeof slug, s);
      json_gs(&j, 0, "a", s, sizeof s); lv_text_put(path, sizeof path, s);
      const int there = put_there(path);
      if (path[0] != '/' || (!strstr(path, "/poster.") && !strstr(path, "/cover.")) || strpbrk(path, " \"<>")) path[0] = 0; // (a still of an episode isn't one)
      g[0] = 0;
      char in_[560]; int inn = 0, nin = 0; short had[100];
      in_[0] = 0;
      const int l = json_get(&j, 0, "g");
      if (l >= 0 && j.t[l].type == J_ARR) for (int x = json_at(&j, l, 0); x >= 0; x = json_next(&j, l, x)) {
        const int k = (int)json_num(&j, x);
        if (k < 0 || k >= nt) continue;
        if (place[k] >= 0 && nin < 100) { int is = 0; for (int i = 0; i < nin; i++) is |= had[i] == place[k]; if (!is) { had[nin++] = place[k]; inn += snprintf(in_ + inn, sizeof in_ - (size_t)inn, "%d ", place[k]); } }
        if (kind[k] == 1) bad = 1; else if (kind[k] == 2) lv_text_genre(g, sizeof g, name[k], &ng);
      }
      if (n + 1500 > cap) { char *m = realloc(out, cap += cap / 2); if (!m) { json_free(&j); free(out); out = NULL; break; } out = m; }
      if (title[0]) { n += (size_t)snprintf(out + n, cap - n, "%s\t%s\t%d\t%d\t%s\t%s\t%d\t%d\t%s\t%d\n", title, slug, in_range(json_gn(&j, 0, "y"), 2200), in_range(json_gn(&j, 0, "e"), 999), bad ? "!" : g, path,
                                        json_get(&j, 0, "p") >= 0 ? in_range(json_gn(&j, 0, "p"), 30000) : 30000, there && json_gn(&j, 0, "y") >= year - 1 ? newest - there + 1 : 0, bad ? "" : in_, longest(&j, json_get(&j, 0, "d"))); ++*count; } // (an old show that has just been put there isn't a new one)
      json_free(&j);
    }
    p = e + 1;
  }
  free(kind); free(name); free(place);
  if (*count < 100) { free(out); return NULL; }
  return out;
}
void lv_cat_tags_free(LvCatTags *t) { free(t->name); free(t->of); memset(t, 0, sizeof *t); }
int lv_cat_has(const LvCatShow *s, int tag) { for (int k = 0; k < s->ntags; k++) if (s->tag[k] == tag) return 1; return 0; }
int lv_cat_split(char *pack, LvCatShow **out, LvCatTags *tags) {
  int n = 0, most = 0, nof = 0;
  memset(tags, 0, sizeof *tags);
  for (const char *p = pack; (p = strchr(p, '\n')); p++) most++;
  LvCatShow *l = *out = calloc((size_t)most + 1, sizeof *l);
  if (!l) return 0;
  // the categories' names, in the first line; then how many places in all its shows' lists take, at the most
  char *p = pack;
  if (*p == '#') {
    int names = 0; size_t room = 0;
    char *e = strchr(p, '\n');
    if (!e) return 0;
    for (char *c = p; c < e; c++) names += *c == '\t';
    for (const char *c = e; *c; c++) room += *c == ' ';
    if (names > 2048) names = 2048;
    tags->name = calloc((size_t)names + 1, sizeof *tags->name);
    tags->of = malloc((room + 1) * sizeof *tags->of);
    if (!tags->name || !tags->of) { lv_cat_tags_free(tags); return 0; }
    *e = 0;
    for (char *c = strchr(p, '\t'); c && tags->n < names; ) { *c++ = 0; tags->name[tags->n++] = c; c = strchr(c, '\t'); }
    p = e + 1;
    // (a name that mustn't be there: it's nobody's)
    for (int k = 0; k < tags->n; k++) if (lv_never_name(tags->name[k])) tags->name[k] = "";
    most = (int)(room > 32000000 ? 32000000 : room); // (from here on: the places left)
  } else most = 0;
  int left = most, lines = 0;
  for (const char *c = p; (c = strchr(c, '\n')); c++) lines++;
  for (char *next; p && *p && n < lines; p = next) {
    char *f[11];
    int k = 0;
    if ((next = strchr(p, '\n'))) *next++ = 0;
    for (char *c = p; k < 11; ) { f[k++] = c; if (!(c = strchr(c, '\t'))) break; *c++ = 0; }
    if ((k < 9 || k > 11) || !f[0][0] || !strcmp(f[4], "!") || lv_never_name(f[0])) continue;
    const int rank = atoi(f[6]), days = atoi(f[7]);
    LvCatShow *s = &l[n];
    *s = (LvCatShow){f[0], f[1], f[4], f[5], (short)in_range(atoi(f[2]), 2200), (short)in_range(atoi(f[3]), 999), (short)(rank < 0 || rank > 30000 ? 30000 : rank), (short)in_range(days, 30000), (short)(k == 10 ? in_range(atoi(f[9]), 30000) : 0), NULL, 0};
    s->alt = s->banner = s->story = s->by = "";
    if (k == 11) { s->banner = f[9]; s->story = f[10]; } // (its own: lv_jav_join's)
    if (tags->of) {
      int bad = 0;
      s->tag = tags->of + nof;
      for (char *c = f[8], *e; *c && left > 0; c = e) { const long t = strtol(c, &e, 10); if (e == c) break; if (*e == ' ') e++; if (t < 0 || t >= tags->n) continue; if (!tags->name[t][0]) { bad = 1; break; } tags->of[nof++] = (short)t; s->ntags++; left--; }
      if (bad) continue;
    }
    n++;
  }
  return n;
}
void lv_cat_poster(const LvCatShow *s, int width, char *out, size_t cap) {
  if (!cap) return;
  if (!s->poster[0] || (size_t)snprintf(out, cap, "%s/i/%d%s", LV_HDB, width, s->poster) >= cap) out[0] = 0;
}
int lv_cat_search(const LvCatShow *s, int n, const char *words, int *out, int most) {
  char w[128], t[256];
  int got = 0;
  short score[256];
  if (most > 256) most = 256;
  lv_name_plain(words, w, sizeof w);
  if (!w[0]) return 0;
  for (int k = 0; k < n; k++) {
    lv_name_plain(s[k].title, t, sizeof t);
    // (each word begins one of the name's: the name's beginning counts most, then how popular it is)
    int all = 1;
    for (const char *p = w; all && *p; ) {
      const size_t l = strcspn(p, " ");
      all = 0;
      for (const char *q = t; !all && *q; ) { all = !strncmp(q, p, l); q += strcspn(q, " "); while (*q == ' ') q++; }
      p += l; while (*p == ' ') p++;
    }
    float a = 0;
    if (!all && strlen(w) >= 5 && (a = lv_show_alike(w, t)) < 0.75f) continue; // (a letter or two wrong)
    if (!all && strlen(w) < 5) continue;
    const int sc = (all ? strncmp(t, w, strlen(w)) ? 10000 : 0 : 20000) + s[k].rank / 4;
    int at = got;
    while (at && score[at - 1] > sc) at--;
    if (at >= most) continue;
    const int keep = got < most ? got : most - 1;
    memmove(score + at + 1, score + at, (size_t)(keep - at) * sizeof *score); memmove(out + at + 1, out + at, (size_t)(keep - at) * sizeof *out);
    score[at] = (short)sc; out[at] = k;
    got = keep + 1;
  }
  return got;
}

// ---------- its episodes, on a video site ----------
int lv_show_words(const char *title, int nth, char *out, size_t cap) {
  char key[128];
  int ep, words = 1;
  if (!cap) return 0;
  out[0] = 0;
  if (!lv_show_key(title, 0, key, sizeof key, &ep)) return 0;
  bare_name(key);
  for (const char *c = key; *c; c++) words += *c == ' ';
  if (nth == 1) { // (its first three words: a long name is often cut short, or spelled another way further on)
    if (words < 4) nth = 2;
    else for (int k = 0, i = 0; key[i]; i++) if (key[i] == ' ' && ++k == 3) { key[i] = 0; break; }
  } else if (nth == 2 && words < 4) return 0; // (it was the second)
  if (nth == 2) { // (its longest word)
    size_t at = 0, len = 0;
    for (size_t i = 0; key[i]; ) { const size_t l = strcspn(key + i, " "); if (l > len) { at = i; len = l; } i += l; while (key[i] == ' ') i++; }
    if (words < 2 || len < 5) return 0;
    memmove(key, key + at, len); key[len] = 0;
  }
  if (nth < 0 || nth > 2 || strlen(key) >= cap) return 0;
  strcpy(out, key);
  return 1;
}
// (how much the post is the show's, by one of its names; *ep: which episode, 0 it doesn't say)
static float is_episode(const char *name, const char *post, int *ep) {
  char k[128], a[256], b[256];
  float best = 0;
  *ep = 0;
  for (int bare = 1; bare >= 0 && best < LV_SHOW_SAME; bare--) {
    int e;
    const float x = lv_show_key(post, bare, k, sizeof k, &e) ? lv_show_alike(name, k) : 0;
    if (x > best) { best = x; *ep = e; }
  }
  // ("some show 2 what happens in it, at length")
  lv_name_plain(name, a, sizeof a); lv_name_plain(post, b, sizeof b);
  bare_name(a);
  const size_t n = strlen(a);
  if (best < 0.95f && n >= 8 && !strncmp(a, b, n) && b[n] == ' ') {
    const char *w = b + n + 1;
    if (!strncmp(w, "episode ", 8)) w += 8;
    const size_t l = strcspn(w, " ");
    if (lv_name_num(w, l)) { best = 0.95f; *ep = atoi(w); }
  }
  return best;
}
int lv_show_search(const char *title, const char *alts, int k, char *out, size_t cap) {
  char had[16][128], name[160], w[128];
  int n = 0;
  for (int nth = 0; nth < 3; nth++) for (int a = -1; a < 6 && n < 16; a++) {
    if (a >= 0 && !lv_alt_name(alts, a, name, sizeof name)) break;
    if (nth == 2 && a > 0) break; // (one word of the two names it's best known by)
    if (!lv_show_words(a < 0 ? title : name, nth, w, sizeof w)) continue;
    int seen = 0;
    for (int i = 0; i < n; i++) seen |= !strcmp(had[i], w);
    if (seen) continue;
    if (n == k) { snprintf(out, cap, "%s", w); return 1; }
    strcpy(had[n++], w);
  }
  return 0;
}
int lv_source_worth(int ms, int kbps, int has) {
  if (!ms && !kbps) return 1;
  if (ms < 0 || kbps < 0) return 0;
  const int quick = ms > 9000 ? 0 : (9000 - ms) / 300, v = (kbps > 2000 ? 2000 : kbps) / 250; // (steps: as fast as each other, they stay as they were)
  // (a video's speed counts less the more there is of it: past what plays without a stop, it's having the title that counts)
  return (2 + quick + 800 * v / (v + 2)) * (has < 1 ? 30 : has > 100 ? 100 : has);
}
int lv_dub_named(const LvPost *p) {
  static const char *const DUB[] = {"dub", "dubs", "dubbed", "dubbing", "dublado", "dublada", "doblado", "doblada", "doblaje", "synchro", "doppiato"};
  const char *const in[] = {p->tags, p->page ? strstr(p->page, "://") : NULL};
  for (int k = 0; k < 2; k++) for (const char *c = in[k]; c && *c; ) {
    while (*c && !isalpha((unsigned char)*c)) c++;
    size_t n = 0;
    while (isalpha((unsigned char)c[n])) n++;
    for (size_t j = 0; n && j < sizeof DUB / sizeof *DUB; j++) if (strlen(DUB[j]) == n && !strncasecmp(c, DUB[j], n)) return 1;
    c += n;
  }
  return 0;
}
int lv_episode_rank(const LvPost *p, int others) {
  const int l = lv_post_lines(p);
  return p->dub ? LV_EP_DUB : lv_post_brief(p) ? LV_EP_BRIEF : p->sized == 3 ? LV_EP_GONE : p->ready < 0 ? LV_EP_LATE : l >= 1080 || p->sized == 4 || (!l && p->sized != 2 && others) ? LV_EP_BIG : LV_EP_GOOD;
}
int lv_show_episodes(const char *title, const char *alt, LvPost *p, int n, int *ep) {
  char name[320];
  float best = 0, *s = calloc((size_t)n + 1, sizeof *s);
  for (int k = 0; s && k < n; k++) {
    lv_post_name(&p[k], name, sizeof name);
    int e, e2 = 0;
    float a = is_episode(title, name, &e);
    char other[160];
    for (int i = 0; a < 0.999f && lv_alt_name(alt, i, other, sizeof other); i++) { const float b = is_episode(other, name, &e2); if (b > a) { a = b; e = e2; } }
    if (lv_dub_named(&p[k])) a = 0; // (never one that's dubbed, nor in place of the original beside it)
    s[k] = a; ep[k] = e > 0 && e < 1000 ? e : 1; // (one that doesn't say is the first)
    if (a > best) best = a;
  }
  // (the show itself, when it's there, not another one that begins with its name)
  const float least = best >= 0.999f ? 0.94f : LV_SHOW_SAME;
  int kept = 0;
  for (int k = 0; k < n; k++) {
    int ok = s && s[k] >= least;
    for (int j = 0; ok && j < kept; j++) if (ep[j] == ep[k]) ok = 0; // (the first of two)
    if (!ok) { lv_post_let(&p[k]); continue; }
    const LvPost q = p[k];
    const int e = ep[k];
    int at = kept++;
    if (k != at) memset(&p[k], 0, sizeof p[k]);
    for (; at && ep[at - 1] > e; at--) { p[at] = p[at - 1]; ep[at] = ep[at - 1]; }
    p[at] = q; ep[at] = e;
  }
  free(s);
  return kept;
}
int lv_hmama_show_page(const char *html, const char *title, const char *alt, char *url, size_t cap) {
  static const char CARD[] = "<article class=\"series-card\">";
  char s[512], w[160];
  float best = LV_SHOW_SAME - 0.0001f;
  url[0] = 0;
  for (const char *p = strstr(html, CARD); p; ) {
    const char *next = strstr(p + 1, CARD), *end = next ? next : p + strlen(p), *t = strstr(p, "class=\"sc-title\""), *h = strstr(p, "href=\"" LV_HMAMA "/tvshows/");
    float sc = 0;
    if (t && t < end && inner(t, end, "<a ", s, sizeof s)) { sc = better(title, s, sc); for (int i = 0; lv_alt_name(alt, i, w, sizeof w); i++) sc = better(w, s, sc); }
    if (inner(p, end, "class=\"sc-alt\"", s, sizeof s)) { sc = better(title, s, sc); for (int i = 0; lv_alt_name(alt, i, w, sizeof w); i++) sc = better(w, s, sc); }
    if (sc > best && h && h < end) {
      h += 6;
      const size_t n = strcspn(h, "\"");
      if (n < cap && strcspn(h, " \t\r\n<>'") >= n) { memcpy(url, h, n); url[n] = 0; best = sc; }
    }
    p = next;
  }
  return url[0] ? 0 : -1;
}

// ---------- pictures from elsewhere ----------
// ("https://hstream.moe/hentai/some-show-2" and "https://hentaiocean.com/watch/some-show-2", an episode's page;
//  "https://hentaimama.io/tvshows/some-show/", a show's; "https://hentaiworld.tv/videos/some-show-episode-2" and
//  "https://hentaiplay.net/some-show-episode-2-english/", whose still's address is told in the list itself. A name's small letters, digits and dashes: nothing else goes into an address)
static size_t pic_name(const char *p) { size_t n = 0; while (islower((unsigned char)p[n]) || isdigit((unsigned char)p[n]) || p[n] == '-') n++; return n; }
// What a name says of its episode, taken off it: "some-show-episode-2-english" (or, with last, "some-show-2"). *n: how long the show's name is then
static int pic_episode(const char *p, size_t *n, int last) {
  size_t k = *n, d;
  if (last) { // (the last number's the episode's)
    d = k;
    while (d && isdigit((unsigned char)p[d - 1])) d--;
    if (d < 2 || p[d - 1] != '-' || k - d < 1 || k - d > 3) return 0;
    *n = d - 1;
    return atoi(p + d);
  }
  int ep = 0;
  for (size_t j = 2; j + 9 < k; j++) if (!strncmp(p + j, "-episode-", 9) && isdigit((unsigned char)p[j + 9])) { ep = atoi(p + j + 9); k = j; break; }
  if (k > 11 && !strncmp(p + k - 9, "-season-1", 9)) k -= 9; // (a show's first is the show)
  *n = k;
  return ep;
}
static int pic_line(const void *a, const void *b) { // ("some-show 0002 address": by the show, then the episode; the later of two the same, last)
  const char *p = *(char *const *)a, *q = *(char *const *)b;
  const int c = strncmp(p, q, 400);
  return c ? c : (p > q) - (p < q);
}
char *lv_pics_pack(const char *xml, int *count) {
  // (own: its pictures' addresses stand in the list, the first after the page's)
  static const struct { const char *from; char last, own; } LIST[] = {{"<loc>" LV_HSTREAM "/hentai/", 1, 0}, {"<loc>" LV_HMAMA "/tvshows/", 0, 0}, {"<loc>" LV_HOCEAN "/watch/", 1, 0},
                                                                      {"<loc>" LV_HWORLD "/videos/", 0, 1}, {"<loc>" LV_HPLAY "/", 0, 1}};
  *count = 0;
  size_t w = 0;
  while (w < sizeof LIST / sizeof *LIST && !strstr(xml, LIST[w].from)) w++;
  if (w == sizeof LIST / sizeof *LIST) return NULL;
  const char *const from = LIST[w].from;
  const size_t fl = strlen(from), room = LIST[w].own ? 312 : 112;
  int most = 0;
  for (const char *p = xml; (p = strstr(p, from)); p += fl) most++;
  char **l = malloc((size_t)most * sizeof *l), *text = malloc((size_t)most * room + 1);
  if (!l || !text) { free(l); free(text); return NULL; }
  int n = 0; size_t at = 0;
  for (const char *p = xml; n < most && (p = strstr(p, from)); ) { // ("some-show 0002": sorted, a show's episodes stand together)
    p += fl;
    size_t k = pic_name(p); int ep = 0;
    if (w && p[k] != '<' && p[k] != '/') continue; // (another kind of page, or a name with something odd in it)
    if (LIST[w].last && !(ep = pic_episode(p, &k, 1)) && !w) continue;
    if (LIST[w].own) ep = pic_episode(p, &k, 0);
    if (k < 2 || k >= 96) continue;
    const char *u = ""; size_t ul = 0;
    if (LIST[w].own) {
      static const char *const TAG[] = {"<video:thumbnail_loc>", "<image:loc>"};
      const char *end = strstr(p, "<loc>");
      if (!end) end = p + strlen(p);
      for (int j = 0; j < 2 && !ul; j++) if ((u = strstr(p, TAG[j])) && u < end) { u += strlen(TAG[j]); ul = strcspn(u, "< \t\r\n\"'\\"); }
      if (!ul || ul >= 200 || u[ul] != '<' || strncmp(u, "https://", 8)) continue;
    }
    l[n++] = text + at;
    at += (size_t)sprintf(text + at, "%.*s %04d%s%.*s", (int)k, p, ep, ul ? " " : "", (int)ul, u) + 1;
  }
  qsort(l, (size_t)n, sizeof *l, pic_line);
  char *out = n ? malloc((size_t)n * room + 1) : NULL;
  size_t o = 0;
  for (int k = 0; out && k < n; ) {
    const size_t nl = strcspn(l[k], " ");
    unsigned eps = 0; int j = k;
    for (; j < n && !strncmp(l[j], l[k], nl + 1); j++) { const int e = atoi(l[j] + nl + 1); if (e >= 1 && e <= 32) eps |= 1u << (e - 1); }
    char say[128]; snprintf(say, sizeof say, "%.*s", (int)nl, l[k]); for (char *c = say; *c; c++) if (*c == '-') *c = ' ';
    const char *u = strchr(l[k] + nl + 1, ' '); // (its first episode's)
    if (!lv_never_name(say)) { o += (size_t)sprintf(out + o, "%.*s %x%s\n", (int)nl, l[k], eps, u ? u : ""); (*count)++; } // (never shown, wherever it's from)
    k = j;
  }
  free(l); free(text);
  if (!*count) { free(out); return NULL; }
  return out;
}
int lv_pics_own(const char *pack, const char *name, char *out, size_t cap) {
  const size_t l = strlen(name);
  if (cap) out[0] = 0;
  for (const char *p = pack; p && *p && l; ) {
    const size_t n = strcspn(p, "\n");
    if (n > l && !strncmp(p, name, l) && p[l] == ' ') {
      const char *u = memchr(p + l + 1, ' ', n - l - 1);
      if (!u || (size_t)(p + n - ++u) >= cap) return 0;
      memcpy(out, u, (size_t)(p + n - u)); out[p + n - u] = 0;
      return 1;
    }
    p += n; if (*p) p++;
  }
  return 0;
}
int lv_pics_find(const char *pack, const char *slug, const char *title, const char *alt, char *name, size_t cap, unsigned *eps) {
  char w[4][160], pl[4][160];
  int nw = 0;
  if (cap) name[0] = 0;
  *eps = 0;
  if (!pack || !cap) return 0;
  if (title && title[0]) { snprintf(w[nw], sizeof w[0], "%s", title); nw++; }
  for (int k = 0; nw < 4 && lv_alt_name(alt, k, w[nw], sizeof w[0]); k++) nw++;
  for (int k = 0; k < nw; k++) lv_name_plain(w[k], pl[k], sizeof pl[k]);
  const size_t sl = slug ? strlen(slug) : 0;
  const char *at = NULL; size_t al = 0;
  float best = LV_SHOW_SAME - 0.0001f;
  for (const char *p = pack; *p; ) {
    const size_t n = strcspn(p, " \n"), l = strcspn(p, "\n");
    if (sl && n == sl && !strncmp(p, slug, n)) { at = p; al = n; break; }
    if (n >= 2 && n < 96) {
      char s[96]; memcpy(s, p, n); s[n] = 0;
      for (char *c = s; *c; c++) if (*c == '-') *c = ' ';
      for (int k = 0; k < nw; k++) {
        // (only one with a word in common is looked at closely)
        int same = 0;
        for (const char *c = pl[k]; *c && !same; ) { const size_t m = strcspn(c, " "); if (m >= 4) { char q[32]; snprintf(q, sizeof q, "%.*s", (int)m, c); same = strstr(s, q) != NULL; } c += m; if (*c) c++; }
        if (!same && strlen(pl[k]) >= 12) continue;
        const float sc = lv_show_alike(w[k], s);
        if (sc > best) { best = sc; at = p; al = n; }
      }
    }
    p += l; if (*p) p++;
  }
  if (!at || al >= cap) return 0;
  memcpy(name, at, al); name[al] = 0;
  *eps = at[al] == ' ' ? (unsigned)strtoul(at + al + 1, NULL, 16) : 0;
  return 1;
}
void lv_pics_url(int what, const char *name, int ep, char *out, size_t cap) {
  if (!cap) return;
  char no[16] = "";
  if (ep > 0) snprintf(no, sizeof no, "-%d", ep);
  const int n = what == LV_PIC_WIDE ? snprintf(out, cap, "%s/images/hentai/%s/gallery-ep-%d-0-thumbnail.webp", LV_HSTREAM, name, ep)
              : what == LV_PIC_OCEAN ? snprintf(out, cap, "%s/thumbnail/%s%s.webp", LV_HOCEAN, name, no)
              : what == LV_PIC_TALL ? snprintf(out, cap, "%s/images/hentai/%s/cover-ep-%d.webp", LV_HSTREAM, name, ep) : snprintf(out, cap, "%s/tvshows/%s/", LV_HMAMA, name);
  if (n < 0 || (size_t)n >= cap || !name[0] || name[pic_name(name)]) out[0] = 0;
}
void lv_pics_hmama(const char *html, char *wide, size_t wcap, char *tall, size_t tcap) {
  static const char THUMB[] = "class=\"dt-se-thumb\"><img src=\"", OG[] = "property=\"og:image\" content=\"", UP[] = LV_HMAMA "/wp-content/uploads/";
  for (int k = 0; k < 2; k++) {
    const char *from = k ? OG : THUMB, *p = strstr(html, from);
    char *out = k ? tall : wide; const size_t cap = k ? tcap : wcap;
    if (cap) out[0] = 0;
    if (!p || strncmp(p += strlen(from), UP, sizeof UP - 1)) continue;
    const size_t n = strcspn(p, "\"' \t\r\n<>\\");
    if (p[n] == '"' && n < cap) { memcpy(out, p, n); out[n] = 0; }
  }
}
int lv_still_worth(const char *site) {
  static const char *const WIDE[] = {"Hentai Moon", "HentaiMama", "HentaiPlay", "HentaiSea", "Hentai Uncensored", "HentaiCity"}, *const NOT[] = {"MioHentai", "HentaiWorld", "HentaiPRN", "HentaiOcean", "Debrid"};
  for (size_t k = 0; k < sizeof WIDE / sizeof *WIDE; k++) if (!strcmp(site, WIDE[k])) return 2;
  for (size_t k = 0; k < sizeof NOT / sizeof *NOT; k++) if (!strcmp(site, NOT[k])) return 0;
  return 1;
}
static const char *stills_line(const char *all, const char *slug) { // (just after its name)
  const size_t l = strlen(slug);
  for (const char *p = all; p && *p && l; ) {
    if (!strncmp(p, slug, l) && p[l] == '\t') return p + l;
    p = strchr(p, '\n'); if (p) p++;
  }
  return NULL;
}
char *lv_stills_show(const char *all, const char *slug) {
  const char *p = stills_line(all, slug);
  if (!p) return NULL;
  const size_t l = strlen(slug), n = l + strcspn(p, "\r\n");
  char *o = malloc(n + 1);
  if (o) { memcpy(o, p - l, n); o[n] = 0; }
  return o;
}
int lv_stills_get(const char *all, const char *slug, int ep, char *out, size_t cap) {
  if (cap) out[0] = 0;
  for (const char *p = stills_line(all, slug); p && *p == '\t'; ) {
    char *e;
    const long k = strtol(p + 1, &e, 10);
    const size_t n = strcspn(p + 1, "\t\r\n");
    if (k == ep && *e == ' ' && !strncmp(e + 1, "https://", 8)) {
      const size_t l = n - (size_t)(e - p);
      if (l >= cap) return 0;
      memcpy(out, e + 1, l); out[l] = 0;
      return 1;
    }
    p += 1 + n;
  }
  return 0;
}
char *lv_stills_put(const char *all, const char *slug, const LvStill *s, int n, int most) {
  const size_t was = all ? strlen(all) : 0;
  size_t cap = was + strlen(slug) + 3, at = 0;
  for (int k = 0; k < n; k++) cap += strlen(s[k].url) + 14;
  char *o = malloc(cap);
  if (!o) return NULL;
  int shows = 0;
  if (n > 0 && slug[0] && !slug[strcspn(slug, "\t\r\n")]) {
    const size_t from = at;
    int has = 0;
    at += (size_t)sprintf(o + at, "%s", slug);
    for (int k = 0; k < n; k++) if (s[k].ep > 0 && !strncmp(s[k].url, "https://", 8) && !s[k].url[strcspn(s[k].url, " \t\r\n")]) { at += (size_t)sprintf(o + at, "\t%d %s", s[k].ep, s[k].url); has = 1; }
    if (has) { o[at++] = '\n'; shows = 1; } else at = from;
  }
  const char *const old = stills_line(all, slug);
  for (const char *p = all; p && *p && shows < most; ) {
    const char *e = strchr(p, '\n'); const size_t l = e ? (size_t)(e + 1 - p) : strlen(p);
    if (!(old && old > p && old < p + l)) { memcpy(o + at, p, l); at += l; if (!e) o[at++] = '\n'; shows++; }
    p += l;
  }
  o[at] = 0;
  return o;
}
void lv_pics_line(char *out, size_t cap, const char *key, const LvShowPics *p, int day) {
  snprintf(out, cap, "%s\t%d\t%s\t%x\t%s\t%d\t%s\t%d\n", key, day, p->name, p->eps, p->wide, p->ww, p->tall, p->ocean);
}
int lv_pics_unline(const char *line, char *key, size_t cap, LvShowPics *p, int *day) {
  char f[8][200];
  int n = 0;
  memset(p, 0, sizeof *p);
  for (const char *c = line; n < 8; n++) {
    const size_t l = strcspn(c, "\t\r\n");
    if (l >= sizeof f[0]) return 0;
    memcpy(f[n], c, l); f[n][l] = 0;
    c += l;
    if (*c != '\t') { n++; break; }
    c++;
  }
  if (n == 7) strcpy(f[7], "0"); // (as it was written before HentaiOcean and the others were asked: one hstream.moe has stays, the rest are looked for again)
  if (n < 7 || (n == 7 && !f[2][0]) || strlen(f[0]) < 3 || strlen(f[0]) >= cap || strlen(f[2]) >= sizeof p->name || f[2][pic_name(f[2])]) return 0;
  strcpy(key, f[0]); *day = atoi(f[1]); strcpy(p->name, f[2]); p->eps = (unsigned)strtoul(f[3], NULL, 16);
  lv_text_url(p->wide, sizeof p->wide, f[4]); p->ww = (short)atoi(f[5]); lv_text_url(p->tall, sizeof p->tall, f[6]);
  p->ocean = f[7][0] == '1';
  return 1;
}

// ---------- kept ----------
void lv_show_line(char *out, size_t cap, const char *key, const LvShow *s, int day) {
  snprintf(out, cap, "%s\t%d\t%d\t%d\t%d\t%d\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n", key, day, s->id, s->year, s->episodes, s->score, s->title, s->genres, s->poster, s->banner, s->alt, s->story, s->site);
}
int lv_show_unline(const char *line, char *key, size_t cap, LvShow *s, int *day) {
  enum { F = 13 }; // (the last isn't in those kept before there were logos)
  char f[F][440];
  int n = 0;
  memset(s, 0, sizeof *s);
  for (const char *c = line; n < F; n++) {
    const size_t l = strcspn(c, "\t\r\n");
    if (l >= sizeof f[0]) return 0;
    memcpy(f[n], c, l); f[n][l] = 0;
    c += l;
    if (*c != '\t') { n++; break; }
    c++;
  }
  if (n < F - 1 || strlen(f[0]) < 3 || strlen(f[0]) >= cap) return 0;
  strcpy(key, f[0]);
  *day = atoi(f[1]); s->id = atoi(f[2]); s->year = atoi(f[3]); s->episodes = atoi(f[4]); s->score = atoi(f[5]);
  lv_text_put(s->title, sizeof s->title, f[6]); lv_text_put(s->genres, sizeof s->genres, f[7]); lv_text_url(s->poster, sizeof s->poster, f[8]); lv_text_url(s->banner, sizeof s->banner, f[9]);
  lv_text_put(s->alt, sizeof s->alt, f[10]); lv_text_put(s->story, sizeof s->story, f[11]);
  if (n == F && strlen(f[12]) < sizeof s->site && lv_logo_page(f[12])) strcpy(s->site, f[12]);
  if (s->id > 0 && !s->title[0]) return 0;
  return 1;
}
