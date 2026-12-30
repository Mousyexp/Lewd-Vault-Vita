#ifndef _GNU_SOURCE
#define _GNU_SOURCE // (strcasestr)
#endif
#include "booru.h"
#include "json.h"
#include "wide_words.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <pthread.h>
static void hocean_note(int page, const char *q);
static void fourchan_note(int page, const char *q);

// No account needed for these, but Gelbooru and Rule34 (the last two) want an account's API key.
LvSite LV_SITES[LV_MAX_SITES] = {
  {"Danbooru", BK_DANBOORU, "https://danbooru.donmai.us", NULL, 1, 0, "danbooru", "Anime art, finely tagged"},
  {"Yande.re", BK_MOEBOORU, "https://yande.re", NULL, 0, 0, "yandere", "High-resolution anime scans"},
  {"Konachan", BK_MOEBOORU, "https://konachan.com", NULL, 0, 0, "konachan", "Anime wallpapers"},
  {"Xbooru Comics", BK_GELBOORU, "https://xbooru.com", NULL, 0, 0, "xcomics", "Hentai comic pages", "comic"},
  {"Xbooru", BK_GELBOORU, "https://xbooru.com", NULL, 0, 0, "xbooru", "Hentai", NULL, 1},
  // (TBIB and Rule34: much western and 3D: not offered, the app being about anime and hentai)
  {"TBIB", BK_GELBOORU, "https://tbib.org", NULL, 0, 0, "tbib", "The big imageboard", NULL, 1},
  {"Hypnohub", BK_GELBOORU, "https://hypnohub.net", NULL, 0, 0, "hypnohub", "Hypnosis art", NULL, 1}, // (hidden: off the list)
  // (AIBooru, AI-made pictures, isn't offered: its place is kept, saved settings count sites by place)
  {"AIBooru", BK_DANBOORU, "https://aibooru.online", NULL, 1, 0, "aibooru", "AI-made anime art", NULL, 1},
  {"Safebooru", BK_GELBOORU, "https://safebooru.org", NULL, 0, 0, "safebooru", "Anime art, all ages"},
  {"Danbooru Comics", BK_DANBOORU, "https://danbooru.donmai.us", NULL, 1, 0, "dancomics", "Manga-style comic pages", "comic"},
  {"Gelbooru", BK_GELBOORU, "https://gelbooru.com", NULL, 0, 2, "gelbooru", "Anime and hentai"}, // (2: a key only makes it better: pic_sites.h)
  {"Rule34", BK_GELBOORU, "https://api.rule34.xxx", "https://rule34.xxx", 0, 1, "rule34", "Rule 34, games and anime (API key)", NULL, 1},
  {"Sakugabooru", BK_MOEBOORU, "https://www.sakugabooru.com", NULL, 0, 0, "sakugabooru", "Anime animation clips (videos)", NULL, 1},
  // (video sites: only in the video browser)
  {"Rule34Video", BK_KVS, "https://rule34video.com", NULL, 1, 0, "rule34video", "Hentai and game animations", "hentai", 1},
  // (image sites, not boorus)
  {"E-Shuushuu", BK_ESHUU, "https://e-shuushuu.net", NULL, 1, 0, "eshuushuu", "Anime art, all ages"},
  {"booru.io", BK_BOORUIO, "https://booru.io", NULL, 0, 0, "booruio", "Anime and hentai art"},
  // (whole hentai episodes: only in the video browser)
  {"XVideos Hentai", BK_XV, "https://www.xvideos.com", NULL, 1, 0, "xvideos", "Hentai episodes, 10 min and longer", "hentai", 1},
  {"HentaiWorld", BK_HWORLD, "https://hentaiworld.tv", NULL, 1, 0, "hentaiworld", "Hentai episodes", NULL, 1},
  {"HentaiCloud", BK_HCLOUD, "https://www.hentaicloud.com", NULL, 1, 0, "hentaicloud", "Hentai episodes", NULL, 1},
  {"HentaiCity", BK_HCITY, "https://www.hentaicity.com", NULL, 1, 0, "hentaicity", "Hentai episodes, 8 min and longer", NULL, 1},
  {"HentaiOcean", BK_HOCEAN, "https://hentaiocean.com", NULL, 0, 0, "hentaiocean", "Hentai episodes, new each day", NULL, 1},
  // (added 2026-12: two more episode sites, only in the video browser; 4chan's /h/ and the booru.org
  //  boards, image sites)
  {"Hentai Moon", BK_HMOON, "https://hentai-moon.com", NULL, 1, 0, "hentaimoon", "Hentai episodes", NULL, 1},
  {"Hentaigasm", BK_HGASM, "https://hentaigasm.com", NULL, 0, 0, "hentaigasm", "Hentai episodes and 3D", NULL, 1},
  {"4chan /h/", BK_4CHAN, "https://a.4cdn.org/h", "https://boards.4chan.org/h", 0, 0, "4chan", "Hentai threads, their pictures"},
  {"All Girl", BK_BOORUORG, "https://allgirl.booru.org", NULL, 0, 0, "allgirl", "Yuri art (booru.org)"},
  {"HGoon", BK_BOORUORG, "https://hgoon.booru.org", NULL, 0, 0, "hgoon", "Hentai (booru.org)"},
  {"MyFapBooru", BK_BOORUORG, "https://myfapbooru.booru.org", NULL, 0, 0, "myfapbooru", "Hentai (booru.org)"},
  {"Censored", BK_BOORUORG, "https://censored.booru.org", NULL, 0, 0, "censored", "Censored hentai (booru.org)"},
  {"Dominatrix", BK_BOORUORG, "https://dominatrix.booru.org", NULL, 0, 0, "dominatrix", "Femdom art (booru.org)"},
  {"Blacked", BK_BOORUORG, "https://blacked.booru.org", NULL, 0, 0, "blacked", "Interracial hentai (booru.org)"},
  {"DrunkenPumken", BK_BOORUORG, "https://drunkenpumken.booru.org", NULL, 0, 0, "drunkenpumken", "An artist's hentai (booru.org)"},
  {"MioHentai", BK_MIO, "https://miohentai.com", NULL, 0, 0, "miohentai", "Hentai episodes, 720p", NULL, 1},
  {"HentaiMama", BK_HMAMA, "https://hentaimama.io", NULL, 0, 0, "hentaimama", "Hentai episodes, 480p", NULL, 1},
  // (added 2026-12, asked for: CARD_SITES below has their addresses)
  {"HentaiSea", BK_CARDS, "https://hentaisea.com", NULL, 0, 0, "hentaisea", "Hentai episodes, 480p", NULL, 1},
  {"AnimeSex", BK_CARDS, "https://animesex.club", NULL, 0, 0, "animesex", "Hentai episodes, 1080p", NULL, 1},
  {"HentaiPlay", BK_CARDS, "https://hentaiplay.net", NULL, 0, 0, "hentaiplay", "Hentai episodes, new each week", NULL, 1},
  {"Hentai Uncensored", BK_CARDS, "https://hentaiuncensored.to", NULL, 0, 0, "hentaiuncensored", "Hentai episodes, uncensored", NULL, 1},
  {"HentaiPRN", BK_CARDS, "https://hentaiprn.com", NULL, 0, 0, "hentaiprn", "Hentai episodes, a slow server", NULL, 1},
  {"Rule34s", BK_CARDS, "https://rule34s.com", NULL, 1, 0, "rule34s", "Hentai and game animations", NULL, 1},
  // (torrents, played through the account of whoever has one at one of five services: core/debrid.h)
  {"Debrid", BK_DEBRID, "https://sukebei.nyaa.si", NULL, 0, 1, "debrid", "Torrents from sukebei.nyaa.si, by your Debrid account", NULL, 1},
  // (added 2026-12, asked for: clips and GIFs, only in the video browser. clip_sites.h reads them)
  {"Rule34.xyz", BK_R34X, "https://rule34.xyz", NULL, 0, 0, "rule34xyz", "Hentai and game animations", NULL, 1},
  {"Redgifs", BK_RGIFS, "https://api.redgifs.com", "https://www.redgifs.com", 1, 0, "redgifs", "Short hentai clips, 480p", NULL, 1},
  {"Eporner", BK_EPORN, "https://www.eporner.com", NULL, 1, 0, "eporner", "Hentai videos of every length", NULL, 1},
  {"PornoGifs", BK_CLIPS, "https://pornogifs.net", NULL, 0, 0, "pornogifs", "Very short hentai clips", NULL, 1},
  {"GifPornTube", BK_CLIPS, "https://www.gifporntube.com", NULL, 0, 0, "gifporntube", "Very short hentai clips", NULL, 1},
  {"Free-Hentai", BK_CLIPS, "https://free-hentai.com", NULL, 0, 0, "freehentai", "Hentai clips, 480p", NULL, 1},
  {"ThatPervert", BK_CLIPS, "https://thatpervert.com", NULL, 0, 0, "thatpervert", "Hentai GIFs as clips", NULL, 1},
  {"HardcoreGify", BK_CLIPS, "https://hardcoregify.com", NULL, 0, 0, "hardcoregify", "Uncensored hentai GIFs", NULL, 1},
  {"HentaiGifz", BK_CLIPS, "https://hentaigifz.com", NULL, 0, 0, "hentaigifz", "Hentai GIFs", NULL, 1},
  {"Whentai", BK_CLIPS, "https://whentai.com", NULL, 0, 0, "whentai", "Hentai GIFs by their artists", NULL, 1},
  {"HentaiGif", BK_CLIPS, "https://hentaigif.org", NULL, 0, 0, "hentaigif", "Hentai GIFs, as moving WebPs", NULL, 1},
  {"PornGifs", BK_CLIPS, "https://porngifs.com", NULL, 0, 0, "porngifs", "Hentai GIFs, 500 pixels wide", NULL, 1},
  // (added 2026-12-29, asked for)
  {"HStream", BK_CARDS, "https://hstream.moe", NULL, 0, 0, "hstream", "Hentai episodes, 720p, subtitles", NULL, 1},
  {"Hentaverse", BK_CARDS, "https://hentaverse.com", NULL, 0, 0, "hentaverse", "Hentai episodes, 720p, subtitles", NULL, 1},
  {"HentaiBros", BK_CARDS, "https://hentaibros.net", NULL, 0, 0, "hentaibros", "Hentai episodes, new each day", NULL, 1},
  {"Nozomi", BK_NOZOMI, "https://nozomi.la", NULL, 1, 0, "nozomi", "Anime and hentai, 38 million"},
  {"Kusowanka", BK_KUSO, "https://kusowanka.com", NULL, 0, 0, "kusowanka", "Hentai and Rule 34 art"},
  {"Pixiv", BK_PIXIV, "https://www.pixiv.net", NULL, 1, 0, "pixiv", "Artists' own art, all ages"},
  {"Hanimu", BK_HANIMU, "https://hanimu.tv", NULL, 0, 0, "hanimu", "Hentai episodes, many, a slow server", NULL, 1},
  {"Hentai.yoga", BK_HYOGA, "https://hentai.yoga", NULL, 0, 0, "hentaiyoga", "Hentai episodes, 720p", NULL, 1},
  {"JAVGG", BK_JAVGG, "https://javgg.net", NULL, 0, 0, "javgg", "Whole JAV films, 720p", NULL, 1}, // (jav.c: asked for a film by its code, no more)
};
const int LV_NBUILTIN = 61; // (the entries above: counted by booru_test, so one added can't be left out again)
int LV_NSITES = 61;
// Each of them: what its videos' addresses hold, its lists (newest, the next pages), its search. %d: the page, %s: the words
typedef struct { const char *base, *mark, *list, *more, *find, *found; int clips, before, slug; } CardSite; // (before: the picture's ahead of the link; slug: a
//  show is asked for by its name in its own page's address, "/hentai/some-show": the site's search isn't for programs, or isn't in its page)
static const CardSite CARD_SITES[] = {
  {"https://hentaisea.com", "/video/", "/online-stream/", "/online-stream/?page=%d", "/search?q=%s", "/search?q=%s&page=%d", 0, 0},
  {"https://animesex.club", "/video/", "/", "/page/%d/", "/?s=%s", "/page/%2$d/?s=%1$s", 0, 0},
  {"https://hentaiplay.net", "episode", "/hentai/episodes/new-release/", "/hentai/episodes/new-release/page/%d/", "/?s=%s", "/page/%2$d/?s=%1$s", 0, 0},
  {"https://hentaiuncensored.to", "-", "/", "/page/%d/", "/?s=%s", "/page/%2$d/?s=%1$s", 0, 0},
  {"https://hentaiprn.com", "/Hentai/", "/?s=episode", "/page/%d/?s=episode", "/?s=%s", "/page/%2$d/?s=%1$s", 0, 1},
  {"https://rule34s.com", "/watch/", "/recently-added", "/recently-added?page=%d", "/search?q=%s", "/search?q=%s&page=%d", 1, 0},
  {"https://hstream.moe", "/hentai/", "/search?search=&order=recently-uploaded&page=1", "/search?search=&order=recently-uploaded&page=%d", "/search?search=%s&order=recently-uploaded&page=1", "/search?search=%s&order=recently-uploaded&page=%d", 0, 0},
  {"https://hentaverse.com", "/video/", "/newest", "/trending?page=%d", "/hentai/%s", "/hentai/%s?page=%d", 0, 0, 1},
  {"https://hentaibros.net", "episode", "/", "/page/%d/", "/?s=%s", "/page/%2$d/?s=%1$s", 0, 0},
};
// (what these sites tag is looser than a booru: nothing set among school pupils or teenagers either, as on the
//  Episodes page. told 1: the site's name or tags for it; 0: its description, where "student" may be a grown one)
static int card_minors(const char *words, int told) {
  static const char *const ANY[] = {"lolis", "lolita", "shotas", "toddlers", "preteens", "teen", "teens", "teenage", "teenager", "teenagers", "schoolgirl", "schoolgirls",
                                    "schoolboy", "schoolboys", "schooler", "schoolers", "elementary", "kindergarten", "pupil", "pupils", "minors", "juvenile", "underaged", NULL},
      *const TAGS[] = {"school", "schools", "student", "students", "minor", "kid", "kids", "baby", "infant", "preschool", "puberty", "tween", "jk", "jc", "js", "joshikousei",
                       "gakusei", "shoujo", "shojo", "shounen", "gakuen", "youngster", "youngest", "younger", NULL};
  for (const char *p = words; *p; ) {
    while (*p == ' ') p++;
    const size_t n = strcspn(p, " ");
    for (int k = 0; n && ANY[k]; k++) if (strlen(ANY[k]) == n && !strncasecmp(p, ANY[k], n)) return 1;
    for (int k = 0; n && told && TAGS[k]; k++) if (strlen(TAGS[k]) == n && !strncasecmp(p, TAGS[k], n)) return 1;
    p += n;
  }
  return strstr(words, "high school") || strstr(words, "middle school") || strstr(words, "junior high") || strstr(words, "years old");
}
static const CardSite *card_site(const LvSite *s) {
  for (size_t k = 0; s->kind == BK_CARDS && k < sizeof CARD_SITES / sizeof *CARD_SITES; k++) if (!strcmp(CARD_SITES[k].base, s->base)) return &CARD_SITES[k];
  return NULL;
}
int lv_site_episodes(const LvSite *s) {
  if (s->kind == BK_CARDS) { const CardSite *c = card_site(s); return c && !c->clips; }
  return s->kind == BK_XV || s->kind == BK_HWORLD || s->kind == BK_HCLOUD || s->kind == BK_HCITY || s->kind == BK_HOCEAN || s->kind == BK_HMOON || s->kind == BK_HGASM || s->kind == BK_MIO || s->kind == BK_HMAMA || s->kind == BK_DEBRID || s->kind == BK_HANIMU || s->kind == BK_HYOGA || s->kind == BK_JAVGG;
}
int lv_site_shows_only(const LvSite *s) { return s->kind == BK_DEBRID || s->kind == BK_HANIMU || s->kind == BK_HYOGA || s->kind == BK_JAVGG; }
static int clip_checks(const LvSite *s);
int lv_site_checks_items(const LvSite *s) { return clip_checks(s) || s->kind == BK_HWORLD || s->kind == BK_HCLOUD || s->kind == BK_HCITY || s->kind == BK_HOCEAN || s->kind == BK_HGASM || s->kind == BK_BOORUORG || s->kind == BK_MIO || s->kind == BK_HMAMA || s->kind == BK_CARDS || s->kind == BK_NOZOMI || s->kind == BK_KUSO; }
int lv_is_long(const LvSite *s, const LvPost *p) { return lv_post_is_video(p) && (p->duration >= LV_LONG_VIDEO || (s && lv_site_episodes(s))); }
int lv_site_is_booru(const LvSite *s) { return s->kind <= BK_E621; }
// (the strings of the sites added by hand, kept here)
static char added_names[LV_MAX_SITES][48], added_bases[LV_MAX_SITES][160];
int lv_booru_add_site(const char *name, int kind, const char *base) {
  if (LV_NSITES >= LV_MAX_SITES || kind < BK_DANBOORU || kind > BK_E621) return -1;
  int k = LV_NSITES;
  snprintf(added_names[k], sizeof added_names[k], "%s", name);
  snprintf(added_bases[k], sizeof added_bases[k], "%s", base);
  size_t n = strlen(added_bases[k]);
  while (n && added_bases[k][n - 1] == '/') added_bases[k][--n] = 0;
  LV_SITES[k] = (LvSite){added_names[k], kind, added_bases[k], NULL, kind == BK_DANBOORU || kind == BK_E621, 0, NULL, "Added by you"};
  LV_NSITES++;
  return 0;
}
int lv_booru_remove_site(int at) {
  if (at < LV_NBUILTIN || at >= LV_NSITES) return -1;
  for (int k = at; k < LV_NSITES - 1; k++) { // (their strings with them: the next one added writes its own in the last place)
    memcpy(added_names[k], added_names[k + 1], sizeof *added_names);
    memcpy(added_bases[k], added_bases[k + 1], sizeof *added_bases);
    LV_SITES[k] = LV_SITES[k + 1];
    LV_SITES[k].name = added_names[k]; LV_SITES[k].base = added_bases[k];
  }
  LV_NSITES--;
  return 0;
}
void lv_booru_probe_url(int kind, const char *base, char *out, size_t cap) {
  switch (kind) {
    case BK_DANBOORU: snprintf(out, cap, "%s/posts.json?limit=1", base); break;
    case BK_MOEBOORU: snprintf(out, cap, "%s/post.json?limit=1", base); break;
    case BK_E621: snprintf(out, cap, "%s/posts.json?limit=1", base); break;
    default: snprintf(out, cap, "%s/index.php?page=dapi&s=post&q=index&json=1&limit=1", base);
  }
}
// 1 when the answer is a page of posts this kind reads
int lv_booru_probe(int kind, const char *json, size_t len) {
  LvSite s = {"probe", kind, "https://x", NULL, 0, 0, NULL, NULL};
  int n = 0;
  LvPost *p = lv_booru_parse(&s, json, len, LV_R_ALL, &n);
  int ok = p != NULL;
  lv_posts_free(p, n);
  return ok;
}
const char *LV_SORT_NAMES[LV_NSORTS] = {"Latest", "Hot", "Top", "Random"};
const char *LV_SPAN_NAMES[LV_NSPANS] = {"All time", "Today", "This week", "This month"};
int lv_booru_has_spans(const LvSite *s) { return s->kind != BK_GELBOORU; }

// never shown, never searched for: sexual content involving minors (each site's own word for it),
// the same list as the desktop app's (ui/discover.js, NEVER)
static const char *NEVER[] = {"loli", "lolicon", "shota", "shotacon", "toddlercon", "toddler", "child_on_child", "child",
                              "children", "young", "cub", "foal", "filly", "foalcon", "aged_down", "underage", "preteen",
                              "kodomo", "shougakusei", "shogakusei", "youjo", "yojo"}; // (and the Japanese for it, in the titles of sites that don't mark it)
