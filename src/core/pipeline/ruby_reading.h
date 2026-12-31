#pragma once
// Ruby that writes the reading of its base, told from ruby that glosses it (LAY-70).
#include <string>
#include <string_view>

namespace hdTrans::pipeline {

// What the kana over a base may name.
enum class RubyName {
    None,
    Being,  // an animal, a spirit or a god, by the usual reading of its word (狐《きつね》, not 狐《こん》)
    Kana,   // a person, by the kana alone
    Listed  // a person: a name of the base sounds so
};

// What DropRubyReadings asks of the dictionary.
struct RubyWords {
    // Whether base, one kanji, and the kana after it are a verb or an adjective of the base that inflects in
    // them (囚|われて, 挿|れて).
    bool (*inflects)(const void* context, std::string_view base, std::string_view kana);
    // Whether the dictionary has a verb or an adjective of base that reading, which the table of readings lacks, and
    // the kana after it spell (弄|まさぐ|る).
    bool (*spells)(const void* context, std::string_view base, std::string_view reading, std::string_view after);
    // Whether base is a word of the dictionary and neither a person nor a place.
    bool (*common)(const void* context, std::string_view base);
    // Whether the dictionary has the word that reading and the kana after it spell and none of base with them (翔|と|ぶ): the
    // ruby alone says what the word means.
    bool (*kanaAlone)(const void* context, std::string_view base, std::string_view reading, std::string_view after);
    // Whether the text without the ruby reads base, before after, as reading does: the dictionary has one sense
    // of it or a row with that reading, which the lookup then takes (LAY-74).
    bool (*settles)(void* context, std::string_view base, std::string_view reading, std::string_view after);
    // Whether base ends a word or a name of the dictionary that the kanji at the end of before start, so that its ruby reads a
    // part of that word (花|壇|だん).
    bool (*ends)(const void* context, std::string_view before, std::string_view base);
    RubyName (*person)(const void* context, std::string_view base, std::string_view kana);
    // Whether the kanji are a person's name.
    bool (*named)(const void* context, std::string_view kanji);
    // Whether base, read as reading between before and after, is a person's name there: before an honorific (空|くん) or after a
    // surname (田中|誠).
    bool (*called)(const void* context, std::string_view before, std::string_view base, std::string_view reading, std::string_view after);
    // Whether base stands more than once in the line.
    bool (*repeats)(void* context, std::string_view base);
    // Makes the lookup read base as the name reading spells.
    void (*name)(void* context, std::string_view base, std::string_view reading);
    void* context;
};

// line with the script markup of each ruby that is the reading of its base, or marks of emphasis
// alone, replaced by the base: {rb}base{/rb}{rt}reading{/rt}, <R reading>base</R> and
// [reading]base, whose base is one kanji and whose reading is hiragana ([つまづ]躓いた). Ruby that is a gloss
// ({rb}現実{/rb}{rt}ここ{/rt}, [コレ]銃) stays, and so does [reading] at the start of the line where the reading is a word
// without okurigana, which may be a speaker label ([さくら]桜が), or after kanji or katakana without inflecting
// kana after the base (番号[に]二階). An HTML <ruby> element of several bases, with attributes, in capitals or with
// end tags left out is written <ruby>base<rt>reading</rt></ruby>, the form StripRuby reads. Marks of emphasis
// 《﹅﹅》 after a kanji or kana are dropped, and so is the hiragana reading in parentheses of a common word
// (漢字(かんじ)); after a person or a place the names read it.
// Ruby whose reading the dictionary cannot follow stays (RubyWords::settles), and so does the markup with both texts over a
// word the dictionary knows by its kana alone (RubyWords::kanaAlone). The base of a person's name is
// read as the ruby before an honorific, after a surname and as a speaker label in parentheses
// (RubyWords::name); alone on the line it is written 《》, the form the names read there.
std::string DropRubyReadings(std::string_view line, const RubyWords& words);

// Whether line holds a character that opens a ruby in any of its forms.
bool HasRubyMarkup(std::string_view line);

namespace internal {

bool OnlySpaces(std::string_view s);

// The run of hiragana s starts with.
std::string_view HiraganaStart(std::string_view s);

// Whether after goes on from reading as the okurigana of a kun reading of base, one kanji (笑|わら|う).
bool OkuriganaOf(std::string_view base, std::string_view reading, std::string_view after);

// What the kana that after starts with may be to base read as reading: okurigana of a verb (離|はな|さん, 仕舞|しま|った) or of an
// adjective in しい (美|うつく|しさ), of another adjective (高|たか|さ), or する or じる after an on reading (愛|あい|した, 成功|せいこう|した).
enum class Okurigana { None, Verb, Adjective, Suru };
Okurigana OkuriganaAfter(std::string_view base, std::string_view reading, std::string_view after);

// Whether the kana after kanji that start with next can be the okurigana of one of its kun readings, or
// word_readings.tsv lists its stems.
bool HasReadingBefore(std::string_view kanji, char32_t next);

// Whether reading, in hiragana, can be the reading of base in a line that goes on with after: each kanji
// takes one of its readings (kanji_readings.tsv) with the sound changes inside a word (がっこう, はなぢ) or
// a stem of one whose okurigana after starts with (躓|つまづ|いた), a word of word_readings.tsv its
// own, and kana of the base themselves. False for a base without kanji.
bool ReadingOf(std::string_view base, std::string_view reading, std::string_view after);

// Whether reading is a kun reading of base, one kanji, as the table writes it (鎧|よろい, not 車|しゃ or 話|ばなし).
bool KunReadingOf(std::string_view base, std::string_view reading);

// ReadingOf for a base of two kanji or more, each read by an on reading (いっぽん, せいぶつ; not なまもの).
bool OnReadingOf(std::string_view base, std::string_view reading);

}  // namespace internal

}  // namespace hdTrans::pipeline
