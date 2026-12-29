// What a card site's own page for a video tags it with, as the app writes tags ("big_breasts"), and which file it names. Part of booru.c.

// The tags on a video's page, "big_breasts ahegao": what stands after `mark` in each link to one, up to `end`. "": none
static void card_page_tags(const char *base, const char *html, char *out, size_t cap) {
  static const struct { const char *base, *mark; char end; } P[] = {
    {"https://hstream.moe", "tags%5B0%5D=", '"'}, {"https://hentaverse.com", "\"categorie_btn\" href=\"/categories/", '"'}};
  size_t o = 0;
  out[0] = 0;
  for (size_t k = 0; k < sizeof P / sizeof *P; k++) if (!strcmp(P[k].base, base))
    for (const char *p = strstr(html, P[k].mark); p; p = strstr(p + 1, P[k].mark)) {
      const char *a = p + strlen(P[k].mark), *e = a + strcspn(a, "\"&?<");
      if (*e != P[k].end || e - a > 60 || e == a) continue;
      char t[72]; size_t n = 0;
      for (const char *c = a; c < e; c++) {
        if (*c == '%' && c + 2 < e && isxdigit((unsigned char)c[1]) && isxdigit((unsigned char)c[2])) { t[n++] = '_'; c += 2; continue; }
        t[n++] = *c == '-' || *c == ' ' || *c == '+' ? '_' : (char)tolower((unsigned char)*c);
      }
      while (n && t[n - 1] == '_') n--;
      t[n] = 0;
      if (!n || o + n + 2 >= cap) continue;
      char pad[1200], one[80];
      snprintf(pad, sizeof pad, " %s ", out); snprintf(one, sizeof one, " %s ", t);
      if (strstr(pad, one)) continue; // (told twice)
      o += (size_t)snprintf(out + o, cap - o, "%s%s", o ? " " : "", t);
    }
  // (HentaiBros, a WordPress blog: "... tag-creampie tag-large-breasts-new ..." in its post's class)
  const char *h = !strcmp(base, "https://hentaibros.net") ? strstr(html, " hentry ") : NULL, *he = h ? strchr(h, '"') : NULL;
  for (const char *p = h; p && (p = strstr(p, " tag-")) && p < he; ) {
    p += 5;
    size_t n = strcspn(p, " \"");
    if (n > 4 && !strncmp(p + n - 4, "-new", 4)) n -= 4;
    if (o + n + 2 >= cap) break;
    if (o) out[o++] = ' ';
    for (size_t k = 0; k < n; k++) out[o++] = p[k] == '-' ? '_' : p[k];
    out[o] = 0;
  }
}
// Where such a page's video is, where it doesn't stand in the page as a player's MP4 (cards_file). 1 found
static int card_page_file(const char *base, const char *html, char *out, size_t cap) {
  // (HStream: its files lie beside the subtitles its page offers: .../2023/Show/E03/eng.ass, x264.720p.mp4)
  if (!strcmp(base, "https://hstream.moe")) {
    const char *e = strstr(html, "/eng.ass"), *b = e;
    while (b && b > html && b[-1] != '"' && b[-1] != '\'' && b[-1] != '>' && e - b < 400) b--;
    return e && !strncmp(b, "https://", 8) && snprintf(out, cap, "%.*s/x264.720p.mp4", (int)(e - b), b) < (int)cap;
  }
  // (HentaiBros: its player's list, data-item="{&quot;sources&quot;:[{&quot;src&quot;:&quot;https:\/\/...mp4&quot;)
  if (!strcmp(base, "https://hentaibros.net")) {
    const char *m = strstr(html, "&quot;src&quot;:&quot;"), *e = m ? strstr(m + 22, "&quot;") : NULL;
    char raw[700]; size_t o = 0;
    if (!e || e - m > 600) return 0;
    for (const char *c = m + 22; c < e; c++) if (*c != '\\') raw[o++] = *c;
    raw[o] = 0;
    if (strncmp(raw, "https://", 8) || !strstr(raw, ".mp4")) return 0;
    spaces_enc(raw, out, cap);
    return 1;
  }
  return 0;
}