static int never(const char *tag, size_t n) {
  // (a tag may carry a kind: "character:..." isn't one of these, but "-loli" and "~loli" are)
  while (n && (*tag == '-' || *tag == '~')) { tag++; n--; }
  for (size_t k = 0; k < sizeof NEVER / sizeof *NEVER; k++)
    if (strlen(NEVER[k]) == n && !strncasecmp(NEVER[k], tag, n)) return 1;
  return 0;
}
int lv_booru_never_tags(const char *tags);
// (what's left out is counted: a page all of whose posts were isn't an empty one, nor is its site one that doesn't answer)
static unsigned nleft_out;
unsigned lv_left_out(void) { return __atomic_load_n(&nleft_out, __ATOMIC_RELAXED); }
static int left_out(int yes) { if (yes) __atomic_add_fetch(&nleft_out, 1, __ATOMIC_RELAXED); return yes; }
// AI-made pictures and videos: their tags (ai-generated, ...) or, for the video sites read by their titles, the phrases
// ("ai generated", "stable diffusion", ...). Left out only when the Filter's switch says so
int lv_ai_made(const char *tags) {
  static const char *const tagw[] = {"ai-generated", "ai_generated", "ai-assisted", "ai_assisted", "aigenerated", "ai_art", "aiart",
                                     "stable_diffusion", "novelai", "midjourney", "ai-created", NULL};
  static const char *const phrase[] = {"ai generated", "ai assisted", "ai art", "stable diffusion", "ai created", "made with ai", NULL};
  for (const char *p = tags; *p; ) {
    while (*p == ' ') p++;
    const char *e = p;
    while (*e && *e != ' ') e++;
    for (int k = 0; tagw[k]; k++) if ((size_t)(e - p) == strlen(tagw[k]) && !strncasecmp(p, tagw[k], e - p)) return 1;
    p = e;
  }
  for (int k = 0; phrase[k]; k++) {
    const char *f = strcasestr(tags, phrase[k]);
    size_t n = strlen(phrase[k]);
    if (f && (f == tags || f[-1] == ' ') && (f[n] == ' ' || !f[n])) return 1;
  }
  return 0;
}
static int no_ai;
void lv_hide_ai(int on) { __atomic_store_n(&no_ai, on != 0, __ATOMIC_RELAXED); }
int lv_ai_hidden(const char *tags) { return __atomic_load_n(&no_ai, __ATOMIC_RELAXED) && lv_ai_made(tags); }
static int any_never(const char *tags) { return left_out(lv_booru_never_tags(tags) || lv_ai_hidden(tags)); }
int lv_booru_never_tags(const char *tags) {
  const char *p = tags;
  while (*p) {
    while (*p == ' ') p++;
    const char *e = p;
    while (*e && *e != ' ') e++;
    if (e > p && never(p, (size_t)(e - p))) return 1;
    p = e;
  }
  return 0;
}

char *lv_booru_clean(const char *q, char *out, size_t cap) {
  size_t o = 0;
  const char *p = q;
  while (*p) {
    while (*p == ' ') p++;
    const char *e = p;
    while (*e && *e != ' ') e++;
    size_t n = (size_t)(e - p);
    if (n && !never(p, n) && o + n + 2 < cap) {
      if (o) out[o++] = ' ';
      memcpy(out + o, p, n);
      o += n;
    }
    p = e;
  }
  out[o] = 0;
  return out;
}

static void enc(const char *s, char *out, size_t cap) {
  size_t o = 0;
  for (const unsigned char *p = (const unsigned char *)s; *p && o + 4 < cap; p++) {
    if (isalnum(*p) || strchr("-_.~", *p)) out[o++] = (char)*p;
    else if (*p == ' ') out[o++] = '+';
    else o += (size_t)snprintf(out + o, cap - o, "%%%02X", *p);
  }
  out[o] = 0;
}

// (the helpers of the readers below that clip_sites.h uses, too)
static char *sdup(const char *s);
static int post_fill(LvPost *q, const char *img, const char *sample, const char *file, const char *page, const char *src, const char *tags);
static char *larger(const char *u);
static int attr(const char *p, const char *end, const char *name, char *out, size_t cap);
static void unent(char *s);
static int dur_of(const char *t);
static void words_of(const char *in, char *out, size_t cap);
static unsigned long long fnv(const char *x);
static int rating_of(const char *r);
static int jsval(const char *p, const char *end, const char *key, char *out, size_t cap);
#include "clip_sites.h"
#include "pic_sites.h"
static int clip_checks(const LvSite *s) { const ClipSite *c = clip_site(s); return c && c->how == CL_GIFZ; }

void lv_booru_url(const LvSite *s, const char *tags, int ratings, int sort, int page, char *out, size_t cap) {
  lv_booru_url_ex(s, tags, ratings, sort, LV_SPAN_ALL, NULL, page, out, cap);
}
void lv_booru_url_ex(const LvSite *s, const char *tags, int ratings, int sort, int span, const char *key, int page, char *out, size_t cap) {
  char q[1024], clean[512];
  lv_booru_clean(tags, clean, sizeof clean);
  snprintf(q, sizeof q, "%s%s%s", s->preset ? s->preset : "", s->preset && clean[0] ? " " : "", clean);
  // the ratings: Danbooru takes a list (and it doesn't count towards its 2 free tags); the others
  // leave out the ones not wanted
  if ((ratings & LV_R_ALL) != LV_R_ALL) {
    char r[128] = ""; // (every rating left out on a Gelbooru-kind site is 76 characters: 64 overflowed)
    if (s->kind == BK_DANBOORU) {
      const char *c[] = {"g", "s", "q", "e"};
      strcat(r, " rating:");
      int first = 1;
      for (int k = 0; k < 4; k++) if (ratings & (1 << k)) { if (!first) strcat(r, ","); strcat(r, c[k]); first = 0; }
    } else {
      // (Moebooru and e621 have safe/questionable/explicit: "sensitive" is part of their safe)
      const char *gel[] = {"general", "sensitive", "questionable", "explicit"};
      const char *sqe[] = {"s", NULL, "q", "e"};
      for (int k = 0; k < 4; k++) {
        if (ratings & (1 << k)) continue;
        if (s->kind == BK_GELBOORU) { strcat(r, " -rating:"); strcat(r, gel[k]); }
        else if (sqe[k] && !(k == 0 && (ratings & LV_R_SENSITIVE))) { strcat(r, " -rating:"); strcat(r, sqe[k]); }
      }
    }
    strncat(q, r, sizeof q - strlen(q) - 1);
  }
  const char *order = "";
  switch (sort) {
    case LV_SORT_HOT: order = s->kind == BK_DANBOORU ? " order:rank" : s->kind == BK_E621 ? " order:hot" : ""; break;
    case LV_SORT_TOP: order = s->kind == BK_GELBOORU ? " sort:score" : " order:score"; break;
    // (Danbooru's random over everything times out (500): random among the last two months)
    case LV_SORT_RANDOM: order = s->kind == BK_GELBOORU ? " sort:random" : s->kind == BK_DANBOORU ? " order:random age:<2mo" : " order:random"; break;
  }
  if (s->kind == BK_NOZOMI) { nozomi_url(clean, sort, page, out, cap); return; }
  if (s->kind == BK_KUSO) { kuso_url(s, clean, sort, page, out, cap); return; }
  if (s->kind == BK_PIXIV) { pixiv_url(s, clean, sort, span, page, out, cap); return; }
  strncat(q, order, sizeof q - strlen(q) - 1);
  if (gel_by_pages(s, key)) { gel_url(s, q, page, out, cap); return; }
  // Top's span: Danbooru's age, e621's date, Moebooru's date from (Gelbooru's kind has none)
  if (sort == LV_SORT_TOP && span > LV_SPAN_ALL && span < LV_NSPANS) {
    char sp[48] = "";
    static const char *age[] = {"", "1d", "1w", "1mo"}, *e6[] = {"", "day", "week", "month"};
    if (s->kind == BK_DANBOORU) snprintf(sp, sizeof sp, " age:<%s", age[span]);
    else if (s->kind == BK_E621) snprintf(sp, sizeof sp, " date:%s", e6[span]);
    else if (s->kind == BK_MOEBOORU) {
      time_t t = time(NULL) - (span == LV_SPAN_DAY ? 86400 : span == LV_SPAN_WEEK ? 7 * 86400 : 30 * 86400);
      struct tm g;
      gmtime_r(&t, &g);
      strftime(sp, sizeof sp, " date:>=%Y-%m-%d", &g);
    }
    strncat(q, sp, sizeof q - strlen(q) - 1);
  }
  if (s->kind == BK_ESHUU || s->kind == BK_BOORUIO) {
    // the search's first word only (both read one tag reliably; e-shuushuu as its number, "#169")
    char w[128] = "";
    sscanf(clean, "%127s", w);
    if (s->kind == BK_ESHUU) {
      static const char *by[LV_NSORTS] = {"date_added", "bayesian_rating", "favorites", "date_added"};
      int pg = sort == LV_SORT_RANDOM ? 1 + (int)(time(NULL) / 60 % 500) + page : page;
      int n = snprintf(out, cap, "%s/api/v1/images?page=%d&per_page=40&sort_by=%s", s->base, pg < 1 ? 1 : pg, by[sort >= 0 && sort < LV_NSORTS ? sort : 0]);
      if (w[0] == '#' && n > 0 && (size_t)n < cap) snprintf(out + n, cap - n, "&tags=%d", atoi(w + 1));
    } else {
      // (booru.io: one page a search; past it, no address: the end)
      if (page > 1) { out[0] = 0; return; }
      char e[400];
      enc(w, e, sizeof e);
      snprintf(out, cap, "%s/api/legacy/query/entity?query=%s", s->base, e);
    }
    return;
  }
  if (s->kind == BK_HOCEAN) {
    // (no search and no pages of its own: its feed, every episode, newest first; the page asked for
    //  and the words searched kept for this thread's parse, which hands out 24 at a time)
    hocean_note(page, clean);
    if (page > 34) { out[0] = 0; return; }
    snprintf(out, cap, "%s/rss.xml", s->base);
    return;
  }
  if (s->kind == BK_HMOON) {
    // (its lists: newest, most watched, best rated; a search: its words, "big_breasts" as "big breasts")
    char w[300], e[700];
    snprintf(w, sizeof w, "%s", clean);
    for (char *c = w; *c; c++) if (*c == '_') *c = ' ';
    enc(w, e, sizeof e);
    if (w[0]) {
      char slug[700];
      snprintf(slug, sizeof slug, "%s", e);
      for (char *c = slug; *c; c++) if (*c == '+') *c = '-';
      snprintf(out, cap, "%s/search/%s/?mode=async&function=get_block&block_id=list_videos_videos_list_search_result&q=%s&from_videos=%d", s->base, slug, e, page < 1 ? 1 : page);
    } else {
      const char *by = sort == LV_SORT_HOT || sort == LV_SORT_RANDOM ? "most-populars" : sort == LV_SORT_TOP ? "top-rated" : "latest-updates";
      int pg = sort == LV_SORT_RANDOM ? 1 + (int)(time(NULL) / 60 % 30) + page - 1 : page;
      if (pg > 1) snprintf(out, cap, "%s/%s/%d/", s->base, by, pg);
      else snprintf(out, cap, "%s/%s/", s->base, by);
    }
    return;
  }
  if (s->kind == BK_HGASM) {
    // (its search: one page; its list: newest first, Random somewhere further along)
    if (clean[0]) {
      if (page > 1) { out[0] = 0; return; }
      char w[300], e[700];
      snprintf(w, sizeof w, "%s", clean);
      for (char *c = w; *c; c++) if (*c == '_') *c = ' ';
      enc(w, e, sizeof e);
      snprintf(out, cap, "%s/?s=%s", s->base, e);
      return;
    }
    int pg = sort == LV_SORT_RANDOM ? 2 + (int)(time(NULL) / 60 % 40) + page - 1 : page;
    if (pg > 1) snprintf(out, cap, "%s/page/%d/", s->base, pg);
    else snprintf(out, cap, "%s/", s->base);
    return;
  }
  if (s->kind == BK_JAVGG) { out[0] = 0; return; } // (jav.c)
  if (s->kind == BK_HANIMU || s->kind == BK_HYOGA) { // (only ever asked for a show by its name)
    char w[300], e[900] = "";
    snprintf(w, sizeof w, "%s", clean);
    for (char *x = w; *x; x++) if (*x == '_') *x = ' ';
    enc(w, e, sizeof e);
    if (s->kind == BK_HYOGA) { if (e[0] && page < 2) snprintf(out, cap, "%s/search?s=%s", s->base, e); else out[0] = 0; }
    else if (e[0]) snprintf(out, cap, "%s/api/v1/videos?q=%s&limit=60&offset=%d", s->base, e, (page - 1) * 60); else out[0] = 0;
    return;
  }
  if (s->kind == BK_DEBRID) { // (its anime part, the ones most are giving away first)
    char w[300], e[900] = "";
    snprintf(w, sizeof w, "%s", clean);
    for (char *x = w; *x; x++) if (*x == '_') *x = ' ';
    enc(w, e, sizeof e);
    snprintf(out, cap, "%s/?page=rss&c=1_1&f=0&q=%s&s=seeders&o=desc", s->base, e);
    return;
  }
  if (s->kind == BK_CARDS) {
    const CardSite *c = card_site(s);
    if (!c) { out[0] = 0; return; }
    char w[300], e[700] = "", path[900];
    snprintf(w, sizeof w, "%s", clean);
    for (char *x = w; *x; x++) if (*x == '_') *x = ' ';
    if (c->slug) { // ("Ikkyuu Nyuukon 3!" -> ikkyuu-nyuukon-3)
      char v[300]; size_t o = 0;
      for (const char *x = w; *x; x++) if (isalnum((unsigned char)*x)) v[o++] = (char)tolower((unsigned char)*x); else if (o && v[o - 1] != '-' && *x != '\'') v[o++] = '-';
      while (o && v[o - 1] == '-') o--;
      v[o] = 0;
      snprintf(w, sizeof w, "%s", v);
    }
    if (w[0]) enc(w, e, sizeof e);
    int pg = sort == LV_SORT_RANDOM && !w[0] ? 2 + (int)(time(NULL) / 60 % 10) + page - 1 : page;
    if (e[0]) { if (pg > 1) snprintf(path, sizeof path, c->found, e, pg); else snprintf(path, sizeof path, c->find, e); }
    else if (pg > 1) snprintf(path, sizeof path, c->more, pg);
    else snprintf(path, sizeof path, "%s", c->list);
    snprintf(out, cap, "%s%s", s->base, path);
    return;
  }
  if (s->kind == BK_CLIPS) { const ClipSite *c = clip_site(s); if (c) clip_url(c, clean, sort, page, out, cap); else out[0] = 0; return; }
  if (s->kind == BK_R34X) { r34x_url(s, clean, sort, page, out, cap); return; }
  if (s->kind == BK_RGIFS) { rgifs_url(s, clean, sort, page, out, cap); return; }
  if (s->kind == BK_EPORN) { eporn_url(s, clean, sort, page, out, cap); return; }
  if (s->kind == BK_HMAMA) {
    // (its episodes, newest first, 24 a page; Random somewhere further along; no search: it finds shows)
    if (clean[0]) { out[0] = 0; return; }
    int pg = sort == LV_SORT_RANDOM ? 2 + (int)(time(NULL) / 60 % 120) + page - 1 : page;
    if (pg > 1) snprintf(out, cap, "%s/episodes/page/%d/", s->base, pg);
    else snprintf(out, cap, "%s/episodes/", s->base);
    return;
  }
  if (s->kind == BK_MIO) {
    // (its posts as JSON, newest first, 24 a page; Random somewhere further along; a search: its words)
    char w[300], e[700] = "";
    snprintf(w, sizeof w, "%s", clean);
    for (char *c = w; *c; c++) if (*c == '_') *c = ' ';
    if (w[0]) enc(w, e, sizeof e);
    int pg = sort == LV_SORT_RANDOM && !w[0] ? 2 + (int)(time(NULL) / 60 % 120) + page - 1 : page;
    snprintf(out, cap, "%s/wp-json/wp/v2/posts?per_page=24&page=%d%s%s&_fields=id,link,title,class_list,yoast_head_json.og_image",
             s->base, pg < 1 ? 1 : pg, e[0] ? "&search=" : "", e);
    return;
  }
  if (s->kind == BK_4CHAN) {
    // (the board's catalog, every thread: handed out 40 pictures at a time, the words searched kept for
    //  this thread's parse, each in a thread's subject or text)
    fourchan_note(page, clean);
    if (page > 12 || !(ratings & LV_R_EXPLICIT)) { out[0] = 0; return; }
    snprintf(out, cap, "%s/catalog.json", s->base);
    return;
  }
  if (s->kind == BK_BOORUORG) {
    // (Gelbooru 0.1: its HTML list, 20 a page; "all" for everything)
    char e[700];
    enc(clean[0] ? clean : "all", e, sizeof e);
    snprintf(out, cap, "%s/index.php?page=post&s=list&tags=%s&pid=%d", s->base, e, (page < 1 ? 0 : page - 1) * 20);
    return;
  }
  if (s->kind == BK_HCITY) {
    // (eight minutes and longer only: its own filter)
    static const char *by[LV_NSORTS] = {"recent", "popular", "rate", "view"};
    int pg = sort == LV_SORT_RANDOM ? 1 + (int)(time(NULL) / 60 % 30) + page - 1 : page;
    char sfx[16] = "";
    if (pg > 1) snprintf(sfx, sizeof sfx, "-%d", pg);
    if (clean[0]) {
      if (page > 1) { out[0] = 0; return; } // (its search: one page)
      char e[400];
      enc(clean, e, sizeof e);
      snprintf(out, cap, "%s/search/video/%s?min_duration=480", s->base, e);
    } else snprintf(out, cap, "%s/videos/straight/all-%s%s.html?min_duration=480", s->base, by[sort >= 0 && sort < LV_NSORTS ? sort : 0], sfx);
    return;
  }
  if (s->kind == BK_HWORLD || s->kind == BK_HCLOUD) {
    char e[400];
    enc(clean, e, sizeof e);
    int pg = sort == LV_SORT_RANDOM ? 1 + (int)(time(NULL) / 60 % 30) + page - 1 : page;
    if (pg < 1) pg = 1;
    if (s->kind == BK_HWORLD) {
      if (clean[0]) snprintf(out, cap, "%s/search?q=%s&page=%d", s->base, e, pg);
      else snprintf(out, cap, "%s/%s?page=%d", s->base, sort == LV_SORT_HOT ? "trending" : sort == LV_SORT_TOP ? "most-viewed" : "new-releases", pg);
    } else {
      // (its search has one page: past it, the end)
      if (clean[0]) { if (page > 1) { out[0] = 0; return; } snprintf(out, cap, "%s/search?search_query=%s&search_type=videos", s->base, e); }
      else snprintf(out, cap, "%s/videos?o=%s&page=%d", s->base, sort == LV_SORT_HOT ? "mv" : sort == LV_SORT_TOP ? "tr" : "mr", pg);
    }
    return;
  }
  if (s->kind == BK_XV) {
    // the search, always with "hentai", ten minutes and longer
    static const char *by[LV_NSORTS] = {"uploaddate", "relevance", "rating", "random"};
    static const char *datef[LV_NSPANS] = {"", "&datef=today", "&datef=week", "&datef=month"};
    char words[300], e[700];
    snprintf(words, sizeof words, "%s%s%s", s->preset ? s->preset : "hentai", clean[0] ? " " : "", clean);
    enc(words, e, sizeof e);
    snprintf(out, cap, "%s/?k=%s&durf=10min_more&sort=%s%s&p=%d", s->base, e, by[sort >= 0 && sort < LV_NSORTS ? sort : 0],
             sort == LV_SORT_TOP && span > 0 && span < LV_NSPANS ? datef[span] : "", page > 1 ? page - 1 : 0);
    return;
  }
  if (s->kind == BK_KVS) {
    // a tag's page, in the site's order: the search's first word (or the preset), as the site's slug
    char slug[128] = "";
    const char *w = clean[0] ? clean : s->preset ? s->preset : "hentai";
    size_t o = 0;
    for (const char *c = w; *c && *c != ' ' && o + 1 < sizeof slug; c++) {
      unsigned char ch = (unsigned char)tolower((unsigned char)*c);
      slug[o++] = ch == '_' ? '-' : isalnum(ch) || ch == '-' ? (char)ch : '-';
    }
    slug[o] = 0;
    static const char *top[] = {"rating", "rating_today", "rating_week", "rating_month"};
    // (a search word "longest": the site's longest first)
    int longest = strstr(clean, "longest") != NULL;
    const char *by = longest ? "duration" : sort == LV_SORT_HOT ? "video_viewed_week" : sort == LV_SORT_TOP ? top[span >= 0 && span < LV_NSPANS ? span : 0]
                   : sort == LV_SORT_RANDOM ? "video_viewed" : "post_date";
    if (longest) { const char *w2 = s->preset ? s->preset : "hentai"; snprintf(slug, sizeof slug, "%s", w2); }
    // (Random: a page of the most watched, somewhere further along each time)
    int from = sort == LV_SORT_RANDOM ? page + (int)(time(NULL) / 60 % 40) : page;
    snprintf(out, cap, "%s/tags/%s/?mode=async&function=get_block&block_id=custom_list_videos_common_videos&sort_by=%s&from=%d",
             s->base, slug, by, from < 1 ? 1 : from);
    return;
  }
  const char *t = q;
  while (*t == ' ') t++;
  char e[2048];
  enc(t, e, sizeof e);
  switch (s->kind) {
    case BK_DANBOORU: case BK_E621:
      snprintf(out, cap, "%s/posts.json?limit=%d&page=%d&tags=%s", s->base, LV_PAGE, page, e); break;
    case BK_MOEBOORU:
      snprintf(out, cap, "%s/post.json?limit=%d&page=%d&tags=%s", s->base, LV_PAGE, page, e); break;
    default:
      snprintf(out, cap, "%s/index.php?page=dapi&s=post&q=index&json=1&limit=%d&pid=%d&tags=%s", s->base, LV_PAGE, page - 1, e);
  }
  // an account's key: "<user id> <api key>"
  if (key && *key) {
    char user[64] = "", api[160] = "";
    if (sscanf(key, "%63s %159s", user, api) == 2) {
      char ue[200], ae[400];
      enc(user, ue, sizeof ue);
      enc(api, ae, sizeof ae);
      size_t n = strlen(out);
      snprintf(out + n, cap > n ? cap - n : 0, "&user_id=%s&api_key=%s", ue, ae);
    }
  }
}

