// The comics' sources added on 2026-12-29 whose pages aren't like the others': what of each is read here (LvMSrc.how), and
// Omega Scans' own data. Part of manga.c.
//   A book's id is a path as everywhere (lv_ms_url makes it an address): with Omega Scans it's its data's.

// what's between two marks, tags off, a space for each: for its tags
static void words_between(const char *from, const char *to, char *out, size_t cap) {
  size_t o = strlen(out);
  int in = 0;
  for (const char *p = from; p && *p && (!to || p < to) && o + 2 < cap; p++) {
    if (*p == '<') { in = 1; if (o && out[o - 1] != ' ') out[o++] = ' '; } else if (*p == '>') in = 0; else if (!in) out[o++] = *p;
  }
  out[o] = 0;
}
static const char *own_tags(int how, const char *html, char *out, size_t cap) { // (NULL: it can't be told where they are)
  out[0] = 0;
  const char *a = NULL, *b = NULL;
  if (how == MH_EAH) { a = strstr(html, ">Tags</dt>"); b = a ? strstr(a, "</dd>") : NULL; }
  else if (how == MH_HENTAI20) { a = strstr(html, "class=\"mgen\""); if (!a) a = strstr(html, "class=\"wd-full\"><b>Genres"); b = a ? strstr(a, "</div>") : NULL; }
  else if (how == MH_HENTALK) { // (its data: tags:[{namespace:"tag",name:"Busty"}, ...])
    a = strstr(html, "gallery:{id:"); a = a ? strstr(a, "tags:[") : NULL; b = a ? strchr(a, ']') : NULL;
  }
  if (a && b) words_between(a, b, out, cap);
  return a ? out : NULL;
}

// ---- a chapter's or a book's own pages ----
static int more_pages(int src, const char *html, char ***urls) {
  const int how = LV_MSRC[src].how;
  char a[700], tags[3000];
  Urls u = {0};
  if (LV_MSRC[src].single) { // (a book of its own: what it's tagged as)
    if (!own_tags(how, html, tags, sizeof tags)) page_tags(html, tags, sizeof tags);
    if (lv_manga_never(tags)) return -2;
  }
  if (how == MH_EAH) { // (/galleries/<which>/thumbnail/image1t.jpg; its pages: /galleries/<which>/image1.webp)
    const char *t = strstr(html, "/thumbnail/image1t."), *b = t;
    while (b && b > html && b[-1] != '"' && t - b < 300) b--;
    int n = 0;
    for (const char *p = strstr(html, "href=\"/a/"); p; p = strstr(p + 9, "href=\"/a/")) { const char *c = p + 9; while (isdigit((unsigned char)*c)) c++; if (*c == '/' && isdigit((unsigned char)c[1]) && atoi(c + 1) + 1 > n) n = atoi(c + 1) + 1; }
    static const char *const SAID[] = {">Pages</dt>", "\"numPages\":", "numberOfPages\":", "\\\"pageCount\\\":", "\\\"pages\\\":", NULL};
    for (int k = 0; SAID[k]; k++) { const char *s = strstr(html, SAID[k]); int m = s ? num_at(s + strlen(SAID[k])) : 0; if (m > n) n = m; }
    if (!t || strncmp(b, "https://", 8) || n < 1 || n > 3000) return -1;
    for (int k = 1; k <= n; k++) { snprintf(a, sizeof a, "%.*s/image%d.webp", (int)(t - b), b, k); urls_add(&u, a); }
    return urls_give(&u, urls, -1);
  }
  if (how == MH_HENTALK) { // (gallery:{id:18908,hash:"1826bd1a2b93fd7b",...,images:[{filename:"001.png",pageNumber:1,...)
    const char *g = strstr(html, "gallery:{id:"), *h = g ? strstr(g, "hash:\"") : NULL, *im = g ? strstr(g, "images:[") : NULL, *e = im ? strchr(im, ']') : NULL;
    if (!h || !e || h > im) return -1;
    const size_t hl = strspn(h + 6, "0123456789abcdef");
    if (hl < 6 || hl > 64) return -1;
    for (const char *p = strstr(im, "pageNumber:"); p && p < e; p = strstr(p + 11, "pageNumber:")) { snprintf(a, sizeof a, "%s/image/%.*s/%d", LV_MSRC[src].base, (int)hl, h + 6, atoi(p + 11)); urls_add(&u, a); }
    return urls_give(&u, urls, -1);
  }
  if (how == MH_2HENTAI) { // ("contentUrl":"https://i.2hentai.com/m/2026/02_23/417713/001.webp" and "numberOfPages":24, in its page's data)
    const char *p = strstr(html, "\"contentUrl\":\""), *s = p ? p + 14 : "", *q = strstr(html, "\"numberOfPages\":");
    const size_t l = strcspn(s, "\"");
    const int n = q ? atoi(q + 16) : 0;
    if (l < 20 || l > 300 || strncmp(s, "https://i.", 10) || memcmp(s + l - 9, "/001.", 5) || n < 1 || n > 3000) return -1;
    for (int k = 1; k <= n; k++) { snprintf(a, sizeof a, "%.*s/%03d.%.4s", (int)l - 9, s, k, s + l - 4); urls_add(&u, a); }
    return urls_give(&u, urls, -1);
  }
  if (how == MH_OMEGA) { // ({"chapter":{...,"chapter_data":{"images":["https://...", ...)
    Json j;
    if (json_parse(&j, html, strlen(html)) != 0) return -1;
    const int data = json_get(&j, json_get(&j, 0, "chapter"), "chapter_data");
    int im = json_get(&j, data, "images");
    if (json_at(&j, im, 0) < 0) im = json_get(&j, data, "files");
    for (int p = json_at(&j, im, 0); p >= 0; p = json_next(&j, im, p)) {
      if (j.t[p].type == J_OBJ) json_gs(&j, p, "url", a, sizeof a); else json_str(&j, p, a, sizeof a);
      if (!strncmp(a, "https://", 8)) urls_add(&u, a);
    }
    json_free(&j);
    return urls_give(&u, urls, -1);
  }
  return -3; // (as the others')
}

