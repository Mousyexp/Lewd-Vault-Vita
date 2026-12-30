// Clips and moving pictures from sites that aren't boorus (part of booru.c, which has the words it's built of).
// Two kinds with an API of their own, Rule34.xyz (BK_R34X) and Redgifs (BK_RGIFS), Eporner's (BK_EPORN), and the ones
// read as HTML (BK_CLIPS): what each one's cards look like is in CLIP_SITES.
//  - BK_R34X: its search is JSON sent to it (the address carries it, after "#lv-json:": net.c). Asked for "full posts", a
//    list has each one's tags, so what's never shown isn't in it. (It takes no notice of tags to be left out.) Where they
//    aren't said, the video's own page (lv_page_ask: JSON too) is looked through before anything of it moves or plays.
//  - BK_RGIFS: wants a token of its own first, which anyone gets (lv_rgifs_token), sent with each question.
//  - BK_EPORN: its list has each one's title and keywords; the files are on its page.
enum { CL_PORNO, CL_TUBE, CL_FREE, CL_PERV, CL_HCG, CL_GIFZ, CL_WHEN, CL_HGIF, CL_PGIF };
enum { PG_EACH = 20 }; // (PornGifs: how many it sends at a time, of a tag's)
#define HG_LIST "/wp-admin/admin-ajax.php#lv-form:action=pogination_builder&currentPage=%d&sortingMode=%s&searchQuery=%s&categoryId=&modelId=&button=next"
#define PG_LIST "/ajax/scrolldown?loadcount=%d&tag=%s"
typedef struct { const char *base, *list, *more, *find, *found, *card; int how; } ClipSite; // (as CARD_SITES; card: what each one starts with. find NULL: no search)
static const ClipSite CLIP_SITES[] = {
  {"https://pornogifs.net", "/hentai/", "/hentai/page/%d/", "/?s=hentai+%s", "/page/%2$d/?s=hentai+%1$s", "<article class=\"card\"", CL_PORNO},
  {"https://www.gifporntube.com", "/channels/203/hentai/page1.html", "/channels/203/hentai/page%d.html", NULL, NULL, "<div class=\"th\">", CL_TUBE},
  {"https://free-hentai.com", "/category/hentai-gifs/", "/category/hentai-gifs/page/%d/", NULL, NULL, "<article class=\"va-card", CL_FREE},
  {"https://thatpervert.com", "/tag/hentai+gifs/all", "/tag/hentai+gifs/all/%d", NULL, NULL, "class=\"postContainer\"", CL_PERV},
  {"https://hardcoregify.com", "/tag/uncensored-hentai/", "/tag/uncensored-hentai/page/%d/", "/?s=hentai+%s", "/page/%2$d/?s=hentai+%1$s", "class=\"post-holder\"", CL_HCG},
  {"https://hentaigifz.com", "/", "/page/%d/", "/?s=%s", "/page/%2$d/?s=%1$s", "<article class=\"post-item", CL_GIFZ},
  {"https://whentai.com", "/tags/gif/gif/1/date/desc/thumbs", "/tags/gif/gif/%d/date/desc/thumbs", NULL, NULL, "class=\"lazy lazy-item", CL_WHEN},
  // (these two: what theirs are tagged with is asked for by itself, before a list's shown: lv_list_asks)
  {"https://hentaigif.org", HG_LIST, HG_LIST, HG_LIST, HG_LIST, "<div class=\"item-post ", CL_HGIF}, // (sent, as its pages do: what's after "#lv-form:", net.c)
  {"https://porngifs.com", PG_LIST, PG_LIST, NULL, NULL, NULL, CL_PGIF}, // (its other tags are of real people)
};
static const ClipSite *clip_site(const LvSite *s) {
  for (size_t k = 0; s->kind == BK_CLIPS && k < sizeof CLIP_SITES / sizeof *CLIP_SITES; k++) if (!strcmp(CLIP_SITES[k].base, s->base)) return &CLIP_SITES[k];
  return NULL;
}
// (ThatPervert counts its pages from the oldest: how many there are is on the first one)
static int perv_pages;