static char *sdup(const char *s) { size_t n = strlen(s) + 1; char *d = malloc(n); if (d) memcpy(d, s, n); return d; }
// (a post's own copies: all of them, or 0 and none: nobody meets one with an address missing)
static int post_fill(LvPost *q, const char *img, const char *sample, const char *file, const char *page, const char *src, const char *tags) {
  q->preview = sdup(img); q->sample = sdup(sample); q->file = sdup(file); q->page = sdup(page); q->source = sdup(src); q->tags = sdup(tags);
  if (q->preview && q->sample && q->file && q->page && q->source && q->tags) return 1;
  free(q->preview); free(q->sample); free(q->file); free(q->page); free(q->source); free(q->tags);
  return 0;
}
static char *larger(const char *u) { return u[0] ? sdup(u) : NULL; }
// (a site's own clip of a video, an attribute of its card)
static char *clip_in(const char *p, const char *end, const char *name) {
  char u[900];
  attr(p, end, name, u, sizeof u);
  unent(u);
  return !strncmp(u, "https://", 8) && strstr(u, ".mp4") && strlen(u) + 1 < sizeof u ? sdup(u) : NULL;
}
// (a KVS site's still, "…/videos_screenshots/4797000/4797212/336x189/3.jpg": the one its player shows, the video's own size)
static char *kvs_larger(const char *img) {
  const char *dir = strstr(img, "/videos_screenshots/"), *e = strrchr(img, '/');
  if (!dir || !e || e == img) return NULL;
  const char *d = e - 1;
  while (d > dir && *d != '/') d--;
  int w = 0, h = 0;
  char out[600];
  if (sscanf(d, "/%dx%d/", &w, &h) != 2 || snprintf(out, sizeof out, "%.*s/preview.jpg", (int)(d - img), img) >= (int)sizeof out) return NULL;
  return sdup(out);
}
static void ext_of(const char *url, char *out) {
  out[0] = 0;
  const char *q = strchr(url, '?');
  size_t n = q ? (size_t)(q - url) : strlen(url);
  const char *d = NULL;
  for (size_t i = 0; i < n; i++) if (url[i] == '.') d = url + i;
  if (!d) return;
  size_t l = (size_t)(url + n - d - 1);
  if (l > 5) return;
  for (size_t i = 0; i < l; i++) out[i] = (char)tolower((unsigned char)d[1 + i]);
  out[l] = 0;
}
static int pic(const char *url) {
  char e[8];
  ext_of(url, e);
  return !strcmp(e, "jpg") || !strcmp(e, "jpeg") || !strcmp(e, "png") || !strcmp(e, "webp");
}
int lv_post_is_video(const LvPost *p) { return !strcmp(p->ext, "mp4") || !strcmp(p->ext, "webm"); }
// (by the 16:9 it fits in, lying or upright: 1920 x 800 is 1080p, too, and so is 1080 x 1920. Some are cut a little smaller)
int lv_post_lines(const LvPost *p) {
  static const short L[][2] = {{2052, 2160}, {1368, 1440}, {1026, 1080}, {860, 900}, {680, 720}, {515, 540}, {392, 480}, {320, 360}, {1, 240}};
  static const char *const T[] = {"4K", "1080p", "720p", "540p", "480p"}; static const short TL[] = {2160, 1080, 720, 540, 480}; // (torrent_said)
  const int said = !p->guess && p->width > 0 && p->height > 0, w = said ? p->width : p->own_w, h = said ? p->height : p->own_h;
  const int a = w > h ? w : h, b = w > h ? h : w, fit = a * 9 / 16 > b ? a * 9 / 16 : b;
  if (b <= 0) { for (int k = 0; p->from && k < 5; k++) if (strstr(p->from, T[k])) return TL[k]; return 0; }
  for (int k = 0; k < (int)(sizeof L / sizeof *L); k++) if (fit >= L[k][0]) return L[k][1];
  return 0;
}
const char *lv_post_res(const LvPost *p) {
  const int l = lv_post_is_video(p) && (p->own_h > 0 || p->height > 0) ? lv_post_lines(p) : 0;
  return l >= 2160 ? "4K" : l >= 1440 ? "1440p" : l >= 1080 ? "1080p" : NULL;
}

static int rating_of(const char *r) {
  switch (tolower((unsigned char)r[0])) {
    case 'e': return LV_R_EXPLICIT;
    case 'q': return LV_R_QUESTIONABLE;
    case 's': return !strncasecmp(r, "sensitive", 9) ? LV_R_SENSITIVE : r[1] ? LV_R_GENERAL : LV_R_GENERAL; // ("s": Moebooru's safe)
    default: return LV_R_GENERAL;
  }
}

// e621's tags come in groups: all of them, joined
static void e621_tags(const Json *j, int tags, char *out, size_t cap) {
  size_t o = 0;
  out[0] = 0;
  const char *groups[] = {"artist", "character", "copyright", "species", "general", "meta"};
  for (size_t g = 0; g < 6; g++) {
    int arr = json_get(j, tags, groups[g]);
    for (int k = 0; arr >= 0 && k < j->t[arr].size; k++) {
      char t[256];
      json_str(j, json_at(j, arr, k), t, sizeof t);
      size_t n = strlen(t);
      if (!n || o + n + 2 >= cap) continue;
      if (o) out[o++] = ' ';
      memcpy(out + o, t, n + 1);
      o += n;
    }
  }
}

