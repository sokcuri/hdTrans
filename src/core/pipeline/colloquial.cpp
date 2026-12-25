#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/dict/classes.h"
#include "core/pipeline/protect.h"
#include "core/pipeline/restore.h"
#include "core/pipeline/runes.h"
#include "core/pipeline/sound.h"
#include "core/word/conjugation.h"

namespace hdTrans::pipeline::internal {

namespace {

// The small tsu in hiragana and katakana.
constexpr std::u32string_view kTsu = U"っッ";

bool In(char32_t r, std::u32string_view set) { return set.find(r) != std::u32string_view::npos; }

bool IsSmallVowel(char32_t r) { return In(r, U"ぁぃぅぇぉ"); }

bool HasKanji(std::u32string_view s) { return std::any_of(s.begin(), s.end(), IsKanjiRune); }

bool SpelledTail(std::u32string_view text);

// Whether text is one of words.
bool In(std::u32string_view text, std::initializer_list<std::u32string_view> words) {
    for (const std::u32string_view w : words) {
        if (text == w) return true;
    }
    return false;
}

constexpr std::u32string_view kVowelRows[5] = {
    U"アァカガサザタダナハバパマヤャラワ",
    U"イィキギシジチヂニヒビピミリ",
    U"ウゥクグスズツヅヌフブプムユュル",
    U"エェケゲセゼテデネヘベペメレ",
    U"オォコゴソゾトドノホボポモヨョロヲ",
};

// The vowel row of a hiragana, -1 for none.
int HiraganaVowel(char32_t r) {
    if (!IsHiraganaRune(r)) return -1;
    for (int v = 0; v < 5; v++) {
        if (In(r + 0x60, kVowelRows[v])) return v;
    }
    return -1;
}

// The kana that may follow a verb stem in a conjugation.
constexpr std::u32string_view kConjKana = U"かきくけこがぎぐげごさしすせそたちつてとなにぬねのばびぶべぼまみむめもらりるれろわいうえおっん";

// The small and plain vowel kana by vowel row.
constexpr char32_t kEmphasisVowels[5][2] = {{U'ぁ', U'あ'}, {U'ぃ', U'い'}, {U'ぅ', U'う'}, {U'ぇ', U'え'}, {U'ぉ', U'お'}};

// The longest dictionary keys rewriteEmphasis looks for, in characters.
constexpr size_t kMaxKeyRunes = 12;

// Whether r lengthens the syllable before it as a mark (ー, ～).
bool IsDash(char32_t r) { return r == U'ー' || r == U'～'; }

class Emphasis {
public:
    Emphasis(const LineContext& ctx, const dict::Snapshot& snap) : ctx_(ctx), snap_(snap) {}

    // The tags of the keys spelled s. A syllable and the vowel that draws it out (けぇ) is no
    // word as the ending of an end row there: 逆転負けぇえぇッ is 負け drawn out, not the けぇ of
    // 書くけぇ.
    std::string Tags(std::u32string_view s) const {
        const bool drawn = s.size() == 2 && HiraganaVowel(s[0]) >= 0 && HiraganaVowel(s[0]) == HiraganaVowel(s[1]) &&
                           (IsSmallVowel(s[1]) || IsSmallVowel(s[1] - 1));
        return KeyTags(EncodeText(s), ctx_, snap_, !drawn);
    }

    // Whether the first sense of the key s names a person (じいさん 할아버지, にいちゃん 형; not
    // こうくん 교훈).
    bool PersonFirst(std::u32string_view s) const {
        const std::string key = EncodeText(s);
        for (const dict::Candidate& c : snap_.RetrieveRecords(key, dict::LookupMode::General)) {
            if (c.codes != nullptr && !c.codes->part.Empty()) return c.codes->sem.HasCode("VHn");
        }
        return false;
    }

    // Whether the name layer has s as a person.
    bool NamesPerson(std::u32string_view s) const {
        for (const dict::Record& rec : snap_.NameRecords(EncodeText(s))) {
            if (rec.codes != nullptr && rec.codes->sem.Text().starts_with("QPN")) return true;
        }
        return false;
    }

    // Whether s is a noun of the dictionary or a person of the name layer.
    bool NounOrPerson(std::u32string_view s) const {
        if (Tags(s).find('N') != std::string::npos) return true;
        for (const dict::Record& rec : snap_.NameRecords(EncodeText(s))) {
            if (rec.codes != nullptr && rec.codes->sem.Text().starts_with("QPN")) return true;
        }
        return false;
    }

    // The length of the longest dictionary key (base or plain) that starts rs.
    size_t LongestKey(std::u32string_view rs) const {
        for (size_t n = std::min(rs.size(), kMaxKeyRunes); n > 0; n--) {
            if (!Tags(rs.substr(0, n)).empty()) return n;
        }
        return 0;
    }

    // The length of the longest word of the dictionary that starts rs, and the part tags of the words of that length.
    // A run of hiragana also takes the kana spellings of kanji words (とうさん 父さん).
    size_t LongestWord(std::u32string_view rs, std::string& tags) const {
        size_t best = LongestKey(rs);
        tags = best > 0 ? Tags(rs.substr(0, best)) : std::string();
        size_t kana = 0;
        while (kana < rs.size() && IsHiraganaRune(rs[kana])) kana++;
        rs = rs.substr(0, kana);
        const std::string text = EncodeText(rs.substr(0, std::min(rs.size(), kMaxKeyRunes)));
        for (const dict::Candidate& c : snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup).list) {
            const size_t n = text::RuneCount(c.source);
            if (n < best || c.codes == nullptr || c.codes->part.Empty()) continue;
            if (n > best) tags.clear();
            best = n;
            tags += c.codes->part.Tag();
        }
        return best;
    }

    // How far (exclusive) the dictionary keys extend in rs that start at a word start
    // between from and at: the start of a run of kana and kanji, a kanji, or the
    // character before at. A key that starts at a hiragana before at inside a run counts
    // only when it reaches loneEnd.
    size_t Reach(std::u32string_view rs, size_t from, size_t at, size_t loneEnd = 0) const {
        size_t far = 0;
        for (size_t j = from; j < at; j++) {
            const bool inside = j > 0 && IsHiraganaRune(rs[j]) && (IsHiraganaRune(rs[j - 1]) || IsKanjiRune(rs[j - 1]));
            if (inside && j != at - 1) continue;
            const size_t end = j + LongestKey(rs.substr(j));
            if (inside && end < loneEnd) continue;
            far = std::max(far, end);
        }
        return far;
    }

    // Whether a key with a tag of tags ends at character at of rs and starts at or
    // after from, at the start of a run of kana and kanji, after a て form or with a
    // kanji.
    bool StemTagged(std::u32string_view rs, size_t from, size_t at, std::string_view tags) const {
        for (size_t j = from; j < at; j++) {
            if (j > 0 && (IsHiraganaRune(rs[j - 1]) || IsKanjiRune(rs[j - 1])) && !In(rs[j - 1], U"てで") &&
                !HasKanji(rs.substr(j, at - j))) {
                continue;
            }
            if (Tags(rs.substr(j, at - j)).find_first_of(tags) != std::string::npos) return true;
        }
        return false;
    }

    // A verb or adjective stem key that ends at character at of rs and starts in the
    // word before it.
    bool StemEnds(std::u32string_view rs, size_t from, size_t at) const { return StemTagged(rs, from, at, "MH"); }

    // Whether the longest key that ends at character at of rs and starts at or after from
    // is a verb or adjective stem and no noun (痛, not 提督).
    bool EndsInStem(std::u32string_view rs, size_t from, size_t at) const {
        for (size_t j = from; j < at; j++) {
            const std::string tags = Tags(rs.substr(j, at - j));
            if (!tags.empty()) return tags.find_first_of("MH") != std::string::npos && tags.find('N') == std::string::npos;
        }
        return false;
    }

    // An adjective stem of two or more characters that ends at character at of rs and
    // starts at or after from (こわ in こわ～い).
    bool AdjectiveStemBefore(std::u32string_view rs, size_t from, size_t at) const {
        for (size_t j = from; j + 2 <= at; j++) {
            if (Tags(rs.substr(j, at - j)).find('H') != std::string::npos) return true;
        }
        return false;
    }

    // A verb or adjective stem of three or more characters that ends at character at
    // of rs and starts at or after from (うるさ in うるさ～い).
    bool LongStem(std::u32string_view rs, size_t from, size_t at) const {
        for (size_t j = from; j + 3 <= at; j++) {
            if (Tags(rs.substr(j, at - j)).find_first_of("MH") != std::string::npos) return true;
        }
        return false;
    }

    // A dictionary key of two or more characters, or with a kanji, that ends at
    // character at of rs and starts at or after from, and no key of the sound lexicon
    // that does (どしゃ). An ending that starts with the dictionary ending of しまう (うよ of
    // 食べちゃうよ) ends a word only after a contraction of stem.contracted-shimau (not 歌うよ).
    bool WordEnds(std::u32string_view rs, size_t from, size_t at) const {
        const std::string_view shimauEnd = word::Conjugation(word::kKindWa, 0);
        bool word = false;
        for (size_t j = from; j < at; j++) {
            if (LexiconKey(ToKatakana(rs.substr(j, at - j)), ctx_.extraBuiltin)) return false;
            if (at - j < 2 && !IsKanjiRune(rs[j])) continue;
            const std::string tags = Tags(rs.substr(j, at - j));
            const bool contracted = tags.find_first_not_of('S') == std::string::npos && EncodeText(rs.substr(j, 1)) == shimauEnd;
            word = word || (!tags.empty() && (!contracted || (j >= 2 && dict::InClass(HDTRANS_CLASS("stem.contracted-shimau"), EncodeText(rs.substr(j - 2, 2))))));
        }
        return word;
    }

    // Whether a dictionary key of min or more characters, a kana spelling included, is the
    // text from a word start between from and at - 1 to at with tail after it (せんせ + い).
    bool WordWithEnds(std::u32string_view rs, size_t from, size_t at, std::u32string_view tail, size_t min = 2) const {
        for (size_t j = from; j + 1 < at; j++) {
            if (at - j + tail.size() < min) break;
            if (j > 0 && (IsHiraganaRune(rs[j - 1]) || IsKanjiRune(rs[j - 1]))) continue;
            std::u32string w(rs.substr(j, at - j));
            w += tail;
            const std::string key = EncodeText(w);
            const dict::Candidates rd = snap_.GetWordInfo(key, dict::LookupMode::General, ctx_.lookup);
            for (const dict::Candidate& c : rd.list) {
                if (c.source.size() == key.size()) return true;
            }
        }
        return false;
    }

    // How far (exclusive) the dictionary keys, kana spellings included, extend in rs that
    // start at a word start between from and at.
    size_t KanaReach(std::u32string_view rs, size_t from, size_t at) const {
        size_t far = 0;
        for (size_t j = from; j < at; j++) {
            if (j > 0 && (IsHiraganaRune(rs[j - 1]) || IsKanjiRune(rs[j - 1]))) continue;
            const std::string text = EncodeText(rs.substr(j, std::min(rs.size() - j, kMaxKeyRunes)));
            const dict::Candidates rd = snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup);
            for (const dict::Candidate& c : rd.list) far = std::max(far, j + text::RuneCount(c.source));
        }
        return far;
    }

    // Whether key is a name: a record of the name layer with a person's sense (QPN), with
    // anyName any record of the name layer, or a candidate of the name layer or with a
    // person's sense that is exactly key.
    bool NameKey(std::u32string_view key, bool anyName = false) const {
        const std::string text = EncodeText(key);
        for (const dict::Record& r : snap_.NameRecords(text)) {
            if (anyName || (r.codes != nullptr && r.codes->sem.Contains("QPN"))) return true;
        }
        const dict::Candidates rd = snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup);
        for (const dict::Candidate& c : rd.list) {
            if (c.source.size() != text.size()) continue;
            if ((c.user != nullptr && c.user->nameLayer) || (c.codes != nullptr && c.codes->sem.Contains("QPN"))) return true;
        }
        return false;
    }

    // The longest key at rs[p:] other than a name, kana spellings included, in characters,
    // and whether a key of that length is a verb or adjective stem.
    size_t WordAt(std::u32string_view rs, size_t p, bool& stem) const {
        const std::string text = EncodeText(rs.substr(p, std::min(rs.size() - p, kMaxKeyRunes)));
        const dict::Candidates rd = snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup);
        size_t best = 0;
        stem = false;
        for (const dict::Candidate& c : rd.list) {
            if (c.user != nullptr && c.user->nameLayer) continue;
            if (c.codes != nullptr && c.codes->sem.Contains("QPN")) continue;
            const size_t n = text::RuneCount(c.source);
            const bool s = c.codes != nullptr && (c.codes->part.Tag() == 'M' || c.codes->part.Tag() == 'H');
            if (n > best) {
                best = n;
                stem = s;
            } else if (n == best) {
                stem = stem || s;
            }
        }
        return best;
    }

    // Whether the dictionary reads all of w as words: keys other than names and single
    // particles one after the other, the last of them a verb or adjective stem before its
    // ending or followed by a particle (どんなかんじ, あげる, ふざけないで, いいけど); a
    // lengthening at the end is left out (しゅつげきぃ).
    bool ReadsAll(std::u32string_view w) const {
        w = Undrawn(w);
        for (size_t p = 0; p < w.size();) {
            if (const Reading r = ReadWord(w, p); r != Reading::On) return r == Reading::Whole;
        }
        return true;
    }

    // w without the lengthening at its end (しゅつげきぃ, おはよ～), which ReadsAll leaves out.
    static std::u32string_view Undrawn(std::u32string_view w) {
        while (!w.empty() && In(w.back(), U"ぁぃぅぇぉっーッ～")) w.remove_suffix(1);
        return w;
    }

    // One step of ReadsAll at character p < w.size() of w, which has no lengthening at its end: On past a word
    // (p moves behind it), or whether the rest of w is read. Reads at most kMaxKeyRunes characters from p and
    // whether w ends there.
    enum class Reading : uint8_t { On, Whole, Not };
    Reading ReadWord(std::u32string_view w, size_t& p) const {
        bool stem = false;
        const size_t n = WordAt(w, p, stem);
        if (n >= 2 || (n == 1 && IsKanjiRune(w[p]))) {
            if (stem) return Reading::Whole;
            p += n;
            return Reading::On;
        }
        if (n == 1 && stem) return Reading::Whole;  // し + てたら, し + よっか
        if (In(w[p], U"にをがはもでとのへや")) {  // a particle: 誰にしよっか
            p++;
            return Reading::On;
        }
        return SpelledTail(w.substr(p)) || In(w.substr(p), {U"けど", U"な", U"わ", U"ぞ", U"さ"}) ? Reading::Whole : Reading::Not;
    }

    // Whether a key of a dictionary or of the name layer that starts text is longer than past characters of
    // kana (three bytes each); true also where a lookup may find one by other means.
    bool MayPass(std::string_view text, size_t past) const {
        return !ctx_.lookup.after.empty() || snap_.KeyPast(text, 3 * past, ctx_.lookup);
    }

    // No key has more characters than this.
    size_t LongestKeyRunes() const { return std::max(kMaxKeyRunes, snap_.LongestKey(ctx_.lookup)); }

    // Whether keys other than names read the run of kana and kanji before character at of
    // rs (ReadsFrom), from its start or, when the run is longer than twelve characters, from
    // some character of its last twelve (だめ, す+るか, …場所で一緒は嫌+だな, い+こ; not ぎや,
    // うりゃ, ひ+ぃや, の alone).
    bool ReadsTo(std::u32string_view rs, size_t at) const {
        size_t p = at;
        while (p > 0 && at - p <= kMaxKeyRunes && (IsHiraganaRune(rs[p - 1]) || IsKanjiRune(rs[p - 1]))) p--;
        if (at - p <= kMaxKeyRunes) return p < at && ReadsFrom(rs.substr(p, at - p));
        for (p = at - kMaxKeyRunes; p < at; p++) {
            if (In(rs[p], U"ぁぃぅぇぉゃゅょっんー")) continue;
            if (ReadsFrom(rs.substr(p, at - p))) return true;
        }
        return false;
    }

    // Whether w reads as a key of two or more characters, with a kanji, or a verb or
    // adjective stem with its ending, then keys or the kana of particles and endings.
    bool ReadsFrom(std::u32string_view w) const {
        for (size_t k = 0; k < w.size();) {
            bool stem = false;
            size_t n = std::min(WordAt(w, k, stem), w.size() - k);
            if (k == 0 && n < 2 && !IsKanjiRune(w[0]) && !stem) return false;
            // A stem of one kana goes on with its ending (い+こ; not ひ+ぃや, の alone).
            if (k == 0 && n == 1 && !IsKanjiRune(w[0]) &&
                (w.size() == 1 || !In(w[1], U"っってただでるろれなかけばうくぐすつぬぶむ"))) {
                return false;
            }
            if (n == 0) {
                if (!In(w[k], U"ってただでるろよぞぜかなねのわさいくければうこそ")) return false;
                n = 1;
            }
            k += n;
        }
        return true;
    }

    // Whether a common noun or a word other than a noun, not a name, is exactly key (マジ,
    // ゴミ; not the 백합 of ユリ, a noun of class N130 like the names).
    bool CommonWordKey(std::u32string_view key) const {
        const std::string text = EncodeText(key);
        const dict::Candidates rd = snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup);
        for (const dict::Candidate& c : rd.list) {
            if (c.source.size() != text.size() || (c.user != nullptr && c.user->nameLayer) || c.codes == nullptr) continue;
            if (c.codes->sem.Contains("QPN") || c.codes->partText.starts_with("N13")) continue;
            return true;
        }
        return false;
    }

    // The end (exclusive) of the longest key other than a name, kana spellings included, that
    // starts at character p of rs.
    size_t KeyEnd(std::u32string_view rs, size_t p) const {
        bool stem = false;
        return p + WordAt(rs, p, stem);
    }

    // The end (exclusive) of the longest key at character p of rs other than a name or a kana
    // spelling, and whether every sense of that length is a verb or adjective stem.
    size_t PlainKeyEnd(std::u32string_view rs, size_t p, bool& stemOnly) const {
        const std::string text = EncodeText(rs.substr(p, std::min(rs.size() - p, kMaxKeyRunes)));
        size_t best = 0;
        stemOnly = false;
        for (const dict::Candidate& c : snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup).list) {
            if (c.user != nullptr && (c.user->nameLayer || c.user->kana)) continue;
            if (c.codes != nullptr && c.codes->sem.Contains("QPN")) continue;
            const size_t n = text::RuneCount(c.source);
            const bool stem = c.codes != nullptr && (c.codes->part.Tag() == 'M' || c.codes->part.Tag() == 'H');
            if (n > best) {
                best = n;
                stemOnly = stem;
            } else if (n == best) {
                stemOnly = stemOnly && stem;
            }
        }
        return p + best;
    }

    // The end (exclusive) of the longest reading at character p of rs: a key as KeyEnd, or a
    // verb or adjective stem of two or more characters or with a kanji and ending rows one after
    // the other (いただ+きます, 寒+く+ない).
    size_t ReadEnd(std::u32string_view rs, size_t p) const {
        size_t far = KeyEnd(rs, p);
        std::vector<size_t> ends;
        for (size_t k = p + 1; k < rs.size() && k - p <= kMaxKeyRunes; k++) {
            if (k - p < 2 && !IsKanjiRune(rs[p])) continue;
            const std::string tags = Tags(rs.substr(p, k - p));
            if (tags.find_first_of("MH") != std::string::npos) ends.push_back(k);
        }
        for (int round = 0; round < 3 && !ends.empty(); round++) {
            std::vector<size_t> next;
            for (const size_t k : ends) {
                const std::string text = EncodeText(rs.substr(k, std::min(rs.size() - k, kMaxKeyRunes)));
                for (const dict::LookupMode mode : {dict::LookupMode::VerbEnding, dict::LookupMode::AdjectiveEnding}) {
                    for (const dict::Candidate& c : snap_.GetWordInfo(text, mode, ctx_.lookup).list) {
                        const size_t q = k + text::RuneCount(c.source);
                        if (q == k || std::find(next.begin(), next.end(), q) != next.end()) continue;
                        far = std::max(far, q);
                        next.push_back(q);
                    }
                }
            }
            ends = std::move(next);
        }
        return far;
    }

    // Whether keys of two or more characters or with a kanji, other than names and verb or adjective
    // stems, kana spellings included, and the kana of particles read all of w one after the other
    // (君島+の, じゃ+ねえ+わ; not the stem おいし).
    bool ReadsAsWords(std::u32string_view w) const {
        std::vector<bool> to(w.size() + 1, false);
        to[0] = true;
        for (size_t p = 0; p < w.size(); p++) {
            if (!to[p]) continue;
            if (In(w[p], U"にをがはもでとのへやかよねわぞぜさな")) to[p + 1] = true;
            const std::string text = EncodeText(w.substr(p, std::min(w.size() - p, kMaxKeyRunes)));
            for (const dict::Candidate& c : snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup).list) {
                if (c.user != nullptr && c.user->nameLayer) continue;
                if (c.codes != nullptr && (c.codes->part.Tag() == 'M' || c.codes->part.Tag() == 'H')) continue;
                const size_t n = text::RuneCount(c.source);
                if ((n >= 2 || IsKanjiRune(w[p])) && p + n <= w.size()) to[p + n] = true;
            }
        }
        return to[w.size()];
    }

    // Whether s is an interjection: a key of the sound lexicon (ほら) or one the dictionary has as a noun (はい).
    static bool Interjection(std::u32string_view s, bool extra) {
        return LexiconKey(ToKatakana(s), extra) || dict::InClass(HDTRANS_CLASS("wrap.sentence-start"), EncodeText(s));
    }

    // Whether s, kana spellings included, is an adjective stem of the dictionary (class 7 or tag H) and no
    // name.
    bool AdjectiveKey(std::u32string_view s) const {
        const std::string text = EncodeText(s);
        for (const dict::Candidate& c : snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup).list) {
            if (c.source.size() != text.size() || c.codes == nullptr || (c.user != nullptr && c.user->nameLayer)) continue;
            if ((c.codes->part.ClassDigit() == '7' || c.codes->part.Tag() == 'H') && !c.codes->sem.Contains("QPN")) return true;
        }
        return false;
    }

    // Whether rs[from, to) is the て form of a verb of the dictionary, する or 来る (分かって, して, 来て).
    bool TeFormEnds(std::u32string_view rs, size_t from, size_t to) const {
        const std::u32string_view w = rs.substr(from, to - from);
        for (const std::u32string_view te : {U"して", U"来て"}) {
            if (w.ends_with(te)) return true;
        }
        const std::string text = EncodeText(w);
        for (const dict::Candidate& c : snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup).list) {
            if (c.codes == nullptr || c.codes->part.ClassDigit() != '4' || !text.starts_with(c.source) || c.source.size() == text.size()) continue;
            if (std::string_view(text).substr(c.source.size()) == word::Conjugation(c.codes->part.VerbKind(), 7)) return true;
        }
        return false;
    }

    // Whether w is a common noun or an adjectival noun of the dictionary (大変; names aside).
    bool NounOrAdjectivalNoun(std::u32string_view w) const {
        const std::string text = EncodeText(w);
        for (const dict::Candidate& c : snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup).list) {
            if (c.source.size() != text.size() || c.codes == nullptr || (c.user != nullptr && c.user->nameLayer)) continue;
            if (c.codes->sem.Contains("QPN") || c.codes->partText.starts_with("N13")) continue;
            if (c.codes->part.ClassDigit() == '1' || c.codes->part.ClassDigit() == '8') return true;
        }
        return false;
    }

    // Whether rs[from, to) is the continuative of a verb of the dictionary that differs from its て form
    // (行き 行って, 食い, やり; not 見 or 話し, whose continuative with て is the て form).
    bool PlainContinuativeEnds(std::u32string_view rs, size_t from, size_t to) const {
        const std::string text = EncodeText(rs.substr(from, to - from));
        for (const dict::Candidate& c : snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup).list) {
            if (c.codes == nullptr || c.codes->part.ClassDigit() != '4' || !text.starts_with(c.source)) continue;
            const int kind = c.codes->part.VerbKind();
            const std::string_view rest = std::string_view(text).substr(c.source.size());
            const std::string_view cont = word::Conjugation(kind, 10);
            if (!cont.empty() && rest == cont && word::Conjugation(kind, 7) != std::string(cont) + "て") return true;
        }
        return false;
    }

    // Whether rs[from, to) is the imperative of a verb of the dictionary (尽くせ, 待て).
    bool ImperativeEnds(std::u32string_view rs, size_t from, size_t to) const {
        const std::string text = EncodeText(rs.substr(from, to - from));
        for (const dict::Candidate& c : snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup).list) {
            if (c.codes == nullptr || c.codes->part.ClassDigit() != '4' || !text.starts_with(c.source) || c.source.size() == text.size()) continue;
            if (std::string_view(text).substr(c.source.size()) == word::Conjugation(c.codes->part.VerbKind(), 4)) return true;
        }
        return false;
    }

    // Whether w, kana spellings included, is an adjective stem (class 7 or tag H) or an adverb (class 3) of
    // the dictionary.
    bool AdverbOrAdjectiveKey(std::u32string_view w) const {
        const std::string text = EncodeText(w);
        for (const dict::Candidate& c : snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup).list) {
            if (c.source.size() != text.size() || c.codes == nullptr) continue;
            if (c.codes->part.ClassDigit() == '7' || c.codes->part.ClassDigit() == '3' || c.codes->part.Tag() == 'H') return true;
        }
        return false;
    }

    // Whether the dictionary reads w, an adjective stem with い, as something else: a particle or an
    // ending (くらい), the kana spelling of a word other than an adjective, or with verbs, in kana, the
    // continuative of a verb in う whose stem the adjective's is (おもい 思い; a clipped おもっ may be 思っ,
    // a fused おせえ is no 襲い).
    bool OtherReading(std::u32string_view w, bool verbs) const {
        const std::string text = EncodeText(w);
        for (const dict::Candidate& c : snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup).list) {
            if (c.codes == nullptr) continue;
            const char digit = c.codes->part.ClassDigit();
            if (c.source.size() == text.size() && (digit == '2' || digit == '5' || (c.user != nullptr && c.user->kana && digit != '7'))) {
                return true;
            }
            if (verbs && digit == '4' && !HasKanji(w) && text.substr(c.source.size()) == "い" &&
                word::Conjugation(c.codes->part.VerbKind(), 10) == "い") {
                return true;
            }
        }
        return false;
    }

    // Whether a key other than a name, kana spellings included, is exactly w.
    bool WordKey(std::u32string_view w) const {
        bool stem = false;
        return WordAt(w, 0, stem) == w.size();
    }

    // A final row ends the utterance, so it is no key before a word (みー 미~, but みーつけた).
    // Whether key is a key of the sound lexicon, not a lead of sound.quoted-lead (って), which is a
    // particle wherever it draws something out.
    static bool LexiconKey(std::u32string_view key, bool extra, bool beforeWord = false) {
        if (key.empty()) return false;
        for (const SoundRow& s : SoundRows(key[0], extra)) {
            if (s.key == key && !(s.final && beforeWord) && !QuotedLead(s)) return true;
        }
        return false;
    }
    static bool QuotedLead(const SoundRow& s) { return s.lead && dict::InClass(HDTRANS_CLASS("sound.quoted-lead"), EncodeText(s.key)); }

private:
    const LineContext& ctx_;
    const dict::Snapshot& snap_;
};

// A ー or ～ at character i that lengthens the volitional ending before it (いこー,
// やろー, しよー, 食べよー).
bool Volitional(std::u32string_view rs, size_t i) {
    if ((rs[i] != U'ー' && rs[i] != U'～') || i < 2) return false;
    const char32_t prev = rs[i - 1];
    if (In(prev, U"こごそぼ")) return true;
    if (prev == U'ろ') {
        const int v = HiraganaVowel(rs[i - 2]);
        return v != 1 && v != 3;  // やろー, 帰ろー; not the imperative やめろー, 見ろー
    }
    if (prev == U'よ') {
        // て or で ends an ichidan stem only after its kanji (捨てよー); after kana it is a て form
        // and よ the particle (連れていってよー, 見ててよー, 遊んでよー).
        if (In(rs[i - 2], U"てで") && (i < 3 || !IsKanjiRune(rs[i - 3]))) return false;
        return rs[i - 2] == U'し' || HiraganaVowel(rs[i - 2]) == 3;
    }
    return false;
}

// The end of the furthest key of the sound lexicon that starts between from and i, holds
// the mark at character i and goes past it (おーい, えーっと, くらいのちょこっと), and does
// not start inside a verb or adjective stem that ends at the mark (not the ゴォ inside すご
// of すごぉぉい) nor end in a final row before a word (not みーっ of みーっけ), or 0.
size_t SoundCoverEnd(const Emphasis& e, std::u32string_view rs, size_t from, size_t i, bool extra) {
    const std::u32string f = ToKatakana(rs);
    std::string units;
    size_t far = 0;
    for (size_t j = from; j < i; j++) {
        bool inStem = false;
        for (size_t k = from; k < j && !inStem; k++) {
            inStem = e.Tags(rs.substr(k, i - k)).find_first_of("MH") != std::string::npos;
        }
        if (inStem) continue;
        for (const SoundRow& s : SoundRows(f[j], extra)) {
            // Only a key that holds the mark counts: test it before matching, which may walk a long run.
            if (s.key.find(f[i]) == std::u32string::npos || Emphasis::QuotedLead(s)) continue;
            size_t end = 0;
            if (MatchSound(s, f, j, end, units) && end > i + 1 &&
                !(s.final && end < f.size() && (IsKatakanaRune(f[end]) || IsKanjiRune(f[end])))) {
                far = std::max(far, end);
            }
        }
    }
    return far;
}

// Text that starts with a familiar honorific, which follows a lengthened nickname
// (うーちゃん, ふーちゃん).
bool Nickname(std::u32string_view text) {
    for (const std::u32string_view h : {U"ちゃん", U"くん", U"たん", U"さん", U"さま", U"っち"}) {
        if (text.starts_with(h)) return true;
    }
    return false;
}

// A key of the sound lexicon that is the text from the start of a run of kana and
// kanji at or after from to end: the mark belongs to an interjection (まぁいいんじゃない,
// さぁて).
bool SoundWord(std::u32string_view rs, size_t from, size_t end, bool extra) {
    for (size_t j = from; j < end; j++) {
        if (j > 0 && (IsHiraganaRune(rs[j - 1]) || IsKanjiRune(rs[j - 1]))) continue;
        const bool beforeWord = end < rs.size() && (IsHiraganaRune(rs[end]) || IsKatakanaRune(rs[end]) || IsKanjiRune(rs[end]));
        if (Emphasis::LexiconKey(ToKatakana(rs.substr(j, end - j)), extra, beforeWord)) return true;
    }
    return false;
}

