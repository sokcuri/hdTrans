// The name layer holds the senses of names*.tsv files: person, work, place and
// organisation names and terms. A name sense never replaces a base sense on its
// own: it takes part in a lookup like a plain-dictionary entry only when its key is
// confirmed for the text (LookupContext::confirmed; not a place sense, since
// confirmed keys are persons), when the key is not a word of the base dictionary
// (StrongName), when a katakana person name stands before an honorific
// (AddressedName), or, for person senses, when a familiar honorific follows it, or さん, 様
// or 先輩 after a key that starts with no お and ends in no 屋
// (PersonCue). A plain-dictionary entry with the same key removes it. A place sense
// with the flag replace respells the key's base senses instead (Load).
#include <algorithm>
#include <array>
#include <vector>

#include "core/dict/names.h"
#include "core/dict/char_readings.h"
#include "core/dict/classes.h"
#include "core/dict/runes.h"
#include "core/dict/snapshot.h"
#include "core/text/hangul.h"
#include "core/text/kana.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"

namespace hdTrans::dict {

namespace {

using internal::RuneCountOf;

text::Rune DecodeRune(std::string_view s) { return internal::DecodeRuneAt(s); }
std::size_t RuneCount(std::string_view s) { return RuneCountOf(s); }

bool IsHiragana(char32_t r) { return r >= U'ぁ' && r <= U'ゖ'; }
bool IsKatakana(char32_t r) { return (r >= U'ァ' && r <= U'ヺ') || r == U'ー'; }

// The last code point of s and its size; an invalid end is U+FFFD of size 1.
text::Rune DecodeLastRune(std::string_view s) {
    const std::size_t end = s.size();
    if (end == 0) return {text::kReplacement, 0};
    const auto lastByte = static_cast<unsigned char>(s[end - 1]);
    if (lastByte < 0x80) return {lastByte, 1};
    const std::size_t lim = end >= 4 ? end - 4 : 0;
    std::size_t start = end - 1;
    while (start > lim && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80) start--;
    const auto r = DecodeRune(s.substr(start));
    if (start + r.size != end) return {text::kReplacement, 1};
    return r;
}

char32_t FirstRune(std::string_view s) { return s.empty() ? text::kReplacement : DecodeRune(s).cp; }

bool ContainsRune(std::string_view s, char32_t r) {
    for (std::size_t i = 0; i < s.size();) {
        const auto d = DecodeRune(s.substr(i));
        if (d.cp == r) return true;
        i += d.size;
    }
    return false;
}

template <class F>
bool AnyRune(std::string_view s, F&& f) {
    for (std::size_t i = 0; i < s.size();) {
        const auto d = DecodeRune(s.substr(i));
        if (f(d.cp)) return true;
        i += d.size;
    }
    return false;
}

template <std::size_t N>
bool HasPrefixIn(std::string_view s, const std::array<std::string_view, N>& list) {
    return std::any_of(list.begin(), list.end(), [s](std::string_view p) { return s.starts_with(p); });
}

// The particles and honorifics that make a word followed by them an inflected key.
constexpr std::array<std::string_view, 31> kParticleTails = {
    "の", "は", "が", "を", "に", "へ", "と", "も", "で", "や", "って", "とは", "には", "では", "から", "まで",
    "より", "だけ", "への", "との", "での", "にも", "とも", "でも", "だ", "です", "さん", "ちゃん", "くん", "さま", "たん",
};
// The particles and honorifics that follow a name.
constexpr std::array<std::string_view, 20> kNameFollowers = {"は", "が", "を", "の", "に", "へ", "と", "も", "や", "で",
                                                              "か", "だ", "って", "から", "まで", "より", "さん", "ちゃん", "くん", "さま"};
// Endings of a sentence, not of a name (同じ班の田中だよ).
constexpr std::array<std::string_view, 12> kSentenceTails = {"だよ", "だね", "だぞ", "です", "ですか", "ます",
                                                              "ますか", "ました", "ません", "でした", "だもん", "ないもん"};
// Familiar honorifics after a key that make it a person's name (桃花ちゃん, 恭平くん).
constexpr std::array<std::string_view, 5> kPersonCues = {"ちゃん", "くん", "君", "たん", "っち"};
// Honorifics that also follow shops and titles (八百屋さん, お姫様): a cue only after a key
// that is no such word.
constexpr std::array<std::string_view, 4> kPoliteCues = {"さん", "様", "さま", "先輩"};
// Particles that join the words of a phrase key.
constexpr std::string_view kPhraseParticles = "のとがをにへや";
constexpr std::string_view kNumerals = "〇一二三四五六七八九十百千万億兆0123456789０１２３４５６７８９";
constexpr std::string_view kCounters = "本人個回日年月時分秒歳枚匹頭台冊杯度番号階件通名羽隻機発門両着足軒";
// One-character particles between the words of a kana phrase (KanaWords).
constexpr std::string_view kKanaParticles = "のをにがはでとへもや";
// Marks that end a title and stand apart from its words in a text, so that the text keeps them
// (アイカツ! and アイカツ！ both read the key アイカツ).
constexpr std::string_view kTitleMarks = "!?！？‼⁉～~☆★♪♡△▽○●◎◇◆□■…‥+＋#＃*＊♯";

// Whether r is one of kTitleMarks.
bool TitleMark(char32_t r) {
    if (r < 0x80) return r == U'!' || r == U'?' || r == U'~' || r == U'+' || r == U'#' || r == U'*';
    return r == U'！' || r == U'？' || r == U'‼' || r == U'⁉' || r == U'～' || r == U'☆' || r == U'★' || r == U'♪' ||
           r == U'♡' || r == U'△' || r == U'▽' || r == U'○' || r == U'●' || r == U'◎' || r == U'◇' || r == U'◆' ||
           r == U'□' || r == U'■' || r == U'…' || r == U'‥' || r == U'＋' || r == U'＃' || r == U'＊' || r == U'♯';
}
// The ASCII or full-width spelling of a title mark (！ and !), or the mark itself.
std::string FoldedMark(std::string_view mark, bool wide) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 6> kWidths = {
        {{"!", "！"}, {"?", "？"}, {"~", "～"}, {"+", "＋"}, {"#", "＃"}, {"*", "＊"}}};
    for (const auto& [a, w] : kWidths) {
        if (mark == a || mark == w) return std::string(wide ? w : a);
    }
    return std::string(mark);
}
// Marks at the end of a title's Korean that its key lacks (ぼっちざろっく 봇치 더 록!): the
// translation takes such marks from the text.
// Whether b is the last UTF-8 byte of one of the marks of TargetMark.
bool MarkEnd(unsigned char b) {
    return b == 0x21 || b == 0x3F || b == 0x81 || b == 0x9F || b == 0xBC || b == 0x89 || b == 0x86 || b == 0x85 || b == 0xAA ||
           b == 0xA1 || b == 0xB3;
}

bool TargetMark(char32_t r) {
    switch (r) {
    case U'!': case U'?': case U'！': case U'？': case U'‼': case U'⁉': case U'☆': case U'★': case U'♪': case U'♡': case U'△':
        return true;
    default:
        return false;
    }
}
// The fewest characters of a hiragana work title that takes part without a cue.
constexpr std::size_t kKanaTitleRunes = 5;

bool PersonCue(std::string_view key, std::string_view after) {
    if (HasPrefixIn(after, kPersonCues)) return true;
    static constexpr std::array<std::string_view, 3> kPrefixes = {"お", "ご", "御"};
    return HasPrefixIn(after, kPoliteCues) && !HasPrefixIn(key, kPrefixes) && !key.ends_with("屋");
}

// Whether key is a number, alone or with a counter (二, 十七, 四本, 0時).
bool NumeralKey(std::string_view key) {
    std::vector<char32_t> r;
    for (std::size_t i = 0; i < key.size();) {
        const auto d = DecodeRune(key.substr(i));
        r.push_back(d.cp);
        i += d.size;
    }
    if (r.size() > 1 && ContainsRune(kCounters, r.back())) r.pop_back();
    return std::all_of(r.begin(), r.end(), [](char32_t c) { return ContainsRune(kNumerals, c); });
}

// key with its katakana written in hiragana.
std::string HiraganaOf(std::string_view key) {
    std::string out;
    out.reserve(key.size());
    for (std::size_t i = 0; i < key.size();) {
        const auto d = DecodeRune(key.substr(i));
        text::AppendRune(out, d.cp >= U'ァ' && d.cp <= U'ヶ' ? d.cp - U'ァ' + U'ぁ' : d.cp);
        i += d.size;
    }
    return out;
}

// Whether s holds 、 or 。.
bool HasCommaOrPeriod(std::string_view s) {
    for (std::size_t i = 0; i + 2 < s.size(); i++) {
        if (s[i] == '\xE3' && s[i + 1] == '\x80' && (s[i + 2] == '\x81' || s[i + 2] == '\x82')) return true;
    }
    return false;
}

int Syllables(std::string_view s) {
    int n = 0;
    for (std::size_t i = 0; i < s.size();) {
        const auto d = DecodeRune(s.substr(i));
        if (d.cp >= U'가' && d.cp <= U'힣') n++;
        i += d.size;
    }
    return n;
}

// Whether a name-layer row of a LoneKanjiName key takes part: a common noun whose Korean has two syllables or
// more (栞 책갈피); one of one syllable is the character's own reading or another language's (佳 자).
bool LoneRow(const Record& r) {
    return r.codes != nullptr && !r.codes->part.Empty() && r.codes->part.Tag() == 'N' && !r.codes->sem.HasPrefix("QPN") &&
           !internal::PlaceSense(r.codes->sem) && Syllables(r.target) >= 2;
}

// A key is an inflected word when it ends in っ (なっ) or in a sentence ending, or
// when it is a stem of base and a hiragana tail and the stem is a verb or adjective
// stem (食べる, 嬉しいです), a noun that takes する with a form of する (心配しないで),
// or a word followed by a particle or an honorific (ここの, 俺は, 姉ちゃん). A stem of
// one hiragana does not count.
bool InflectedKey(std::string_view key, const Dict& base) {
    if (key.ends_with("っ")) return true;
    for (const std::string_view t : kSentenceTails) {
        if (key.ends_with(t) && RuneCount(key) >= 4) return true;
    }
    for (std::size_t i = key.size(); i > 0;) {
        const auto r = DecodeLastRune(key.substr(0, i));
        if (!IsHiragana(r.cp) || r.size == 0 || r.size > i) return false;
        i -= r.size;
        const std::string_view stem = key.substr(0, i);
        if (stem.empty() || (RuneCount(stem) == 1 && IsHiragana(FirstRune(stem)))) return false;
        const std::string_view tail = key.substr(i);
        const std::string_view stripped = key.substr(i, r.size);
        const bool particle = std::find(kParticleTails.begin(), kParticleTails.end(), tail) != kParticleTails.end();
        const int k = base.Find(stem);
        if (k < 0) continue;
        bool inflected = false;
        base.EachRecord(k, [&](const Record& rec) {
            if (rec.codes->part.TagIn("MHG") ||
                (rec.codes->gram.Contains("Hd") && (stripped == "し" || stripped == "さ" || stripped == "す" || stripped == "せ"))) {
                inflected = true;
                return false;
            }
            if (particle && (RuneCount(stem) >= 2 || !IsHiragana(FirstRune(stem)))) {
                inflected = true;
                return false;
            }
            return true;
        });
        if (inflected) return true;
    }
    return false;
}

}  // namespace