// ---------- KVS: the list page's cards, read as HTML ----------
// (an attribute's value inside [p, end): after name=" up to the next quote)
static int attr(const char *p, const char *end, const char *name, char *out, size_t cap) {
  out[0] = 0;
  const char *a = strstr(p, name);
  if (!a || a >= end) return 0;
  a += strlen(name);
  char q = *a == '\'' ? '\'' : '"';
  if (*a == q) a++;
  const char *e = strchr(a, q);
  if (!e || e > end) return 0;
  size_t n = (size_t)(e - a) < cap - 1 ? (size_t)(e - a) : cap - 1;
  memcpy(out, a, n);
  out[n] = 0;
  return 1;
}
// (HTML's &amp; &quot; &#039; ... in place)
static void unent(char *s) {
  static const struct { const char *e; char c; } E[] = {{"&amp;", '&'}, {"&quot;", '"'}, {"&#039;", '\''}, {"&#39;", '\''}, {"&lt;", '<'}, {"&gt;", '>'}};
  char *o = s;
  for (char *p = s; *p; ) {
    int done = 0;
    for (size_t k = 0; k < sizeof E / sizeof *E && *p == '&'; k++)
      if (!strncmp(p, E[k].e, strlen(E[k].e))) { *o++ = E[k].c; p += strlen(E[k].e); done = 1; break; }
    // (&#8211; and &#x2013;: as UTF-8, never longer than the entity it replaces)
    if (!done && p[0] == '&' && p[1] == '#') {
      int hex = p[2] == 'x' || p[2] == 'X';
      char *e;
      unsigned long v = strtoul(p + 2 + hex, &e, hex ? 16 : 10);
      if (*e == ';' && e > p + 2 + hex && v > 0 && v < 0x110000) {
        if (v < 0x80) *o++ = (char)v;
        else if (v < 0x800) { *o++ = (char)(0xC0 | v >> 6); *o++ = (char)(0x80 | (v & 63)); }
        else if (v < 0x10000) { *o++ = (char)(0xE0 | v >> 12); *o++ = (char)(0x80 | (v >> 6 & 63)); *o++ = (char)(0x80 | (v & 63)); }
        else { *o++ = (char)(0xF0 | v >> 18); *o++ = (char)(0x80 | (v >> 12 & 63)); *o++ = (char)(0x80 | (v >> 6 & 63)); *o++ = (char)(0x80 | (v & 63)); }
        p = e + 1;
        done = 1;
      }
    }
    if (!done) *o++ = *p++;
  }
  *o = 0;
}
void lv_unent(char *s) { unent(s); }
static LvPost *kvs_parse(const char *text, size_t len, int *n) {
  (void)len;
  int cap = 0;
  for (const char *p = strstr(text, "data-video-card-id="); p; p = strstr(p + 1, "data-video-card-id=")) cap++;
  LvPost *out = calloc(cap + 1, sizeof *out);
  if (!out) return NULL;
  for (const char *p = strstr(text, "data-video-card-id="); p; ) {
    const char *next = strstr(p + 1, "data-video-card-id=");
    const char *end = next ? next : text + strlen(text);
    LvPost q;
    memset(&q, 0, sizeof q);
    char id[24], page[600], title[400], img[600], tm[16] = "";
    attr(p, end, "data-video-card-id=", id, sizeof id);
    q.id = atoll(id);
    // (its own page: the link to /video/, not the popup's)
    page[0] = 0;
    for (const char *a = strstr(p, "href="); a && a < end && !strstr(page, "/video/"); a = strstr(a + 5, "href=")) attr(a, end, "href=", page, sizeof page);
    if (!strstr(page, "/video/")) page[0] = 0;
    attr(p, end, "title=", title, sizeof title);
    unent(title);
    const char *im = strstr(p, "class=\"thumb");
    // (lazy pictures: the real address is in one of these; src may be a placeholder)
    static const char *const imgattr[] = {"data-rd-src=", "data-original=", "data-src=", "src="};
    img[0] = 0;
    for (int k = 0; k < 4 && im && im < end && strncmp(img, "http", 4); k++) {
      const char *tagend = strchr(im, '>');
      attr(im, tagend && tagend < end ? tagend : end, imgattr[k], img, sizeof img);
    }
    if (strncmp(img, "http", 4)) img[0] = 0;
    const char *t = strstr(p, "class=\"time\">"), *const card = p;
    if (t && t < end) { t += 13; size_t k = 0; while (t[k] && t[k] != '<' && k < sizeof tm - 1) { tm[k] = t[k]; k++; } tm[k] = 0; }
    p = next;
    if (!q.id || strncmp(page, "http", 4) || !img[0]) continue;
    // the title's words, as tags: what the never-shown words are checked against (and searched)
    char tags[600];
    size_t o = 0;
    for (const char *c = title; *c && o + 2 < sizeof tags; c++) {
      unsigned char ch = (unsigned char)*c;
      tags[o++] = isalnum(ch) ? (char)tolower(ch) : ' ';
    }
    tags[o] = 0;
    if (any_never(tags)) continue;
    snprintf(q.ext, sizeof q.ext, "mp4");
    q.width = 1280; q.height = 720; q.guess = 1;
    q.rating = LV_R_EXPLICIT;
    q.score = 0;
    // ("m:ss" or "h:mm:ss": seconds)
    { int a = 0, b = 0, c = 0, nf = sscanf(tm, "%d:%d:%d", &a, &b, &c); q.duration = nf == 3 ? a * 3600 + b * 60 + c : nf == 2 ? a * 60 + b : 0; }
    if (!post_fill(&q, img, img, page /* (its video page: lv_kvs_video finds the MP4 there) */, page, tm, tags)) continue;
    q.mid = kvs_larger(img);
    q.clip = clip_in(card, end, "data-preview=");
    out[(*n)++] = q;
  }
  return out;
}
// ---------- xvideos: its search page's thumbnails, read as HTML ----------
// ---- HentaiOcean: its feed, read a page at a time ----
static struct { pthread_t t; int used, page; char q[128]; } hoq[8];
static pthread_mutex_t hoq_mx = PTHREAD_MUTEX_INITIALIZER;
static void hocean_note(int page, const char *q) {
  pthread_mutex_lock(&hoq_mx);
  int k = 0;
  for (int i = 0; i < 8; i++) if (hoq[i].used && pthread_equal(hoq[i].t, pthread_self())) { k = i; goto found; }
  for (k = 0; k < 8 && hoq[k].used; k++) {}
  if (k == 8) k = 0;
found:
  hoq[k].used = 1; hoq[k].t = pthread_self(); hoq[k].page = page < 1 ? 1 : page;
  snprintf(hoq[k].q, sizeof hoq[k].q, "%s", q ? q : "");
  pthread_mutex_unlock(&hoq_mx);
}
static LvPost *hocean_parse(const char *text, int *n) {
  int page = 1; char q[128] = "";
  pthread_mutex_lock(&hoq_mx);
  for (int i = 0; i < 8; i++) if (hoq[i].used && pthread_equal(hoq[i].t, pthread_self())) { page = hoq[i].page; snprintf(q, sizeof q, "%s", hoq[i].q); }
  pthread_mutex_unlock(&hoq_mx);
  for (char *c = q; *c; c++) if (*c == '_') *c = ' ';
  LvPost *out = calloc(25, sizeof *out);
  if (!out) return NULL;
  int match = 0, got = 0, first = (page - 1) * 24;
  for (const char *p = strstr(text, "<item>"); p && got < 24; p = strstr(p + 6, "<item>")) {
    const char *end = strstr(p, "</item>");
    if (!end) break;
    char title[300] = "", link[400] = "", thumb[400] = "";
    const char *a;
    if ((a = strstr(p, "<title>")) && a < end) { a += 7; size_t k = 0; while (a[k] && a[k] != '<' && k < sizeof title - 1) { title[k] = a[k]; k++; } title[k] = 0; }
    if ((a = strstr(p, "<link>")) && a < end) { a += 6; size_t k = 0; while (a[k] && a[k] != '<' && k < sizeof link - 1) { link[k] = a[k]; k++; } link[k] = 0; }
    if ((a = strstr(p, "media:thumbnail url=\"")) && a < end) { a += 21; size_t k = 0; while (a[k] && a[k] != '"' && k < sizeof thumb - 1) { thumb[k] = a[k]; k++; } thumb[k] = 0; }
    if (!link[0]) continue;
    // (the words searched: each in its title)
    int ok = 1;
    char w[128]; const char *qp = q; int wn;
    while (ok && sscanf(qp, "%127s%n", w, &wn) == 1) { qp += wn; if (!strcasestr(title, w)) ok = 0; }
    if (!ok) continue;
    if (match++ < first) continue;
    LvPost *o = &out[got];
    unsigned long long h = 1469598103934665603ull;
    for (const char *x = link; *x; x++) h = (h ^ (unsigned char)*x) * 1099511628211ull;
    o->id = (long long)(h >> 1);
    // (its tags: the words of its name, small, as the vault keeps them)
    char tg[300]; size_t t = 0;
    for (const char *x = title; *x && t < sizeof tg - 1; x++) tg[t++] = *x == ' ' ? '_' : (char)tolower((unsigned char)*x);
    tg[t] = 0;
    if (!post_fill(o, thumb, thumb, link, link, link, tg)) continue;
    got++;
    snprintf(o->ext, sizeof o->ext, "mp4");
    o->width = 1280; o->height = 720; o->guess = 1; o->rating = LV_R_EXPLICIT;
  }
  *n = got;
  return out;
}
static LvPost *xv_parse(const char *text, size_t len, int *n) {
  (void)len;
  int cap = 0;
  for (const char *p = strstr(text, "data-eid="); p; p = strstr(p + 1, "data-eid=")) cap++;
  LvPost *out = calloc(cap + 1, sizeof *out);
  if (!out) return NULL;
  for (const char *p = strstr(text, "data-eid="); p; ) {
    const char *next = strstr(p + 1, "data-eid=");
    const char *end = next ? next : text + strlen(text);
    LvPost q;
    memset(&q, 0, sizeof q);
    char id[24] = "", href[400] = "", img[600] = "", title[400] = "", dur[40] = "";
    attr(p, end, "data-id=", id, sizeof id);
    const char *th = strstr(p, "class=\"thumb\"");
    if (th && th < end) attr(th, end, "href=", href, sizeof href);
    const char *im = strstr(p, "<img");
    if (im && im < end) attr(im, end, "data-src=", img, sizeof img);
    const char *ti = strstr(p, "class=\"title\"");
    if (ti && ti < end) attr(ti, end, "title=", title, sizeof title);
    unent(title);
    const char *du = strstr(p, "class=\"duration\">"), *const card = p;
    if (du && du < end) { du += strlen("class=\"duration\">"); size_t k = 0; while (du[k] && du[k] != '<' && k < sizeof dur - 1) { dur[k] = du[k]; k++; } dur[k] = 0; }
    p = next;
    q.id = atoll(id);
    if (!q.id || href[0] != '/' || strncmp(img, "http", 4)) continue;
    // ("51 min", "1 h 3 min", "34 sec": seconds)
    { int h = 0, m = 0, sec = 0; const char *c = dur;
      while (*c) { int v = atoi(c); while (*c && isdigit((unsigned char)*c)) c++; while (*c == ' ') c++;
        if (*c == 'h') h = v; else if (*c == 'm') m = v; else if (*c == 's') sec = v;
        while (*c && !isdigit((unsigned char)*c)) c++; }
      q.duration = h * 3600 + m * 60 + sec; }
    char tags[600];
    size_t o = 0;
    for (const char *c = title; *c && o + 2 < sizeof tags; c++) { unsigned char ch = (unsigned char)*c; tags[o++] = isalnum(ch) ? (char)tolower(ch) : ' '; }
    tags[o] = 0;
    if (any_never(tags)) continue;
    char page[600];
    snprintf(page, sizeof page, "https://www.xvideos.com%s", href);
    snprintf(q.ext, sizeof q.ext, "mp4");
    q.width = 1280; q.height = 720; q.guess = 1; q.rating = LV_R_EXPLICIT;
    if (!post_fill(&q, img, img, page, page, dur, tags)) continue;
    q.clip = clip_in(card, end, "data-pvv=");
    out[(*n)++] = q;
  }
  return out;
}
// ---------- the episode sites: their list cards, then each episode's page ----------
static int dur_of(const char *t) { int a = 0, b = 0, c = 0, n = sscanf(t, "%d:%d:%d", &a, &b, &c); return n == 3 ? a * 3600 + b * 60 + c : n == 2 ? a * 60 + b : 0; }
static void words_of(const char *in, char *out, size_t cap) {
  size_t o = 0;
  for (const char *c = in; *c && o + 2 < cap; c++) { unsigned char ch = (unsigned char)*c; out[o++] = isalnum(ch) ? (char)tolower(ch) : ' '; }
  out[o] = 0;
}
static LvPost *episodes_parse(const LvSite *s, const char *text, int *n) {
  const char *mark = s->kind == BK_HCITY ? "class=\"outer-item\"" : "id=\"playvideo_";
  int cap = 0;
  for (const char *p = strstr(text, mark); p; p = strstr(p + 1, mark)) cap++;
  LvPost *out = calloc(cap + 1, sizeof *out);
  if (!out) return NULL;
  for (const char *p = strstr(text, mark); p; ) {
    const char *next = strstr(p + 1, mark);
    const char *end = next ? next : text + strlen(text);
    LvPost q;
    memset(&q, 0, sizeof q);
    char href[400] = "", img[600] = "", title[300] = "", dur[24] = "", file[600] = "";
    if (s->kind == BK_HCITY) {
      attr(p, end, "href=", href, sizeof href);
      // (its links go through a counter, /click/1-2/video/...: the page itself is /video/...)
      char *ck = strstr(href, "/click/");
      if (ck) { char *v = strstr(ck, "/video/"); if (v) memmove(ck, v, strlen(v) + 1); }
      char *h0 = strstr(href, "://");
      if (h0) { char *sl = strchr(h0 + 3, '/'); if (sl) memmove(href, sl, strlen(sl) + 1); } // (the path: the base goes back on below)
      const char *im = strstr(p, "<img");
      if (im && im < end) { attr(im, end, "src=", img, sizeof img); attr(im, end, "alt=", title, sizeof title); }
      const char *d = strstr(p, "class=\"time\">");
      if (d && d < end) { d += 13; size_t k = 0; while (d[k] && d[k] != '<' && k < sizeof dur - 1) { dur[k] = d[k]; k++; } dur[k] = 0; }
      const char *tr = strstr(p, "class=\"trailer\"");
      if (tr && tr < end) q.clip = clip_in(tr, end, "src=");
      q.duration = dur_of(dur);
      q.width = 320; q.height = 180; q.guess = 1;
      unsigned long long h = 1469598103934665603ull;
      for (const char *x = href; *x; x++) h = (h ^ (unsigned char)*x) * 1099511628211ull;
      q.id = (long long)(h >> 1);
    } else {
      char id[24] = "";
      sscanf(p + strlen(mark), "%23[0-9]", id);
      q.id = atoll(id);
      attr(p, end, "href=", href, sizeof href);
      const char *im = strstr(p, "<img");
      if (im && im < end) { char rel[300] = ""; attr(im, end, "src=", rel, sizeof rel); snprintf(img, sizeof img, "%s%s", rel[0] == '/' ? s->base : "", rel); attr(im, end, "title=", title, sizeof title); }
      // ("16 Min": the last of the card's details)
      const char *m = strstr(p, " Min<");
      if (m && m < end) { const char *b = m; while (b > p && isdigit((unsigned char)b[-1])) b--; q.duration = atoi(b) * 60; }
      snprintf(file, sizeof file, "%s/media/videos/hd/%lld.mp4", s->base, q.id); // (its "hd" copy: 480 lines, the Vita's screen)
      q.width = 276; q.height = 460;
    }
    p = next;
    unent(title);
    char *const clip = q.clip;
    q.clip = NULL;
    char tags[600];
    words_of(title, tags, sizeof tags);
    if (!q.id || href[0] != '/' || strncmp(img, "http", 4) || any_never(tags)) { free(clip); continue; }
    char page[600];
    snprintf(page, sizeof page, "%s%s", s->base, href);
    snprintf(q.ext, sizeof q.ext, "mp4");
    q.rating = LV_R_EXPLICIT;
    if (!post_fill(&q, img, img, file[0] ? file : page, page, dur, tags)) { free(clip); continue; }
    q.clip = clip;
    out[(*n)++] = q;
  }
  return out;
}
// ---------- the sites added 2026-12 ----------
static unsigned long long fnv(const char *x) { unsigned long long h = 1469598103934665603ull; for (; *x; x++) h = (h ^ (unsigned char)*x) * 1099511628211ull; return h >> 1; }
// (a quoted value after key, in a page's own data: key:"..." (escapes as / kept out))
static int jsval(const char *p, const char *end, const char *key, char *out, size_t cap) {
  out[0] = 0;
  const char *a = strstr(p, key);
  if (!a || a >= end) return 0;
  a += strlen(key);
  size_t o = 0;
  for (; *a && *a != '"' && a < end && o + 1 < cap; a++) {
    if (*a == '\\' && a[1] == 'u' && a + 6 <= end) { unsigned v = 0; sscanf(a + 2, "%4x", &v); out[o++] = v < 128 ? (char)v : '?'; a += 5; continue; }
    if (*a == '\\' && a[1]) a++;
    out[o++] = *a;
  }
  out[o] = 0;
  return o > 0;
}
// (an address with spaces in it, as Hentaigasm's are: each one as %20)
static void spaces_enc(const char *in, char *out, size_t cap) {
  size_t o = 0;
  for (; *in && o + 4 < cap; in++) { if (*in == ' ') { memcpy(out + o, "%20", 3); o += 3; } else out[o++] = *in; }
  out[o] = 0;
}
// HentaiWorld: its cards draw their covers with script, the page's data names them all:
// slug:"...",title:"...", ... coverSmallUrl:"...", ... durationSec:975
static LvPost *hworld_parse(const LvSite *s, const char *text, int *n) {
  int cap = 0;
  for (const char *p = strstr(text, ",slug:\""); p; p = strstr(p + 1, ",slug:\"")) cap++;
  LvPost *out = calloc(cap + 1, sizeof *out);
  if (!out) return NULL;
  for (const char *p = strstr(text, ",slug:\""); p; p = strstr(p + 1, ",slug:\"")) {
    const char *next = strstr(p + 1, ",slug:\"");
    const char *end = next ? next : text + strlen(text);
    char slug[200], title[300], img[600], dur[16];
    if (!jsval(p, end, ",slug:\"", slug, sizeof slug) || !jsval(p, end, ",title:\"", title, sizeof title)) continue;
    if (!jsval(p, end, "coverSmallUrl:\"", img, sizeof img) && !jsval(p, end, "thumbSmallUrl:\"", img, sizeof img)) continue;
    if (strncmp(img, "http", 4)) continue;
    const char *d = strstr(p, "durationSec:");
    LvPost q;
    memset(&q, 0, sizeof q);
    q.duration = d && d < end ? atoi(d + 12) : 0;
    snprintf(dur, sizeof dur, "%d:%02d", q.duration / 60, q.duration % 60);
    char page[400], tags[600];
    snprintf(page, sizeof page, "%s/videos/%s", s->base, slug);
    int dup = 0;
    for (int k = 0; k < *n; k++) if (!strcmp(out[k].page, page)) dup = 1;
    if (dup) continue;
    unent(title);
    words_of(title, tags, sizeof tags);
    if (any_never(tags)) continue;
    q.id = (long long)fnv(page);
    q.width = 268; q.height = 394;
    snprintf(q.ext, sizeof q.ext, "mp4");
    q.rating = LV_R_EXPLICIT;
    if (!post_fill(&q, img, img, page, page, dur, tags)) continue;
    const char *c5 = strstr(img, "cover-268.webp"); // (its cover twice as large, for a big card)
    if (c5 && (q.mid = sdup(img)) != NULL) memcpy(q.mid + (c5 - img), "cover-536", 9);
    if (jsval(p, end, "previewUrl:\"", img, sizeof img) && !strncmp(img, "https://", 8) && strstr(img, ".mp4")) q.clip = sdup(img);
    out[(*n)++] = q;
  }
  return out;
}
// Hentai Moon: its cards, <div class="item"> with the video's link and title, the picture's
// data-original, the length in class="duration"
static LvPost *hmoon_parse(const char *text, int *n) {
  static const char mark[] = "<div class=\"item";
  int cap = 0;
  for (const char *p = strstr(text, mark); p; p = strstr(p + 1, mark)) cap++;
  LvPost *out = calloc(cap + 1, sizeof *out);
  if (!out) return NULL;
  for (const char *p = strstr(text, mark); p; ) {
    const char *next = strstr(p + 1, mark);
    const char *end = next ? next : text + strlen(text);
    char page[400] = "", title[300] = "", img[600] = "", dur[24] = "";
    const char *a = strstr(p, "href=\"");
    if (a && a < end) attr(a, end, "href=", page, sizeof page);
    if (a && a < end) attr(a, end, "title=", title, sizeof title);
    const char *im = strstr(p, "data-original=");
    if (im && im < end) attr(im, end, "data-original=", img, sizeof img);
    const char *d = strstr(p, "class=\"duration\">");
    if (d && d < end) { d += 17; size_t k = 0; while (d[k] && d[k] != '<' && k < sizeof dur - 1) { dur[k] = d[k]; k++; } dur[k] = 0; }
    p = next;
    const char *v = strstr(page, "/videos/");
    if (!v || strncmp(page, "http", 4) || strncmp(img, "http", 4)) continue;
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = atoll(v + 8);
    if (!q.id) continue;
    unent(title);
    char tags[600];
    words_of(title, tags, sizeof tags);
    if (any_never(tags)) continue;
    q.duration = dur_of(dur);
    q.width = 854; q.height = 480; q.guess = 1;
    snprintf(q.ext, sizeof q.ext, "mp4");
    q.rating = LV_R_EXPLICIT;
    if (post_fill(&q, img, img, page, page, dur, tags)) { q.mid = kvs_larger(img); out[(*n)++] = q; } // (its video page: lv_kvs_video finds the MP4 there)
  }
  return out;
}
// Hentaigasm: its posts' clip links (data-id, title, href), each with its picture
static LvPost *hgasm_parse(const char *text, int *n) {
  static const char mark[] = "class=\"clip-link\"";
  int cap = 0;
  for (const char *p = strstr(text, mark); p; p = strstr(p + 1, mark)) cap++;
  LvPost *out = calloc(cap + 1, sizeof *out);
  if (!out) return NULL;
  for (const char *p = strstr(text, mark); p; ) {
    const char *next = strstr(p + 1, mark);
    const char *end = next ? next : text + strlen(text);
    char id[24] = "", title[300] = "", page[400] = "", raw[600] = "", img[700];
    const char *tagend = strchr(p, '>');
    if (!tagend || tagend > end) tagend = end;
    attr(p, tagend, "data-id=", id, sizeof id);
    attr(p, tagend, "title=", title, sizeof title);
    attr(p, tagend, "href=", page, sizeof page);
    const char *im = strstr(p, "<img");
    if (im && im < end) attr(im, end, "src=", raw, sizeof raw);
    p = next;
    if (!atoll(id) || strncmp(page, "https://hentaigasm.com/", 23) || strncmp(raw, "http", 4)) continue; // (its own posts: not its ads)
    int dup = 0; // (its sidebar repeats some of the list's)
    for (int k = 0; k < *n; k++) if (out[k].id == atoll(id)) dup = 1;
    if (dup) continue;
    spaces_enc(raw, img, sizeof img);
    unent(title);
    char tags[600];
    words_of(title, tags, sizeof tags);
    if (any_never(tags)) continue;
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = atoll(id);
    q.width = 320; q.height = 180; q.guess = 1;
    snprintf(q.ext, sizeof q.ext, "mp4");
    q.rating = LV_R_EXPLICIT;
    if (post_fill(&q, img, img, page, page, "", tags)) out[(*n)++] = q;
  }
  return out;
}
// The card sites: each link to a video that has a picture (in it, or just ahead of it), its name and its length
static int card_clock(const char *p, const char *end) { // (">16:29<" in the card: seconds)
  for (; p < end && *p; p++) {
    if (*p != '>') continue;
    const char *c = p + 1;
    while (c < end && isspace((unsigned char)*c)) c++;
    int v[3] = {0}, n = 0, d = 0;
    for (; c < end && (isdigit((unsigned char)*c) || (*c == ':' && d)); c++) { if (*c == ':') { if (++n > 2) break; d = 0; } else if (++d > 3) break; else v[n] = v[n] * 10 + *c - '0'; }
    while (c < end && isspace((unsigned char)*c)) c++;
    if (c < end && *c == '<' && n && n <= 2 && d == 2) return n == 2 ? v[0] * 3600 + v[1] * 60 + v[2] : v[0] * 60 + v[1];
  }
  return 0;
}
// ---------- hanimu.tv (BK_HANIMU) ----------
// An episode by its own words for it: its names in every language, its series, its studio, its tags; and what it says it's about
static int hanimu_never(const Json *j, int it) {
  static const char *const NAMES[] = {"romaji", "english", "native"};
  char t[4096], w[4096];
  int no = 0;
  for (int k = 0; k < 6 && !no; k++) {
    const int of = k < 3 ? json_get(j, it, "titles") : k == 3 ? it : json_get(j, it, k == 4 ? "series" : "studio");
    json_gs(j, of, k < 3 ? NAMES[k] : k == 3 ? "title" : "name", t, sizeof t);
    words_of(t, w, sizeof w);
    no = lv_torrent_never(t) || lv_wide_minors(w);
  }
  const int tags = json_get(j, it, "tags");
  for (int x = tags >= 0 && j->t[tags].type == J_ARR && j->t[tags].size ? tags + 1 : -1, k = 0; x >= 0 && !no && k < j->t[tags].size; k++, x = j->t[x].next) {
    char g[200], u[200];
    json_str(j, x, g, sizeof g);
    words_of(g, u, sizeof u);
    no = card_minors(u, 1) || lv_wide_minors(u) || any_never(u);
    for (char *c = g; *c; c++) if (*c == ' ') *c = '_';
    no = no || any_never(g);
  }
  json_gs(j, it, "description", t, sizeof t);
  words_of(t, w, sizeof w);
  return no || any_never(w) || card_minors(w, 0) || lv_wide_minors(w);
}
static LvPost *hanimu_parse(const LvSite *s, const char *text, size_t len, int *n) {
  Json j;
  if (json_parse(&j, text, len) != 0) return NULL;
  const int list = j.n > 0 && j.t[0].type == J_OBJ ? json_get(&j, 0, "items") : -1;
  LvPost *out = list >= 0 && j.t[list].type == J_ARR ? calloc((size_t)j.t[list].size + 1, sizeof *out) : NULL;
  if (!out) { json_free(&j); return NULL; }
  const size_t bl = strlen(s->base);
  for (int i = 0, k = list + 1; i < j.t[list].size; i++, k = j.t[k].next) {
    if (j.t[k].type != J_OBJ) continue;
    char slug[200], title[300], page[600], file[600], pic_url[700], still[700], tg[2400];
    const int video = json_get(&j, k, "video"), images = json_get(&j, k, "images"), tags = json_get(&j, k, "tags");
    json_gs(&j, k, "slug", slug, sizeof slug);
    json_gs(&j, k, "title", title, sizeof title);
    json_gs(&j, k, "url", page, sizeof page);
    json_gs(&j, video, "hls", file, sizeof file);
    json_gs(&j, images, "thumb", pic_url, sizeof pic_url);
    json_gs(&j, images, "still", still, sizeof still);
    // (its own addresses, and only those)
    if (!slug[0] || !title[0] || strncmp(page, s->base, bl) || strncmp(page + bl, "/hentai/", 8) || strncmp(file, s->base, bl) || file[bl] != '/' || !strstr(file, ".m3u8")) continue;
    if (strncmp(pic_url, "https://", 8)) snprintf(pic_url, sizeof pic_url, "%s", still);
    if (strncmp(pic_url, "https://", 8) || hanimu_never(&j, k)) continue;
    // (its name first, as one word, then its tags, each one word)
    size_t o = 0;
    for (const char *c = title; *c && o < 300; c++) tg[o++] = *c == ' ' ? '_' : (char)tolower((unsigned char)*c);
    for (int t = 0, x = tags + 1; tags >= 0 && j.t[tags].type == J_ARR && t < j.t[tags].size && o + 220 < sizeof tg; t++, x = j.t[x].next) {
      char g[200];
      json_str(&j, x, g, sizeof g);
      if (!g[0]) continue;
      tg[o++] = ' ';
      for (const char *c = g; *c; c++) tg[o++] = *c == ' ' ? '_' : (char)tolower((unsigned char)*c);
    }
    tg[o] = 0;
    LvPost q = {0};
    q.id = (long long)(fnv(slug) >> 1);
    if (!post_fill(&q, pic_url, !strncmp(still, "https://", 8) ? still : pic_url, file, page, page, tg)) continue;
    q.mid = larger(strncmp(still, "https://", 8) ? "" : still);
    snprintf(q.ext, sizeof q.ext, "mp4");
    // (what's fetched of it is 720p, or the largest it has below that: hls.h)
    const int h = (int)json_gn(&j, video, "height");
    q.height = h > 0 && h < 720 ? h : 720; q.width = (q.height * 16 / 9 + 1) & ~1;
    q.duration = (int)json_gn(&j, k, "duration");
    q.rating = LV_R_EXPLICIT; q.sized = 2;
    const int d = json_get(&j, video, "dub"), e = json_get(&j, video, "englishDub");
    q.dub = (e >= 0 && j.t[e].type == J_TRUE) || (d >= 0 && j.t[d].type != J_NULL && j.t[d].type != J_FALSE);
    out[(*n)++] = q;
  }
  json_free(&j);
  return out;
}
// ---------- hentai.yoga (BK_HYOGA) ----------
// (a card of its search: "<a href=".../series/some-show/episode/133" class="... episode-card" ...><meta itemprop="name"
//  content="Some Show Episode 1">...". Its pictures lie beside its video, which every episode has at 720, 480 and 360 lines)
static LvPost *hyoga_parse(const LvSite *s, const char *text, int *n) {
  static const char mark[] = "/episode/";
  int cap = 0;
  for (const char *p = strstr(text, "episode-card"); p; p = strstr(p + 1, "episode-card")) cap++;
  LvPost *out = calloc((size_t)cap + 1, sizeof *out);
  if (!out) return NULL;
  const size_t bl = strlen(s->base);
  for (const char *p = strstr(text, "<a href="), *next; p && *n < cap; p = next) {
    next = strstr(p + 8, "<a href=");
    const char *const gt = strchr(p, '>'), *const end = next ? next : p + strlen(p);
    if (!gt) break;
    char page[500], cls[120], name[300], about[2400], img[500], w[2400], tg[300], file[520], *at;
    if (gt > end || !attr(p, gt, "class=", cls, sizeof cls) || !strstr(cls, "episode-card") || !attr(p, gt, "href=", page, sizeof page)) continue;
    unent(page);
    // (its own, and only those)
    if (strncmp(page, s->base, bl) || strncmp(page + bl, "/series/", 8) || !(at = strstr(page, mark)) || !isdigit((unsigned char)at[sizeof mark - 1])) continue;
    attr(gt, end, "itemprop=\"name\" content=", name, sizeof name);
    attr(gt, end, "itemprop=\"description\" content=", about, sizeof about);
    attr(gt, end, "itemprop=\"thumbnailUrl\" content=", img, sizeof img);
    unent(name); unent(about); unent(img);
    if (!name[0] || strncmp(img, "https://", 8) || !(at = strrchr(img, '/')) || at - img < 9) continue;
    words_of(about, w, sizeof w);
    if (any_never(w) || left_out(card_minors(w, 0) || lv_wide_minors(w))) continue;
    // (the show's name is in its address too, where the card's own says it otherwise)
    snprintf(w, sizeof w, "%s %s", name, page + bl + 8);
    if (lv_torrent_never(w)) continue;
    words_of(w, about, sizeof about);
    if (left_out(lv_wide_minors(about))) continue;
    size_t o = 0;
    for (const char *c = name; *c && o < sizeof tg - 1; c++) tg[o++] = *c == ' ' ? '_' : (char)tolower((unsigned char)*c);
    tg[o] = 0;
    snprintf(file, sizeof file, "%.*s/play_720p.mp4", (int)(at - img), img);
    LvPost q = {0};
    q.id = (long long)(fnv(page) >> 1);
    if (!post_fill(&q, img, img, file, page, page, tg)) continue;
    char dur[40];
    int h = 0, m = 0, sec = 0;
    if (attr(gt, end, "itemprop=\"duration\" content=", dur, sizeof dur) && !strncmp(dur, "PT", 2))
      for (const char *c = dur + 2; *c; c++) { int v = 0, d = 0; while (isdigit((unsigned char)*c) && d++ < 6) v = v * 10 + *c++ - '0'; if (*c == 'H') h = v; else if (*c == 'M') m = v; else if (*c == 'S') sec = v; if (!*c) break; }
    q.duration = h * 3600 + m * 60 + sec;
    q.width = 1280; q.height = 720; q.sized = 2;
    snprintf(q.ext, sizeof q.ext, "mp4");
    q.rating = LV_R_EXPLICIT;
    out[(*n)++] = q;
  }
  return out;
}
int lv_hyoga_cut(const char *html) {
  int n = 0;
  for (const char *p = strstr(html, " episode-card\""); p; p = strstr(p + 1, " episode-card\"")) n++;
  return n >= 8;
}
int lv_hyoga_show_url(const char *page, char *out, size_t cap) {
  const char *a = page ? strstr(page, "/series/") : NULL, *e = a ? strstr(a + 8, "/episode/") : NULL;
  out[0] = 0;
  if (!e || e == a + 8 || memchr(a + 8, '/', (size_t)(e - a - 8))) return -1;
  if (snprintf(out, cap, "%.*s/series/episodes/%.*s", (int)(a - page), page, (int)(e - a - 8), a + 8) < (int)cap) return 0;
  out[0] = 0;
  return -1;
}
// ---------- torrents (BK_DEBRID) ----------
int lv_torrent_never(const char *name) {
  // (names there are often in Japanese or Chinese)
  static const char *const CJK[] = {"\u30ed\u30ea", "\u30b7\u30e7\u30bf", "\u5e7c\u5973", "\u5c0f\u5b66", "\u4e2d\u5b66", "\u9ad8\u6821", "\u5c0f\u5b78", "\u4e2d\u5b78", "\u5973\u5b50\u6821\u751f", "\u5973\u5b50\u9ad8\u751f", "\u5b66\u5712", "\u5b66\u6821", "\u751f\u5f92",
                                    "\u5b66\u56ed", "\u5b78\u5712", "\u5b78\u6821", "\u5b66\u751f", "\u5b78\u751f", "\u841d\u8389", "\u863f\u8389", "\u6b63\u592a", "\u5150\u7ae5", "\u513f\u7ae5", "\u5c11\u5973", NULL};
  char w[600];
  for (int k = 0; CJK[k]; k++) if (strstr(name, CJK[k])) return 1;
  words_of(name, w, sizeof w);
  return any_never(w) || left_out(card_minors(w, 1));
}
int lv_name_ep(const char *s) {
  size_t n = strlen(s), a = n;
  while (a && isdigit((unsigned char)s[a - 1])) a--;
  return a && n - a >= 1 && n - a <= 2 && !isalnum((unsigned char)s[a - 1]) ? atoi(s + a) : 0;
}
// ("08", "08v2", "1-4", "01~02 END", "01 a 08" from s on, up to e: how much of it; 0: it's no such thing)
static size_t ep_num(const char *s, const char *e, int *a, int *b) {
  const char *p = s;
  int n = 0, v = 0;
  while (p < e && isdigit((unsigned char)*p) && n < 4) { v = v * 10 + (*p++ - '0'); n++; }
  if (!n || n > 3 || !v) return 0;
  *a = *b = v;
  if (p + 1 < e && *p == 'v' && isdigit((unsigned char)p[1])) p += 2;
  const char *q = p;
  while (q < e && *q == ' ') q++;
  if (q < e && (*q == '-' || *q == '~' || *q == '&' || *q == '+' || (q > p && q + 2 < e && *q == 'a' && q[1] == ' ' && isdigit((unsigned char)q[2])))) {
    q++;
    while (q < e && (*q == ' ' || *q == 'E' || *q == 'e')) q++;
    int m = 0, w = 0;
    while (q < e && isdigit((unsigned char)*q) && m < 4) { w = w * 10 + (*q++ - '0'); m++; }
    if (m && m < 4 && w > v && w - v < 40) { *b = w; p = q; }
  }
  return (p < e && (isalnum((unsigned char)*p) || *p == '.')) ? 0 : (size_t)(p - s);
}
int lv_torrent_name(const char *name, char *show, size_t cap, int *last) {
  static const char *const CUT[] = {"1080p", "720p", "480p", "2160p", "540p", "4k", "web", "webrip", "web-dl", "bd", "bdrip", "bdremux", "dvd", "dvdrip", "x264", "x265", "h264", "hevc", "uncensored", "censored", "subbed", "raw", "raws",
                                    "eng", "english", "multi", "subfrench", "vostfr", "batch", "complete", "remux", NULL};
  char t[400]; size_t o = 0;
  int a = 0, b = 0, season = 0;
  if (cap) show[0] = 0;
  // (what's in brackets: a number of its own is the episode; the rest is the group, the quality)
  for (const char *p = name; *p && o + 2 < sizeof t; ) {
    const int wide = !strncmp(p, "\u3010", 3);
    if (*p == '[' || *p == '(' || wide) {
      const char *s = p + (wide ? 3 : 1), *e = wide ? strstr(s, "\u3011") : strchr(s, *p == '[' ? ']' : ')');
      if (!e) { p = s; continue; }
      int x, y;
      while (s < e && *s == ' ') s++;
      if (!a && o && ep_num(s, e, &x, &y)) { a = x; b = y; }
      p = e + (wide ? 3 : 1);
      if (o && t[o - 1] != ' ') t[o++] = ' ';
      continue;
    }
    t[o++] = *p == '_' ? ' ' : *p; p++;
  }
  t[o] = 0;
  { char *d = strrchr(t, '.'); if (d && strlen(d) >= 3 && strlen(d) <= 5 && d > t && !strchr(d, ' ')) *d = 0; } // (a file's ending)
  if (!strchr(t, ' ')) for (char *c = t; *c; c++) if (*c == '.') *c = ' ';
  // (where its number stands, or the first word about the file: the name ends there)
  size_t end = strlen(t);
  for (size_t k = 0; k < end; k++) {
    if (k && t[k - 1] != ' ') continue;
    const char *w = t + k, *stop = t + end;
    const size_t l = strcspn(w, " ");
    int x = 0, y = 0, s1, e1, at = 0;
    if ((*w == 'S' || *w == 's') && sscanf(w + 1, "%2dE%n%2d", &s1, &at, &e1) == 2 && at) { season = s1; ep_num(w + 1 + at, stop, &x, &y); if (!x) x = y = e1; }
    else if (k && (!strncasecmp(w, "episode ", 8) || !strncasecmp(w, "ep ", 3) || !strncasecmp(w, "ep. ", 4) || !strncasecmp(w, "vol ", 4) || !strncasecmp(w, "vol. ", 5))) ep_num(w + l + 1, stop, &x, &y);
    else if (k && *w == '#') ep_num(w + 1, stop, &x, &y);
    else if (k > 2 && !strncmp(w, "- ", 2)) ep_num(w + 2, stop, &x, &y);
    else if (k && isdigit((unsigned char)*w) && ep_num(w, stop, &x, &y) && y == x) x = y = 0; // (a bare number may be the show's own: "name 2"; "1-4" isn't)
    int cut = x > 0;
    for (int c = 0; k && CUT[c] && !cut; c++) cut = strlen(CUT[c]) == l && !strncasecmp(w, CUT[c], l);
    if (!cut) continue;
    if (x) { a = x; b = y; }
    end = k;
  }
  while (end && (t[end - 1] == ' ' || t[end - 1] == '-' || t[end - 1] == '/' || t[end - 1] == '|')) end--;
  t[end] = 0;
  char *s = t;
  while (*s == ' ' || *s == '-') s++;
  if (season > 1) snprintf(show, cap, "%s %d", s, season); else snprintf(show, cap, "%s", s);
  *last = b;
  return a;
}
// Which torrents are wanted, and which of them first (lv_torrent_wish): as Settings has it, for whichever thread reads the next list
static LvTorrentWish twish;
void lv_torrent_wish(const LvTorrentWish *w) { twish = *w; }
static int torrent_sharp(const char *t) { // (the kind it is, as LvTorrentWish has them)
  return strcasestr(t, "2160p") || strcasestr(t, "4k") ? LV_TQ_4K : strcasestr(t, "1080p") ? LV_TQ_1080 : strcasestr(t, "720p") ? LV_TQ_720 : strcasestr(t, "480p") || strcasestr(t, "540p") || strcasestr(t, "576p") || strcasestr(t, "360p") ? LV_TQ_480 : LV_TQ_UNSAID;
}
static int torrent_heavy(const char *t) {
  static const char *const H[] = {"hevc", "x265", "h265", "h.265", "av1", "10bit", "10-bit"};
  for (int k = 0; k < (int)(sizeof H / sizeof *H); k++) if (strcasestr(t, H[k])) return 1;
  return 0;
}
static int has_word(const char *t, const char *w) { // (on its own: "eng", not "vengeance". What isn't of A to Z: anywhere)
  const size_t n = strlen(w);
  if ((unsigned char)w[0] >= 128) return strstr(t, w) != NULL;
  for (const char *p = t; (p = strcasestr(p, w)); p++) if ((p == t || !isalnum((unsigned char)p[-1])) && !isalnum((unsigned char)p[n])) return 1;
  return 0;
}
static const struct { const char *name, *says[9]; } TLANG[] = { // ("multi" is all of them)
  {"Any", {0}}, {"English", {"eng", "english", "engsub", "engsubs", "en-sub"}}, {"Spanish", {"esp", "spa", "spanish", "espa\u00f1ol", "espanol", "castellano", "latino"}}, {"French", {"vostfr", "french", "subfrench", "fre", "fran\u00e7ais"}},
  {"German", {"ger", "german", "deutsch", "gersub"}}, {"Portuguese", {"portuguese", "pt-br", "ptbr", "por", "legendado", "portugu\u00eas"}}, {"Italian", {"ita", "italian", "italiano", "subita"}},
  {"Russian", {"rus", "russian", "\u0440\u0443\u0441"}}, {"Chinese", {"chs", "cht", "chinese", "big5", "\u5b57\u5e55", "\u4e2d\u6587", "\u7e41\u9ad4", "\u7b80\u4f53"}}, {"No subtitles", {"raw", "raws"}}};
