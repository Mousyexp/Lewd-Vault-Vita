#include "jav.h"
#include "json.h"
#include "names.h"
#include "vault.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// (the studios' labels with whole films on Eporner, December 2026: from 5 to 90 of each that anybody can watch)
const char *const LV_JAV_LABEL[LV_JAV_LABELS + 1] = {"SSIS", "SONE", "IPX", "IPZZ", "MIDV", "JUQ", "JUL", "MIAA", "PRED", "ABP", "CAWD", "MIDE", "SSNI", "HMN", "DASS", "MEYD", "ROE", "NSPS", "SNOS", "FSDSS", "WAAA", "STARS", "START", "ABW"};

// ---------- a code ----------
static int up(int c) { return toupper((unsigned char)c); }
static int word_is(const char *w, size_t n, const char *const *list) { for (; *list; list++) if (strlen(*list) == n) { size_t k = 0; while (k < n && up(w[k]) == up((*list)[k])) k++; if (k == n) return 1; } return 0; }
// (the next one from p on: where it ends, or NULL)
static const char *code_next(const char *text, const char *p, char *out) {
  static const char *const NOT[] = {"HD", "FHD", "UHD", "SD", "MP", "VR", "PPV", "FC", "JAV", "TOP", "PART", "VOL", "EP", "NO", "NR", "CD", "DVD", "XXX", "HEVC", "AVC", "AAC", "FPS", "BIT", "KBPS", "CRF", "DISC", "SCENE", "AND", "THE", "OVER", "AGE", "PAGE",
                                    "JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUNE", "JUL", "JULY", "AUG", "SEP", "SEPT", "OCT", "NOV", "DEC", "IN", "ON", "OF", "AT", "TO", "BY", "WITH", "FOR", NULL};
  for (; *p; p++) {
    if (!isalpha((unsigned char)*p) || (p > text && isalnum((unsigned char)p[-1]))) continue;
    size_t l = 0, all = 1;
    while (isalpha((unsigned char)p[l])) all &= isupper((unsigned char)p[l++]) != 0;
    const char *d = p + l;
    if (l >= 2 && l <= 6) {
      const int joined = isdigit((unsigned char)*d), dash = *d == '-' || *d == '_', label = word_is(p, l, LV_JAV_LABEL);
      if (dash || *d == ' ') d++;
      size_t n = 0, z = 0;
      while (isdigit((unsigned char)d[n])) n++;
      while (z + 1 < n && d[z] == '0') z++;
      const size_t m = n - z; // (without what it's filled up with)
      // (what may follow it: nothing, or "C", "CH", "UC": with subtitles)
      const char *e = d + n;
      size_t t = 0;
      while (isalpha((unsigned char)e[t])) t++;
      const int ends = !t || (t == 1 && up(*e) == 'C') || (t == 2 && up(e[1]) == 'C') || (t == 2 && up(*e) == 'C' && up(e[1]) == 'H');
      // (with a dash it's one in any case; without: a label that's known, or in capitals and three figures at least. "JUL 2024" is a month)
      const int is = n >= (dash ? 2 : 3) && m <= 4 && n <= 5 && ends && (dash ? !word_is(p, l, NOT) || (label && n == 3) : (label && !(*d >= '1' && n == 4 && !joined && word_is(p, l, NOT))) || (all && l >= 3 && !word_is(p, l, NOT) && n <= 3));
      if (is) {
        size_t o = 0;
        for (size_t k = 0; k < l; k++) out[o++] = (char)up(p[k]);
        out[o++] = '-';
        for (size_t k = m; k < 3; k++) out[o++] = '0';
        memcpy(out + o, d + z, m); out[o + m] = 0;
        return e;
      }
    }
    p += l - 1;
  }
  return NULL;
}
int lv_jav_code(const char *text, char *out) { out[0] = 0; return code_next(text, text, out) != NULL; }
int lv_jav_same(const char *text, const char *code) {
  const size_t l = strcspn(code, "-");
  if (!l || !code[l]) return 0;
  const char *no = code + l + 1;
  no += strspn(no, "0");
  const size_t m = strlen(no);
  for (const char *p = text; *p; p++) {
    if ((p > text && isalnum((unsigned char)p[-1])) || strncasecmp(p, code, l)) continue;
    const char *d = p + l;
    if (*d == '-' || *d == '_' || *d == ' ') d++;
    d += strspn(d, "0");
    if (m && !strncmp(d, no, m) && !isdigit((unsigned char)d[m])) return 1;
  }
  return 0;
}