// ---- their lists ----
static int more_list_url(int src, const char *q, int page, char *out, size_t cap) {
  const LvMSrc *s = &LV_MSRC[src];
  char e[300] = "";
  if (q && q[0]) enc(q, e, sizeof e);
  if (s->how == MH_OMEGA) { snprintf(out, cap, "%s/query?page=%d&perPage=30&series_type=Comic&query_string=%s&order=desc&orderBy=latest&adult=true", s->base, page, e); return 1; }
  if (s->how == MH_TOONTOP && e[0]) { snprintf(out, cap, "https://api.toontop.io/titles/search?q=%s&page=%d&limit=30", e, page); return 1; } // (its search is a page of its own code; its list is a page of links)
  return 0;
}
static int more_list(int src, const char *html, LvBook *out, int cap) { // (-1: it's a page of links, as the others')
  const int how = LV_MSRC[src].how;
  if (how != MH_OMEGA && !(how == MH_TOONTOP && html[strspn(html, " \r\n\t")] == '{')) return -1;
  Json j;
  if (json_parse(&j, html, strlen(html)) != 0) return 0;
  int got = 0;
  const int l = how == MH_OMEGA ? json_get(&j, 0, "data") : json_get(&j, json_get(&j, 0, "data"), "items");
  char w[300], story[1500];
  for (int it = json_at(&j, l, 0); it >= 0 && got < cap; it = json_next(&j, l, it)) {
    LvBook *b = &out[got];
    memset(b, 0, sizeof *b);
    int no = 0;
    if (how == MH_OMEGA) { // ({"id":781,"title":"...","series_slug":"...","thumbnail":"https://...","description":"..."})
      snprintf(b->id, sizeof b->id, "/chapter/query?page=1&perPage=500&series_id=%d", (int)json_gn(&j, it, "id"));
      json_gs(&j, it, "title", b->title, sizeof b->title);
      json_gs(&j, it, "thumbnail", b->cover, sizeof b->cover);
      json_gs(&j, it, "description", story, sizeof story);
    } else { // ({"url":"/titles/r8G6Oq2P-secret-admirer","name":"...","cover":"https://...","summary":"...","genres":[{"name":"Adult"},...]})
      const int g = json_get(&j, it, "genres");
      json_gs(&j, it, "url", b->id, sizeof b->id);
      if (strncmp(b->id, "/titles/", 8)) continue;
      json_gs(&j, it, "name", b->title, sizeof b->title);
      json_gs(&j, it, "cover", b->cover, sizeof b->cover);
      size_t n = 0;
      for (int k = json_at(&j, g, 0); k >= 0 && n + 60 < sizeof b->tags; k = json_next(&j, g, k)) n += (size_t)snprintf(b->tags + n, sizeof b->tags - n, "%s%.50s", n ? ", " : "", json_gs(&j, k, "name", w, sizeof w));
      json_gs(&j, it, "summary", story, sizeof story);
    }
    // (what it's about says it, too, where nothing tags it: only the words that mean nothing else)
    static const char *const SAYS[] = {"loli", "lolicon", "shota", "shotacon", "underage", "toddler", "preteen", NULL};
    for (int k = 0; SAYS[k] && !no; k++) for (const char *p = strcasestr(story, SAYS[k]); p && !no; p = strcasestr(p + 1, SAYS[k])) no = (p == story || !isalpha((unsigned char)p[-1])) && !isalpha((unsigned char)p[strlen(SAYS[k])]);
    if (!b->title[0] || lv_ms_leave_out(no || lv_manga_never(b->title) || lv_manga_never(b->tags) || lv_wide_minors(b->title))) continue;
    got++;
  }
  json_free(&j);
  return got;
}