// Whether the run of kana and kanji that ends at character i, from its start (at most
// twelve characters back), with or without the lengthening run up to end, is a key of the
// sound lexicon (ふぅー, うふふー).
bool SoundRun(std::u32string_view rs, size_t i, size_t end, bool extra) {
    size_t start = i;
    while (start > 0 && i - start < kMaxKeyRunes && (IsHiraganaRune(rs[start - 1]) || IsKanjiRune(rs[start - 1]))) start--;
    return SoundWord(rs, start, i, extra) || SoundWord(rs, start, end, extra);
}

std::u32string Spliced(std::u32string_view rs, size_t i, std::u32string_view c, size_t end) {
    std::u32string m;
    m.reserve(rs.size() + c.size());
    m.append(rs.substr(0, i)).append(c).append(rs.substr(end));
    return m;
}

bool ShoutEnd(std::u32string_view rs, size_t i);

// Whether the run of ー or ～ at [i, j) of rs stands between a lone particle after words and the
// copula or a particle (これはーです, ここに～がいる): a mark of its own that draws out no word.
bool ParticleBreak(const Emphasis& e, std::u32string_view rs, size_t i, size_t j) {
    if (i < 2 || j >= rs.size() || !std::all_of(rs.begin() + i, rs.begin() + j, IsDash)) return false;
    if (!In(rs[i - 1], U"はがをにもでとへの")) return false;
    size_t st = i - 1;
    while (st > 0 && i - st < kMaxKeyRunes && (IsHiraganaRune(rs[st - 1]) || IsKanjiRune(rs[st - 1]))) st--;
    // Words of two or more characters or with a kanji before the particle (not を alone).
    if (st + 1 >= i || (i - 1 - st < 2 && !IsKanjiRune(rs[st])) || !e.ReadsAsWords(rs.substr(st, i - 1 - st))) return false;
    const std::u32string dropped = Spliced(rs, i, U"", j);
    for (size_t k = st; k + 1 < i; k++) {
        // The kana ends a word (ありがと), not a key of a word and the particle (答えは), and no word
        // before it reads past the mark dropped (ほんっとーに).
        if (!e.Tags(rs.substr(k, i - k)).empty() && e.Tags(rs.substr(k, i - 1 - k)).empty()) return false;
        if (e.KeyEnd(dropped, k) > i) return false;
    }
    const std::u32string_view rest = rs.substr(j);
    for (const std::u32string_view w : {U"です", U"でし", U"だ", U"じゃ"}) {
        if (rest.starts_with(w)) return true;
    }
    return In(rest[0], U"がをはにもでとへの");
}

// Whether the run of ー, ～ or small vowels at [i, j) of rs draws out a kana of a word
// (internal::DrawnInWord), with fill set to what stands for the run: none, or with spelled the long
// vowel spelled (じーさん じいさん, おいしそーだけど おいしそうだけど); wordEnd is the end of the word
// read with the fill.
bool DrawnWord(const Emphasis& e, std::u32string_view rs, size_t i, size_t j, size_t soundEnd, bool spelled, std::u32string& fill,
               size_t& wordEnd) {
    if (i == 0 || j <= i || j >= rs.size()) return false;
    const char32_t prev = rs[i - 1];
    // The casual negative and the particle ね keep their mark (知らねー, だよねー).
    if (!IsHiraganaRune(prev) || In(prev, kTsu) || IsSmallVowel(prev) || prev == U'ね') return false;
    if (!IsHiraganaRune(rs[j]) || IsSmallVowel(rs[j]) || In(rs[j], U"ゃゅょ")) return false;
    // A drawn honorific (くーん, ちゃーん) is RewriteDrawnHonorifics'.
    const std::u32string_view rest = rs.substr(j);
    if (Nickname(std::u32string(1, prev) + std::u32string(rest)) ||
        (i >= 2 && Nickname(std::u32string(rs.substr(i - 2, 2)) + std::u32string(rest)))) {
        return false;
    }
    // Before an honorific only a long vowel spelled that makes a word reaching it (じーさん じいさん;
    // not うーちゃん).
    const bool nickname = Nickname(rest);
    const size_t extra = IsDash(rs[i]) ? 0 : 1;
    const int v = HiraganaVowel(prev);
    std::vector<std::u32string_view> fills;
    if (!nickname) fills.push_back(U"");
    if (spelled && extra == 0 && v >= 0 && soundEnd == 0) fills.push_back(v == 0 ? U"あ" : v == 1 || v == 3 ? U"い" : U"う");
    // A run before the last syllable of a phrase, one that ends words but starts none (せんぱーい,
    // すみませーん).
    const bool last = extra == 0 && In(rs[j], U"いうん") && ShoutEnd(rs, j + 1) && !(rs[j] == U'う' && (v == 2 || v == 4));
    size_t phrase = j;
    while (phrase < rs.size() && (IsHiraganaRune(rs[phrase]) || IsKanjiRune(rs[phrase]))) phrase++;
    size_t st = i - 1;
    while (st > 0 && i - st < kMaxKeyRunes && (IsHiraganaRune(rs[st - 1]) || IsKanjiRune(rs[st - 1]))) st--;
    // The word starts: the start of the run, after a kanji, or after words that read the run up to it.
    std::vector<size_t> starts;
    for (size_t s = st; s < i; s++) {
        if (s == st || IsKanjiRune(rs[s - 1]) || e.ReadsAsWords(rs.substr(st, s - st))) starts.push_back(s);
    }
    // How far a key that holds the run as written, also in katakana, reads (すごーく, つーか).
    const std::u32string katakana = ToKatakana(rs);
    size_t held = soundEnd;
    for (const size_t s : starts) {
        if (e.KeyEnd(rs, s) > j) return false;  // a word spelled with the mark inside it (すこーし, つーか)
        held = std::max({held, e.KeyEnd(rs, s), e.KeyEnd(katakana, s)});
    }
    // Whether a key of two or more characters ends at the mark: the run draws out that word, and no
    // word that the kana before the mark starts reads the run dropped (かもーって).
    bool wordBefore = false;
    for (size_t k = st; k + 1 < i && !wordBefore; k++) wordBefore = e.KeyEnd(rs, k) == i;
    size_t best = 0;
    for (const size_t s : starts) {
        const std::u32string_view head = rs.substr(s, i - s);
        if (std::all_of(head.begin(), head.end(), [](char32_t c) { return In(c, U"あいうえお"); })) continue;
        // A sentence particle after words, drawn out (だからなーって), starts no word.
        if (s + 1 == i && s > st && In(prev, U"なねよさかわぞぜの") && e.ReadsAsWords(rs.substr(st, s - st))) continue;
        for (const std::u32string_view f : fills) {
            if (f.empty() && s + 1 == i && wordBefore) continue;
            const std::u32string m = Spliced(rs, i, f, j);
            const size_t after = i + f.size();
            bool stemOnly = false;
            size_t end = !f.empty() ? e.PlainKeyEnd(m, s, stemOnly) : e.KeyEnd(m, s);
            // The run before the last syllable of the phrase, read by a key or a stem with its endings
            // within the run of kana and kanji.
            const size_t lastEnd = last && f.empty() && soundEnd == 0 ? e.ReadEnd(std::u32string_view(m).substr(0, phrase - (j - after)), s) : 0;
            if (!f.empty()) {
                if (v == 3 && s + 1 >= i) continue;  // the e row within a word that starts before the kana (not へーそう)
                // Before an honorific, a word of a person only (じーさん じいさん; not こーくん 교훈).
                if (nickname && !e.PersonFirst(std::u32string_view(m).substr(s, end - s))) continue;
                // The long vowel spelled inside a word, not a kana spelling, that goes on two or more
                // characters past it, not up to another mark (かーさん かあさん, じーさん じいさん; not
                // しゅうりょ of しゅーりょー), or that ends a word of four or more characters other than
                // a stem alone before words that read the rest of the phrase, which it then reads to
                // its end, where no key ends at the mark as written (おいしそーだけど; not ほーなるほど, まーす,
                // さんそー of 酸素).
                if (end == after && after - s >= 4 && !nickname && !stemOnly && e.KeyEnd(rs, s) != i &&
                    e.ReadsAsWords(std::u32string_view(m).substr(after, phrase - j))) {
                    end = phrase + (after - j);
                } else if (end < after + 2 || (end < m.size() && IsDash(m[end]))) {
                    continue;
                }
            } else if (lastEnd > after && !(s + 1 < i && e.ReadsAsWords(rs.substr(s, i - 1 - s)) && e.KeyEnd(m, i - 1) > after)) {
                // The last syllable of the phrase (寒くなーい？, せんぱーい！, すみませーん), not of a
                // word that the kana before the run starts after words (敵さん + かーい).
                end = lastEnd;
            } else {
                // With the run dropped the word goes two or more characters past the mark, as far as
                // the word right after it.
                if (end < after + 2 + extra || end < e.KeyEnd(m, after)) continue;
            }
            const size_t reach = end + (j - after);  // in rs
            // A tie goes to the long vowel spelled after a kana of the u or o row (そーよ そうよ) and
            // to the run dropped after others.
            const bool spelledFirst = v == 2 || v == 4;
            if (reach <= held || reach < best || (reach == best && (f.empty() || !spelledFirst))) continue;
            best = reach;
            fill = f;
            wordEnd = end;
        }
    }
    return best > 0;
}

constexpr std::u32string_view kKanaColumns[] = {U"アイウエオ", U"カキクケコ", U"ガギグゲゴ", U"サシスセソ", U"ザジズゼゾ",
                                                U"タチツテト", U"ダヂヅデド", U"ナニヌネノ", U"ハヒフヘホ", U"バビブベボ",
                                                U"パピプペポ", U"マミムメモ", U"ラリルレロ"};

// The hiragana of the column of kana in vowel row v, 0 for none.
char32_t WithVowel(char32_t kana, int v) {
    const char32_t k = kana + 0x60;
    for (const auto g : kKanaColumns) {
        if (In(k, g)) return g[v] - 0x60;
    }
    return 0;
}

// The end of a piece of a word spelled out with ・ at rs[p:], or p: a kana or kanji, a small
// kana that ends its syllable, and one ー, ～ or っ; after the first piece also a lone small
// kana, っ or ー.
size_t SpelledPiece(std::u32string_view rs, size_t p, bool first) {
    if (p >= rs.size()) return p;
    const char32_t c = rs[p];
    const bool small = In(c, U"ぁぃぅぇぉゃゅょゎァィゥェォャュョヮ");
    if ((!IsHiraganaRune(c) && !IsKatakanaRune(c) && !IsKanjiRune(c)) || (first && (c == U'ー' || small || In(c, kTsu)))) {
        return p;
    }
    if (c == U'ー' || small) return p + 1;  // a lone small kana or ー after the first piece: き・ゃ・あ, す・ー・ご・い
    size_t q = p + 1;
    if (q < rs.size() && In(rs[q], U"ぁぃぅぇぉゃゅょゎァィゥェォャュョヮ")) q++;
    if (q < rs.size() && In(rs[q], U"ー～っッ")) q++;
    return q;
}

std::u32string ToHiragana(std::u32string_view rs) {
    std::u32string out(rs);
    for (char32_t& r : out) {
        if (r >= U'ァ' && r <= U'ヶ') r -= 0x60;
    }
    return out;
}

// The kana of an adjective stem that the kana of a fused ending stands for, into out: for a kana
// of the e row the a and o rows of its column (すげ すご, うるせ うるさ, 危ね 危な), for え わ, や and よ
// (こええ こわい, はええ はやい, つええ つよい; not おえー, the retching); for a kana of the i row other
// than い the u row (さみ さむ, あち あつ, わり わる); for a small ぇ after a kana of the i row ゃ (ちっちぇ
// ちっちゃ).
void FusedOrigins(char32_t fused, char32_t before, std::u32string& out) {
    out.clear();
    if (fused == U'ぇ') {
        if (HiraganaVowel(before) == 1) out.push_back(U'ゃ');
        return;
    }
    const int v = HiraganaVowel(fused);
    if (fused == U'え') {
        out = U"わやよ";
    } else if (v == 3) {
        for (const int row : {0, 4}) {
            if (const char32_t r = WithVowel(fused, row); r != 0) out.push_back(r);
        }
    } else if (v == 1 && fused != U'い') {
        if (const char32_t r = WithVowel(fused, 2); r != 0) out.push_back(r);
    }
}

// The kana that draw out a fused ending of the e row and of the i row.
constexpr std::u32string_view kFusedE = U"えぇー～";
constexpr std::u32string_view kFusedI = U"いぃー～";

// The kana after which a fused ending may end (すげえな, うめえよ, でけえの, 臭えんだ, すげえっす).
constexpr std::u32string_view kFusedTail = U"なよぞしかぜわっんのさ";

// Whether a fused ending that ends at q of rs ends a word there: at the end, before a character
// other than hiragana, ー and ～ (a mark, a kanji, the noun it describes), before a kana of
// kFusedTail, けど, だろ, でしょ, です or じゃ (痛えだろ, ひでえです), a final や (ひでえや), or a noun in kana that it describes (固えこと, でけえもん);
// in katakana not before more katakana but ッ.
bool FusedTailAt(std::u32string_view rs, size_t q, bool katakana) {
    if (q >= rs.size()) return true;
    const char32_t c = rs[q];
    if (IsHiraganaRune(c)) {
        for (const std::u32string_view w : {U"けど", U"だろ", U"でしょ", U"です", U"じゃ", U"こと", U"もん", U"もの", U"やつ"}) {
            if (rs.substr(q).starts_with(w)) return true;
        }
        if (c == U'や') return q + 1 == rs.size() || !IsHiraganaRune(rs[q + 1]);
        return In(c, kFusedTail);
    }
    if (IsDash(c)) return false;
    return !katakana || !IsKatakanaRune(c) || c == U'ッ';
}

// Whether rs at q starts what the wish or adjective of a one-kana stem with a fused て goes on to (かてぇこと, してぇな,
// 話してェ事, してぇんだ): a kanji, こと, もん, もの, やつ or な, or ん before だ, で, じゃ or の; not a particle of a request
// or a shout after a て form drawn out (きてぇっ, してぇよ).
bool NounOrNaAfter(std::u32string_view rs, size_t q) {
    if (q >= rs.size()) return false;
    if (IsKanjiRune(rs[q])) return true;
    const std::u32string_view rest = rs.substr(q);
    for (const std::u32string_view w : {U"こと", U"もん", U"もの", U"やつ", U"な", U"んだ", U"んで", U"んじゃ", U"んの"}) {
        if (rest.starts_with(w)) return true;
    }
    return false;
}

// Whether r may draw out a fused ending as written: ー, ～, a hiragana vowel or a small katakana vowel
// (知らねェ), and in a katakana word a katakana vowel (スゲエ); not the イ that starts a katakana word
// after hiragana (しっかりイニシアチブ).
bool DrawnKana(char32_t r, bool katakana) {
    return IsDash(r) || IsHiraganaRune(r) || In(r, U"ェィ") || (katakana && In(r, U"エイ"));
}

bool LetterAt(std::u32string_view rs, size_t p) { return IsHiraganaRune(rs[p]) || IsKatakanaRune(rs[p]) || IsKanjiRune(rs[p]); }

// The kana of particles after which a word starts.
constexpr std::u32string_view kWordAfter = U"はがをにのでとへもやよねぞぜなわさか";

// Where a fused or clipped adjective may start (FusedStemStarts).
enum class StemStart : uint8_t {
    Clause,    // only where a clause starts
    Particle,  // also after katakana, a word of kanji or the kana of a particle not in the o row
    Word,      // also where no reading of the words before goes past it
};

// Whether an adjective stem at character s of rs starts a word: at the start of the text or after a
// character other than a letter; after katakana when the stem is no katakana; after kanji that end
// no verb or adjective stem and that no reading of the dictionary (ReadEnd) from the start of their
// run takes past s (結構うめえ, 超うまっ; not the い of 届いて, the わる of 伝わる); after the kana of a
// particle of kWordAfter (俺はすげえ); with Word also after other hiragana where no reading from the
// start of their run goes past s (もうおもしれえ, めっちゃでけえ).
bool FusedStemStarts(const Emphasis& e, std::u32string_view rs, size_t s, StemStart rule, bool oneKana = false) {
    if (s == 0 || !LetterAt(rs, s - 1)) return true;
    if (rule == StemStart::Clause) return false;
    const char32_t prev = rs[s - 1];
    // A small tsu binds the kana after it to the word before (なさったりいかつい; 大っ嫌え is 大嫌い).
    if (In(prev, kTsu) && !IsKanjiRune(rs[s])) return false;
    if (IsKatakanaRune(prev)) return !IsKatakanaRune(rs[s]);
    if (IsKanjiRune(prev) && IsKanjiRune(rs[s])) return false;  // inside a word of kanji
    // With Particle not after the う of a volitional either (暴れようぜぇ: the particle ぜ).
    if (rule == StemStart::Particle && IsHiraganaRune(prev) && (!In(prev, kWordAfter) || HiraganaVowel(prev) == 4)) return false;
    size_t start = s;
    while (start > 0 && s - start < kMaxKeyRunes && (IsHiraganaRune(rs[start - 1]) || IsKanjiRune(rs[start - 1]))) start--;
    if (IsKanjiRune(prev) && e.EndsInStem(rs, start, s)) return false;
    for (size_t j = start; j < s; j++) {
        // After a て form an auxiliary verb follows (分かってきたねー, なってきたねえ: きた, not 汚い).
        if (In(prev, U"てで") && j + 1 < s && e.TeFormEnds(rs, j, s)) return false;
        // From the start of the run and after a kanji (うっとうしい after 子 is no うす), but not from a
        // particle right before s (器がちっちぇえ is no がち).
        if ((j > start && !IsKanjiRune(rs[j - 1])) || (j + 1 == s && In(rs[j], kWordAfter))) continue;
        if (e.ReadEnd(rs, j) > s) return false;
    }
    // A stem of one kana after hiragana that a reading of the run before reaches starts a word only
    // after a particle or when that reading is a word of its own and no verb form or ending (これうめえ,
    // もうすげえ; not the た of 飛んできたけぇ or of 憧れたりいい).
    if (oneKana && IsHiraganaRune(prev) && !In(prev, kWordAfter)) {
        if (In(rs[s], U"ただ")) return false;  // the past after a verb (飛んできたけぇ)
        for (size_t j = start; j < s; j++) {
            if (j > start && !(IsKanjiRune(rs[j]) && !IsKanjiRune(rs[j - 1]))) continue;  // a run start or a kanji run
            if (e.ReadEnd(rs, j) != s) continue;
            const std::string tags = e.Tags(rs.substr(j, s - j));
            return !tags.empty() && tags.find_first_of("MST") == std::string::npos;
        }
    }
    return true;
}

// Whether FusedStemStarts fails at s for every rule without a lookup: s comes after a small tsu
// and is no kanji, after katakana and is katakana, or after a kanji and is a kanji.
bool StemInsideWord(std::u32string_view rs, size_t s) {
    if (s == 0 || !LetterAt(rs, s - 1)) return false;
    const char32_t prev = rs[s - 1];
    if (In(prev, kTsu) && !IsKanjiRune(rs[s])) return true;
    if (IsKatakanaRune(prev)) return IsKatakanaRune(rs[s]);
    return IsKanjiRune(prev) && IsKanjiRune(rs[s]);
}

// Whether a key of the dictionary, kana spellings and names included, or of the user's dictionary is w
// (hiragana) or written. Keys of the sound lexicon are left to where it reads them (heard in
// RewriteCasualAdjectives): すげー stands alone as 대박 but is すごい before な.
bool AnyKey(const Emphasis& e, std::u32string_view w, std::u32string_view written) {
    return !e.Tags(w).empty() || !e.Tags(written).empty() || e.WordKey(w) || e.NameKey(written, true);
}

// A fused adjective ending found at rs[s:]: its first drawn kana, its end and its form in full.
struct FusedAdjective {
    size_t vowel = 0;
    size_t end = 0;
    std::u32string full;
};

// The fused adjective ending at rs[s:] (spec SPC-19), hs the text in hiragana: an adjective stem
// of the dictionary (class 7, of two or more characters or with a kanji) that starts a word
// (FusedStemStarts) said with its last syllable and い fused, then FusedTailAt:
//   - the last kana of the stem said in the e row and a run of kFusedE (すげえ すごい, うるせぇ
//     うるさい, でけー でかい, こええ こわい, 危ねえ 危ない), or in the i row and a run of kFusedI
//     (さみい さむい, わりぃ わるい, あちー あつい);
//   - a stem that ends in a kanji and a run of kFusedE that starts with え or ぇ (若え 若い, 痛ぇ
//     痛い, 面白え 面白い), or the kana of the e or i row after it (汚ねえ 汚い, 痛てえ 痛い, 寒みい
//     寒い);
//   - in katakana a whole word, of the e row only (スゲェ, ヤベー; not サミー).
// Not where the text up to the first drawn kana, or with all of them, is a key of its own (甘え, 冷え,
// おめえ, てめえ, カレー, わりい 미안, しれー), a word of the e row whose long vowel is い (きれー
// きれい, せんせー), a pronoun drawn out (あれぇ？, かれー), a て form (届いてぇ, 当たってぇ; a kana stem
// in た or だ of two kana only as いてえ at the start of a clause), or the particle ぜ after a verb
// (歌おうぜぇ; うぜぇ is うざい).
bool FusedAdjectiveAt(const Emphasis& e, std::u32string_view rs, std::u32string_view hs, size_t s, FusedAdjective& out) {
    if (StemInsideWord(rs, s)) return false;
    const bool katakana = IsKatakanaRune(rs[s]);
    // Written back in hiragana, a katakana word right after hiragana would join it (やれよウゼエ).
    if (katakana && s > 0 && IsHiraganaRune(rs[s - 1])) return false;
    std::u32string origins;
    for (size_t k = 0; k <= 5 && s + k < rs.size(); k++) {
        const size_t f = s + k;
        if (k > 0) {
            const char32_t c = rs[f - 1];
            if (katakana ? !IsKatakanaRune(c) || c == U'ー' : !IsHiraganaRune(c) && !IsKanjiRune(c)) return false;
        }
        const std::u32string_view stem = hs.substr(s, k);
        const bool kanjiEnd = k > 0 && IsKanjiRune(rs[f - 1]);
        // shape 0: the stem with its last kana fused (すげ, さみ, 汚ね); 1: a kanji stem and the run (若え).
        for (int shape = 0; shape < 2; shape++) {
            size_t v = f + 1;
            bool smallE = false;     // a small ぇ that stands for the ending alone
            bool oneKanaTe = false;  // a kana stem of one kana with a fused て, which wants a word after it
            std::u32string full;
            std::u32string_view run = kFusedE;
            if (shape == 0) {
                if (katakana ? !IsKatakanaRune(rs[f]) : !IsHiraganaRune(rs[f])) continue;  // not のレーサー
                const char32_t fused = hs[f];
                const int row = HiraganaVowel(fused);
                // In katakana the e row of a consonant only (スゲェ; not the cry キエーッ).
                if ((row != 1 && row != 3 && fused != U'ぇ') || (katakana && (row == 1 || fused == U'え'))) continue;
                if (row == 1) run = kFusedI;
                // A small ぇ fuses the ゃ and the い itself and needs no drawn kana after it (ちっちぇな ちっちゃいな).
                smallE = fused == U'ぇ' && !katakana;
                if (!(smallE && FusedTailAt(rs, v, false) && (v >= rs.size() || !In(hs[v], run))) &&
                    (v >= rs.size() || !In(hs[v], run) || !DrawnKana(rs[v], katakana))) continue;
                // A て form drawn out (届いてぇ, ここにいて～, 当たってぇ, 読んでー, するでー): a stem in kana alone
                // takes the fused て only after a kana that ends no て form, in three kana or more
                // (ありがてえ, めでてえ), as いてえ or いってえ, or in two kana before a word or a particle (かてぇこと,
                // かてーな; not 来てー！), and the fused で only after a kana that ends no て form and no dictionary form
                // (ひでー, ひっでぇ; not 読んでー, 泳いでぇ, nor the で of するでー).
                oneKanaTe = fused == U'て' && stem.size() == 1 && stem != U"い" && !HasKanji(stem);
                if (In(fused, U"てで") && !HasKanji(stem) && !oneKanaTe &&
                    (fused == U'で' ? stem.empty() || In(stem.back(), U"んいうくぐすつぬぶむる")
                                    : (!stem.empty() && stem != U"い" && stem != U"いっ" && In(stem.back(), U"いっんし")) ||
                                          (stem.size() + 1 < 3 && stem != U"い"))) {
                    continue;
                }
                if (fused == U'ぜ' && stem != U"う") continue;
                // ね after a particle, the question か after い, the copula or a て form is the particle ね drawn out
                // (のにねえ, ものねぇ, ないかねえ, でしてねぇ), but in a word with a kanji (何でもねえ).
                if (fused == U'ね' && !HasKanji(stem) && !stem.empty() &&
                    (In(stem.back(), U"てでにのもがはとやしよだわねなゃん") || stem.ends_with(U"いか") ||
                     (stem.size() == 1 && In(stem[0], kWordAfter)))) {
                    continue;  // also a particle alone before it (ないかねえ); しねぇ may be 死ね drawn out
                }
                FusedOrigins(fused, k > 0 ? hs[f - 1] : 0, origins);
                for (const char32_t o : origins) {
                    std::u32string key(stem);
                    key.push_back(o);
                    if ((key.size() >= 2 || HasKanji(key)) && e.AdjectiveKey(key)) {
                        full = key;
                        break;
                    }
                    // An emphatic っ before the fused kana (ひっでえ ひどい, いってえ 痛い) or after the first kana (あっぶねえ
                    // 危ない, くっだらねえ くだらない), read without it; not where the stem and the fused kana without it are
                    // a pronoun or a word whose long vowel is い (あっれー あれ, きっれー きれい).
                    const size_t tsu = key.size() >= 3 && key[key.size() - 2] == U'っ' ? key.size() - 2 : key.size() >= 4 && key[1] == U'っ' ? 1 : 0;
                    if (tsu > 0) {
                        key.erase(tsu, 1);
                        std::u32string plain(stem);
                        plain.erase(tsu, 1);
                        plain.push_back(fused);
                        const bool word = dict::InClass(HDTRANS_CLASS("pronoun.hiragana-end"), EncodeText(plain)) ||
                                          !e.Tags(plain + U"い").empty();
                        if (!word && e.AdjectiveKey(key)) {
                            full = key;
                            break;
                        }
                    }
                }
                // A kanji stem with the fused kana after it, where that is no word of its own (汚ねえ; not 幸せ～).
                if (full.empty() && k == 1 && kanjiEnd && !In(fused, U"えぇい") && e.AdjectiveKey(stem) &&
                    !AnyKey(e, hs.substr(s, k + 1), rs.substr(s, k + 1))) {
                    full = stem;
                }
                if (full.empty()) continue;
                if (In(fused, U"てで") && !HasKanji(full) && e.PlainContinuativeEnds(rs, s, f)) {
                    continue;  // the wish of a verb in kana (やりてー, いきてぇ), which FusedWishAt reads
                }
            } else {
                if (!kanjiEnd || !In(rs[f], U"えぇ")) continue;
                size_t t = f;
                while (t < rs.size() && In(hs[t], run) && DrawnKana(rs[t], katakana)) t++;
                if (!FusedTailAt(rs, t, katakana) || !e.AdjectiveKey(stem)) continue;
                full = stem;
                v = f;
            }
            size_t q = v;
            while (q < rs.size() && In(hs[q], run) && DrawnKana(rs[q], katakana)) q++;
            if ((q == v && !smallE) || !FusedTailAt(rs, q, katakana)) continue;
            // A kana of kFusedTail that starts a word of three or more characters other than a particle or an
            // ending is that word (すげえわがまま, すっげえさすが; not んだよ, からよ), which the full form
            // would lose to the particle.
            if (q < rs.size() && IsHiraganaRune(rs[q])) {
                bool word = false;
                for (size_t n = std::min<size_t>(6, rs.size() - q); n >= 3 && !word; n--) {
                    const std::string tags = e.Tags(hs.substr(q, n));
                    word = !tags.empty() && tags.find_first_of("SPT") == std::string::npos;
                }
                if (word) continue;
            }
            // A kanji stem with the fused kana written after it takes a drawn vowel, not a dash only
            // (蒼せーんぱい is 先輩), and so does a stem of two or more kana fused to え (よりえ～ is the
            // filler え～, not より良い; こえー, はえー).
            // A kana stem of one kana right after a kanji may end the word before it (頭かてぇ, 頭かたい: 頭か + たい).
            if (oneKanaTe && (!NounOrNaAfter(rs, q) || (s > 0 && IsKanjiRune(rs[s - 1])))) continue;
            if (shape == 0 && v < rs.size() && IsDash(rs[v]) && (full == stem || (hs[f] == U'え' && stem.size() > 1))) continue;
            // A noun with the particle ね drawn out by a dash where the sentence ends (問題ね～。, 秋ねー。; spec
            // SPC-4); before よ, だろ and the like, or drawn with え, ねえ is ない (問題ねえ, 関係ねーよ).
            if (shape == 0 && hs[f] == U'ね' && HasKanji(stem) && v < rs.size() && IsDash(rs[v]) &&
                (q >= rs.size() || !IsHiraganaRune(rs[q]))) {
                continue;
            }
            // The conditional なら with the particle ね (君ならねぇ、, したいならねぇ): ならねえ is ならない only
            // where a clause starts or after く, に, ゃ, ば, て, も or は (ならねえよ, どうにもならねえ,
            // なきゃならねえ, こともならねえ, あってはならねえ).
            if (shape == 0 && hs[f] == U'ね' && stem == U"なら") {
                const char32_t before = s > 0 ? rs[s - 1] : 0;
                if ((q < rs.size() && In(rs[q], U"、，…‥")) || (s > 0 && LetterAt(rs, s - 1) && !In(before, U"くにゃばてもは"))) continue;
            }
            // An adjective spelled plain whose stem ends in the i row kana, starting at s or up to three
            // characters before it, is no fused one (厳しい, 美しい, 悔しい of 言えんかったくやしい).
            if (shape == 0 && run == kFusedI) {
                bool plain = false;
                for (size_t j = s; j + 3 >= s && !plain; j--) {
                    plain = (j == s || IsHiraganaRune(rs[j]) || IsKanjiRune(rs[j])) && e.AdjectiveKey(hs.substr(j, f + 1 - j));
                    if (j == 0) break;
                }
                if (plain) continue;
            }
            // A common word of the i row drawn out with a dash only is that word (まじー？; まじい is まずい).
            if (run == kFusedI && std::all_of(hs.begin() + v, hs.begin() + q, IsDash) && e.CommonWordKey(hs.substr(s, v - s))) continue;
            if (AnyKey(e, hs.substr(s, v + 1 - s), rs.substr(s, v + 1 - s)) || AnyKey(e, hs.substr(s, q - s), rs.substr(s, q - s))) {
                continue;
            }
            // A fused stem the dictionary has as an adjective or an adverb itself is read there before the
            // word it describes (すっげぇ大変 굉장히 힘들어; not すげ～よ！).
            if (shape == 0 && q < rs.size() && LetterAt(rs, q) && !(IsHiraganaRune(rs[q]) && FusedTailAt(rs, q, katakana)) &&
                e.AdverbOrAdjectiveKey(hs.substr(s, v - s))) {
                continue;
            }
            if (shape == 0 && !HasKanji(stem)) {
                std::u32string base(hs.substr(s, v - s));
                // A pronoun or a noun that names a clause drawn out (あれぇ？, なったわけ〜？).
                if (dict::InClass(HDTRANS_CLASS("pronoun.hiragana-end"), EncodeText(base)) ||
                    dict::InClass(HDTRANS_CLASS("noun.clause"), EncodeText(base))) {
                    continue;
                }
                base.push_back(U'い');
                // A word of the e row whose long vowel, drawn with ー, ～ or ぇ, is い (きれー きれい): that word,
                // where a clause starts or after a particle or a て form (not しれー of おっもしれー).
                if (HiraganaVowel(hs[f]) == 3 && !oneKanaTe && !e.Tags(base).empty()) {
                    if (v >= rs.size() || !In(rs[v], U"ー～ぇ") || (s > 0 && rs[s - 1] != U'て' && !FusedStemStarts(e, rs, s, StemStart::Particle))) continue;
                    out.vowel = v;
                    out.end = q;
                    out.full = base;
                    return true;
                }
            }
            // ええ after a particle is the word ええ (準備はええか, 今のええな), but where a clause starts (はええな).
            const bool particleEe = stem.size() == 1 && In(stem[0], kWordAfter) && hs[f] == U'え';
            const StemStart rule = stem == U"い" || stem == U"いっ" || particleEe ? StemStart::Clause
                                   : hs[f] == U'ぜ'                ? StemStart::Particle
                                                                  : StemStart::Word;
            if (e.OtherReading(full + U"い", false) || !FusedStemStarts(e, rs, s, rule, stem.size() == 1 && !HasKanji(stem))) continue;
            // A verb's imperative drawn out that starts with a kanji (尽くせぇ) is that imperative; one in kana
            // alone (うめえ, not 産め) is no such verb's.
            if (shape == 0) {
                size_t start = s;
                while (start > 0 && s - start < kMaxKeyRunes && (IsHiraganaRune(rs[start - 1]) || IsKanjiRune(rs[start - 1]))) start--;
                bool imperative = false;
                for (size_t j = start; j <= s && !imperative; j++) imperative = IsKanjiRune(rs[j]) && e.ImperativeEnds(rs, j, f + 1);
                if (imperative) continue;
            }
            out.vowel = v;
            out.end = q;
            out.full = full + U"い";
            return true;
        }
    }
    return false;
}