namespace internal {

bool PlaceSense(const SemCodes& sem) { return sem.Contains("QCT") || sem.Contains("QNN"); }

int DropTargetMarks(Row* rows, std::size_t count) {
    int n = 0;
    for (std::size_t i = 0; i < count; i++) {
        Row& r = rows[i];
        if (r.target.empty() || !MarkEnd(static_cast<unsigned char>(r.target.back())) || r.code == Layer::kDeleted ||
            r.key.empty() || !TargetMark(DecodeLastRune(r.target).cp)) {
            continue;
        }
        const char32_t last = DecodeLastRune(r.key).cp;
        if (!IsHiragana(last) && !IsKatakana(last) && !text::IsKanji(last)) continue;
        std::string_view target = r.target;
        while (!target.empty() && TargetMark(DecodeLastRune(target).cp)) target.remove_suffix(DecodeLastRune(target).size);
        while (!target.empty() && target.back() == ' ') target.remove_suffix(1);
        if (target.empty() || target.size() == r.target.size()) continue;
        r.target = target;
        n++;
    }
    return n;
}

NameKeyCounts DropNameKeys(Row* rows, std::size_t count, const Dict& base, const CodeTable& codes) {
    NameKeyCounts n;
    for (std::size_t i = 0; i < count; i++) {
        Row& r = rows[i];
        const Codes* c = codes.At(r.code);
        const bool kanaPerson = c != nullptr && c->sem.HasPrefix("QPN") && RuneCount(r.key) >= 2 &&
                                !AnyRune(r.key, [](char32_t rune) { return !IsHiragana(rune); });
        if (HasCommaOrPeriod(r.key)) {
            n.punct++;
        } else if (!kanaPerson && InflectedKey(r.key, base)) {
            n.inflected++;
        } else if (Syllables(r.target) > 2 * static_cast<int>(RuneCount(r.key)) + 4) {
            n.longKorean++;
        } else {
            continue;
        }
        r.code = Layer::kDeleted;
    }
    return n;
}

}  // namespace internal

const Snapshot::Respelling* Snapshot::Place(std::string_view key) const {
    if (places_.empty()) return nullptr;
    const auto it = places_.find(key);
    return it == places_.end() ? nullptr : &it->second;
}

// The Korean of the record r of key, sp being the respelling of key (null for
// none): the person spelling when key is read as a person and r has its sound, else
// that of the respelling when it applies to r, else r.target.
std::string_view Snapshot::Respelled(const Respelling* sp, const KeySet* persons, std::string_view key,
                                     const Record& r) const {
    if (!sp) return r.target;
    if (persons && persons->find(key) != persons->end() && !sp->person.empty() && text::SameSound(r.target, sp->person)) {
        return sp->person;
    }
    const bool place = internal::PlaceSense(r.codes->sem);
    const bool noun = r.codes->part.TagIn("NIK");
    if ((sp->mode == Respelling::Mode::SameSound && place && text::SameSound(r.target, sp->ko)) ||
        (sp->mode == Respelling::Mode::AllPlaces && place) || (sp->mode == Respelling::Mode::AllNouns && noun)) {
        return sp->ko;
    }
    return r.target;
}