// ---------- never to be shown ----------
int lv_jav_never(const char *words) {
  // (each a whole word. In what a studio calls a film these stand for somebody who isn't grown up, or is played as if they weren't)
  static const char *const W[] = {"young", "younger", "youngest", "youngster", "youngsters", "youth", "youthful", "uniform", "uniforms", "sailor", "classmate", "classmates", "classroom", "campus", "homeroom", "freshman", "sophomore",
                                  "teacher", "teachers", "tutor", "tutors", "graduate", "graduates", "graduated", "graduation", "bloomer", "bloomers", "boy", "boys", "virgin", "virgins", "virginity", "cherry", "daughter", "daughters", "stepdaughter",
                                  "stepdaughters", "stepson", "stepsons", "niece", "nieces", "nephew", "nephews", "girlish", "childlike", "childish", "childhood", "grandchild", "granddaughter", "grandson", "babysitter", "nanny", "runaway", "runaways", "orphan",
                                  "adolescent", "adolescence", "innocent", "immature", "inexperienced", "unexperienced", "junior", "juniors", "college", "colleges", "university", "volleyball", "cheerleader", "cheerleaders", "underdeveloped", "tiny", "minimum", "petite", "imouto", "jailbait", "nymphet", "nymphets", "sixteen", "seventeen", "eighteen", "nineteen", "barely", "compensated", "enjo",
                                  "senpai", "kouhai", "kohai", "sensei", NULL};
  char t[4096], w[4096];
  if (lv_never_name(words) || lv_never_story(words)) return 1;
  // ("senpai's" is "senpai" and "s" here)
  size_t n_ = 0;
  for (const char *p = words; *p && n_ + 1 < sizeof w; p++) { const int a = !strncmp(p, "\xE2\x80\x99", 3) || !strncmp(p, "\xE2\x80\x98", 3); w[n_++] = a || *p == '\'' || *p == '`' ? ' ' : *p; if (a) p += 2; }
  w[n_] = 0;
  if (lv_never_name(w)) return 1;
  lv_name_plain(w, t, sizeof t);
  if (lv_name_has(t, W) || strstr(t, "little girl") || strstr(t, "small girl") || strstr(t, "small tits") || strstr(t, "flat chest") || strstr(t, "gym clothes") || strstr(t, "club activities") || strstr(t, "track and field") || strstr(t, "swim team") || strstr(t, "swim club") || strstr(t, "swimming club") || strstr(t, "in class ") || strstr(t, "summer vacation") || strstr(t, "sugar daddy") || strstr(t, "cute and funny") || strstr(t, "coming of age")) return 1;
  // (a son, a sister: his wife, a sister in law are grown ones, and it's them it's about)
  static const char *const KIN[] = {"son", "sister"};
  for (int k = 0; k < 2; k++) for (const char *p = t; (p = strstr(p, KIN[k])); p++) {
    if (p > t && p[-1] != ' ') continue;
    const char *e = p + strlen(KIN[k]);
    if (*e == 's' && (!e[1] || e[1] == ' ')) e++;
    if (*e && *e != ' ') continue;
    if (strncmp(e, " s wife", 7) && strncmp(e, " in law", 7)) return 1;
  }
  // (an age below twenty: "19 years old", "18 yo", "age 18", "18 +")
  for (const char *p = t; *p; p++) {
    if (!isdigit((unsigned char)*p) || (p > t && p[-1] != ' ')) continue;
    int n = 0, v = 0;
    while (isdigit((unsigned char)p[n]) && n < 6) v = v * 10 + p[n++] - '0';
    if (n <= 2 && v >= 1 && v < 20 && (!strncmp(p + n, " year", 5) || !strncmp(p + n, "yo", 2) || !strncmp(p + n, " yo ", 4) || !strcmp(p + n, " yo") || !strncmp(p + n, "yr", 2) || !strncmp(p + n, " yr", 3) || (p - t >= 4 && !strncmp(p - 4, "age ", 4)))) return 1;
    p += n - 1;
  }
  return 0;
}