// Whether a form of する or くる starts with w (しろ, した, しよう, きた, こい).
bool SuruKuruForm(std::u32string_view w) {
    for (int index = 50; index < 150; index++) {
        if (const std::u32string form = DecodeText(word::PrefixForm(index)); !form.empty() && form.starts_with(w)) return true;
    }
    return false;
}

// A clipped adjective at rs[s:]: an adjective stem of the dictionary (class 7) then a run of っ,
// its end before the marks: a stem of one or two kanji that starts a word (FusedStemStarts), then
// っ or ッ, before a mark, a space or the end (浅っ, 高っ！, 面白っ！; not a name of one kanji, 蒼っ！,
// nor two kanji that are a noun as well, 大変っ！); a stem of two to four hiragana where a clause
// starts, before ！, ？, 。, a closing bracket or the end (うまっ！, はやっ！？), other than a form of
// する or くる (しろっ), a stem in た of two kana (きたっ, the 来た of 来たい) or one that ends in お or
// う (とおっ！). Not a cry or an interjection of the sound lexicon, with or without its っ (おおっ,
// あらっ, いたっ 아얏), nor a stem that with い is read otherwise (おもっ 思い).
size_t ClippedAdjectiveAt(const Emphasis& e, std::u32string_view rs, size_t s, bool extra) {
    const bool kanji = IsKanjiRune(rs[s]);
    if (!kanji && s > 0 && LetterAt(rs, s - 1)) return 0;
    const size_t shortest = kanji ? 1 : 2;
    for (size_t n = kanji ? 2 : 4; n >= shortest; n--) {
        if (s + n >= rs.size() || !In(rs[s + n], kTsu) || (!kanji && rs[s + n] != U'っ')) continue;
        const std::u32string_view stem = rs.substr(s, n);
        if (kanji && !std::all_of(stem.begin(), stem.end(), IsKanjiRune)) continue;
        // Not a stem that ends in a long vowel spelled お or う (とおっ！, a shout).
        if (!kanji && (!std::all_of(stem.begin(), stem.end(), IsHiraganaRune) || SuruKuruForm(stem) ||
                       (n == 2 && stem.back() == U'た') || In(stem.back(), U"おう"))) {
            continue;
        }
        size_t q = s + n;
        while (q < rs.size() && In(rs[q], kTsu)) q++;
        if (q < rs.size() && !In(rs[q], kanji ? U"！!？?。、…‥」』　 " : U"！!？?。」』")) continue;
        if (!e.AdjectiveKey(stem) || (kanji && n == 1 && e.NameKey(stem, true)) || (n == 2 && kanji && e.NounOrAdjectivalNoun(stem)) ||
            e.OtherReading(std::u32string(stem) + U"い", true)) {
            continue;
        }
        std::u32string clipped(stem);
        clipped.push_back(U'っ');  // the key of a clipped word in the lexicon
        if (Emphasis::LexiconKey(ToKatakana(stem), extra) || Emphasis::LexiconKey(ToKatakana(clipped), extra) ||
            !e.Tags(clipped).empty() || !FusedStemStarts(e, rs, s, StemStart::Word)) {
            continue;
        }
        return q;
    }
    return 0;
}

// Whether the て at rs[t], drawn out up to q, is the みたい of a likeness or of the wish of みる said みてえ,
// みてぇ or みてー after a word (経営者だったみてえ, 水みてぇに, 女のトルソみてえだ, 会ってみてえ), before
// FusedTailAt, に, だ, で or ね. Not みて drawn out where a clause starts or after a particle that takes
// what is seen (みてー！, これをみてえ, 俺もみてえ), nor after a て form drawn with dashes alone (見てみてー).
bool LikenessAt(std::u32string_view rs, size_t t, size_t q) {
    if (t < 2 || rs[t - 1] != U'み' || !LetterAt(rs, t - 2) || In(rs[t - 2], U"をがはにへも")) return false;
    if (q < rs.size() && !FusedTailAt(rs, q, false) && !In(rs[q], U"にだでね")) return false;
    const bool dashes = std::all_of(rs.begin() + static_cast<std::ptrdiff_t>(t) + 1, rs.begin() + static_cast<std::ptrdiff_t>(q), IsDash);
    return !(dashes && In(rs[t - 2], U"てで"));
}

// The たい of a wish said てえ, てぇ or てー after the continuative of a verb whose て form differs from
// it (行きてえんだ 行きたいんだ, 食いてぇな, やりてー; not 見てえ or 話してぇ, which may be a て form drawn
// out, nor 向いて～ or いきてぇ, the て form of 向く and of 生きる), before FusedTailAt: the end of the run at rs[t:]
// that draws the て out, or 0. A plain てえ before no particle (食いてえ。, 帰りてえ…) is left to the
// ending row of てえ. みてえ after a word is みたい (LikenessAt).
size_t FusedWishAt(const Emphasis& e, std::u32string_view rs, std::u32string_view hs, size_t t) {
    if (t == 0 || rs[t] != U'て' || !IsHiraganaRune(rs[t - 1])) return 0;
    size_t q = t + 1;
    while (q < rs.size() && In(hs[q], kFusedE) && DrawnKana(rs[q], false)) q++;
    if (q == t + 1) return 0;
    if (LikenessAt(rs, t, q)) return q;
    if (!FusedTailAt(rs, q, false)) return 0;
    // Before no particle, a plain てえ is read by the ending row of てえ (食いてえ。, 帰りてえ…).
    if ((q >= rs.size() || !IsHiraganaRune(rs[q])) && rs.substr(t + 1, q - t - 1) == U"え") return 0;
    size_t start = t;
    while (start > 0 && t - start < kMaxKeyRunes && (IsHiraganaRune(rs[start - 1]) || IsKanjiRune(rs[start - 1]))) start--;
    // The longest continuative that ends at t, and no て form of another verb spelled the same (いきて of
    // 生きる).
    for (size_t j = start; j < t; j++) {
        if (e.PlainContinuativeEnds(rs, j, t)) return e.TeFormEnds(rs, j, t + 1) ? 0 : q;
    }
    return 0;
}

// Whether text starts with a copula or a particle that may follow a word spelled out with
// ・ (さ・い・て・いです, 大・好・きだよ).
bool SpelledTail(std::u32string_view text) {
    for (const std::u32string_view t :
         {U"です", U"でした", U"でしょ", U"だ", U"じゃ", U"って", U"よ", U"ね", U"なの", U"の", U"か"}) {
        if (text.starts_with(t)) return true;
    }
    return false;
}

// The marks between the pieces of a word spelled out (・) or spaced out character by character.
constexpr std::u32string_view kPieceMarks = U"・ 　";

// Whether the run of single kana pieces at rs[i:end] (・ or a space between them) follows the order of
// the kana table or of the iroha, three pieces or more: a list (あ・い・う, は・ひ・ふ・へ・ほ,
// い・ろ・は).
bool KanaOrder(std::u32string_view rs, size_t i, size_t end) {
    std::u32string kana;
    for (size_t k = i; k < end; k++) {
        if (In(rs[k], kPieceMarks)) continue;
        if (k + 1 < end && !In(rs[k + 1], kPieceMarks)) return false;  // a piece of more than one character
        kana.push_back(rs[k] >= U'ァ' && rs[k] <= U'ヶ' ? rs[k] - 0x60 : rs[k]);  // あ・イ・う
    }
    if (kana.size() < 3) return false;
    for (const std::u32string_view order :
         {std::u32string_view(U"あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめもやゆよらりるれろわをん"),
          std::u32string_view(U"あかさたなはまやらわ"),
          std::u32string_view(U"いろはにほへとちりぬるをわかよたれそつねならむうゐのおくやまけふこえてあさきゆめみしゑひもせす")}) {
        bool follows = true;
        for (size_t k = 0; k + 1 < kana.size() && follows; k++) {
            const size_t at = order.find(kana[k]);
            follows = at != std::u32string_view::npos && at + 1 < order.size() && order[at + 1] == kana[k + 1];
        }
        if (follows) return true;
    }
    return false;
}

// Whether the run at rs[i] follows a label of a list or a question (①あ・い, 問１　あ・い・う,
// 問　あ・い, 第１問 あ・い, (1) あ・い, 問題ア．あ・い): a digit, a circled number, 問, or a digit,
// a Latin letter or a katakana standing alone or after a kanji before ）) .．:：; not a word
// before them ((笑) さ・い・て・い, 答え：ひ・み・つ).
bool AfterLabel(std::u32string_view rs, size_t i) {
    size_t k = i;
    while (k > 0 && (rs[k - 1] == U' ' || rs[k - 1] == U'　')) k--;
    if (k == 0) return false;
    const auto digit = [](char32_t c) { return (c >= U'0' && c <= U'9') || (c >= U'０' && c <= U'９'); };
    const auto letter = [](char32_t c) {
        return (c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z') || (c >= U'Ａ' && c <= U'Ｚ') ||
               (c >= U'ａ' && c <= U'ｚ') || (IsKatakanaRune(c) && c != U'ー');
    };
    const char32_t c = rs[k - 1];
    if (digit(c) || c == U'問' || (c >= 0x2460 && c <= 0x24FF) || (c >= 0x3220 && c <= 0x3243) ||
        (c >= 0x3251 && c <= 0x32BF)) {
        return true;
    }
    if (!In(c, U")）.．:：") || k < 2) return false;
    const char32_t l = rs[k - 2];
    if (digit(l)) return true;
    return letter(l) && (k < 3 || !letter(rs[k - 3]));
}

// Whether the two-piece run at rs[i:end] is two particles (て・を, の・に, は・が).
bool ParticlePair(std::u32string_view rs, size_t i, size_t end) {
    return end == i + 3 && In(rs[i], U"はがをにのでとへもやかて") && In(rs[i + 2], U"はがをにのでとへもやかて");
}

// The run at rs[i:end] read piece by piece as heard, ・ between the pieces and a lone ー kept
// (あ・い 아・이, あ・ー 아・ー, あ・ゃ 아・야).
std::u32string Literal(std::u32string_view rs, size_t i, size_t end) {
    std::u32string out;
    for (size_t k = i; k < end;) {
        size_t q = k;
        while (q < end && rs[q] != U'・') q++;
        const std::u32string piece(rs.substr(k, q - k));
        if (piece == U"ー") {
            out += piece;
        } else {
            out += DecodeText(ReadKana(EncodeText(ToHiragana(piece))));
        }
        if (q < end) out.push_back(U'・');
        k = q + 1;
    }
    return out;
}

// The start of the dictionary word of three characters or more that rs[i], a small vowel or
// ー, ends, from from on (おめぇ, てめぇ, てめー; not the さぁ of 筧さぁん): not a verb or adjective
// stem (おいしー), and after other than hiragana or after a particle (だぞてめー, not あけおめー).
// npos for none.
size_t SpelledWordStart(const Emphasis& e, std::u32string_view rs, size_t from, size_t i) {
    for (size_t j = from; j + 2 <= i; j++) {
        if (j > 0 && IsHiraganaRune(rs[j - 1]) && !In(rs[j - 1], U"はがをにのでとへもやよねぞぜなわさか")) continue;
        const std::u32string_view w = rs.substr(j, i + 1 - j);
        if (e.WordKey(w) && e.Tags(w).find_first_of("MH") == std::string::npos) return j;
    }
    return std::u32string::npos;
}

bool IsWordRune(char32_t r) { return IsHiraganaRune(r) || IsKatakanaRune(r) || IsKanjiRune(r) || r == U'・'; }

// Whether s has a character other than い: no cry of い alone (いいいい).
bool NotAllI(std::u32string_view s) { return s.find_first_not_of(U'い') != std::u32string_view::npos; }

// Whether rs[k - 2] and rs[k - 1] are the adjective いい after words that start at or after
// from, of two or more characters or ending in a kanji, and that no key reads past reach
// (気持ちいい, きもちいい, これいい; not the cries ふいい, きいい, いいい).
bool GoodAfterWord(const Emphasis& e, std::u32string_view rs, size_t from, size_t k, size_t reach) {
    return k >= 3 && k - 2 > from && rs[k - 2] == U'い' && rs[k - 1] == U'い' && !In(rs[k - 3], U"いぃ") &&
           (k - 2 - from >= 2 || IsKanjiRune(rs[k - 3])) && e.Reach(rs, from, k - 2) <= reach &&
           e.Tags(U"い").find('H') != std::string::npos;
}

// A character that ends a spoken phrase: punctuation, a closing bracket, a space, a mark
// of tone, or a line break.
bool IsPause(char32_t r) {
    return In(r, U"、。，．,.！？!?…‥」』）)］】♪☆★♥♡❤～~ 　\n") || output::IsClosingMark(r);
}

// Whether the い or う at rs[i - 1] ends a dictionary word of two or more characters and two or more kana
// of its vowel, plain or small, run from i to the end of the phrase: a drawl of that word, not いい
// (下さいいいい, お願いいいい, ちがうううう). The longest keys read from the start of the kana and kanji
// before it, each from the end of the last, end at i, after a kana that is no vowel (not もうい+いいい), or
// a verb or adjective stem in kanji ends right before the い (会いた+いいい). いい after a word that does
// not inflect is that いい drawn out (もういいぃいい). Not a word that goes on past i (気持ちいいいい), nor
// a vowel run alone (いいいい), nor one kana and its vowel (くうぅぅぅ).
bool PlainWordDrawl(const Emphasis& e, std::u32string_view rs, size_t i) {
    if (i < 2 || !In(rs[i - 1], U"いう")) return false;
    const char32_t plain = rs[i - 1], small = plain == U'い' ? U'ぃ' : U'ぅ';
    size_t end = i;
    while (end < rs.size() && (rs[end] == plain || rs[end] == small)) end++;
    if (end - i < 2) return false;
    if (end < rs.size() && !IsPause(rs[end]) && !In(rs[end], U"っッ")) return false;
    size_t start = i;
    while (start > 0 && i - start < kMaxKeyRunes && (IsHiraganaRune(rs[start - 1]) || IsKanjiRune(rs[start - 1]))) start--;
    // The longest keys read from start, each from the end of the last: the start of the one that ends at to,
    // or npos when a kana no key reads comes first (ぐやじいいい) or a key goes past to (気持ちいいいい). Before
    // いい the keys are those that end before it (もう, not もうい).
    auto lastKey = [&](size_t to, bool beforeIi = false) {
        for (size_t j = start; j < to;) {
            const size_t n = e.LongestKey(rs.substr(j, beforeIi ? to - j : rs.size() - j));
            if (n == 0 || j + n > to) return std::u32string_view::npos;
            if (j + n == to) return j;
            j += n;
        }
        return std::u32string_view::npos;
    };
    auto inflects = [&](size_t j, size_t to) { return e.Tags(rs.substr(j, to - j)).find_first_of("MH") != std::string::npos; };
    // いい after a word that does not inflect (もう, まだ), not after a verb form (会いた+いいいい).
    if (plain == U'い' && rs[i - 2] == U'い' && i >= 3 && !In(rs[i - 3], U"いぃっ")) {
        const size_t k = lastKey(i - 2, true);
        if (k != std::u32string_view::npos && !inflects(k, i - 2)) return true;
    }
    if (In(rs[i - 2], U"あいうえおぁぃぅぇぉっ") ||
        (!IsKanjiRune(rs[i - 2]) && (i < 3 || (!IsHiraganaRune(rs[i - 3]) && !IsKanjiRune(rs[i - 3]))))) {
        return false;
    }
    const bool lone = start == 0 || (!IsHiraganaRune(rs[start - 1]) && !IsKanjiRune(rs[start - 1]));
    if (const size_t k = lastKey(i); k != std::u32string_view::npos) return i - k >= 2 && !(k == start && lone && rs[k] == plain);
    const size_t k = lastKey(i - 1);
    return k != std::u32string_view::npos && HasKanji(rs.substr(k, i - 1 - k)) && inflects(k, i - 1);
}

// The drawn marks that stand for the vowel kana of rs[i:end] dropped after a word: one
// for each when there are three or more (やめてぇぇぇ), none for one or two (やめてぇ).
// A shout's っ that the marks take closes the last drawn syllable with ㅅ: AbsorbClip.
std::u32string Drawn(std::u32string_view rs, size_t i, size_t end) {
    size_t n = 0;
    for (size_t k = i; k < end; k++) n += rs[k] != U'ー' && rs[k] != U'～';
    return n >= 3 ? std::u32string(std::min<size_t>(n, 16), kDrawnMark) : std::u32string();
}

// The end of the shout's っ and ッ after rs[end] that drawn marks take, and marks with
// output::kClipMark added when they take one (やめてぇぇぇっ 그만둬어어엇).
size_t AbsorbClip(std::u32string_view rs, size_t end, std::u32string& marks) {
    size_t to = end;
    while (!marks.empty() && to < rs.size() && In(rs[to], U"っッ")) to++;
    if (to > end) marks.push_back(output::kClipMark);
    return to;
}

// The marks of the stretch rs[i:end) after a word (spec SND-23). Its ー and ～ count when it has any
// (よぉーし is one), else its vowel kana. One is a lengthening, which the restore stage writes as ~
// (そうだねー 그러게~, 田村ー！ 타무라~!); two or more ー or ～ are a lengthening each, up to five, which
// it writes at the end of a phrase as the vowel of the syllable before (田村ーーー！ 타무라아아아!); two
// or more vowel kana after an honorific are a drawn mark each (さああああん 씨이이이이).
// After an honorific the vowel kana count when it has any and a ー or ～ after them ends the stretch
// (くぅぅん～ 구우운, さぁ～ん 씨~; vowelsFirst).
// Whether before ends in a cute sound ending of ending.cute-sound, whose stretch Korean writes as ~
// (にゃーー 냥~).
bool CuteEnding(std::u32string_view before) {
    for (const std::string_view member : dict::ClassMembers(HDTRANS_CLASS("ending.cute-sound"))) {
        if (before.ends_with(DecodeText(member))) return true;
    }
    return false;
}

// A run of ～ the author typed with no ー stays ～, as many as typed (待て～～～！ 기다려~~~!), and after a
// cute sound ending (にゃ, みゃ, ぴょ: 냥, 먀, 뾰) any run is one lengthening (にゃーー 냥~).
std::u32string StretchMarks(std::u32string_view rs, size_t i, size_t end, bool vowelsFirst = false, bool cute = false) {
    const size_t dashes = static_cast<size_t>(std::count_if(rs.begin() + static_cast<std::ptrdiff_t>(i), rs.begin() + static_cast<std::ptrdiff_t>(end), IsDash));
    const size_t bars = static_cast<size_t>(std::count(rs.begin() + static_cast<std::ptrdiff_t>(i), rs.begin() + static_cast<std::ptrdiff_t>(end), U'ー'));
    const size_t vowels = end - i - dashes;
    const bool byVowels = vowelsFirst ? vowels > 0 : dashes == 0;
    const size_t n = byVowels ? vowels : dashes;
    if (n == 0) return {};
    if (cute) return std::u32string(1, kLengthenMark);
    if (!byVowels && bars == 0 && dashes >= 2) return std::u32string(dashes, U'～');
    if (n == 1) return std::u32string(1, kLengthenMark);
    if (byVowels && vowelsFirst) return std::u32string(std::min<size_t>(n, 16), kDrawnMark);
    return std::u32string(std::min<size_t>(n, 5), kLengthenMark);
}

// Whether the word that ends at rs[at] is said twice right before it (待って待って before ぇぇ).
bool CopiedBefore(std::u32string_view rs, size_t at) {
    for (size_t n = 2; n <= 8 && 2 * n <= at; n++) {
        if (rs.substr(at - n, n) == rs.substr(at - 2 * n, n)) return true;
    }
    return false;
}

// Whether the word of two kana or more that ends at rs[at] is said again right after the っ
// run rs[at:end] and that copy ends at a っ, punctuation or the end: the っ then clips the word
// and is no emphasis inside a longer one (だめっだめっ, だめっだめ！; not きんっきんに きんきん or
// じゃっじゃーん).
bool CopiedAfter(std::u32string_view rs, size_t at, size_t end) {
    for (size_t n = 2; n <= 8 && n <= at && end + n <= rs.size(); n++) {
        const size_t after = end + n;
        const std::u32string_view word = rs.substr(at - n, n);
        if (word.find_first_of(U"っッ") != std::u32string_view::npos) break;
        if (word == rs.substr(end, n) &&
            (after == rs.size() || In(rs[after], U"っッ、。，,！？!?…‥」』）) 　\n"))) {
            return true;
        }
    }
    return false;
}

// Whether rs[i:] ends a phrase: the end, a pause, or a shout's っ before one (だめーーっ！).
bool ShoutEnd(std::u32string_view rs, size_t i) {
    while (i < rs.size() && (rs[i] == U'っ' || rs[i] == U'ッ')) i++;
    return i >= rs.size() || IsPause(rs[i]);
}

// The length of the tail of a sulky tag of ending.taunt (よーだ, もんねーっだ) whose drawn mark
// starts at i and ends at end, after a word and before a pause or the end; 0 when there is none.
// After a kana of ending.taunt-not-after the tag is ようだ spelled long (夢のよーだ).
size_t TauntTail(std::u32string_view rs, size_t i, size_t end) {
    for (const std::string_view member : dict::ClassMembers(HDTRANS_CLASS("ending.taunt"))) {
        const std::u32string t = DecodeText(member);
        const size_t d = static_cast<size_t>(std::find_if(t.begin(), t.end(), IsDash) - t.begin());
        if (d == 0 || d >= t.size() || i < d + 1) continue;
        const std::u32string_view head = std::u32string_view(t).substr(0, d), tail = std::u32string_view(t).substr(d + 1);
        if (rs.substr(i - d, d) != head || !IsWordRune(rs[i - d - 1]) || rs.substr(end, tail.size()) != tail ||
            dict::InClassRune(HDTRANS_CLASS("ending.taunt-not-after"), rs[i - d - 1])) {
            continue;
        }
        if (end + tail.size() >= rs.size() || IsPause(rs[end + tail.size()])) return tail.size();
    }
    return 0;
}

// The ーs and ぇs of the e row, at least one ー, of rs[i:end] (てぇー, せー).
bool LongE(std::u32string_view rs, size_t i, size_t end) {
    bool dash = false;
    for (size_t k = i; k < end; k++) {
        if (rs[k] != U'ー' && rs[k] != U'ぇ') return false;
        dash = dash || rs[k] == U'ー';
    }
    return dash;
}

// The kana after which a drawn small vowel is dropped (ていとくぅ, ないでぇ, なのぉ): the word
// stage reads them only without it.
constexpr std::u32string_view kDrawlKana = U"てでのるだくぐよ";

// Whether the ね at rs[k] is the sentence particle and not the casual negative (知らねー,
// じゃねー): after だ よ の す る う, after わ of a sentence end (いいわね), after た
// that does not end a kanji stem (疲れたね, not 勝たね), after an adjective's い (いいね,
// 眠いね, not 誰もいね), after のか, and after ごめん, さん, ちゃん, くん.
bool ParticleNe(std::u32string_view rs, size_t k) {
    if (k < 2) return false;
    const char32_t p = rs[k - 1], q = rs[k - 2];
    if (In(p, U"だよのするう")) return true;
    if (p == U'わ') return In(q, U"いるただすよ");
    if (p == U'た') return !IsKanjiRune(q);
    if (p == U'い') return In(q, U"いしたなく") || IsKanjiRune(q);
    if (p == U'か') return q == U'の';
    if (p == U'ん') return In(q, U"めさゃく");
    return false;
}

// Whether a lengthening run at rs[i:] that ends a phrase may be written as ～ after the
// word before it: after a kanji that ends no verb or adjective stem (提督ー), or after
// hiragana in a run of two or more characters, except a kana of the e row other than
// the end of a word that is no verb or adjective stem (だめー), the て of a te form or an
// imperative (待ってー, 助けてー, 待てー; not the casual たい of やりてー), the で of a te
// form (読んでー, ないでー) and the particle ね (casual forms such as やべー, 知らねー stay);
// not the particle さ, nor な after る or て, which reads as a prohibition before ～.
bool LengthensWord(const Emphasis& e, std::u32string_view rs, size_t from, size_t i) {
    const char32_t prev = rs[i - 1];
    if (IsKanjiRune(prev)) return !e.EndsInStem(rs, from, i);
    if (prev == U'だ' && i >= 2 && In(rs[i - 2], U"」』）)")) return true;  // the copula after a quote (「左手」だぁぁぁ)
    if (IsSmallVowel(prev) || i < 2 || (!IsHiraganaRune(rs[i - 2]) && !IsKanjiRune(rs[i - 2])) || IsSmallVowel(rs[i - 2])) {
        return false;  // a lone kana: ほー, よー, ぃやぁ, すぅー
    }
    if (prev == U'さ') return false;                       // 提督さぁー: the particle さ
    if (prev == U'な' && In(rs[i - 2], U"るて")) return false;  // あげるなー, やめてなー: a request or a prohibition
    if (HiraganaVowel(prev) != 3) return true;
    // A word of the e row that is no verb or adjective stem (だめー; not やべー, the casual
    // forms of adjectives).
    if (e.WordEnds(rs, from, i) && !e.StemTagged(rs, from, i, "MH")) return true;
    if (prev == U'て') {
        const char32_t q = rs[i - 2];
        return In(q, U"っん") || HiraganaVowel(q) == 3 || IsKanjiRune(q);  // not the casual たい: やりてー
    }
    if (prev == U'で') {
        const char32_t q = rs[i - 2];
        return q == U'ん' || (q == U'い' && i >= 3 && rs[i - 3] == U'な');
    }
    // The particle ね also follows an adjectival noun in kanji (大切ねー; not the casual 出ねー or
    // 関係ねー, a noun and ねー for ない).
    // After と or 下さい it is drawn out only right before ！ or the end (しないとねー！), where the
    // dash would stay as written; elsewhere the dash stays as it does after a noun (朝ねー。).
    const auto beforeExclaim = [&] {
        size_t j = i;
        while (j < rs.size() && IsDash(rs[j])) j++;
        return j == rs.size() || In(rs[j], U"！!");
    };
    const bool toOrKudasai = rs[i - 2] == U'と' || (rs[i - 2] == U'い' && i >= 3 && rs[i - 3] == U'さ');
    return prev == U'ね' && (ParticleNe(rs, i - 1) || (IsKanjiRune(rs[i - 2]) && e.StemTagged(rs, from, i - 1, "G")) ||
                             (toOrKudasai && beforeExclaim()));
}

// How rest goes on from a verb that the dictionary has under key (行 + こう, 回 + った, 出 + す): 2 with
// a written conjugation ending, 1 with only the bare stem of an ichidan verb before its auxiliaries (出ない,
// 付けなよ, 付けんと; さ only as させ, され and ら only as られ), 0 not at all.
int ConjugatesFrom(const dict::Snapshot& snap, std::u32string_view key, std::u32string_view rest) {
    // 来 is the kanji of くる, which the dictionary keeps as a word of its own.
    if (key == U"来") {
        for (int kind = 0; kind <= 13; kind++) {
            if (word::Conjugation(kind, 0) != "くる") continue;
            for (int b = 0; b < word::kConjugationBranches; b++) {
                const std::u32string f = DecodeText(word::Conjugation(kind, b));
                if (f.size() > 1 && rest.starts_with(std::u32string_view(f).substr(1))) return 2;
            }
            // The き and こ stems alone take auxiliaries as an ichidan stem does (来ます, 来ない, 来られる).
            if (!rest.empty() && (In(rest[0], U"まなたてずん") || rest.starts_with(U"させ") || rest.starts_with(U"され") ||
                                  rest.starts_with(U"られ"))) {
                return 1;
            }
        }
    }
    const std::string text = EncodeText(key);
    const std::vector<dict::Candidate> records = snap.RetrieveRecords(text, dict::LookupMode::General);
    int best = 0;
    for (const dict::Candidate& c : records) {
        if (c.codes == nullptr || c.codes->partText.size() != 4 || c.codes->partText[0] != 'M') continue;
        const int kind = c.codes->partText[3] - '0';
        const bool ichidan = word::Conjugation(kind, 5) == "よう";
        for (int b = 0; b < word::kConjugationBranches; b++) {
            const std::u32string f = DecodeText(word::Conjugation(kind, b));
            if (!f.empty() && (f.front() == U'(' || f == U"XX")) continue;
            if (!f.empty() && rest.starts_with(f)) return 2;
            if (f.empty() && ichidan && !rest.empty() && In(rest[0], U"るれろよたてなまずん")) best = 1;
            if (f.empty() && ichidan && (rest.starts_with(U"させ") || rest.starts_with(U"され") || rest.starts_with(U"られ"))) best = 1;
        }
    }
    return best;
}

// Whether the dictionary has w as a word other than a proper noun.
bool CommonWord(const dict::Snapshot& snap, std::u32string_view w) {
    const std::string text = EncodeText(w);
    const std::vector<dict::Candidate> records = snap.RetrieveRecords(text, dict::LookupMode::General);
    for (const dict::Candidate& c : records) {
        if (c.codes != nullptr && c.codes->partText != "N130") return true;
    }
    return false;
}

}  // namespace

