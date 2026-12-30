// What tools/jav-start.sh asks and reads, by the app's own readers and filter (src/core/jav.c):
//   jav-start lists            the addresses of the labels' lists, one a line
//   jav-start codes DIR        the films in those lists (DIR/0, DIR/1 ...), the most watched first
//   jav-start page CODE        the address of a film's page
//   jav-start made DIR DAY     decor/jav_start.tsv, of the codes on stdin and their pages (DIR/CODE; an empty one: there's none)
#include "../src/core/jav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *text_of(const char *dir, const char *name, size_t *n) {
  char p[600];
  snprintf(p, sizeof p, "%s/%s", dir, name);
  FILE *f = fopen(p, "rb");
  char *b = f ? malloc(8 << 20) : NULL;
  *n = b ? fread(b, 1, (8 << 20) - 1, f) : 0;
  if (b) b[*n] = 0;
  if (f) fclose(f);
  return b;
}
static int by_views(const void *a, const void *b) { const LvJavSeen *p = a, *q = b; return p->views != q->views ? (p->views < q->views) - (p->views > q->views) : strcmp(p->code, q->code); }
int main(int argc, char **argv) {
  char u[900];
  size_t n;
  if (argc > 1 && !strcmp(argv[1], "lists")) for (int k = 0; k < 2 * LV_JAV_LABELS; k++) { lv_jav_films_url(LV_JAV_LABEL[k % LV_JAV_LABELS], k >= LV_JAV_LABELS, u, sizeof u); puts(u); }
  else if (argc > 2 && !strcmp(argv[1], "page")) { lv_jav_page_url(argv[2], u, sizeof u); puts(u); }
  else if (argc > 2 && !strcmp(argv[1], "codes")) {
    static LvJavSeen all[8000], some[120];
    int m = 0;
    for (int k = 0; k < 2 * LV_JAV_LABELS; k++) {
      char name[12];
      snprintf(name, sizeof name, "%d", k);
      char *t = text_of(argv[2], name, &n);
      const int c = t ? lv_jav_films_read(t, n, LV_JAV_LABEL[k % LV_JAV_LABELS], some, 120) : -1;
      free(t);
      if (c < 0) fprintf(stderr, "list %d couldn't be read\n", k);
      for (int i = 0; i < c; i++) { int at = 0; while (at < m && strcmp(all[at].code, some[i].code)) at++; if (at == m && m < 8000) all[m++] = some[i]; else if (at < m && some[i].views > all[at].views) all[at].views = some[i].views; }
    }
    qsort(all, (size_t)m, sizeof *all, by_views);
    for (int k = 0; k < m; k++) puts(all[k].code);
  } else if (argc > 3 && !strcmp(argv[1], "made")) {
    char code[64], l[1200];
    int k = 0, shown = 0;
    printf("%d 2 0\n", atoi(argv[3])); // (its day, how it's written (JAV_FORM), and that there's more to be read)
    while (scanf("%63s", code) == 1 && strlen(code) < LV_JAV_CODE) {
      LvJav j = {.rank = ++k * LV_JAV_STEP};
      char *t = text_of(argv[2], code, &n);
      if (!t || !lv_jav_page_read(t, code, &j)) j.no = 2;
      free(t);
      lv_jav_line(&j, l, sizeof l);
      puts(l);
      shown += !j.no;
    }
    fprintf(stderr, "%d films, %d of them to be shown\n", k, shown);
  } else return 1;
  return 0;
}