// ---------- which there are ----------
static void ask_words(const char *in, char *out, size_t cap, char gap) { // (letters and figures; all else is a gap)
  size_t n = 0;
  for (const unsigned char *p = (const unsigned char *)in; *p && n + 4 < cap; p++) {
    if (isalnum(*p)) out[n++] = (char)*p;
    else if (*p >= 0x80) { static const char HEX[] = "0123456789ABCDEF"; out[n++] = '%'; out[n++] = HEX[*p >> 4]; out[n++] = HEX[*p & 15]; }
    else if (n && out[n - 1] != gap) out[n++] = gap;
  }
  while (n && out[n - 1] == gap) n--;
  out[n] = 0;
}
void lv_jav_films_url(const char *words, int latest, char *out, size_t cap) {
  char w[300];
  ask_words(words, w, sizeof w, '+');
  snprintf(out, cap, LV_JAV_FILMS "/api/v2/video/search/?query=%s&per_page=100&page=1&thumbsize=big&order=%s&gay=0&lq=0&format=json", w, latest ? "latest" : "most-popular");
}
static int seen_put(LvJavSeen *out, int n, int most, const char *code, double views) {
  const int v = views > 0 ? views < 2e9 ? (int)views : 2000000000 : 0;
  for (int k = 0; k < n; k++) if (!strcmp(out[k].code, code)) { if (out[k].views <= 2000000000 - v) out[k].views += v; return n; }
  if (n < most) { memset(&out[n], 0, sizeof *out); strcpy(out[n].code, code); out[n++].views = v; }
  return n;
}
int lv_jav_films_read(const char *json, size_t len, const char *label, LvJavSeen *out, int most) {
  Json j;
  if (json_parse(&j, json, len) != 0) return -1;
  const int list = json_get(&j, 0, "videos");
  int n = 0;
  if (list < 0 || j.t[list].type != J_ARR) { json_free(&j); return -1; }
  for (int k = json_at(&j, list, 0); k >= 0; k = json_next(&j, list, k)) {
    char t[400], c[LV_JAV_CODE];
    json_gs(&j, k, "title", t, sizeof t);
    if (json_gn(&j, k, "length_sec") < LV_JAV_SHORT || !lv_jav_code(t, c) || lv_jav_never(t)) continue;
    const size_t l = strcspn(c, "-");
    if (label && (strlen(label) != l || strncmp(c, label, l))) continue;
    n = seen_put(out, n, most, c, json_gn(&j, k, "views"));
  }
  json_free(&j);
  return n;
}
void lv_jav_find_url(const char *words, char *out, size_t cap) {
  char w[300];
  ask_words(words, w, sizeof w, '+');
  snprintf(out, cap, LV_JAVDB "/?post_type=movies%%2Cuncensored&s=%s", w);
}
int lv_jav_find_read(const char *html, LvJavSeen *out, int most) {
  static const char AT[] = "/movies/";
  int n = 0;
  for (const char *p = html; (p = strstr(p, AT)); ) {
    char w[40], c[LV_JAV_CODE];
    p += sizeof AT - 1;
    const size_t l = strcspn(p, "/\"'?# <");
    if (!l || l >= sizeof w || p[l] != '/' || (p[l + 1] != '"' && p[l + 1] != '\'')) continue;
    memcpy(w, p, l); w[l] = 0;
    char *d = strchr(w, '-');
    if (!d || strchr(d + 1, '-') || !lv_jav_code(w, c)) continue;
    n = seen_put(out, n, most, c, 0);
  }
  return n;
}