// The volitional said without its う before the end, a mark, a drawl or a particle (帰ろ 帰ろう, 行こか 行こうか,
// どうしよ どうしよう, 勉強しよっ): a verb in kanji whose volitional the dictionary spells with the kana and う
// (godan only: 見よ is also the old imperative), or し of する after kanji, どう, そう, こう, ああ or where a
// clause starts (not わたしよ, はなしよ). ど before しよ where a clause starts is どう said short (どしよう).
std::string RewriteClippedVolitional(std::string_view text, const dict::Snapshot& snap) {
    std::u32string rs = DecodeText(text);
    bool changed = false;
    constexpr std::u32string_view kClauseStart = U"「『（(。！？!?…‥、 　";
    constexpr std::u32string_view kMarks = U"？?！!。、…‥」』）)";
    // Whether what follows character q ends the clipped form: the end, a mark, a drawl, a shout's っ
    // or っと before a mark (帰ろっ！, 描こっと; not っか or the っ of 積もった), or か, よ, ね, な before
    // the end or a mark.
    const auto ends = [&](size_t q) {
        if (q >= rs.size() || In(rs[q], kMarks) || In(rs[q], U"ー～〜")) return true;
        if (rs[q] == U'っ') {
            // っと said with the volitional before the end or a mark (描こっと 描こうっと 그려야지).
            if (q + 1 < rs.size() && rs[q + 1] == U'と') return q + 2 >= rs.size() || In(rs[q + 2], kMarks) || In(rs[q + 2], U"ー～〜");
            return q + 1 >= rs.size() || In(rs[q + 1], kMarks);
        }
        if (!In(rs[q], U"かよねな")) return false;
        return q + 1 >= rs.size() || In(rs[q + 1], kMarks) || In(rs[q + 1], U"ー～〜なね");
    };
    // The う put in after character at; a drawl after it is one ～ before a mark or the end and dropped
    // before kana (どうしよー どうしよう～, しよーかな しようかな, しよーぜ しようぜ, しよーっと しようっと).
    const auto insert = [&](size_t at) {
        rs.insert(rs.begin() + static_cast<std::ptrdiff_t>(at + 1), U'う');
        size_t q = at + 2;
        size_t run = q;
        while (run < rs.size() && In(rs[run], U"ー～〜")) run++;
        if (run > q) {
            const bool on = run < rs.size() && (IsHiraganaRune(rs[run]) || rs[run] == U'っ');
            rs.erase(q, run - q);
            if (!on) rs.insert(rs.begin() + static_cast<std::ptrdiff_t>(q), U'～');
        }
        changed = true;
    };
    // A godan or ichidan volitional drawn out is the drawl pass's (帰ろー, 捨てよー, 頑張ろー).
    const auto drawn = [&](size_t q) { return q < rs.size() && In(rs[q], U"ー～〜"); };
    const auto isKey = [&](std::u32string_view w) { return !snap.RetrieveRecords(EncodeText(w), dict::LookupMode::General).empty(); };
    for (size_t i = 0; i + 3 < rs.size(); i++) {
        // どーしよ, そーしよ: the う of どう, そう and こう drawn out.
        if (In(rs[i], U"どそこ") && In(rs[i + 1], U"ー～") && rs[i + 2] == U'し' && rs[i + 3] == U'よ') {
            rs[i + 1] = U'う';
            changed = true;
        }
    }
    for (size_t i = 0; i + 1 < rs.size(); i++) {
        if (rs[i] == U'ど' && rs[i + 1] == U'し' && i + 2 < rs.size() && rs[i + 2] == U'よ' && (i == 0 || In(rs[i - 1], kClauseStart))) {
            rs.insert(rs.begin() + static_cast<std::ptrdiff_t>(i + 1), U'う');
            changed = true;
            continue;
        }
        // Said again straight after itself it ends too (どうしよどうしよ).
        const bool again = i >= 2 && i + 6 <= rs.size() && std::u32string_view(rs).substr(i + 2, 4) == std::u32string_view(rs).substr(i - 2, 4);
        if (rs[i] != U'し' || rs[i + 1] != U'よ' || (i + 2 < rs.size() && In(rs[i + 2], U"うぅ")) || (!ends(i + 2) && !again)) continue;
        const std::u32string_view two = i >= 2 ? std::u32string_view(rs).substr(i - 2, 2) : std::u32string_view();
        bool after = i == 0 || In(rs[i - 1], kClauseStart) || two == U"どう" || two == U"そう" || two == U"こう" || two == U"ああ";
        if (!after && i >= 2 && IsKanjiRune(rs[i - 1]) && IsKanjiRune(rs[i - 2])) {
            // A noun of two or more kanji that the dictionary has before する (勉強しよ), not a noun in し
            // (仲良し, 裏返し, 倍返し).
            size_t start = i - 2;
            while (start > 0 && IsKanjiRune(rs[start - 1])) start--;
            after = isKey(std::u32string_view(rs).substr(start, i - start)) && !isKey(std::u32string_view(rs).substr(start, i + 1 - start)) &&
                    !In(rs[i - 1], U"返") && (start == 0 || !In(rs[start - 1], U"おご"));
        }
        if (!after) continue;
        insert(i + 1);
    }
    for (size_t i = 1; i < rs.size(); i++) {
        if (!In(rs[i], U"こごそとのぼもろ") || !IsKanjiRune(rs[i - 1]) || (i + 1 < rs.size() && In(rs[i + 1], U"うぅ")) || drawn(i + 1) ||
            !ends(i + 1)) {
            continue;
        }
        size_t start = i - 1;
        while (start > 0 && IsKanjiRune(rs[start - 1])) start--;
        // The whole kanji run is the stem of a verb with that volitional (帰ろ, 行こ), or the run after a
        // noun of two kanji or more whose particle is dropped (元気出そ, 洗濯物干そ); before も, の and と,
        // which are also particles, only a stem that is no noun (not 力も, 生も, 野分と).
        const std::string volitional = EncodeText(std::u32string{rs[i], U'う'});
        bool verb = false, noun = false, ichidan = false;
        for (size_t k = start; k < i && !verb; k++) {
            if (k > start && (k - start < 2 || !isKey(std::u32string_view(rs).substr(start, k - start)))) continue;
            const std::string key = EncodeText(rs.substr(k, i - k));
            noun = ichidan = false;
            for (const dict::Candidate& c : snap.RetrieveRecords(key, dict::LookupMode::General)) {
                if (c.codes == nullptr || c.codes->partText.empty()) continue;
                noun = noun || c.codes->partText[0] == 'N';
                if (c.codes->partText.size() != 4 || c.codes->partText[0] != 'M') continue;
                const std::string_view v = word::Conjugation(c.codes->partText[3] - '0', 5);
                verb = verb || v == volitional;
                ichidan = ichidan || v == "よう";  // 居ろ is the imperative of 居る, but 着こ the volitional of 着く
            }
            if (verb) start = k;
        }
        if (!verb || (ichidan && rs[i] == U'ろ') || (noun && In(rs[i], U"もぼのと")) || isKey(std::u32string_view(rs).substr(start, i + 1 - start))) {
            continue;
        }
        insert(i);
    }
    // The auxiliaries ちゃう, じゃう and ていく, でいく after a verb said without the う of their volitional
    // (変えちゃお 바꿔 버리자, 食べていこ 먹고 가자): ちゃお and じゃお after a kana other than お or a kanji
    // (not ちゃおちゃお), ていこ and でいこ after a kana or a kanji.
    for (size_t i = 1; i + 1 < rs.size(); i++) {
        const std::u32string_view at = std::u32string_view(rs).substr(i);
        size_t last = 0;
        const bool katakanaBefore = i >= 2 && rs[i - 1] == U'っ' && rs[i - 2] >= U'ァ' && rs[i - 2] <= U'ヺ';  // not チアっちゃお
        if ((at.starts_with(U"ちゃお") || at.starts_with(U"じゃお")) && rs[i - 1] != U'お' && !katakanaBefore &&
            !std::u32string_view(rs).substr(0, i).ends_with(U"ただ")) {  // not ただじゃおかない
            last = i + 2;
        }
        if (at.starts_with(U"ていこ") || at.starts_with(U"でいこ")) last = i + 2;
        if (last == 0 || last >= rs.size() || (!IsHiraganaRune(rs[i - 1]) && !IsKanjiRune(rs[i - 1])) ||
            (last + 1 < rs.size() && In(rs[last + 1], U"うぅ")) || drawn(last + 1) ||
            !(ends(last + 1) || (last + 1 < rs.size() && In(rs[last + 1], U" 　")))) {
            continue;
        }
        // おかない said after ちゃ or じゃ is 置かない (生かしちゃおかねえ, ただじゃおかない), not the volitional.
        const std::u32string_view on = std::u32string_view(rs).substr(last + 1);
        if (on.starts_with(U"かー")) continue;
        if (on.starts_with(U"かな") || on.starts_with(U"かね") || on.starts_with(U"かぬ") || on.starts_with(U"かん")) {
            const std::u32string_view next = on.substr(2);
            if (on.starts_with(U"かぬ") || on.starts_with(U"かん") || next.starts_with(U"い") || next.starts_with(U"く") ||
                next.starts_with(U"え") || next.starts_with(U"ぇ") || next.starts_with(U"ー")) {
                continue;
            }
        }
        insert(last);
    }
    // An ichidan stem before よ (寝よか, もう起きよ, 成功させよな): only where it is plainly said, before か or a
    // closing な or ね, or after もう,
    // そろそろ, 早く or さあ, since 見よ, 考えよ alone are also the old imperative and 過ぎよ the noun 過ぎ.
    for (size_t i = 1; i < rs.size(); i++) {
        if (rs[i] != U'よ' || (i + 1 < rs.size() && In(rs[i + 1], U"うぅ")) || drawn(i + 1) || !ends(i + 1)) continue;
        size_t start = i;
        while (start > 0 && i - start < 2 && IsHiraganaRune(rs[start - 1]) && !In(rs[start - 1], U"よ")) start--;
        if (start == 0 || !IsKanjiRune(rs[start - 1])) continue;
        while (start > 0 && IsKanjiRune(rs[start - 1])) start--;
        // か, or な and ね that close the line (成功させよな 성공시키자, 寝よね), say the volitional plainly.
        const bool said = i + 1 < rs.size() &&
                          (rs[i + 1] == U'か' || (In(rs[i + 1], U"なね") && (i + 2 >= rs.size() || In(rs[i + 2], kMarks))));
        if (i >= 2 && (std::u32string_view(rs).substr(i - 2, 2) == U"過ぎ" || std::u32string_view(rs).substr(i - 2, 2) == U"すぎ")) continue;  // 落ち込み過ぎよ
        const std::u32string_view before = std::u32string_view(rs).substr(0, start);
        const bool cue = before.ends_with(U"もう") || before.ends_with(U"そろそろ") || before.ends_with(U"早く") ||
                         before.ends_with(U"さあ") || before.ends_with(U"さぁ");
        if (!said && !cue) continue;
        // Not the imperative of a godan verb before the particle よ (言えよ, 行けよ): an e-row kana whose
        // u-row with the stem is a verb.
        if (const size_t e = std::u32string_view(U"えけげせてねべめれ").find(rs[i - 1]); e != std::u32string_view::npos && IsKanjiRune(rs[i - 2])) {
            const std::string stem = EncodeText(rs.substr(start, i - 1 - start));
            const std::string godan = EncodeText(std::u32string{U"おこごそとのぼもろ"[e], U'う'});
            bool imperative = false;
            for (const dict::Candidate& c : snap.RetrieveRecords(stem, dict::LookupMode::General)) {
                imperative = imperative || (c.codes != nullptr && c.codes->partText.size() == 4 && c.codes->partText[0] == 'M' &&
                                            word::Conjugation(c.codes->partText[3] - '0', 5) == godan);
            }
            if (imperative) continue;
        }
        const std::string key = EncodeText(rs.substr(start, i - start));
        bool verb = false, noun = false;
        for (const dict::Candidate& c : snap.RetrieveRecords(key, dict::LookupMode::General)) {
            verb = verb || (c.codes != nullptr && c.codes->partText.size() == 4 && c.codes->partText[0] == 'M' &&
                            word::Conjugation(c.codes->partText[3] - '0', 5) == "よう");
            noun = noun || (c.codes != nullptr && !c.codes->partText.empty() && c.codes->partText[0] == 'N');
        }
        // Before a closing な or ね a stem that is also a noun keeps the particle よね (そんな感じよね 그런 느낌이지).
        if (noun && !(i + 1 < rs.size() && rs[i + 1] == U'か') && !cue) verb = false;
        // A causative in させ of a word the dictionary has is an ichidan verb too (成功させよな 성공시키자).
        if (!verb && i >= start + 3 && std::u32string_view(rs).substr(i - 2, 2) == U"させ") verb = isKey(std::u32string_view(rs).substr(start, i - 2 - start));
        if (!verb) continue;
        insert(i);
    }
    return changed ? EncodeText(rs) : std::string(text);
}

// A one-kanji noun drawn out where its を or が is dropped (気ぃつけな 気をつけな, 目ぇ覚ませ 目を覚ませ, 手ぇ出すな
// 手を出すな, 気ぃついたら 気がついたら): the drawl written as the particle of the dictionary idiom of the noun
// that reads furthest with the rest conjugating from it.
std::string RewriteDrawnObject(std::string_view text, const dict::Snapshot& snap) {
    std::u32string rs = DecodeText(text);
    bool changed = false;
    for (size_t i = 0; i + 2 < rs.size(); i++) {
        if (!IsKanjiRune(rs[i]) || (i > 0 && IsKanjiRune(rs[i - 1]))) continue;
        size_t j = i + 1;
        while (j < rs.size() && j - i <= 3 && In(rs[j], U"ぃぇィェー～〜")) j++;
        if (j == i + 1 || j >= rs.size() || !(IsHiraganaRune(rs[j]) || IsKanjiRune(rs[j]))) continue;
        // The particle whose idiom key reads furthest with the rest conjugating from it (気ぃつけな 気をつけ,
        // 気ぃついた 気がつ, 目ぇ回った 目が回, 手ぇ出すな 手を出); none when neither fits.
        // On a tie a written ending wins over a bare stem (手ぇ出さないで 手を出さ, not 手が出 + さ).
        char32_t particle = 0;
        size_t best = 0;
        int bestHow = 0;
        for (const char32_t p : {U'が', U'を'}) {
            std::u32string with = std::u32string{rs[i], p};
            for (size_t k = j; k < rs.size() && k < j + 5; k++) {
                with.push_back(rs[k]);
                const int how = ConjugatesFrom(snap, with, std::u32string_view(rs).substr(k + 1));
                if (how > 0 && (with.size() > best || (with.size() == best && how > bestHow))) {
                    best = with.size();
                    bestHow = how;
                    particle = p;
                }
            }
        }
        if (particle == 0) continue;
        rs = rs.substr(0, i + 1) + std::u32string(1, particle) + rs.substr(j);
        changed = true;
    }
    return changed ? EncodeText(rs) : std::string(text);
}

// The ッ, long marks and small vowels that draw out the imperative of a godan verb before the quoting と
// or って, written as if they were not there (跪けッと言った 跪けと言った, 跪けッて 跪けって, 跪けェって
// 跪けって): the bare order before them quotes. The e-row kana after a kanji stem whose dictionary verb
// has that order (跪 of 跪く); と that begins a ておく contraction (とく, とけ, とい) is no quote.
std::string RewriteDrawnQuotedOrder(std::string_view text, const dict::Snapshot& snap) {
    std::u32string rs = DecodeText(text);
    bool changed = false;
    constexpr std::u32string_view kERow = U"えけげせてねべめれ";
    for (size_t i = 1; i + 2 < rs.size(); i++) {
        const size_t e = kERow.find(rs[i]);
        if (e == std::u32string_view::npos || !IsKanjiRune(rs[i - 1])) continue;
        size_t j = i + 1;
        while (j < rs.size() && In(rs[j], U"ッっーァィゥェォぇ") && !(j == i + 1 && rs[j] == U'っ')) j++;
        if (j == i + 1 || j >= rs.size()) continue;
        const std::u32string_view on = std::u32string_view(rs).substr(j);
        const bool to = on.starts_with(U"と") && !on.starts_with(U"とく") && !on.starts_with(U"とけ") && !on.starts_with(U"とい") &&
                        !on.starts_with(U"とか") && !on.starts_with(U"とこ") && !on.starts_with(U"とっ") && !on.starts_with(U"ときゃ");
        const bool tte = on.starts_with(U"て") && In(rs[j - 1], U"っッ");
        if (!to && !tte) continue;
        size_t start = i - 1;
        while (start > 0 && i - start < 4 && IsKanjiRune(rs[start - 1])) start--;
        const std::string godan = EncodeText(std::u32string{U"おこごそとのぼもろ"[e], U'う'});
        bool order = false;
        for (size_t k = start; k < i && !order; k++) {
            const std::string key = EncodeText(rs.substr(k, i - k));
            for (const dict::Candidate& c : snap.RetrieveRecords(key, dict::LookupMode::General)) {
                order = order || (c.codes != nullptr && c.codes->partText.size() == 4 && c.codes->partText[0] == 'M' &&
                                  word::Conjugation(c.codes->partText[3] - '0', 5) == godan);
            }
        }
        if (!order) continue;
        rs = rs.substr(0, i + 1) + (tte ? std::u32string(U"っ") : std::u32string()) + rs.substr(j);
        changed = true;
    }
    return changed ? EncodeText(rs) : std::string(text);
}

std::string RewriteVolitionalSo(std::string_view text, const dict::Snapshot& snap) {
    const std::u32string rs = DecodeText(text);
    std::u32string out;
    size_t at = 0;
    for (size_t i = 1; i + 3 <= rs.size(); i++) {
        if (rs[i] != U'そ' || rs[i + 1] != U'っ' || rs[i + 2] != U'か' || !IsKanjiRune(rs[i - 1])) continue;
        if (i + 3 < rs.size() && !In(rs[i + 3], U"なねぁあー～？?！!。、…‥」』）)")) continue;
        size_t start = i - 1;
        while (start > 0 && IsKanjiRune(rs[start - 1])) start--;
        // The longest kanji run before そ that the dictionary has decides (了解 is a noun, 見逃 a
        // verb stem).
        bool verb = false;
        for (size_t k = start; k < i; k++) {
            const std::string key = EncodeText(rs.substr(k, i - k));
            const std::vector<dict::Candidate> records = snap.RetrieveRecords(key, dict::LookupMode::General);
            if (records.empty()) continue;
            for (const dict::Candidate& c : records) {
                if (c.codes != nullptr && c.codes->partText.size() == 4 && c.codes->partText[0] == 'M' &&
                    word::Conjugation(c.codes->partText[3] - '0', 5) == "そう") {
                    verb = true;
                }
            }
            break;
        }
        if (!verb) continue;
        out.append(rs, at, i + 1 - at);
        out.push_back(U'う');
        at = i + 2;
    }
    if (at == 0) return std::string(text);
    out.append(rs, at, std::u32string::npos);
    return EncodeText(out);
}

namespace {

// Whether the drawn kana of run from v of rs on, hs in hiragana, end where a fused ending may end
// (FusedTailAt).
bool DrawnRunEnds(std::u32string_view rs, std::u32string_view hs, size_t v, std::u32string_view run, bool katakana) {
    if (v >= rs.size() || !In(hs[v], run) || !DrawnKana(rs[v], katakana)) return false;
    size_t q = v;
    while (q < rs.size() && In(hs[q], run) && DrawnKana(rs[q], katakana)) q++;
    return FusedTailAt(rs, q, katakana);
}

// Whether character f of rs, hs in hiragana, may be the fused kana of a match of FusedAdjectiveAt
// at f - 5 to f or of FusedWishAt at f: a kana of the e or i row, or the え or ぇ after a kanji, with
// drawn kana up to FusedTailAt.
bool FusedAnchor(std::u32string_view rs, std::u32string_view hs, size_t f) {
    const char32_t c = rs[f];
    if (!In(c, U"えぇ") && (f + 1 == rs.size() || !In(rs[f + 1], U"えぇいぃー～エェイィ"))) return false;
    if (f > 0 && IsKanjiRune(rs[f - 1]) && In(c, U"えぇ") && DrawnRunEnds(rs, hs, f, kFusedE, false)) return true;
    if (c == U'て') {
        size_t q = f + 1;
        while (q < rs.size() && In(hs[q], kFusedE) && DrawnKana(rs[q], false)) q++;
        if (q > f + 1 && LikenessAt(rs, f, q)) return true;
    }
    const bool katakana = IsKatakanaRune(c);
    if (!katakana && !IsHiraganaRune(c)) return false;
    const int row = HiraganaVowel(hs[f]);
    // A fused い has no stem (FusedOrigins).
    if ((row != 1 && row != 3 && hs[f] != U'ぇ') || hs[f] == U'い' || (katakana && (row == 1 || hs[f] == U'え'))) return false;
    if (c == U'ぇ' && FusedTailAt(rs, f + 1, false)) return true;  // a small ぇ alone (ちっちぇ)
    return DrawnRunEnds(rs, hs, f + 1, row == 1 ? kFusedI : kFusedE, katakana);
}

// Whether character f of rs may be the first っ of a match of ClippedAdjectiveAt at f - 4 to f - 1:
// after a kanji, or after a run of two to four hiragana that starts after no letter, then っ, before
// a mark or the end.
bool ClippedAnchor(std::u32string_view rs, size_t f) {
    if (f == 0 || !In(rs[f], kTsu)) return false;
    size_t q = f;
    while (q < rs.size() && In(rs[q], kTsu)) q++;
    if (IsKanjiRune(rs[f - 1])) return q == rs.size() || In(rs[q], U"！!？?。、…‥」』　 ");
    if (rs[f] != U'っ') return false;
    size_t start = f;
    while (start > 0 && f - start < 5 && IsHiraganaRune(rs[start - 1])) start--;
    if (f - start < 2 || f - start > 4 || (start > 0 && LetterAt(rs, start - 1))) return false;
    return q == rs.size() || In(rs[q], U"！!？?。」』");
}

// Whether line holds one of え, ぇ, ー, ～, い, ぃ, っ, ェ and エ, and characters that FusedAnchor or
// ClippedAnchor needs: a kana of the e row or of the i row other than い before a drawn kana, a kanji
// before え or ぇ, or a kanji or a hiragana before a run of っ or ッ that a mark or the end follows. One
// pass without allocation: most lines have neither.
bool AnchorPair(std::string_view line) {
    bool marked = false, paired = false, tsuRun = false;
    char32_t prev = 0;
    for (size_t i = 0; i < line.size();) {
        const auto b = static_cast<unsigned char>(line[i]);
        char32_t c = b;
        if (b >= 0xE0 && b < 0xF0 && i + 2 < line.size() && (static_cast<unsigned char>(line[i + 1]) & 0xC0) == 0x80 &&
            (static_cast<unsigned char>(line[i + 2]) & 0xC0) == 0x80) {
            c = static_cast<char32_t>(((b & 0x0F) << 12) | ((static_cast<unsigned char>(line[i + 1]) & 0x3F) << 6) |
                                      (static_cast<unsigned char>(line[i + 2]) & 0x3F));
            i += 3;
        } else {
            const text::Rune r = text::DecodeRune(line.substr(i));
            c = r.cp;
            i += r.size == 0 ? 1 : r.size;
        }
        if (tsuRun && c != U'っ' && c != U'ッ') {
            paired = paired || In(c, U"！!？?。、…‥」』　 ");
            tsuRun = false;
        }
        switch (c) {
        case U'え': case U'ぇ':
            paired = paired || IsKanjiRune(prev);
            [[fallthrough]];
        case U'ェ': case U'エ': case U'ー': case U'～': case U'い': case U'ぃ':
            marked = true;
            [[fallthrough]];
        case U'イ': case U'ィ':
            if (!paired) {
                const char32_t h = prev >= U'ァ' && prev <= U'ヶ' ? prev - 0x60 : prev;
                const int row = HiraganaVowel(h);
                paired = (row == 1 || row == 3 || h == U'ぇ') && h != U'い';
            }
            break;
        case U'っ':
        case U'ッ':
            marked = marked || c == U'っ';
            tsuRun = tsuRun || IsKanjiRune(prev) || IsHiraganaRune(prev);
            break;
        default:
            break;
        }
        if (marked && paired) return true;
        prev = c;
    }
    return marked && (paired || tsuRun);
}

// RewriteCasualAdjectives into rewritten; with rewritten null, whether it rewrites anything, found
// at the first match.
bool CasualAdjectives(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap, std::string* rewritten) {
    if (!AnchorPair(text)) return false;
    const std::u32string rs = DecodeText(text);
    const std::u32string hs = ToHiragana(rs);
    // The next FusedAnchor and ClippedAnchor at or after each character.
    std::vector<size_t> fusedAt(rs.size() + 1, rs.size()), clippedAt(rs.size() + 1, rs.size());
    for (size_t i = rs.size(); i-- > 0;) {
        fusedAt[i] = FusedAnchor(rs, hs, i) ? i : fusedAt[i + 1];
        clippedAt[i] = ClippedAnchor(rs, i) ? i : clippedAt[i + 1];
    }
    if (fusedAt[0] == rs.size() && clippedAt[0] == rs.size()) return false;
    const Emphasis e(ctx, snap);
    std::vector<std::pair<size_t, size_t>> sounds;
    bool soundsRead = false;
    // Whether one key of the sound lexicon reads all of [from, to) (すげぇ 대박, いたっ 아얏; not the ずり
    // of ずりぃ, nor ちっ and ちぇえ of ちっちぇえ).
    const auto heard = [&](size_t from, size_t to) {
        if (!soundsRead) {
            sounds = SoundKeySpans(text, ctx, snap);
            soundsRead = true;
        }
        return std::any_of(sounds.begin(), sounds.end(), [&](const auto& span) { return span.first <= from && to <= span.second; });
    };
    std::u32string out;
    size_t at = 0;
    for (size_t s = 0; s < rs.size(); s++) {
        if (!IsHiraganaRune(rs[s]) && !IsKatakanaRune(rs[s]) && !IsKanjiRune(rs[s])) continue;
        const bool fusedNear = fusedAt[s] - s <= 5 && fusedAt[s] < rs.size();
        const bool clippedNear = clippedAt[s] - s <= 4 && clippedAt[s] < rs.size();
        if (!fusedNear && !clippedNear) continue;
        if (const size_t end = fusedAt[s] == s ? FusedWishAt(e, rs, hs, s) : 0; end > 0 && !heard(s, end)) {
            if (rewritten == nullptr) return true;
            out.append(rs, at, s - at);
            out += U"たい";
            at = end;
            s = end - 1;
            continue;
        }
        FusedAdjective fused;
        if (fusedNear && FusedAdjectiveAt(e, rs, hs, s, fused) && !heard(s, fused.end)) {
            if (rewritten == nullptr) return true;
            out.append(rs, at, s - at);
            out += fused.full;
            at = fused.end;
            s = fused.end - 1;
            continue;
        }
        if (const size_t end = clippedNear ? ClippedAdjectiveAt(e, rs, s, ctx.extraBuiltin) : 0; end > 0 && !heard(s, end)) {
            if (rewritten == nullptr) return true;
            out.append(rs, at, s - at);
            size_t n = s;
            while (n < end && !In(rs[n], kTsu)) n++;
            out.append(hs, s, n - s);
            out.push_back(U'い');
            at = end;
            s = end - 1;
        }
    }
    if (at == 0) return false;
    out.append(rs, at, std::u32string::npos);
    *rewritten = EncodeText(out);
    return true;
}

}  // namespace

std::string RewriteCasualAdjectives(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    std::string rewritten;
    return CasualAdjectives(text, ctx, snap, &rewritten) ? rewritten : std::string(text);
}

bool HoldsCasualAdjective(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    return CasualAdjectives(text, ctx, snap, nullptr);
}

namespace {

// Whether text has the stem of a member of honorific.drawn-out (the member without its last
// character) followed by ー, ～ or a vowel kana: the only places RewriteDrawnHonorifics changes.
bool HasDrawnStem(std::string_view text) {
    for (const std::string_view member : dict::ClassMembers(HDTRANS_CLASS("honorific.drawn-out"))) {
        const std::u32string h = DecodeText(member);
        if (h.size() < 2) continue;
        const std::string stem = EncodeText(std::u32string_view(h).substr(0, h.size() - 1));
        for (size_t at = text.find(stem); at != std::string_view::npos; at = text.find(stem, at + 1)) {
            const std::u32string next = DecodeText(text.substr(at + stem.size(), 4));
            if (!next.empty() && (IsDash(next[0]) || IsSmallVowel(next[0]) || IsSmallVowel(next[0] - 1))) return true;
        }
    }
    return false;
}

// Whether text has a member of honorific.drawn-after followed by ー, ～ or a vowel kana.
bool HasDrawnAfter(std::string_view text) {
    for (const std::string_view member : dict::ClassMembers(HDTRANS_CLASS("honorific.drawn-after"))) {
        for (size_t at = text.find(member); at != std::string_view::npos; at = text.find(member, at + 1)) {
            const std::u32string next = DecodeText(text.substr(at + member.size(), 4));
            if (!next.empty() && (IsDash(next[0]) || IsSmallVowel(next[0]) || IsSmallVowel(next[0] - 1))) return true;
        }
    }
    return false;
}

}  // namespace

