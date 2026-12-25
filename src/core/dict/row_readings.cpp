#include "core/dict/row_readings.h"

#include <iterator>

#include "core/text/utf8.h"

namespace hdTrans::dict {

namespace {

constexpr char kMark = '\x1f';

// Hiragana for katakana, with づ and ぢ written ず and じ.
std::u32string Plain(std::string_view s) {
    std::u32string out;
    for (std::size_t p = 0; p < s.size();) {
        const text::Rune r = text::DecodeRune(s.substr(p));
        p += r.size;
        char32_t c = r.cp;
        if (c >= U'ァ' && c <= U'ヶ') c -= 0x60;
        if (c == U'づ') c = U'ず';
        if (c == U'ぢ') c = U'じ';
        out.push_back(c);
    }
    return out;
}

// The voiceless kana of a voiced one; others as they are.
char32_t Voiceless(char32_t c) {
    constexpr std::u32string_view kVoiced = U"がぎぐげござじずぜぞだでどばびぶべぼぱぴぷぺぽ";
    constexpr std::u32string_view kPlain = U"かきくけこさしすせそたてとはひふへほはひふへほ";
    const std::size_t at = kVoiced.find(c);
    return at == std::u32string_view::npos ? c : kPlain[at];
}

bool IsKanji(char32_t c) { return (c >= 0x3400 && c <= 0x9FFF) || c == U'々'; }

// Gives a and b the same first kana where they differ in voice alone.
bool SameStart(std::u32string& a, std::u32string& b) {
    if (a.empty()) return false;
    if (a.front() == b.front()) return true;
    a.front() = Voiceless(a.front());
    b.front() = Voiceless(b.front());
    return a.front() == b.front();
}

// Whether next can follow a verb in る whose stem ends in last with no okurigana between (呆《ぼけ》て).
bool AfterStem(char32_t last, char32_t next) {
    const int vowel = PlaceOf(last).vowel;
    return (vowel == kI || vowel == kE) && std::u32string_view(U"たてなまよずぬそちつ").find(next) != std::u32string_view::npos;
}

// Whether test holds for one of the readings of row, plain.
template <class Test>
bool AnyOf(std::string_view row, Test test) {
    while (true) {
        const std::size_t slash = row.find('/');
        if (test(Plain(row.substr(0, slash)))) return true;
        if (slash == std::string_view::npos) return false;
        row.remove_prefix(slash + 1);
    }
}

}  // namespace

std::string ReadingsKey(std::string_view key, bool rubyOnly) {
    std::string out(rubyOnly ? 2 : 1, kMark);
    out.append(key);
    return out;
}

std::string RubyRow(std::string_view reading, std::string_view ko) {
    std::string out(reading);
    out.push_back(kMark);
    out.append(ko);
    return out;
}

std::string_view RubyRowReading(std::string_view target) { return target.substr(0, target.find(kMark)); }

std::string_view RubyRowKo(std::string_view target) {
    const std::size_t at = target.find(kMark);
    return at == std::string_view::npos ? std::string_view() : target.substr(at + 1);
}

std::string Voiceless(std::string_view reading) {
    const text::Rune first = text::DecodeRune(reading);
    std::string out;
    text::AppendRune(out, Voiceless(first.cp));
    return out.append(reading.substr(first.size));
}

bool HasKanji(std::string_view s) {
    for (std::size_t p = 0; p < s.size();) {
        const text::Rune r = text::DecodeRune(s.substr(p));
        p += r.size;
        if (IsKanji(r.cp)) return true;
    }
    return false;
}

KanaPlace PlaceOf(char32_t c) {
    for (int r = 0; r < static_cast<int>(std::size(kKanaRows)); r++) {
        if (const std::size_t v = kKanaRows[r].find(c); v != std::u32string_view::npos) return {r, static_cast<int>(v)};
    }
    return {};
}

bool Conjugates(std::u32string_view rest, char32_t c) {
    if (rest.front() == c) return true;
    const KanaPlace a = PlaceOf(rest.front()), b = PlaceOf(c);
    // One kana is the end of a verb (う), not of a noun (あお before い, あか before く).
    if (a.row != kNoKanaRow && a.row == b.row && (rest.size() == 1 ? a.vowel == kU : rest.size() == 2 && a.row != 0)) return true;
    if (rest.size() > 1) return false;
    const auto in = [&](std::u32string_view set) { return set.find(c) != std::u32string_view::npos; };
    switch (rest.front()) {
        case U'う': return in(U"っわ");
        case U'つ': case U'る': return c == U'っ';
        case U'ぬ': case U'ぶ': case U'む': return c == U'ん';
        case U'く': return in(U"いっ");
        case U'ぐ': return c == U'い';
        case U'い': return in(U"かくけさそげ");
        default: return false;
    }
}

bool SameReading(std::string_view row, std::string_view read) {
    return AnyOf(row, [&](std::u32string a) {
        std::u32string b = Plain(read);
        if (b.empty()) return false;
        // The first kanji of a word read with っ (学《がっ》校).
        if (a.size() == b.size() && b.size() > 1 && b.back() == U'っ' && std::u32string_view(U"くつちき").find(a.back()) != std::u32string_view::npos) {
            b.back() = a.back();
        }
        return a == b;
    });
}

bool ExactReading(std::string_view row, std::string_view read) {
    return AnyOf(row, [plain = Plain(read)](const std::u32string& a) { return a == plain; });
}

bool SameStem(std::string_view row, std::string_view read, char32_t next) {
    return AnyOf(row, [&](std::u32string a) {
        std::u32string b = Plain(read);
        if (b.empty() || a.size() < b.size() || !SameStart(a, b) || !a.starts_with(b)) return false;
        if (a.size() == b.size()) return true;
        const std::u32string_view rest = std::u32string_view(a).substr(b.size());
        return next != 0 && (Conjugates(rest, next) || (rest == U"る" && AfterStem(b.back(), next)));
    });
}

bool StemOf(std::string_view row, std::string_view read) {
    return AnyOf(row, [&](std::u32string a) {
        std::u32string b = Plain(read);
        return !b.empty() && SameStart(a, b) && a.starts_with(b) && a.size() <= b.size() + 1;
    });
}

}  // namespace hdTrans::dict