std::vector<Record> Snapshot::NameRecords(std::string_view key) const { return names_.Records(key); }

bool Snapshot::NamePerson(std::string_view key) const {
    for (const Record& r : names_.Records(key)) {
        if (r.codes != nullptr && r.codes->sem.HasCode("QPN")) return true;
    }
    return false;
}

bool Snapshot::NamePersonPrefix(std::string_view text, std::size_t least) const {
    bool person = false;
    names_.Prefixes(text, [&](int k, std::size_t length) {
        if (person || length < least) return;
        names_.EachRecord(k, [&](const Record& r) {
            person = r.codes != nullptr && r.codes->sem.HasCode("QPN");
            return !person;
        });
    });
    return person;
}

std::vector<std::string> Snapshot::PersonPlaceKeys(std::string_view text) const {
    std::vector<std::string> keys;
    if (names_.Len() == 0 || places_.empty()) return keys;
    for (std::size_t i = 0; i < text.size();) {
        names_.Prefixes(text.substr(i), [&](int, std::size_t n) {
            const std::string_view k = text.substr(i, n);
            const Respelling* sp = Place(k);
            if (sp && !sp->person.empty() && std::find(keys.begin(), keys.end(), k) == keys.end()) keys.emplace_back(k);
        });
        i += DecodeRune(text.substr(i)).size;
    }
    return keys;
}

bool Snapshot::PersonReadsOtherwise(std::string_view key) const {
    const Respelling* sp = Place(key);
    if (!sp) return false;
    std::string_view person = sp->person, place = sp->ko;
    while (!person.empty() && !place.empty()) {
        const text::Rune a = DecodeRune(person), b = DecodeRune(place);
        const auto x = text::Split(a.cp), y = text::Split(b.cp);
        if (x && y && x->initial != y->initial) return true;
        person.remove_prefix(a.size);
        place.remove_prefix(b.size);
    }
    return false;
}

std::string Snapshot::NameReading(std::string_view key) const {
    if (names_.Len() == 0) return {};
    std::string fan = text::FromKana(key, text::Preset::Fan);
    if (fan.empty()) return {};
    for (const Record& r : names_.Records(key)) {
        if (r.codes->sem.HasPrefix("QPN") && text::SameSound(r.target, fan)) return fan;
    }
    return {};
}

std::string Snapshot::PersonName(std::string_view key) const {
    const std::string fan = NameReading(key);
    if (fan.empty()) return {};
    const std::vector<Record> base = base_.Records(key);
    if (base.empty() ||
        std::any_of(base.begin(), base.end(), [&](const Record& b) { return text::SameSound(b.target, fan); })) {
        return fan;
    }
    return {};
}

std::vector<std::size_t> Snapshot::PersonKeysAt(std::string_view text) const {
    std::vector<std::size_t> out;
    if (names_.Len() == 0) return out;
    names_.Prefixes(text, [&](int k, std::size_t n) {
        const std::string_view key = text.substr(0, n);
        const bool kana = !AnyRune(key, [](char32_t r) { return !IsHiragana(r) && !IsKatakana(r); });
        const std::string reading = kana ? text::FromKana(key, text::Preset::Fan) : std::string();
        if (kana && reading.empty()) return;
        bool person = false;
        names_.EachRecord(k, [&](const Record& r) {
            person = r.codes->sem.HasPrefix("QPN") && (kana ? text::SameSound(r.target, reading)
                                                            : text::JapaneseSpelling(r.target));
            return !person;
        });
        if (person) out.push_back(n);
    });
    return out;
}

std::size_t Snapshot::WordAt(std::string_view text) const {
    std::size_t longest = 0;
    base_.Prefixes(text, [&](int, std::size_t n) { longest = std::max(longest, n); });
    user_.Prefixes(text, [&](int, std::size_t n) { longest = std::max(longest, n); });
    return longest;
}

bool Snapshot::KeyPast(std::string_view text, std::size_t past, const LookupContext& ctx) const {
    if (!Healthy()) return true;
    bool found = false;
    const auto longer = [&](int, std::size_t n) { found = found || n > past; };
    base_.Prefixes(text, longer);
    user_.Prefixes(text, longer);
    if (ctx.user != nullptr) ctx.user->Prefixes(text, longer);
    names_.Prefixes(text, longer);
    return found || (ctx.plain != nullptr && ctx.plain->KeyPast(text, past));
}

std::size_t Snapshot::LongestKey(const LookupContext& ctx) const {
    std::size_t longest = std::max({base_.LongestKey(), user_.LongestKey(), names_.LongestKey()});
    if (!Healthy()) {
        const auto fallback = Fallback();
        return fallback ? fallback->LongestKey(ctx) : 0;
    }
    if (ctx.user != nullptr) longest = std::max(longest, ctx.user->LongestKey());
    return ctx.plain != nullptr ? std::max(longest, ctx.plain->LongestKey()) : longest;
}

bool Snapshot::PersonCueKey(std::string_view key) const {
    if (!CuedKey(key)) return false;
    for (const Record& r : NameRecords(key)) {
        if (r.codes->sem.HasPrefix("QPN")) return true;
    }
    return false;
}

// Whether a cue may confirm key: two or more characters with a kanji, or one kanji no
// base word has, and no katakana, and no base sense of a person (先生, 部長 take
// honorifics as roles) or a name (the base reading wins).
bool Snapshot::CuedKey(std::string_view key) const {
    // One kanji only where the base dictionary has no word of it (筧, 凪).
    if ((RuneCount(key) < 2 && !base_.Records(key).empty()) || RuneCount(key) < 1 ||
        AnyRune(key, [](char32_t r) { return r >= U'ァ' && r <= U'ヺ'; }) ||
        !AnyRune(key, [](char32_t r) { return r >= 0x4E00 && r <= 0x9FFF; })) {
        return false;
    }
    for (const Record& r : base_.Records(key)) {
        if (r.codes->sem.Contains("VH") || r.codes->sem.HasPrefix("Q")) return false;
    }
    return true;
}

bool Snapshot::BaseWord(std::string_view key) const { return base_.Find(key) >= 0 || user_.Find(key) >= 0; }

bool Snapshot::UsedWord(std::string_view key) const {
    bool used = user_.Find(key) >= 0;
    if (const int k = base_.Find(key); k >= 0) {
        base_.EachRecord(k, [&](const Record& r) {
            used = used || r.codes == nullptr || !r.codes->dict.SourceOnly();
            return !used;
        });
    }
    return used;
}