// Whether a name stands before the honorific at rs[i], which plain spells plainly in its h
// characters there: kanji or katakana, or two or more hiragana (みどりさああん; not the cry
// うくぅんん or the sound びちゃーん); not after a verb in its continuative, a stem of two or more
// characters that is no noun and one kana, or after a verb form of two or more characters that is
// no noun, where the stem starts before any noun or person name that ends at the honorific
// (かみつきさあん, お待たせちゃーん; not みどりさああん, つぐみちゃーん, みなさーん).
bool NameBefore(const Emphasis& e, std::u32string_view rs, std::u32string_view plain, size_t i, size_t h) {
    if (i == 0 || !(IsKatakanaRune(rs[i - 1]) || IsKanjiRune(rs[i - 1]) ||
                    (i > 1 && IsHiraganaRune(rs[i - 1]) && IsHiraganaRune(rs[i - 2])))) {
        return false;
    }
    if (!IsHiraganaRune(rs[i - 1])) return true;
    size_t from = i - 1;
    while (from > 0 && i - from < kMaxKeyRunes && (IsHiraganaRune(rs[from - 1]) || IsKanjiRune(rs[from - 1]))) from--;
    for (size_t j = from; j + 1 < i; j++) {
        // A noun before the honorific, or a word with it (おとうちゃん, みなさん).
        const std::u32string_view with = plain.substr(j, i - j + h);
        if (e.NounOrPerson(rs.substr(j, i - j)) || e.NounOrPerson(with) || !e.Tags(with).empty()) return true;
        const auto verb = [&](size_t to) {
            const std::string tags = e.Tags(rs.substr(j, to - j));
            return to - j >= 2 && tags.find_first_of("MH") != std::string::npos && tags.find('N') == std::string::npos;
        };
        if (verb(i - 1) || verb(i)) return false;
    }
    return true;
}

// Whether text before the honorific at rs[i], with the h characters of the honorific, ends in one
// of the words: those of honorific.drawn-out-word, which hold none (かいさん, 貴様, 俺様), or of
// greeting.honorific-end (おつかれさま).
bool EndsInWordOf(std::span<const std::string_view> words, std::u32string_view plain, size_t i, size_t h) {
    for (const std::string_view w : words) {
        const std::u32string word = DecodeText(w);
        if (word.size() >= h && i + h >= word.size() && plain.substr(i + h - word.size(), word.size()) == word) return true;
    }
    return false;
}

// The vowel the speaker draws an honorific of honorific.drawn-after out with: that of its last
// kana, or of its reading in honorific.kanji-reading (様=さま).
int DrawnVowel(std::u32string_view h) {
    for (const std::string_view pair : dict::ClassMembers(HDTRANS_CLASS("honorific.kanji-reading"))) {
        const std::u32string p = DecodeText(pair);
        const size_t eq = p.find(U'=');
        if (eq != std::u32string::npos && eq + 1 < p.size() && std::u32string_view(p).substr(0, eq) == h) {
            return HiraganaVowel(p.back());
        }
    }
    return HiraganaVowel(h.back());
}

std::string RewriteDrawnHonorifics(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    if (!HasDrawnStem(text) && !HasDrawnAfter(text)) return std::string(text);
    std::u32string rs = DecodeText(text);
    const Emphasis e(ctx, snap);
    bool changed = false;
    // The sound spans of the line, read once and moved along with each rewrite after them.
    std::vector<std::pair<size_t, size_t>> spans;
    bool spansRead = false;
    const auto rewrite = [&](std::u32string next, size_t oldEnd) {
        const size_t grown = next.size(), was = rs.size();
        for (auto& sp : spans) {
            if (sp.first >= oldEnd) sp = {sp.first + grown - was, sp.second + grown - was};
        }
        rs = std::move(next);
        changed = true;
    };
    for (const std::string_view member : dict::ClassMembers(HDTRANS_CLASS("honorific.drawn-out"))) {
        const std::u32string h = DecodeText(member);
        if (h.size() < 2) continue;
        const std::u32string_view stem = std::u32string_view(h).substr(0, h.size() - 1);
        const int v = HiraganaVowel(stem.back());
        if (v < 0) continue;
        for (size_t i = 0; i + stem.size() + 1 < rs.size(); i++) {
            if (std::u32string_view(rs).substr(i, stem.size()) != stem) continue;
            size_t end = i + stem.size();
            // ー, ～ or the small or plain kana of the vowel (each plain vowel follows its small one).
            while (end < rs.size() &&
                   (IsDash(rs[end]) || (HiraganaVowel(rs[end]) == v && (IsSmallVowel(rs[end]) || IsSmallVowel(rs[end] - 1))))) {
                end++;
            }
            if (end == i + stem.size() || end >= rs.size() || rs[end] != h.back()) continue;
            // The end of a sound that the sound stage reads from before it, no honorific or ちゃんと
            // (がちゃーん, ぽちゃーんと, どくーんと; not ケンくぅん or こどもがちゃーんと).
            if (!spansRead) {
                spans = SoundSpans(EncodeText(rs), ctx, snap);
                spansRead = true;
            }
            if (const auto sp = std::upper_bound(spans.begin(), spans.end(), std::pair<size_t, size_t>(i, 0));
                sp != spans.begin() && std::prev(sp)->first < i && std::prev(sp)->second > end) {
                continue;
            }
            size_t last = end + 1;
            while (last < rs.size() && rs[last] == h.back()) last++;  // the ん drawn too (さああんん)
            // After a greeting or an interjection that starts a word, a familiar tag: the phrase with
            // the lengthening (おはようちゃーん 좋은 아침~, お待たせちゃーん 기다렸지~).
            if (dict::InClass(HDTRANS_CLASS("honorific.phrase-tag"), EncodeText(h))) {
                bool phrase = false;
                size_t start = i;
                std::u32string casual;  // the spelling of honorific.phrase-tag-word the tag gives the phrase
                for (size_t j = i; j > 0 && i - j < kMaxKeyRunes && !phrase && (IsHiraganaRune(rs[j - 1]) || IsKanjiRune(rs[j - 1]));) {
                    j--;
                    if (j > 0 && (IsHiraganaRune(rs[j - 1]) || IsKanjiRune(rs[j - 1]) || IsKatakanaRune(rs[j - 1]))) continue;
                    const std::u32string_view p = std::u32string_view(rs).substr(j, i - j);
                    const std::u32string key = ToKatakana(p);
                    for (const SoundRow& s : SoundRows(key[0], ctx.extraBuiltin)) phrase = phrase || (s.phrase && s.intj && s.key == key);
                    phrase = phrase || e.Tags(p).find('A') != std::string::npos;
                    for (const std::string_view tag : dict::ClassMembers(HDTRANS_CLASS("honorific.phrase-tag-word"))) {
                        const std::u32string m = DecodeText(tag);
                        const size_t eq = m.find(U'=');
                        if (std::u32string_view(m).substr(0, eq) != p) continue;
                        phrase = true;
                        if (eq != std::u32string::npos) casual = m.substr(eq + 1);
                    }
                    start = j;
                }
                if (phrase) {
                    std::u32string next = Spliced(rs, i, std::u32string(1, kLengthenMark), last);
                    if (!casual.empty()) next = Spliced(next, start, casual, i);
                    rewrite(std::move(next), last);
                    continue;
                }
            }
            // The honorific spelled plainly, and the longest dictionary word it starts there.
            std::u32string plain = Spliced(rs, i, h, last);
            if (EndsInWordOf(dict::ClassMembers(HDTRANS_CLASS("honorific.drawn-out-word")), plain, i, h.size())) continue;
            const size_t word = e.LongestKey(std::u32string_view(plain).substr(i));
            if (word <= h.size() && !NameBefore(e, rs, plain, i, h.size())) continue;
            // A longer word takes the lengthening after the shortest key that goes on past the
            // honorific (ちゃんと in ちゃ～んと出撃, not the key ちゃんと出).
            size_t shortest = word;
            for (size_t n = h.size() + 1; n < word; n++) {
                if (!e.Tags(std::u32string_view(plain).substr(i, n)).empty()) {
                    shortest = n;
                    break;
                }
            }
            const size_t mark = i + std::max(shortest, h.size());
            // The honorific, alone or ending a word, takes drawn marks: the restore stage writes its last
            // syllable drawn out. A word that goes on past it takes the lengthening.
            if (word > h.size()) {
                plain.insert(plain.begin() + static_cast<std::ptrdiff_t>(mark), kLengthenMark);  // ちゃーんと 제대로~
            } else {
                // Drawn out by one stretch mark, the honorific keeps its syllable and takes one lengthening
                // (くーん 군~); by two or more its syllable is drawn out with a drawn mark for
                // each (くぅぅん 구우운, ちゃぁあぁあぁん 짜아아아아앙; StretchMarks). A ー or ～ right after the
                // honorific ends the stretch and adds no mark (くぅぅん～ 구우운).
                size_t tail = 0;
                while (mark + tail < plain.size() && IsDash(plain[mark + tail])) tail++;
                plain.erase(mark, tail);
                const std::u32string marks = StretchMarks(rs, i + stem.size(), end, true);
                plain.insert(static_cast<size_t>(mark), marks);
                i = mark + marks.size() - 1;
            }
            rewrite(std::move(plain), last);
            if (word > h.size()) i = mark;
        }
    }
    // An honorific of honorific.drawn-after drawn out after itself and a name before a pause or the
    // end (姫さまぁ 공주님~, 様ーっ), with the marks of the drawn honorifics above.
    for (const std::string_view member : dict::ClassMembers(HDTRANS_CLASS("honorific.drawn-after"))) {
        const std::u32string h = DecodeText(member);
        const int v = DrawnVowel(h);
        for (size_t i = 0; i + h.size() < rs.size(); i++) {
            if (std::u32string_view(rs).substr(i, h.size()) != h || i == 0) continue;
            // After a name, maybe drawn out with small vowels, or ending a greeting only (姫様ぁ,
            // 田中様ぁぁぁ, 姉ぇさまぁ, お疲れさまぁ), and not ending a word that holds no honorific
            // (貴様ぁ, 俺様ぁ).
            size_t name = i;
            while (name > 1 && IsSmallVowel(rs[name - 1]) && !IsHiraganaRune(rs[name - 2])) name--;
            if (EndsInWordOf(dict::ClassMembers(HDTRANS_CLASS("honorific.drawn-out-word")), rs, i, h.size()) ||
                !(NameBefore(e, rs, rs, name, h.size()) || EndsInWordOf(dict::ClassMembers(HDTRANS_CLASS("greeting.honorific-end")), rs, i, h.size()))) {
                continue;
            }
            size_t end = i + h.size();
            while (end < rs.size() && (IsDash(rs[end]) || (v >= 0 && HiraganaVowel(rs[end]) == v && (IsSmallVowel(rs[end]) || IsSmallVowel(rs[end] - 1))))) end++;
            if (end == i + h.size()) continue;
            size_t after = end;
            while (after < rs.size() && rs[after] == U'っ') after++;
            if (after < rs.size() && !IsPause(rs[after])) continue;
            // The vowel kana are the marks; a ー or ～ after them ends the stretch (様ぁ～ 님~), and a ー or ～
            // alone counts (様ーっ 님~).
            std::u32string marks = StretchMarks(rs, i + h.size(), end, true);
            if (after > end && marks.size() >= 2 && marks.front() != U'～') marks.push_back(output::kClipMark);
            rs = Spliced(rs, i + h.size(), marks, after);
            i += h.size() + marks.size() - 1;
            changed = true;
        }
    }
    return changed ? EncodeText(rs) : std::string(text);
}

namespace {

// Whether the run of ～ at [i, end) after the kanji at i - 1 draws out a verb or adjective stem before
// its ending (寒～い, 面白～い, 見～て, 行～こう, 会～いたい): an adjective stem, or a verb in kanji whose
// conjugation the kana after the run start (間違～った, 今行～く), at the start of a word. After a noun or a noun of する, before a word such as そして,
// it is a mark of its own (死亡～そして転生～, 猫～そして). A ー or a small vowel after a kanji stays a
// drawl (気ーつけな, 気ぃつけ).
bool KanjiStemDrawn(const Emphasis& e, const dict::Snapshot& snap, std::u32string_view rs, size_t from, size_t i, size_t end) {
    if (e.StemTagged(rs, from, i, "H")) return true;
    size_t start = i - 1;
    while (start > from && IsKanjiRune(rs[start - 1])) start--;
    for (size_t k = start; k < i; k++) {
        if (ConjugatesFrom(snap, rs.substr(k, i - k), rs.substr(end)) == 0) continue;
        // The stem starts a word where the kanji before it read as the longest common words from the start
        // of the run (毎日 + 来～て, 本当 + 行～く, 今 + 行～く); not inside one (変化～して).
        size_t at = start;
        while (at < k) {
            size_t to = at + 1;
            for (size_t q = i; q > at + 1; q--) {
                if (CommonWord(snap, rs.substr(at, q - at))) {
                    to = q;
                    break;
                }
            }
            at = to;
        }
        return at == k;
    }
    return false;
}

// A ～ or 〜 that splits a word the earlier stages do not draw out: after katakana and before kana, a
// word of three kana or more or an adjective stem (タ〜イム タイム, ヤバ〜い ヤバい), between a kana said twice that makes an adjective or a verb (い～い
// いい), or after a kana of the e or o row that starts its hiragana run where its long vowel spelled
// out makes a word of three kana or more (て～とく ていとく); and a small vowel right after a kanji adjective stem before its い
// (痛ぁい 痛い). The word must be a content word of the dictionary (a noun, a verb or an adjective, no
// interjection) that no word of the text as written covers. A ～ after a word that then ends its phrase draws it out (ヤバい～).
// The kana that start an adjective's ending after its stem: い, かった, くない, ければ, そう.
constexpr std::u32string_view kAdjectiveEndingStarts = U"いかくけそイカクケソ";
// The kana that start the copula or a particle after a noun: だ, です, じゃ, よ, ね, な, わ.
constexpr std::u32string_view kAfterNounStarts = U"だでじよねなわ";
// The final particles a speaker draws out at the end of a phrase (いいよぉ, だねぇ).
constexpr std::u32string_view kFinalParticles = U"よねなわさぞぜ";
// The kana that start a particle or the copula after a word.
constexpr std::u32string_view kParticleStarts = U"だでじよねなわかのをがにはもとへや";
// The particles after which a word of two kana starts its phrase (それはそぉだね, 彼はそぉ言って).
constexpr std::u32string_view kPhraseParticles = U"はをもへのにとが";

// A small vowel kana of the vowel of the hiragana before it, at k, inside a run of kana that goes on after it
// (こわぁい, 眠くなぁい, かぁわいそう, なぁるほど, まぁた回す): where the text m read without it reads a key from from..k-1 past
// it, the end of the longest such key in m, else 0. Not before ん (うぅん, ねぇん), the plain kana of the vowel (ああぁ: a
// cry) or a familiar honorific (しぃちゃん: a nickname); two or more small vowels are drawn marks (いたぁぁぁい). Where the
// key starts inside the kana (the なぁ of だなぁいいね), the kana after the small vowel start no word of two kana or more
// that the key does not take in. Where the key starts at the drawn kana and that starts a word, at the start of the
// kana or after a whole word (the まぁ of まぁね, the か of これかぁなんだ, the なぁ of それなぁに), the key goes on past such
// a word, and a key of one kana past the mark ends before a kanji or katakana (まぁた回す また; not まぁね 뭐 그렇지).
size_t DrawnKanaEnd(const Emphasis& e, std::u32string_view rs, std::u32string_view m, size_t from, size_t k, size_t end, size_t* keyStart) {
    const int v = HiraganaVowel(rs[k - 1]);
    if (v < 0 || end != k + 1 || rs[k] != kEmphasisVowels[v][0] || rs[end] == U'ん' || rs[end] == kEmphasisVowels[v][1] ||
        Nickname(rs.substr(end))) {
        return 0;
    }
    // A word written with marks in more than one place is a drawn word (かぁいぃよぅ), read by the drawn path.
    for (size_t q = from; q < rs.size() && (q < k || IsHiraganaRune(rs[q])); q++) {
        if (q != k && IsSmallVowel(rs[q])) return 0;
    }
    // A word written with the mark is read as it is (かぁいい, てめぇ, なぁに); the drawn kana with the mark alone
    // (なぁ, まぁ) is the cry the mark may be dropped from.
    for (size_t j = from; j < k; j++) {
        const size_t n = e.LongestKey(rs.substr(j));
        if (j + n > k && (j + 1 < k || j + n > end)) return 0;
    }
    size_t best = 0, start = 0;
    for (size_t j = from; j < k; j++) {
        size_t n = e.LongestKey(m.substr(j));
        // An adjective stem counts with the first kana of its ending (こわ|い of こわぁい).
        if (j + n <= k && In(m[k], kAdjectiveEndingStarts) && e.Tags(m.substr(j, k - j)).find('H') != std::string::npos) n = k + 1 - j;
        if (j + n > k && j + n > best) {
            best = j + n;
            start = j;
        }
    }
    if (best == 0) return 0;
    *keyStart = start;
    size_t word = start;  // the start of the run of kana and kanji
    while (word > 0 && start - word < 6 && (IsHiraganaRune(rs[word - 1]) || IsKanjiRune(rs[word - 1]))) word--;
    const bool inside = start > word && IsHiraganaRune(rs[start - 1]);
    // A particle after a word ends the phrase before the drawn kana too (あれは|なぁに).
    const bool afterParticle = start >= 2 && In(rs[start - 1], U"はをもへのにと") &&
                               (IsHiraganaRune(rs[start - 2]) || IsKanjiRune(rs[start - 2]) || IsKatakanaRune(rs[start - 2]) || rs[start - 2] == U'ー');
    const bool spoken = start == k - 1 && (start == word || afterParticle || !e.Tags(rs.substr(word, start - word)).empty());
    if (!inside && !spoken) return best;
    // The word that starts after the mark, kanji included (the お前 of なぁお前).
    const size_t own = e.LongestKey(rs.substr(end));
    if (own >= 2 && (spoken ? best <= k + own : best < k + own)) return 0;
    if (spoken && best == k + 1 && (best >= m.size() || !(IsKanjiRune(m[best]) || IsKatakanaRune(m[best])))) return 0;
    return best;
}

// A small vowel at k after a hiragana that spells out the long vowel of a word (ねぇちゃん ねえちゃん, おいしぃね
// おいしい, そぉだね そう, もぉ、 もう, どぉして どうして): the text t with the mark at full size, after a kana of its own vowel also
// the long mark or the い or う the long vowel is written with (おぉい おーい, せんせぇ せんせい, おはよぉ おはよう), where a key of
// t takes the full vowel in and starts in from..k-1; spelled gets the kana. The key is a word of the dictionary, no particle or cry alone (ねぇ,
// なぁ stay as written), no person of the name layer (ゆぅき stays as written), and a key of the kana and its vowel alone
// starts its run or follows a particle (the よぉ of だよぉ is a drawn ending); with whole, the key starts at from or at k-1 after a particle. The end of the key that starts first, the
// longer of two that start together, else 0; start gets where it starts.
size_t LongVowelEnd(const Emphasis& e, std::u32string_view rs, size_t from, size_t k, char32_t& spelled, size_t& start, bool whole = false) {
    const int v = HiraganaVowel(rs[k - 1]);
    int s = 0;
    while (s < 5 && kEmphasisVowels[s][0] != rs[k]) s++;
    if (v < 0 || s == 5) return 0;
    // After an o-row kana the long mark first (おぉい おーい), then the う of the long vowel (とぉさん とうさん, not
    // とお|さん), then the vowel at full size; a later spelling wins only with a key that starts first or reaches
    // further. A ぇ is the vowel at full size only (ねぇさん ねえさん): the い of the long vowel would read the
    // rough ねぇ, てぇ, めぇ of ない, たい, まえ as other words (おめぇ, してぇ).
    char32_t full[3] = {v == s && s == 4 ? U'ー' : 0, 0, kEmphasisVowels[s][1]};
    if (v == s && s == 4) full[1] = U'う';
    size_t best = 0;
    // The text from from with the vowel spelled out, as far as a key reaches past the mark; text(j) starts at j of rs.
    std::u32string u(rs.substr(from, std::min(rs.size() - from, k - from + kMaxKeyRunes + 1)));
    const auto text = [&](size_t j) { return std::u32string_view(u).substr(j - from); };
    for (const char32_t c : full) {
        if (c == 0) continue;
        u[k - from] = c;
        for (size_t j = from; j < k; j++) {
            // With whole the key starts at from, or right before the mark after a particle (彼はそぉ。, 彼はそぉ言って).
            // A particle that makes a particle with the kana is that particle drawn out (the にも of ゆうきにもぉ、); one
            // hiragana alone before the particle is a kana of a name called (ともこぉ, さとこぉ, ちはこぉ).
            const bool afterParticle = j >= 2 && In(rs[j - 1], kPhraseParticles) && LetterAt(rs, j - 2) &&
                                       (!IsHiraganaRune(rs[j - 2]) || (j >= 3 && LetterAt(rs, j - 3))) &&
                                       e.Tags(rs.substr(j - 1, 2)).find_first_of("PS") == std::string::npos;
            if (whole && j != from && !(j + 1 == k && afterParticle)) continue;
            std::string tags;
            // At the end of a word only the keys themselves (ししょぉ is no 支障).
            size_t n = whole ? e.LongestKey(text(j)) : e.LongestWord(text(j), tags);
            if (whole) tags = n > 0 ? e.Tags(text(j).substr(0, n)) : std::string();
            // A noun drawn out at the end of a word is a call, which the kana noun may read as a homophone (ししょぉ).
            if (whole && tags.find_first_not_of('N') == std::string::npos) continue;
            // An adjective stem counts with the い of its ending (おいし|い of おいしぃね); a stem that ends in the vowel
            // still lacks its ending (気持ちい of 気持ちぃ).
            bool stem = false;
            if (j + n <= k + 1 && c == U'い' && e.Tags(text(j).substr(0, k - j)).find('H') != std::string::npos) {
                n = k + 1 - j;
                tags = "H";
                stem = true;
            }
            if (j + n <= k || (best > 0 && (j > start || (j == start && j + n <= best)))) continue;
            if (j + n == k + 1 && !stem && tags.find('H') != std::string::npos) continue;
            // A mark of another vowel right after the first kana of the key spells a sound (どぅわっ, てぃ), no long vowel.
            if (v != s && j + 1 == k) continue;
            const std::u32string_view key = text(j).substr(0, n);
            if (tags.find_first_not_of("PSUT") == std::string::npos || e.NamesPerson(key)) continue;
            // A key that ends in the kana's own vowel or the long mark is a cry, read by the drawn path (やあ, まあ, ねえ,
            // いやあ of いやぁだ); one that ends in the vowel of a verb is a drawn ending (the してい of ましてぇ).
            if (j + n == k + 1 && !stem &&
                (c == U'ー' || c == kEmphasisVowels[s][1] || tags.find_first_not_of('M') == std::string::npos)) {
                continue;
            }
            // A word of two kana starts its phrase, at the start, after a mark or after a particle (それはそぉだね; not
            // the particle of 訓練もぉ), with a mark of the kana's own vowel (not the どぅ of どぅわっ), no final particle drawn
            // out (よぉ, ぜぇ), and is an adverb of manner or degree (もう, そう, どう).
            const bool phraseStart = j == 0 || !(IsHiraganaRune(rs[j - 1]) || IsKatakanaRune(rs[j - 1]) || IsKanjiRune(rs[j - 1])) || afterParticle;
            if (n == 2 && (v != s || !phraseStart || In(rs[k - 1], kFinalParticles) || tags.find_first_of("EGA") == std::string::npos)) continue;
            // A word of three kana or more that starts after the mark inside the key and goes past it leaves the text as
            // written (the ちゃんと of ねぇちゃんと聞いて, the なんて of まぁなんて; not the んの of じぃちゃんの).
            bool crossed = false;
            for (size_t q = k + 1; q < j + n && !crossed; q++) {
                const size_t far = e.LongestKey(text(q));
                crossed = far >= 3 && q + far > j + n;
            }
            // A key that starts inside a word as written is no word of its own (the かあさん of はるかぁさん); the particle
            // the key follows starts no such word (the はこ of 彼はこぉ言った).
            // A person of the name layer of three kana or more that starts the kana and ends at the drawn kana is a name
            // drawn out (ともこぉさん; not the ともこ of まこともこぉ).
            for (size_t i = from; i < j && !crossed; i++) {
                crossed = (!(afterParticle && i + 1 == j) && i + e.LongestKey(rs.substr(i)) > j) ||
                          (k - i >= 3 && (i == from || !IsHiraganaRune(rs[i - 1])) && e.NamesPerson(rs.substr(i, k - i)));
            }
            if (crossed) continue;
            best = j + n;
            start = j;
            spelled = c;
            break;
        }
    }
    // A word as written that takes the mark in and reaches as far keeps it (てめぇ, かぁいい); the drawn kana and its
    // mark alone (しぃ of おいしぃ) are no such word.
    for (size_t j = from; j < k && best > 0; j++) {
        const size_t far = j + e.LongestKey(rs.substr(j));
        if (far > k && far >= best && (j + 1 < k || far > k + 1)) return 0;
    }
    return best;
}

bool MidWordStretch(std::u32string& rs, const Emphasis& e, const LineContext& ctx, const dict::Snapshot& snap) {
    bool changed = false;
    const auto inWord = [](char32_t r) { return IsHiraganaRune(r) || IsKatakanaRune(r) || IsKanjiRune(r); };
    for (size_t k = 1; k < rs.size(); k++) {
        const char32_t c = rs[k];
        const bool tilde = c == U'～' || c == U'〜';
        const bool small = IsSmallVowel(c) && (IsKanjiRune(rs[k - 1]) || IsHiraganaRune(rs[k - 1]));
        if (!tilde && !small) continue;
        size_t end = k;
        while (end < rs.size() && rs[end] == c) end++;
        // A ～ after a whole noun or adjectival noun of three kana or more before its particle, copula or って draws the
        // word out (なめらか〜な肌 なめらかな, すてき〜って すてきって, ほんと〜に): the mark goes, so the word meets its ending.
        if (tilde && end < rs.size() && IsHiraganaRune(rs[k - 1]) && (In(rs[end], kParticleStarts) || rs[end] == U'っ')) {
            size_t from = k;
            while (from > 0 && k - from <= kMaxKeyRunes && IsHiraganaRune(rs[from - 1])) from--;
            const std::u32string_view w = std::u32string_view(rs).substr(from, k - from);
            if (w.size() >= 3 && (from == 0 || !IsKanjiRune(rs[from - 1])) && e.Tags(w).find_first_of("NG") != std::string::npos) {
                rs.erase(k, end - k);
                changed = true;
                k--;
                continue;
            }
        }
        // A small vowel that ends its word spells out the long vowel (もぉ、 もう, かわいそぉ かわいそう), unless a word
        // as written takes the mark in (てめぇ).
        if (small && IsHiraganaRune(rs[k - 1]) && end == k + 1 &&
            (end == rs.size() || !(IsHiraganaRune(rs[end]) || IsKatakanaRune(rs[end]) || rs[end] == U'ー' || rs[end] == U'～' || rs[end] == U'〜'))) {
            // The key takes in the whole word from the start of its run (ほんとぉ ほんとう; not the よぅ of 高いよぅ or
            // the てぇ of しちゃってぇ, drawn endings).
            size_t from = k - 1, start = 0;
            while (from > 0 && k - from <= kMaxKeyRunes && inWord(rs[from - 1])) from--;
            char32_t spelled = 0;
            // A word with a final particle drawn out is read by the drawn path (いい|よぉ, not いいよう).
            const std::u32string_view head = std::u32string_view(rs).substr(from, k - 1 - from);
            const bool particle = !head.empty() && In(rs[k - 1], kFinalParticles) && e.LongestKey(head) == head.size();
            const size_t best = k - from <= kMaxKeyRunes && !particle ? LongVowelEnd(e, rs, from, k, spelled, start, true) : 0;
            bool written = false;
            for (size_t j = from; j < k && best > 0 && !written; j++) written = j + e.LongestKey(std::u32string_view(rs).substr(j)) >= end;
            if (best > 0 && !written) {
                rs[k] = spelled;
                changed = true;
            }
            continue;
        }
        if (end >= rs.size()) continue;
        const char32_t prev = rs[k - 1], next = rs[end];
        if (!inWord(prev) || !(IsHiraganaRune(next) || IsKatakanaRune(next)) || IsSmallVowel(next) || next == U'ー' ||
            next == U'っ' || next == U'ッ') {
            k = end - 1;
            continue;
        }
        // A kana said again before a word that starts with it is a stutter (お～お前, あ～あなた), no word
        // drawn out.
        const bool goodStem = next == U'い' && e.Tags(std::u32string_view(&prev, 1)).find('H') != std::string::npos;  // い～い
        // い～い draws out いい; where a phrase starts and the whole いい follows, the い is said again, a
        // stutter written with the comma that stutters say (い～いいね い、いいね 조, 좋네).
        if (goodStem && end + 1 < rs.size() && rs[end + 1] == U'い' && (k == 1 || !inWord(rs[k - 2]))) {
            rs.replace(k, end - k, U"、");
            changed = true;
            continue;
        }
        if (prev == next && !goodStem && e.LongestKey(std::u32string_view(rs).substr(end)) >= 2) {
            k = end - 1;
            continue;
        }
        size_t from = k - 1;
        while (from > 0 && k - from < 6 && inWord(rs[from - 1])) from--;
        // The word that starts in from..k-1 of t and reaches past position k, its end, or 0.
        const auto reach = [&](const std::u32string& t, size_t minLen, bool adjectiveOnly = false) {
            size_t best = 0;
            for (size_t j = from; j < k; j++) {
                const std::string text = EncodeText(std::u32string_view(t).substr(j, std::min(t.size() - j, kMaxKeyRunes)));
                for (const dict::Candidate& cand : snap.GetWordInfo(text, dict::LookupMode::General, ctx.lookup).list) {
                    const std::string_view part = cand.codes != nullptr ? cand.codes->partText : std::string_view();
                    // An adjective stem counts with the first kana of its ending (すご|い of す～ごい, すご|か of
                    // す～ごかった, うま|そ of う～まそう).
                    size_t n = text::RuneCount(cand.source);
                    if (!part.empty() && part[0] == 'H' && j + n < t.size() && In(t[j + n], kAdjectiveEndingStarts)) n++;
                    if (n < minLen || j + n <= k || part.size() < 3 || !In(part[0], adjectiveOnly ? U"H" : U"NIMHG") || part[2] == '3') continue;
                    best = std::max(best, j + n);
                }
            }
            return best;
        };
        std::u32string m;
        size_t best = 0;
        if (small) {
            m = rs.substr(0, k) + rs.substr(end);
            if (IsHiraganaRune(prev)) {
                size_t dropStart = 0, longStart = 0;
                best = DrawnKanaEnd(e, rs, m, from, k, end, &dropStart);
                // The long vowel spelled out wins where its word starts before the one read without the mark
                // (おいし|い of おいしぃね, not し|ね) or starts there too and reaches further (まぁた stays また, よぉし よし). Not
                // before ん (なぁんだ, こぉんな: drawn).
                char32_t spelled = 0;
                const size_t longEnd = end == k + 1 && rs[end] != U'ん' ? LongVowelEnd(e, rs, from, k, spelled, longStart) : 0;
                // The word read without the mark from the same start, its end in rs (よ|し of よぉし, なに of なぁに).
                const size_t bare = longEnd > 0 ? longStart + e.LongestKey(std::u32string_view(m).substr(longStart)) : 0;
                const size_t bareEnd = bare > k ? bare + 1 : bare;
                if (longEnd > bareEnd && (best == 0 || longStart < dropStart || (longStart == dropStart && longEnd > best + 1))) {
                    m = rs;
                    m[k] = spelled;
                    best = longEnd;
                }
            } else if (m[k] == U'い') {
                // An adjective stem, or a kanji the dictionary conjugates with the い (重ぉい 重い).
                for (size_t j = from; j < k && best == 0; j++) {
                    const std::u32string_view stem = std::u32string_view(m).substr(j, k - j);
                    if (e.Tags(stem).find('H') != std::string::npos || ConjugatesFrom(snap, stem, std::u32string_view(m).substr(k)) == 2) best = k + 1;
                }
            }
        } else if (IsKatakanaRune(prev)) {
            // A katakana word of three kana or more (タイム; not ザ～ラ, which may be a name).
            m = rs.substr(0, k) + rs.substr(end);
            best = reach(m, 3);
            // A katakana adjective stem before its い (ヤバ〜い ヤバい).
            for (size_t j = from; j < k && best == 0 && m[k] == U'い'; j++) {
                if (e.Tags(std::u32string_view(m).substr(j, k - j)).find('H') != std::string::npos) best = k + 1;
            }
        } else if (IsHiraganaRune(prev) && prev == next && IsHiraganaRune(next)) {
            m = rs.substr(0, k) + rs.substr(end);
            best = reach(m, 2);
            if (best > 0 && (from != k - 1 || e.Tags(std::u32string_view(m).substr(k - 1, best - k + 1)).find_first_of("HM") == std::string::npos)) {
                best = 0;
            }
            // An adjective stem said again before its い (い～い いい).
            if (best == 0 && from == k - 1 && m[k] == U'い' && e.Tags(std::u32string_view(m).substr(k - 1, 1)).find('H') != std::string::npos) {
                best = k + 1;
            }
        } else if (IsHiraganaRune(prev) && IsHiraganaRune(next)) {
            const int v = HiraganaVowel(prev);
            // The word starts at the kana before the mark, which starts its hiragana run (て～とく; not the
            // particle of 追い込みますよ～ついて), and goes on two kana or more past the mark (ていとく; not
            // うんめい|お, すごう|い). An adjective without the mark first (お～いし～い おいし～い), then a word with
            // the long vowel of an e- or o-row kana spelled out.
            const bool starts = k == 1 || !IsHiraganaRune(rs[k - 2]);
            if (starts && next != U'ん') {
                // Only an adjective drawn out (おいし～い): before another word the kana is a sound of its
                // own (あ～そこ 아~거기).
                m = rs.substr(0, k) + rs.substr(end);
                best = reach(m, 3);
                const auto adjective = [&](size_t len) { return e.Tags(std::u32string_view(m).substr(k - 1, len)).find('H') != std::string::npos; };
                const auto drawn = [&] { return best >= k + 2 && (adjective(best - k + 1) || (In(m[best - 1], kAdjectiveEndingStarts) && adjective(best - k))); };
                // A longer word that is no adjective (うまそう) leaves the adjective stem with its ending (うま|そう).
                if (!drawn()) best = reach(m, 3, true);
                if (!drawn()) best = 0;
            }
            if (best == 0 && (v == 3 || v == 4) && starts && next != U'っ' && next != U'ん') {
                m = Spliced(rs, k, v == 3 ? U"い" : U"う", end);
                best = reach(m, 3);
                if (best < k + 3) best = 0;
            }
            // A short word whose bare first vowel the mark draws out (い～な いいな, い～や いいや, う～そ うそ):
            // after い the long vowel spelled out, after う the mark dropped, makes a dictionary key from the
            // vowel past the mark. The vowel opens its word (no kanji or kana before it), and the kana after
            // the mark start no word of two kana or more that stands on its own, or the key takes that word in
            // too. An ending (なあ, かな, です) stands on no word of its own; a verb stem only with its ending
            // after it (そだ of う～そだよ is no word). After い, the text read without the mark wins where the い
            // starts a word across it that takes the copula or a particle after a noun (い～やだ いやだ, い～やよ
            // いやよ): いい is an adjective and takes no だ.
            if (best == 0 && (prev == U'い' || prev == U'う') && (k == 1 || !inWord(rs[k - 2])) && next != U'ん') {
                const std::u32string_view vowel = prev == U'い' ? U"い" : U"";
                const std::u32string t = Spliced(rs, k, vowel, end);
                const size_t key = e.LongestKey(std::u32string_view(t).substr(k - 1));
                const size_t past = k - 1 + key;  // the end of the key in t
                const size_t after = k + vowel.size();  // where the kana after the mark start in t
                // Whether the key of n kana that starts rest is a word of its own there: no ending (なあ, かな,
                // です), a verb stem only before its ending (not そだ of そだよ), and the end, a mark or a particle
                // after it (not そで of そでしょ).
                const std::u32string_view rest = std::u32string_view(rs).substr(end);
                const size_t own = e.LongestKey(rest);
                const auto standsAlone = [&](size_t n) {
                    const std::string tags = e.Tags(rest.substr(0, n));
                    if (tags.find_first_of("SUT") != std::string::npos) return false;
                    if (tags.find_first_not_of('M') == std::string::npos) return ConjugatesFrom(snap, rest.substr(0, n), rest.substr(n)) > 0;
                    return n >= rest.size() || !IsHiraganaRune(rest[n]) || In(rest[n], kParticleStarts);
                };
                const bool ownWord = own >= 2 && standsAlone(own);
                // After い read without the mark, a noun across it before the copula or a particle (いや of い～やだ).
                std::u32string u;
                size_t noun = 0;
                if (!vowel.empty() && past == after) {
                    u = rs.substr(0, k) + rs.substr(end);
                    const std::u32string_view word = std::u32string_view(u).substr(k - 1);
                    const size_t n = e.LongestKey(word);
                    if (n >= 2 && n < word.size() && In(word[n], kAfterNounStarts) && e.Tags(word.substr(0, n)).find('N') != std::string::npos) noun = n;
                }
                if (noun > 0) {
                    m = u;
                    best = k - 1 + noun;
                } else if (key >= 2 && past >= after + (vowel.empty() ? 1 : 0) && (!ownWord || past >= after + own)) {
                    m = t;
                    best = past;
                }
            }
        }
        if (best == 0) {
            k = end - 1;
            continue;
        }
        // Not where the text as written holds a word across the mark that reaches as far (お～い is a key,
        // but おいしい goes further).
        bool written = false;
        for (size_t j = from; j < k && !written; j++) {
            const size_t far = j + e.LongestKey(std::u32string_view(rs).substr(j));
            written = far > end && far - (end - k) + (m.size() + (end - k) - rs.size()) >= best;
        }
        if (written) {
            k = end - 1;
            continue;
        }
        if (tilde && (best >= m.size() || (!inWord(m[best]) && !In(m[best], U"～〜ー")))) m.insert(best, 1, U'～');
        rs = std::move(m);
        changed = true;
    }
    return changed;
}

}  // namespace

