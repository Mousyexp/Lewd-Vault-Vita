// The Browser's sites: boorus read through their JSON APIs (the same four kinds the desktop app's
// Discover knows, ui/discover.js), so no web page is ever loaded. Portable C: tests/booru_test.c
// runs it on a PC against answers saved from the real sites.
#pragma once
#include <stddef.h>

enum { BK_DANBOORU, BK_GELBOORU, BK_MOEBOORU, BK_E621, BK_KVS, BK_ESHUU, BK_BOORUIO, BK_XV, BK_HWORLD, BK_HCLOUD, BK_HCITY, BK_HOCEAN,
       BK_HMOON, BK_HGASM, BK_4CHAN, BK_BOORUORG, BK_MIO, BK_HMAMA, BK_CARDS, BK_DEBRID, BK_CLIPS, BK_R34X, BK_RGIFS, BK_EPORN, BK_NOZOMI, BK_KUSO, BK_PIXIV, BK_HANIMU, BK_HYOGA, BK_JAVGG };
// (BK_HWORLD, BK_HCLOUD: hentai episode sites, hentaiworld.tv and hentaicloud.com, read as HTML. Their
//  lists say little, so each episode's own page is read before it's shown (lv_item_check): its title,
//  description and categories checked against the never-shown words, its MP4 found there.)

// (BK_HMAMA: hentaimama.io: its episode pages checked; its MP4 found when played: the episode's players
//  asked for (a form posted, lv_hmama_post/lv_hmama_embed), then the player's page read (lv_hmama_file))
// (BK_MIO: miohentai.com, a WordPress site: its lists from the site's own JSON (wp-json), each episode's
//  page naming its MP4 in data-video-src)
// (BK_CARDS: the sites whose lists are plain cards, a link with a picture and a name, and whose pages name
//  an MP4: one reader for them all, each site's addresses in booru.c's CARD_SITES)
// (BK_HMOON: hentai-moon.com, a KVS site with its own list pages: each video's page names its MP4s
//  (lv_kvs_video), the page's cookie going with it. BK_HGASM: hentaigasm.com, its episode pages name the
//  MP4 (lv_item_check). BK_4CHAN: a 4chan board's catalog (JSON), its threads' pictures. BK_BOORUORG:
//  the booru.org boards, read as HTML: each post's page names its picture (lv_item_check).)
// (BK_XV: xvideos' search, its hentai only, long ones: list pages as HTML, each video's MP4 from its
//  page (lv_xv_video), with its keywords checked)
// (BK_CLIPS, BK_R34X, BK_RGIFS, BK_EPORN: clips and GIFs, clip_sites.h)
// (BK_ESHUU, BK_BOORUIO: image sites that aren't boorus, each with its own JSON: e-shuushuu.net
//  (searched by a tag's number: lv_esh_tag_url finds it from the word), booru.io (one page a search).
//  Shown in the sites window as "Image site", apart from the boorus: lv_site_is_booru.)

// (BK_KVS: video sites made with Kernel Video Sharing, like rule34video.com: their list pages are read
//  as HTML; a post's file is its video page, whose player names the MP4: lv_kvs_video)
typedef struct {
  const char *name;
  int kind;
  const char *base;
  const char *page_base; // (posts' own pages, when not on base)
  int hot;               // has a "Hot" order
  int needs_key;         // 1: only answers with an account's API key (user ID and key); 2: without one its own pages are read
  const char *icon;      // its tile in the site switcher: app0:sites/<icon>.png
  const char *about;     // a few words on what it has
  const char *preset;    // tags every search on it carries (a site that's a slice of another)
  int hidden;            // kept (saved settings point at sites by their place) but not offered
} LvSite;
// The built-in sites, then the ones added on the Vita (lv_booru_add_site), up to LV_MAX_SITES.
#define LV_MAX_SITES 128
extern LvSite LV_SITES[LV_MAX_SITES];
extern int LV_NSITES;
extern const int LV_NBUILTIN;
// A site added by hand: 0, or -1 when there's no room. name and base are copied.
int lv_booru_add_site(const char *name, int kind, const char *base);
// One of those taken out again: the ones after it move up a place. 0, or -1 when it isn't one of them.
int lv_booru_remove_site(int at);
int lv_site_is_booru(const LvSite *s);
int lv_site_episodes(const LvSite *s); // (1: whole episodes, not clips)
// 1: it isn't looked through by itself: only a show that the catalogue has, and shows, is looked for on it. Debrid, whose
// torrents have no more than a name; Hanimu, whose tags don't say when somebody in it is a minor (BK_HANIMU: hanimu.tv,
// by its API for other programs, /api/v1/. Its videos come in pieces: media/hls.h); Hentai.yoga, which has no tags for its
// episodes (BK_HYOGA: its search page has a card for each, the file's address goes by its picture's)
int lv_site_shows_only(const LvSite *s);
// e-shuushuu: the address that finds a tag's number from a word, and the number in its answer
// (an exact title first, else the most used): 0 and "#<n>" in out, or -1.
void lv_esh_tag_url(const LvSite *s, const char *word, char *out, size_t cap);
int lv_esh_tag_id(const char *json, size_t len, const char *word, char *out, size_t cap);
// What kind of site answers at base, from a page of its answer to each kind's search (the caller
// fetches them: url_for(kind) gives the address to try). -1: none of them.
void lv_booru_probe_url(int kind, const char *base, char *out, size_t cap);
int lv_booru_probe(int kind, const char *json, size_t len);

