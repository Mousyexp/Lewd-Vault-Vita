// The memory small pictures are cut from (src/media/pieces.h): no two of them ever share a page, and all of it comes back
#include "../src/media/pieces.h"
#include <stdio.h>
#include <stdlib.h>
static int bad;
#define OK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); bad++; } } while (0)
int main(void) {
  static Pieces p;
  pieces_start(&p, 2u << 20);
  OK(p.pages == 512 && pieces_of(1) == 1 && pieces_of(4096) == 1 && pieces_of(4097) == 2);
  OK(pieces_take(&p, 0) < 0 && pieces_take(&p, 255 * 4096) < 0);
  const int a = pieces_take(&p, 28 * 32 * 4), b = pieces_take(&p, 70 * 72 * 4), c = pieces_take(&p, 448 * 118 * 4);
  OK(a == 0 && b == 1 && c == 6 && p.held == 1 + 5 + 52);
  pieces_let(&p, b); OK(p.held == 53);
  OK(pieces_take(&p, 6 * 4096) == 58); // (too long for the gap)
  OK(pieces_take(&p, 5 * 4096) == 1);  // (just right for it)
  pieces_let(&p, 3); OK(p.held == 1 + 5 + 52 + 6); // (the middle of one: nobody's)
  // any order of taking and letting go
  static int at[600], len[600]; static unsigned char whose[PIECES_MOST];
  int n = 0; unsigned r = 7;
  pieces_start(&p, 1u << 20);
  for (int go = 0; go < 200000; go++) {
    r = r * 1664525u + 1013904223u;
    if ((r >> 28) < 9 && n < 600) {
      const int want = 1 + (int)((r >> 8) % (go % 3 ? 7 : 60)), k = pieces_take(&p, (size_t)want * 4096);
      if (k < 0) { // (then there's truly no gap as long as that)
        int run = 0, most = 0;
        for (int j = 0; j < p.pages; j++) { run = whose[j] ? 0 : run + 1; if (run > most) most = run; }
        if (most >= want) { OK(!"a gap was there"); break; }
        continue;
      }
      OK(k + want <= p.pages);
      for (int j = k; j < k + want; j++) { if (whose[j]) { OK(!"shared"); return 1; } whose[j] = 1; }
      at[n] = k; len[n++] = want;
    } else if (n) {
      const int k = (int)((r >> 8) % (unsigned)n);
      memset(whose + at[k], 0, (size_t)len[k]);
      pieces_let(&p, at[k]);
      at[k] = at[--n]; len[k] = len[n];
    }
  }
  while (n) pieces_let(&p, at[--n]);
  OK(p.held == 0 && pieces_take(&p, 200 * 4096) == 0);
  if (!bad) printf("pieces: ok\n");
  return bad != 0;
}