namespace {

// The start of the run of kana and kanji that ends at character i of rs, at most twelve characters back.
size_t RunStart(std::u32string_view rs, size_t i) {
    size_t st = i;
    while (st > 0 && i - st < kMaxKeyRunes && (IsHiraganaRune(rs[st - 1]) || IsKanjiRune(rs[st - 1]))) st--;
    return st;
}

// Whether the run of ー or ～ at [i, j) of rs draws out the last syllable of a word, or of the question かい or the
// copula じゃん after words, that ends a phrase (りょうかーい, ないんかーい, いるじゃーん, ございま～す): the text without
// the run, the lengthening after the word.
bool DrawnLastSyllable(const Emphasis& e, std::u32string& rs, size_t i, size_t j, bool extra) {
    const char32_t prev = rs[i - 1], next = rs[j];
    const size_t st = RunStart(rs, i);
    const bool jan = prev == U'ゃ' && next == U'ん' && i >= 2 && rs[i - 2] == U'じ';
    if (jan) {
        // Not the clang after a particle, a て form, a polite end or an interjection (見てじゃーん, ほらじゃーん), or
        // before its と (鐘がじゃーんと).
        const std::u32string_view before = std::u32string_view(rs).substr(st, i - 2 - st);
        if (st + 2 >= i || In(rs[i - 3], U"ゃがをではにもとて") || !e.ReadsTo(rs, i - 2)) return false;
        const size_t half = before.size() / 2;
        const bool twice = half > 1 && before.substr(0, half) == before.substr(half);
        // Not a word that is said with じゃん as a predicate (そうじゃん, いやじゃん).
        bool ended = Emphasis::Interjection(twice ? before.substr(half) : before, extra) &&
                     !dict::InClass(HDTRANS_CLASS("sound.jan-predicate"), EncodeText(before));
        for (const std::u32string_view end : {U"ください", U"下さい", U"です", U"ます", U"から"}) ended = ended || before.ends_with(end);
        if (ended) {
            rs.insert(i - 2, 1, U' ');  // the clang is a word of its own
            return true;
        }
        // Nor a phrase the sound lexicon draws out (すごいじゃーん).
        if (Emphasis::LexiconKey(ToKatakana(std::u32string(before) + U"じゃん"), extra)) return false;
        if (!ShoutEnd(rs, j + 1) && !IsKanjiRune(rs[j + 1])) return false;
    } else if (!ShoutEnd(rs, j + 1)) {
        return false;
    } else if (prev == U'か' && next == U'い') {
        const std::u32string whole = rs.substr(st, i - st) + U"い";
        const bool asks = st + 1 < i && (IsKanjiRune(rs[i - 2]) || (st + 2 < i && rs[i - 2] == U'ん' && In(rs[i - 3], U"いうるたなさ"))) && e.ReadsTo(rs, i - 1) && !e.StemTagged(rs, st, i, "H");
        if (!asks && (whole.size() < 4 || !e.WordKey(whole))) return false;
    } else if (next == U'す' && rs[i] == U'～' && j == i + 1 && prev == U'ま') {
        // Not a phrase the sound lexicon has as written (いただきま～す), nor the greeting ただいま.
        const std::u32string_view before = std::u32string_view(rs).substr(st, i - st);
        if (st + 2 >= i || !e.ReadsTo(rs, i - 1) || Emphasis::LexiconKey(ToKatakana(rs.substr(st, j + 1 - st)), extra)) return false;
        if (before.ends_with(U"ただいま")) return false;
        // The favour of a て form keeps its reading (拭いて頂きま～す).
        for (const std::u32string_view favour : {U"いただきま", U"頂きま", U"戴きま", U"いただけま", U"頂けま", U"戴けま"}) {
            if (before.ends_with(favour) && before.size() > favour.size() && In(before[before.size() - favour.size() - 1], U"てで")) return false;
        }
    } else {
        return false;
    }
    const bool ends = ShoutEnd(rs, j + 1);
    size_t to = j + 1;
    while (ends && to < rs.size() && In(rs[to], kTsu)) to++;
    rs = Spliced(rs, i, ends ? std::u32string{next, U'～'} : std::u32string{next}, to);
    return true;
}

// Whether the run of ー or ～ at [i, j) of rs draws out a clause before the quoting と or って that takes it
// (いいですかーと声が, 引っかかったーとか, きたーーーって感じ), with fill what stands for the run: none, or あ after
// な, which would forbid without it (するなーと思って するなあと). Not a sound and its と (ぎゅーと, えーと).
bool DrawnBeforeQuote(const Emphasis& e, std::u32string_view rs, size_t i, size_t j, bool extra, std::u32string_view& fill) {
    const char32_t prev = rs[i - 1];
    const std::u32string_view rest = rs.substr(j);
    const bool te = prev == U'た' && (rest.starts_with(U"って感じ") || rest.starts_with(U"っていう"));
    // The idiom とかなんとか is read as written.
    if (rest.starts_with(U"とかなんとか")) return false;
    if (!te && (rest[0] != U'と' || (rest.size() > 1 && IsHiraganaRune(rest[1]) && !rest.starts_with(U"とか") && !rest.starts_with(U"という")))) return false;
    if (i - RunStart(rs, i) < 3 || SoundRun(rs, i, j, extra) || SoundRun(rs, i, i, extra)) return false;
    const bool particle = In(prev, U"かなよねぞわ");
    if (rs[i - 2] == U'う' && prev == U'わ') return false;  // うわーと
    if (particle ? !e.ReadsTo(rs, i - 1) : !In(prev, U"ただすどいる") || !e.ReadsTo(rs, i)) return false;
    // The second ～ of a pair closes a title that the first, before a word and drawing out no hiragana, opens
    // (～あの日みた～という歌).
    for (size_t k = i, n = 0; rs[i] == U'～' && k > 0 && n < 2 * kMaxKeyRunes; k--, n++) {
        if (rs[k - 1] == U'～') {
            if (!IsPause(rs[k]) && (k == 1 || !IsHiraganaRune(rs[k - 2]))) return false;
            break;
        }
    }
    fill = U"";
    const bool thought = rest.size() > 1 && In(rest[1], U"思考感");
    // A か after other than a polite or volitional form or ん reads と as a particle (だめかーと諦めた).
    if (prev == U'か' && !In(rs[i - 2], U"すうん") && !thought) return false;
    // A plain form before と alone is a condition without the mark (かわいい～と…).
    if (In(prev, U"いる") && rs[i - 2] != U'か' && !thought && !rest.starts_with(U"とか")) return false;
    if (prev == U'な' && !In(rs[i - 2], U"かだいた")) {
        // After a predicate that な cannot forbid (好きだなーと, 見たいなーと) the mark only goes; する is forbidden or mused about (行くなーと叫んだ, するなーと思って): only a word of thought tells.
        if (!thought) return false;
        fill = U"あ";
    }
    return true;
}

// Whether the sentence that goes on at q of rs has a question word, which 一体 drawn out asks with (いったーい、何者だ？,
// いったーい、これは何だ).
bool AsksAfter(std::u32string_view rs, size_t q) {
    for (size_t k = q; k < std::min(rs.size(), q + 2 * kMaxKeyRunes) && !In(rs[k], U"。！？!?」』"); k++) {
        if (k > q && IsHiraganaRune(rs[k - 1]) && !In(rs[k - 1], U"はがをのにでも")) continue;
        if (dict::StartsWithMember(HDTRANS_CLASS("word.wh-ask"), EncodeText(rs.substr(k, 8))) > 0) return true;
    }
    return false;
}

// The end of an adjective with an emphatic っ after its first kana that starts at p of rs, clipped after its stem
// (さっむ！, うっざ), with its い drawn out (うっま～い) or as いったーい, and what it is read as into plain; 0 for none.
size_t EmphaticAdjective(const Emphasis& e, std::u32string_view rs, size_t p, bool extra, std::u32string& plain) {
    if (p + 2 >= rs.size() || rs[p + 1] != U'っ' || !IsHiraganaRune(rs[p]) || !IsHiraganaRune(rs[p + 2])) return 0;
    if (p > 0 && (LetterAt(rs, p - 1) || IsDash(rs[p - 1]))) return 0;
    size_t z = p + 2;
    while (z < rs.size() && z - p < kMaxKeyRunes && IsHiraganaRune(rs[z]) && !In(rs[z], kTsu) && !IsSmallVowel(rs[z])) z++;
    const std::u32string_view written = rs.substr(p, z - p);
    std::u32string stem(1, rs[p]);
    stem += written.substr(2);
    size_t q = z;
    while (q < rs.size() && (IsDash(rs[q]) || IsSmallVowel(rs[q]))) q++;
    const bool drawn = q > z && q < rs.size() && rs[q] == U'い' && ShoutEnd(rs, q + 1);
    if (!e.AdjectiveKey(stem)) return 0;
    // Vowels alone are a sound (おっおっ, not 多い).
    if (std::all_of(stem.begin(), stem.end(), [](char32_t c) { return In(c, U"あいうえお"); })) return 0;
    if (drawn && (written == U"いった" || !e.WordKey(written))) {
        for (q++; q < rs.size() && In(rs[q], kTsu);) q++;
        if (written == U"いった" && AsksAfter(rs, q)) return 0;
        // Before a comma the clause goes on, and the stretch is not written (やばーい、少し寝ないと 큰일이다,).
        plain = stem + (q < rs.size() && rs[q] == U'、' ? U"い" : U"い～");
        return q;
    }
    q = z;
    while (q < rs.size() && In(rs[q], kTsu)) q++;
    size_t after = q;
    while (after < rs.size() && IsDash(rs[after])) after++;  // うっと～りした goes on
    if ((after < rs.size() && !IsPause(rs[after])) || e.WordKey(written) || e.NameKey(written, true) ||
        Emphasis::LexiconKey(ToKatakana(written), extra)) {
        return 0;
    }
    // A form in った or って is a verb (いった！ 言った), and the clipped stem may be a sound of its own (ちかっ).
    if (written.size() == 3 && In(written[2], U"たて")) return 0;
    // Nor a word and the particle かな (いっかな～).
    if (written.ends_with(U"かな")) return 0;
    // Drawn out at its end, the adjective in full (さっびしー！ 외로워~), unless the word is an interjection
    // without its っ (あっらー).
    if (after > q) {
        if (Emphasis::Interjection(stem, extra)) return 0;
        plain = stem + U"い～";
        return after;
    }
    // Before an ellipsis or a space the adjective in full, which the clipped one is not read as (あっぶな…).
    plain = stem + (q < rs.size() && In(rs[q], U"…‥ 　") ? U"い" : U"っ");
    return Emphasis::LexiconKey(ToKatakana(plain), extra) ? 0 : q;
}

// The end of a sound of two kana with its closing っ written between them (むっか！ むかっ) that starts at p of rs and
// stands alone, and the sound as the lexicon has it into plain; 0 for none.
size_t MisplacedTsu(const Emphasis& e, std::u32string_view rs, size_t p, bool extra, std::u32string& plain) {
    if (p + 2 >= rs.size() || rs[p + 1] != U'っ' || !IsHiraganaRune(rs[p]) || !IsHiraganaRune(rs[p + 2])) return 0;
    if (p > 0 && (LetterAt(rs, p - 1) || IsDash(rs[p - 1]))) return 0;
    size_t end = p + 3;
    while (end < rs.size() && IsDash(rs[end])) end++;
    if (end < rs.size() && !IsPause(rs[end])) return 0;
    const std::u32string_view written = rs.substr(p, 3);
    // Only a last kana that is read as a particle or an ending there (む, か), not one of a sound written so (わっふ).
    if (!In(written[2], U"かがなねのはもわやれ")) return 0;
    plain = {rs[p], rs[p + 2], U'っ'};
    if (!Emphasis::LexiconKey(ToKatakana(plain), extra) || Emphasis::LexiconKey(ToKatakana(written), extra)) return 0;
    if (e.WordKey(written)) return 0;
    if (end > p + 3) plain.insert(2, 1, U'ー');  // むっかー！ as むかーっ！
    return end;
}

// The end of a word that a pause at i of rs cuts (ごめ……ん, なん……で, ありが……とう, ありがとう、ございます), its marks
// ending at j, or 0: hiragana that opens a phrase and hiragana that ends it, which one key of three kana or more reads
// together. Not two words of their own (もう……いい), but a tail that no phrase starts with, nor a particle after a
// pause (うん、と, あの、ね).
size_t PausedWordEnd(const Emphasis& e, std::u32string_view rs, size_t i, size_t j) {
    size_t a = i, z = j;
    while (a > 0 && IsHiraganaRune(rs[a - 1])) a--;
    while (z < rs.size() && IsHiraganaRune(rs[z])) z++;
    if (a == i || z == j || i - a > 6 || z - j > 6 || (a > 0 && (LetterAt(rs, a - 1) || IsDash(rs[a - 1])))) return 0;
    if (z < rs.size() && !IsPause(rs[z])) return 0;
    const std::u32string_view left = rs.substr(a, i - a), right = rs.substr(j, z - j);
    const std::u32string whole = std::u32string(left) + std::u32string(right);
    if (whole.size() < 3 || right[0] == left[0]) return 0;
    if (right == U"い" ? e.Tags(left).find('H') == std::string::npos : !e.WordKey(whole) || e.NameKey(whole, true)) return 0;
    if (right.size() == 1 && In(right[0], U"よねなさわぞとかもがはにをへや")) return 0;
    if (left.size() == 1 || (left.size() == 2 && In(left[1], U"ゃゅょ"))) return whole.size() >= 4 && !e.WordKey(right) ? z : 0;
    if (whole.size() == 3 && !In(right[0], U"んてでいした")) return 0;
    if (right == U"さん" && a > 0 && rs[a - 1] == U'、') return 0;  // counting: いち、にい、さん
    bool tail = right == U"い" || (right == U"しい" && e.Tags(std::u32string_view(whole).substr(0, whole.size() - 1)).find('H') != std::string::npos);
    for (const std::string_view member : dict::ClassMembers(HDTRANS_CLASS("spelling.paused-word"))) {
        const size_t eq = member.find('=');
        tail = tail || (EncodeText(right) == member.substr(eq + 1) && EncodeText(left).ends_with(member.substr(0, eq)));
    }
    if (whole.size() == 3 && In(right[0], U"した") && !tail) return 0;
    return tail || !e.WordKey(right) || (rs[i] != U'、' && !e.WordKey(left) && !e.ReadsAsWords(left)) ? z : 0;
}

}  // namespace

std::string RewriteStretchedWords(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    const auto has = [&](std::string_view s) { return text.find(s) != std::string_view::npos; };
    const bool dash = has("ー") || has("～"), tsu = has("っ"), pause = has("、") || has("…") || has("‥");
    if (!dash && !tsu && !pause) return std::string(text);
    std::u32string rs = DecodeText(text);
    const Emphasis e(ctx, snap);
    bool changed = false;
    for (size_t i = 0; i + 1 < rs.size(); i++) {
        if (tsu && rs[i + 1] == U'っ') {
            std::u32string plain;
            size_t end = EmphaticAdjective(e, rs, i, ctx.extraBuiltin, plain);
            if (end == 0) end = MisplacedTsu(e, rs, i, ctx.extraBuiltin, plain);
            if (end > 0) {
                rs = Spliced(rs, i, plain, end);
                changed = true;
                i += plain.size() - 1;
                continue;
            }
        }
        if (i == 0 || !IsHiraganaRune(rs[i - 1])) continue;
        if (dash && IsDash(rs[i])) {
            size_t j = i;
            while (j < rs.size() && IsDash(rs[j])) j++;
            if (j >= rs.size() || !IsHiraganaRune(rs[j])) continue;
            std::u32string_view fill;
            if (DrawnLastSyllable(e, rs, i, j, ctx.extraBuiltin)) {
                changed = true;
            } else if (DrawnBeforeQuote(e, rs, i, j, ctx.extraBuiltin, fill)) {
                rs = Spliced(rs, i, fill, j);
                changed = true;
            }
        } else if (pause && In(rs[i], U"、…‥")) {
            size_t j = i;
            while (j < rs.size() && In(rs[j], rs[i] == U'、' ? U"、" : U"…‥")) j++;
            const size_t z = PausedWordEnd(e, rs, i, j);
            if (z == 0) continue;
            // The pause of an ellipsis goes after the word, which one there already keeps.
            std::u32string word = rs.substr(j, z - j);
            if (rs[i] != U'、' && (z >= rs.size() || !In(rs[z], U"…‥"))) word += rs.substr(i, j - i);
            rs = Spliced(rs, i, word, z);
            changed = true;
        }
    }
    return changed ? EncodeText(rs) : std::string(text);
}