// Never shown, by its name and tags: these sites' words are looser than a booru's, so what the card sites leave out is here too
static int clip_never(const char *words, int told) { return any_never(words) || left_out(card_minors(words, told)); }
// A site's tag ("Big Tits", "big-tits") as ours, after what's there already
static void site_tag(char *tags, size_t cap, const char *t, size_t n) {
  size_t o = strlen(tags);
  while (n && isspace((unsigned char)*t)) { t++; n--; }
  while (n && isspace((unsigned char)t[n - 1])) n--;
  if (!n || o + n + 2 >= cap) return;
  if (o) tags[o++] = ' ';
  for (size_t k = 0; k < n; k++) tags[o++] = t[k] == ' ' || t[k] == '-' || t[k] == '+' ? '_' : (char)tolower((unsigned char)t[k]);
  tags[o] = 0;
}
// (each address from `from` to e that holds `mark`: what follows it, up to one of `stop`, is a tag)
static void tags_after(const char *from, const char *e, const char *mark, const char *stop, char *tags, size_t cap) {
  for (const char *t = strstr(from, mark); t && t < e; t = strstr(t, mark)) { t += strlen(mark); site_tag(tags, cap, t, strcspn(t, stop)); }
}
static void clip_url(const ClipSite *c, const char *words, int sort, int page, char *out, size_t cap) {
  char w[300], e[700] = "", path[900];
  snprintf(w, sizeof w, "%s", words);
  for (char *x = w; *x; x++) if (*x == '_') *x = ' ';
  if (w[0]) enc(w, e, sizeof e);
  out[0] = 0;
  if (e[0] && !c->find) return; // (it has no search of its own: nothing's found, and nothing else is shown for it)
  int pg = sort == LV_SORT_RANDOM && !w[0] ? 2 + (int)(time(NULL) / 60 % 5) + page - 1 : page;
  if (c->how == CL_PERV && pg > 1) {
    const int all = __atomic_load_n(&perv_pages, __ATOMIC_RELAXED);
    if (!all) pg = 1; else if (pg > all) return; else pg = all - pg + 1;
    if (!all) { snprintf(out, cap, "%s%s", c->base, c->list); return; }
  }
  if (c->how == CL_PGIF) snprintf(path, sizeof path, c->list, (pg - 1) * PG_EACH, "hentai"); // (counted in GIFs)
  else if (c->how == CL_HGIF) snprintf(path, sizeof path, c->list, pg - 1, sort == LV_SORT_TOP || sort == LV_SORT_HOT ? "views" : "date", e);
  else if (e[0]) { if (pg > 1) snprintf(path, sizeof path, c->found, e, pg); else snprintf(path, sizeof path, c->find, e); }
  else if (pg > 1 || (c->how == CL_PERV && page > 1)) snprintf(path, sizeof path, c->more, pg);
  else snprintf(path, sizeof path, "%s", c->list);
  snprintf(out, cap, "%s%s", c->base, path);
}
// (a picture's address made its GIF's: ".../12/name-thumbnail.jpg", ".../12/name-scaled.webp" and ".../12/name-500x373.jpg" are ".../12/name.gif")
static int gif_of(const char *pic, char *out, size_t cap) {
  snprintf(out, cap, "%s", pic);
  char *dot = strrchr(out, '.'), *sl = strrchr(out, '/');
  if (!dot || !sl || dot < sl) return 0;
  *dot = 0;
  char *d = strrchr(sl, '-');
  if (d && (!strcmp(d, "-thumbnail") || !strcmp(d, "-scaled"))) *d = 0;
  else if (d && isdigit((unsigned char)d[1])) { const char *x = d + 1 + strspn(d + 1, "0123456789"); if (*x == 'x' && isdigit((unsigned char)x[1]) && !x[1 + strspn(x + 1, "0123456789")]) *d = 0; }
  if (strlen(out) + 5 > cap) return 0;
  strcat(out, ".gif");
  return 1;
}
static LvPost *pgif_parse(const LvSite *s, const char *text, int *n);
static LvPost *clips_parse(const LvSite *s, const char *text, int *n) {
  const ClipSite *c = clip_site(s);
  if (!c) return calloc(1, sizeof(LvPost));
  if (c->how == CL_PGIF) return pgif_parse(s, text, n);
  if (c->how == CL_HGIF && text[0] == '{') { // (its cards, as one string of an answer in JSON)
    Json j;
    if (json_parse(&j, text, strlen(text)) != 0) return NULL;
    const size_t room = strlen(text) + 1;
    char *in = malloc(room);
    if (in) json_gs(&j, 0, "html", in, room);
    json_free(&j);
    LvPost *p = in ? clips_parse(s, in[0] == '{' ? "" : in, n) : NULL;
    free(in);
    return p;
  }
  int cap = 0;
  for (const char *p = strstr(text, c->card); p && cap < 160; p = strstr(p + 1, c->card)) cap++;
  LvPost *out = calloc((size_t)cap + 1, sizeof *out);
  if (!out) return NULL;
  if (c->how == CL_PERV) {
    const char *pg = strstr(text, "class=\"pagination_expanded\"");
    int most = 0;
    for (const char *q = pg; q && q - pg < 1500 && (q = strchr(q, '>')); q++) { const int v = atoi(q + 1); if (v > most) most = v; }
    if (most > 1) __atomic_store_n(&perv_pages, most, __ATOMIC_RELAXED);
  }
  for (const char *p = strstr(text, c->card), *next; p && *n < cap; p = next) {
    next = strstr(p + 1, c->card);
    const char *end = next ? next : p + strlen(p);
    if (end - p > 20000) end = p + 20000;
    char href[500] = "", img[900] = "", file[900] = "", title[300] = "", tags[700] = "", page[700], words[1100], both[1100], u[1000];
    LvPost q;
    memset(&q, 0, sizeof q);
    q.width = 320; q.height = 180; q.guess = 1; q.rating = LV_R_EXPLICIT;
    snprintf(q.ext, sizeof q.ext, "mp4");
    switch (c->how) {
      case CL_PORNO:
        attr(p, end, "data-mp4=", file, sizeof file); attr(p, end, "<img src=", img, sizeof img);
        attr(p, end, " alt=", title, sizeof title); attr(p, end, "card-title\"><a href=", href, sizeof href);
        break;
      case CL_TUBE: {
        attr(p, end, "data-webm=", file, sizeof file); attr(p, end, " poster=", img, sizeof img);
        attr(p, end, "<video title=", title, sizeof title); attr(p, end, "<a href=", href, sizeof href);
        const size_t l = strlen(file);
        if (l > 5 && !strcmp(file + l - 5, ".webm")) memcpy(file + l - 5, ".mp4", 5); // (its cards name the MP4 wrongly: it lies beside the other)
        tags_after(p, end, "/search/", "/\"", tags, sizeof tags);
        break;
      }
      case CL_FREE: {
        attr(p, end, "<img src=", img, sizeof img); attr(p, end, " alt=", title, sizeof title); attr(p, end, "va-card-media\" href=", href, sizeof href);
        const char *qp = strstr(img, "quality=poster");
        if (!qp || !strstr(img, "/redgifs/")) continue; // (a picture set: not a clip)
        snprintf(file, sizeof file, "%.*squality=sd", (int)(qp - img), img);
        const char *cl = strstr(p, "class=\""), *ce = cl ? strchr(cl + 7, '"') : NULL;
        if (ce && ce < end) tags_after(cl, ce, " tag-", " \"", tags, sizeof tags);
        const char *rt = strstr(p, "va-runtime\">");
        if (rt && rt < end) q.duration = dur_of(rt + 12);
        break;
      }
      case CL_PERV: {
        for (const char *a = strstr(p, "src=\""); a && a < end; a = strstr(a + 5, "src=\"")) {
          if (attr(a, end, "src=", u, sizeof u) && !strncmp(u, "//", 2)) {
            if (!file[0] && strstr(u, "/post/mp4/")) snprintf(file, sizeof file, "https:%.880s", u);
            if (!img[0] && strstr(u, "/post/static/")) snprintf(img, sizeof img, "https:%.880s", u);
          }
        }
        const char *l = strstr(p, "href=\"/post/"), *t = strstr(p, "class=\"taglist\""), *te = t ? strstr(t, "</h2>") : NULL;
        if (l && l < end) snprintf(href, sizeof href, "/post/%.*s", (int)strspn(l + 12, "0123456789"), l + 12);
        if (te && te < end) tags_after(t, te, "title=\"", "\"", tags, sizeof tags);
        break;
      }
      case CL_HCG: case CL_GIFZ: {
        attr(p, end, " src=", img, sizeof img); attr(p, end, " alt=", title, sizeof title); attr(p, end, " href=", href, sizeof href);
        const char *x = strstr(p, " width=\""), *y = strstr(p, " height=\"");
        if (x && y && x < end && y < end && atoi(x + 8) > 15 && atoi(y + 9) > 15) { q.width = atoi(x + 8); q.height = atoi(y + 9); }
        if (!gif_of(img, file, sizeof file)) continue;
        snprintf(q.ext, sizeof q.ext, "gif");
        tags_after(p, end, "/tag/", "/\"", tags, sizeof tags);
        break;
      }
      case CL_HGIF: {
        char ends[8] = "";
        attr(p, end, "<img src=", img, sizeof img); attr(p, end, " alt=", title, sizeof title);
        attr(p, end, "<a href=", href, sizeof href); attr(p, end, "data-format=", ends, sizeof ends);
        const char *dot = strrchr(img, '.');
        if (!dot || (strcmp(ends, ".webp") && strcmp(ends, ".gif"))) continue;
        snprintf(file, sizeof file, "%.*s%s", (int)(dot - img), img, ends);
        snprintf(q.ext, sizeof q.ext, "%s", ends + 1);
        break;
      }
      case CL_WHEN: {
        const char *h = p; // (its link starts a little before)
        while (h > text && p - h < 400 && strncmp(h, "href=\"", 6)) h--;
        attr(h, p, "href=", href, sizeof href);
        attr(p, end, "data-gif=", file, sizeof file); attr(p, end, "data-thumb=", img, sizeof img);
        const char *sl = strrchr(href, '/'), *r = strstr(p, "data-ratio=\"");
        if (sl) snprintf(title, sizeof title, "%s", sl + 1);
        if (r && r < end) { const double k = atof(r + 12); if (k > 0.2 && k < 5) q.width = (int)(q.height * k); }
        snprintf(q.ext, sizeof q.ext, "gif");
        tags_after(p, end, "href=\"/tags/", "\"/", tags, sizeof tags);
        break;
      }
    }
    unent(img); unent(file); unent(href); unent(title); unent(tags);
    if (!href[0] || strncmp(img, "https://", 8) || strncmp(file, "https://", 8)) continue;
    if (href[0] == '/') snprintf(page, sizeof page, "%s%s", s->base, href); else snprintf(page, sizeof page, "%s", href);
    if (strncmp(page, s->base, strlen(s->base))) continue; // (an advert)
    snprintf(both, sizeof both, "%s %s", title, tags);
    words_of(both, words, sizeof words);
    if (clip_never(words, 1)) continue;
    if (!tags[0] && c->how != CL_HGIF) words_of(title, tags, sizeof tags); // (none: they're asked for)
    q.id = (long long)fnv(page);
    int dup = 0;
    for (int k = 0; k < *n && !dup; k++) dup = out[k].id == q.id;
    if (dup) continue;
    if (post_fill(&q, img, q.ext[0] == 'g' || !strcmp(q.ext, "webp") ? file : img, file, page, page, tags)) // (one that moves without being a video: the full view shows its file)
      out[(*n)++] = q; else break; // (no memory: those there are)
  }
  return out;
}
// HentaiGifz: what a GIF is tagged with, and its file's true name, are on its own page: 1 it may be shown
static int clip_check(const LvSite *s, LvPost *post, const char *html) {
  char tags[900] = "", words[1400], both[1400], file[900], no[300];
  const char *a = strstr(html, "<article"), *e = a ? strstr(a, "class=\"post-item") : NULL; // (its own part: the others beside it come after)
  if (!a) return 0;
  if (!e) e = a + strlen(a);
  tags_after(a, e, "/tag/", "/\"", tags, sizeof tags);
  snprintf(both, sizeof both, "%s %s", post->tags ? post->tags : "", tags);
  words_of(both, words, sizeof words);
  if (clip_never(words, 1)) return 0;
  // (the GIF that lies where its picture does)
  const char *sl = post->preview ? strrchr(post->preview, '/') : NULL;
  if (sl && (size_t)(sl - post->preview) + 2 < sizeof no) {
    snprintf(no, sizeof no, "%.*s/", (int)(sl - post->preview), post->preview);
    for (const char *g = strstr(html, no); g; g = strstr(g + 1, no)) {
      const size_t l = strcspn(g, "\"' <>\\");
      if (l < 5 || l >= sizeof file || strncmp(g + l - 4, ".gif", 4)) continue;
      snprintf(file, sizeof file, "%.*s", (int)l, g);
      char *d = sdup(file), *m = sdup(file);
      if (!d || !m) { free(d); free(m); return 0; }
      free(post->file); free(post->sample);
      post->file = d; post->sample = m;
      break;
    }
  }
  if (tags[0]) { char *t = sdup(tags); if (t) { free(post->tags); post->tags = t; } }
  (void)s;
  return 1;
}

