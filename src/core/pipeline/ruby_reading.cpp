#include "core/pipeline/ruby_reading.h"

#include <algorithm>
#include <map>
#include <set>
#include <unordered_map>
#include <vector>

#include "core/dict/builtin.h"
#include "core/dict/row_readings.h"
#include "core/pipeline/pattern.h"
#include "core/pipeline/runes.h"
#include "core/text/utf8.h"

namespace hdTrans::pipeline {

namespace internal {

namespace {

using Kana = std::u32string;
using dict::Conjugates;
using dict::KanaPlace;
using dict::PlaceOf;

// Hiragana for katakana, with づ and ぢ written ず and じ.
char32_t Plain(char32_t c) {
    if (c >= U'ァ' && c <= U'ヶ') c -= 0x60;
    if (c == U'づ') return U'ず';
    if (c == U'ぢ') return U'じ';
    return c;
}

bool IsPlainKana(char32_t c) { return (c >= U'ぁ' && c <= U'ゖ') || c == U'ー'; }

Kana PlainKana(std::string_view s) {
    Kana out;
    for (size_t p = 0; p < s.size();) {
        const text::Rune r = At(s, p);
        p += r.size;
        out.push_back(Plain(r.cp));
    }
    return out;
}

std::vector<char32_t> Runes(std::string_view s) {
    std::vector<char32_t> out;
    for (size_t p = 0; p < s.size();) {
        const text::Rune r = At(s, p);
        p += r.size;
        out.push_back(r.cp);
    }
    return out;
}

// c, a kana of a row, with another vowel.
char32_t WithVowel(char32_t c, dict::KanaVowel v) {
    const KanaPlace p = PlaceOf(c);
    return p.row == dict::kNoKanaRow ? c : dict::kKanaRows[p.row][static_cast<size_t>(v)];
}

struct KanjiReading {
    Kana kana;
    bool on = false;
};

using ReadingTable = std::unordered_map<char32_t, std::vector<KanjiReading>>;
using WordTable = std::map<std::u32string, std::vector<Kana>>;

// Calls row(key, readings) for each line of the builtin table name, KEY <TAB> readings with
// spaces between them.
template <class Row>
void EachRow(std::string_view name, Row row) {
    const std::string text = dict::ExtraBuiltinText(name);
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string_view line = std::string_view(text).substr(at, end - at);
        at = end + 1;
        const size_t tab = line.find('\t');
        if (line.empty() || line.starts_with("#") || tab == std::string_view::npos) continue;
        std::vector<std::string_view> readings;
        for (std::string_view rest = line.substr(tab + 1); !rest.empty();) {
            const size_t space = rest.find(' ');
            readings.push_back(rest.substr(0, space));
            rest = space == std::string_view::npos ? std::string_view() : rest.substr(space + 1);
        }
        row(line.substr(0, tab), readings);
    }
}

const std::vector<KanjiReading>* ReadingsOf(char32_t kanji) {
    static const ReadingTable table = [] {
        ReadingTable out;
        EachRow("kanji_readings.tsv", [&](std::string_view key, const std::vector<std::string_view>& readings) {
            std::vector<KanjiReading>& row = out[text::DecodeRune(key).cp];
            for (const std::string_view r : readings) row.push_back({PlainKana(r), text::DecodeRune(r).cp >= U'ァ'});
        });
        return out;
    }();
    const auto it = table.find(kanji);
    return it == table.end() ? nullptr : &it->second;
}

const WordTable& Words() {
    static const WordTable table = [] {
        WordTable out;
        EachRow("word_readings.tsv", [&](std::string_view key, const std::vector<std::string_view>& readings) {
            const std::vector<char32_t> runes = Runes(key);
            std::vector<Kana>& row = out[std::u32string(runes.begin(), runes.end())];
            for (const std::string_view r : readings) row.push_back(PlainKana(r));
        });
        return out;
    }();
    return table;
}

// The length of the longest key of word_readings.tsv.
size_t LongestWord() {
    static const size_t longest = [] {
        size_t n = 0;
        for (const auto& [word, readings] : Words()) n = std::max(n, word.size());
        return n;
    }();
    return longest;
}

// The forms of r before another kanji of its word: r, its assimilated end (がく がっ, ひき ひっ), and of a
// kun reading the stem and the ren'yōkei (きる きり, たかい たか) and the old a of an e (さけ さか).
void FormsInside(const KanjiReading& r, std::set<Kana>& out) {
    const Kana& k = r.kana;
    out.insert(k);
    if (k.size() < 2) {
        if (!r.on && PlaceOf(k.back()).vowel == dict::kE) out.insert(Kana{WithVowel(k.back(), dict::kA)});
        return;
    }
    const Kana stem = k.substr(0, k.size() - 1);
    const KanaPlace end = PlaceOf(k.back());
    if (r.on) {
        if (In(k.back(), U"つくちきう")) out.insert(stem + U'っ');
        return;
    }
    if (end.row == dict::kNoKanaRow) return;
    if (end.vowel == dict::kI || end.vowel == dict::kU) out.insert(stem + U'っ');
    if (end.vowel == dict::kU) {
        out.insert(stem);
        out.insert(stem + WithVowel(k.back(), dict::kI));
    }
    if (k.back() == U'い') out.insert(stem);
    if (end.vowel == dict::kE) out.insert(stem + WithVowel(k.back(), dict::kA));
}

// The forms of r at the end of its word, before the kana next (0 for none): r, its ren'yōkei as a
// noun (はなす はなし, きる き), after another kanji the stem of an adjective (わりやす), and the stem whose
// okurigana next starts.
void FormsBefore(const KanjiReading& r, char32_t next, bool first, std::set<Kana>& out) {
    const Kana& k = r.kana;
    out.insert(k);
    if (r.on) {
        if (k.size() > 1 && In(k.back(), U"つくちき") && next != 0 && In(next, U"かきくけこさしすせそたちつてとぱぴぷぺぽ")) {
            out.insert(k.substr(0, k.size() - 1) + U'っ');
        }
        return;
    }
    if (k.size() > 1 && PlaceOf(k.back()).row != dict::kNoKanaRow && PlaceOf(k.back()).vowel == dict::kU) {
        out.insert(k.substr(0, k.size() - 1) + WithVowel(k.back(), dict::kI));
        const int before = PlaceOf(k[k.size() - 2]).vowel;
        if (k.back() == U'る' && (before == dict::kI || before == dict::kE)) out.insert(k.substr(0, k.size() - 1));
    }
    if (!first && k.size() > 2 && k.back() == U'い') out.insert(k.substr(0, k.size() - 1));
    if (next == 0) return;
    for (size_t n = 1; n < k.size(); n++) {
        if (Conjugates(k.substr(n), next)) out.insert(k.substr(0, n));
    }
}

// Whether reading goes on with form at p, its first kana voiced (はな ばな, ほん ぽん) or, after ん, in
// the な row (おう のう) as inside a word.
bool FormAt(const Kana& reading, size_t p, const Kana& form) {
    if (form.empty() || reading.size() - p < form.size()) return false;
    if (reading.compare(p + 1, form.size() - 1, form, 1, form.size() - 1) != 0) return false;
    const char32_t is = reading[p], from = form.front();
    if (is == from || (from == U'ち' && is == U'じ') || (from == U'つ' && is == U'ず')) return true;
    const KanaPlace a = PlaceOf(from), b = PlaceOf(is);
    if (a.row == dict::kNoKanaRow || b.row == dict::kNoKanaRow || a.vowel != b.vowel) return false;
    if (a.row == 0) return b.row == 7 && p > 0 && reading[p - 1] == U'ん';
    const bool voiceless = a.row == 1 || a.row == 3 || a.row == 5 || a.row == 8;
    return voiceless && (b.row == a.row + 1 || (a.row == 8 && b.row == 10));
}

bool IsBaseKana(char32_t c) { return IsPlainKana(Plain(c)); }

struct Alignment {
    const std::vector<char32_t>& base;
    const Kana& reading;
    char32_t after;                                // the character after the base, plain; 0 for none
    bool onOnly = false;                           // by on readings alone
    std::set<std::pair<size_t, size_t>> failed{};  // places from which no alignment reaches the end