std::string RewriteEmphasis(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    std::u32string rs = DecodeText(text);
    const Emphasis e(ctx, snap);
    bool changed = MidWordStretch(rs, e, ctx, snap);
    // Outside quotes, a run of two or more ー after a noun or a particle in narration is a dash, ――, not
    // a lengthening (spec SND-23): after a noun with kanji that names no person or title (運命ーーー。
    // 운명――., 木刀ーーーーそれは), before 。, a closing bracket or more text; after a particle that
    // follows a kanji, a katakana or a noun (彼の名はーーー, 雨がーーー降って; a と, で or に that ends a
    // kana word is no particle: ほんとーーー, それでーーー), before 。, 、, the end or text that is no
    // hiragana. A run before a shout's ！, ？ or っ, or before a ん that ends the drawn word, stays a
    // lengthening; so does one after a person or
    // title, one before 、 after a noun (a call: 先生ーーー、待って) and one that ends a line with no 「」
    // after a noun (先輩ーーー) or after も (俺もーーー), which is speech.
    const bool quoted = std::any_of(rs.begin(), rs.end(), [](char32_t c) { return In(c, U"「『"); });
    for (size_t k = 1, depth = 0; k < rs.size(); k++) {
        if (In(rs[k - 1], U"「『")) depth++;
        if (In(rs[k - 1], U"」』") && depth > 0) depth--;
        if (rs[k] != U'ー' || depth > 0) continue;
        size_t end = k;
        while (end < rs.size() && rs[end] == U'ー') end++;
        const char32_t prev = rs[k - 1], next = end < rs.size() ? rs[end] : 0;
        if (end - k < 2 || In(next, U"！？!?っッんンー～〜")) {
            k = end - 1;
            continue;
        }
        // The noun that ends at k: the longest key with kanji tagged a noun or a person of the name layer.
        size_t from = k;
        for (size_t j = k > 6 ? k - 6 : 0; j < k && from == k; j++) {
            const std::u32string_view w = std::u32string_view(rs).substr(j, k - j);
            if (HasKanji(w) && e.NounOrPerson(w)) from = j;
        }
        bool dash = false;
        if (from < k) {
            const std::u32string_view w = std::u32string_view(rs).substr(from, k - from);
            bool person = e.PersonFirst(w) || e.NamesPerson(w);
            for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("honorific.name"))) {
                person = person || w.ends_with(DecodeText(m));
            }
            dash = !person && next != U'、' && next != U'，';
        } else if (k >= 2 && In(prev, U"はがをにもとでへのや")) {
            // The word before the particle: a kanji, a katakana or a noun, and the particle is no end of a
            // kana key (ほんと, それで).
            size_t start = k - 1;
            while (start > 0 && k - 1 - start < kMaxKeyRunes && (IsHiraganaRune(rs[start - 1]) || IsKanjiRune(rs[start - 1]))) start--;
            size_t noun = k - 1;
            for (size_t j = start; j + 1 < k && noun == k - 1; j++) {
                if (e.NounOrPerson(std::u32string_view(rs).substr(j, k - 1 - j))) noun = j;
            }
            bool word = IsKanjiRune(rs[k - 2]) || IsKatakanaRune(rs[k - 2]) || noun < k - 1;
            if (noun < k - 1 && In(prev, U"とでに") && !e.Tags(std::u32string_view(rs).substr(noun, k - noun)).empty()) word = false;
            if (In(prev, U"のや") && !IsKanjiRune(rs[k - 2])) word = false;
            dash = word && !IsHiraganaRune(next);
            const bool lineEnd = next == 0 || (In(next, U"。．.") && end + 1 == rs.size());
            if (prev == U'も' && lineEnd) dash = false;
        }
        if (dash && next == 0 && from < k && !quoted) dash = false;
        if (dash) {
            rs = Spliced(rs, k, U"――", end);
            changed = true;
            k += 1;
        } else {
            k = end - 1;
        }
    }
    // In a line with hiragana or kanji (not speech written in katakana: イタァイ！ ヤメテヨォォ！), two or
    // more small katakana vowels that draw out the vowel of the katakana before them at the end of a
    // phrase, also before a shout's っ (アキラァァァって, ママァァーッ), are its ー, which the word stage
    // reads as the lengthening of the word (spec SND-23).
    const bool kanaSpeech = std::none_of(rs.begin(), rs.end(), [](char32_t c) { return IsHiraganaRune(c) || IsKanjiRune(c); });
    for (size_t k = 1; k < rs.size() && !kanaSpeech; k++) {
        const char32_t prev = rs[k - 1];
        if (!In(rs[k], U"ァィゥェォ") || prev < U'ア' || prev > U'ヺ' || In(prev, U"ァィゥェォャュョヮッー")) continue;
        const int v = HiraganaVowel(prev - 0x60);
        size_t end = k;
        while (end < rs.size() && (rs[end] == U'ー' || (In(rs[end], U"ァィゥェォ") && HiraganaVowel(rs[end] - 0x60) == v))) end++;
        // One small vowel is often the spelling of the word (テメェ, バカァ, ウィンリィ) and stays, and so
        // does a run after a long katakana run, which may be speech written in katakana (ウマッテシマエェェッ).
        size_t word = k - 1;
        while (word > 0 && rs[word - 1] >= U'ァ' && rs[word - 1] <= U'ヺ') word--;
        if (k - word > 6) continue;
        if (v < 0 || HiraganaVowel(rs[k] - 0x60) != v || !ShoutEnd(rs, end) ||
            std::count_if(rs.begin() + static_cast<std::ptrdiff_t>(k), rs.begin() + static_cast<std::ptrdiff_t>(end), [](char32_t c) { return c != U'ー'; }) < 2) {
            continue;
        }
        for (size_t m = k; m < end; m++) rs[m] = U'ー';
        changed = true;
        k = end;
    }
    // A katakana ッ or ン that stresses a word written in hiragana or kanji (すンばらしい, 素ッ晴らしい,
    // やッぱり): written as its hiragana or dropped, whichever lets a key that starts in the run of kana
    // and kanji before it read further, two or more characters past it; the hiragana on a tie. Not where
    // a key already reads past it as written, nor in a line that writes the kana after kanji in katakana
    // (痛イ……引ッ張ッテ), which the katakana speech pass reads.
    // A stutter written without a separator at the start of a phrase: a kana, っ and a word that starts
    // with that kana (そっそこまで, かっかわいい, おっ俺は with sound.stutter-head) is the first sound said
    // and the word, そ、そこまで, which SND-1 reads (거, 거기까지; spec SND-1). Not where a key read
    // from the kana goes past the っ (さっさと, ちっちゃい, たった), nor a laugh or cry said again or drawn
    // out (はっはっ, ほっほーい), nor い, whose いや and いいえ SND-1 does not stutter well (いっいや).
    for (size_t k = 0; k + 3 < rs.size(); k++) {
        if (rs[k + 1] != U'っ' || rs[k + 2] != rs[k] || !IsHiraganaRune(rs[k]) || In(rs[k], U"いぁぃぅぇぉっゃゅょゎん")) continue;
        if (k > 0 && !In(rs[k - 1], U"「『（(、。，！？!?…‥・ 　―─") ) continue;
        if (In(rs[k + 3], U"っーぁぃぅぇぉ")) continue;
        if (rs[k] == U'と' && In(rs[k + 3], U"いかきくけこ")) continue;  // とっとく, 取っておく (とっといて)
        if (e.LongestKey(std::u32string_view(rs).substr(k + 2)) < 2 || e.LongestKey(std::u32string_view(rs).substr(k)) > 2) continue;
        rs[k + 1] = U'、';
        changed = true;
        k += 1;
    }
    bool katakanaAfterKanji = false;
    for (size_t i = 0; i + 1 < rs.size() && !katakanaAfterKanji; i++) {
        katakanaAfterKanji = IsKanjiRune(rs[i]) && IsKatakanaRune(rs[i + 1]) && !In(rs[i + 1], U"ッンー");
    }
    for (size_t i = 1; i + 1 < rs.size() && !katakanaAfterKanji; i++) {
        if (rs[i] != U'ッ' && rs[i] != U'ン') continue;
        if (!(IsHiraganaRune(rs[i - 1]) || IsKanjiRune(rs[i - 1])) || !(IsHiraganaRune(rs[i + 1]) || IsKanjiRune(rs[i + 1]))) continue;
        size_t from = i - 1;
        while (from > 0 && i - from < kMaxKeyRunes && (IsHiraganaRune(rs[from - 1]) || IsKanjiRune(rs[from - 1]))) from--;
        // The ッ of a godan verb's past or て form right after its kanji stem (拭き取ッた, 言ッて, 待ッちゃう) is
        // its っ: the stem is a key and the form is no key, so no key reads past it (spec SND-7).
        if (rs[i] == U'ッ' && IsKanjiRune(rs[i - 1]) && In(rs[i + 1], U"たてち") && e.StemTagged(rs, from, i, "M")) {
            rs[i] = U'っ';
            changed = true;
            continue;
        }
        if (e.Reach(rs, from, i) > i) continue;
        const std::u32string hiragana = Spliced(rs, i, std::u32string(1, rs[i] - 0x60), i + 1);
        const std::u32string dropped = Spliced(rs, i, U"", i + 1);
        const size_t kept = e.Reach(hiragana, from, i);
        const size_t gone = e.Reach(dropped, from, i) + 1;  // in the characters of rs
        if (kept < i + 2 && gone < i + 3) continue;
        rs = kept >= gone ? hiragana : dropped;
        changed = true;
    }
    // The old attributive き of an adjective right before the noun it describes (深き家, 強き者, 深きものども) is
    // its い (spec LEX-4355): the stem is an adjective key, the き form is no key of its own (美しき, 好き, 亡き have
    // rows), and a word in kanji or もの, こと or ところ follows; before a particle it is the noun (弱きを助け).
    for (size_t k = 1; k + 1 < rs.size(); k++) {
        if (rs[k] != U'き' || !(IsKanjiRune(rs[k - 1]) || IsHiraganaRune(rs[k - 1]))) continue;
        const std::u32string_view next = std::u32string_view(rs).substr(k + 1);
        if (!IsKanjiRune(rs[k + 1]) && !next.starts_with(U"もの") && !next.starts_with(U"こと") && !next.starts_with(U"ところ")) continue;
        size_t from = k - 1;
        while (from > 0 && k - from < 4 && (IsHiraganaRune(rs[from - 1]) || IsKanjiRune(rs[from - 1])) && !IsKanjiRune(rs[from])) from--;
        if (!HasKanji(std::u32string_view(rs).substr(from, k - from))) continue;
        // The stem starts the run of kanji (古き, not the 深き of 欲深き), and no key read from it reaches the き
        // (憂き目, 憂き世 have rows) nor a word after it that is another old attributive (古き良き).
        // One kanji and its kana (古き, 美しき, 親しき); two kanji are a compound the dictionary reads (恋多き, 欲深き).
        if ((k - from > 1 && IsKanjiRune(rs[from + 1])) || (from > 0 && IsKanjiRune(rs[from - 1]))) continue;
        const std::u32string_view head = std::u32string_view(rs).substr(from);
        if (e.Tags(head.substr(0, k - from)).find('H') == std::string::npos) continue;
        if (e.LongestKey(head) > k - from) continue;
        if (k + 2 < rs.size() && rs[k + 2] == U'き') continue;
        rs[k] = U'い';
        changed = true;
    }
    // The old final し of an adjective of one kanji that ends its phrase (秋深し, 尊し) is its い (spec LEX-4355):
    // the kanji is an adjective stem, no key reads the kanji and し (良し, 無し, 出し), and a kanji before it is a
    // separate word.
    for (size_t k = 1; k < rs.size(); k++) {
        if (rs[k] != U'し' || !IsKanjiRune(rs[k - 1])) continue;
        // A noun before the stem is the subject (秋深し) unless the two kanji are one word (欲深し).
        if (k >= 2 && IsKanjiRune(rs[k - 2]) && !e.Tags(std::u32string_view(rs).substr(k - 2, 2)).empty()) continue;
        if (k + 1 < rs.size() && !In(rs[k + 1], U"。！？!?」』）)…")) continue;
        const std::u32string_view head = std::u32string_view(rs).substr(k - 1);
        if (e.Tags(head.substr(0, 1)).find('H') == std::string::npos || e.LongestKey(head) > 1) continue;
        // No longer word reads through the し (お人好し, 面汚し, 灯台下暗し, 時すでに遅し),
        bool through = false;
        // nor one that ends at the stem kanji, whose し is its own (使い古し).
        for (size_t j = k > 8 ? k - 8 : 0; j + 1 < k && !through; j++) through = e.LongestKey(std::u32string_view(rs).substr(j)) >= k - j;
        if (through) continue;
        rs[k] = U'い';
        changed = true;
    }
    // The tic っぽい drawn out after a word (行くっぽーい, 寝ちゃったっぽ～い) is っぽい with the
    // lengthening mark.
    for (size_t i = 1; i + 2 < rs.size(); i++) {
        if (rs[i] != U'ぽ' || !(IsHiraganaRune(rs[i - 1]) || IsKanjiRune(rs[i - 1]))) continue;
        size_t end = i + 1;
        while (end < rs.size() && In(rs[end], U"ー～ぉ")) end++;
        if (end == i + 1 || end >= rs.size() || rs[end] != U'い') continue;
        if (end + 1 < rs.size() && !IsPause(rs[end + 1])) continue;
        rs = Spliced(rs, i + 1, U"い", end + 1);
        rs.insert(rs.begin() + static_cast<std::ptrdiff_t>(i + 2), kLengthenMark);
        changed = true;
    }
    // An adjective drawn out at the end of a phrase: the い and ぃ after the い that ends it,
    // before a pause or a shout's っ, written as drawn marks or a cry mark (ずるいぃ, 痛いぃぃ,
    // おいしいいっ), which make the adjective a cry (cx:drawn-cry). The adjective
    // is a stem that is not い alone, いい after a word (きもち+いいいいい), たい after a verb
    // stem (見てみたいいい) or a kana stem said again (こわいこわいいいい); a run of い alone is a
    // cry (いいいいい).
    // An い-adjective drawn out after its い with ー or ～ before a pause, the end or a shout's っ
    // before one: the run, with the っ, one lengthening mark, which keeps the word and a copy said
    // again after a comma in one phrase (暑いー！, 暑い～っ！, 痛いー、痛いー 아파~, 아파~), and
    // makes the adjective a cry (cx:drawn-cry). A run of two or more of one mark stays written
    // before it, which the restore stage then drops, as it writes every ～ (痛い～～～ 아파~~~).
    for (size_t k = 1; k < rs.size(); k++) {
        if (rs[k - 1] != U'い' || !(In(rs[k], U"いぃ") || IsDash(rs[k]))) continue;
        if (IsDash(rs[k])) {
            size_t end = k;
            while (end < rs.size() && IsDash(rs[end])) end++;
            size_t q = end;
            while (q < rs.size() && In(rs[q], kTsu)) q++;
            if (q < rs.size() && !IsPause(rs[q])) continue;
            size_t from = k - 1;
            while (from > 0 && k - 1 - from < kMaxKeyRunes && (IsHiraganaRune(rs[from - 1]) || IsKanjiRune(rs[from - 1]))) {
                from--;
            }
            if (!e.StemTagged(rs, from, k - 1, "H") || !NotAllI(std::u32string_view(rs).substr(from, k - 1 - from))) continue;
            const bool same = std::all_of(rs.begin() + static_cast<std::ptrdiff_t>(k), rs.begin() + static_cast<std::ptrdiff_t>(end),
                                          [&](char32_t c) { return c == rs[k]; });
            std::u32string marks = end - k >= 2 && same ? rs.substr(k, end - k) : std::u32string();
            marks.push_back(kLengthenMark);
            rs = Spliced(rs, k, marks, q);
            changed = true;
            continue;
        }
        size_t end = k;
        while (end < rs.size() && In(rs[end], U"いぃ")) end++;
        size_t q = end;
        while (q < rs.size() && In(rs[q], kTsu)) q++;
        if (q < rs.size() && !IsPause(rs[q])) continue;
        size_t from = k - 1;
        while (from > 0 && k - 1 - from < kMaxKeyRunes && (IsHiraganaRune(rs[from - 1]) || IsKanjiRune(rs[from - 1]))) {
            from--;
        }
        const std::u32string_view before = std::u32string_view(rs).substr(from, k - 1 - from);
        const bool stem = e.StemTagged(rs, from, k - 1, "H") && NotAllI(before);
        const bool good = k >= 2 && GoodAfterWord(e, rs, from, k, k - 2);
        const bool wish = before.ends_with(U"た") && k >= 3 && e.StemEnds(rs, from, k - 2);  // 見てみたいいい
        // A kana adjective said again right after itself (こわいこわいいいい).
        bool copy = false;
        for (size_t n = 2; !copy && 2 * n + 1 < k && n <= kMaxKeyRunes; n++) {
            const std::u32string_view own = std::u32string_view(rs).substr(k - 1 - n, n + 1);
            copy = own == std::u32string_view(rs).substr(k - 2 - 2 * n, n + 1) && e.Tags(own.substr(0, n)).find('H') != std::string::npos;
        }
        if (!stem && !good && !wish && !copy) continue;
        // One or two drawn kana after a word not said again leave the cry mark alone, which
        // takes the shout's っ without writing it (熱いいいっ 뜨거워; the clipped cry mark);
        // copies said straight are a cry already, and a ー or ～ after the kana lengthens the word
        // as it does without them.
        std::u32string marks = Drawn(rs, k, end);
        size_t to = AbsorbClip(rs, end, marks);
        if (marks.empty() && !copy && !(end < rs.size() && IsDash(rs[end]))) {
            while (to < rs.size() && In(rs[to], kTsu)) to++;
            marks.push_back(to > end ? output::kClippedCryMark : output::kCryMark);
        }
        rs = Spliced(rs, k, marks, to);
        changed = true;
        if (marks.empty()) k--;  // a ー or ～ after the kana, now right after the い (冷たいぃ～)
    }
    // A word drawn out syllable by syllable, a run of ー or ～ after two or more of its kana
    // (とーにーかーく, だーかーらー, か～わ～い～い～): the word without the marks, drawn out at
    // the end when the last mark ends the run, when the dictionary has it or, drawn out to its
    // end, reads it as a verb or adjective stem with its ending (す～ご～い～, つーかーれーたー).
    for (size_t p = 0; p + 3 < rs.size(); p++) {
        if (!IsHiraganaRune(rs[p]) || (p > 0 && (IsHiraganaRune(rs[p - 1]) || IsKanjiRune(rs[p - 1]) || IsDash(rs[p - 1])))) {
            continue;
        }
        // Kana each followed by marks, and one kana without them at the end.
        std::u32string plain;
        size_t q = p, marks = 0;
        while (q < rs.size() && IsHiraganaRune(rs[q])) {
            plain += rs[q++];
            if (q >= rs.size() || !IsDash(rs[q])) break;
            marks++;
            while (q < rs.size() && IsDash(rs[q])) q++;
        }
        // Of two kana, a mark after a bare vowel lengthens it (いーなー いいな, あーあー).
        if (marks < 2 || (plain.size() == 2 && In(plain[0], U"あいうえお"))) continue;
        const bool drawn = IsDash(rs[q - 1]);
        bool stem = false;
        const size_t key = e.WordAt(plain, 0, stem);
        // A stem read with its ending is drawn out to its end, and it does not start with あ, う or
        // え, which a mark draws out as a sound of its own (あーそーだー).
        if (key != plain.size() && !(drawn && stem && key >= 2 && !In(plain[0], U"あうえ") && e.ReadsFrom(plain))) {
            continue;
        }
        rs = Spliced(rs, p, drawn ? plain + U"～" : plain, q);
        changed = true;
        p += plain.size();
    }
    for (size_t i = 1; i < rs.size(); i++) {
        const char32_t prev = rs[i - 1];
        if ((!IsHiraganaRune(prev) && !IsKanjiRune(prev)) || prev == U'っ') continue;
        size_t from = i - 1;
        while (from > 0 && i - from < 4 && (IsHiraganaRune(rs[from - 1]) || IsKanjiRune(rs[from - 1]))) from--;
        std::vector<std::u32string_view> cands;
        bool vowelRun = false, stemRun = false;
        size_t end = i + 1;
        const int v = HiraganaVowel(prev);
        const char32_t r = rs[i];
        if (r == U'っ') {
            if (end >= rs.size() || !IsHiraganaRune(rs[end]) || In(rs[end], U"てたちつっーゃゅょぁぃぅぇぉす") || prev == U'う' ||
                (rs[end] == U'し' && end + 1 < rs.size() && In(rs[end + 1], U"ゃゅょ")) || (prev == U'た' && rs[end] == U'け')) {
                continue;
            }
            cands = {U""};
        } else if (IsDash(r) || IsSmallVowel(r) ||
                   (v >= 0 && r == kEmphasisVowels[v][1] && r != prev && i + 1 < rs.size() &&
                    (rs[i + 1] == kEmphasisVowels[v][0] || rs[i + 1] == r)) ||
                   PlainWordDrawl(e, rs, i)) {
            // ああっ, あぁすみません: the lengthened interjection; but the い of an adjective stem
            // takes a mark for its own い (かわいー).
            const bool dashedI = prev == U'い' && IsDash(r);
            const bool stemI = dashedI && e.LongStem(rs, from, i);
            // So does the い that ends an adjective before a pause (かわいいー！ かわいい～！), but
            // not a cry of い alone (いいー).
            size_t dashEnd = i;
            while (dashEnd < rs.size() && IsDash(rs[dashEnd])) dashEnd++;
            const bool adjectiveI = dashedI && ShoutEnd(rs, dashEnd) && i >= 2 &&
                                    (e.StemTagged(rs, from, i - 1, "H") || e.AdjectiveStemBefore(rs, from, i - 1) ||
                                     GoodAfterWord(e, rs, from, i, i)) &&  // もういいー
                                    NotAllI(std::u32string_view(rs).substr(from, i - from));
            // Before a sentence particle and a pause the mark goes after the particle (かわいいーよ！
            // かわいいよ～！).
            if (dashedI && !adjectiveI && dashEnd < rs.size() && In(rs[dashEnd], U"よねわ") && ShoutEnd(rs, dashEnd + 1) &&
                i >= 2 && (e.StemTagged(rs, from, i - 1, "H") || e.AdjectiveStemBefore(rs, from, i - 1)) &&
                NotAllI(std::u32string_view(rs).substr(from, i - from))) {
                rs = Spliced(rs, i, std::u32string{rs[dashEnd], U'～'}, dashEnd + 1);
                changed = true;
                continue;
            }
            // The い or う that ends a word draws out with three or more small kana of its vowel
            // (下さいぃぃぃ, お願いぃぃぃ, ちがうぅぅぅ), not the い of an adjective stem (かわいぃぃぃ);
            // alone, after another vowel kana or after one kana it is a cry (いぃぃぃ, いいぃぃぃ, くうぅぅぅ).
            const bool wordDrawl = In(prev, U"いう") && v >= 0 && i >= 2 && !e.StemTagged(rs, from, i, "H") &&
                                   (IsKanjiRune(rs[i - 2]) || (IsHiraganaRune(rs[i - 2]) && !In(rs[i - 2], U"あいうえおぁぃぅぇぉっ") && i >= 3 &&
                                                                (IsHiraganaRune(rs[i - 3]) || IsKanjiRune(rs[i - 3])))) &&
                                   i + 3 <= rs.size() && std::all_of(rs.begin() + i, rs.begin() + i + 3,
                                                                     [&](char32_t c) { return c == kEmphasisVowels[v][0]; });
            if ((IsSmallVowel(r) && v >= 0 && r != kEmphasisVowels[v][0]) ||
                (In(prev, U"あいうえお") && !stemI && !adjectiveI && !wordDrawl && !PlainWordDrawl(e, rs, i))) {
                continue;
            }
            const bool plainStart = !IsSmallVowel(r) && r != U'ー' && r != U'～';
            bool small = IsSmallVowel(r) || plainStart;
            while (end < rs.size()) {
                const char32_t c = rs[end];
                if (IsDash(c) || (IsSmallVowel(c) && (v < 0 || c == kEmphasisVowels[v][0])) ||
                    (small && ((v < 0 && In(c, U"あいうえお")) || (v >= 0 && c == kEmphasisVowels[v][1])))) {
                    small = small || IsSmallVowel(c);
                    end++;
                    continue;
                }
                break;
            }
            // The long vowel of an adjective in しい, or in いい after a stem of three or more
            // kana, spelled with ー or ～ (おいしー, うれしー, かわいー, たのしーね): the stem of
            // an adjective, not also a noun unless it ends in い (かわい is also a name), ends
            // before the mark, which stands for its い; drawn out before a pause (おいしい～！)
            // and plain before a particle.
            if (!plainStart && v == 1 && (prev != U'い' || stemI) &&
                std::any_of(rs.begin() + i, rs.begin() + end, IsDash) &&
                (end >= rs.size() || !IsHiraganaRune(rs[end]) || In(rs[end], U"よねなのじゃわしかさぞ")) &&
                e.AdjectiveStemBefore(rs, from, i) && (stemI || !e.StemTagged(rs, from, i, "N"))) {
                const bool pause = end >= rs.size() || IsPause(rs[end]);
                rs = Spliced(rs, i, pause ? U"い～" : U"い", end);
                changed = true;
                continue;
            }
            // A shout's っ after the run, before a pause, ends the phrase: for the ～ below when
            // the run has a ー and dictionary keys read the text up to the mark (だめーっ; not the
            // cry ぎやぁーっ), and for a drawl of three or more vowel kana (たすけてぇぇぇっ).
            // A sulky tag after a drawn sentence particle is tone, not a copula: its tail is dropped
            // and the particle drawn out (分かりましたよーだ 알았어요~).
            if (const size_t taunt = std::any_of(rs.begin() + i, rs.begin() + end, IsDash) ? TauntTail(rs, i, end) : 0; taunt > 0) {
                rs = Spliced(rs, end, std::u32string(), end + taunt);
                changed = true;
            }
            const bool tsuEnd = end < rs.size() && In(rs[end], kTsu) && ShoutEnd(rs, end);
            const bool dashed = std::any_of(rs.begin() + i, rs.begin() + end, IsDash);
            const bool shoutTsu = tsuEnd && dashed && e.ReadsTo(rs, i);
            // Two kana that draw out a word said twice (待って待ってぇぇ) are drawn out like three.
            const bool copyDrawl = end - i == 2 && CopiedBefore(rs, i);
            const bool longTsu = tsuEnd && !dashed && (!Drawn(rs, i, end).empty() || copyDrawl);
            // Two え that draw out the て or で of a te form before a shout's end (やめてええ！ やめて,
            // まってええっ); not the Kansai ええ of 見てええか？ or 行ってええよ, nor one a key reads (読んでええ).
            const bool teDrawl = end - i == 2 && In(prev, U"てで") && rs[i] == U'え' && rs[i + 1] == U'え' &&
                                 (end >= rs.size() || In(rs[end], U"！!…‥っッ"));
            if (end >= rs.size() || !IsHiraganaRune(rs[end]) || shoutTsu || longTsu || (teDrawl && tsuEnd)) {
                // The tokenizer ends a hiragana run at a ー before other than kana or kanji, so there
                // a word spelled with it that the mark may not lengthen (おはよー おはよ～) is written
                // with the small vowel of the same sound when the dictionary has that spelling too
                // (てめー！ てめぇ！).
                if (r == U'ー' && end == i + 1 && v >= 0 && (end >= rs.size() || !IsWordRune(rs[end]))) {
                    if (const size_t j = SpelledWordStart(e, rs, from, i);
                        j != std::u32string::npos && !LengthensWord(e, rs, from, i)) {
                        std::u32string w = rs.substr(j, end - j);
                        w.back() = kEmphasisVowels[v][0];
                        if (e.WordKey(w) && e.Tags(w).find_first_of("MH") == std::string::npos) {
                            rs[i] = w.back();
                            changed = true;
                        }
                        continue;
                    }
                }
                if (PlainWordDrawl(e, rs, i)) {
                    // 下さいいいい, もういいぃいい: the drawl of the word, lengthenings after the ～ the word
                    // stage reads, so a syllable closed by a stop takes one ~ (お願いいいい 부탁~, spec SND-23).
                    std::u32string marks = Drawn(rs, i, end).empty() ? std::u32string() : U"～" + StretchMarks(rs, i, end);
                    const size_t to = AbsorbClip(rs, end, marks);
                    rs = Spliced(rs, i, marks, to);
                    changed = true;
                    i--;
                } else if (Volitional(rs, i) && e.StemEnds(rs, from, i - 1) && e.Reach(rs, from, i - 1) < i) {
                    rs = Spliced(rs, i, U"う", end);
                    changed = true;
                } else if (r == U'ー' && end == i + 1 && In(prev, U"こそど") && (i - 1 == from || In(rs[i - 2], U"てでにはがをもとへ") ||
                                                    e.ReadsAsWords(std::u32string_view(rs).substr(from, i - 1 - from))) &&
                           end < rs.size() &&
                           IsKanjiRune(rs[end]) &&
                           e.Reach(Spliced(rs, i, U"う", end), from, i) > std::max(e.Reach(rs, from, i), i)) {
                    // The adverbs こう, そう and どう spelled with ー before a kanji, where a key then reads
                    // further than as written (そー言えば そう言えば, どーしてこー眠い), where the word starts there: at the start of
                    // the kana, after a て form or a particle, or after words (not the こう of そっこー, けっこー).
                    rs = Spliced(rs, i, U"う", end);
                    changed = true;
                } else if (!shoutTsu && !e.StemTagged(rs, from, i, "H") &&  // おいしぃ～: the い of an adjective
                           !In(prev, U"あいうえおぁぃぅぇぉ") &&
                           ((end < rs.size() && In(rs[end], U"ッっ！？!?") && end - i >= 2 &&
                             std::any_of(rs.begin() + i, rs.begin() + end, IsSmallVowel) && e.Reach(rs, from, i) <= i &&
                             e.WordEnds(rs, from, i)) ||
                            // Three or more plain vowel kana after words, before a pause or a ッ
                            // (待ったああああっ, 言うなあああっ: a key such as なあ may take one).
                            (plainStart && (!Drawn(rs, i, end).empty() || teDrawl) && e.Reach(rs, from, i) <= i + 1 &&
                             e.ReadsTo(rs, i) && (end >= rs.size() || IsPause(rs[end]) || In(rs[end], kTsu))))) {
                    // A shout: そりゃああぁあッ, 何ぃいいぃッ, 待ったああああっ, its vowel kana
                    // drawn marks when there are three or more, which take the ッ after them.
                    std::u32string marks = Drawn(rs, i, end);
                    const size_t to = AbsorbClip(rs, end, marks);
                    rs = Spliced(rs, i, marks, to);
                    changed = true;
                    i--;
                } else if (!plainStart && (end >= rs.size() || IsPause(rs[end]) || shoutTsu) &&
                           std::any_of(rs.begin() + i, rs.begin() + end, [](char32_t c) { return c == U'ー'; }) &&
                           !SoundRun(rs, i, end, ctx.extraBuiltin)) {
                    if (v == 3 && LongE(rs, i, end) && !In(prev, U"てでね") && !e.WordWithEnds(rs, from, i, U"") &&
                        e.WordWithEnds(rs, from, i, U"い", 4)) {
                        rs = Spliced(rs, i, U"い", end);  // the long vowel spelled: せんせー せんせい
                        changed = true;
                    } else if (LengthensWord(e, rs, from, i) &&
                               !(prev == U'て' && rs[i - 2] == U'っ' && end < rs.size() && In(rs[end], U"？?"))) {  // 作るってー？
                        // 提督ー 提督～, 待ってー 待って～, だなぁー だなぁ～ (a particle keeps its vowel)
                        size_t keep = i;
                        if (!IsKanjiRune(prev) && !In(prev, kDrawlKana)) {
                            while (keep < end && IsSmallVowel(rs[keep])) keep++;
                        }
                        // A run of two or more is drawn out, with the shout's っ (だめーーっ！ 안돼에엣!); one
                        // is ～ (提督ー 제독~, だめーっ！ 안돼~!).
                        if (const std::u32string marks = StretchMarks(rs, keep, end, false, CuteEnding(std::u32string_view(rs).substr(0, keep))); marks.size() >= 2) {
                            // The ～ stays for the word stage, which reads it as before; the marks after it
                            // say how long (the first is the ～'s own).
                            std::u32string drawn = U"～" + marks;
                            const size_t to = AbsorbClip(rs, end, drawn);
                            rs = Spliced(rs, keep, drawn, to);
                        } else {
                            size_t to = end;
                            while (shoutTsu && to < rs.size() && In(rs[to], kTsu)) to++;  // だめーっ！, 来たーッ！ だめ～！, 来た～！
                            rs = Spliced(rs, keep, U"～", to);
                        }
                        changed = true;
                    }
                } else if (!plainStart && (end >= rs.size() || IsPause(rs[end]) || longTsu) &&
                           (In(prev, kDrawlKana) || (!Drawn(rs, i, end).empty() && e.ReadsTo(rs, i))) &&
                           !(prev == U'て' && i >= 3 && rs[i - 2] == U'っ' && rs[i - 3] == U'だ') &&  // 何だってぇ
                           v >= 0 && std::all_of(rs.begin() + i, rs.begin() + end,
                                                 [&](char32_t c) { return c == kEmphasisVowels[v][0]; }) &&
                           !SoundRun(rs, i, end, ctx.extraBuiltin) && LengthensWord(e, rs, from, i)) {
                    // A drawl: ていとくぅ, ないでぇ, なのぉ; a shout's っ goes with a long one. Two
                    // kana that draw out a word said twice are a cry drawn out too (待って待ってぇぇ).
                    std::u32string marks = Drawn(rs, i, end);
                    if (marks.empty() && copyDrawl) marks.assign(2, kDrawnMark);
                    const size_t to = longTsu ? AbsorbClip(rs, end, marks) : end;
                    rs = Spliced(rs, i, marks, to);
                    changed = true;
                    i--;
                }
                continue;
            }
            if (plainStart) {
                // A run of three or more plain vowels of the kana before it inside a word
                // (すごおおおい, ながあああい, せんぱあああい), or of two before the い of an
                // adjective stem (さむううい): the word with one vowel kana when it has it
                // (おばあああちゃん), else without the run, when a key that starts before the
                // kana then reads past the run or the stem before its い.
                if (v < 0) continue;
                vowelRun = true;
                stemRun = rs[end] == U'い' && e.StemTagged(rs, from, i, "H");
                if (end - i < 3 && !stemRun) continue;  // いいよ, ええもん
                cands = {std::u32string_view(&kEmphasisVowels[v][1], 1), U""};
            } else {
                const bool inWord = i >= 2 && (IsHiraganaRune(rs[i - 2]) || IsKanjiRune(rs[i - 2]));  // おねー, not うー
                if (IsSmallVowel(rs[end]) ||
                    (rs[end] == U'っ' && (end + 1 >= rs.size() || !IsHiraganaRune(rs[end + 1]) || rs[end + 1] == U'て')) ||
                    (In(prev, U"かなねさわ") && rs[end] != U'ん' && !e.LongStem(rs, from, i) &&
                     (IsSmallVowel(r) ||  // かぁいい
                      (e.Reach(Spliced(rs, i, U"", end), from, i - 1) <= i &&       // in a word: なんとなーく, なさーい
                       !(rs[end] == U'い' && e.AdjectiveStemBefore(rs, from, i)))) &&  // めんどくさーい
                     !(Nickname(std::u32string_view(rs).substr(end)) && inWord)) ||  // a particle: お花見か～いいわね
                    (In(rs[end], U"おご") && !(v == 4 && e.Reach(Spliced(rs, i, U"う", end), from, i) > end + 1)) ||
                    (Nickname(std::u32string_view(rs).substr(end)) && !inWord)) {
                    continue;  // うーちゃん, むーお姉ちゃん
                }
                cands = {U""};
                if (v == 1) cands.push_back(U"い");
                if (v == 2 || v == 4) cands.push_back(U"う");
                if (v == 3 && LongE(rs, i, end)) cands.insert(cands.end(), {U"い", U"え"});
                if (v == 3 && end == i + 1 && r == U'ぇ') cands.push_back(U"え");  // おめぇ おめえ
                if (Nickname(std::u32string_view(rs).substr(end))) {
                    // おねーさん, おにーちゃん: the long vowel, when a word, kana spellings included, then
                    // reaches the honorific.
                    size_t start = i - 1;
                    while (start > 0 && i - start < 8 && (IsHiraganaRune(rs[start - 1]) || IsKanjiRune(rs[start - 1]))) start--;
                    for (size_t k = 1; k < cands.size(); k++) {
                        if (e.KanaReach(Spliced(rs, i, cands[k], end), start, i) >= i + cands[k].size()) {
                            rs = Spliced(rs, i, cands[k], end);
                            changed = true;
                            break;
                        }
                    }
                    continue;
                }
            }
        } else {
            continue;
        }
        // The mark lengthens an adjective stem before its い (すごーい, おそーい).
        const bool adjective = rs[end] == U'い' && e.StemTagged(rs, from, i, "H");
        if (!vowelRun && rs[i] != U'っ' && adjective) cands.resize(1);
        if (v == 3 && LongE(rs, i, end)) {
            // A word of the e row spelled with ー that goes on two or more characters past it to
            // the end of the kana, over a sound that the mark would otherwise belong to: てーとく
            // ていとく (てー is a sound), but not へーそうなんだ.
            const std::u32string_view tails[] = {U"い", U"え"};
            int found = -1;
            for (int k = 0; k < 2 && found < 0; k++) {
                const std::u32string m = Spliced(rs, i, tails[k], end);
                const size_t reach = e.KanaReach(m, from, i);
                if (reach >= i + 3 && (reach >= m.size() || !IsHiraganaRune(m[reach]) || IsSmallVowel(m[reach]))) found = k;
            }
            if (found >= 0) {
                rs = Spliced(rs, i, tails[found], end);
                changed = true;
                continue;
            }
        }
        if ((IsSmallVowel(r) || r == U'ー') && end == i + 1 && SpelledWordStart(e, rs, from, i) != std::u32string::npos) {
            // A word spelled with the mark keeps it, unless the long vowel spelled out makes a
            // longer word with what follows (おはよーございます おはようございます, not おはよー
            // and ございます).
            const size_t spelled = e.Reach(rs, from, i);
            bool longer = false;
            for (size_t k = 1; k < cands.size() && !longer; k++) {
                longer = e.Reach(Spliced(rs, i, cands[k], end), from, i) > spelled + cands[k].size();
            }
            if (!longer) continue;
        }
        if (r == U'っ' && CopiedAfter(rs, i, end)) continue;
        if (ParticleBreak(e, rs, i, end)) continue;
        const size_t before = e.Reach(rs, from, i);
        // A sound that ends in the っ stands only before と; before other kana the っ is emphasis
        // when a verb or adjective stem or a word of two kana or more past it follows (ひっどい,
        // おっかしい; not あっぶね, さっお).
        const bool sound = SoundWord(rs, from, end, ctx.extraBuiltin);
        const bool soundTsu = sound && r == U'っ' && rs[end] != U'と';
        const size_t covered = SoundCoverEnd(e, rs, from, i, ctx.extraBuiltin);
        if (before <= end && (covered > 0 || (sound && !soundTsu)) && !vowelRun && r != U'っ' && end < rs.size() &&
            IsHiraganaRune(rs[end]) && !IsSmallVowel(rs[end])) {
            // A sound that holds the run gives it up to a word drawn out (DrawnWord: べーつに べつに,
            // ほーんと ほんと; not へーそうなんだ, えーっと, さぁて, まぁでも).
            std::u32string fill;
            size_t wordEnd = 0;
            if (DrawnWord(e, rs, i, end, std::max(covered, sound ? end : 0), false, fill, wordEnd)) {
                rs = Spliced(rs, i, fill, end);
                changed = true;
                continue;
            }
        }
        if (before > end || covered > 0 || (sound && !soundTsu)) continue;  // もっと, せーの, おーい
        if (cands.empty()) continue;
        int best = -1;
        bool spelled = false;
        size_t bestReach = std::max(before, end), wordEnd = 0;
        const bool afterWords = r == U'～' && i > from + 1 && e.ReadsAsWords(std::u32string_view(rs).substr(from, i - from));
        for (size_t k = 0; k < cands.size(); k++) {
            const std::u32string_view c = cands[k];
            const std::u32string m = Spliced(rs, i, c, end);
            // The long vowel of the e row only within a word that starts before the kana it
            // lengthens (せんせーが, not the めい of てめーは).
            // Where the kana and kanji before a ～ read as words and particles, a word that the kana
            // right before it starts reads at least as far as the word right after it (not the はで
            // of これは～です).
            size_t reach = (v == 3 && !c.empty()) || vowelRun ? (i >= 2 ? e.Reach(m, from, i - 1) : 0)
                                                               : e.Reach(m, from, i, afterWords ? e.KeyEnd(m, i + c.size()) : 0);
            if (reach <= i + c.size() || (soundTsu && reach < i + 2 && !e.StemTagged(m, from, reach, "H"))) continue;
            const size_t far = reach;
            reach += end - i - c.size();
            if (reach > bestReach) {
                best = static_cast<int>(k);
                bestReach = reach;
                wordEnd = far;
            } else if (reach == bestReach && best == 0) {
                spelled = true;  // the long vowel reads as far: だいじょーぶ
            }
        }
        bool read = best >= 0;  // a key reaches past the mark
        if (best < 0 && stemRun) {
            best = 1;  // an adjective stem before its い: すごおおおい
            read = true;
        } else if (best < 0 && !vowelRun && In(rs[end], kConjKana) &&
                   ((rs[i] == U'っ' && IsKanjiRune(prev) && In(rs[end], U"かきくけこがぎぐげご")) ||
                    (rs[i] != U'っ' && (IsKanjiRune(prev) ? (r != U'～' && r != U'〜') || KanjiStemDrawn(e, snap, rs, from, i, end) : e.StemEnds(rs, from, i))))) {
            best = 0;
            read = rs[i] != U'っ';  // a stem before its ending: やーめーて
        }
        if (best < 0 && rs[i] == U'ー') {
            // A longer word, kana spellings included, that starts further back in the run and
            // goes past the mark: おにいちゃーん おにいちゃん.
            size_t start = i - 1;
            while (start > 0 && i - start < 8 && (IsHiraganaRune(rs[start - 1]) || IsKanjiRune(rs[start - 1]))) start--;
            const size_t plain = std::max(e.KanaReach(rs, start, i), end);
            for (size_t k = 0; k < cands.size() && best < 0; k++) {
                const size_t reach = e.KanaReach(Spliced(rs, i, cands[k], end), start, i);
                if (reach > i + cands[k].size() && reach + (end - i - cands[k].size()) > plain) {
                    best = static_cast<int>(k);
                    wordEnd = reach;
                }
            }
            // A word that starts after another inside the run of kana (あんな + しょーもない
            // しょうもない): the long vowel spelled when it then goes past the mark.
            for (size_t j = start + 1; j < i && best < 0; j++) {
                if (!IsHiraganaRune(rs[start]) || !e.WordKey(std::u32string_view(rs).substr(start, j - start))) continue;
                for (size_t k = 1; k < cands.size() && best < 0; k++) {
                    bool stem = false;
                    const std::u32string m = Spliced(rs, i, cands[k], end);
                    const size_t n = e.WordAt(m, j, stem);
                    // A stem before its ending, or a word that ends the run of kana (お年玉 +
                    // ちょーだい); not one that stops inside it (しゅうりょ of しゅーりょー).
                    if (!stem && j + n < m.size() && (IsHiraganaRune(m[j + n]) || m[j + n] == U'ー')) continue;
                    if (j + n > i + cands[k].size()) {
                        best = static_cast<int>(k);
                        wordEnd = j + n;
                    }
                }
            }
            read = best >= 0;
        }
        if (best < 0) continue;
        // Three or more small vowels inside a word draw out its last syllable (いたぁぁぁい
        // いたい + 3 drawn marks, 아파아아아), where plain vowels and dashes lengthen it (すごおおおい).
        const std::u32string drawn =
            !vowelRun && cands[best].empty() && std::all_of(rs.begin() + i, rs.begin() + end, IsSmallVowel) ? Drawn(rs, i, end)
                                                                                                               : std::u32string();
        const bool lengthened =
            read && (vowelRun || !drawn.empty() ||
                     (!spelled && cands[best].empty() && std::any_of(rs.begin() + i, rs.begin() + end, IsDash)));
        const std::u32string stretch = rs.substr(i, end - i);
        const bool cute = CuteEnding(std::u32string_view(rs).substr(0, i));
        rs = Spliced(rs, i, cands[best], end);
        changed = true;
        if (lengthened) {
            // The lengthening of the last syllable of a phrase is marked at its end: せんぱーい,
            // やーめーて. Not when no word read reaches past a syllable with a small kana
            // (だーにゃ), nor for an adjective before a comma (深～い、訳).
            size_t q = i + 1;
            if (q < rs.size() && In(rs[q], U"ゃゅょ")) q++;
            const bool pause = q == rs.size() || (IsPause(rs[q]) && rs[q] != U'～' && rs[q] != kLengthenMark &&
                                                  !(rs[q] == U'、' && rs[i] == U'い' && e.StemTagged(rs, from, i, "H")));
            // An adjective lengthened before its い ends its phrase before a shout's っ too, which the
            // lengthening takes (痛ーいっ！ 아파~!).
            const bool shout = ShoutEnd(rs, q) &&
                               (!drawn.empty() || (q < rs.size() && In(rs[q], kTsu) && adjective && cands[best].empty()));
            if (IsHiraganaRune(rs[i]) && (q == i + 1 || wordEnd >= q) && (pause || shout)) {
                if (drawn.empty()) {
                    // One lengthening for one mark, a drawn mark for each of two or more (せんぱーい！
                    // 선배~!, せんぱーーい！ 선배애애!).
                    std::u32string marks = StretchMarks(stretch, 0, stretch.size(), false, cute);
                    size_t to = q;
                    if (marks.size() >= 2 && marks.front() != U'～') {
                        to = AbsorbClip(rs, q, marks);
                    } else {
                        while (to < rs.size() && In(rs[to], kTsu)) to++;
                    }
                    rs = Spliced(rs, q, marks, to);
                } else {
                    std::u32string marks = drawn;
                    const size_t to = AbsorbClip(rs, q, marks);  // いたぁぁぁいっ 아파아아앗
                    rs = Spliced(rs, q, marks, to);
                }
            }
        }
    }
    // A run of ー or ～ still inside a hiragana word draws the word out where DrawnWord reads it so
    // (かーしこまりました, 寒くなーい？): the run dropped, with kLengthenMark after the syllable it
    // drew out when that ends the phrase, or the long vowel spelled (じーさん じいさん).
    for (size_t i = 1; i < rs.size(); i++) {
        if (!IsDash(rs[i]) || !IsHiraganaRune(rs[i - 1])) continue;
        size_t j = i;
        while (j < rs.size() && IsDash(rs[j])) j++;
        size_t from = i - 1;
        while (from > 0 && i - from < 4 && (IsHiraganaRune(rs[from - 1]) || IsKanjiRune(rs[from - 1]))) from--;
        // A ー or ～ that ends a volitional form, after a verb stem of two or more characters, with
        // a kanji or する, before a sentence particle that ends the phrase or a quoting っと or って is
        // written う as at the end (しよーや しようや, がんばろーぜ, 探ろーっと).
        bool stem = false;
        for (size_t k = from; k + 1 < i && !stem; k++) {
            stem = (i - 1 - k >= 2 || IsKanjiRune(rs[k]) || rs[k] == U'し') &&
                   e.Tags(rs.substr(k, i - 1 - k)).find_first_of("MH") != std::string::npos;
        }
        if (Volitional(rs, i) && stem &&
            ((In(rs[j], U"よやぜぞねがなかわさ") && (ShoutEnd(rs, j + 1) || In(rs[j + 1], U"よね"))) || rs.substr(j).starts_with(U"っと") ||
             rs.substr(j).starts_with(U"って"))) {
            rs = Spliced(rs, i, U"う", j);
            changed = true;
            continue;
        }
        if (ParticleBreak(e, rs, i, j)) continue;
        const size_t covered = SoundCoverEnd(e, rs, from, i, ctx.extraBuiltin);
        std::u32string fill;
        size_t wordEnd = 0;
        if (!DrawnWord(e, rs, i, j, std::max(covered, SoundWord(rs, from, j, ctx.extraBuiltin) ? j : 0), true, fill, wordEnd)) {
            continue;
        }
        const std::u32string stretch = rs.substr(i, j - i);
        const bool cute = CuteEnding(std::u32string_view(rs).substr(0, i));
        rs = Spliced(rs, i, fill, j);
        changed = true;
        if (!fill.empty()) continue;
        size_t q = i + 1;
        if (q < rs.size() && In(rs[q], U"ゃゅょ")) q++;
        size_t to = q;
        while (to < rs.size() && In(rs[to], kTsu)) to++;
        if (wordEnd < q || (to < rs.size() && (!IsPause(rs[to]) || IsDash(rs[to]) || rs[to] == kLengthenMark))) continue;
        std::u32string marks = StretchMarks(stretch, 0, stretch.size(), false, cute);
        if (marks.size() >= 2 && marks.front() != U'～') to = AbsorbClip(rs, q, marks);
        rs = Spliced(rs, q, marks, to);
    }
    if (!changed) return std::string(text);
    return EncodeText(rs);
}