// ---- What a list's pictures are tagged with, where the list doesn't say (HentaiGif.org, PornGifs) ----
// HentaiGif.org: its list names pictures and pages; its site's own data has the tags ("categories") of as many pages as
// are asked for at once.
// PornGifs: nothing is said of a GIF at all, but there's a list for each tag, newest first. So those of the tags that are
// never shown are read as far back as the GIFs in question go, and theirs are left out. Kept for as long as the app runs.
static const char *const PG_NEVER[] = {"schoolgirl", "student", "teen", "young+and+old"};
enum { PG_NTAGS = 4 };
static struct { long long *id; int n, cap, over; long long back; } pg_tag[PG_NTAGS]; // (over: all of that tag's are here; back: the oldest one of them)
static long long pg_top; // (the newest GIF those lists were asked for of: a newer one, and they're read anew)
static pthread_mutex_t pg_mx = PTHREAD_MUTEX_INITIALIZER;

static LvPost *pgif_parse(const LvSite *s, const char *text, int *n) {
  Json j;
  if (json_parse(&j, text, strlen(text)) != 0) return calloc(1, sizeof(LvPost)); // ("false": there are no more)
  LvPost *out = calloc((size_t)(j.t[0].type == J_ARR ? j.t[0].size : 0) + 1, sizeof *out);
  for (int k = out && j.t[0].type == J_ARR ? json_at(&j, 0, 0) : -1; k >= 0; k = json_next(&j, 0, k)) {
    char id[24], pic[160], file[120], page[120];
    json_gs(&j, k, "id", id, sizeof id);
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = atoll(id); q.width = 500; q.height = 281; q.guess = 1; q.rating = LV_R_EXPLICIT;
    if (q.id <= 0) continue;
    snprintf(q.ext, sizeof q.ext, "gif");
    snprintf(file, sizeof file, "https://cdn.porngifs.com/img/%lld", q.id);
    snprintf(pic, sizeof pic, "%s#lv-part:131072", file); // (its first picture is what a card shows: that's in the first 95 KB)
    snprintf(page, sizeof page, "%s/tag/hentai/%lld", s->base, q.id);
    if (post_fill(&q, pic, file, file, page, page, "hentai")) out[(*n)++] = q; else break;
  }
  json_free(&j);
  return out;
}
// (one of HentaiGif.org's pages in its data: its tags. 0: it's never shown)
static int hgif_tags(const Json *j, int at, char *tags, size_t cap) {
  char t[400], title[400], words[1400], both[1400];
  tags[0] = 0;
  const int l = json_get(j, at, "class_list"), tt = json_get(j, at, "title");
  for (int k = l >= 0 && j->t[l].type == J_ARR ? json_at(j, l, 0) : -1; k >= 0; k = json_next(j, l, k)) {
    json_str(j, k, t, sizeof t);
    if (!strncmp(t, "category-", 9)) site_tag(tags, cap, t + 9, strlen(t + 9));
  }
  title[0] = 0;
  if (tt >= 0) json_gs(j, tt, "rendered", title, sizeof title);
  unent(title);
  snprintf(both, sizeof both, "%s %s", title, tags);
  words_of(both, words, sizeof words);
  if (clip_never(words, 1)) return 0;
  site_tag(tags, cap, "animated", 8); // (what tells its WebPs from a still)
  return 1;
}
int lv_site_asks_more(const LvSite *s) { const ClipSite *c = clip_site(s); return c && (c->how == CL_HGIF || c->how == CL_PGIF); }
int lv_list_asks(const LvSite *s, const LvPost *p, int n, int k, char *url, size_t cap) {
  const ClipSite *c = clip_site(s);
  if (!c || n <= 0) return 0;
  if (c->how == CL_PGIF) {
    long long top = 0, low = p[0].id;
    for (int i = 0; i < n; i++) { if (p[i].id > top) top = p[i].id; if (p[i].id < low) low = p[i].id; }
    int got = 0;
    pthread_mutex_lock(&pg_mx);
    if (top > pg_top) { pg_top = top; for (int t = 0; t < PG_NTAGS; t++) pg_tag[t].n = pg_tag[t].over = 0; }
    for (int t = 0; t < PG_NTAGS && !got; t++) {
      if (pg_tag[t].over || (pg_tag[t].n && pg_tag[t].back < low) || k-- > 0) continue;
      snprintf(url, cap, "%s" PG_LIST, s->base, pg_tag[t].n, PG_NEVER[t]);
      got = 1;
    }
    pthread_mutex_unlock(&pg_mx);
    return got;
  }
  if (c->how != CL_HGIF) return 0;
  // (the tags of as many pages as fit an address: the k-th such address)
  size_t o = 0;
  const size_t most = cap < 1800 ? cap : 1800;
  for (int i = 0; i < n; i++) {
    const char *a = p[i].page + strlen(s->base) + 1;
    const size_t l = strcspn(a, "/?#");
    if (p[i].tags[0] || !l || l > 500) continue; // (one not to be asked for: left out in the end)
    if (o && o + l + 2 > most) { if (!k--) return 1; o = 0; }
    if (o) url[o++] = ','; else o = (size_t)snprintf(url, cap, "%s/wp-json/wp/v2/posts?per_page=100&_fields=link,title,class_list&slug=", s->base);
    if (o + l + 1 > cap) return 0;
    memcpy(url + o, a, l); url[o += l] = 0;
  }
  if (o && !k--) return 1;
  return 0;
}
static void post_out(LvPost *p, int *n, int i) { lv_post_let(&p[i]); memmove(p + i, p + i + 1, (size_t)(--*n - i) * sizeof *p); }
static int post_say(char **at, const char *t) { char *d = sdup(t); if (!d) return 0; free(*at); *at = d; return 1; }
int lv_list_hears(const LvSite *s, const char *url, LvPost *p, int *n, const char *text) {
  const ClipSite *c = clip_site(s);
  if (!c || !text) return -1;
  Json j;
  if (c->how == CL_PGIF) {
    const char *tag = strstr(url, "&tag="), *at = strstr(url, "loadcount=");
    int t = 0, r = -1;
    while (tag && t < PG_NTAGS && strcmp(tag + 5, PG_NEVER[t])) t++;
    if (!tag || !at || t == PG_NTAGS || json_parse(&j, text, strlen(text)) != 0) return -1;
    pthread_mutex_lock(&pg_mx);
    if (atoi(at + 10) != pg_tag[t].n) r = 0; // (another list has asked for the same by now)
    else if (j.t[0].type == J_FALSE) { pg_tag[t].over = 1; r = 0; }
    else if (j.t[0].type == J_ARR) {
      const int more = j.t[0].size, had = pg_tag[t].n;
      long long *g = had + more > pg_tag[t].cap ? realloc(pg_tag[t].id, (size_t)(had + more + 200) * sizeof *g) : pg_tag[t].id;
      if (g || !more) {
        if (g != pg_tag[t].id) { pg_tag[t].id = g; pg_tag[t].cap = had + more + 200; }
        for (int k = json_at(&j, 0, 0); k >= 0 && more; k = json_next(&j, 0, k)) {
          char id[24];
          json_gs(&j, k, "id", id, sizeof id);
          const long long v = atoll(id);
          if (!pg_tag[t].n || v < pg_tag[t].back) pg_tag[t].back = v;
          pg_tag[t].id[pg_tag[t].n++] = v;
        }
        pg_tag[t].over = more < PG_EACH;
        r = 0;
      }
    }
    pthread_mutex_unlock(&pg_mx);
    json_free(&j);
    return r;
  }
  if (c->how != CL_HGIF) return -1;
  if (json_parse(&j, text, strlen(text)) != 0 || j.t[0].type != J_ARR) return -1;
  for (int k = json_at(&j, 0, 0); k >= 0; k = json_next(&j, 0, k)) {
    char page[600], tags[900];
    json_gs(&j, k, "link", page, sizeof page);
    int i = 0;
    while (i < *n && strcmp(p[i].page, page)) i++;
    if (i == *n) continue;
    if (!hgif_tags(&j, k, tags, sizeof tags) || !post_say(&p[i].tags, tags)) post_out(p, n, i);
  }
  json_free(&j);
  // (those asked for that it says nothing of: not shown, whatever they are)
  for (int i = *n - 1; i >= 0; i--) {
    if (p[i].tags[0]) continue;
    const char *a = p[i].page + strlen(s->base) + 1, *in = strstr(url, "&slug=");
    const size_t l = strcspn(a, "/?#");
    for (in = in ? in + 6 : NULL; in && *in; in += strcspn(in, ","), in += *in == ',') if (strcspn(in, ",") == l && !strncmp(in, a, l)) { post_out(p, n, i); break; }
  }
  return 0;
}
void lv_list_sift(const LvSite *s, LvPost *p, int *n) {
  const ClipSite *c = clip_site(s);
  if (!c) return;
  pthread_mutex_lock(&pg_mx);
  for (int i = *n - 1; i >= 0; i--) {
    int out = c->how == CL_HGIF && !p[i].tags[0];
    for (int t = 0; c->how == CL_PGIF && t < PG_NTAGS && !out; t++) for (int k = 0; k < pg_tag[t].n && !out; k++) out = left_out(pg_tag[t].id[k] == p[i].id);
    if (out) post_out(p, n, i);
  }
  pthread_mutex_unlock(&pg_mx);
}
#define R34X_FILES "https://rule34xyz.b-cdn.net/posts"
static void r34x_url(const LvSite *s, const char *clean, int sort, int page, char *out, size_t cap) {
  enum { EACH = 40 };
  char inc[600] = "";
  size_t o = 0;
  for (const char *p = clean; *p; ) { // ("big_breasts" is its "big breasts")
    while (*p == ' ') p++;
    const size_t l = strcspn(p, " ");
    if (!l) break;
    if (*p != '-' && !strchr(p, '"') && !strchr(p, '\\') && o + l + 6 < sizeof inc) {
      o += (size_t)snprintf(inc + o, sizeof inc - o, "%s\"%.*s\"", o ? "," : "", (int)l, p);
      for (size_t k = o - l - 1; k < o; k++) if (inc[k] == '_') inc[k] = ' ';
    }
    p += l;
  }
  const int pg = sort == LV_SORT_RANDOM ? (int)(time(NULL) / 60 % 20) + page : page;
  snprintf(out, cap, "%s/api/v2/post/search/root#lv-json:{\"includeTags\":[%s],\"type\":1,\"take\":%d,\"skip\":%d,\"sortBy\":%d,\"fullPosts\":true}",
           s->base, inc, EACH, (pg < 1 ? 0 : pg - 1) * EACH, sort == LV_SORT_LATEST ? 0 : 1);
}
// (one of a video's files, by its number there: its address, on its CDN where that has it)
static int r34x_file(const Json *j, int files, long long id, int no, const char *name, char *out, size_t cap) {
  char key[8];
  snprintf(key, sizeof key, "%d", no);
  const int at = json_get(j, files, key);
  if (at < 0) return 0;
  int cdn = 0;
  for (int k = json_at(j, at, 0); k >= 0; k = json_next(j, at, k)) cdn |= json_num(j, k) == 2;
  snprintf(out, cap, "%s/%lld/%lld/%lld.%s", cdn ? R34X_FILES : "https://rule34.xyz/posts", id / 1000, id, id, name);
  return 1;
}
// (a post's tags, into tags; and as words for the filter, but for the two whose words mean something else there: "heart-shaped
//  pupils" are eyes, "child bearing hips" a grown woman's. They left out half a page that nothing was wrong with)
static int r34x_tags(const Json *j, int list, char *tags, char *words, size_t cap) {
  char t[200], one[200];
  size_t o = 0;
  int any = 0;
  tags[0] = words[0] = 0;
  for (int k = list >= 0 ? json_at(j, list, 0) : -1; k >= 0; k = json_next(j, list, k)) {
    if ((int)json_gn(j, k, "type") == 32) continue; // ("best of the week", ...)
    json_gs(j, k, "value", t, sizeof t);
    site_tag(tags, cap, t, strlen(t));
    words_of(t, one, sizeof one);
    any |= t[0] != 0;
    if ((strstr(one, "pupils") && !strstr(one, "school")) || !strcmp(one, "child bearing hips") || !strcmp(one, "childbearing hips")) continue;
    const size_t w = strlen(one);
    if (o + w + 2 < cap) { memcpy(words + o, one, w); o += w; words[o++] = ' '; words[o] = 0; }
  }
  return any;
}
static LvPost *r34x_parse(const LvSite *s, const char *text, size_t len, int *n) {
  enum { ROOM = 16000, KEPT = 3000 };
  Json j;
  if (json_parse(&j, text, len) != 0) return NULL;
  const int list = json_get(&j, 0, "items");
  if (list < 0 || j.t[list].type != J_ARR) { json_free(&j); return NULL; }
  LvPost *out = calloc((size_t)j.t[list].size + 1, sizeof *out);
  char *tags = malloc(ROOM), *words = malloc(ROOM);
  if (!tags || !words) { free(out); out = NULL; }
  for (int k = out ? json_at(&j, list, 0) : -1; k >= 0; k = json_next(&j, list, k)) {
    const int files = json_get(&j, k, "files");
    const long long id = (long long)json_gn(&j, k, "id");
    char pic[300] = "", mid[300] = "", clip[300] = "", file[300] = "", page[300];
    if (files < 0 || id <= 0 || (int)json_gn(&j, k, "type") != 1 || !r34x_file(&j, files, id, 100, "mov.mp4", file, sizeof file)) continue;
    if (!r34x_file(&j, files, id, 12, "pic256ex.jpg", pic, sizeof pic) && !r34x_file(&j, files, id, 10, "pic.jpg", pic, sizeof pic)) continue;
    if (r34x_tags(&j, json_get(&j, k, "tags"), tags, words, ROOM) && (any_never(tags) || clip_never(words, 0))) continue;
    if (strlen(tags) > KEPT) { tags[KEPT] = 0; char *e = strrchr(tags, ' '); if (e) *e = 0; }
    r34x_file(&j, files, id, 14, "picsmall.jpg", mid, sizeof mid);
    r34x_file(&j, files, id, 102, "mov256ex.mp4", clip, sizeof clip);
    snprintf(page, sizeof page, "%s/post/%lld", s->base, id);
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = id; q.rating = LV_R_EXPLICIT;
    q.width = (int)json_gn(&j, k, "width"); q.height = (int)json_gn(&j, k, "height");
    if (q.width < 16 || q.height < 16) { q.width = 320; q.height = 180; q.guess = 1; }
    q.duration = (int)json_gn(&j, k, "duration"); q.score = (int)json_gn(&j, k, "likes");
    snprintf(q.ext, sizeof q.ext, "mp4");
    if (!post_fill(&q, pic, mid[0] ? mid : pic, page, page, page, tags)) break;
    q.mid = larger(mid); q.clip = larger(clip);
    out[(*n)++] = q;
  }
  free(tags); free(words);
  json_free(&j);
  return out;
}
// (a video's own page: its tags looked through, then the file that plays best: 720p, else 480p, else as it was put there)
static int r34x_video(const char *text, char *out, size_t cap, int *nev, int small, char *said, size_t said_cap) {
  Json j;
  out[0] = 0; *nev = 0;
  if (json_parse(&j, text, strlen(text)) != 0) return -1;
  const int files = json_get(&j, 0, "files"), tl = json_get(&j, 0, "tags");
  const long long id = (long long)json_gn(&j, 0, "id");
  const size_t cap2 = 16000;
  char *tags = malloc(cap2), *words = malloc(cap2);
  int ok = files >= 0 && id > 0 && tl >= 0 && tags && words;
  if (ok) { r34x_tags(&j, tl, tags, words, cap2); *nev = any_never(tags) || clip_never(words, 0); }
  if (ok && said) snprintf(said, said_cap, "%s", tags);
  static const struct { int no; const char *name; } F[2][5] = {{{113, "mov720.mp4"}, {112, "mov480.mp4"}, {100, "mov.mp4"}, {111, "360.mp4"}, {0, NULL}},
                                                               {{112, "mov480.mp4"}, {111, "360.mp4"}, {113, "mov720.mp4"}, {100, "mov.mp4"}, {0, NULL}}};
  int got = 0;
  for (int k = 0; ok && !*nev && F[small != 0][k].name && !got; k++) got = r34x_file(&j, files, id, F[small != 0][k].no, F[small != 0][k].name, out, cap);
  free(tags); free(words);
  json_free(&j);
  return got ? 0 : -1;
}

