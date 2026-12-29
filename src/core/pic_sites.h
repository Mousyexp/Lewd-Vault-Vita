// Picture sites that aren't read by a booru's API: Gelbooru by its own pages (for whoever has no key), Nozomi, Kusowanka and Pixiv.
// Part of booru.c.
//
// Where a list doesn't say what a post's own file is called, LvPost.file is the address of what does (lv_file_asks): read
// only when the file itself is wanted. The sample, what's looked at, is known without.

#define GEL_PAGE 42 // (posts a page of Gelbooru's has)
static int gel_by_pages(const LvSite *s, const char *key) { return s->kind == BK_GELBOORU && s->needs_key == 2 && !(key && key[0]); }
static void gel_url(const LvSite *s, const char *q, int page, char *out, size_t cap) {
  char e[1500] = "";
  if (q[0]) enc(q, e, sizeof e);
  snprintf(out, cap, "%s/index.php?page=post&s=list&tags=%s&pid=%d", s->base, e[0] ? e : "all", (page - 1) * GEL_PAGE);
}
// <article class="thumbnail-preview"><a id="p123" ...><img src=".../thumbnails/42/64/thumbnail_<md5>.jpg" title="1girl ... score:3
// rating:explicit" class="webm"/>: its files are called by that md5: samples/42/64/sample_<md5>.jpg, images/42/64/<md5>.mp4
static LvPost *gel_parse(const LvSite *s, const char *text, int ratings, int *n) {
  LvPost *out = calloc(GEL_PAGE * 3, sizeof *out);
  char *title = malloc(16384);
  if (!out || !title) { free(out); free(title); return NULL; }
  for (const char *p = strstr(text, "class=\"thumbnail-preview\""), *next; p && *n < GEL_PAGE * 3 - 1; p = next) {
    next = strstr(p + 20, "class=\"thumbnail-preview\"");
    const char *end = next ? next : p + strlen(p), *im = strstr(p, "<img");
    char id[24], img[400], cls[40], stem[80] = "", dir[16] = "";
    if (!im || im > end || !attr(p, end, " id=\"p", id, sizeof id)) continue;
    attr(im, end, "src=", img, sizeof img); attr(im, end, "title=", title, 16384); attr(im, end, "class=", cls, sizeof cls);
    const char *th = strstr(img, "/thumbnails/"), *nm = th ? strstr(th, "/thumbnail_") : NULL;
    if (!atoll(id) || strncmp(img, "https://", 8) || !nm || nm - th != 17) continue;
    snprintf(dir, sizeof dir, "%.5s", th + 12);
    snprintf(stem, sizeof stem, "%.*s", (int)strspn(nm + 11, "0123456789abcdef"), nm + 11);
    unent(title);
    LvPost q;
    memset(&q, 0, sizeof q);
    const char *r = strstr(title, "rating:"), *sc = strstr(title, "score:");
    q.rating = r ? rating_of(r + 7) : LV_R_EXPLICIT;
    q.score = sc ? atoi(sc + 6) : 0;
    char *cut = strstr(title, " score:");
    if (cut) *cut = 0;
    char *t = title + strspn(title, " ");
    if (any_never(t) || left_out(!(q.rating & ratings))) continue;
    q.id = atoll(id);
    char page[300], sample[300], file[300];
    const int host = (int)(th - img);
    snprintf(page, sizeof page, "%s/index.php?page=post&s=view&id=%lld", s->base, q.id);
    snprintf(sample, sizeof sample, "%.*s/samples/%s/sample_%s.jpg", host, img, dir, stem);
    char pad[16]; // (whole words)
    #define GEL_HAS(w) (snprintf(pad, sizeof pad, " %s", w), strstr(title, pad) && strchr(" ", strstr(title, pad)[strlen(pad)]))
    if (strstr(cls, "webm") || GEL_HAS("video")) { snprintf(q.ext, sizeof q.ext, "mp4"); snprintf(file, sizeof file, "%.*s/images/%s/%s.mp4", host, img, dir, stem); snprintf(sample, sizeof sample, "%s", file); }
    else if (GEL_HAS("animated_gif")) { snprintf(q.ext, sizeof q.ext, "gif"); snprintf(file, sizeof file, "%.*s/images/%s/%s.gif", host, img, dir, stem); snprintf(sample, sizeof sample, "%s", file); }
    else { snprintf(q.ext, sizeof q.ext, "jpg"); snprintf(file, sizeof file, "%s", page); }
    #undef GEL_HAS
    if (post_fill(&q, img, sample, file, page, page, t)) out[(*n)++] = q;
  }
  free(title);
  return out;
}