bool DrawnInWord(std::u32string_view rs, size_t i, size_t j, size_t soundEnd, const LineContext& ctx, const dict::Snapshot& snap) {
    std::u32string fill;
    size_t wordEnd = 0;
    return DrawnWord(Emphasis(ctx, snap), rs, i, j, soundEnd, false, fill, wordEnd);
}

std::string JoinSpelledOut(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    if (text.find("・") == std::string_view::npos) return std::string(text);
    const std::u32string rs = DecodeText(text);
    const Emphasis e(ctx, snap);
    std::u32string out;
    bool changed = false;
    size_t at = 0;
    for (size_t i = 0; i < rs.size(); i++) {
        if (i > 0 && IsWordRune(rs[i - 1])) continue;
        std::vector<size_t> ends;
        for (size_t p = i;;) {
            const size_t q = SpelledPiece(rs, p, ends.empty());
            if (q == p) break;
            ends.push_back(q);
            if (q + 1 >= rs.size() || rs[q] != U'・') break;
            p = q + 1;
        }
        if (ends.size() < 2) continue;
        const size_t end = ends.back();
        if (end < rs.size() && IsWordRune(rs[end]) && !SpelledTail(std::u32string_view(rs).substr(end))) continue;
        std::u32string joined;
        bool kanjiOnly = true;
        for (size_t k = i; k < end; k++) {
            if (rs[k] == U'・') continue;
            joined.push_back(rs[k]);
            kanjiOnly = kanjiOnly && IsKanjiRune(rs[k]);
        }
        if (kanjiOnly) continue;  // a list (赤・青・黄) or a compound read character by character
        // Kana only, hiragana or both: a run that is no word is read kana by kana.
        const bool kana = std::none_of(joined.begin(), joined.end(), [](char32_t c) { return IsKanjiRune(c); });
        const bool hiragana = std::any_of(joined.begin(), joined.end(), [](char32_t c) { return IsHiraganaRune(c); });
        // Two pieces are a word only before explicit punctuation (ば・か！, not ば・か at the end
        // of a line); a lone ー piece keeps the run literal (あ・ー), and a run with a lone ー
        // or small kana piece that is not joined is read piece by piece (あ・ゃ 아・야).
        const bool closed = end < rs.size() && In(rs[end], U"！？!?…‥、。」』）");
        bool dash = false, lone = false;
        for (size_t k = i + 1; k < end; k++) {
            if (rs[k - 1] != U'・' || (k + 1 < end && rs[k + 1] != U'・')) continue;
            dash = dash || rs[k] == U'ー';
            lone = lone || rs[k] == U'ー' || IsSmallVowel(rs[k]) || In(rs[k], U"ゃゅょゎャュョヮァィゥェォ");
        }
        bool word = !dash;
        size_t kata = 0;
        while (kata < joined.size() && IsKatakanaRune(joined[kata])) kata++;
        if (kata > 0) {
            std::u32string key = joined.substr(0, kata);
            while (!key.empty() && In(key.back(), U"ーッ")) key.pop_back();
            word = key.size() >= 2 && key.find(U'ー') == std::u32string::npos &&  // a name: スー・チー
                   (ends.size() > 2 || closed) &&                                  // バ・ン
                   (!e.Tags(key).empty() || !e.Tags(ToHiragana(key)).empty()) &&  // a name: ア・イ
                   !(ends.size() == 2 && e.NameKey(key) && !e.CommonWordKey(key));  // ユ・リ, not マ・ジ
            word = word && !dash;
            if (!word && !hiragana && !lone) continue;  // katakana stay for the word stage (ア・イ 아·이)
        } else {
            // A word the dictionary reads; two kana pieces only before punctuation and not two
            // particles (て・を). A list, a label's choices or a name are read kana by kana
            // (あ・い・う 아·이·우).
            const std::u32string core = ToHiragana(joined);  // kana in hiragana: さ・イ・テ・い
            word = !dash && !AfterLabel(rs, i) && !KanaOrder(rs, i, end) &&
                   !(hiragana && e.NameKey(core, true) && !e.WordKey(core)) &&
                   (e.ReadsAll(core) || Emphasis::LexiconKey(ToKatakana(core), ctx.extraBuiltin)) &&
                   (!kana || ends.size() > 2 || (closed && !ParticlePair(rs, i, end)));
            joined = core;
        }
        if (!word) {
            if (!kana) continue;
            out.append(rs, at, i - at);
            if (lone) {
                out += Literal(rs, i, end);
            } else {
                out.push_back(kEmphasisOpen);
                out += DecodeText(ReadKana(EncodeText(ToHiragana(joined))));  // か・ん・こ・れ 칸・코・레
                out.push_back(kEmphasisClose);
            }
            at = end;
            i = end - 1;
            changed = true;
            continue;
        }
        out.append(rs, at, i - at);
        out.push_back(kEmphasisOpen);
        out += joined;
        out.push_back(kEmphasisClose);
        at = end;
        i = end - 1;
        changed = true;
    }
    if (!changed) return std::string(text);
    out.append(rs, at, std::u32string::npos);
    return EncodeText(out);
}

// Emphasis::ReadsAll of the starts of one run of text that only grows at its end, each asked for with an end at
// most window characters before the end of the run: the words that no later question reads otherwise are walked once.
class RunStartReader {
public:
    RunStartReader(const Emphasis& e, size_t window) : e_(e), window_(window) {}

    // ReadsAll(text[from, to)); text[from, now) is the run so far.
    bool Reads(std::u32string_view text, size_t from, size_t now, size_t to) {
        if (from != from_) {
            from_ = at_ = from;
            settled_ = Emphasis::Reading::On;
        }
        // Every later question ends here or behind it.
        const size_t first = End(text, std::max(from, now - std::min(now, window_)));
        while (settled_ == Emphasis::Reading::On && at_ + kMaxKeyRunes < first) settled_ = e_.ReadWord(text.substr(0, first), at_);
        // Its rest, read as no word, is told from its end alone where that is short, so no later question changes it.
        if (settled_ != Emphasis::Reading::On) return settled_ == Emphasis::Reading::Whole;
        const std::u32string_view w = text.substr(0, End(text, to));
        for (size_t p = at_; p < w.size();) {
            if (const Emphasis::Reading r = e_.ReadWord(w, p); r != Emphasis::Reading::On) return r == Emphasis::Reading::Whole;
        }
        return true;
    }

private:
    size_t End(std::u32string_view text, size_t to) const { return from_ + Emphasis::Undrawn(text.substr(from_, to - from_)).size(); }

    const Emphasis& e_;
    size_t window_;
    size_t from_ = std::u32string_view::npos;
    size_t at_ = 0;  // the words of text[from_, at_) are read
    Emphasis::Reading settled_ = Emphasis::Reading::On;
};

// Emphasis::ReadsAll of the ends of the runs of one text: what is read from each character to the end of its run
// is remembered.
class RunEndReader {
public:
    RunEndReader(const Emphasis& e, std::u32string_view text) : e_(e), text_(text) {}

    // The end of the run of hiragana and ー at from; from never goes back.
    size_t RunEnd(size_t from) {
        if (from > end_ || !found_) {
            found_ = true;
            for (end_ = from; end_ < text_.size() && (IsHiraganaRune(text_[end_]) || text_[end_] == U'ー');) end_++;
            undrawn_ = from + Emphasis::Undrawn(text_.substr(from, end_ - from)).size();
        }
        return end_;
    }

    // ReadsAll(text[from, end of its run)).
    bool Reads(size_t from) {
        if (read_.empty()) read_.assign(text_.size(), Emphasis::Reading::On);
        std::vector<size_t> steps;
        Emphasis::Reading r = Emphasis::Reading::Whole;
        for (size_t p = from; p < undrawn_;) {
            if (r = read_[p]; r != Emphasis::Reading::On) break;
            steps.push_back(p);
            if (r = e_.ReadWord(text_.substr(0, undrawn_), p); r != Emphasis::Reading::On) break;
            r = Emphasis::Reading::Whole;
        }
        for (const size_t p : steps) read_[p] = r;
        return r == Emphasis::Reading::Whole;
    }

private:
    const Emphasis& e_;
    std::u32string_view text_;
    bool found_ = false;
    size_t end_ = 0, undrawn_ = 0;
    std::vector<Emphasis::Reading> read_;  // On: not read yet
};

// Reads the text once, into out: only the keys that cover a ゔ are looked for, from the characters that the
// longest key reaches it from, so a run of many ゔ costs no more for each of them.
std::string ReadUnheldVu(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    if (text.find("ゔ") == std::string_view::npos && text.find("う゛") == std::string_view::npos &&
        text.find("う\u3099") == std::string_view::npos) {
        return std::string(text);
    }
    const std::u32string rs = DecodeText(text);
    const Emphasis e(ctx, snap);
    const size_t longest = e.LongestKeyRunes();
    RunStartReader starts(e, longest);
    RunEndReader ends(e, rs);
    std::u32string out;
    out.reserve(rs.size());
    size_t a = 0;  // where the run of hiragana and ー at the end of out starts
    const auto write = [&](std::u32string_view s) {
        for (const char32_t c : s) {
            out.push_back(c);
            if (!IsHiraganaRune(c) && c != U'ー') a = out.size();
        }
    };
    bool changed = false;
    for (size_t at = 0; at < rs.size();) {
        // The mark that the normalize stage left apart (しう゛ぁるみゃー) is the same ゔ.
        const bool apart = rs[at] == U'う' && at + 1 < rs.size() && In(rs[at + 1], U"゛\u3099");
        if (rs[at] != U'ゔ' && !apart) {
            write(std::u32string_view(rs).substr(at++, 1));
            continue;
        }
        changed = changed || apart;
        const size_t after = at + (apart ? 2 : 1);
        // The run counts its lengthening marks (ゔぃーな ヴィーナ).
        const size_t i = out.size(), z = ends.RunEnd(after);
        const size_t from = std::max(a, i - std::min(i, longest - 1));
        std::u32string near = out.substr(from);
        near.push_back(U'ゔ');
        near.append(rs, after, std::min(z - after, longest - 1));
        const std::u32string kata = ToKatakana(near);
        // The character of rs that character k > i of the text is.
        const auto source = [&](size_t k) { return after + (k - i - 1); };
        std::vector<size_t> passing;  // where a key that covers the ゔ may start
        for (size_t j = from; j <= i; j++) {
            if (e.MayPass(EncodeText(std::u32string_view(kata).substr(j - from, longest)), i - j)) passing.push_back(j);
        }
        bool held = false;
        for (const size_t j : passing) held = held || j + e.LongestKey(std::u32string_view(kata).substr(j - from)) > i;
        if (held) {
            write(U"ゔ");
            at = after;
            continue;
        }
        // A name that only the name layer spells in katakana is written so (ゔぃーな ヴィーナ 비나), where
        // the kana after it read as words (ゔぃーなちゃん) and so do the kana before it, two at least
        // (あのゔぃーな; not the シヴァ or ヴァル of しゔぁるみゃー).
        size_t nameFrom = 0, nameTo = 0;
        for (const size_t j : passing) {
            if (j > a && j - a < 2) continue;
            for (size_t k = std::min(from + kata.size(), j + longest); k > i && nameTo == 0; k--) {
                const std::u32string_view key = std::u32string_view(kata).substr(j - from, k - j);
                if (!e.MayPass(EncodeText(key), k - j - 1) || !e.NameKey(key) || !(source(k) == z || ends.Reads(source(k)))) continue;
                if (j > a && !starts.Reads(out, a, i, j)) break;
                nameFrom = j;
                nameTo = k;
            }
            if (nameTo > 0) break;
        }
        changed = true;
        if (nameTo > 0) {
            out.resize(nameFrom);
            write(std::u32string_view(kata).substr(nameFrom - from, nameTo - nameFrom));
            at = source(nameTo);
            continue;
        }
        at = after;
        const char32_t next = at < rs.size() ? rs[at] : 0;
        switch (next) {
            case U'ぁ': write(U"ば"); at++; break;
            case U'ぃ': write(U"び"); at++; break;
            case U'ぇ': write(U"べ"); at++; break;
            case U'ぉ': write(U"ぼ"); at++; break;
            case U'ゃ': write(U"びゃ"); at++; break;
            case U'ゅ': write(U"びゅ"); at++; break;
            case U'ょ': write(U"びょ"); at++; break;
            default:
                // Before a lengthening, っ, ん or another u (ゔゔゔ), or alone, it is a groan in u (ゔー 으~).
                write(next == 0 || !IsJapaneseRune(next) || In(next, U"ーっんぅうゔ～") ? U"う" : U"ぶ");
        }
    }
    return changed ? EncodeText(out) : std::string(text);
}

std::string ReadCommaSpelled(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    if (text.find("、") == std::string_view::npos) return std::string(text);
    std::u32string rs = DecodeText(text);
    const Emphasis e(ctx, snap);
    const auto plainKana = [](char32_t r) {
        return (IsHiraganaRune(r) || IsKatakanaRune(r)) && !IsSmallVowel(r) &&
               !In(r, U"ーっッゃゅょャュョゎヮぁぃぅぇぉァィゥェォ");
    };
    bool changed = false;
    for (size_t i = 0; i < rs.size(); i++) {
        if ((i > 0 && IsWordRune(rs[i - 1])) || !plainKana(rs[i])) continue;
        size_t end = i + 1, pieces = 1;
        while (end + 1 < rs.size() && rs[end] == U'、' && plainKana(rs[end + 1]) && (end + 2 >= rs.size() || !IsWordRune(rs[end + 2]))) {
            end += 2;
            pieces++;
        }
        // Not a run that goes on into a kana word after another comma (す、す、すみません); a comma
        // before って or another word ends it (あ、の、ね、って 아, 노, 네, 라고).
        if (pieces < 3 || (end < rs.size() && (IsWordRune(rs[end]) || (rs[end] == U'、' && end + 1 < rs.size() && plainKana(rs[end + 1]))))) {
            i = end - 1;
            continue;
        }
        std::u32string joined;
        bool same = false;  // a kana said again is a stutter (す、す), not a spelling
        for (size_t k = i; k < end; k += 2) {
            joined.push_back(rs[k]);
            same = same || (k > i && rs[k] == rs[k - 2]);
        }
        const std::u32string core = ToHiragana(joined);
        if (same || !e.ReadsAll(core)) {
            i = end - 1;
            continue;
        }
        std::u32string heard;
        for (size_t k = i; k < end; k += 2) {
            if (k > i) heard.push_back(U'、');
            heard += DecodeText(ReadKana(EncodeText(ToHiragana(std::u32string(1, rs[k])))));
        }
        rs = Spliced(rs, i, heard, end);
        i += heard.size() - 1;
        changed = true;
    }
    return changed ? EncodeText(rs) : std::string(text);
}

// Whether w is one word of the dictionary: a key, kana spellings included, alone or before a
// copula or particle (おとな+の, マジ+かよ), or a verb or adjective stem before kana of its
// ending only (し+てました); not keys one after the other (しら+さき).
bool SpacedWord(const Emphasis& e, std::u32string_view w) {
    bool stem = false;
    const size_t n = e.WordAt(w, 0, stem);
    if (n == 0) return false;
    if (n == w.size() || (n >= 2 && SpelledTail(w.substr(n)) && w.size() - n <= 3)) return true;
    return stem && std::all_of(w.begin() + n, w.end(), [](char32_t c) { return In(c, U"てでたっまします んだいうかよねなのわぞさければ"); });
}

std::string WriteSpacedStutters(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    if (text.find(' ') == std::string_view::npos && text.find("　") == std::string_view::npos) return std::string(text);
    std::u32string rs = DecodeText(text);
    const Emphasis e(ctx, snap);
    const auto space = [](char32_t r) { return r == U' ' || r == U'　'; };
    bool changed = false;
    for (size_t i = 0; i + 3 < rs.size(); i++) {
        if (!IsHiraganaRune(rs[i]) || In(rs[i], U"ぁぃぅぇぉゃゅょゎっん") || !space(rs[i + 1]) || rs[i + 2] != rs[i]) continue;
        // An interjection stays a cry before the word (あ あなた 아 당신).
        if (dict::InClass(HDTRANS_CLASS("sound.stutter-interjection"), EncodeText(ToKatakana(std::u32string_view(rs).substr(i, 1))))) continue;
        if (i > 0 && !In(rs[i - 1], U"\n「『（(“‘〈《【。、，！？!?…‥―─—）)」』")) continue;
        size_t kana = i + 2;
        while (kana < rs.size() && IsHiraganaRune(rs[kana])) kana++;
        if (e.LongestKey(std::u32string_view(rs).substr(i + 2, kana - i - 2)) < 2) continue;
        rs.erase(i, 2);
        changed = true;
    }
    return changed ? EncodeText(rs) : std::string(text);
}

std::string JoinSpacedOut(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    if (text.find(' ') == std::string_view::npos && text.find("　") == std::string_view::npos) return std::string(text);
    const std::u32string rs = DecodeText(text);
    const Emphasis e(ctx, snap);
    std::u32string out;
    size_t at = 0;
    const auto space = [](char32_t r) { return r == U' ' || r == U'　'; };
    for (size_t i = 0; i < rs.size(); i++) {
        // A run starts after other than a word or a word and a space (not inside a spaced line).
        if (i > 0 && (IsWordRune(rs[i - 1]) || (i > 1 && space(rs[i - 1]) && IsWordRune(rs[i - 2])))) continue;
        std::vector<size_t> ends;
        for (size_t p = i;;) {
            const size_t q = SpelledPiece(rs, p, ends.empty());
            if (q == p) break;
            ends.push_back(q);
            if (q + 1 >= rs.size() || !space(rs[q])) break;
            p = q + 1;
        }
        if (ends.size() < 3) continue;
        const size_t end = ends.back();
        if (end < rs.size() && IsWordRune(rs[end]) && !SpelledTail(std::u32string_view(rs).substr(end))) continue;
        std::u32string joined;
        for (size_t k = i; k < end; k++) {
            if (!space(rs[k])) joined.push_back(rs[k]);
        }
        if (std::all_of(joined.begin(), joined.end(), [](char32_t c) { return IsKanjiRune(c); })) continue;
        // The same piece of two characters said again (はぁ　はぁ　はぁ) is copies of a sound, no word
        // spaced out; copies of one kana are WriteSpacedCopies'.
        bool copies = ends[0] - i >= 2;
        for (size_t k = 1; k < ends.size() && copies; k++) {
            copies = std::u32string_view(rs).substr(ends[k - 1] + 1, ends[k] - ends[k - 1] - 1) ==
                     std::u32string_view(rs).substr(i, ends[0] - i);
        }
        if (copies) continue;
        // Katakana that starts the run is a key of the dictionary; the rest reads as words in
        // hiragana, and is no list, label's choices or name only.
        size_t kata = 0;
        while (kata < joined.size() && IsKatakanaRune(joined[kata])) kata++;
        const std::u32string core = ToHiragana(joined);
        const bool word = (kata == 0 || !e.Tags(joined.substr(0, kata)).empty() || !e.Tags(core.substr(0, kata)).empty()) &&
                          !AfterLabel(rs, i) && !KanaOrder(rs, i, end) && !(e.NameKey(core, true) && !e.WordKey(core)) &&
                          (SpacedWord(e, joined) || SpacedWord(e, core) || Emphasis::LexiconKey(ToKatakana(core), ctx.extraBuiltin));
        if (!word) continue;
        out.append(rs, at, i - at);
        out += joined;
        at = end;
        i = end - 1;
    }
    if (at == 0) return std::string(text);
    out.append(rs, at, std::u32string::npos);
    return EncodeText(out);
}

}  // namespace hdTrans::pipeline::internal