// ---- Redgifs ----
int lv_rgifs_token(const char *json, size_t len, char *out, size_t cap) {
  Json j;
  out[0] = 0;
  if (json_parse(&j, json, len) != 0) return -1;
  json_gs(&j, 0, "token", out, cap);
  json_free(&j);
  return strlen(out) > 20 && strlen(out) + 1 < cap ? 0 : -1;
}
static void rgifs_url(const LvSite *s, const char *clean, int sort, int page, char *out, size_t cap) {
  char w[300], e[700];
  // (each word a tag of its, "big_tits" its "Big Tits": all of them, and Hentai)
  snprintf(w, sizeof w, "Hentai%s%s", clean[0] ? "," : "", clean);
  int first = 1;
  for (char *x = w; *x; x++) {
    if (*x == ' ') { *x = ','; first = 1; } else if (*x == '_') { *x = ' '; first = 1; }
    else { if (first) *x = (char)toupper((unsigned char)*x); first = *x == ','; }
  }
  enc(w, e, sizeof e);
  const int pg = sort == LV_SORT_RANDOM ? 1 + (int)(time(NULL) / 60 % 60) + page : page < 1 ? 1 : page;
  snprintf(out, cap, "%s/v2/gifs/search?tags=%s&order=%s&count=40&page=%d", s->base, e, sort == LV_SORT_LATEST ? "latest" : sort == LV_SORT_TOP ? "top" : "trending", pg);
}
static LvPost *rgifs_parse(const LvSite *s, const char *text, size_t len, int *n) {
  Json j;
  if (json_parse(&j, text, len) != 0) return NULL;
  const int list = json_get(&j, 0, "gifs");
  if (list < 0) { json_free(&j); return NULL; }
  LvPost *out = calloc((size_t)(j.t[list].type == J_ARR ? j.t[list].size : 0) + 1, sizeof *out);
  for (int k = out && j.t[list].type == J_ARR ? json_at(&j, list, 0) : -1; k >= 0; k = json_next(&j, list, k)) {
    const int u = json_get(&j, k, "urls"), tl = json_get(&j, k, "tags");
    char id[80], sd[500], hd[500], pic[500], mid[500], page[300], tags[900] = "", words[1600], both[1600], about[600], t[120];
    json_gs(&j, k, "id", id, sizeof id);
    if (u < 0 || !id[0] || (int)json_gn(&j, k, "type") != 1) continue; // (2: a picture)
    json_gs(&j, u, "sd", sd, sizeof sd); json_gs(&j, u, "hd", hd, sizeof hd); json_gs(&j, u, "thumbnail", pic, sizeof pic); json_gs(&j, u, "poster", mid, sizeof mid);
    json_gs(&j, k, "description", about, sizeof about);
    int drawn = 0; // (tagged by whoever put it there: only what's hentai, as this app is about)
    for (int x = tl >= 0 ? json_at(&j, tl, 0) : -1; x >= 0; x = json_next(&j, tl, x)) {
      json_str(&j, x, t, sizeof t);
      site_tag(tags, sizeof tags, t, strlen(t));
      drawn |= !strcasecmp(t, "Hentai") || !strcasecmp(t, "Anime") || !strcasecmp(t, "Ecchi");
    }
    const char *file = sd[0] ? sd : hd;
    if (!drawn || strncmp(file, "https://", 8) || strncmp(pic, "https://", 8)) continue;
    snprintf(both, sizeof both, "%s %s", tags, about);
    words_of(both, words, sizeof words);
    if (clip_never(words, 0)) continue;
    snprintf(page, sizeof page, "%s/watch/%s", s->page_base ? s->page_base : s->base, id);
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = (long long)fnv(id); q.rating = LV_R_EXPLICIT;
    q.width = (int)json_gn(&j, k, "width"); q.height = (int)json_gn(&j, k, "height");
    if (q.width < 16 || q.height < 16) { q.width = 320; q.height = 180; q.guess = 1; }
    q.duration = (int)(json_gn(&j, k, "duration") + 0.5); q.score = (int)json_gn(&j, k, "likes");
    snprintf(q.ext, sizeof q.ext, "mp4");
    int dup = 0;
    for (int x = 0; x < *n && !dup; x++) dup = out[x].id == q.id;
    if (dup) continue;
    if (!post_fill(&q, pic, mid[0] ? mid : pic, file, page, page, tags)) break;
    q.mid = larger(mid);
    out[(*n)++] = q;
  }
  json_free(&j);
  return out;
}