    // The base from i on is read as the reading from p on.
    bool From(size_t i, size_t p) {
        if (i == base.size()) return p == reading.size();
        if (p >= reading.size() || failed.count({i, p}) != 0) return false;
        if (Step(i, p)) return true;
        failed.insert({i, p});
        return false;
    }

    bool Step(size_t i, size_t p) {
        for (size_t n = onOnly ? 0 : std::min(base.size() - i, LongestWord()); n > 0; n--) {
            const auto word = Words().find(std::u32string(base.begin() + static_cast<std::ptrdiff_t>(i),
                                                          base.begin() + static_cast<std::ptrdiff_t>(i + n)));
            if (word == Words().end()) continue;
            for (const Kana& k : word->second) {
                if (FormAt(reading, p, k) && From(i + n, p + k.size())) return true;
            }
        }
        const char32_t c = i > 0 && base[i] == U'々' ? base[i - 1] : base[i];
        if (const std::vector<KanjiReading>* readings = ReadingsOf(c)) {
            const char32_t next = i + 1 < base.size() ? base[i + 1] : after;
            std::set<Kana> forms;
            for (const KanjiReading& r : *readings) {
                if (onOnly && !r.on) continue;
                FormsBefore(r, IsBaseKana(next) ? Plain(next) : 0, i == 0, forms);
                if (next != 0 && (i + 1 < base.size() || !IsBaseKana(next))) FormsInside(r, forms);
            }
            for (const Kana& f : forms) {
                if (FormAt(reading, p, f) && From(i + 1, p + f.size())) return true;
            }
            return false;
        }
        if (i > 0 && In(c, U"ヶヵケ")) return In(reading[p], U"がかけ") && From(i + 1, p + 1);
        return IsBaseKana(c) && reading[p] == Plain(c) && From(i + 1, p + 1);
    }
};

// Whether all of s, not empty, is marks of emphasis.
bool EmphasisMarks(std::string_view s) {
    size_t p = 0;
    while (OneOf(s, p, U"・･﹅﹆•●")) {
    }
    return p > 0 && p == s.size();
}

// The bytes read for the end of a tag or of its text.
constexpr size_t kLongest = 512;

// The text of s from p up to close, p moved past close; false without close near.
bool Until(std::string_view s, size_t& p, std::string_view close, std::string_view& out) {
    const size_t near = s.substr(p, kLongest).find(close);
    const size_t at = near == std::string_view::npos ? near : p + near;
    if (at == std::string_view::npos) return false;
    out = s.substr(p, at - p);
    p = at + close.size();
    return true;
}

// Script markup of a ruby at pos of a line: its base and reading; end is where the text after the base goes on.
struct RubyTag {
    std::string_view base, reading;
    size_t end = 0;
};

// {rb}base{/rb}{rt}reading{/rt} or <R reading>base</R> at p.
bool TagAt(std::string_view s, size_t p, RubyTag& t) {
    if (Lit(s, p, "{rb}")) {
        if (!Until(s, p, "{/rb}", t.base) || !Lit(s, p, "{rt}") || !Until(s, p, "{/rt}", t.reading)) return false;
    } else if (Lit(s, p, "<R ")) {
        if (!Until(s, p, ">", t.reading) || !Until(s, p, "</R>", t.base)) return false;
    } else {
        return false;
    }
    t.end = p;
    const auto plain = [](std::string_view x) { return !x.empty() && x.find_first_of("{}<>") == std::string_view::npos; };
    return plain(t.base) && plain(t.reading);
}

// [reading]base at p, hiragana over one kanji.
bool BracketAt(std::string_view s, size_t p, RubyTag& t) {
    if (!Lit(s, p, "[") || !Until(s, p, "]", t.reading) || t.reading.empty()) return false;
    for (size_t k = 0; k < t.reading.size();) {
        if (!Take(t.reading, k, [](char32_t c) { return IsPlainKana(c); })) return false;
    }
    const size_t from = p;
    if (!Take(s, p, [](char32_t c) { return IsKanjiClass(c); })) return false;
    t.base = s.substr(from, p - from);
    t.end = p;
    return true;
}

}  // namespace

bool OnlySpaces(std::string_view s) {
    size_t p = 0;
    while (Take(s, p, [](char32_t c) { return c == U' ' || c == U'　'; })) {
    }
    return p == s.size();
}

std::string_view HiraganaStart(std::string_view s) {
    size_t p = 0;
    while (Take(s, p, IsHiraganaClass)) {
    }
    return s.substr(0, p);
}

namespace {

// The run of kanji s ends with.
std::string_view KanjiEnd(std::string_view s) {
    return s.substr(RunStartBefore(s, s.size(), IsKanjiClass));
}

// Whether the tag name of the HTML tag at p of s, in any case, is name; p moves past the tag.
bool HtmlTag(std::string_view s, size_t& p, std::string_view name) {
    if (s.size() - p < name.size() + 2 || s[p] != '<') return false;
    size_t q = p + 1;
    for (const char c : name) {
        const char is = s[q++];
        if ((is >= 'A' && is <= 'Z' ? static_cast<char>(is - 'A' + 'a') : is) != c) return false;
    }
    if (s[q] != '>' && s[q] != ' ') return false;
    const size_t close = s.substr(0, q + kLongest).find_first_of("<>", q);
    if (close == std::string_view::npos || s[close] != '>') return false;
    p = close + 1;
    return true;
}

// An HTML <ruby> element at pos, written <ruby>base<rt>reading</rt></ruby>; "" when it holds other tags,
// no base or no reading. end is where it ends.
std::string HtmlRubyAt(std::string_view s, size_t pos, size_t& end) {
    size_t p = pos;
    if (!HtmlTag(s, p, "ruby")) return {};
    s = s.substr(0, p + 4 * kLongest);
    std::string base, reading;
    std::string aside;  // the text of rp
    std::string* into = &base;
    while (p < s.size()) {
        if (HtmlTag(s, p, "/ruby")) {
            end = p;
            if (base.empty() || reading.empty()) return {};
            return Cat({"<ruby>", base, "<rt>", reading, "</rt></ruby>"});
        }
        if (HtmlTag(s, p, "rt")) {
            into = &reading;
        } else if (HtmlTag(s, p, "rp")) {
            into = &aside;
        } else if (HtmlTag(s, p, "rb") || HtmlTag(s, p, "/rb") || HtmlTag(s, p, "/rt") || HtmlTag(s, p, "/rp")) {
            into = &base;
        } else if (s[p] == '<') {
            return {};
        } else {
            const size_t next = s.find('<', p);
            if (next == std::string_view::npos) return {};
            into->append(s.substr(p, next - p));
            p = next;
        }
    }
    return {};
}

}  // namespace

bool HasReadingBefore(std::string_view kanji, char32_t next) {
    const auto stems = [&](const Kana& k) {
        for (size_t n = 1; n < k.size(); n++) {
            if (Conjugates(k.substr(n), Plain(next))) return true;
        }
        return false;
    };
    const char32_t c = text::DecodeRune(kanji).cp;
    if (Words().count(std::u32string(1, c)) != 0) return true;
    const std::vector<KanjiReading>* readings = ReadingsOf(c);
    return readings != nullptr &&
           std::any_of(readings->begin(), readings->end(), [&](const KanjiReading& r) { return !r.on && stems(r.kana); });
}

bool OkuriganaOf(std::string_view base, std::string_view reading, std::string_view after) {
    if (text::RuneCount(base) != 1 || after.empty()) return false;
    const Kana mine = PlainKana(reading);
    const char32_t next = Plain(text::DecodeRune(after).cp);
    const std::vector<KanjiReading>* readings = ReadingsOf(text::DecodeRune(base).cp);
    return readings != nullptr && std::any_of(readings->begin(), readings->end(), [&](const KanjiReading& r) {
        return !r.on && r.kana.size() > mine.size() && r.kana.starts_with(mine) && Conjugates(r.kana.substr(mine.size()), next);
    });
}

Okurigana OkuriganaAfter(std::string_view base, std::string_view reading, std::string_view after) {
    std::vector<char32_t> kanji = Runes(base);
    if (kanji.empty() || after.empty()) return Okurigana::None;
    const char32_t last = kanji.back(), next = Plain(text::DecodeRune(after).cp);
    const std::vector<KanjiReading>* readings = ReadingsOf(last);
    if (readings == nullptr) return Okurigana::None;
    kanji.pop_back();
    const Kana mine = PlainKana(reading);
    // Whether mine is stem after what the kanji before the last read (戸惑|とまど|う, 気付|きづ|く).
    const auto ends = [&](const Kana& stem) {
        if (kanji.empty()) return mine == stem;
        if (mine.size() <= stem.size() || !FormAt(mine, mine.size() - stem.size(), stem)) return false;
        const Kana start = mine.substr(0, mine.size() - stem.size());
        return Alignment{kanji, start, last}.From(0, 0);
    };
    const bool suru = In(next, U"しすせさじずぜ");
    Okurigana found = suru && OnReadingOf(base, reading) ? Okurigana::Suru : Okurigana::None;
    for (const KanjiReading& r : *readings) {
        if (r.on) {
            if (suru && kanji.empty() && r.kana == mine) found = Okurigana::Suru;
            continue;
        }
        for (size_t n = 1; n < r.kana.size(); n++) {
            const Kana rest = r.kana.substr(n);
            if (!Conjugates(rest, next) || !ends(r.kana.substr(0, n))) continue;
            if (rest != U"い") return Okurigana::Verb;
            found = Okurigana::Adjective;
        }
    }
    return found;
}

bool ReadingOf(std::string_view base, std::string_view reading, std::string_view after) {
    for (size_t p = 0; p < reading.size();) {
        if (OneOf(reading, p, U"ー・ 　") || Take(reading, p, IsHiraganaClass)) continue;
        return false;
    }
    Kana kana;
    for (const char32_t c : PlainKana(reading)) {
        if (c == U' ' || c == U'　' || c == U'・') continue;
        kana.push_back(c);
    }
    const std::vector<char32_t> runes = Runes(base);
    bool read = false;
    for (const char32_t c : runes) read = read || !IsBaseKana(c);
    if (!read || kana.empty()) return false;
    Alignment a{runes, kana, after.empty() ? U'\0' : text::DecodeRune(after).cp};
    return a.From(0, 0);
}

bool KunReadingOf(std::string_view base, std::string_view reading) {
    if (text::RuneCount(base) != 1) return false;
    const std::vector<KanjiReading>* readings = ReadingsOf(text::DecodeRune(base).cp);
    const Kana kana = PlainKana(reading);
    return readings != nullptr && std::any_of(readings->begin(), readings->end(), [&](const KanjiReading& r) { return !r.on && r.kana == kana; });
}

bool OnReadingOf(std::string_view base, std::string_view reading) {
    const std::vector<char32_t> runes = Runes(base);
    const Kana kana = PlainKana(reading);
    if (runes.size() < 2 || kana.empty() || std::any_of(runes.begin(), runes.end(), IsBaseKana)) return false;
    Alignment a{runes, kana, U'\0', true};
    return a.From(0, 0);
}

}  // namespace internal

