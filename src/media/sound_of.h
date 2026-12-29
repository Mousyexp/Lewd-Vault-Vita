#pragma once
// Which of a file's sounds is played: the Japanese one, where there are several and one says it is (a "dual audio" file's
// English is often its first). Else the first there's a decoder for. -1: there's none. After FFmpeg's own headers
#include "../core/mediainfo.h"
static int sound_of(const AVFormatContext *f) {
  int first = -1;
  for (unsigned k = 0; k < f->nb_streams; k++) {
    const AVStream *s = f->streams[k];
    if (s->codecpar->codec_type != AVMEDIA_TYPE_AUDIO || !avcodec_find_decoder(s->codecpar->codec_id)) continue;
    const AVDictionaryEntry *t = av_dict_get(s->metadata, "language", NULL, 0);
    if (t && lv_lang_japanese(t->value) && !(s->disposition & AV_DISPOSITION_COMMENT)) return (int)k;
    if (first < 0) first = (int)k;
  }
  return first;
}