// Whether key is a number and a counter word of the base dictionary (a sense with the
// grammar code Ct): 24時間, 3ヶ月, 1位 after digits, 四年生 after a kanji numeral when the
// counter has two characters or more. The word stage reads it with the counter's codes;
// a kanji numeral and a one-character counter is often a place (千葉, 四国).
bool Snapshot::CountedKey(std::string_view key) const {
    std::size_t at = 0;
    bool digits = false;
    while (at < key.size()) {
        const auto d = DecodeRune(key.substr(at));
        if (!ContainsRune(kNumerals, d.cp)) break;
        digits = digits || (d.cp >= U'0' && d.cp <= U'9') || (d.cp >= U'０' && d.cp <= U'９');
        at += d.size;
    }
    const std::string_view counter = key.substr(at);
    if (at == 0 || counter.empty() || (!digits && RuneCount(counter) < 2)) return false;
    const int k = base_.Find(counter);
    if (k < 0) return false;
    bool found = false;
    base_.EachRecord(k, [&](const Record& r) {
        found = found || r.codes->gram.Contains("Ct");
        return !found;
    });
    return found;
}

// Whether key is base words joined by particles between two characters other than
// hiragana (北の海, 剣と魔法の世界, 我が祖国), a phrase rather than a name.
bool Snapshot::PhraseKey(std::string_view key) const {
    for (std::size_t i = 0; i < key.size();) {
        const auto r = DecodeRune(key.substr(i));
        const std::size_t at = i;
        i += r.size;
        if (at == 0 || !ContainsRune(kPhraseParticles, r.cp)) continue;
        const std::string_view left = key.substr(0, at);
        const std::string_view right = key.substr(at + r.size);
        if (!right.empty() && !IsHiragana(DecodeLastRune(left).cp) && !IsHiragana(FirstRune(right)) &&
            (BaseWord(left) || PhraseKey(left)) && (BaseWord(right) || PhraseKey(right))) {
            return true;
        }
    }
    return false;
}

// Whether the kana key reads as dictionary words end to end: base keys of two characters or
// more, with one-character particles between them and お or ご before them (ひとりじゃない,
// おつかれさま, but not ぼっちざろっく).
bool Snapshot::KanaWords(std::string_view key) const {
    std::vector<char> reach(key.size() + 1, 0);
    reach[0] = 1;
    for (std::size_t i = 0; i < key.size();) {
        const auto r = DecodeRune(key.substr(i));
        if (reach[i]) {
            const std::string_view rest = key.substr(i);
            base_.Prefixes(rest, [&](int, std::size_t n) {
                if (RuneCount(rest.substr(0, n)) >= 2) reach[i + n] = 1;
            });
            if (ContainsRune(kKanaParticles, r.cp) || (i == 0 && (r.cp == U'お' || r.cp == U'ご'))) reach[i + r.size] = 1;
        }
        i += r.size == 0 ? 1 : r.size;
    }
    return reach[key.size()] != 0;
}

// The name-layer key number of key with the longest run of the title marks that start after,
// in the width written or the other (けいおん! for けいおん before ！ or !), -1 for none.
int Snapshot::MarkedKey(std::string_view key, std::string_view after) const {
    if (after.empty() || !TitleMark(FirstRune(after))) return -1;
    std::string ascii(key), wide(key), plain(key);
    int found = -1;
    for (std::size_t i = 0; i < after.size();) {
        const auto r = DecodeRune(after.substr(i));
        if (r.size == 0 || !TitleMark(r.cp)) break;
        const std::string_view raw = after.substr(i, r.size);
        ascii += FoldedMark(raw, false);
        wide += FoldedMark(raw, true);
        plain += raw;
        i += r.size;
        for (const std::string* marked : {&plain, &ascii, &wide}) {
            if (const int k = names_.Find(*marked); k >= 0) {
                found = k;
                break;
            }
        }
    }
    return found;
}

// Whether the key s[:n] is a hiragana work title that takes part without a cue: one that no base
// key spells and that the name layer has with the title marks that follow it in s, in either
// width (けいおん!), or a work title before a closing title bracket (『けいおん』), or a work title of
// kKanaTitleRunes characters or more that no dictionary words spell (ぼっちざろっく).
bool Snapshot::KanaTitle(std::string_view s, std::size_t n, std::string_view after, int k) const {
    const std::string_view key = s.substr(0, n);
    const std::string_view next = n < s.size() ? s.substr(n) : after;
    const char32_t first = next.empty() ? 0 : FirstRune(next);
    const bool marked = first != 0 && TitleMark(first);
    const bool bracket = first == U'』' || first == U'》';
    // Without a mark or bracket only a key of kKanaTitleRunes kana (three bytes each) or more can be one.
    if (!marked && !bracket && key.size() < 3 * kKanaTitleRunes) return false;
    if (RuneCount(key) < 2 || AnyRune(key, [](char32_t r) { return !IsHiragana(r) && r != U'ー'; })) return false;
    auto workTitle = [&](int at) {
        bool title = false;
        if (at >= 0) {
            names_.EachRecord(at, [&](const Record& r) {
                title = title || r.codes->sem.HasPrefix("QWK");
                return !title;
            });
        }
        return title;
    };
    const bool title = workTitle(k);
    if ((!marked && !bracket && !title) || BaseWord(key)) return false;
    if (marked && workTitle(MarkedKey(key, next))) return true;
    if (bracket) {
        // The key, or the key with a title mark, is a work title (『けいおん』 of けいおん!).
        if (title) return true;
        for (std::size_t i = 0; i < kTitleMarks.size();) {
            const auto r = DecodeRune(kTitleMarks.substr(i));
            if (workTitle(names_.Find(std::string(key) + std::string(kTitleMarks.substr(i, r.size))))) return true;
            i += r.size;
        }
        return false;
    }
    return title && RuneCount(key) >= kKanaTitleRunes && !KanaWords(key);
}

// The byte length of the longest work title of the name layer that starts text and takes part
// without a cue, 0 for none.
std::size_t Snapshot::TitleAt(std::string_view text) const {
    if (names_.Len() == 0) return 0;
    std::size_t best = 0;
    names_.Prefixes(text, [&](int k, std::size_t n) {
        if (n <= best || RuneCount(text.substr(0, n)) < 3) return;
        bool title = false;
        names_.EachRecord(k, [&](const Record& r) {
            title = title || r.codes->sem.HasPrefix("QWK");
            return !title;
        });
        if (title && (StrongName(text, n) || KanaTitle(text, n, {}, k))) best = n;
    });
    return best;
}