// ---- Eporner ----
static void eporn_url(const LvSite *s, const char *clean, int sort, int page, char *out, size_t cap) {
  char w[300], e[700];
  snprintf(w, sizeof w, "hentai%s%s", clean[0] ? " " : "", clean);
  for (char *x = w; *x; x++) if (*x == '_') *x = ' ';
  enc(w, e, sizeof e);
  const int pg = sort == LV_SORT_RANDOM ? 1 + (int)(time(NULL) / 60 % 80) + page : page < 1 ? 1 : page;
  snprintf(out, cap, "%s/api/v2/video/search/?query=%s&per_page=40&page=%d&thumbsize=big&order=%s&gay=0&lq=0&format=json", s->base, e, pg,
           sort == LV_SORT_LATEST ? "latest" : sort == LV_SORT_TOP ? "top-rated" : "top-weekly");
}
static LvPost *eporn_read(const char *text, size_t len, int *n, int films) { // (films: whatever they are, jav.c looks through them)
  Json j;
  if (json_parse(&j, text, len) != 0) return NULL;
  const int list = json_get(&j, 0, "videos");
  if (list < 0 || j.t[list].type != J_ARR) { json_free(&j); return NULL; }
  LvPost *out = calloc((size_t)j.t[list].size + 1, sizeof *out);
  for (int k = out ? json_at(&j, list, 0) : -1; k >= 0; k = json_next(&j, list, k)) {
    const int th = json_get(&j, k, "default_thumb");
    char id[60], title[400], page[500], pic[600] = "", tags[500], *kw = malloc(3000), *words = malloc(3600);
    json_gs(&j, k, "id", id, sizeof id); json_gs(&j, k, "title", title, sizeof title); json_gs(&j, k, "url", page, sizeof page);
    if (th >= 0) json_gs(&j, th, "src", pic, sizeof pic);
    int ok = kw && words && id[0] && !strncmp(page, "https://", 8) && !strncmp(pic, "https://", 8);
    if (ok) {
      json_gs(&j, k, "keywords", kw, 2600);
      const size_t l = strlen(kw);
      snprintf(kw + l, 3000 - l, " %s", title);
      words_of(kw, words, 3600);
      ok = (films || strstr(words, "hentai")) && !clip_never(words, 1); // (its search finds others beside them)
    }
    free(kw); free(words);
    if (!ok) continue;
    unent(title);
    words_of(title, tags, sizeof tags);
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = (long long)fnv(id); q.rating = LV_R_EXPLICIT;
    q.width = 640; q.height = 360; q.guess = 1;
    q.duration = (int)json_gn(&j, k, "length_sec");
    snprintf(q.ext, sizeof q.ext, "mp4");
    if (!post_fill(&q, pic, pic, page, page, page, tags)) break;
    out[(*n)++] = q;
  }
  json_free(&j);
  return out;
}
static LvPost *eporn_parse(const char *text, size_t len, int *n) { return eporn_read(text, len, n, 0); }
LvPost *lv_eporner_films(const char *text, size_t len, int *n) { *n = 0; return eporn_read(text, len, n, 1); }
static int eporn_video(const char *html, char *out, size_t cap, int *nev, int small) {
  static const char *const SHARP[3][6] = {{"/720/", "/480/", "/360/", "/1080/", "/240/", NULL}, {"/360/", "/240/", "/480/", "/720/", "/1080/", NULL}, {"/480/", "/360/", "/720/", "/240/", "/1080/", NULL}};
  // (a whole film: at 720p that's 2 to 4.5 GB, more than the Vita's Wi-Fi brings in the time it takes to watch. At 480p it's 1 to 1.5)
  const char *const lasts = strstr(html, "\"duration\":");
  int mins = 0;
  if (lasts) { const char *t = lasts + 11 + strcspn(lasts + 11, "PT"); while (*t == 'P' || *t == 'T') t++; for (int k = 0; k < 2 && isdigit((unsigned char)*t); k++) { char *z; const long v = strtol(t, &z, 10); if (*z == 'H' && v < 100) mins += (int)v * 60; else if (*z == 'M' && v < 6000) mins += (int)v; t = *z ? z + 1 : z; } }
  const int which = small ? 1 : mins >= 45 ? 2 : 0;
  out[0] = 0; *nev = 0;
  // (its own tags: what its data says, "keywords")
  const char *k = strstr(html, "\"keywords\":");
  if (k) {
    char raw[1600], words[1600];
    snprintf(raw, sizeof raw, "%.*s", (int)strcspn(k + 11, "}]"), k + 11);
    words_of(raw, words, sizeof words);
    if (clip_never(words, 1)) { *nev = 1; return -1; }
  }
  for (int x = 0; SHARP[which][x]; x++)
    for (const char *d = strstr(html, "href=\"/dload/"); d; d = strstr(d + 6, "href=\"/dload/")) {
      const size_t l = strcspn(d + 6, "\"");
      const char *at = strstr(d, SHARP[which][x]), *av1 = strstr(d, "av1");
      if (!at || at > d + 6 + l || l + 30 > cap || (av1 && av1 < d + 6 + l) || strncmp(d + 6 + l - 4, ".mp4", 4)) continue;
      snprintf(out, cap, "https://www.eporner.com%.*s", (int)l, d + 6);
      return 0;
    }
  return -1;
}

