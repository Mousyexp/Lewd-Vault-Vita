#pragma once
#include <string.h>
#include <ctype.h>
// (sexual content involving minors, in Chinese and Japanese: never shown, as NEVER and card_minors in Latin letters. Some of
//  them are words for school pupils: these sites tag loosely)
static int lv_wide_minors(const char *s) {
  static const char *const W[] = {"蘿莉", "萝莉", "羅莉", "罗莉", "正太", "幼女", "幼童", "幼稚", "幼い", "幼兒", "幼児", "小學", "小学", "中學生", "中学生", "高中生", "高校生", "初中", "国中生", "國中生",
                                  "女高", "校生", "未成年", "小孩", "兒童", "儿童", "児童", "孩子", "子供", "こども", "コドモ", "ロリ", "ろり", "ﾛﾘ", "ロ〇", "ロ○", "ロ◯", "ロ●", "로리", "쇼타", "ショタ", "しょた", "少女", "少年", "學生", "学生", "生徒",
                                  "學園", "学園", "学园", "學院", "学院", "校園", "校园", "女学", "女學", "雌小鬼", "メスガキ", "雌ガキ", "めすがき", "JK", "ＪＫ", "JC", "ＪＣ", "JS", "ＪＳ", "水手服", "セーラー服",
                                  "体操服", "體操服", "死庫水", "スク水", "師生"};
  for (size_t k = 0; s && k < sizeof W / sizeof *W; k++)
    for (const char *p = strstr(s, W[k]); p; p = strstr(p + 1, W[k])) {
      if ((unsigned char)*p >= 0x80) return 1;
      const char *e = p + strlen(W[k]); // (Latin letters: a word of their own)
      if ((p == s || !isalpha((unsigned char)p[-1])) && !isalpha((unsigned char)*e)) return 1;
    }
  return 0;
}