const char *lv_torrent_lang(int k) { return k >= 0 && k < (int)(sizeof TLANG / sizeof *TLANG) ? TLANG[k].name : NULL; }
static int torrent_speaks(const char *t, int lang) {
  if (!lv_torrent_lang(lang) || !lang) return 0;
  for (int k = 0; k < 9 && TLANG[lang].says[k]; k++) if (has_word(t, TLANG[lang].says[k])) return 1;
  return lang != 9 && (has_word(t, "multi") || has_word(t, "multisub") || has_word(t, "multi-subs"));
}
static int torrent_uncut(const char *t) { return has_word(t, "uncensored") || has_word(t, "decensored") || has_word(t, "uncen") || strstr(t, "\u7121\u4fee\u6b63") || strstr(t, "\u65e0\u4fee\u6b63") || strstr(t, "\u65e0\u7801") || strstr(t, "\u7121\u78bc"); }
static int torrent_mb(const char *p, const char *end) { // (what the list says a torrent's size is: "1.4 GiB". 0: it doesn't)
  const char *z = strstr(p, "<nyaa:size>");
  double v = 0; char u[8] = "";
  if (!z || z > end || sscanf(z + 11, "%lf %7[A-Za-z]", &v, u) < 2 || !(v > 0) || v > 1e6) return 0;
  v *= u[0] == 'T' ? 1048576 : u[0] == 'G' ? 1024 : u[0] == 'M' ? 1 : u[0] == 'K' ? 1 / 1024.0 : 0;
  return v > 1e8 ? 100000000 : v < 1 ? 1 : (int)v;
}
// (how much it's wanted: the most first. mb: what an episode of it takes. -1: not at all)
static int torrent_worth(const LvTorrentWish *w, const char *t, int seeds, int mb) {
  const int q = torrent_sharp(t), heavy = torrent_heavy(t), uncut = torrent_uncut(t);
  if ((w->no & q) || (w->most_mb && mb > w->most_mb) || (heavy && w->heavy == 1) || (!uncut && w->uncut == 2)) return -1;
  const int sharp = q == LV_TQ_4K ? 4 : q == LV_TQ_1080 ? 3 : q == LV_TQ_720 ? 2 : q == LV_TQ_480 ? 1 : 0, near_ = seeds > 999 ? 999 : seeds;
  int v;
  switch (w->sort) {
    case LV_TS_QUALITY: v = sharp * 1000 + near_; break;
    case LV_TS_QSIZE: v = sharp * 10000 + (mb / 4 > 9999 ? 9999 : mb / 4); break;
    case LV_TS_SEEDS: v = seeds > 99999 ? 99999 : seeds; break;
    case LV_TS_SIZE: v = mb > 99999 ? 99999 : mb; break;
    case LV_TS_SMALL: v = !mb || mb > 99998 ? 0 : 99999 - mb; break;
    default: { // (what plays best here first)
      static const signed char BEST[] = {34, 34, 40, 30, 0};
      v = (BEST[sharp] - (heavy && !w->heavy ? 20 : 0) + 20) * 1000 + near_;
    }
  }
  const int last = heavy && !w->heavy && w->sort > LV_TS_VITA && w->sort < LV_TS_N;
  return v + 100000 * ((last ? 0 : 4) + (torrent_speaks(t, w->lang) ? 2 : 0) + (uncut && w->uncut == 1));
}
// ("Group \u00b7 1080p \u00b7 52 seeders", as much of it as the torrent's name says. The group's what's in brackets before all else)
static void torrent_said(const char *t, int seeds, char *out, size_t cap) {
  static const char *const SHARP[][2] = {{"2160p", "4K"}, {"4k", "4K"}, {"1080p", "1080p"}, {"720p", "720p"}, {"540p", "540p"}, {"480p", "480p"}};
  size_t n = 0;
  out[0] = 0;
  while (*t == ' ') t++;
  if (*t == '[') {
    size_t l = strcspn(++t, "]");
    if (t[l] == ']' && l > 1 && l < 200) {
      if (l > 26) { l = 26; while (l && ((unsigned char)t[l] & 0xC0) == 0x80) l--; } // (never through the middle of a letter)
      int says = 0; // (letters, and not how sharp it is)
      for (size_t k = 0; k < l; k++) says |= isalpha((unsigned char)t[k]) || (unsigned char)t[k] >= 128;
      for (int k = 0; k < (int)(sizeof SHARP / sizeof *SHARP); k++) if (!strncasecmp(t, SHARP[k][0], strlen(SHARP[k][0]))) says = 0;
      if (says) n = (size_t)snprintf(out, cap, "%.*s", (int)l, t);
    }
  }
  for (int k = 0; k < (int)(sizeof SHARP / sizeof *SHARP) && n < cap; k++) if (strcasestr(t, SHARP[k][0])) { n += (size_t)snprintf(out + n, cap - n, "%s%s", n ? " \u00b7 " : "", SHARP[k][1]); break; }
  if (n < cap) snprintf(out + n, cap - n, seeds == 1 ? "%s%d seeder" : "%s%d seeders", n ? " \u00b7 " : "", seeds);
}
int lv_torrent_from(const char *page, const char *from, char *out, size_t cap) {
  if (!cap) return 0;
  out[0] = 0;
  const char *h = page ? strstr(page, "://") : NULL, *v = h ? strstr(h, "/view/") : NULL;
  if (!v || !strchr(v, '#')) return 0;
  h += 3;
  const int host = (int)strcspn(h, "/"), no = (int)strspn(v + 6, "0123456789");
  if (from && from[0]) snprintf(out, cap, "%.*s \u00b7 %s", host, h, from); else snprintf(out, cap, "%.*s \u00b7 torrent %.*s", host, h, no, v + 6);
  return 1;
}
static LvPost *torrents_read(const LvSite *s, const char *text, int *n, int films) { // (films: each is one whole film, whatever figures its name has)
  enum { MOST = 160, EACH = 24 };
  LvPost *out = calloc(MOST + 1, sizeof *out);
  const LvTorrentWish wish = twish;
  if (!out) return NULL;
  for (const char *p = strstr(text, "<item>"), *next; p && *n < MOST; p = next) {
    next = strstr(p + 6, "<item>");
    const char *end = next ? next : p + strlen(p);
    char title[400] = "", no[24] = "", hash[48] = "", seeds[12] = "", show[400];
    const char *t = strstr(p, "<title>"), *g = strstr(p, "/view/"), *h = strstr(p, "<nyaa:infoHash>"), *d = strstr(p, "<nyaa:seeders>");
    if (!t || !g || !h || t > end || g > end || h > end) continue;
    snprintf(title, sizeof title, "%.*s", (int)strcspn(t + 7, "<"), t + 7);
    snprintf(no, sizeof no, "%.*s", (int)strspn(g + 6, "0123456789"), g + 6);
    snprintf(hash, sizeof hash, "%.*s", (int)strcspn(h + 15, "<"), h + 15);
    if (d && d < end) snprintf(seeds, sizeof seeds, "%.*s", (int)strspn(d + 14, "0123456789"), d + 14);
    if (!no[0] || strlen(hash) != 40 || strspn(hash, "0123456789abcdefABCDEF") != 40) continue;
    for (char *c = hash; *c; c++) *c = (char)tolower((unsigned char)*c);
    unent(title);
    if (lv_torrent_never(title)) continue;
    int last = 0, first = films ? 0 : lv_torrent_name(title, show, sizeof show, &last), one = first;
    if (films) snprintf(show, sizeof show, "%s", title);
    char said[96]; torrent_said(title, atoi(seeds), said, sizeof said);
    const int eps = first && last > first ? last - first + 1 : 1, all = torrent_mb(p, end), worth = torrent_worth(&wish, title, atoi(seeds), all ? (all + eps - 1) / eps : 0);
    if (worth < 0) continue;
    if (!first) first = last = 1;
    if (last - first >= EACH) last = first + EACH - 1;
    // (its names, "one / another": each a post of its own, the first that fits the show is taken)
    for (char *nm = show, *sep; nm && *nm; nm = sep) {
      sep = strstr(nm, " / ");
      char *bar = strstr(nm, " | ");
      if (bar && (!sep || bar < sep)) sep = bar;
      if (films) sep = NULL;
      if (sep) { *sep = 0; sep += 3; }
      for (int e = first; e <= last && *n < MOST; e++) {
        char page[700], plain[300]; size_t o = 0;
        for (const char *c = nm; *c && o + 1 < sizeof plain; c++) plain[o++] = *c == ' ' || *c == '/' || *c == '?' || *c == '.' || *c == '#' ? '-' : *c;
        plain[o] = 0;
        if (!o) break;
        if (one) snprintf(page, sizeof page, "%s/view/%s#%s/%d/%s-episode-%d", s->base, no, hash, e, plain, e);
        else snprintf(page, sizeof page, "%s/view/%s#%s/0/%s", s->base, no, hash, plain);
        LvPost q = {0};
        q.id = (long long)fnv(page); q.score = worth; q.guess = 1; q.width = 1280; q.height = 720; q.rating = LV_R_EXPLICIT;
        snprintf(q.ext, sizeof q.ext, "mp4");
        q.preview = sdup(""); q.sample = sdup(""); q.file = sdup(""); q.page = sdup(page); q.source = sdup(""); q.tags = sdup(""); q.from = sdup(said);
        if (!q.preview || !q.sample || !q.file || !q.page || !q.source || !q.tags || !q.from) { lv_post_let(&q); break; }
        int at = (*n)++;
        for (; at && out[at - 1].score < q.score; at--) out[at] = out[at - 1];
        out[at] = q;
      }
    }
  }
  return out;
}
static LvPost *torrents_parse(const LvSite *s, const char *text, int *n) { return torrents_read(s, text, n, 0); }
LvPost *lv_torrents_films(const LvSite *s, const char *text, int *n) { *n = 0; return torrents_read(s, text, n, 1); }
#include "card_words.h"
// (the next link in a page: "<a href", or "<a" with its attributes on the lines after)
static const char *link_next(const char *p) { while ((p = strstr(p, "<a")) && !isspace((unsigned char)p[2])) p += 2; return p; }
static LvPost *cards_parse(const LvSite *s, const char *text, int *n) {
  const CardSite *c = card_site(s);
  if (!c) return calloc(1, sizeof(LvPost));
  const size_t bl = strlen(s->base);
  int cap = 0, room = 0;
  for (const char *p = link_next(text); p; p = link_next(p + 2)) cap++;
  if (cap > 96) cap = 96;
  LvPost *out = calloc((size_t)cap + 1, sizeof *out);
  if (!out) return NULL;
  const char *last = text;
  long long nos[96]; int nno = 0;
  for (const char *p = link_next(text), *next; p && room < cap; p = next) {
    next = link_next(p + 2);
    const char *gt = strchr(p, '>');
    if (!gt) break;
    const char *end = next ? next : gt + strlen(gt), *shut = strstr(gt, "</a>");
    char href[500], img[900] = "", title[300] = "", page[700], pic_url[1000];
    if (!attr(p, gt, "href=", href, sizeof href)) continue;
    unent(href);
    char *path = !strncmp(href, s->base, bl) ? href + bl : href, *way;
    if (path[0] != '/' || path[1] == '/' || strlen(path) < 12 || !strstr(path, c->mark) || strstr(path, "/blog") || strstr(path, "/tag/") || strstr(path, "/category/") || strstr(path, "/author/") || strstr(path, "/genre/")) continue;
    const char *im = strstr(gt, "<img"), *ie = NULL;
    if (im && (!shut || im > shut)) im = NULL;
    if (!im && c->before) for (const char *b = strstr(last, "<img"); b && b < p; b = strstr(b + 4, "<img")) im = b;
    if (!im || !(ie = strchr(im, '>'))) continue;
    if (!attr(im, ie, " data-src=", img, sizeof img) && !attr(im, ie, " src=", img, sizeof img)) continue;
    // (Hentaverse: a smaller one, by way of the site. The address of the picture itself is in it)
    if ((way = strstr(img, "/_next/image?url="))) {
      char raw[900]; size_t o = 0;
      for (const char *b = way + 17; *b && *b != '&' && o + 1 < sizeof raw; b++) {
        unsigned v;
        if (*b == '%' && sscanf(b + 1, "%2x", &v) == 1) { raw[o++] = (char)v; b += 2; } else raw[o++] = *b;
      }
      raw[o] = 0;
      snprintf(img, sizeof img, "%s", raw);
    }
    attr(p, gt, "title=", title, sizeof title);
    if (!title[0]) attr(p, gt, "aria-label=", title, sizeof title);
    if (!title[0]) attr(im, ie, "alt=", title, sizeof title);
    unent(title); unent(img);
    const size_t tl = strlen(title);
    if (tl > 10 && !strcmp(title + tl - 10, " thumbnail")) title[tl - 10] = 0;
    const char *from = im < p ? im : p;
    last = gt;
    char tags[600];
    words_of(title, tags, sizeof tags);
    const int no = any_never(tags) || left_out(card_minors(tags, 1) || lv_wide_minors(title));
    // (a coming episode's trailer isn't the episode)
    const long long id = (long long)fnv(path);
    if (no) { // (refused: by another link to it, under a shorter name, too)
      if (nno < 96) nos[nno++] = id;
      for (int k = 0; k < *n; k++) if (out[k].id == id) { lv_post_let(&out[k]); memmove(out + k, out + k + 1, (size_t)(--*n - k) * sizeof *out); memset(out + *n, 0, sizeof *out); room--; break; }
      continue;
    }
    if (!tags[0] || (!c->clips && strstr(tags, " preview")) || (strncmp(img, "https://", 8) && img[0] != '/')) continue;
    spaces_enc(img, pic_url, sizeof pic_url);
    if (img[0] == '/') { char rel[1000]; snprintf(rel, sizeof rel, "%s", pic_url); snprintf(pic_url, sizeof pic_url, "%s%.900s", s->base, rel); }
    snprintf(page, sizeof page, "%s%s", s->base, path);
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = id;
    int dup = 0;
    for (int k = 0; k < nno && !dup; k++) dup = nos[k] == id;
    for (int k = 0; k < *n && !dup; k++) dup = out[k].id == q.id;
    if (dup) continue;
    q.width = 320; q.height = 180; q.guess = 1;
    q.duration = card_clock(from, im < p ? p : shut ? shut : end);
    snprintf(q.ext, sizeof q.ext, "mp4");
    q.rating = LV_R_EXPLICIT;
    if (post_fill(&q, pic_url, pic_url, page, page, "", tags)) { out[(*n)++] = q; room++; } else break; // (no memory: those there are)
  }
  return out;
}
// (its page's file: the player's, or what its data calls contentUrl. Of several sizes 720p, then what's next best on the Vita: 1080p only
//  where there's nothing but that and less than 480p, or nothing said)
static int source_worth(const char *p, const char *e) { // (p to e: its tag, whose size or label says how large it is, or its address does)
  static const char *const SIZE[] = {"720", "480", "540", "576", "1080", "360", "1440", "2160"};
  const int n = (int)(sizeof SIZE / sizeof *SIZE);
  for (int k = 0; k < n; k++) for (const char *q = p; (q = strstr(q, SIZE[k])) && q < e; q++) {
    const char after = q[strlen(SIZE[k])];
    if (!isdigit((unsigned char)q[-1]) && !isdigit((unsigned char)after)) return n - k; // (a number of its own)
  }
  return 0;
}
static int cards_file(const char *html, char *out, size_t cap) {
  char raw[1000] = "";
  const char *v = strstr(html, "itemprop=\"contentUrl\"");
  if (v) attr(v, v + strlen(v), "content=", raw, sizeof raw);
  if (!strstr(raw, ".mp4")) {
    raw[0] = 0;
    int best = -1;
    for (const char *p = strstr(html, "<source "); p; p = strstr(p + 8, "<source ")) {
      const char *e = strchr(p, '>');
      char one[1000];
      if (!e || !(attr(p, e, " src=", one, sizeof one) || attr(p, e, "data-src=", one, sizeof one)) || !strstr(one, ".mp4")) continue;
      const int worth = source_worth(p, e);
      if (worth > best) { best = worth; snprintf(raw, sizeof raw, "%s", one); }
    }
  }
  if (!raw[0])
    for (const char *p = strstr(html, "\"contentUrl\":\""); p; p = strstr(p + 14, "\"contentUrl\":\"")) {
      if (jsval(p, p + strlen(p), "\"contentUrl\":\"", raw, sizeof raw) && strstr(raw, ".mp4")) break;
      raw[0] = 0;
    }
  unent(raw);
  char *big = strstr(raw, "/renditions/"); // (Hentaverse: it names the 1080p one; 720p, 480p and 360p lie beside it)
  if (big && (big = strstr(big, "/1080p.mp4"))) memcpy(big, "/720p.mp4", 10);
  if (strncmp(raw, "https://", 8) || strstr(raw, "/preview/") || strstr(raw, ".mp4.")) return 0;
  spaces_enc(raw, out, cap);
  return 1;
}
// HentaiMama: its episodes, <article class="item se episodes ..." id="post-84626">, the cover's alt its
// name, the link to /episodes/<slug>/
static LvPost *hmama_parse(const LvSite *s, const char *text, int *n) {
  static const char mark[] = "<article class=\"item se episodes";
  int cap = 0;
  for (const char *p = strstr(text, mark); p; p = strstr(p + 1, mark)) cap++;
  LvPost *out = calloc(cap + 1, sizeof *out);
  if (!out) return NULL;
  for (const char *p = strstr(text, mark); p; ) {
    const char *next = strstr(p + 1, mark);
    const char *end = next ? next : text + strlen(text);
    char page[400] = "", title[300] = "", img[600] = "", tags[600];
    const char *im = strstr(p, "<img ");
    if (im && im < end) { attr(im, end, "src=", img, sizeof img); attr(im, end, "alt=", title, sizeof title); }
    const char *a = strstr(p, "href=\"https://hentaimama.io/episodes/");
    if (a && a < end) attr(a, end, "href=", page, sizeof page);
    long long id = 0;
    const char *ip = strstr(p, "id=\"post-");
    if (ip && ip < end) id = atoll(ip + 9);
    p = next;
    if (!id || !page[0] || strncmp(img, "https://", 8) || !title[0]) continue;
    unent(title);
    words_of(title, tags, sizeof tags);
    if (any_never(tags)) continue;
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = id;
    q.width = 1280; q.height = 720; q.guess = 1;
    snprintf(q.ext, sizeof q.ext, "mp4");
    q.rating = LV_R_EXPLICIT;
    (void)s;
    if (post_fill(&q, img, img, page, page, "", tags)) out[(*n)++] = q;
  }
  return out;
}
LvPost *lv_hmama_episodes(const char *html, int *n) {
  static const char mark[] = "<a class=\"dt-se-item\"";
  int cap = 0;
  *n = 0;
  for (const char *p = strstr(html, mark); p; p = strstr(p + 1, mark)) cap++;
  LvPost *out = calloc((size_t)cap + 1, sizeof *out);
  for (const char *p = out ? strstr(html, mark) : NULL; p; ) {
    const char *next = strstr(p + 1, mark), *end = next ? next : p + strlen(p);
    char page[400] = "", img[600] = "", name[300], tags[600];
    attr(p, end, "href=", page, sizeof page);
    const char *im = strstr(p, "<img ");
    if (im && im < end) attr(im, end, "src=", img, sizeof img);
    p = next;
    const char *at = strstr(page, "/episodes/");
    if (strncmp(page, "https://", 8) || !at || !at[10] || strncmp(img, "https://", 8)) continue;
    snprintf(name, sizeof name, "%s", at + 10);
    for (char *c = name; *c; c++) if (*c == '-' || *c == '/') *c = ' ';
    words_of(name, tags, sizeof tags);
    if (any_never(tags)) continue;
    LvPost q;
    memset(&q, 0, sizeof q);
    unsigned h = 2166136261u;
    for (const char *c = page; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
    q.id = h; q.width = 1280; q.height = 720; q.guess = 1; q.rating = LV_R_EXPLICIT;
    snprintf(q.ext, sizeof q.ext, "mp4");
    if (post_fill(&q, img, img, page, page, "", tags)) out[(*n)++] = q;
  }
  return out;
}
int lv_hmama_post(const char *html, char *id, size_t cap) {
  id[0] = 0;
  const char *d = strstr(html, "data-post=\"");
  if (d) d += 11;
  else if ((d = strstr(html, "a: '")) || (d = strstr(html, "a:'"))) d = strchr(d, '\'') + 1;
  if (!d) return -1;
  size_t k = 0;
  while (isdigit((unsigned char)d[k]) && k + 1 < cap) { id[k] = d[k]; k++; }
  id[k] = 0;
  return k ? 0 : -1;
}
// (an address as JSON writes it: \/ as /, &#038; as &)
static void json_url(const char *a, const char *e, char *out, size_t cap) {
  size_t o = 0;
  for (; a < e && o + 1 < cap; a++) {
    if (*a == '\\' && a + 1 < e && a[1] == '/') continue;
    if (!strncmp(a, "&#038;", 6)) { out[o++] = '&'; a += 5; continue; }
    if (!strncmp(a, "&amp;", 5)) { out[o++] = '&'; a += 4; continue; }
    out[o++] = *a;
  }
  out[o] = 0;
}
int lv_hmama_embed(const char *json, char *url, size_t cap) {
  static const char *const want[] = {"dt_embed=hls-mp4", "dt_embed=r2-mp4", "dt_embed=rtmp", NULL};
  url[0] = 0;
  for (int w = 0; want[w]; w++)
    for (const char *p = strstr(json, "src=\\\""); p; p = strstr(p + 1, "src=\\\"")) {
      const char *a = p + 6, *e = strstr(a, "\\\"");
      if (!e || e - a > 900) continue;
      char u[1000];
      json_url(a, e, u, sizeof u);
      if (strstr(u, want[w]) && !strncmp(u, "https://hentaimama.io/", 22)) { snprintf(url, cap, "%s", u); return 0; }
    }
  return -1;
}
int lv_hmama_file(const char *html, char *url, size_t cap) {
  static const char *const want[] = {"720p", "480p", "", NULL}; // (720p: as sharp as the Vita's screen)
  url[0] = 0;
  for (int w = 0; want[w]; w++)
    for (const char *m = strstr(html, ".mp4"); m; m = strstr(m + 4, ".mp4")) {
      const char *b = m;
      while (b > html && b[-1] != '"' && b[-1] != '\'' && b[-1] != ' ' && m - b < 900) b--;
      char u[1000];
      json_url(b, m + 4, u, sizeof u);
      if (strncmp(u, "https://", 8) || (want[w][0] && !strstr(u, want[w]))) continue;
      snprintf(url, cap, "%s", u);
      return 0;
    }
  return -1;
}
// MioHentai: its posts as JSON: [{id, link, title:{rendered}, class_list:["tag-big-boobs", ...],
// yoast_head_json:{og_image:[{url}]}}]
static LvPost *mio_parse(const LvSite *s, const char *text, size_t len, int *n) {
  Json j;
  if (json_parse(&j, text, len) != 0) return NULL;
  if (j.t[0].type != J_ARR) { json_free(&j); return NULL; }
  LvPost *out = calloc((size_t)j.t[0].size + 1, sizeof *out);
  if (!out) { json_free(&j); return NULL; }
  for (int k = 0; k < j.t[0].size; k++) {
    int it = json_at(&j, 0, k);
    char page[400], title[300], img[600] = "", tags[900], words[900];
    json_gs(&j, it, "link", page, sizeof page);
    json_gs(&j, json_get(&j, it, "title"), "rendered", title, sizeof title);
    int yo = json_get(&j, it, "yoast_head_json"), og = yo >= 0 ? json_get(&j, yo, "og_image") : -1;
    if (og >= 0 && j.t[og].size > 0) json_gs(&j, json_at(&j, og, 0), "url", img, sizeof img);
    if (strncmp(page, s->base, strlen(s->base)) || strncmp(img, "https://", 8) || !title[0]) continue;
    // (its tags, "tag-big-boobs" as "big boobs", with the title's words: what's checked and searched)
    unent(title);
    size_t o = (size_t)snprintf(tags, sizeof tags, "%s", title);
    int cl = json_get(&j, it, "class_list");
    for (int c = 0; cl >= 0 && c < j.t[cl].size && o + 2 < sizeof tags; c++) {
      char t[96];
      json_str(&j, json_at(&j, cl, c), t, sizeof t);
      if (strncmp(t, "tag-", 4)) continue;
      for (char *x = t; *x; x++) if (*x == '-') *x = ' ';
      o += (size_t)snprintf(tags + o, sizeof tags - o, " %s", t + 4);
      if (o >= sizeof tags) o = sizeof tags - 1;
    }
    words_of(tags, words, sizeof words);
    if (any_never(words)) continue;
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = (long long)json_gn(&j, it, "id");
    if (q.id <= 0) continue;
    q.width = 268; q.height = 394;
    snprintf(q.ext, sizeof q.ext, "mp4");
    q.rating = LV_R_EXPLICIT;
    if (post_fill(&q, img, img, page, page, "", words)) out[(*n)++] = q;
  }
  json_free(&j);
  return out;
}
// 4chan: a board's catalog, pages of threads, each with its first picture and its latest replies'
static struct { pthread_t t; int used, page; char q[128]; } fcq[8];
static pthread_mutex_t fcq_mx = PTHREAD_MUTEX_INITIALIZER;
static void fourchan_note(int page, const char *q) {
  pthread_mutex_lock(&fcq_mx);
  int k = 0;
  for (k = 0; k < 8; k++) if (fcq[k].used && pthread_equal(fcq[k].t, pthread_self())) break;
  if (k == 8) { for (k = 0; k < 8 && fcq[k].used; k++) {} if (k == 8) k = 0; }
  fcq[k].used = 1; fcq[k].t = pthread_self(); fcq[k].page = page; snprintf(fcq[k].q, sizeof fcq[k].q, "%s", q);
  pthread_mutex_unlock(&fcq_mx);
}
static int fc_post(const LvSite *s, const Json *j, int obj, long long thread, const char *words, LvPost *o) {
  char ext[16], tim[32];
  json_gs(j, obj, "ext", ext, sizeof ext);
  json_gs(j, obj, "tim", tim, sizeof tim);
  if (!tim[0] || (strcmp(ext, ".jpg") && strcmp(ext, ".png") && strcmp(ext, ".gif"))) return 0;
  if (json_gn(j, obj, "filedeleted") > 0) return 0;
  char board[16] = "h";
  const char *sl = strrchr(s->base, '/');
  if (sl) snprintf(board, sizeof board, "%s", sl + 1);
  char file[200], prev[200], page[300], tags[600];
  snprintf(file, sizeof file, "https://i.4cdn.org/%s/%s%s", board, tim, ext);
  snprintf(prev, sizeof prev, "https://i.4cdn.org/%s/%ss.jpg", board, tim);
  long long no = (long long)json_gn(j, obj, "no");
  snprintf(page, sizeof page, "%s/thread/%lld#p%lld", s->page_base ? s->page_base : s->base, thread, no);
  snprintf(tags, sizeof tags, "%s", words);
  memset(o, 0, sizeof *o);
  o->id = no;
  o->width = (int)json_gn(j, obj, "w"); o->height = (int)json_gn(j, obj, "h");
  snprintf(o->ext, sizeof o->ext, "%s", ext + 1);
  o->rating = LV_R_EXPLICIT;
  return post_fill(o, prev, prev, file, page, page, tags);
}
static LvPost *fourchan_parse(const LvSite *s, const char *text, size_t len, int *n) {
  int page = 1; char q[128] = "";
  pthread_mutex_lock(&fcq_mx);
  for (int i = 0; i < 8; i++) if (fcq[i].used && pthread_equal(fcq[i].t, pthread_self())) { page = fcq[i].page; snprintf(q, sizeof q, "%s", fcq[i].q); }
  pthread_mutex_unlock(&fcq_mx);
  for (char *c = q; *c; c++) if (*c == '_') *c = ' ';
  Json j;
  if (json_parse(&j, text, len) != 0) return NULL;
  if (j.t[0].type != J_ARR) { json_free(&j); return NULL; }
  LvPost *out = calloc(41, sizeof *out);
  char *txt = malloc(4096), *words = malloc(600);
  if (!out || !txt || !words) { free(out); free(txt); free(words); json_free(&j); return NULL; }
  int match = 0, first = (page - 1) * 40;
  for (int pg = 0; pg < j.t[0].size && *n < 40; pg++) {
    int threads = json_get(&j, json_at(&j, 0, pg), "threads");
    for (int t = 0; threads >= 0 && t < j.t[threads].size && *n < 40; t++) {
      int th = json_at(&j, threads, t);
      if (json_gn(&j, th, "sticky") > 0) continue;
      // (the thread's words: its subject and its first post's text, tags stripped: what's searched and checked)
      char sub[300], com[3000];
      json_gs(&j, th, "sub", sub, sizeof sub);
      json_gs(&j, th, "com", com, sizeof com);
      size_t o = (size_t)snprintf(txt, 4096, "%s ", sub);
      int in = 0;
      for (const char *c = com; *c && o + 2 < 4096; c++) { if (*c == '<') in = 1; else if (*c == '>') { in = 0; txt[o++] = ' '; } else if (!in) txt[o++] = *c; }
      txt[o] = 0;
      unent(txt);
      char low[4096];
      words_of(txt, low, sizeof low);
      if (any_never(low)) continue;
      int ok = 1; char w[128]; const char *qp = q; int wn;
      while (ok && sscanf(qp, "%127s%n", w, &wn) == 1) { qp += wn; if (!strcasestr(txt, w)) ok = 0; }
      if (!ok) continue;
      words_of(sub, words, 600);
      long long thread = (long long)json_gn(&j, th, "no");
      // (the thread's picture, then its latest replies')
      int reps = json_get(&j, th, "last_replies");
      int count = 1 + (reps >= 0 ? j.t[reps].size : 0);
      for (int r = 0; r < count && *n < 40; r++) {
        int obj = r == 0 ? th : json_at(&j, reps, r - 1);
        LvPost p;
        if (obj < 0 || !fc_post(s, &j, obj, thread, words, &p)) continue;
        if (match++ < first) { lv_post_let(&p); continue; }
        out[(*n)++] = p;
      }
    }
  }
  free(txt); free(words);
  json_free(&j);
  return out;
}
// booru.org (Gelbooru 0.1): its list's thumbnails, each with its tags, score and rating in its title;
// the picture itself is on the post's page (lv_item_check)
static LvPost *booruorg_parse(const LvSite *s, const char *text, int ratings, int *n) {
  static const char mark[] = "<span class=\"thumb\">";
  int cap = 0;
  for (const char *p = strstr(text, mark); p; p = strstr(p + 1, mark)) cap++;
  LvPost *out = calloc(cap + 1, sizeof *out);
  if (!out) return NULL;
  for (const char *p = strstr(text, mark); p; ) {
    const char *next = strstr(p + 1, mark);
    const char *end = next ? next : text + strlen(text);
    char id[24] = "", img[600] = "", title[2000] = "";
    const char *a = strstr(p, "id=\"p");
    if (a && a < end) sscanf(a + 5, "%23[0-9]", id);
    const char *im = strstr(p, "<img");
    if (im && im < end) { attr(im, end, "src=", img, sizeof img); attr(im, end, "title=", title, sizeof title); }
    p = next;
    if (!atoll(id) || strncmp(img, "http", 4)) continue;
    unent(title);
    int rating = strstr(title, "rating:Explicit") ? LV_R_EXPLICIT : strstr(title, "rating:Questionable") ? LV_R_QUESTIONABLE : LV_R_GENERAL;
    if (!(ratings & rating)) continue;
    const char *sc = strstr(title, "score:");
    char *cut = strstr(title, " score:");
    if (cut) *cut = 0;
    char *t0 = title;
    while (*t0 == ' ') t0++;
    for (size_t tl = strlen(t0); tl && t0[tl - 1] == ' '; ) t0[--tl] = 0;
    if (any_never(t0) || lv_booru_never_tags(t0)) continue;
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = atoll(id);
    q.score = sc ? atoi(sc + 6) : 0;
    q.rating = rating;
    char page[300];
    snprintf(page, sizeof page, "%s/index.php?page=post&s=view&id=%lld", s->base, q.id);
    snprintf(q.ext, sizeof q.ext, "jpg");
    if (post_fill(&q, img, img, page, page, page, t0)) out[(*n)++] = q;
  }
  return out;
}
int lv_item_check(const LvSite *s, LvPost *post, const char *html) {
  if (s->kind == BK_CLIPS) return clip_check(s, post, html);
  if (s->kind == BK_NOZOMI) return nozomi_check(post, html);
  if (s->kind == BK_KUSO) return kuso_check(post, html);
  char text[4000] = "", meta[1200];
  size_t o = 0;
  // the page's own words for it: its title, its description, its keywords, and (HentaiCloud) its categories
  static const char *const metas[] = {"property=\"og:title\" content=", "name=\"description\" content=", "name=\"keywords\" content=", NULL};
  for (int k = 0; metas[k]; k++) {
    const char *m = strstr(html, metas[k]);
    if (!m) continue;
    attr(m, m + strlen(m), "content=", meta, sizeof meta);
    o += (size_t)snprintf(text + o, sizeof text - o, " %s", meta);
    if (o >= sizeof text) o = sizeof text - 1;
  }
  // (HentaiCity: its tags, /tags/video/mind+control)
  for (const char *t = strstr(html, "/tags/video/"); t && o + 2 < sizeof text; t = strstr(t + 12, "/tags/video/")) {
    text[o++] = ' ';
    for (const char *c = t + 12; *c && *c != '"' && *c != '/' && o + 2 < sizeof text; c++) text[o++] = *c == '+' ? ' ' : *c;
    text[o] = 0;
  }
  const char *cat = strstr(html, "class=\"category\"");
  if (cat) {
    const char *ce = strstr(cat, "</ul>");
    for (const char *a = strstr(cat, "<a "); a && ce && a < ce && o + 2 < sizeof text; a = strstr(a + 3, "<a ")) {
      const char *gt = strchr(a, '>');
      if (!gt || gt > ce) break;
      gt++;
      text[o++] = ' '; // (a word apart from what came before: "movies" and "Loli" aren't "moviesloli")
      while (*gt && *gt != '<' && o + 2 < sizeof text) text[o++] = *gt++;
      text[o++] = ' ';
    }
    text[o] = 0;
  }
  // (HentaiWorld: its tags in the page's data, {name:"Big Boobs",slug:"big-boobs"})
  if (s->kind == BK_HWORLD) {
    const char *tl = strstr(html, "tags:$R[");
    const char *te = tl ? strstr(tl, "],") : NULL;
    for (const char *t = tl; t && te && (t = strstr(t, "{name:\"")) && t < te && o + 2 < sizeof text; t += 7) {
      char nm[96];
      jsval(t, te, "{name:\"", nm, sizeof nm);
      o += (size_t)snprintf(text + o, sizeof text - o, " %s", nm);
      if (o >= sizeof text) o = sizeof text - 1;
    }
  }
  // (the card sites: the page's own keywords, and the box its tags are in, not the site's menu of them)
  size_t told = o;
  if (s->kind == BK_CARDS) {
    const char *t0 = strstr(html, "<title>");
    if (t0) for (t0 += 7; *t0 && *t0 != '<' && o + 2 < sizeof text; t0++) text[o++] = *t0;
    text[o++] = ' '; text[o] = 0;
    static const char *const box[] = {"class=\"tags-list\"", "class=\"btp_tags", "class=\"cattags\"", "class=\"watch-tags\"", NULL};
    const char *k = strstr(html, "\"keywords\":");
    if (k) {
      const char *b = k + 11, *e = strpbrk(b, *b == '[' ? "]" : ",}");
      if (*b == '"') e = strchr(b + 1, '"');
      for (; b && e && b < e && b - k < 1200 && o + 2 < sizeof text; b++) text[o++] = *b;
      text[o] = 0;
    }
    for (int j = 0; box[j]; j++) {
      const char *b = strstr(html, box[j]);
      if (!b || !(b = strchr(b, '>'))) continue;
      if (o + 2 < sizeof text) text[o++] = ' ';
      for (int in = 0, much = 0, len = 0; *b && len < 700 && much < 6000 && o + 2 < sizeof text; b++, much++) {
        if (!strncmp(b, "</ul>", 5) || !strncmp(b, "<h", 2) || !strncmp(b, "<section", 8) || !strncmp(b, "<svg", 4)) break;
        if (*b == '<') { in = 1; text[o++] = ' '; } else if (*b == '>') in = 0; else if (!in) { text[o++] = *b; len++; }
      }
      text[o] = 0;
    }
  }
  // (HentaiMama: its genres, /genre/big-boobs/)
  if (s->kind == BK_HMAMA)
    for (const char *t = strstr(html, "/genre/"); t && o + 2 < sizeof text; t = strstr(t + 7, "/genre/")) {
      text[o++] = ' ';
      for (const char *c = t + 7; *c && *c != '"' && *c != '/' && o + 2 < sizeof text; c++) text[o++] = *c == '-' ? ' ' : *c;
      text[o] = 0;
    }
  // (booru.org: the post's tags, its page's title; MioHentai: its tags, from the list)
  if ((s->kind == BK_BOORUORG || s->kind == BK_MIO) && post->tags && o + 2 < sizeof text) {
    o += (size_t)snprintf(text + o, sizeof text - o, " %s", post->tags);
    if (o >= sizeof text) o = sizeof text - 1;
  }
  char words[4000], own_tags[1000] = "";
  if (s->kind == BK_CARDS) {
    card_page_tags(s->base, html, own_tags, sizeof own_tags);
    if (o + 2 < sizeof text) o += (size_t)snprintf(text + o, sizeof text - o, " %s", own_tags);
    if (o >= sizeof text) o = sizeof text - 1;
    if (left_out(lv_wide_minors(own_tags) || lv_wide_minors(post->tags))) return 0;
    words_of(text + told, words, sizeof words);
    if (card_minors(words, 1)) return 0;
  }
  unent(text);
  words_of(text, words, sizeof words);
  if (any_never(words) || (s->kind == BK_CARDS && card_minors(words, 0))) return 0;
  // (HentaiMama: its genres checked above; its MP4 is found when it's played: the page only needs its
  //  players' number)
  if (s->kind == BK_HMAMA) { char id[24]; return lv_hmama_post(html, id, sizeof id) == 0; }
  if (s->kind == BK_CARDS) {
    char url[1200];
    char *d = card_page_file(s->base, html, url, sizeof url) || cards_file(html, url, sizeof url) ? sdup(url) : NULL;
    if (!d) return 0;
    free(post->file);
    post->file = d;
    if (own_tags[0] && !(post->tags && strstr(post->tags, own_tags))) { // (its title's words, then what the site tags it with)
      const size_t l = post->tags ? strlen(post->tags) : 0;
      char *t = malloc(l + strlen(own_tags) + 2);
      if (!t) return 0;
      sprintf(t, "%s%s%s", l ? post->tags : "", l ? " " : "", own_tags); free(post->tags); post->tags = t;
    }
    return 1;
  }
  // (MioHentai: its player's MP4, data-video-src="https://cdn.miohentai.com/index.php?data=...")
  if (s->kind == BK_MIO) {
    const char *f = strstr(html, "data-video-src=");
    char url[1200];
    if (!f) return 0;
    attr(f, f + strlen(f), "data-video-src=", url, sizeof url);
    if (strncmp(url, "https://", 8)) return 0;
    char *d = sdup(url);
    if (!d) return 0;
    free(post->file);
    post->file = d;
    return 1;
  }
  // (Hentaigasm: its player's file: "https://...mp4", spaces in it)
  if (s->kind == BK_HGASM) {
    const char *f = strstr(html, "file: \"");
    if (!f) f = strstr(html, "file:\"");
    if (!f) return 0;
    f = strchr(f, '"') + 1;
    const char *fe = strchr(f, '"');
    if (!fe || fe - f > 500 || strncmp(f, "http", 4)) return 0;
    char raw[600], url[800];
    memcpy(raw, f, (size_t)(fe - f)); raw[fe - f] = 0;
    spaces_enc(raw, url, sizeof url);
    char *d = sdup(url);
    if (!d) return 0;
    free(post->file);
    post->file = d;
    return 1;
  }
  // (booru.org: the picture, <img ... id="image">; the sample too, the list's being a thumbnail)
  if (s->kind == BK_BOORUORG) {
    const char *im = strstr(html, "id=\"image\"");
    if (!im) return 0;
    const char *st = im;
    while (st > html && strncmp(st, "<img", 4)) st--;
    char src[600], e[8];
    if (!attr(st, im, "src=", src, sizeof src) || strncmp(src, "http", 4)) return 0;
    ext_of(src, e);
    if (!pic(src) && strcmp(e, "gif")) return 0;
    char *d = sdup(src), *d2 = sdup(src);
    if (!d || !d2) { free(d); free(d2); return 0; }
    free(post->file); post->file = d;
    free(post->sample); post->sample = d2;
    snprintf(post->ext, sizeof post->ext, "%s", e);
    return 1;
  }
  // (HentaiOcean: its page names the file on its player's server, "...play?vid=<file>")
  if (s->kind == BK_HOCEAN) {
    const char *v = strstr(html, "/play?vid=");
    if (!v) return 0;
    v += 10;
    char fn[300]; size_t k = 0;
    while (v[k] && v[k] != '"' && k < sizeof fn - 1) { fn[k] = v[k]; k++; }
    fn[k] = 0;
    char url[1000]; size_t o = (size_t)snprintf(url, sizeof url, "https://w2.hentaiocean.com/video/");
    for (const char *c = fn; *c && o < sizeof url - 4; c++) {
      if (*c == '\\' && c[1] == '/') { url[o++] = '/'; c++; continue; }
      unsigned char ch = (unsigned char)*c;
      if (isalnum(ch) || ch == '.' || ch == '-' || ch == '_') url[o++] = (char)ch;
      else o += (size_t)snprintf(url + o, sizeof url - o, "%%%02X", ch);
    }
    url[o] = 0;
    char *d = strdup(url);
    if (!d) return 0;
    free(post->file);
    post->file = d;
    return 1;
  }
  // the MP4, where the page names it (HentaiWorld: its og:video)
  if (s->kind == BK_HWORLD || s->kind == BK_HCITY) {
    char mp4[600] = "";
    if (s->kind == BK_HWORLD) {
      // (its 480p MP4: the page's "contentUrl", else its player's mp4Url, else an og:video)
      const char *v = strstr(html, "\"contentUrl\":\"");
      if (v) jsval(v, v + 700, "\"contentUrl\":\"", mp4, sizeof mp4);
      if (!strstr(mp4, ".mp4") && (v = strstr(html, "mp4Url:\""))) jsval(v, v + 700, "mp4Url:\"", mp4, sizeof mp4);
      if (!strstr(mp4, ".mp4") && (v = strstr(html, "property=\"og:video\" content="))) attr(v, v + strlen(v), "content=", mp4, sizeof mp4);
    } else {
      // (the page names the copy for phones alone, .../flv/0329/38347/mobile.mp4, which isn't sharp on the Vita's screen;
      //  480p.mp4 and 720p.mp4 lie beside it: ten of ten had both, December 2026. Without one: lv_video_fallback)
      const char *m = strstr(html, "/mobile.mp4");
      if (m) {
        const char *b = m;
        while (b > html && b[-1] != '"' && b[-1] != '\'' && b[-1] != ' ' && b - html > 0 && m - b < 500) b--;
        size_t n = (size_t)(m - b);
        if (n + 12 < sizeof mp4) { memcpy(mp4, b, n); memcpy(mp4 + n, "/720p.mp4", 10); }
      }
    }
    if (strncmp(mp4, "http", 4)) return 0;
    char *d = malloc(strlen(mp4) + 1);
    if (!d) return 0;
    strcpy(d, mp4);
    free(post->file);
    post->file = d;
  }
  return 1;
}

// Its video page: the MP4 (the smaller one, quickest to come), and its keywords checked.
int lv_xv_video(const char *html, char *out, size_t cap, int *nev) {
  *nev = 0;
  out[0] = 0;
  const char *k = strstr(html, "\"keywords\":\"");
  if (k) {
    char kw[1200];
    k += 12;
    size_t n = 0;
    while (k[n] && k[n] != '"' && n < sizeof kw - 1) { kw[n] = k[n] == ',' ? ' ' : (char)tolower((unsigned char)k[n]); n++; }
    kw[n] = 0;
    if (any_never(kw)) { *nev = 1; return -1; }
  }
  static const char *keys[] = {"setVideoUrlLow('", "setVideoUrlHigh('"};
  for (int i = 0; i < 2; i++) {
    const char *v = strstr(html, keys[i]);
    if (!v) continue;
    v += strlen(keys[i]);
    const char *e = strchr(v, '\'');
    if (!e || (size_t)(e - v) >= cap || strncmp(v, "http", 4)) continue;
    memcpy(out, v, e - v);
    out[e - v] = 0;
    return 0;
  }
  return -1;
}

// A video's address that didn't answer: the site's smaller copy of it, where there's one. 0 and out, or -1.
int lv_video_fallback(const char *url, char *out, size_t cap);
int lv_video_few(const char *url, char *out, size_t cap) {
  const char *f = url ? strstr(url, "/play_720p.mp4") : NULL;
  if (f && !f[14]) return snprintf(out, cap, "%.*s/play_360p.mp4", (int)(f - url), url) < (int)cap ? 0 : -1;
  f = url ? strstr(url, "/720p.mp4") : NULL;
  if (!f || f[9]) return -1;
  return snprintf(out, cap, "%.*s/480p.mp4", (int)(f - url), url) < (int)cap ? 0 : -1;
}
int lv_video_fallback(const char *url, char *out, size_t cap) {
  static const char *const from[] = {"/media/videos/hd/", "/720p.mp4", "/480p.mp4", "/play_720p.mp4", "/play_480p.mp4", NULL},
                    *const to[] = {"/media/videos/iphone/", "/480p.mp4", "/mobile.mp4", "/play_480p.mp4", "/play_360p.mp4", NULL};
  for (int k = 0; from[k]; k++) {
    const char *f = strstr(url, from[k]);
    if (!f) continue;
    snprintf(out, cap, "%.*s%s%s", (int)(f - url), url, to[k], f + strlen(from[k]));
    return 0;
  }
  return -1;
}

// A KVS site's "function/0/<url>": the 32-letter hash in its path shuffled by the page's license_code
// (as the site's own player un-shuffles it; asked as it was, the server sends a stub of a file)
static int kvs_license_token(const char *lic, int *tok, int cap) {
  char d[40]; int n = 0;
  for (const char *c = lic; *c && n < (int)sizeof d - 1; c++) if (*c >= '0' && *c <= '9') d[n++] = *c; else if (*c != '$') break;
  d[n] = 0;
  if (n < 4) return -1;
  char m[40]; memcpy(m, d, (size_t)n + 1);
  for (int k = 0; k < n; k++) if (m[k] == '0') m[k] = '1';
  int center = n / 2;
  long long front = 0, back = 0;
  for (int k = 0; k <= center && k < n; k++) front = front * 10 + (m[k] - '0');
  for (int k = center; k < n; k++) back = back * 10 + (m[k] - '0');
  long long diff = front - back; if (diff < 0) diff = -diff;
  char s[48]; snprintf(s, sizeof s, "%lld", 4 * diff);
  int sl = (int)strlen(s); if (sl > center + 1) sl = center + 1;
  int nt = 0;
  for (int i = 0; i < sl; i++)
    for (int off = 0; off < 4; off++) {
      if (i + off >= n || nt >= cap) return -1;
      tok[nt++] = ((d[i + off] - '0') + (s[i] - '0')) % 10;
    }
  return nt;
}
int lv_kvs_real_url(const char *wrapped, const char *license, char *out, size_t cap) {
  const char *u = wrapped;
  if (strncmp(u, "function/0/", 11)) { if (strlen(u) >= cap) return -1; strcpy(out, u); return 0; }
  u += 11;
  if (strlen(u) >= cap) return -1;
  strcpy(out, u);
  int tok[64], nt = license ? kvs_license_token(license, tok, 64) : -1;
  if (nt < 32) return -1;
  // the path's fourth part (after the host: "", get_file, 1, <hash>...)
  char *p = strstr(out, "://");
  if (!p) return -1;
  p = strchr(p + 3, '/');
  for (int part = 0; p && part < 2; part++) p = strchr(p + 1, '/');
  if (!p) return -1;
  char *h = p + 1;
  if (strlen(h) < 32) return -1;
  int idx[32];
  for (int k = 0; k < 32; k++) idx[k] = k;
  int acc = 0;
  for (int src = 31; src >= 0; src--) { acc += tok[src]; int dst = (src + acc) % 32, t = idx[src]; idx[src] = idx[dst]; idx[dst] = t; }
  char orig[32]; memcpy(orig, h, 32);
  for (int k = 0; k < 32; k++) h[k] = orig[idx[k]];
  return 0;
}

int lv_kvs_video(const char *html, char *out, size_t cap, int *nev) { return lv_kvs_video_of(html, out, cap, nev, 0); }
int lv_page_size(const char *html, int *w, int *h) {
  static const char *const said[] = {"og:video:width\"", "og:video:height\""};
  int is[2] = {0, 0};
  for (int k = 0; k < 2; k++) { const char *p = strstr(html, said[k]), *c = p ? strstr(p, "content=") : NULL; if (c && c - p < 40) is[k] = atoi(c + 9); }
  *w = is[0]; *h = is[1];
  return is[0] >= 16 && is[1] >= 16 && is[0] <= 16384 && is[1] <= 16384;
}
int lv_kvs_video_of(const char *html, char *out, size_t cap, int *nev, int small) {
  *nev = 0;
  out[0] = 0;
  // the video's own tags: the player's video_tags (and video_categories), else the page's keywords.
  // (Only when neither is there: every /tags/ link on the page; those include the site's menus and
  //  the tags of other videos beside it, which turned videos away for words not theirs)
  int own = 0;
  static const char *const lists[] = {"video_tags:", "video_categories:", "name=\"keywords\" content=", NULL};
  for (int li = 0; lists[li]; li++) {
    const char *q = strstr(html, lists[li]);
    if (!q) continue;
    q += strlen(lists[li]);
    while (*q == ' ') q++;
    if (*q != '\'' && *q != '"') continue;
    char qc = *q++;
    const char *qe = strchr(q, qc);
    if (!qe || qe - q > 4000) continue;
    own = 1;
    for (const char *t = q; t < qe; ) {
      while (t < qe && (*t == ',' || *t == ' ')) t++;
      const char *te = t;
      while (te < qe && *te != ',') te++;
      char tag[128], words[128];
      size_t n = 0;
      for (const char *c = t; c < te && n < sizeof tag - 1; c++) tag[n++] = (char)tolower((unsigned char)(*c == ' ' || *c == '-' ? '_' : *c));
      while (n && tag[n - 1] == '_') n--;
      tag[n] = 0;
      snprintf(words, sizeof words, "%s", tag);
      for (char *w = words; *w; w++) if (*w == '_') *w = ' ';
      if (n && (never(tag, n) || any_never(words))) { *nev = 1; return -1; }
      t = te;
    }
  }
  // the tags: links to /tags/<slug>/
  for (const char *p = own ? NULL : strstr(html, "/tags/"); p; p = strstr(p + 6, "/tags/")) {
    char slug[128];
    size_t k = 0;
    const char *c = p + 6;
    while (c[k] && c[k] != '/' && c[k] != '"' && k < sizeof slug - 1) { slug[k] = c[k] == '-' ? '_' : c[k]; k++; }
    slug[k] = 0;
    // (each part of "loli-elf", and the whole)
    char words[160];
    snprintf(words, sizeof words, "%s", slug);
    for (char *w = words; *w; w++) if (*w == '_') *w = ' ';
    if (never(slug, strlen(slug)) || any_never(words)) { *nev = 1; return -1; }
  }
  // the one whose label says 720p, which is as sharp as the Vita's screen and easy for it; else 480p or thereabouts; else the
  // first (the smallest). For a card's few pictures: the smallest
  static const char *const keys[] = {"video_url:", "video_alt_url:", "video_alt_url2:", "video_alt_url3:"};
  static const char *const SHARP[2][4] = {{"720", "576", "540", "480"}, {"360", "480", "540", "576"}};
  int pick = 0, best = 4;
  for (int k = 0; k < 4; k++) {
    char lab[32];
    snprintf(lab, sizeof lab, "%.*s_text:", (int)strlen(keys[k]) - 1, keys[k]);
    const char *t = strstr(html, lab);
    for (int w = 0; t && w < best; w++) { const char *is = strstr(t, SHARP[small != 0][w]); if (is && is < t + strlen(lab) + 12) { pick = k; best = w; } }
  }
  for (int pass = 0; pass < 2; pass++) {
    const char *v = strstr(html, keys[pass ? 0 : pick]);
    if (!v) continue;
    v += strlen(keys[pass ? 0 : pick]);
    while (*v == ' ') v++;
    char q = *v;
    if (q != '\'' && q != '"') continue;
    const char *e = strchr(v + 1, q);
    if (!e) continue;
    const char *u = v + 1;
    size_t n = (size_t)(e - u);
    char raw[1200];
    if (n >= sizeof raw) continue;
    memcpy(raw, u, n);
    raw[n] = 0;
    if (!strncmp(raw, "function/0/", 11)) { // (some KVS sites wrap it: its hash shuffled by the page's license_code)
      char lic[64] = "";
      const char *l = strstr(html, "license_code:");
      if (l) { l += 13; while (*l == ' ') l++; if (*l == '\'' || *l == '"') { char lq = *l++; size_t k = 0; while (l[k] && l[k] != lq && k < sizeof lic - 1) { lic[k] = l[k]; k++; } lic[k] = 0; } }
      if (lv_kvs_real_url(raw, lic, out, cap) != 0) { out[0] = 0; continue; }
    } else {
      if (n >= cap) continue;
      memcpy(out, raw, n + 1);
    }
    if (strncmp(out, "http", 4)) { out[0] = 0; continue; }
    return 0;
  }
  return -1;
}

// ---------- the image sites ----------
void lv_esh_tag_url(const LvSite *s, const char *word, char *out, size_t cap) {
  char w[200], e[400];
  snprintf(w, sizeof w, "%s", word);
  for (char *c = w; *c; c++) if (*c == '_') *c = ' ';
  enc(w, e, sizeof e);
  snprintf(out, cap, "%s/api/v1/tags/?search=%s&limit=20", s->base, e);
}
int lv_esh_tag_id(const char *text, size_t len, const char *word, char *out, size_t cap) {
  Json j;
  if (json_parse(&j, text, len) != 0) return -1;
  int tags = json_get(&j, 0, "tags"), best = -1, best_exact = 0;
  double best_use = -1;
  char w[200];
  snprintf(w, sizeof w, "%s", word);
  for (char *c = w; *c; c++) if (*c == '_') *c = ' ';
  for (int k = tags >= 0 ? tags + 1 : -1, i = 0; tags >= 0 && i < j.t[tags].size; i++, k = j.t[k].next) {
    char title[200];
    json_gs(&j, k, "title", title, sizeof title);
    int exact = !strcasecmp(title, w);
    double use = json_gn(&j, k, "usage_count");
    if ((exact && !best_exact) || (exact == best_exact && use > best_use)) { best = (int)json_gn(&j, k, "tag_id"); best_exact = exact; best_use = use; }
  }
  json_free(&j);
  if (best <= 0) return -1;
  snprintf(out, cap, "#%d", best);
  return 0;
}
// (the words of a picture's tags: "blonde hair" -> blonde_hair, lower case; booru.io's "x#character" -> x)
static size_t tag_add(char *out, size_t o, size_t cap, const char *t) {
  if (!t[0] || o + 2 >= cap) return o;
  if (o) out[o++] = ' ';
  for (const char *c = t; *c && *c != '#' && o + 1 < cap; c++) out[o++] = *c == ' ' ? '_' : (char)tolower((unsigned char)*c);
  out[o] = 0;
  return o;
}
// (no ratings on these sites: explicit when the tags say so, else general)
static int rating_from_tags(const char *tags) {
  static const char *x[] = {"nipples", "pussy", "penis", "sex", "nude", "cum", "anus", "vaginal", "fellatio", "completely_nude", NULL};
  for (int k = 0; x[k]; k++) {
    const char *p = tags;
    size_t n = strlen(x[k]);
    while ((p = strstr(p, x[k]))) {
      if ((p == tags || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return LV_R_EXPLICIT;
      p += n;
    }
  }
  return LV_R_GENERAL;
}
static LvPost *image_site_parse(const LvSite *s, const char *text, size_t len, int ratings, int *n) {
  Json j;
  if (json_parse(&j, text, len) != 0) return NULL;
  int list = json_get(&j, 0, s->kind == BK_ESHUU ? "images" : "data");
  if (list < 0 || j.t[list].type != J_ARR) { json_free(&j); return NULL; }
  LvPost *out = calloc(j.t[list].size + 1, sizeof *out);
  char *tags = malloc(8192);
  if (!out || !tags) { free(out); free(tags); json_free(&j); return NULL; }
  for (int k = list + 1, i = 0; i < j.t[list].size; i++, k = j.t[k].next) {
    LvPost p;
    memset(&p, 0, sizeof p);
    char a[600] = "", mid[600] = "", b[600] = "", c[600] = "", page[600] = "";
    size_t o = 0;
    tags[0] = 0;
    if (s->kind == BK_ESHUU) {
      char fn[128], ext[16];
      json_gs(&j, k, "filename", fn, sizeof fn);
      json_gs(&j, k, "ext", ext, sizeof ext);
      p.id = (long long)json_gn(&j, k, "image_id");
      p.width = (int)json_gn(&j, k, "width");
      p.height = (int)json_gn(&j, k, "height");
      if (!fn[0] || !ext[0]) continue;
      snprintf(a, sizeof a, "https://cdn.e-shuushuu.net/thumbs/%s.webp", fn);
      // (the medium copy, made for screens, where there is one; else the picture)
      snprintf(c, sizeof c, "https://cdn.e-shuushuu.net/fullsize/%s.%s", fn, ext); // (the picture itself: where its old address now leads)
      if (json_gn(&j, k, "medium") >= 1) snprintf(b, sizeof b, "https://cdn.e-shuushuu.net/medium/%s.jpg", fn);
      else snprintf(b, sizeof b, "%s", c);
      snprintf(page, sizeof page, "%s/images/%lld", s->base, p.id);
      snprintf(p.ext, sizeof p.ext, "%s", !strcmp(ext, "jpeg") ? "jpg" : ext);
      int tl = json_get(&j, k, "tags");
      for (int t = tl >= 0 ? tl + 1 : -1, m = 0; tl >= 0 && m < j.t[tl].size; m++, t = j.t[t].next) {
        char tt[200];
        json_gs(&j, t, "title", tt, sizeof tt);
        o = tag_add(tags, o, 8192, tt);
      }
    } else {
      char key[64], ctype[40];
      json_gs(&j, k, "key", key, sizeof key);
      json_gs(&j, k, "contentType", ctype, sizeof ctype);
      if (!key[0] || strncmp(ctype, "image/", 6)) continue;
      // (an id from the key, for the saved marks)
      unsigned long long h = 1469598103934665603ull;
      for (const char *q = key; *q; q++) h = (h ^ (unsigned char)*q) * 1099511628211ull;
      p.id = (long long)(h >> 1);
      int at = json_get(&j, k, "attributes");
      p.width = (int)json_gn(&j, at, "width");
      p.height = (int)json_gn(&j, at, "height");
      int tr = json_get(&j, k, "transforms");
      char t300[200] = "", t600[200] = "", t900[200] = "", t1500[200] = "", t2400[200] = "";
      json_gs(&j, tr, "width=300:image/jpeg", t300, sizeof t300);
      json_gs(&j, tr, "width=600:image/jpeg", t600, sizeof t600);
      json_gs(&j, tr, "width=900:image/jpeg", t900, sizeof t900);
      json_gs(&j, tr, "width=1500:image/jpeg", t1500, sizeof t1500);
      json_gs(&j, tr, "width=2400:image/jpeg", t2400, sizeof t2400);
      if (!t300[0]) continue;
      snprintf(a, sizeof a, "%s/api/legacy/data/%s", s->base, t300);
      if (t600[0]) snprintf(mid, sizeof mid, "%s/api/legacy/data/%s", s->base, t600);
      snprintf(b, sizeof b, "%s/api/legacy/data/%s", s->base, t1500[0] ? t1500 : t900[0] ? t900 : t300);
      snprintf(c, sizeof c, "%s/api/legacy/data/%s", s->base, t2400[0] ? t2400 : t1500[0] ? t1500 : t900[0] ? t900 : t300);
      snprintf(page, sizeof page, "%s/p/%s", s->base, key);
      snprintf(p.ext, sizeof p.ext, "jpg");
      int tg = json_get(&j, k, "tags");
      for (int t = tg >= 0 ? tg + 1 : -1, m = 0; tg >= 0 && m < j.t[tg].size; m++, t = j.t[t + 1].next) {
        char tt[200];
        json_str(&j, t, tt, sizeof tt); // (the key: the tag)
        o = tag_add(tags, o, 8192, tt);
      }
    }
    // minors never; a rating the search didn't want
    if (any_never(tags)) continue;
    p.rating = rating_from_tags(tags);
    if (left_out(!(p.rating & ratings))) continue;
    if (!post_fill(&p, a, b, c, page, "", tags)) continue;
    p.mid = larger(mid);
    out[(*n)++] = p;
  }
  free(tags);
  json_free(&j);
  return out;
}

// A page's posts. (Videos of any size: the player takes them as they are, or makes them ready first)
LvPost *lv_booru_parse(const LvSite *s, const char *text, size_t len, int ratings, int *n) {
  *n = 0;
  if (s->kind == BK_KVS) return kvs_parse(text, len, n);
  if (s->kind == BK_XV) return xv_parse(text, len, n);
  if (s->kind == BK_HWORLD) return hworld_parse(s, text, n);
  if (s->kind == BK_HCLOUD || s->kind == BK_HCITY) return episodes_parse(s, text, n);
  if (s->kind == BK_HMOON) return hmoon_parse(text, n);
  if (s->kind == BK_HGASM) return hgasm_parse(text, n);
  if (s->kind == BK_4CHAN) return fourchan_parse(s, text, len, n);
  if (s->kind == BK_MIO) return mio_parse(s, text, len, n);
  if (s->kind == BK_HMAMA) return hmama_parse(s, text, n);
  if (s->kind == BK_CARDS) return cards_parse(s, text, n);
  if (s->kind == BK_CLIPS) return clips_parse(s, text, n);
  if (s->kind == BK_R34X) return r34x_parse(s, text, len, n);
  if (s->kind == BK_RGIFS) return rgifs_parse(s, text, len, n);
  if (s->kind == BK_EPORN) return eporn_parse(text, len, n);
  if (s->kind == BK_DEBRID) return torrents_parse(s, text, n);
  if (s->kind == BK_HANIMU) return hanimu_parse(s, text, len, n);
  if (s->kind == BK_HYOGA) return hyoga_parse(s, text, n);
  if (s->kind == BK_JAVGG) return NULL; // (jav.c)
  if (s->kind == BK_BOORUORG) return booruorg_parse(s, text, ratings, n);
  if (s->kind == BK_NOZOMI) return nozomi_parse(text, len, n);
  if (s->kind == BK_KUSO) return kuso_parse(s, text, n);
  if (s->kind == BK_PIXIV) return pixiv_parse(s, text, len, n);
  if (s->kind == BK_GELBOORU && s->needs_key == 2 && text[strspn(text, " \t\r\n")] == '<') return gel_parse(s, text, ratings, n);
  if (s->kind == BK_HOCEAN) return hocean_parse(text, n);
  if (s->kind == BK_ESHUU || s->kind == BK_BOORUIO) return image_site_parse(s, text, len, ratings, n);
  Json j;
  if (json_parse(&j, text, len) != 0) return NULL;
  int list = 0;
  if (s->kind == BK_E621) list = json_get(&j, 0, "posts");
  else if (j.t[0].type == J_OBJ) list = json_get(&j, 0, "post"); // (some Gelbooru answers wrap the list)
  if (list < 0 || j.t[list].type != J_ARR) { json_free(&j); return NULL; }
  int count = j.t[list].size;
  LvPost *out = calloc(count ? count : 1, sizeof *out);
  char *tags = malloc(16384);
  if (!out || !tags) { free(out); free(tags); json_free(&j); return NULL; } // (no memory: no page, not a crash)
  char a[1024], mid[1024], b[1024], c[1024], r[32];
  int k = list + 1;
  for (int i = 0; i < count; i++, k = j.t[k].next) {
    if (j.t[k].type != J_OBJ) continue;
    LvPost p;
    memset(&p, 0, sizeof p);
    p.id = (long long)json_gn(&j, k, "id");
    const char *page_base = s->page_base ? s->page_base : s->base;
    char page[512];
    a[0] = mid[0] = b[0] = c[0] = tags[0] = 0;
    switch (s->kind) {
      case BK_DANBOORU: {
        // (the 360 px variant for the grid, the 720 px one for its big cards; the sample, ~850 px, for the full view)
        int vars = json_get(&j, json_get(&j, k, "media_asset"), "variants");
        for (int v = 0; vars >= 0 && v < j.t[vars].size; v++) {
          int x = json_at(&j, vars, v);
          char ty[16];
          json_gs(&j, x, "type", ty, sizeof ty);
          if (!strcmp(ty, "360x360")) json_gs(&j, x, "url", a, sizeof a);
          else if (!strcmp(ty, "720x720")) json_gs(&j, x, "url", mid, sizeof mid);
        }
        if (!a[0]) json_gs(&j, k, "preview_file_url", a, sizeof a);
        json_gs(&j, k, "large_file_url", b, sizeof b);
        json_gs(&j, k, "file_url", c, sizeof c);
        json_gs(&j, k, "tag_string", tags, 16384);
        json_gs(&j, k, "file_ext", p.ext, sizeof p.ext);
        p.width = (int)json_gn(&j, k, "image_width");
        p.height = (int)json_gn(&j, k, "image_height");
        p.score = (int)json_gn(&j, k, "score");
        json_gs(&j, k, "rating", r, sizeof r);
        p.rating = r[0] == 'g' ? LV_R_GENERAL : r[0] == 's' ? LV_R_SENSITIVE : r[0] == 'q' ? LV_R_QUESTIONABLE : LV_R_EXPLICIT;
        snprintf(page, sizeof page, "%s/posts/%lld", page_base, p.id);
        break;
      }
      case BK_MOEBOORU:
        json_gs(&j, k, "preview_url", a, sizeof a);
        json_gs(&j, k, "sample_url", b, sizeof b);
        json_gs(&j, k, "file_url", c, sizeof c);
        json_gs(&j, k, "tags", tags, 16384);
        json_gs(&j, k, "file_ext", p.ext, sizeof p.ext);
        p.width = (int)json_gn(&j, k, "width");
        p.height = (int)json_gn(&j, k, "height");
        p.score = (int)json_gn(&j, k, "score");
        json_gs(&j, k, "rating", r, sizeof r);
        p.rating = rating_of(r);
        snprintf(page, sizeof page, "%s/post/show/%lld", page_base, p.id);
        break;
      case BK_E621: {
        int f = json_get(&j, k, "file"), sm = json_get(&j, k, "sample"), pv = json_get(&j, k, "preview");
        json_gs(&j, pv, "url", a, sizeof a);
        if (json_gn(&j, sm, "has")) json_gs(&j, sm, "url", b, sizeof b);
        json_gs(&j, f, "url", c, sizeof c);
        json_gs(&j, f, "ext", p.ext, sizeof p.ext);
        p.width = (int)json_gn(&j, f, "width");
        p.height = (int)json_gn(&j, f, "height");
        p.score = (int)json_gn(&j, json_get(&j, k, "score"), "total");
        e621_tags(&j, json_get(&j, k, "tags"), tags, 16384);
        json_gs(&j, k, "rating", r, sizeof r);
        p.rating = rating_of(r);
        snprintf(page, sizeof page, "%s/posts/%lld", page_base, p.id);
        break;
      }
      default: { // Gelbooru 0.2
        json_gs(&j, k, "preview_url", a, sizeof a);
        json_gs(&j, k, "sample_url", b, sizeof b);
        json_gs(&j, k, "file_url", c, sizeof c);
        // (older ones: only the folder and the file's name)
        if (!c[0]) {
          char dir[256], img[256];
          json_gs(&j, k, "directory", dir, sizeof dir);
          json_gs(&j, k, "image", img, sizeof img);
          if (dir[0] && img[0]) {
            char stem[256];
            snprintf(stem, sizeof stem, "%s", img);
            char *dot = strrchr(stem, '.');
            if (dot) *dot = 0;
            snprintf(c, sizeof c, "%s/images/%s/%s", page_base, dir, img);
            if (!a[0]) snprintf(a, sizeof a, "%s/thumbnails/%s/thumbnail_%s.jpg", page_base, dir, stem);
            if (!b[0] && json_gn(&j, k, "sample")) snprintf(b, sizeof b, "%s/samples/%s/sample_%s.jpg", page_base, dir, stem);
          }
        }
        json_gs(&j, k, "tags", tags, 16384);
        ext_of(c, p.ext);
        p.width = (int)json_gn(&j, k, "width");
        p.height = (int)json_gn(&j, k, "height");
        p.score = (int)json_gn(&j, k, "score");
        json_gs(&j, k, "rating", r, sizeof r);
        p.rating = rating_of(r);
        snprintf(page, sizeof page, "%s/index.php?page=post&s=view&id=%lld", page_base, p.id);
      }
    }
    // hidden from guests or deleted; minors; a rating the search didn't want
    if (!p.id || !c[0] || any_never(tags) || left_out(!(p.rating & ratings))) continue;
    if (!b[0] || (!pic(b) && !lv_post_is_video(&p))) snprintf(b, sizeof b, "%s", c);
    if (!a[0]) snprintf(a, sizeof a, "%s", pic(b) ? b : c);
    char src[512];
    json_gs(&j, k, "source", src, sizeof src);
    if (!src[0] && s->kind == BK_E621) json_str(&j, json_at(&j, json_get(&j, k, "sources"), 0), src, sizeof src);
    if (!p.ext[0]) ext_of(c, p.ext);
    if (!post_fill(&p, a, b, c, page, src, tags)) continue;
    p.mid = larger(mid);
    out[(*n)++] = p;
  }
  free(tags);
  json_free(&j);
  return out;
}

void lv_post_let(LvPost *p) {
  free(p->preview); free(p->sample); free(p->file); free(p->page); free(p->source); free(p->tags); free(p->mid); free(p->clip); free(p->from);
  memset(p, 0, sizeof *p);
}
void lv_posts_free(LvPost *p, int n) {
  for (int i = 0; i < n; i++) lv_post_let(&p[i]);
  free(p);
}

// (a video's name from its page's address: "/videos/some-title-1" as "Some title 1")
int lv_page_asks(const char *html) {
  while (html && isspace((unsigned char)*html)) html++;
  const char *t = html && *html == '<' ? strstr(html, "<title>") : NULL;
  if (!t) return 0;
  for (t += 7; isspace((unsigned char)*t); ) t++;
  return !strncasecmp(t, "Just a moment", 13) || !strncasecmp(t, "One moment, please", 18);
}
// ("ep-11", where its title says "Ep.1": an address that was taken gets a digit more on some sites. 1: that's all there is between them)
static int digit_more(const char *name, const char *title) {
  const size_t n = strlen(name);
  if (n < 2 || !isdigit((unsigned char)name[n - 1]) || !isalnum((unsigned char)name[n - 2])) return 0;
  const char *a = name, *b = title, *end = name + n - 1;
  for (;;) {
    while (a < end && !isalnum((unsigned char)*a)) a++;
    while (*b && !isalnum((unsigned char)*b)) b++;
    if (a == end || !*b) return a == end && !*b;
    if (tolower((unsigned char)*a++) != tolower((unsigned char)*b++)) return 0;
  }
}
void lv_post_name(const LvPost *p, char *out, size_t cap) {
  const char *pg = p && p->page ? p->page : "";
  size_t pl = strlen(pg); while (pl && pg[pl - 1] == '/') pl--;
  size_t ps = pl; while (ps && pg[ps - 1] != '/') ps--;
  // (an address ending in its language, ".../title/english", or a bare number: the part before)
  static const char *const LANG[] = {"english", "eng", "en", "raw", "sub", "dub", "subbed", "dubbed", "uncensored", NULL};
  for (int tries = 0; tries < 2 && ps > 1; tries++) {
    int skip = 1;
    for (size_t i = ps; i < pl; i++) if (!isdigit((unsigned char)pg[i])) skip = 0;
    for (int k = 0; LANG[k] && !skip; k++) if (pl - ps == strlen(LANG[k]) && !strncasecmp(pg + ps, LANG[k], pl - ps)) skip = 1;
    if (!skip) break;
    pl = ps - 1; ps = pl; while (ps && pg[ps - 1] != '/') ps--;
  }
  size_t j = 0;
  for (size_t i = ps; i < pl && j < cap - 1 && pg[i] != '?' && pg[i] != '.'; i++) out[j++] = pg[i] == '-' || pg[i] == '_' ? ' ' : pg[i];
  out[j] = 0;
  if (p && p->tags && digit_more(out, p->tags)) out[--j] = 0;
  // (".../some-show/episode/4383": the number isn't which one of the show it is. Its name is its first tag)
  if (!strcmp(out, "episode") && p->tags && p->tags[0]) {
    for (j = 0; p->tags[j] && p->tags[j] != ' ' && j < cap - 1; j++) out[j] = p->tags[j] == '_' ? ' ' : p->tags[j];
    out[j] = 0;
  }
  // (an address like /posts/123 or /video/123 names no title: then its first few tags, spelled out)
  static const char *const GENERIC[] = {"posts", "post", "video", "videos", "watch", "view", "show", "play", "index", "index php", "page", "embed", "v", "p", "artworks", NULL};
  for (int k = 0; GENERIC[k]; k++) if (!strcasecmp(out, GENERIC[k])) { out[0] = 0; break; }
  if (!out[0] && p && p->tags) {
    char tg[400]; snprintf(tg, sizeof tg, "%s", p->tags);
    int n = 0; j = 0;
    char *at;
    for (char *t = strtok_r(tg, " ", &at); t && n < 3; t = strtok_r(NULL, " ", &at)) {
      if (strlen(t) < 3 || strchr(t, ':') || strstr(t, "video") || strstr(t, "sound") || strstr(t, "animated") || strstr(t, "res")) continue;
      for (const char *c = j ? ", " : ""; *c && j < cap - 1; c++) out[j++] = *c;
      for (const char *c = t; *c && j < cap - 1; c++) out[j++] = *c == '_' ? ' ' : *c;
      n++;
    }
    out[j] = 0;
  }
  if (out[0]) out[0] = (char)toupper((unsigned char)out[0]);
}
