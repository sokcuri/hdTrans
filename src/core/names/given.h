#pragma once
// Given names of one kanji and a 郎 core (凶一郎, 矢三郎) that the dictionaries lack, and the
// same names written in kana (キョウイチロウ, きょういちろう).
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "core/dict/snapshot.h"

namespace hdTrans::names {

// A 郎 core of a given name: its spellings in kanji, katakana and hiragana and its reading.
struct RoCore {
    std::string_view kanji, katakana, hiragana, kana;
};

// The cores in kanji (一郎, 一朗, 二郎, 次郎, 太郎 ...), katakana with ウ or ー (イチロウ,
// イチロー) and hiragana; a hiragana core only where no verb form ends in it (いちろう, not
// the たろう of 言ったろう). The hiragana or katakana field is empty where no such spelling
// is read.
std::span<const RoCore> RoCores();

// The Korean of the given name kanji + core: the kanji as the name dictionaries read it, first in
// the given names that join it to another core (矢一郎 야이치로: 矢 야), then standing alone as a
// name (呉 쿠레, 雫 시즈쿠) unless the names that start with it read it otherwise (鷹 매 beside
// 鷹野 たかの), then at the head of those names (name_heads.tsv: 塩 しお), then in the prefixes of
// common names (鶴 つる), and only for a kanji the dictionaries leave unread its first on reading
// (kanji_on.tsv: 凶 きょう); then the core. "" when none applies. Names are written without long
// vowels (Preset::FanShort).
std::string RoGivenName(const dict::Snapshot& snap, std::string_view kanji, const RoCore& core);

namespace internal {

// The kana of kanji in a table of builtin/extra (KANJI <TAB> KANA rows, # comments): "" for
// none.
std::string_view HeadReading(char32_t kanji);
std::string_view OnReading(char32_t kanji);
// The kana the names of the name dictionaries give kanji at the head (tail false) or the tail of a
// two-kanji name (name_kana.tsv: 千 ち, 莉 り); "" for none.
std::string_view NameKana(char32_t kanji, bool tail);
// The Korean guessed for a two-kanji name no dictionary reads, from NameKana (千莉 치리); "" when
// either kanji has no reading there (spec LEX-4827). boxed: the run stands alone in a name box, so its last
// kanji may take a reading names start with or its on reading (綺衣 키이; spec LEX-6060).
std::string GuessedName(std::string_view kanji, bool fallback = false, bool boxed = false);

// The Korean of a surname or given name of two or three kanji that the dictionaries have only inside full
// names (name_parts.tsv: 稜平 료헤이), if any. It is a name only where the line or the document shows the person
// (spec LEX-8401).
struct Part {
    std::string_view ko;
    bool surname = false;
    bool one = false;  // in one full name only: weaker than any other name reading
};
std::optional<Part> NamePart(std::string_view kanji);

// The Korean guessed for a given name of two or three kanji after a surname (美瑠香 미루카): the first kanji as names
// start with it, the last as they end in it, one between them as they end in it or start with it; "" when one has
// no such reading (spec LEX-8401).
std::string GuessedGiven(std::string_view kanji);

}  // namespace internal

}  // namespace hdTrans::names
