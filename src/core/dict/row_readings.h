#pragma once
// The readings of dictionary rows, which ruby in the text picks rows by (LAY-74). A row whose key has kanji
// and that has a reading column is filed a second time under ReadingsKey(key, false) with the reading as its
// target and its own id; a row with the flag ruby only under ReadingsKey(key, true), as RubyRow.
#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace hdTrans::dict {

// A base with ruby, its reading in hiragana and what follows it.
struct RubyReading {
    std::string base, reading;
    char32_t next = 0;  // the character after the base; 0 for none
    bool rare = false;  // only rows with the flag ruby have the reading
};

// The rubies of a line that pick rows, by their base; each base stands once in the line.
using RubyReadings = std::map<std::string, RubyReading, std::less<>>;

// The rubies of a line over bases with okurigana, by the base and the first kana after it (止め for 止《や》めた).
using StemReadings = std::map<std::string, std::string, std::less<>>;

// No text holds these keys: they start with control characters, so the lookup of a word never passes them.
std::string ReadingsKey(std::string_view key, bool rubyOnly);

// The target of a row with the flag ruby under its readings key, and its two parts.
std::string RubyRow(std::string_view reading, std::string_view ko);
std::string_view RubyRowReading(std::string_view target);
std::string_view RubyRowKo(std::string_view target);

bool HasKanji(std::string_view s);

// The rows of the kana table; a kana's place in its row is its vowel (a i u e o).
constexpr std::u32string_view kKanaRows[] = {
    U"あいうえお", U"かきくけこ", U"がぎぐげご", U"さしすせそ", U"ざじずぜぞ", U"たちつてと", U"だ　　でど", U"なにぬねの",
    U"はひふへほ", U"ばびぶべぼ", U"ぱぴぷぺぽ", U"まみむめも", U"や　ゆ　よ", U"らりるれろ", U"わ　　　を",
};
constexpr int kNoKanaRow = -1;
enum KanaVowel { kA, kI, kU, kE, kO };

struct KanaPlace {
    int row = kNoKanaRow;
    int vowel = 0;
};

KanaPlace PlaceOf(char32_t c);

// Whether rest, the okurigana of a dictionary form, can be written as kana that start with c: the same
// kana, another of its row (る れ), or the sound a verb or an adjective takes there (く い, む ん, い く).
bool Conjugates(std::u32string_view rest, char32_t c);

// Whether the reading column row, of a noun (several with / between them), is read as read: the same kana but for
// づ ず, ぢ じ, katakana and the っ inside a word (がっ がく).
bool SameReading(std::string_view row, std::string_view read);

// SameReading with no change of sound but づ ず and ぢ じ.
bool ExactReading(std::string_view row, std::string_view read);

// Whether the reading column row, of a verb or an adjective in い, has a dictionary form whose stem is read (やめる for やめ).
bool StemOf(std::string_view row, std::string_view read);

// reading with its first kana voiceless (ばなし はなし).
std::string Voiceless(std::string_view reading);

// Whether the reading column row, the dictionary form of a verb or an adjective, is read as read before next:
// くだ before し is the stem of くだす, not of くだる.
bool SameStem(std::string_view row, std::string_view read, char32_t next);

}  // namespace hdTrans::dict