// ---- their chapters ----
static int more_chapters(int src, const char *html, const char *book, LvChapter *out, int cap) { // (-3: as the others')
  const int how = LV_MSRC[src].how;
  int got = 0;
  if (how == MH_OMEGA) {
    Json j;
    if (json_parse(&j, html, strlen(html)) != 0) return -1;
    const int l = json_get(&j, 0, "data");
    // (the newest are first: of a very long one, its beginning's kept)
    char w[200], slug[120];
    for (int it = json_at(&j, l, 0); it >= 0; it = json_next(&j, l, it)) {
      if (got >= cap) { memmove(out, out + 1, (size_t)(cap - 1) * sizeof *out); got = cap - 1; }
      LvChapter *c = &out[got];
      memset(c, 0, sizeof *c);
      // ({"chapter_name":"Chapter 12","chapter_slug":"chapter-12","price":0,"series":{"series_slug":"the-wicked-shaman"}}: what costs there is left out)
      json_gs(&j, it, "chapter_slug", w, sizeof w);
      json_gs(&j, json_get(&j, it, "series"), "series_slug", slug, sizeof slug);
      if (!w[0] || !slug[0] || json_gn(&j, it, "price") > 0) continue;
      snprintf(c->id, sizeof c->id, "/chapter/%.90s/%.90s", slug, w);
      json_gs(&j, it, "chapter_name", c->label, sizeof c->label);
      if (!c->label[0]) chapter_label(c->id, c->label, sizeof c->label);
      got++;
    }
    json_free(&j);
    qsort(out, (size_t)got, sizeof *out, cmp_ch);
    return got;
  }
  if (how != MH_HENTAI18 && how != MH_HENTAI20 && how != MH_RAWDEX) return -3;
  char tags[3000], own[220];
  if (!own_tags(how, html, tags, sizeof tags)) page_tags(html, tags, sizeof tags);
  if (lv_manga_never(tags) || lv_wide_minors(tags)) return -2;
  // the book's own name in its address: its chapters' begin with it ("/read-hentai/<name>-chapter-12-ch123", "/<name>-chapter-12/"),
  // or are under it, by their number alone ("/manga/<name>/12/")
  size_t bl = strlen(book);
  while (bl && book[bl - 1] == '/') bl--;
  if (how == MH_HENTAI18) snprintf(own, sizeof own, "%.*s-", (int)bl, book);
  else if (how == MH_RAWDEX) snprintf(own, sizeof own, "%.*s/", (int)bl, book);
  else own[0] = 0;
  const char *start = how == MH_HENTAI20 ? strstr(html, "id=\"chapterlist\"") : html, *end = start && how == MH_HENTAI20 ? strstr(start, "</ul>") : NULL;
  for (const char *p = start ? strstr(start, "<a ") : NULL; p && got < cap && (!end || p < end); p = strstr(p + 3, "<a ")) {
    char href[400];
    if (attr(p, "href", href, sizeof href) != 0) continue;
    const char *sp = site_path(src, href);
    if (!sp || (own[0] ? strncmp(sp, own, strlen(own)) != 0 : !strstr(sp, "-chapter-"))) continue;
    if (how == MH_RAWDEX && !isdigit((unsigned char)sp[strlen(own)])) continue;
    // (a short one's only chapter: "<name>-oneshot-ch158438")
    const int whole = how == MH_HENTAI18 && !strncmp(sp + strlen(own), "oneshot-ch", 10);
    if (how == MH_HENTAI18 && !whole && strncmp(sp + strlen(own), "chapter-", 8) != 0) continue;
    int dup = 0;
    for (int k = 0; k < got && !dup; k++) dup = !strcmp(out[k].id, sp);
    if (dup) continue;
    memset(&out[got], 0, sizeof out[got]);
    snprintf(out[got].id, sizeof out[got].id, "%s", sp);
    // (its number: "12", "12-5" or "077")
    const char *n = strstr(sp, "-chapter-");
    n = how == MH_RAWDEX ? sp + strlen(own) : whole ? "1" : n + 9;
    char num[24] = "";
    size_t o = 0;
    for (; o + 1 < sizeof num && (isdigit((unsigned char)*n) || (*n == '-' && isdigit((unsigned char)n[1]) && !strchr(num, '.'))); n++) { num[o++] = *n == '-' ? '.' : *n; num[o] = 0; }
    if (num[0]) snprintf(out[got].label, sizeof out[got].label, "Chapter %g", atof(num)); else chapter_label(sp, out[got].label, sizeof out[got].label);
    got++;
  }
  qsort(out, (size_t)got, sizeof *out, cmp_ch);
  return got;
}