// Whether the name key s[:n] is not a word of the base dictionary: the base and user
// dictionaries have no sense with it nor, for katakana, with its hiragana spelling
// (アレ, イク); it is not a single character, a number (CountedKey), hiragana only, a phrase
// or a title (TitleKey); no
// base word other than a verb starts inside it and ends after it (宇宙機 in
// 宇宙機関); and no verb or adjective stem starts inside it, ends with it and is
// followed by hiragana other than a name follower (子来 in 子来た, 家近 in 家近い,
// but not 翔太 in 翔太くん). For a full name that stands whole before close bytes (FullNameClose) a base word that ends
// inside them is none, and a row that no lookup gives (UsedWord) makes the key no word.
bool Snapshot::StrongName(std::string_view s, std::size_t n, std::optional<std::size_t> close) const {
    const std::string_view key = s.substr(0, n);
    const auto word = [&](std::string_view w) { return close ? UsedWord(w) : BaseWord(w); };
    if (RuneCount(key) == 1 || NumeralKey(key) || CountedKey(key) || !AnyRune(key, [](char32_t r) { return !IsHiragana(r); }) ||
        word(key) || word(HiraganaOf(key)) || PhraseKey(key) || TitleKey(key)) {
        return false;
    }
    const std::string_view after = s.substr(n);
    // The か of かった and かろう is the ending of an adjective, not the particle (中村強かった).
    const bool adjective = after.starts_with("かっ") || after.starts_with("かろ");
    const bool inflected = adjective || (close.value_or(0) == 0 && IsHiragana(FirstRune(after)) && !HasPrefixIn(after, kNameFollowers));
    for (std::size_t i = 0; i < key.size();) {
        const std::size_t at = i;
        i += DecodeRune(key.substr(i)).size;
        if (at == 0) continue;
        bool crosses = false;
        base_.Prefixes(s.substr(at), [&](int k, std::size_t l) {
            base_.EachRecord(k, [&](const Record& r) {
                const PartCode p = r.codes->part;
                if (p.Empty()) return true;
                crosses = crosses || (at + l > n + close.value_or(0) && !p.TagIn("MSTUV")) || (at + l == n && p.TagIn("MHG") && inflected);
                return true;
            });
        });
        if (crosses) return false;
    }
    return true;
}

bool Snapshot::NamePart(std::string_view word, std::string_view gram) const {
    const auto in = [&](const Dict& d) {
        const std::vector<Record> rows = d.Records(word);
        return std::any_of(rows.begin(), rows.end(), [&](const Record& r) { return r.codes != nullptr && r.codes->gram.HasPrefix(gram); });
    };
    return in(names_) || in(base_);
}

std::size_t Snapshot::NameTitle(std::string_view text) const {
    std::size_t n = StartsWithMember(HDTRANS_CLASS("name.title-after"), text);
    n = std::max(n, StartsWithMember(HDTRANS_CLASS("name.rank-after"), text));
    if (text.empty() || !text::IsKanji(FirstRune(text))) return n;
    base_.Prefixes(text, [&](int k, std::size_t l) {
        if (l <= n || RuneCount(text.substr(0, l)) < 2) return;
        base_.EachRecord(k, [&](const Record& r) {
            const Codes* c = r.codes;
            if (c == nullptr || !std::string_view(c->partText).starts_with("N11") || !(c->sem.HasCode("UAq") || c->sem.HasCode("UQf"))) return true;
            n = l;
            return false;
        });
    });
    return n;
}

// The byte length of the word at the start of after that follows a person's name and is no title: a particle of
// particle.after-name or a word of follower.full-name (から, だ, ら, 役); 0 for none.
static std::size_t NameFollower(std::string_view after) {
    return std::max(StartsWithMember(HDTRANS_CLASS("particle.after-name"), after), StartsWithMember(HDTRANS_CLASS("follower.full-name"), after));
}

// Whether the last kanji of the full name s[:n] may begin the title of two characters or more of close bytes, which then
// follows a surname: 伊藤新首相 (the new prime minister), 久藤准教授 (spec LEX-8488).
bool Snapshot::TitleBorderUnsure(std::string_view s, std::size_t n, std::size_t close) const {
    if (RuneCount(s.substr(n, close)) < 2 || !text::IsKanji(FirstRune(s.substr(n)))) return false;
    const std::size_t last = n - DecodeLastRune(s.substr(0, n)).size;
    return (InClass(HDTRANS_CLASS("name.title-prefix"), s.substr(last, n - last)) ||
            StartsWithMember(HDTRANS_CLASS("name.title-after"), s.substr(last)) > 0 || BaseWord(s.substr(last, n - last + close))) &&
           NamePart(s.substr(0, last), "Wa");
}

// Whether the given name of the full name s[:n] goes on in s to a longer one of the dictionaries after the same surname. With
// whole it has to stand whole there: 佐藤ひなのが (ひなの, not ひな and の), 小林大助教授 (大助), 新島八重子役 (八重子, not the
// title 子役). Without, it does when it takes in the follower of close bytes (山田はるか: はるか, not はる and か) or stands whole
// inside it (山田はるなの: はるな and の), unless only the ら of a plural is left (山田はるから: はる and から; spec LEX-8488).
bool Snapshot::GivenGoesOn(std::string_view s, std::size_t n, std::size_t close, bool whole) const {
    const auto stands = [&](std::size_t end) {
        const std::string_view after = s.substr(end);
        const char32_t next = after.empty() ? U' ' : FirstRune(after);
        return (!text::IsLetter(next) && !text::IsDigit(next)) || NameFollower(after) > 0 || NameTitle(after) > 0;
    };
    const auto meant = [&](std::size_t end) {
        if (whole) return stands(end);
        return end >= n + close || (stands(end) && !InClass(HDTRANS_CLASS("noun.plural-suffix"), s.substr(end, n + close - end)));
    };
    for (std::size_t at = DecodeRune(s).size; at < n; at += DecodeRune(s.substr(at)).size) {
        bool longer = false;
        for (const Dict* d : {&names_, &base_}) {
            d->Prefixes(s.substr(at), [&](int k, std::size_t l) {
                if (longer || at + l <= n) return;
                d->EachRecord(k, [&](const Record& r) {
                    longer = r.codes != nullptr && r.codes->gram.HasPrefix("Wb");
                    return !longer;
                });
                longer = longer && meant(at + l);
            });
        }
        if (longer && NamePart(s.substr(0, at), "Wa")) return true;
    }
    return false;
}

// Whether the hiragana at the end of the full name s[:n] and the follower of close bytes read as words of the base dictionary
// after the surname alone (spec LEX-8488): the given name is itself a particle, a pronoun or a follower of a name (山田なのかを,
// 山田ここから, 前田あたりまで; a final particle only before a quotation: 山田かなって), a plain verb or a demonstrative before
// the end of a clause (高松いくよ, 山田いるから), or a word that goes on into the follower starts with the given name
// (中村さらに) or after a particle at its start (山田はなにが: は and なに, 今井はつかんだ: は and つかん, 山田にあって: に and あって).
bool Snapshot::KanaWord(std::string_view s, std::size_t n, std::size_t close) const {
    std::size_t at = n;
    while (at > 0 && IsHiragana(DecodeLastRune(s.substr(0, at)).cp)) at -= DecodeLastRune(s.substr(0, at)).size;
    if (at == 0 || at == n) return false;
    const std::string_view given = s.substr(at, n - at), after = s.substr(n);
    if (StartsWithMember(HDTRANS_CLASS("follower.full-name"), given) == given.size()) return true;
    if (StartsWithMember(HDTRANS_CLASS("particle.verb-boundary"), after) == 0 &&
        (InClass(HDTRANS_CLASS("name.phrase-head"), given) || InClass(HDTRANS_CLASS("name.bare-person-move"), given))) {
        return true;
    }
    const auto particle = [](const Record& r) {
        const std::string_view part = r.codes->partText;
        return part.starts_with("P2") && !part.starts_with("P25");
    };
    if (!InClass(HDTRANS_CLASS("ending.final-quote"), given) || StartsWithMember(HDTRANS_CLASS("particle.quote"), after) > 0) {
        const std::vector<Record> rows = base_.Records(given);
        if (std::any_of(rows.begin(), rows.end(), [&](const Record& r) {
                return r.codes != nullptr && (particle(r) || r.codes->partText.starts_with("N12"));
            })) {
            return true;
        }
    }
    // Whether the follower may be the ending of a verb whose stem ends with the name: って, られる, かない.
    const bool ending = StartsWithMember(HDTRANS_CLASS("wrap.aux-start"), after.substr(DecodeRune(after).size)) > 0;
    const auto word = [&](std::size_t from) {
        bool found = false;
        base_.Prefixes(s.substr(from), [&](int k, std::size_t l) {
            const std::size_t end = from + l;
            if (found || end < n) return;
            base_.EachRecord(k, [&](const Record& r) {
                const Codes* c = r.codes;
                if (c == nullptr || c->part.Empty() || c->dict.SourceOnly() || c->part.TagIn("STV")) return true;
                if (c->sem.HasPrefix("QPN") || std::string_view(c->partText).substr(1).starts_with("13")) return true;  // A name.
                if (c->part.TagIn("MHG")) {
                    found = end > n + close || (end == n + close && IsHiragana(FirstRune(s.substr(end)))) || (from > at && end == n && ending);
                } else {
                    found = end >= n + close && (from == at || !(c->part.TagIn("U") || particle(r)));
                }
                return !found;
            });
        });
        return found;
    };
    const std::size_t lead = StartsWithMember(HDTRANS_CLASS("particle.verb-boundary"), given);
    return word(at) || (lead > 0 && lead < given.size() && word(at + lead));
}