bool HasRubyMarkup(std::string_view line) {
    // 《 is E3 80 8A and （ is EF BC 88; ｜ opens a base before one of them.
    for (std::size_t p = 0; p < line.size(); p++) {
        switch (static_cast<unsigned char>(line[p])) {
            case '{': case '<': case '[': case '(': case '|': return true;
            case 0x8A:
                if (p >= 2 && line.substr(p - 2, 3) == "《") return true;
                break;
            case 0x88:
                if (p >= 2 && line.substr(p - 2, 3) == "（") return true;
                break;
            default: break;
        }
    }
    return false;
}

std::string DropRubyReadings(std::string_view line, const RubyWords& words) {
    using namespace internal;
    if (!HasRubyMarkup(line)) return std::string(line);
    // One kanji whose okurigana inflect it is read by the hiragana over it where the table has no reading
    // that takes them (挿《い》れて) or the dictionary has it; where it has one, other hiragana are a gloss (穿《つらぬ》いた).
    const auto readsStem = [&](const RubyTag& t, std::string_view after) {
        const std::string_view kana = HiraganaStart(after);
        if (kana.empty() || text::RuneCount(t.base) != 1 || !IsKanjiClass(text::DecodeRune(t.base).cp)) return false;
        if (HiraganaStart(t.reading).size() != t.reading.size()) return false;
        return (!HasReadingBefore(t.base, text::DecodeRune(kana).cp) && words.inflects(words.context, t.base, kana)) ||
               words.spells(words.context, t.base, t.reading, after);
    };
    // Whether base, the text of out before it, is a person's name here. The lookup then reads it by its ruby, so a base that
    // stands twice in the line is no name.
    const auto name = [&](std::string_view before, std::string_view base, std::string_view reading, std::string_view after) {
        if (HiraganaStart(reading).size() != reading.size() || !words.called(words.context, before, base, reading, after) ||
            words.repeats(words.context, base)) return false;
        words.name(words.context, base, reading);
        return true;
    };
    // The 《》 form of a ruby alone on its line over a person's name.
    const auto alone = [&](std::string_view before, const RubyTag& t, std::string_view after) -> std::string {
        if (!OnlySpaces(before) || !OnlySpaces(after) || words.person(words.context, t.base, t.reading) == RubyName::None) return {};
        return Cat({"｜", t.base, "《", t.reading, "》"});
    };
    // Whether the hiragana kana read a surname, a full name or a part of one, kanji that are no word of the dictionary (佐伯,
    // 佐伯健吾 by さえき, けんご or さえきけんご).
    const auto readsName = [&](std::string_view base, std::string_view kana) {
        // One kanji may be a word or a name (光, 実): its ruby stays beside it.
        if (KanjiEnd(base) != base || text::RuneCount(base) < 2 || HiraganaStart(kana).size() != kana.size() ||
            words.common(words.context, base)) {
            return false;
        }
        const auto names = [&](std::string_view part, std::string_view by) { return words.person(words.context, part, by) != RubyName::None; };
        if (words.named(words.context, base) && names(base, kana)) return true;
        const auto next = [](std::string_view s, std::size_t at) { return at + text::DecodeRune(s.substr(at)).size; };
        for (std::size_t cut = next(base, 0); cut < base.size(); cut = next(base, cut)) {
            const std::string_view family = base.substr(0, cut), given = base.substr(cut);
            if (!words.named(words.context, family)) continue;
            const auto readsGiven = [&](std::string_view part) { return names(given, part) || ReadingOf(given, part, {}); };
            // One kanji after a surname is a name only by its reading (佐藤家《うち》 is no name).
            if (names(family, kana)) return true;
            if (text::RuneCount(given) > 1 ? readsGiven(kana) : names(given, kana)) return true;
            for (std::size_t k = next(kana, 0); k < kana.size(); k = next(kana, k)) {
                if (names(family, kana.substr(0, k)) && readsGiven(kana.substr(k))) return true;
            }
        }
        return false;
    };
    // The 《》 form of a ruby over such a name, which the names read by it once (｜佐伯健吾《さえき》).
    const auto asName = [&](const RubyTag& t) {
        return readsName(t.base, t.reading) ? Cat({"｜", t.base, "《", t.reading, "》"}) : std::string();
    };
    std::string out;
    bool japanese = false;  // the character before is kanji or kana
    for (size_t p = 0; p < line.size();) {
        const std::string_view rest = line.substr(p);
        RubyTag t;
        if ((rest.starts_with("{rb}") || rest.starts_with("<R ")) && TagAt(line, p, t)) {
            const std::string_view after = line.substr(t.end);
            const bool reading = ReadingOf(t.base, t.reading, after) || readsStem(t, after);
            std::string lone = reading ? alone(out, t, after) : std::string();
            const bool drop = EmphasisMarks(t.reading) || (KanjiEnd(t.base) == t.base && name(out, t.base, t.reading, after)) ||
                              (reading && (words.ends(words.context, out, t.base) || (!words.kanaAlone(words.context, t.base, t.reading, after) &&
                                                                words.settles(words.context, t.base, t.reading, after))));
            // A name is read by its ruby even where the reading is one of its kanji (佐伯愛《さえきめぐみ》).
            if (lone.empty() && !EmphasisMarks(t.reading) && (!drop || text::RuneCount(t.base) > 2)) lone = asName(t);
            out.append(!lone.empty() ? std::string_view(lone) : drop ? t.base : line.substr(p, t.end - p));
            p = t.end;
            japanese = drop;
            continue;
        }
        if (rest.front() == '[' && BracketAt(line, p, t)) {
            const std::string_view after = line.substr(t.end);
            const bool label = OnlySpaces(out) && ReadingOf(t.base, t.reading, {});
            if (!label && (ReadingOf(t.base, t.reading, after) || readsStem(t, after))) {
                // After kanji or katakana a word in brackets is a value (番号[に]二階, 属性[みず]水) unless the kana after the
                // kanji inflect it.
                const std::string_view kana = HiraganaStart(after);
                const bool inflected = !kana.empty() && (!ReadingOf(t.base, t.reading, {}) || words.inflects(words.context, t.base, kana));
                const char32_t before = out.empty() ? U'\0' : LastRune(out).cp;
                const bool value = !inflected && (IsKanjiClass(before) || (before >= U'ァ' && before <= U'ー'));
                if (name(out, t.base, t.reading, after) || words.ends(words.context, out, t.base) || (!value && words.settles(words.context, t.base, t.reading, after))) {
                    out.append(t.base);
                    p = t.end;
                    japanese = true;
                    continue;
                }
            }
        }
        if (rest.front() == '<') {
            size_t end = 0;
            if (const std::string html = HtmlRubyAt(line, p, end); !html.empty()) {
                out.append(html);
                p = end;
                japanese = false;
                continue;
            }
        }
        if (japanese && (rest.starts_with("(") || rest.starts_with("（"))) {
            const bool full = rest.front() != '(';
            size_t q = p + (full ? std::string_view("（").size() : 1);
            std::string_view reading;
            const std::string_view base = KanjiEnd(line.substr(0, p));
            if (!base.empty() && Until(line, q, full ? "）" : ")", reading) && !reading.empty() &&
                HiraganaStart(reading).size() == reading.size() && words.common(words.context, base) &&
                ReadingOf(base, reading, line.substr(q))) {
                const std::string_view after = line.substr(q);
                // The label of a speaker, whose reading is the name ((波(なみ)); not 狐(きつね)).
                size_t next = 0;
                const bool label = words.person(words.context, base, reading) > RubyName::Being && OneOf(after, next, U")）「『");
                if (label) words.name(words.context, base, reading);
                if (label || name(std::string_view(out).substr(0, out.size() - base.size()), base, reading, after) ||
                    words.settles(words.context, base, reading, after)) {
                    p = q;
                    continue;
                }
            }
        }
        if (japanese && rest.starts_with("《")) {
            size_t q = p;
            std::string_view marks;
            Lit(line, q, "《");
            if (Until(line, q, "》", marks) && EmphasisMarks(marks) && marks.find("・") == std::string_view::npos) {
                p = q;
                continue;
            }
        }
        const text::Rune r = At(line, p);
        japanese = IsKanjiClass(r.cp) || IsBaseKana(r.cp);
        out.append(line.substr(p, r.size));
        p += r.size;
    }
    return out;
}

}  // namespace hdTrans::pipeline
