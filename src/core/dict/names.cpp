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
#include "core/dict/classes.h"
#include "core/dict/runes.h"
#include "core/dict/snapshot.h"
#include "core/text/hangul.h"
#include "core/text/kana.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"
#include "core/word/conjugation.h"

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

namespace {

// Whether hiragana after a stem of codes goes on as a form of it: an ending of its conjugation (繁る, 繁って, but
// 和繁なら, 和繁っ！), what follows the continuative of an ichidan verb, an ending of an adjective in い (近さ, 近そう; not
// 近さん, 近みたい) or the な of one in な (静かな; not なの, なんて, など; spec LEX-8483).
bool InflectsWith(const Codes& codes, std::string_view after) {
    static constexpr std::array<std::string_view, 24> kIchidan = {"たい", "たく", "たが", "たり", "なが", "なさ", "ない", "なか",
                                                                 "なく", "なけ", "なき", "ぬ",   "そう", "やす", "にく", "すぎ",
                                                                 "つつ", "ちゃ", "とく", "ます", "ませ", "まし", "れる", "れた"};
    static constexpr std::array<std::string_view, 15> kAdjective = {"い", "く", "かっ", "かろ", "け", "さ", "み", "そう",
                                                                   "すぎ", "め", "げ", "がっ", "がる", "がり", "き"};
    static constexpr std::array<std::string_view, 12> kNoForm = {"しか", "さん", "さえ", "みたい", "なら", "らしい",
                                                                "らしく", "らしか", "たち", "くらい", "くだ", "くれ"};
    const std::string_view part = codes.partText;
    if (part.empty() || HasPrefixIn(after, kNoForm)) return false;
    if (part.size() != 4) return true;
    // The second character of the part code: 4 a verb, 7 an adjective in い, 8 and 9 one in な.
    if (part[1] == '7') return HasPrefixIn(after, kAdjective);
    if (part[1] == '8' || part[1] == '9') {
        if (!after.starts_with("な")) return false;
        const char32_t next = FirstRune(after.substr(std::string_view("な").size()));
        return next != U'の' && next != U'ん' && next != U'ど' && next != U'！' && next != U'。';
    }
    if (part[1] != '4') return true;
    const int kind = part[3] - '0';
    bool ichidan = false;
    for (int branch = 0; branch < word::kConjugationBranches; branch++) {
        const std::string_view form = word::Conjugation(kind, branch);
        ichidan = ichidan || (branch == 0 && form == "る" && word::Conjugation(kind, 7) == "て");
        if (!form.empty() && form.find_first_of("(X") == std::string_view::npos && after.starts_with(form)) return true;
    }
    return ichidan && HasPrefixIn(after, kIchidan);
}

}  // namespace