// Nozomi: lists of numbers alone, four bytes each, the newest first (index.nozomi, or a tag's); each post is JSON of its own, read
// as the episode sites' pages are (lv_item_check), forty at a time
#define NOZOMI_IS "https://j.gold-usergeneratedcontent.net/"
static void nozomi_url(const char *clean, int sort, int page, char *out, size_t cap) {
  char w[300], e[900] = "";
  snprintf(w, sizeof w, "%.*s", (int)strcspn(clean, " "), clean); // (one tag at a time: each is a list of its own)
  const int best = sort == LV_SORT_HOT || sort == LV_SORT_TOP, at = sort == LV_SORT_RANDOM ? (int)(time(NULL) / 60 % 200) + page - 1 : page - 1;
  if (w[0]) enc(w, e, sizeof e);
  if (e[0]) snprintf(out, cap, NOZOMI_IS "nozomi/%s%s%s.nozomi#lv-part:%d@%d", best ? "popular/" : "", e, best ? "-Popular" : "", LV_PAGE * 4, at * LV_PAGE * 4);
  else snprintf(out, cap, NOZOMI_IS "index%s.nozomi#lv-part:%d@%d", best ? "-Popular" : "", LV_PAGE * 4, at * LV_PAGE * 4);
}
static LvPost *nozomi_parse(const char *text, size_t len, int *n) {
  LvPost *out = calloc(LV_PAGE + 1, sizeof *out);
  if (!out || (len && text[0] == '<')) { free(out); return NULL; }
  for (size_t k = 0; k + 4 <= len && *n < LV_PAGE; k += 4) {
    const unsigned char *b = (const unsigned char *)text + k;
    const long long id = (long long)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3];
    char page[120];
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = id; q.rating = LV_R_QUESTIONABLE;
    snprintf(q.ext, sizeof q.ext, "jpg");
    snprintf(page, sizeof page, "https://nozomi.la/post/%lld.html", id);
    if (id && post_fill(&q, "", "", "", page, page, "")) out[(*n)++] = q;
  }
  return out;
}
static const char *nozomi_ask(const char *page, char *out, size_t cap) {
  const char *id = page + 23; // ("https://nozomi.la/post/": 23)
  const int l = (int)strspn(id, "0123456789");
  if (l < 3) { snprintf(out, cap, "%s", page); return out; }
  snprintf(out, cap, NOZOMI_IS "post/%c/%.2s/%.*s.json", id[l - 1], id + l - 3, l, id);
  return out;
}
static int nozomi_check(LvPost *post, const char *json) {
  Json j;
  if (json_parse(&j, json, strlen(json)) != 0) return 0;
  static const char *const KIND[] = {"artist", "copyright", "character", "general"};
  char tags[6000] = "", id[80] = "", type[8] = "", w[96], u[300], v[300], pv[300];
  size_t o = 0;
  for (int k = 0; k < 4; k++) {
    const int l = json_get(&j, 0, KIND[k]);
    for (int i = 0; l >= 0 && j.t[l].type == J_ARR && i < j.t[l].size; i++) {
      json_gs(&j, json_at(&j, l, i), "tag", w, sizeof w);
      if (!w[0] || o + strlen(w) + 2 >= sizeof tags) continue;
      o += (size_t)snprintf(tags + o, sizeof tags - o, "%s%s", o ? " " : "", w);
    }
  }
  const int us = json_get(&j, 0, "imageurls"), one = us >= 0 && j.t[us].type == J_ARR && j.t[us].size > 0 ? json_at(&j, us, 0) : 0;
  json_gs(&j, one, "dataid", id, sizeof id);
  json_gs(&j, one, "type", type, sizeof type);
  char vid[8];
  json_gs(&j, one, "is_video", vid, sizeof vid);
  post->width = (int)json_gn(&j, one, "width"); post->height = (int)json_gn(&j, one, "height");
  json_free(&j);
  const size_t l = strlen(id);
  if (l < 8 || l > 72 || strspn(id, "0123456789abcdef") != l || !tags[0] || any_never(tags)) return 0;
  // (".../<the last of it>/<the two before>/<all of it>")
  char at[120];
  snprintf(at, sizeof at, "%c/%.2s/%s", id[l - 1], id + l - 3, id);
  const int video = vid[0] || !strcmp(type, "mp4") || !strcmp(type, "webm"), gif = !video && !strcmp(type, "gif");
  if (video) snprintf(u, sizeof u, "https://v.gold-usergeneratedcontent.net/%s.%s", at, type[0] ? type : "mp4");
  else snprintf(u, sizeof u, "https://%c.gold-usergeneratedcontent.net/%s.%s", gif ? 'g' : 'w', at, gif ? "gif" : "webp");
  snprintf(v, sizeof v, "%s", u);
  snprintf(pv, sizeof pv, "https://qtn.gold-usergeneratedcontent.net/%s.%s.webp", at, type[0] ? type : "jpg");
  LvPost q;
  memset(&q, 0, sizeof q);
  if (!post_fill(&q, pv, v, u, post->page ? post->page : "", post->source ? post->source : "", tags)) return 0;
  free(post->preview); free(post->sample); free(post->file); free(post->page); free(post->source); free(post->tags); // (only these: what else it has stays its own)
  post->preview = q.preview; post->sample = q.sample; post->file = q.file; post->page = q.page; post->source = q.source; post->tags = q.tags;
  snprintf(post->ext, sizeof post->ext, "%s", video ? type[0] ? type : "mp4" : gif ? "gif" : "webp");
  return 1;
}

