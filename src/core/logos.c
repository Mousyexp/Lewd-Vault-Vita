#include "logos.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

// Each looked at: a title's lettering, clear round it. The shows' numbers on AniList, and of the comics they're made of
static const struct { int id[4]; char foreign; const char *at; } KNOWN[] = {
  {{382, 21280, 30318}, 0, "artworks.thetvdb.com/banners/v4/series/85068/clearlogo/6120794d4b537.png"},
  {{85704}, 1, "ookii-onnanoko.af-original.com/wp-content/themes/oosuki/img/logo.png"},
  {{100231, 100476, 113425}, 1, "kaiyari.com/images/header-logo.png"},
  {{101175, 110270}, 1, "isyuzoku.com/assets/top/kv1/logo.png"},
  {{101981, 112330}, 1, "joshiochi.cf-anime.com/wp-content/themes/kanshu/img/logo.png"},
  {{118667, 169728}, 1, "secretmission.af-original.jp/wp-content/themes/secretmission/assets/img/common/logo.png"},
  {{120171, 129801}, 1, "kurogal.cf-anime.com/wp-content/themes/kurogal/img/top_logo_sp.png"},
  {{126242, 128641}, 1, "jimihen.cf-anime.com/wp-content/themes/jimihen/img/logo.png"},
  {{126679, 142136}, 1, "showtime.af-original.com/wp-content/themes/showtime2/assets/img/common/titleLogo.png"},
  {{126707, 129973}, 1, "maoibu.af-original.com/wp-content/themes/maoibu_v1/assets/img/common/logo.png"},
  {{128986}, 0, "arisugawa-ren.af-original.com/wp-content/themes/template-ver2/img/logo_en.png"},
  {{134694, 136796}, 1, "morikuma.af-original.com/wp-content/themes/morikuma/assets/images/common/logo.png"},
  {{135523, 206166}, 1, "ingoku-danchi.deregula.com/wp-content/themes/template-ver2/img/logo.png"},
  {{136508, 192867, 208517}, 1, "hanisuka.deregula.com/wp-content/themes/template-ver2/img/logo.png"},
  {{142705, 186789, 194087}, 1, "hitoduma-canchuhai.deregula.com/wp-content/themes/hitoduma-canchuhai/img/logo.png"},
  {{150436, 212667}, 0, "anime-yukionna.af-original.com/wp-content/themes/yukionnasan/img/logo_en.png"},
  {{156832, 173489}, 0, "yoasobigurashi.af-original.com/wp-content/themes/yoasobigurashi/assets/img/top/Yoa_logo_EN_2.png"},
  {{162751, 177678}, 0, "fukamikun.af-original.com/wp-content/themes/template/img/logo_en.png"},
  {{163473, 208685}, 1, "someyasan-anime.af-original.com/_astro/logo.Dlo-4i1j.png"},
};
int lv_logo_known(int id, char *out, size_t cap, int *foreign) {
  if (id > 0) for (size_t k = 0; k < sizeof KNOWN / sizeof *KNOWN; k++) for (int i = 0; i < 4; i++) if (KNOWN[k].id[i] == id) {
    if ((size_t)snprintf(out, cap, "https://%s", KNOWN[k].at) >= cap) return 0;
    if (foreign) *foreign = KNOWN[k].foreign;
    return 1;
  }
  return 0;
}

// (the name of its site, without what's before it: "manta.net")
static size_t host_of(const char *url, const char **h) {
  if (strncmp(url, "https://", 8)) return 0;
  *h = url + 8;
  return strcspn(*h, "/?#:");
}
static int ends(const char *h, size_t n, const char *with) { const size_t w = strlen(with); return n >= w && !strncasecmp(h + n - w, with, w) && (n == w || h[n - w - 1] == '.'); }
enum { P_NONE, P_MANTA, P_TAPPY, P_SHOW };
static int kind_of(const char *url) {
  static const char *const SHOW[] = {"af-original.com", "af-original.jp", "deregula.com", "cf-anime.com", "w-anime.com"};
  const char *h;
  const size_t n = host_of(url, &h);
  if (!n || strlen(url) > 180 || strpbrk(url, " \t\r\n\"'<>#")) return P_NONE;
  if (ends(h, n, "manta.net")) return h[n] == '/' && h[n + 1] ? P_MANTA : P_NONE;
  if (ends(h, n, "tappytoon.com")) return h[n] == '/' && h[n + 1] ? P_TAPPY : P_NONE;
  for (size_t k = 0; k < sizeof SHOW / sizeof *SHOW; k++) if (ends(h, n, SHOW[k]) && n > strlen(SHOW[k])) return P_SHOW;
  return P_NONE;
}
int lv_logo_page(const char *url) { return url && kind_of(url) != P_NONE; }