// The byte length of the honorific, title, particle or other follower of a name after the name key s[:n], where the key is a
// full name that stands whole: a person row of a surname and a given name, with no kanji before it (before: the text before s
// in its token). The word that the end of the name makes with such a follower is none there (斎藤一氏: 一氏, 斎藤実は: 実は;
// spec LEX-8488). 0 before a mark, the end of s or a word that is none of them; none for any other key or text.
std::optional<std::size_t> Snapshot::FullNameClose(std::string_view s, std::size_t n, std::string_view before) const {
    const std::string_view key = s.substr(0, n), after = s.substr(n);
    if (RuneCount(key) < 3 || !text::IsKanji(FirstRune(key)) || (!before.empty() && text::IsKanji(DecodeLastRune(before).cp))) return std::nullopt;
    const char32_t next = after.empty() ? U' ' : FirstRune(after);
    if (!text::IsLetter(next) && !text::IsDigit(next)) return FullName(key).first.empty() ? std::nullopt : std::optional<std::size_t>(0);
    std::size_t close = NameTitle(after);
    const bool title = close > 0;
    bool particle = false;
    if (title) {
        if (TitleBorderUnsure(s, n, close)) return std::nullopt;
    } else if (close = NameFollower(after); close > 0) {
        particle = StartsWithMember(HDTRANS_CLASS("particle.after-name"), after) == close;
        // No honorific follows a particle: the kana is the end of a longer name (ひなのさん, not ひな).
        if (StartsWithMember(HDTRANS_CLASS("name.title-after"), after.substr(close)) > 0 || KanaWord(s, n, close)) return std::nullopt;
    }
    const auto [surname, given] = FullName(key);
    // A longer given name has to stand whole to be the one meant before a title, a particle of particle.after-name or a word in
    // kanji (佐藤ひなの話: ひな and の; 田中和夫妻: 和 and 夫妻).
    if (surname.empty() || GivenGoesOn(s, n, close, title || particle || (close > 0 && text::IsKanji(next)))) return std::nullopt;
    // Before a title and, in kanji, before a particle of particle.after-name every row counts; elsewhere one that spells no Japanese
    // reading is a phrase, not a person (盲目のものだ 눈먼 자, 舞台俳優たち 연극 배우).
    const bool sure = title || (particle && !IsHiragana(DecodeLastRune(key).cp));
    if (!sure && !(text::JapaneseSpelling(surname) && text::JapaneseSpelling(given))) return std::nullopt;
    return close;
}

std::pair<std::string_view, std::string_view> Snapshot::NameWords(std::string_view key, std::string_view row) const {
    const std::size_t space = row.find(' ');
    if (space == std::string_view::npos) return {};
    const std::string_view surname = row.substr(0, space), given = row.substr(space + 1);
    if (!text::AllSyllables(surname) || !text::AllSyllables(given) || SaysWords(key, surname, given)) return {};
    return {surname, given};
}

std::pair<std::string_view, std::string_view> Snapshot::FullName(std::string_view key) const {
    for (const Record& r : names_.Records(key)) {
        if (r.codes != nullptr && r.codes->sem.HasPrefix("QPN")) return NameWords(key, r.target);
    }
    return {};
}

std::pair<std::string_view, std::string_view> Snapshot::FullNameOfParts(std::string_view key, std::string_view surname, std::string_view given) const {
    const auto first = FullName(key);
    if (first.first.empty()) return {};
    const std::vector<Record> rows = names_.Records(key);
    if (rows.size() < 2) return first;
    for (const auto same : {text::SameKana, text::SameSound}) {
        for (const Record& r : rows) {
            if (r.codes == nullptr || !r.codes->sem.HasPrefix("QPN")) continue;
            const auto words = NameWords(key, r.target);
            if (same(words.first, surname) && same(words.second, given)) return words;
        }
    }
    return first;
}

bool Snapshot::CutElsewhere(std::string_view key, std::size_t at) const {
    const auto [surname, given] = FullName(key);
    if (surname.empty()) return false;
    const auto reads = [&](std::string_view part, std::string_view ko) {
        for (const Dict* d : {&names_, &base_}) {
            const std::vector<Record> rows = d->Records(part);
            if (std::any_of(rows.begin(), rows.end(), [&](const Record& r) { return text::SameKana(r.target, ko); })) return true;
        }
        return false;
    };
    const auto cut = [&](std::size_t i) { return reads(key.substr(0, i), surname) && reads(key.substr(i), given); };
    if (cut(at)) return false;
    for (std::size_t i = DecodeRune(key).size; i < key.size(); i += DecodeRune(key.substr(i)).size) {
        if (i != at && cut(i)) return true;
    }
    return false;
}

std::pair<std::string_view, std::string_view> Snapshot::FullNameOfParts(std::string_view key) const {
    const auto first = [&](std::string_view part, bool person) -> std::string {
        if (!AnyRune(part, text::IsKanji)) return text::FromKana(part, text::Preset::Fan);
        for (const Dict* d : {&base_, &names_}) {
            for (const Record& r : d->Records(part)) {
                if (r.codes == nullptr || r.codes->dict.SourceOnly()) continue;
                if (person ? r.codes->sem.HasCode("QPN") : std::string_view(r.codes->partText).substr(1).starts_with("13")) return std::string(r.target);
            }
        }
        return {};
    };
    // By the persons of both parts first, then by any proper noun (阿波連 is a place).
    for (const bool person : {true, false}) {
        for (std::size_t at = DecodeRune(key).size; at < key.size(); at += DecodeRune(key.substr(at)).size) {
            const std::string surname = first(key.substr(0, at), person), given = first(key.substr(at), person);
            if (surname.empty() || given.empty()) continue;
            const auto words = FullNameOfParts(key, surname, given);
            if (text::SameSound(words.first, surname) && text::SameSound(words.second, given)) return words;
        }
    }
    return FullName(key);
}

