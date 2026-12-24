// Two-way Favourites' merge (src/favmerge.c): additions and removals from either side.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/core/favmerge.h"

static int fails;
static void put(const char *path, const char *text) { FILE *f = fopen(path, "wb"); fputs(text, f); fclose(f); }
static void expect(const char *path, const char *want, const char *what) {
  static char got[8192];
  FILE *f = fopen(path, "rb");
  size_t n = f ? fread(got, 1, sizeof got - 1, f) : 0;
  if (f) fclose(f);
  got[n] = 0;
  if (strcmp(got, want)) { printf("FAIL %s\n--- got\n%s--- want\n%s", what, got, want); fails++; }
}
#define CHECKED(x) do { if (!(x)) { printf("FAIL %s:%d: %s (%d new, %d gone)\n", __FILE__, __LINE__, #x, ad, rm); fails++; } } while (0)
#define A "0\tsite\tA\thttps://x/a\tp\te\t60\n"
#define B "0\tsite\tB\thttps://x/b\tp\te\t60\n"
#define C "1\tsite\tC\thttps://x/c\tp\te\t12\n"
#define D "0\tsite\tD\thttps://x/d\tp\te\t60\n"
#define C_AS_VIDEO "0\tsite\tC\thttps://x/c\tp\te\t12\n"

int main(void) {
  const char *dir = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
  char m[512], t[512], b[512], o[512];
  snprintf(m, sizeof m, "%s/fm-mine.tsv", dir); snprintf(t, sizeof t, "%s/fm-theirs.tsv", dir);
  snprintf(b, sizeof b, "%s/fm-base.tsv", dir); snprintf(o, sizeof o, "%s/fm-out.tsv", dir);
  int ad, rm;

  // first time (no base): both sides' together, theirs first
  remove(b);
  put(m, A B); put(t, B C);
  lv_favs_merge(m, t, b, o, &ad, &rm);
  expect(o, C A B, "union");
  if (ad != 1 || rm != 0) { printf("FAIL union counts %d %d\n", ad, rm); fails++; }

  // removed there: gone here; added here: kept; removed here: not back
  put(b, A B C); put(m, D A C); put(t, A B);
  lv_favs_merge(m, t, b, o, &ad, &rm);
  expect(o, D A, "removals both ways");
  if (ad != 0 || rm != 1) { printf("FAIL removal counts %d %d\n", ad, rm); fails++; }

  // the same page as another kind is another favourite
  remove(b);
  put(m, C); put(t, C_AS_VIDEO);
  lv_favs_merge(m, t, b, o, NULL, NULL);
  expect(o, C_AS_VIDEO C, "kinds apart");

  // nothing there yet (no file): this side as it is
  remove(t); remove(b);
  put(m, A B);
  lv_favs_merge(m, t, b, o, NULL, NULL);
  expect(o, A B, "nothing there");

  // a title longer than it's kept here (cut at 199 bytes, favs.c): theirs is the whole one; one that only begins alike isn't
  {
    static char w[600], cut[600], mine[4096], theirs[4096], want[4096];
    memset(w, 'x', 400);
    snprintf(cut, sizeof cut, "%.199s", w);
    snprintf(mine, sizeof mine, "0\ts\t%s\thttps://x/a\tp\te\t60\n0\ts\tShort\thttps://x/b\tp\te\t60\n", cut);
    snprintf(theirs, sizeof theirs, "0\ts\t%s\thttps://x/a\tp\te\t60\n0\ts\tShort and more\thttps://x/b\tp\te\t60\n", w);
    snprintf(want, sizeof want, "0\ts\t%s\thttps://x/a\tp\te\t60\n0\ts\tShort\thttps://x/b\tp\te\t60\n", w);
    remove(b); put(m, mine); put(t, theirs);
    lv_favs_merge(m, t, b, o, NULL, NULL);
    expect(o, want, "a title cut here");
  }
  // Windows line ends, an empty line, one without a page, one twice, no line end last
  remove(b); put(m, "0\tsite\tA\thttps://x/a\tp\te\t60\r\n\r\n0\tsite\tno page\n" A); put(t, "0\tsite\tB\thttps://x/b\tp\te\t60");
  lv_favs_merge(m, t, b, o, NULL, NULL);
  expect(o, B A, "odd lines");
  // two thousand here and as many there, a line of 5,000 letters among them: every one
  {
    static char big[2][400000];
    size_t n[2] = {0, 0};
    for (int s = 0; s < 2; s++)
      for (int k = 0; k < 2000; k++) n[s] += (size_t)sprintf(big[s] + n[s], "0\tsite\tT%d\thttps://x/%d\tp\t%0*d\t60\n", k, k + s * 1000, s && k == 7 ? 5000 : 3, k);
    remove(b); put(m, big[0]); put(t, big[1]);
    CHECKED(lv_favs_merge(m, t, b, o, &ad, &rm) == 0 && ad == 1000 && rm == 0);
    FILE *f = fopen(o, "rb");
    int lines = 0, longest = 0, at = 0;
    for (int ch; f && (ch = fgetc(f)) != EOF;) { if (ch != '\n') { at++; continue; } lines++; if (at > longest) longest = at; at = 0; }
    if (f) fclose(f);
    CHECKED(lines == 3000 && longest < 5000);
    put(m, big[1]); put(t, big[0]);
    CHECKED(lv_favs_merge(m, t, b, o, &ad, &rm) == 0 && ad == 1000);
  }
  // a list that's there but can't be read isn't an empty one (a folder in its place)
  put(b, A B); put(m, A B); remove(t); mkdir(t, 0777);
  CHECKED(lv_favs_merge(m, t, b, o, &ad, &rm) != 0);
  rmdir(t);

  remove(m); remove(t); remove(b); remove(o);
  if (fails) return 1;
  printf("favmerge: all passed\n");
  return 0;
}