// Kusowanka: its lists say a post's tags by number only, so each one's page is read before it's shown
static void kuso_url(const LvSite *s, const char *clean, int sort, int page, char *out, size_t cap) {
  char w[300], e[900] = "", more[24] = "";
  snprintf(w, sizeof w, "%s", clean);
  for (char *x = w; *x; x++) if (*x == '_') *x = ' '; // (its tags are written with spaces: "blue eyes")
  if (sort == LV_SORT_RANDOM) page += (int)(time(NULL) / 60 % 200);
  if (w[0]) enc(w, e, sizeof e);
  if (page > 1) snprintf(more, sizeof more, "%spage=%d", e[0] ? "&" : "?", page);
  if (e[0]) snprintf(out, cap, "%s/search/?q=%s%s", s->base, e, more);
  else snprintf(out, cap, "%s/%s%s", s->base, "", more);
}
static LvPost *kuso_parse(const LvSite *s, const char *text, int *n) {
  LvPost *out = calloc(81, sizeof *out);
  if (!out) return NULL;
  for (const char *p = strstr(text, "class=\"box_thumb\""), *next; p && *n < 80; p = next) {
    next = strstr(p + 10, "class=\"box_thumb\"");
    const char *end = next ? next : p + strlen(p);
    char id[40], bg[600], page[120];
    if (!attr(p, end, "href=\"/post/", id, sizeof id) || !atoll(id) || !attr(p, end, "data-bg=", bg, sizeof bg) || strncmp(bg, "https://", 8)) continue;
    LvPost q;
    memset(&q, 0, sizeof q);
    q.id = atoll(id); q.rating = LV_R_EXPLICIT;
    const char *gif = strstr(p, "box_preview gif"), *vid = strstr(p, "box_preview video");
    if (vid && vid < end) continue; // (its videos' files aren't said)
    snprintf(q.ext, sizeof q.ext, "%s", gif && gif < end ? "gif" : "jpg");
    snprintf(page, sizeof page, "%s/post/%lld/", s->base, q.id);
    if (post_fill(&q, bg, bg, bg, page, page, "")) out[(*n)++] = q;
  }
  return out;
}
static int kuso_check(LvPost *post, const char *html) {
  char tags[6000] = "", t[96], sample[600] = "", file[600], type[12] = "", x[16];
  size_t o = 0;
  const char *l = strstr(html, "class='tags_list'"), *e;
  for (const char *p = l ? l : html; (p = strstr(p, "href=\"/")); p += 7) { // (<a href="/tag/blue-dress/">; its parodies', artists' and characters' with them)
    const char *a = p + 7, *b = strchr(a, '/');
    if (!b || !((b - a == 3 && !strncmp(a, "tag", 3)) || (b - a == 6 && (!strncmp(a, "parody", 6) || !strncmp(a, "artist", 6))) || (b - a == 9 && !strncmp(a, "character", 9)))) continue;
    e = strchr(++b, '/');
    if (!e || e - b > 90 || e == b) continue;
    size_t k = 0;
    for (; b < e; b++) t[k++] = *b == '-' ? '_' : *b;
    t[k] = 0;
    if (o + k + 2 < sizeof tags) o += (size_t)snprintf(tags + o, sizeof tags - o, "%s%s", o ? " " : "", t);
  }
  const char *s = strstr(html, "kusowanka.com/samples/");
  if (!s) s = strstr(html, "kusowanka.com/original/"); // (a GIF, or a small one: there's only that)
  while (s && s > html && s[-1] != '"') s--;
  if (s && (e = strchr(s, '"')) && e - s < 590) snprintf(sample, sizeof sample, "%.*s", (int)(e - s), s);
  if (!tags[0] || any_never(tags) || strncmp(sample, "https://", 8)) return 0;
  const char *ex = strstr(html, "class=\"expand\"");
  if (ex) {
    const char *ee = strchr(ex, '>');
    if (attr(ex, ee, "data-width=", x, sizeof x)) post->width = atoi(x);
    if (attr(ex, ee, "data-height=", x, sizeof x)) post->height = atoi(x);
    attr(ex, ee, "data-type=", type, sizeof type);
  }
  char *at = strstr(sample, "/samples/"), *dot = strrchr(sample, '.');
  if (type[0] && at && dot) snprintf(file, sizeof file, "%.*s/original/%.*s.%s", (int)(at - sample), sample, (int)(dot - at - 9), at + 9, type);
  else snprintf(file, sizeof file, "%s", sample);
  const int gif = !strcmp(type, "gif");
  char *a = sdup(gif ? file : sample), *b = sdup(file), *c = sdup(tags);
  if (!a || !b || !c) { free(a); free(b); free(c); return 0; }
  free(post->sample); free(post->file); free(post->tags);
  post->sample = a; post->file = b; post->tags = c;
  snprintf(post->ext, sizeof post->ext, "%s", gif ? "gif" : !strcmp(type, "png") ? "png" : "jpg");
  return 1;
}