enum { LV_SORT_LATEST, LV_SORT_HOT, LV_SORT_TOP, LV_SORT_RANDOM, LV_NSORTS };
extern const char *LV_SORT_NAMES[LV_NSORTS];
// ratings: a bit each, general, sensitive, questionable, explicit
enum { LV_R_GENERAL = 1, LV_R_SENSITIVE = 2, LV_R_QUESTIONABLE = 4, LV_R_EXPLICIT = 8, LV_R_ALL = 15 };

typedef struct {
  long long id;
  char *preview, *sample, *file, *page, *source, *tags; // (malloc'd)
  char ext[8];
  int width, height, score;
  int guess;    // (1: the site doesn't say its size, the one here is made up: the preview, or the video itself, tells it)
  int rating; // one of LV_R_*
  int duration; // seconds, where the site says (its videos); 0 unknown
  int pv_alt;   // (its preview wasn't to be had: its sample's shown small instead, 1, or its file, 2)
  int site1;    // (0: the search's site; else its place in LV_SITES + 1: a list of favourites mixes them)
  char *mid;    // (malloc'd, or NULL: a larger still than the preview, for a big card, where the site has one that's no sample)
  char *clip;   // (malloc'd, or NULL: the site's own few seconds of a video, small: what it plays on its own cards)
  short pv_h;   // (its preview's own height, once a card wanted it larger than that; 0: not known)
  signed char larger; // (that larger one: 0 not asked for, 1 asked for, 2 had, 3 not to be had)
  short own_w, own_h; // (where the site doesn't say: what the video itself said it is, once it was opened for its moving preview; 0: not yet)
  unsigned told;      // (... and when)
  signed char ready;  // (a torrent: 1 the account's service has it already, -1 it has to fetch it first, 0 it doesn't say)
  signed char sized;  // (an episode: its own size, by its file's header: 0 not looked at, 1 being looked at, 2 it has been, 3 there's no such file any more, 4 it didn't come, or not in time)
  signed char dub;    // (an episode whose sound isn't the original: its file says so)
  signed char brief;  // (under an episode's name, but no longer than a trailer: its file says so, or the site)
  char *from;         // (malloc'd, or NULL. A torrent: who put it there, how sharp it is, how many share it. lv_torrent_from)
} LvPost;