// ---------- a film's page ----------
void lv_jav_page_url(const char *code, char *out, size_t cap) {
  size_t n = (size_t)snprintf(out, cap, LV_JAVDB "/movies/");
  for (; *code && n + 2 < cap; code++) out[n++] = (char)tolower((unsigned char)*code);
  if (n + 1 < cap) { out[n++] = '/'; out[n] = 0; }
}
// (what's within a tag's text: entities as they're meant, one space at most, no tabs and no line ends)
static void plain(const char *p, const char *e, char *out, size_t cap) {
  size_t n = 0;
  int gap = 0;
  while (p < e && *p && n + 5 < cap) {
    if (*p == '<') { while (p < e && *p && *p != '>') p++; if (p < e && *p) p++; gap = n > 0; continue; }
    unsigned c = (unsigned char)*p++;
    if (c == '&') {
      static const struct { const char *n; char c; } E[] = {{"amp;", '&'}, {"quot;", '"'}, {"apos;", '\''}, {"lt;", '('}, {"gt;", ')'}, {"nbsp;", ' '}, {"#039;", '\''}, {"#8217;", '\''}, {"#8216;", '\''}, {"#8220;", '"'}, {"#8221;", '"'}, {"#8211;", '-'}, {"#8212;", '-'}, {"#8230;", ' '}};
      for (size_t k = 0; k < sizeof E / sizeof *E; k++) if (!strncmp(p, E[k].n, strlen(E[k].n))) { p += strlen(E[k].n); c = (unsigned char)E[k].c; break; }
    }
    if (c <= ' ') { gap = n > 0; continue; }
    if (gap) out[n++] = ' ';
    gap = 0;
    out[n++] = (char)c;
  }
  out[n] = 0;
  while (n && ((unsigned char)out[n - 1] & 0xC0) == 0x80) n--; // (no half letter at its end)
  if (n && (unsigned char)out[n - 1] >= 0xC0) { const unsigned char c = (unsigned char)out[n - 1]; const size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2; if (strlen(out + n - 1) < need) out[n - 1] = 0; }
}
static const char *field(const char *html, const char *name, const char **end) { // (what stands after "<b>Name: </b>", to its paragraph's end)
  char w[60];
  snprintf(w, sizeof w, "<b>%s", name);
  const char *p = strstr(html, w), *e = p ? strstr(p, "</b>") : NULL;
  if (!e || e - p > 60) return NULL;
  *end = strstr(e, "</p>");
  return *end ? e + 4 : NULL;
}
static void links(const char *p, const char *e, const char *kind, const char *gap, char *out, size_t cap) { // (the names of all links of that kind, "gap" between)
  size_t n = 0;
  out[0] = 0;
  while ((p = strstr(p, kind)) && p < e) {
    const char *a = strchr(p, '>'), *z = a ? strstr(a, "</a>") : NULL;
    if (!z || z > e) return;
    char w[80];
    plain(a + 1, z, w, sizeof w);
    p = z;
    if (!w[0] || n + strlen(w) + strlen(gap) + 1 > cap) continue;
    n += (size_t)snprintf(out + n, cap - n, "%s%s", n ? gap : "", w);
  }
}
static int day_of(int y, int m, int d) { // (in days since 1970)
  if (y < 1970 || y > 2100 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
  y -= m <= 2;
  const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
static int year_of(int day) { // (of such a day)
  if (day <= 0) return 0;
  const int z = day + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  return yoe + era * 400 + (mp >= 10);
}
int lv_jav_page_read(const char *html, const char *code, LvJav *o) {
  const int rank = o->rank;
  const char *e, *p = field(html, "DVD ID", &e);
  char w[1200], c[LV_JAV_CODE];
  memset(o, 0, sizeof *o);
  snprintf(o->code, sizeof o->code, "%s", code); o->rank = o->next = rank;
  if (!p) return 0;
  plain(p, e, w, sizeof w);
  if (!lv_jav_code(w, c) || strcmp(c, code)) return 0;
  // (everything it says of it, to the last word, before any of it's cut to fit)
  const char *t = field(html, "Title", &e);
  if (!t) return 0;
  plain(t, e, w, sizeof w);
  int no = lv_jav_never(w);
  if (!strncmp(w, code, strlen(code))) { const char *q = w + strlen(code); while (*q == ' ' || *q == '-') q++; if (*q) memmove(w, q, strlen(q) + 1); }
  snprintf(o->title, sizeof o->title, "%s", w);
  lv_utf8_whole(o->title);
  static const char *const SAYS[] = {"JAV Series", "Genre", "Director", "Studio"};
  for (int k = 0; k < 4; k++) if ((p = field(html, SAYS[k], &e))) {
    char *all = malloc((size_t)(e - p) + 8);
    if (!all) return 0;
    plain(p, e, all, (size_t)(e - p) + 8);
    if (k < 2) no |= lv_jav_never(all);
    free(all);
  } else if (k == 1) no = 1; // (no genres: nothing to go by)
  if ((p = field(html, "Genre", &e))) { links(p, e, "/genres/", "|", o->genres, sizeof o->genres); no |= !o->genres[0]; }
  if ((p = field(html, "Idol", &e))) links(p, e, "/idols/", ", ", o->who, sizeof o->who);
  if ((p = field(html, "Studio", &e))) links(p, e, "/studios/", ", ", o->maker, sizeof o->maker);
  if ((p = field(html, "Runtime", &e))) { while (p < e && !isdigit((unsigned char)*p)) p++; const long m = p < e ? strtol(p, NULL, 10) : 0; o->mins = m > 0 && m < 1000 ? (int)m : 0; }
  if ((p = field(html, "Release Date", &e))) { int y, m, d; while (*p == ' ') p++; if (sscanf(p, "%d-%d-%d", &y, &m, &d) == 3) o->date = day_of(y, m, d); }
  // (its cover: "/covers/thumb/ss/ssis00100ps.webp" and "/covers/full/ss/ssis00100pl.webp" are "ss/ssis00100")
  static const char AT[] = "/covers/thumb/";
  if ((p = strstr(html, AT))) {
    p += sizeof AT - 1;
    const size_t l = strcspn(p, "\"'?# ");
    if (l > 7 && l - 7 < sizeof o->cover && !strncmp(p + l - 7, "ps.webp", 7)) { memcpy(o->cover, p, l - 7); o->cover[l - 7] = 0; }
  } else if ((p = strstr(html, "/covers/full/"))) { // (only the whole one, "/covers/full/pb/pb_e_abp-908.webp": "=pb/pb_e_abp-908")
    p += 13;
    const size_t l = strcspn(p, "\"'?# ");
    if (l > 5 && l - 3 < sizeof o->cover && !strncmp(p + l - 5, ".webp", 5)) { o->cover[0] = '='; memcpy(o->cover + 1, p, l - 5); o->cover[l - 4] = 0; }
  }
  for (const char *x = o->cover; *x; x++) if (!isalnum((unsigned char)*x) && !strchr("/_-.=", *x)) { o->cover[0] = 0; break; }
  o->no = no ? 1 : o->cover[0] ? 0 : 2; // (no picture of it: a card that would stay empty)
  return 1;
}

// ---------- kept, a line each ----------
static void tidy(char *s) { for (; *s; s++) if ((unsigned char)*s < ' ') *s = ' '; }
void lv_jav_line(const LvJav *j, char *out, size_t cap) {
  LvJav v = *j;
  if (v.no) v.title[0] = v.who[0] = v.maker[0] = v.genres[0] = v.cover[0] = 0; // (nothing of what isn't shown)
  tidy(v.title); tidy(v.who); tidy(v.maker); tidy(v.genres); tidy(v.cover);
  snprintf(out, cap, "%s\t%d\t%d\t%d\t%d\t%s\t%s\t%s\t%s\t%s", v.code, v.no, v.date, v.mins, v.next, v.title, v.who, v.maker, v.genres, v.cover);
}
int lv_jav_unline(const char *line, LvJav *j) {
  const char *f[10];
  size_t l[10];
  int k = 0;
  for (const char *p = line; k < 10; ) { f[k] = p; l[k] = strcspn(p, "\t\r\n"); p += l[k++]; if (*p != '\t') break; p++; }
  memset(j, 0, sizeof *j);
  if (k != 10 || !l[0] || l[0] >= sizeof j->code || l[5] >= sizeof j->title || l[6] >= sizeof j->who || l[7] >= sizeof j->maker || l[8] >= sizeof j->genres || l[9] >= sizeof j->cover) return 0;
  memcpy(j->code, f[0], l[0]);
  char c[LV_JAV_CODE];
  if (!lv_jav_code(j->code, c) || strcmp(c, j->code)) return 0;
  j->no = (signed char)atoi(f[1]); j->date = atoi(f[2]); j->mins = atoi(f[3]); j->rank = j->next = atoi(f[4]);
  memcpy(j->title, f[5], l[5]); memcpy(j->who, f[6], l[6]); memcpy(j->maker, f[7], l[7]); memcpy(j->genres, f[8], l[8]); memcpy(j->cover, f[9], l[9]);
  if (!j->no && (!j->genres[0] || lv_jav_never(j->title) || lv_jav_never(j->genres))) j->no = 1; // (looked through again: the words may be more by now)
  return 1;
}

int lv_jav_place(const LvJavSeen *list, int at, const LvJav *known, int n) {
  for (int k = at - 1; k >= 0; k--) for (int i = 0; i < n; i++) if (!known[i].no && !strcmp(known[i].code, list[k].code)) return known[i].next + 1;
  return 0;
}

// ---------- among the catalogue's shows ----------
const struct LvSection LV_JSECT[LV_JSECTS] = {{"Big tits", "JAV: Big Tits"}, {"Married women", "JAV: Married Woman"}, {"Mature", "JAV: Mature Woman"}, {"Office ladies", "JAV: Office Lady"}, {"Nurses", "JAV: Nurse"}, {"Beauties", "JAV: Beautiful Girl"},
                                              {"Drama", "JAV: Drama"}, {"Cosplay", "JAV: Cosplay"}, {"Massage", "JAV: Massage"}, {"Cowgirl", "JAV: Cowgirl"}, {"Slender", "JAV: Slender"}, {"Threesomes", "JAV: Threesome / Foursome"}};
int lv_jav_is(const char *slug) { return !strncmp(slug, LV_JAV_SLUG, sizeof LV_JAV_SLUG - 1); }
void lv_jav_code_of(const char *slug, char *out) {
  size_t n = 0;
  if (lv_jav_is(slug)) for (slug += sizeof LV_JAV_SLUG - 1; *slug && n + 1 < LV_JAV_CODE; slug++) out[n++] = (char)up(*slug);
  out[n] = 0;
}
void lv_jav_cover(const char *path, int width, char *out, size_t cap) {
  // (as it's kept in the shows' own list of posters: "jav:ss/ssis00100")
  if (!strncmp(path, "jav:", 4)) path += 4;
  const int one = *path == '='; // (there's no small one of it)
  if (width <= 160 && !one) snprintf(out, cap, LV_JAVDB "/covers/thumb/%sps.webp", path);
  else snprintf(out, cap, LV_JAVDB "/covers/full/%s%s.webp%s", path + one, one ? "" : "pl", width <= 480 ? LV_JAV_FRONT : "");
}
typedef struct { char *b; size_t n, cap; int bad; } Out;
static void put(Out *o, const char *s) {
  const size_t l = strlen(s);
  if (o->bad) return;
  if (o->n + l + 1 > o->cap) { const size_t c = (o->n + l + 1) * 2 + 4096; char *b = realloc(o->b, c); if (!b) { o->bad = 1; return; } o->b = b; o->cap = c; }
  memcpy(o->b + o->n, s, l + 1); o->n += l;
}
char *lv_jav_join(const char *pack, const LvJav *j, int n, int today) {
  enum { MOST = 512 };
  char (*tag)[52] = malloc(MOST * sizeof *tag);
  int nt = 0, had = 0;
  Out o = {0};
  if (!tag) return NULL;
  snprintf(tag[nt++], sizeof *tag, "%s", LV_JAV_ALL);
  for (int k = 0; k < n; k++) for (const char *g = j[k].genres; !j[k].no && *g; ) {
    char w[52];
    const size_t l = strcspn(g, "|");
    snprintf(w, sizeof w, LV_JAV_ALL ": %.*s", (int)l, g);
    int at = 0;
    while (at < nt && strcmp(tag[at], w)) at++;
    if (at == nt && nt < MOST) strcpy(tag[nt++], w);
    g += l; if (*g) g++;
  }
  // the names of all the categories, its own and then these, in the first line
  const char *body = pack && *pack == '#' ? strchr(pack, '\n') : NULL;
  if (body) { char *h = malloc((size_t)(body - pack) + 1); if (h) { memcpy(h, pack, (size_t)(body - pack)); h[body - pack] = 0; put(&o, h); free(h); } else o.bad = 1; for (const char *c = pack; c < body; c++) had += *c == '\t'; body++; }
  else { put(&o, "#"); body = pack && *pack != '#' ? pack : ""; }
  for (int k = 0; k < nt; k++) { put(&o, "\t"); put(&o, tag[k]); }
  put(&o, "\n");
  put(&o, body);
  if (o.n && !o.bad && o.b[o.n - 1] != '\n') put(&o, "\n");
  for (int k = 0; k < n; k++) {
    const LvJav *v = &j[k];
    if (v->no || !v->cover[0]) continue;
    static const char *const DULL[] = {"Hi-Def", "Minimal Mosaic", "Featured Actress", "Solowork", "Digital Mosaic", "4K", "Exclusive", "Exclusive Distribution", "Over 4 Hours", NULL};
    char l[900], kinds[120] = "", in_[320] = "", slug[24], who[64];
    size_t m = 0, i = 0;
    for (const char *g = v->genres, *e; *g; g = *e ? e + 1 : e) {
      char w[52];
      e = g + strcspn(g, "|");
      snprintf(w, sizeof w, LV_JAV_ALL ": %.*s", (int)(e - g), g);
      int at = 1;
      while (at < nt && strcmp(tag[at], w)) at++;
      if (at < nt && i + 8 < sizeof in_) i += (size_t)snprintf(in_ + i, sizeof in_ - i, "%d ", had + at);
      // (for its card: what kind it is, not what's only about the picture)
      if (!word_is(g, (size_t)(e - g), DULL) && m + (size_t)(e - g) + 3 < sizeof kinds) m += (size_t)snprintf(kinds + m, sizeof kinds - m, "%s%.*s", m ? ", " : "", (int)(e - g), g);
    }
    snprintf(slug, sizeof slug, "%s", v->code);
    for (char *c = slug; *c; c++) *c = (char)tolower((unsigned char)*c);
    // (its name: the code and who's in it, two at most; nobody named: how its title begins)
    const char *c2 = strstr(v->who, ", ");
    if (c2) c2 = strstr(c2 + 2, ", ");
    snprintf(who, sizeof who, "%.*s", c2 ? (int)(c2 - v->who) : 60, v->who[0] ? v->who : v->title);
    lv_utf8_whole(who);
    const int days = v->date > 0 ? today > v->date ? today - v->date : 1 : 0;
    snprintf(l, sizeof l, "%s %s\t" LV_JAV_SLUG "%s\t%d\t1\t%s\tjav:%s\t%d\t%d\t%d %s", v->code, who, slug, year_of(v->date), kinds, v->cover, v->rank < 0 ? 0 : v->rank > 30000 ? 30000 : v->rank, days > 30000 ? 30000 : days, had, in_);
    put(&o, l);
    // (after them, what the hentai ones haven't got: its jacket, and what it says of it)
    put(&o, "\tjav:"); put(&o, v->cover); put(&o, "\t"); put(&o, v->title);
    if (v->maker[0]) { put(&o, " \u00b7 "); put(&o, v->maker); }
    if (v->mins) { snprintf(l, sizeof l, " \u00b7 %d min", v->mins); put(&o, l); }
    put(&o, "\n");
  }
  free(tag);
  if (o.bad) { free(o.b); return NULL; }
  return o.b;
}

// ---------- JAVGG ----------
static int javgg_word(const char *p, size_t n) { for (size_t k = 0; k < n; k++) if (!isalnum((unsigned char)p[k]) && p[k] != '-' && p[k] != '_') return 0; return n >= 4 && n < LV_JAVGG_ID; }
int lv_javgg_id(const char *html, char *out, size_t cap) {
  static const char AT[] = "https://abjav.xyz/e/";
  out[0] = 0;
  const char *p = strstr(html, AT);
  const size_t n = p ? strcspn(p + sizeof AT - 1, "\"'?/#&<> \r\n\t") : 0;
  if (!n || n >= cap || !javgg_word(p + sizeof AT - 1, n)) return 0;
  memcpy(out, p + sizeof AT - 1, n); out[n] = 0;
  return 1;
}
int lv_javgg_body(const char *page, char *out, size_t cap) {
  const char *id = strchr(page, '#');
  out[0] = 0;
  if (!id || !javgg_word(id + 1, strlen(id + 1))) return 0;
  snprintf(out, cap, "{\"filecode\":\"%s\",\"device\":\"web\"}", id + 1);
  return 1;
}
int lv_javgg_file(const char *json, size_t len, char *out, size_t cap) {
  Json j;
  out[0] = 0;
  if (json_parse(&j, json, len) != 0) return 0;
  json_gs(&j, 0, "streaming_url", out, cap);
  json_free(&j);
  if (strncmp(out, "https://", 8) || strlen(out) + 1 >= cap) out[0] = 0;
  return out[0] != 0;
}
void lv_javgg_list_url(int k, char *out, size_t cap) {
  if (k < 2) snprintf(out, cap, "https://javgg.net/trending/?sort=%s", k ? "monthly" : "weekly");
  else snprintf(out, cap, "https://javgg.net/new-post/page/%d/", k - 1);
}
int lv_javgg_list_read(const char *html, LvJavSeen *out, int most) { // (each card: "<h3><a href=".../jav/ssis-100/">SSIS-100</a></h3>". One that's there twice, sharper the second time, is one)
  int n = 0;
  for (const char *p = html; (p = strstr(p, "<h3><a href=\"https://javgg.net/jav/")) && n < most; ) {
    const char *a = strchr(p + 13, '>'), *z = a ? strstr(a, "</a>") : NULL;
    char w[120], c[LV_JAV_CODE];
    if (!z) break;
    plain(a + 1, z, w, sizeof w);
    p = z;
    if (!lv_jav_code(w, c) || lv_jav_never(w)) continue;
    int is = 0;
    while (is < n && strcmp(out[is].code, c)) is++;
    if (is == n) { snprintf(out[n].code, sizeof out[n].code, "%s", c); out[n++].views = 0; }
  }
  return n;
}
// (a film's page, as the one there is of it. NULL: it's another's, or not to be shown, or that player hasn't got it)
static LvPost *javgg_film(const char *html, const char *code, int *n) {
  const char *t = strstr(html, "<h1 class=\"h1titlesingle\""), *e = t ? strstr(t, "</h1>") : NULL, *at = t ? strchr(t, '>') : NULL;
  char w[600], id[LV_JAVGG_ID], page[300];
  int kinds = 0, mins = 0;
  *n = 0;
  if (!e || !at || at > e) return NULL;
  plain(at + 1, e, w, sizeof w);
  if (!lv_jav_same(w, code) || lv_jav_never(w) || !lv_javgg_id(html, id, sizeof id)) return NULL;
  char name[600];
  snprintf(name, sizeof name, "%s", w);
  // (what it says of it: who's in it, what kind it is, who made it. All of it looked at, and none of it: nothing to go by)
  for (const char *p = e; (p = strstr(p, "rel=\"tag\"")); ) {
    const char *a = strchr(p, '>'), *z = a ? strstr(a, "</a>") : NULL, *k = p;
    if (!z) break;
    plain(a + 1, z, w, sizeof w);
    if (lv_jav_never(w)) return NULL;
    while (k > e && *k != '<') k--;
    const char *g = strstr(k, "/genre/");
    kinds += g && g < p;
    p = z;
  }
  if (!kinds) return NULL;
  const char *r = strstr(e, "class='runtime'>");
  if (r && (mins = atoi(r + 16)) && mins * 60 < LV_JAV_SHORT) return NULL;
  const char *c = strstr(html, "rel=\"canonical\" href=\"https://javgg.net/jav/");
  const size_t l = c ? strcspn(c + 22, "\"") : 0;
  if (!l || l > 200) return NULL;
  snprintf(page, sizeof page, "%.*s#%s", (int)l, c + 22, id);
  LvPost *q = calloc(1, sizeof *q);
  if (!q) return NULL;
  q->id = 0;
  for (const char *x = code; *x; x++) q->id = q->id * 131 + (unsigned char)*x;
  q->rating = LV_R_EXPLICIT; q->width = 854; q->height = 480; q->guess = 1; q->duration = mins * 60;
  snprintf(q->ext, sizeof q->ext, "mp4");
  q->preview = strdup(""); q->sample = strdup(""); q->file = strdup(page); q->page = strdup(page); q->source = strdup(page); q->tags = strdup(name);
  if (!q->preview || !q->sample || !q->file || !q->page || !q->source || !q->tags) { lv_post_let(q); free(q); return NULL; }
  *n = 1;
  return q;
}

// ---------- where it can be watched ----------
int lv_jav_ask_url(const LvSite *s, const char *code, char *out, size_t cap) {
  if (s->kind == BK_EPORN) lv_jav_films_url(code, 0, out, cap);
  else if (s->kind == BK_JAVGG) { // ("/jav/ssis-100/": where the film has another address there, the site goes on to that)
    size_t n = (size_t)snprintf(out, cap, "%s/jav/", s->base);
    for (const char *p = code; *p && n + 3 < cap; p++) out[n++] = (char)tolower((unsigned char)*p);
    snprintf(out + n, cap - n, "/");
  }
  else if (s->kind == BK_DEBRID) snprintf(out, cap, "%s/?page=rss&c=2_0&f=0&q=%s&s=seeders&o=desc", s->base, code);
  else { if (cap) out[0] = 0; return 0; }
  return 1;
}
LvPost *lv_jav_ask_read(const LvSite *s, const char *text, size_t len, const char *code, int *n) {
  int m = 0, had = 0;
  *n = 0;
  if (s->kind == BK_JAVGG) return javgg_film(text, code, n);
  LvPost *p = s->kind == BK_EPORN ? lv_eporner_films(text, len, &m) : s->kind == BK_DEBRID ? lv_torrents_films(s, text, &m) : NULL;
  for (int k = 0; k < m; k++) {
    // (its name: of a video its words; of a torrent what its address ends with)
    const char *nm = s->kind == BK_DEBRID ? strrchr(p[k].page, '/') : p[k].tags;
    char c[LV_JAV_CODE];
    int ok = nm && lv_jav_same(nm, code) && !lv_jav_never(nm) && (s->kind == BK_DEBRID || p[k].duration >= LV_JAV_SHORT);
    for (const char *q = nm; ok && (q = code_next(nm, q, c)); ) if (strcmp(c, code)) ok = 0; // (several of them in one)
    if (ok) { const LvPost t = p[had]; p[had] = p[k]; if (k != had) p[k] = t; had++; } else lv_post_let(&p[k]);
    if (!ok) memset(&p[k], 0, sizeof *p);
  }
  if (!had) { free(p); return NULL; }
  *n = had;
  return p;
}