// (an address between quotes, as JSON has it, itself maybe within a string of a script: \\/ and \\u002F are strokes)
static int read_url(const char *p, char *out, size_t cap) {
  size_t n = 0;
  while (*p && *p != '"' && n + 1 < cap) {
    if (*p == '\\') {
      while (*p == '\\') p++;
      if (*p == '"') break;
      if (!strncasecmp(p, "u002F", 5)) { out[n++] = '/'; p += 5; }
      else if (!strncasecmp(p, "u0026", 5)) { out[n++] = '&'; p += 5; }
      else if (*p == '/') out[n++] = *p++;
      else return 0;
      continue;
    }
    if ((unsigned char)*p <= ' ' || *p == '<' || *p == '>') return 0;
    out[n++] = *p++;
  }
  out[n] = 0;
  return n > 12 && n + 1 < cap && !strncmp(out, "https://", 8);
}
// ("title": {"downloadUrl": "https://..."}, however often its quotes are escaped)
static int named(const char *html, const char *what, const char *in, char *out, size_t cap) {
  const size_t w = strlen(what), i = strlen(in);
  for (const char *p = html; (p = strstr(p, what)); p += w) {
    if (p == html || p[-1] != '"') continue;
    const char *q = p + w;
    size_t n = strspn(q, "\\\": {");
    if (!memchr(q, '{', n) || strncmp(q += n, in, i)) continue;
    q += i; n = strspn(q, "\\\": ");
    if (memchr(q, ':', n) && read_url(q + n, out, cap)) return 1;
  }
  return 0;
}
static int in_(const char *s, size_t n, const char *w) { const size_t l = strlen(w); for (size_t k = 0; k + l <= n; k++) if (!strncasecmp(s + k, w, l)) return 1; return 0; }
// (a show's website: the picture called a logo that's in its own folders, an English one first; not its makers', its shops' or its channels')
static int shown(const char *html, const char *page, char *out, size_t cap) {
  static const char *const NOT[] = {"footer", "festa", "at-x", "atx", "company", "maker", "sns", "twitter", "youtube", "tiktok", "insta", "line_", "mx", "bs11", "icon", "store", "shop", "comic", "book", "staff", "official", "banner", "copyright", "deregula_", "coolmic", "suiseisha"};
  const char *h;
  const size_t hn = host_of(page, &h);
  int best = 0;
  for (const char *p = html; (p = strcasestr(p, "logo")); p += 4) {
    const char *a = p, *e = p;
    while (a > html && !strchr("\"'( \t\r\n<>{},=", a[-1])) a--;
    while (*e && !strchr("\"') \t\r\n<>{},?&", *e)) e++;
    size_t n = (size_t)(e - a);
    if (n < 6 || n > 160 || (strncasecmp(e - 4, ".png", 4) && strncasecmp(e - 5, ".webp", 5)) || memchr(a, '\\', n)) continue;
    const char *name = e;
    while (name > a && name[-1] != '/') name--;
    const size_t nn = (size_t)(e - name);
    if (!in_(name, nn, "logo")) continue; // (only its folder's called that)
    int not = 0;
    for (size_t k = 0; k < sizeof NOT / sizeof *NOT; k++) not |= in_(name, nn, NOT[k]);
    if (not) continue;
    const int worth = in_(name, nn, "logo_en") || in_(name, nn, "logo-en") ? 4 : in_(name, nn, "title") ? 3 : !strncasecmp(name, "logo", 4) ? 2 : 1;
    if (worth <= best) continue;
    char u[300];
    int l = -1;
    if (!strncmp(a, "https://", 8)) { const char *ah; const size_t an = host_of(a, &ah); if (an == hn && !strncasecmp(ah, h, hn)) l = snprintf(u, sizeof u, "%.*s", (int)n, a); }
    else if (a[0] == '/' && a[1] == '/') { if (!strncasecmp(a + 2, h, hn) && a[2 + hn] == '/') l = snprintf(u, sizeof u, "https:%.*s", (int)n, a); }
    else if (a[0] == '/') l = snprintf(u, sizeof u, "https://%.*s%.*s", (int)hn, h, (int)n, a);
    else if (!memchr(a, ':', n)) {
      const char *path = h + hn, *last = path + strcspn(path, "?#");
      while (last > path && last[-1] != '/') last--;
      for (;;) { // (./ and ../, from the folder the page is in)
        if (n > 2 && a[0] == '.' && a[1] == '/') { a += 2; n -= 2; }
        else if (n > 3 && !strncmp(a, "../", 3)) { a += 3; n -= 3; if (last > path + 1) for (last--; last > path && last[-1] != '/'; ) last--; }
        else break;
      }
      if (a[0] == '.') continue;
      l = snprintf(u, sizeof u, "https://%.*s%s%.*s", (int)(last - h), h, last == path ? "/" : "", (int)n, a);
    }
    if (l < 0 || (size_t)l >= sizeof u || (size_t)l >= cap) continue;
    memcpy(out, u, (size_t)l + 1);
    best = worth;
  }
  return best > 0;
}
int lv_logo_of(const char *html, const char *page, char *out, size_t cap) {
  char own[200];
  if (cap) out[0] = 0;
  if (!html || !page || cap < 32) return 0;
  snprintf(own, sizeof own, "%.*s", (int)strcspn(page, "#"), page);
  int ok = 0;
  switch (kind_of(own)) {
    case P_MANTA: ok = named(html, "title", "downloadUrl", out, cap); break;
    case P_TAPPY: ok = named(html, "logo/title", "url", out, cap); break;
    case P_SHOW: ok = shown(html, own, out, cap); break;
  }
  if (!ok) out[0] = 0;
  return ok;
}