std::string Snapshot::SpelledByParts(std::string_view key, std::string_view row) const {
    const std::size_t space = row.find(' ');
    if (space == std::string_view::npos || row.find(' ', space + 1) != std::string_view::npos) return std::string(row);
    // The row of the part that reads as ko, and whether the part has a row of a person at all.
    const auto spelled = [&](std::string_view part, std::string_view ko) -> std::pair<std::string_view, bool> {
        if (!AnyRune(part, text::IsKanji)) return {ko, true};
        bool person = false;
        for (const Dict* d : {&base_, &names_}) {
            for (const Record& r : d->Records(part)) {
                if (r.codes == nullptr || !r.codes->sem.HasPrefix("QPN") || r.codes->dict.SourceOnly()) continue;
                if (text::SameKana(r.target, ko)) return {r.target, true};
                person = true;
            }
        }
        return {{}, person};
    };
    const std::string_view surname = row.substr(0, space), given = row.substr(space + 1);
    // The cut where both parts have such a row, else, beside a part of another reading, a part whose row ends in the same
    // syllable but for a long 우 (石井仁 이시이 진: 石井, not 石; 伊東一 이토 하지메: 이토우). Beside a part without a row the
    // name keeps the spelling of its row (京極忠高 교고쿠 다다타카).
    const auto last = [](std::string_view word) {
        if (DecodeLastRune(word).cp == U'우' && RuneCount(word) > 1) word.remove_suffix(DecodeLastRune(word).size);
        return word.empty() ? char32_t{0} : DecodeLastRune(word).cp;
    };
    const auto ends = [&](std::string_view a, std::string_view b) { return !a.empty() && last(a) == last(b); };
    std::string_view head, rest;
    for (std::size_t at = DecodeRune(key).size; at < key.size(); at += DecodeRune(key.substr(at)).size) {
        const auto [x, first] = spelled(key.substr(0, at), surname);
        const auto [y, second] = spelled(key.substr(at), given);
        const bool both = !x.empty() && !y.empty();
        if (both || (second && ends(x, surname))) head = x;
        if (both || (first && rest.empty() && ends(y, given))) rest = y;
        if (both) break;
    }
    return std::string(head.empty() ? surname : head) + " " + std::string(rest.empty() ? given : rest);
}

std::string Snapshot::FullNameRow(std::string_view key) const {
    for (const Candidate& r : RetrieveRecords(key, LookupMode::General)) {
        if (r.codes == nullptr || r.codes->dict.SourceOnly() || r.source != key) continue;
        return r.codes->gram.HasPrefix("Wa") || r.codes->gram.HasPrefix("Wb") ? "" : std::string(r.target);
    }
    const auto [surname, given] = FullName(key);
    return surname.empty() ? "" : std::string(surname) + " " + std::string(given);
}

// Whether ko, a Korean of word, writes a Japanese reading of it (化野 아다시노), not the Hangul of its kanji (使徒 사도).
static bool Transliterates(std::string_view ko, std::string_view word) {
    if (!text::JapaneseSpelling(ko)) return false;
    while (!ko.empty() && !word.empty() && Reading(FirstRune(word)) == FirstRune(ko)) {
        ko.remove_prefix(DecodeRune(ko).size);
        word.remove_prefix(DecodeRune(word).size);
    }
    return !ko.empty() || !word.empty();
}

// Whether a row of key with the two words first and second says what the words of the key mean and reads no name (初期装備
// 초기 장비, 若手俳優 젊은 배우): the key starts in a common noun of the base dictionary that is no surname, and the Korean of
// that noun or of the noun after it is the word of the row in its place. A place or a name of persons that the base dictionary
// transliterates (化野 아다시노, 稲荷 이나리) is a name there.
bool Snapshot::SaysWords(std::string_view key, std::string_view first, std::string_view second) const {
    enum class Said { None, Noun, Same };
    const auto said = [&](std::string_view word, std::string_view ko) {
        Said out = Said::None;
        for (const Record& r : base_.Records(word)) {
            if (r.codes == nullptr || r.codes->part.Empty()) continue;
            const Codes& c = *r.codes;
            if (c.sem.HasPrefix("QPN") || c.sem.HasPrefix("QCT") || c.gram.HasPrefix("Wa") || c.gram.HasPrefix("Wb")) return Said::None;
            if (c.part.Tag() != 'N' || std::string_view(c.partText).substr(1).starts_with("13") || c.gram.HasPrefix("On")) continue;
            if (Transliterates(r.target, word) && (c.sem.HasPrefix("VPl") || NamePerson(word))) return Said::None;
            if (r.target == ko) out = Said::Same;
            if (out == Said::None) out = Said::Noun;
        }
        return out;
    };
    for (std::size_t at = DecodeRune(key).size; at < key.size(); at += DecodeRune(key.substr(at)).size) {
        const Said head = said(key.substr(0, at), first);
        if (head == Said::None || NamePart(key.substr(0, at), "Wa")) continue;
        if (head == Said::Same || said(key.substr(at), second) == Said::Same) return true;
    }
    return false;
}

// Whether key is a base person noun with 様 or さま (魔王様, 姫様): a title, not a name. A
// pronoun (俺様) or a noun with a person sense (アキラ様) is no title.
bool Snapshot::TitleKey(std::string_view key) const {
    for (const std::string_view h : {std::string_view("様"), std::string_view("さま")}) {
        if (key.size() <= h.size() || !key.ends_with(h)) continue;
        bool role = false, person = false;
        for (const Record& r : base_.Records(key.substr(0, key.size() - h.size()))) {
            const SemCodes& sem = r.codes->sem;
            person = person || sem.HasPrefix("QPN") || sem.HasCode("QPN");
            role = role || ((sem.HasCode("VHn") || sem.HasCode("UAq")) && !r.codes->partText.starts_with("N12") &&
                            !r.codes->partText.starts_with("I12"));
        }
        return role && !person;
    }
    return false;
}

// Whether the name key s[:n], katakana of two or more characters, is followed by an
// honorific and is a person name (PersonName).
bool Snapshot::AddressedName(std::string_view s, std::size_t n) const {
    const std::string_view key = s.substr(0, n);
    return RuneCount(key) >= 2 && !AnyRune(key, [](char32_t r) { return !IsKatakana(r); }) &&
           HasPrefixIn(s.substr(n), internal::kNameHonorifics) && !PersonName(key).empty();
}