// Pixiv, as anyone sees it without an account: what's for all ages. Its newest by a tag, or the day's (Hot), the week's or the month's (Top) best
static void pixiv_url(const LvSite *s, const char *clean, int sort, int span, int page, char *out, size_t cap) {
  char w[300], e[900];
  snprintf(w, sizeof w, "%s", clean);
  for (char *x = w; *x; x++) if (*x == '_') *x = ' ';
  if (!w[0] && (sort == LV_SORT_HOT || sort == LV_SORT_TOP)) { snprintf(out, cap, "%s/ranking.php?mode=%s&content=illust&p=%d&format=json", s->base, sort == LV_SORT_HOT || span == LV_SPAN_DAY ? "daily" : span == LV_SPAN_WEEK ? "weekly" : "monthly", page); return; }
  if (sort == LV_SORT_RANDOM) page += (int)(time(NULL) / 60 % 100);
  enc(w[0] ? w : "\xE5\xA5\xB3\xE3\x81\xAE\xE5\xAD\x90", e, sizeof e); // (nothing asked for: its commonest tag, drawings of women and girls)
  for (char *x = e; *x; x++) if (*x == '+') { const size_t l = strlen(x); if (l + 3 > sizeof e - (size_t)(x - e)) break; memmove(x + 3, x + 1, l); memcpy(x, "%20", 3); }
  snprintf(out, cap, "%s/ajax/search/illustrations/%s?word=%s&order=date_d&mode=all&p=%d&s_mode=s_tag&type=illust", s->base, e, e, page);
}
static LvPost *pixiv_parse(const LvSite *s, const char *text, size_t len, int *n) {
  Json j;
  if (json_parse(&j, text, len) != 0) return NULL;
  int rank = 1, l = json_get(&j, 0, "contents");
  if (l < 0) { rank = 0; const int b = json_get(&j, 0, "body"), i = b >= 0 ? json_get(&j, b, "illust") : -1; l = i >= 0 ? json_get(&j, i, "data") : -1; }
  if (l < 0 || j.t[l].type != J_ARR) { json_free(&j); return NULL; }
  LvPost *out = calloc((size_t)j.t[l].size + 1, sizeof *out);
  if (!out) { json_free(&j); return NULL; }
  for (int k = 0; k < j.t[l].size; k++) {
    const int it = json_at(&j, l, k);
    char id[24], url[400], tags[1200] = "", w[160], who[120], mid[300], pv[300], file[200], page[100];
    LvPost q;
    memset(&q, 0, sizeof q);
    if (rank) snprintf(id, sizeof id, "%lld", (long long)json_gn(&j, it, "illust_id")); else json_gs(&j, it, "id", id, sizeof id);
    q.id = atoll(id);
    json_gs(&j, it, "url", url, sizeof url);
    q.width = (int)json_gn(&j, it, "width"); q.height = (int)json_gn(&j, it, "height");
    // (".../img/2026/12/29/15/04/25/153871306_p0_...": when it was put there names all its sizes)
    const char *at = strstr(url, "/img/"), *us = at ? strrchr(at, '_') : NULL;
    if (!q.id || !at || !us || us - at > 60) continue;
    size_t o = 0;
    json_gs(&j, it, rank ? "user_name" : "userName", who, sizeof who);
    int no = json_gn(&j, it, "xRestrict") > 0;
    const int tl = json_get(&j, it, "tags");
    for (int i = -1; tl >= 0 && j.t[tl].type == J_ARR && i < j.t[tl].size; i++) {
      if (i < 0) snprintf(w, sizeof w, "%s", who); else json_str(&j, json_at(&j, tl, i), w, sizeof w);
      no |= lv_wide_minors(w);
      size_t m = 0;
      for (char *x = w; *x; x++) w[m++] = *x == ' ' ? '_' : *x;
      if (m && o + m + 2 < sizeof tags) o += (size_t)snprintf(tags + o, sizeof tags - o, "%s%s", o ? " " : "", w);
    }
    json_gs(&j, it, "title", w, sizeof w);
    char said[600];
    words_of(tags, said, sizeof said);
    if (json_gn(&j, it, "aiType") == 2 && o + 14 < sizeof tags) snprintf(tags + o, sizeof tags - o, " ai_generated");
    if (left_out(no || lv_wide_minors(w)) || any_never(tags) || lv_booru_never_tags(said)) continue;
    q.rating = LV_R_GENERAL;
    snprintf(q.ext, sizeof q.ext, "jpg");
    snprintf(pv, sizeof pv, "https://i.pximg.net/c/540x540_70/img-master%.*s_master1200.jpg", (int)(us - at), at);
    snprintf(mid, sizeof mid, "https://i.pximg.net/img-master%.*s_master1200.jpg", (int)(us - at), at);
    snprintf(file, sizeof file, "%s/ajax/illust/%s", s->base, id);
    snprintf(page, sizeof page, "%s/artworks/%s", s->base, id);
    if (post_fill(&q, pv, mid, file, page, page, tags)) out[(*n)++] = q;
  }
  json_free(&j);
  return out;
}

