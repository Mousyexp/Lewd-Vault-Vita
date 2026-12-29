// A show's name lettered, for one whose own logo is nowhere to be had: one of a dozen display faces that goes with what
// kind of show it is, its lines set to each other's width as a logo's are, in the colour of its own picture.
#pragma once
#include "image.h"

enum { LV_LETTER_STYLES = 14 };
// Which face each is drawn with (a file of the app's folder "letters/", without its ".ttf")
const char *lv_letter_font(int style);
// The style that goes with it: its genres and tags as they're written ("Fantasy · Elf"), and its name, by which those that go
// equally well are told apart: the same show always has the same
int lv_letter_style(const char *genres, const char *title);
// The name's large part and what stands small under it ("Kuroinu: Kedakaki Seijo wa ..." "X The Animation"): sub is "" for most
void lv_letter_split(const char *title, char *main_, size_t mcap, char *sub, size_t scap);
// Lettered in a picture w x h that's clear elsewhere, at its left and foot. font: the face's file, whole. tint: 0xRRGGBB.
// -1: a letter of it isn't in the face (a name in Japanese), it's too long to be read that large, or there's no memory
int lv_letter(const uint8_t *font, size_t fn, int style, const char *title, unsigned tint, int w, int h, LvPixels *out);