#define LV_PAGE 40
// The search's address. tags: what was typed (cleaned of what's never searched for).
void lv_booru_url(const LvSite *s, const char *tags, int ratings, int sort, int page, char *out, size_t cap);
// The same, with Top's span (LV_SPAN_*: the site's best of the day, week or month, where it can) and
// an account's key ("<user id> <api key>", or NULL).
enum { LV_SPAN_ALL, LV_SPAN_DAY, LV_SPAN_WEEK, LV_SPAN_MONTH, LV_NSPANS };
extern const char *LV_SPAN_NAMES[LV_NSPANS];
int lv_booru_has_spans(const LvSite *s);
void lv_booru_url_ex(const LvSite *s, const char *tags, int ratings, int sort, int span, const char *key, int page, char *out, size_t cap);
// The posts in a page of the site's answer (malloc'd array, *n of them); NULL with *n = 0 when it
// isn't one. Posts tagged as sexual content involving minors are left out, and so are those whose
// rating isn't in `ratings` (some sites ignore the rating in the search).
LvPost *lv_booru_parse(const LvSite *s, const char *json, size_t len, int ratings, int *n);
void lv_posts_free(LvPost *p, int n);
void lv_post_let(LvPost *p); // (what one holds; it's empty then)
// Cleans a search: drops the tags that are never searched for. Returns out.
char *lv_booru_clean(const char *query, char *out, size_t cap);
int lv_post_is_video(const LvPost *p);
// Where a torrent's episode truly comes from, said in a line: "sukebei.nyaa.si \u00b7 Group \u00b7 1080p \u00b7 52 seeders", or, where only its
// page is known (one that was watched before), "sukebei.nyaa.si \u00b7 torrent 4242". 0: it's no torrent, and out is ""
int lv_torrent_from(const char *page, const char *from, char *out, size_t cap);
// (BK_DEBRID: sukebei.nyaa.si's list of torrents. A post's page: ".../view/<n>#<hash>/<episode>/<name>", its file "": debrid.h finds it)
// Of a torrent's or a file's name, the show's (as much of it as is no group, quality or number) in show; the episode, or
// the first of them with *last the last; 0: it doesn't say
int lv_torrent_name(const char *name, char *show, size_t cap, int *last);
int lv_name_ep(const char *name); // (a number at a name's end, or 0)
// Eporner's answer, whatever's in it, and a list of torrents, a film each whatever figures its name has: jav.c looks through both
LvPost *lv_eporner_films(const char *text, size_t len, int *n);
LvPost *lv_torrents_films(const LvSite *s, const char *text, int *n);
int lv_torrent_never(const char *name); // (1: it's not to be shown, by its name)
// Which of the torrents are wanted (those that may be shown at all: the one above goes before any of this) and which first.
// All 0: any, what the Vita plays best first
enum { LV_TS_VITA, LV_TS_QUALITY, LV_TS_QSIZE, LV_TS_SEEDS, LV_TS_SIZE, LV_TS_SMALL, LV_TS_N }; // (sort: the sharpest, by seeders or by size; seeders; the largest; the smallest)
enum { LV_TQ_4K = 1, LV_TQ_1080 = 2, LV_TQ_720 = 4, LV_TQ_480 = 8, LV_TQ_UNSAID = 16, LV_TQ_ALL = 31 };
typedef struct {
  int sort, no;  // (no: the LV_TQ_ kinds that are left out)
  int most_mb;   // (the most an episode may take; 0: no matter)
  int heavy;     // (HEVC, AV1, 10-bit: 0 after the others, 1 never, 2 as any other)
  int uncut;     // (uncensored: 0 no matter, 1 first, 2 only)
  int lang;      // (lv_torrent_lang's, those first; 0: no matter)
} LvTorrentWish;
void lv_torrent_wish(const LvTorrentWish *w);
const char *lv_torrent_lang(int k); // (NULL: there's no such one)
// What a video as large as this one is called, 1080p and up: "1080p", "1440p", "4K". NULL: it's smaller, or how large isn't known
const char *lv_post_res(const LvPost *p);
// How many lines a video has, by the 16:9 it fits in (240, 360, 480, 540, 720, 900, 1080, 1440 or 2160), a torrent's by what it's called; 0: that isn't known.
int lv_post_lines(const LvPost *p);
int lv_site_checks_items(const LvSite *s);
// HentaiMama's page of a show: its episodes, as its lists give them (malloc'd; NULL: no memory)
LvPost *lv_hmama_episodes(const char *html, int *n);
// Hentai.yoga's search shows eight episodes at most: 1: that's how many this one has, so there may be more. Those of one's
// whole show are on that show's page: its address, by one's page. 0, or -1
int lv_hyoga_cut(const char *html);
int lv_hyoga_show_url(const char *page, char *out, size_t cap);
// 1: it's no page of the site's own, but one that checks the browser first ("Just a moment...", "One moment, please..."),
// often sent as if all were well: not an answer
int lv_page_asks(const char *html);
// Sites whose lists don't say what their pictures are tagged with, though it's to be had: asked for by itself before any of
// a list is shown. lv_list_asks: the k-th address still to be read for it (1; 0: there's none), four at a time, say;
// lv_list_hears: what one of them answered (-1: it can't be made out: the list isn't shown); asked again, until there are
// none, there may be more. Then lv_list_sift takes out what's never shown.
int lv_site_asks_more(const LvSite *s);
int lv_list_asks(const LvSite *s, const LvPost *p, int n, int k, char *url, size_t cap);
int lv_list_hears(const LvSite *s, const char *url, LvPost *p, int *n, const char *text);
void lv_list_sift(const LvSite *s, LvPost *p, int *n);
// What a post is called, from its page's address, or else from its first tags ("" for neither)
void lv_post_name(const LvPost *p, char *out, size_t cap);
// An episode's page: 1 when it may be shown (and post->file set to its MP4 where the page names one).
int lv_item_check(const LvSite *s, LvPost *post, const char *html);
// A KVS video page: the address of its MP4 (the 720p one, else the nearest to it below, else the first it names), and 1
// in *never when its tags carry one of the never-shown words. 0, or -1 when there's no video.
int lv_kvs_video(const char *html, char *out, size_t cap, int *never);
int lv_kvs_video_of(const char *html, char *out, size_t cap, int *never, int small); // (small: its smallest instead, for a card's pictures)
// (clip_sites.h) The file a video's own page names, whatever its site's kind (as lv_kvs_video_of); what has to be read for that, where it
// isn't the page itself (Rule34.xyz: its data): returns out; and the tags said there, where its list says none: 0, or -1
int lv_page_video(int kind, const char *html, char *out, size_t cap, int *never, int small);
const char *lv_page_ask(const char *page, char *out, size_t cap);
// Where a list doesn't say what a post's file is called, LvPost.file is what does (1), read when the file's wanted: its address out of that answer. 0, or -1
int lv_file_asks(const char *file);
int lv_file_find(const char *file, const char *said, char *out, size_t cap);
int lv_page_tags(int kind, const char *html, char *out, size_t cap);
int lv_rgifs_token(const char *json, size_t len, char *out, size_t cap); // (Redgifs: what lets it be asked, out of RGIFS_TOKEN's answer: 0, or -1)
#define LV_RGIFS_HOST "api.redgifs.com"
#define LV_RGIFS_TOKEN "https://api.redgifs.com/v2/auth/temporary"
int lv_page_size(const char *html, int *w, int *h); // (how big a video's page says it is, for those who'd show it elsewhere. 0: it doesn't)
int lv_video_few(const char *url, char *out, size_t cap); // (a video's address: its smaller copy, for a card's pictures. 0, or -1: there's none)
int lv_kvs_real_url(const char *wrapped, const char *license, char *out, size_t cap); // ("function/0/...": the hash un-shuffled by the license_code)
// A video's address that didn't answer (its 480p copy missing): the site's smaller copy. 0, or -1.
int lv_video_fallback(const char *url, char *out, size_t cap);
int lv_xv_video(const char *html, char *out, size_t cap, int *never);
// A video of this length (seconds) or from a site for whole episodes: saved as a link (a favourite)
// or downloaded, the choice offered (rather than downloaded straight away).
#define LV_LONG_VIDEO 480
int lv_is_long(const LvSite *s, const LvPost *p);
void lv_unent(char *s); // (HTML's &amp; &#8211; ... as they're read, in place)
int lv_booru_never_tags(const char *tags); // (1: one of the never-shown words, as a whole tag)
int lv_ai_made(const char *tags); // (1: AI-made, by its tags or title)
void lv_hide_ai(int on); // (whether those are left out: not to begin with)
int lv_ai_hidden(const char *tags); // (1: AI-made, and they're left out)
unsigned lv_left_out(void); // (how many posts have been left out so far, by a never-shown word, as AI-made or by their rating: more after a page is read than before, and it wasn't an empty one)
// HentaiMama: the episode page's post number (for its players); the player to read, from the players'
// answer (JSON, iframes: its MP4 one first); the MP4 named on that player's page (480p first). 0: found.
int lv_hmama_post(const char *html, char *id, size_t cap);
int lv_hmama_embed(const char *json, char *url, size_t cap);
int lv_hmama_file(const char *html, char *url, size_t cap);