// 1: that's not a file, but what's read to learn its address
int lv_file_asks(const char *file) { return file && (strstr(file, "gelbooru.com/index.php?page=post&s=view") || !strncmp(file, "https://www.pixiv.net/ajax/illust/", 34)); }
int lv_file_find(const char *file, const char *said, char *out, size_t cap) {
  out[0] = 0;
  if (!strncmp(file, "https://www.pixiv.net/", 22)) return jsval(said, said + strlen(said), "\"original\":\"", out, cap) && !strncmp(out, "https://i.pximg.net/", 20) ? 0 : -1;
  // (Gelbooru: <a href="https://img4.gelbooru.com/images/b4/c5/<md5>.png" ...>Original image</a>; its og:image is the same)
  for (const char *p = strstr(said, "gelbooru.com/"); p; p = strstr(p + 13, "gelbooru.com/")) {
    const char *im = p + 13 + strspn(p + 13, "/"), *b = p, *e = p + strcspn(p, "\"'<> ");
    if (strncmp(im, "images/", 7) || !*e) continue;
    while (b > said && p - b < 40 && b[-1] != '"' && b[-1] != '\'') b--;
    if (strncmp(b, "https://", 8) || (size_t)(e - b) >= cap) continue;
    snprintf(out, cap, "%.*s/%.*s", (int)(p + 12 - b), b, (int)(e - im), im);
    return 0;
  }
  return -1;
}