// Whether the name key s[:n] is not a word of the base dictionary: the base and user
// dictionaries have no sense with it nor, for katakana, with its hiragana spelling
// (アレ, イク); it is not a single character, a number (CountedKey), hiragana only, a phrase
// or a title (TitleKey); no
// base word other than a verb starts inside it and ends after it (宇宙機 in
// 宇宙機関); and no verb or adjective stem starts inside it, ends with it and is
// followed by hiragana other than a name follower (子来 in 子来た, 家近 in 家近い,
// but not 翔太 in 翔太くん).
bool Snapshot::StrongName(std::string_view s, std::size_t n) const {
    const std::string_view key = s.substr(0, n);
    if (RuneCount(key) == 1 || NumeralKey(key) || CountedKey(key) || !AnyRune(key, [](char32_t r) { return !IsHiragana(r); }) ||
        BaseWord(key) || BaseWord(HiraganaOf(key)) || PhraseKey(key) || TitleKey(key)) {
        return false;
    }
    const std::string_view after = s.substr(n);
    const bool inflected = IsHiragana(FirstRune(after)) && !HasPrefixIn(after, kNameFollowers);
    // A person's name before hiragana that is no form of its last stem stays the name (和繁なら, 和繁っ！); any other
    // name gives way to the stem.
    const bool person = inflected && NamePerson(key);
    for (std::size_t i = 0; i < key.size();) {
        const std::size_t at = i;
        i += DecodeRune(key.substr(i)).size;
        if (at == 0) continue;
        bool crosses = false, stem = false, longer = false;
        base_.Prefixes(s.substr(at), [&](int k, std::size_t l) {
            base_.EachRecord(k, [&](const Record& r) {
                const PartCode p = r.codes->part;
                if (p.Empty()) return true;
                crosses = crosses || (at + l > n && !p.TagIn("MSTUV")) ||
                          (at + l == n && p.TagIn("MHG") && inflected && (!person || InflectsWith(*r.codes, after)));
                stem = stem || (at + l == n && p.TagIn("MHG"));
                longer = longer || (at + l > n && p.TagIn("MHG"));
                return true;
            });
        });
        if (crosses || (person && stem && longer)) return false;
    }
    return true;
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

// Whether after, all its kanji, is a given name of the name layer and no word of the dictionary, right after the surname
// key: the two are one person's name (粂悠真; spec LEX-8484).
bool Snapshot::GivenAfter(std::string_view key, std::string_view after) const {
    std::size_t end = 0;
    while (end < after.size() && text::IsKanji(FirstRune(after.substr(end)))) end += DecodeRune(after.substr(end)).size;
    const std::string_view given = after.substr(0, end);
    const auto has = [&](std::string_view k, std::string_view part) {
        const std::vector<Record> rows = names_.Records(k);
        return std::any_of(rows.begin(), rows.end(), [&](const Record& r) {
            return r.codes != nullptr && r.codes->sem.HasCode("QPN") && r.codes->gram.HasCode(part);
        });
    };
    const std::vector<Record> words = base_.Records(given);
    const bool word = std::any_of(words.begin(), words.end(), [](const Record& r) { 
        return r.codes == nullptr || !(r.codes->sem.HasPrefix("QPN") || internal::PlaceSense(r.codes->sem));
    });
    return RuneCount(given) >= 2 && !word && has(given, "Wb") && has(key, "Wa");
}

// How the name key s[:n] reads where it stands alone: one kanji that no other dictionary has, with a person row of
// two syllables or more first, no old form, and no kanji, Latin letter or digit right before it (before: the text
// before s in its token) nor a kanji after it (路電, Ａ棟 keep the readings of the character)
// but a given name (GivenAfter). A common noun row of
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
    const bool given = GivenAfter(key, s.substr(n));
    if (!given && n < s.size() && text::IsKanji(FirstRune(s.substr(n)))) return LoneKind::None;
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
    if (given) return LoneKind::Person;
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
        if (!m->marked && !StrongName(text, m->n) && !AddressedName(text, m->n) && !KanaTitle(text, m->n, ctx.after, m->k)) {
            person = true;
            if (!ctx.confirmed || ctx.confirmed->find(key) == ctx.confirmed->end()) {
                // A cued name no dictionary word spells takes part (まるゆです, 凛); other cued keys
                // have their dictionary senses, which the constraint rules replace.
                cued = (PersonCue(key, text.substr(m->n)) && CuedKey(key)) ||
                       (ctx.cued && ctx.cued->find(key) != ctx.cued->end() && !BaseWord(key));
                // A lone kanji of LoneKanjiName takes its common noun rows (栞 책갈피) or its person rows (筧 카케이).
                if (!cued) lone = LoneKanjiName(text, m->n, ctx.before);
                if (!cued && lone == LoneKind::None) continue;
            }
        }
        if (std::any_of(owned.begin(), owned.end(), [key](const UserEntry* e) { return e->key == key; })) continue;
        // A confirmed key with a person row before an honorific is that person: its rows of other kinds stay out
        // (宵君 요이 군, where the noun row 초저녁 would leave 君 to the pronoun).
        const bool personOnly = person && lone == LoneKind::None && PersonCue(key, text.substr(m->n)) && NamePerson(key);
        names_.EachRecord(m->k, [&](const Record& r) {
            const bool isPerson = r.codes->sem.HasPrefix("QPN");
            const PartCode p = r.codes->part;
            if (p.Empty() || !AcceptsTag(mode, p.Tag()) || (cued && !isPerson) || (lone == LoneKind::Noun && !LoneRow(r)) ||
                ((personOnly || lone == LoneKind::Person) && !isPerson) ||
                (person && !isPerson && internal::PlaceSense(r.codes->sem))) {
                return true;
            }
            UserEntry& e = out.emplace_back();
            e.key = key;
            e.target = Respelled(sp, ctx.persons, key, r);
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
            return true;
        });
    }
}

}  // namespace hdTrans::dict