// How the name key s[:n] reads where it stands alone: one kanji that no other dictionary has, with a person row of
// two syllables or more first, no old form, and no kanji, Latin letter or digit right before it (before: the text
// before s in its token) nor a kanji after it (路電, Ａ棟 keep the readings of the character). A common noun row of
// two syllables or more whose Korean is no person row's makes it that noun (栞 책갈피, 宵 초저녁; LoneNoun); a noun row
// that is only the name's sound makes it the person (筧 카케이: LonePerson), the reading of the character being no word.
Snapshot::LoneKind Snapshot::LoneKanjiName(std::string_view s, std::size_t n, std::string_view before) const {
    const std::string_view key = s.substr(0, n);
    if (RuneCount(key) != 1 || !text::IsKanji(FirstRune(key)) || FirstRune(key) == U'々' || NumeralKey(key) || BaseWord(key) ||
        !NamePerson(key)) {
        return LoneKind::None;
    }
    if (!before.empty()) {
        const char32_t prev = DecodeLastRune(before).cp;
        if (text::IsKanji(prev) || (prev >= U'0' && prev <= U'9') || (prev >= U'A' && prev <= U'Z') || (prev >= U'a' && prev <= U'z') ||
            (prev >= U'０' && prev <= U'９') || (prev >= U'Ａ' && prev <= U'Ｚ') || (prev >= U'ａ' && prev <= U'ｚ')) {
            return LoneKind::None;
        }
    }
    if (n < s.size() && text::IsKanji(FirstRune(s.substr(n)))) return LoneKind::None;
    if (OldForm(key)) return LoneKind::None;
    std::vector<std::string_view> persons;
    bool named = false, first = true;
    for (const Record& r : names_.Records(key)) {
        if (r.codes == nullptr || !r.codes->sem.HasPrefix("QPN")) continue;
        if (first) named = Syllables(r.target) >= 2;
        first = false;
        persons.push_back(r.target);
    }
    if (!named) return LoneKind::None;
    bool noun = false, sound = false;
    for (const Record& r : names_.Records(key)) {
        if (!LoneRow(r)) continue;
        (std::find(persons.begin(), persons.end(), r.target) == persons.end() ? noun : sound) = true;
    }
    return noun ? LoneKind::Noun : sound ? LoneKind::Person : LoneKind::None;
}

bool Snapshot::OldForm(std::string_view key) const {
    // An old form reads as its new form (寶 宝). The class is builtin, so the index is built once.
    static const std::vector<std::string_view> forms = [] {
        std::vector<std::string_view> out;
        for (const std::string_view pair : ClassMembers(HDTRANS_CLASS("spelling.old-form"))) {
            if (const std::size_t eq = pair.find('='); eq != std::string_view::npos && eq > 0) out.push_back(pair.substr(0, eq));
        }
        std::sort(out.begin(), out.end());
        return out;
    }();
    return std::binary_search(forms.begin(), forms.end(), key);
}

// The name senses that take part in a lookup of text and whose key prefixes text,
// longer keys first, as entries marked nameLayer. owned are the plain entries of
// text.
void Snapshot::NameEntries(std::string_view text, LookupMode mode, const LookupContext& ctx,
                           const std::vector<const UserEntry*>& owned, std::vector<UserEntry>& out) const {
    if (names_.Len() == 0 || !AcceptsTag(mode, 'N')) return;
    struct Match {
        int k;
        std::size_t n;
        bool marked = false;
    };
    std::vector<Match> matches;
    names_.Prefixes(text, [&](int k, std::size_t n) { matches.push_back({k, n}); });
    // A key written with the title marks that follow the text in its line (けいおん! for けいおん
    // before ！) reads the text, without the marks, which the translation takes from the text.
    if (const int k = MarkedKey(text, ctx.after); k >= 0 && !BaseWord(text) && !InflectedKey(text, base_)) {
        matches.push_back({k, text.size(), true});
    }
    for (auto m = matches.rbegin(); m != matches.rend(); ++m) {
        const std::string_view key = text.substr(0, m->n);
        const Respelling* sp = Place(key);
        // A key that takes part only as confirmed (by the registry or a cue in the
        // line) is a person's name: its place senses stay out.
        bool person = false, cued = false;
        LoneKind lone = LoneKind::None;
        // Whether the row of a full name takes the place of its two parts, and so their spelling: only FullNameClose lets it
        // in, here or, where the kana of the key goes on with no particle, in the word stage (KanaBounded).
        const std::string_view after = text.substr(m->n);
        bool whole = !after.empty() && IsHiragana(DecodeLastRune(key).cp) && IsHiragana(FirstRune(after)) &&
                     StartsWithMember(HDTRANS_CLASS("particle.verb-boundary"), after) == 0 && FullNameClose(text, m->n, ctx.before).value_or(0) > 0;
        if (!m->marked && !StrongName(text, m->n) && !AddressedName(text, m->n) && !KanaTitle(text, m->n, ctx.after, m->k)) {
            person = true;
            if (!ctx.confirmed || ctx.confirmed->find(key) == ctx.confirmed->end()) {
                // A cued name no dictionary word spells takes part (まるゆです, 凛); other cued keys
                // have their dictionary senses, which the constraint rules replace.
                cued = (PersonCue(key, text.substr(m->n)) && CuedKey(key)) ||
                       (ctx.cued && ctx.cued->find(key) != ctx.cued->end() && !BaseWord(key));
                // A lone kanji of LoneKanjiName takes its common noun rows (栞 책갈피) or its person rows (筧 카케이).
                if (!cued) lone = LoneKanjiName(text, m->n, ctx.before);
                if (!cued && lone == LoneKind::None) {
                    const std::optional<std::size_t> close = FullNameClose(text, m->n, ctx.before);
                    whole = close && StrongName(text, m->n, close);
                    if (!whole) continue;
                }
            }
        }
        if (std::any_of(owned.begin(), owned.end(), [key](const UserEntry* e) { return e->key == key; })) continue;
        // A confirmed key with a person row before an honorific is that person: its rows of other kinds stay out
        // (宵君 요이 군, where the noun row 초저녁 would leave 君 to the pronoun).
        const bool personOnly = person && lone == LoneKind::None && PersonCue(key, text.substr(m->n)) && NamePerson(key);
        const auto from = static_cast<std::ptrdiff_t>(out.size());
        const auto words = whole ? FullNameOfParts(key) : std::pair<std::string_view, std::string_view>();
        names_.EachRecord(m->k, [&](const Record& r) {
            const bool isPerson = r.codes->sem.HasPrefix("QPN");
            const PartCode p = r.codes->part;
            if (p.Empty() || !AcceptsTag(mode, p.Tag()) || ((cued || whole) && !isPerson) || (lone == LoneKind::Noun && !LoneRow(r)) ||
                ((personOnly || lone == LoneKind::Person) && !isPerson) ||
                (person && !isPerson && internal::PlaceSense(r.codes->sem))) {
                return true;
            }
            UserEntry& e = out.emplace_back();
            e.key = key;
            e.target = whole ? SpelledByParts(key, r.target) : Respelled(sp, ctx.persons, key, r);
            if (m->marked) {
                std::string_view t = e.target;
                while (!t.empty() && TitleMark(DecodeLastRune(t).cp)) t.remove_suffix(DecodeLastRune(t).size);
                while (!t.empty() && t.back() == ' ') t.remove_suffix(1);
                if (!t.empty()) e.target.resize(t.size());
            }
            e.codes = r.codes->asPlain;
            e.file = -2;
            e.line = r.id;
            e.name = isPerson;
            e.nameLayer = true;
            // Of several rows of a full name the one that its parts read comes first.
            if (whole && NameWords(key, r.target) == words) std::rotate(out.begin() + from, out.end() - 1, out.end());
            return true;
        });
    }
}

}  // namespace hdTrans::dict
