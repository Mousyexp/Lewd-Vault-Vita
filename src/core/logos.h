// A show's or a comic's name as it writes it itself: its logo, a picture that's clear round its letters. Where one's to be
// had: a list of those looked at one by one (from the shows' own websites), and what the pages that have one say. No network
// here: what to ask, and what the answer says.
#pragma once
#include <stddef.h>

// The logo of one of AniList's, by its number there (a show's or a comic's): its address in `out`. *foreign: it's in
// Japanese letters, so its name has to stand beside it. 0: none on the list
int lv_logo_known(int id, char *out, size_t cap, int *foreign);
// Whether a page is one that names a logo: a comic's own on Manta or Tappytoon, or a show's website of the kind AnimeFesta makes
int lv_logo_page(const char *url);
// Put after such a page's address, it's the page that's meant to be asked for its logo
#define LV_LOGO_OF "#logo"
// What it names. 0: nothing
int lv_logo_of(const char *html, const char *page, char *out, size_t cap);