static const char *nozomi_ask(const char *page, char *out, size_t cap);
// What's read to know a video's file and tags, where that isn't the page a person looks at. Returns out.
const char *lv_page_ask(const char *page, char *out, size_t cap) {
  static const char AT[] = "https://rule34.xyz/post/";
  if (!strncmp(page, "https://nozomi.la/post/", 23)) return nozomi_ask(page, out, cap);
  if (!strncmp(page, AT, sizeof AT - 1)) snprintf(out, cap, "https://rule34.xyz/api/v2/post/%.*s", (int)strspn(page + sizeof AT - 1, "0123456789"), page + sizeof AT - 1);
  else snprintf(out, cap, "%s", page);
  return out;
}
int lv_page_video(int kind, const char *html, char *out, size_t cap, int *nev, int small) {
  if (kind == BK_XV) return lv_xv_video(html, out, cap, nev);
  if (kind == BK_R34X) return r34x_video(html, out, cap, nev, small, NULL, 0);
  if (kind == BK_EPORN) return eporn_video(html, out, cap, nev, small);
  return lv_kvs_video_of(html, out, cap, nev, small);
}
int lv_page_tags(int kind, const char *html, char *out, size_t cap) {
  char url[400];
  int nev = 0;
  out[0] = 0;
  if (kind != BK_R34X) return -1;
  return r34x_video(html, url, sizeof url, &nev, 0, out, cap) == 0 && out[0] ? 0 : -1;
}
