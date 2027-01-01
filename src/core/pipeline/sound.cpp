#include "core/pipeline/sound.h"

#include <algorithm>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/dict/classes.h"
#include "core/pipeline/normalize.h"
#include "core/pipeline/protect.h"
#include "core/pipeline/restore.h"
#include "core/pipeline/runes.h"
#include "core/text/hangul.h"
#include "core/text/kana.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"
#include "core/word/conjugation.h"

namespace hdTrans::pipeline {

namespace internal {

namespace {

// The UTF-8 of output::kLengthenMark, which Lengthen writes for a stretch of two or more units.
constexpr std::string_view kLengthenText = "\xEE\x80\x8A";

// Whether k ends in a lengthening: ~ or the marks of a longer stretch (잠깐~, 잠깐\uE00A\uE00A).
bool EndsLengthened(std::string_view k) { return k.ends_with('~') || k.ends_with(kLengthenText); }

// k without the lengthening at its end.
std::string_view WithoutLengthening(std::string_view k) {
    if (k.ends_with('~')) return k.substr(0, k.size() - 1);
    while (k.ends_with(kLengthenText)) k.remove_suffix(kLengthenText.size());
    return k;
}

bool IsKana(char32_t r) { return IsHiraganaRune(r) || IsKatakanaRune(r) || r == U'～'; }

bool In(char32_t r, std::u32string_view set) { return text::OneOf(r, set); }

// Whether character p starts an utterance: the start of the text, or after an opening or closing
// bracket, a sentence end, a comma, a dash or a heart, spaces before p skipped.
bool OpensUtterance(std::u32string_view rs, size_t p) {
    while (p > 0 && (rs[p - 1] == U' ' || rs[p - 1] == U'　')) p--;
    return p == 0 || In(rs[p - 1], U"\n「」『』（）()。！？!?、♪♡♥❤―");
}

// Whether an ASCII space at rs[p] parts a sound that opens its utterance at rs[start] from a
// hiragana word that the dictionary also reads as a conjunction (gram Z0), which would otherwise be
// read as a particle or ending of the sound (あっ でも 앗 하지만, あっ でもさ 앗 하지만): the
// longest dictionary key that starts the hiragana after the space is that word (not あっ だからね,
// whose key だからね no conjunction reads, nor だっけ, ならば, です), and the dictionary has no row
// that drops it (not なんて, which then stays with the sound).
bool SpacedFromText(std::u32string_view rs, size_t start, size_t p, const dict::Snapshot& snap) {
    if (!OpensUtterance(rs, start) || p + 2 >= rs.size() || rs[p] != U' ' || !IsHiraganaRune(rs[p + 1])) return false;
    size_t end = p + 1;
    while (end < rs.size() && IsHiraganaRune(rs[end])) end++;
    std::string run;
    for (size_t k = p + 1; k < end; k++) text::AppendRune(run, rs[k]);
    const std::string word = run.substr(0, snap.WordAt(run));
    if (word.empty()) return false;
    bool conjunction = false;
    for (const dict::Candidate& c : snap.RetrieveRecords(word, dict::LookupMode::General)) {
        if (c.target.empty()) return false;
        conjunction = conjunction || (c.codes != nullptr && c.codes->gram.HasCode("Z0"));
    }
    return conjunction;
}

constexpr std::u32string_view kSmallVowels = U"ァィゥェォ";
constexpr std::u32string_view kPlainVowels = U"アイウエオ";

constexpr std::u32string_view kVowelRows[5] = {
    U"アァカガサザタダナハバパマヤャラワ",
    U"イィキギシジチヂニヒビピミリ",
    U"ウゥクグスズツヅヌフブプムユュル",
    U"エェケゲセゼテデネヘベペメレ",
    U"オォコゴソゾトドノホボポモヨョロヲ",
};

// The vowel row of a katakana, -1 for none.
int VowelOf(char32_t r) {
    for (int v = 0; v < 5; v++) {
        if (In(r, kVowelRows[v])) return v;
    }
    return -1;
}

// Whether r lengthens a syllable ending in the stem character last: ー, ～, the small
// or plain kana of its vowel, or ン or ゥ after ン (んんぅ).
bool Lengthens(char32_t r, char32_t last) {
    if (r == U'ー' || r == U'～') return true;
    if (last == U'ン') return r == U'ン' || r == U'ゥ';
    const int v = VowelOf(last);
    return v >= 0 && (r == kSmallVowels[v] || r == kPlainVowels[v]);
}

// A small vowel kana as the plain one (ァ ア), a plain vowel as itself, 0 otherwise.
char32_t PlainVowel(char32_t r) {
    if (const size_t i = kSmallVowels.find(r); i != std::u32string_view::npos) return kPlainVowels[i];
    if (In(r, kPlainVowels)) return r;
    return 0;
}

// A match that ends in hiragana と, before ー, ～ or small vowels that lengthen it
// (ありがとぉー).
bool EndsInTo(std::u32string_view m) {
    size_t k = m.size() - 1;
    while (k > 0 && (m[k] == U'ー' || m[k] == U'～' || In(m[k], U"ぁぃぅぇぉ"))) k--;
    return m[k] == U'と';
}

constexpr int kMaxLengthening = 16;

char32_t Syllable(int initial, int vowel, int final) {
    return static_cast<char32_t>(0xAC00 + (initial * 21 + vowel) * 28 + final);
}

constexpr int kInitialNone = 11;  // ㅇ
constexpr int kVowelA = 0;        // ㅏ
constexpr int kVowelU = 13;       // ㅜ
constexpr int kVowelEu = 18;      // ㅡ

// Whether r is a syllable without an initial consonant whose vowel is vowel.
bool BareVowel(char32_t r, int vowel) {
    const auto s = text::Split(r);
    return s && s->initial == kInitialNone && s->vowel == vowel;
}

// 우 (with any final) as the weak vowel 으 that a cry of う is written with, also where っ closes it
// (はうっ 하읏, not 하웃); other characters unchanged.
char32_t WeakU(char32_t r) {
    return BareVowel(r, kVowelU) ? text::Join(kInitialNone, kVowelEu, text::Final(r)) : r;
}

// The vowel that lengthens a vowel (ㅑ ㅏ, ㅘ ㅏ, ㅟ ㅣ).
// b with the final ㅅ of its last Hangul syllable dropped (아하핫 아하하).
std::string DropFinalS(std::string b) {
    std::u32string rs = DecodeText(b);
    if (!rs.empty() && rs.back() >= text::kBase && rs.back() <= text::kLast && (rs.back() - text::kBase) % 28 == 19) {
        rs.back() -= 19;
        return EncodeText(rs);
    }
    return b;
}

// Whether the last Hangul syllable of b has a final consonant.
bool FinalConsonant(std::string_view b) {
    const std::u32string rs = DecodeText(b);
    return !rs.empty() && rs.back() >= text::kBase && rs.back() <= text::kLast && (rs.back() - text::kBase) % 28 != 0;
}

constexpr int kLongVowel[21] = {0, 1, 0, 1, 4, 5, 4, 5, 8, 0, 5, 5, 8, 13, 4, 5, 20, 13, 18, 20, 20};

// The particles that may stand before an ono row inside a hiragana run.
constexpr std::u32string_view kParticles = U"がをにはもでとへやのて";

// The kana that start a form of する.
constexpr std::u32string_view kSuruKana = U"しすさせ";

// Cue words; kana in katakana.
constexpr std::u32string_view kEatingCues[] = {U"食", U"喰", U"カジ", U"齧", U"噛", U"音", U"漬", U"センベイ", U"煎餅"};
constexpr std::u32string_view kScratchingCues[] = {U"頭", U"掻", U"搔", U"痒", U"カユ", U"首", U"背中", U"頬"};
constexpr std::u32string_view kRefusals[] = {U"ヤメ", U"止メ", U"ダメ", U"駄目", U"ラメ", U"イヤ",
                                             U"嫌",   U"離",   U"放",   U"触",   U"ユルシ", U"許シ"};
constexpr std::u32string_view kDeclines[] = {U"無理", U"違", U"遠慮", U"結構", U"トンデモ", U"マサカ", U"ソンナコト", U"別ニ"};
constexpr std::u32string_view kProgressCues[] = {U"中", U"テオリ", U"テイマ"};
constexpr std::u32string_view kConditionals[] = {U"ナルト", U"ナッタラ", U"ナレバ", U"スルト",
                                                 U"シタラ", U"スレバ",   U"テモ",   U"デモ"};

// The characters that may stand between いやぁ and the words that decide its reading.
constexpr std::u32string_view kSoundSeparators = U"、，…‥・ 　";
// The characters before a comma that PoliteAt reads for an honoured person called (陛下, お疲れさま).
constexpr size_t kLongestCall = 8;

template <size_t N>
bool ContainsAny(std::u32string_view s, const std::u32string_view (&subs)[N]) {
    for (const auto sub : subs) {
        if (s.find(sub) != std::u32string_view::npos) return true;
    }
    return false;
}

// The first mora, in katakana, of the reading of the word in kanji at rs[i:], from the longest
// head of sound.stutter-head that starts there (待って マ, 俺は オ, 無理 ム), or of
// sound.stutter-head-pause after an ellipsis or a dash (pause), or empty. A head of one kanji
// is that kanji before a character that is no kanji (俺は, 待って; not 待機).
std::u32string StutterHeadMora(std::u32string_view rs, size_t i, bool pause) {
    struct Head {
        std::u32string mora;
        std::u32string kanji;
        bool pause;  // of sound.stutter-head-pause
    };
    // The builtin classes do not change, so they are decoded once.
    static const std::vector<Head> heads = [] {
        std::vector<Head> out;
        auto add = [&](std::span<const std::string_view> members, bool p) {
            for (const std::string_view member : members) {
                const std::u32string m = DecodeText(member);
                size_t k = 0;
                while (k < m.size() && IsKatakanaRune(m[k])) k++;
                out.push_back({m.substr(0, k), m.substr(k), p});
            }
        };
        add(dict::ClassMembers(HDTRANS_CLASS("sound.stutter-head")), false);
        add(dict::ClassMembers(HDTRANS_CLASS("sound.stutter-head-pause")), true);
        return out;
    }();
    const Head* best = nullptr;
    for (const Head& h : heads) {
        if ((h.pause && !pause) || (best != nullptr && h.kanji.size() <= best->kanji.size())) continue;
        if (rs.substr(i, h.kanji.size()) != h.kanji) continue;
        if (h.kanji.size() == 1 && i + 1 < rs.size() && IsKanjiRune(rs[i + 1])) continue;
        best = &h;
    }
    return best != nullptr ? best->mora : std::u32string();
}

// Whether a question mark stands at q of rs or after an ellipsis there (できた？, できた……？).
bool AskedAt(std::u32string_view rs, size_t q) {
    while (q < rs.size() && In(rs[q], U"…‥")) q++;
    return q < rs.size() && In(rs[q], U"？?");
}

// Whether a question mark of mark.question stands at q of rs, after marks of mark.pause, then of
// mark.exclaim, or none (はっ？, はっ！？, はっ……！？; not はっ！ or はっ……).
bool AskedRightAfter(std::u32string_view rs, size_t q) {
    while (q < rs.size() && dict::InClassRune(HDTRANS_CLASS("mark.pause"), rs[q])) q++;
    while (q < rs.size() && dict::InClassRune(HDTRANS_CLASS("mark.exclaim"), rs[q])) q++;
    return q < rs.size() && dict::InClassRune(HDTRANS_CLASS("mark.question"), rs[q]);
}

// Whether rs[q] may stand between two sounds of one run (SoundRow::again): a mark of kSoundSeparators,
// mark.comma or mark.pause, ･, a dot, or a 。 next to another (はっ・・・はっ, はっ...はっ, はっ。。はっ).
bool RunMarkAt(std::u32string_view rs, size_t q) {
    const char32_t r = rs[q];
    if (r == U'。') return (q > 0 && rs[q - 1] == r) || (q + 1 < rs.size() && rs[q + 1] == r);
    return text::IsSpace(r) || In(r, kSoundSeparators) || In(r, U"･.．") || dict::InClassRune(HDTRANS_CLASS("mark.comma"), r) ||
           dict::InClassRune(HDTRANS_CLASS("mark.pause"), r);
}

// The most sounds SaidAgain reads before or after a sound for another copy of its row.
constexpr int kRunReach = 64;

// korean asked as a casual question when it states a past event in the plain form (다 됐다
// 다 됐어, 해냈다 해냈어); other Korean unchanged.
std::string AskedPast(std::string korean) {
    constexpr std::string_view kPlainEnd = "다";
    if (!korean.ends_with(kPlainEnd)) return korean;
    const std::u32string k = DecodeText(std::string_view(korean).substr(0, korean.size() - kPlainEnd.size()));
    if (k.empty() || text::Final(k.back()) != text::kFinalSsangSiot) return korean;
    korean.replace(korean.size() - kPlainEnd.size(), std::string_view::npos, "어");
    return korean;
}

// A kanji numeral or an ASCII or full-width digit.
bool NumeralRune(char32_t r) {
    return In(r, U"〇一二三四五六七八九十百千万億") || (r >= U'0' && r <= U'9') || (r >= U'０' && r <= U'９');
}

// Words that start like a stutter but say something of their own (あ、あれ、何;
// は、はい、仰る).
constexpr std::u32string_view kStandalonePieces[] = {U"コレ", U"ソレ", U"アレ", U"ドレ", U"コノ", U"ソノ", U"アノ",
                                                     U"ドノ", U"ココ", U"ソコ", U"ドコ", U"コウ", U"ソウ", U"アア",
                                                     U"ドウ", U"ナニ", U"ナン", U"アナタ", U"アノネ", U"ソンナ", U"コンナ",
                                                     U"アンナ", U"ドンナ", U"ハイ", U"イエ", U"イヤ", U"ウン", U"エエ",
                                                     U"ネエ", U"マア", U"サア", U"ヨシ", U"ホラ"};

// The kana whose syllable with ッ stands alone before a kanji (あっ提督, えっ本当,
// ぶっ殺す); for other kana the syllable and ッ directly before a kanji are a stutter
// (ちっ違う, しっ司令官), written as if a comma followed.
constexpr std::u32string_view kSoundsBeforeKanji = U"アウエオクケゲグサナネハヒフブヘホマムヤヨワン";

// A character that a hiragana run after it may continue as okurigana, a particle or an
// ending.
bool InWord(char32_t r) { return IsKanjiRune(r) || IsKatakanaRune(r) || text::IsLetter(r) || text::IsDigit(r); }

// Whether rs[i:] starts a run of two or more . or ．, which pauses as an ellipsis does (え..映画).
bool DotRun(std::u32string_view rs, size_t i) {
    return i + 1 < rs.size() && (rs[i] == U'.' || rs[i] == U'．') && rs[i + 1] == rs[i];
}

// The end of the katakana run at p, with a ～ between katakana in it (ザ～ラ).
size_t KatakanaEnd(std::u32string_view rs, size_t p) {
    while (p < rs.size() && (IsKatakanaRune(rs[p]) || (rs[p] == U'～' && p + 1 < rs.size() && IsKatakanaRune(rs[p + 1])))) p++;
    return p;
}

// One piece of a stutter and the separator after it. A piece of one syllable repeats
// the first syllable of the word (さ、 in さ、最低); a longer one is kana characters of a
// word of word characters (ごめ、 of ごめんなさい: 2 of 6) and repeats that share of it.
struct StutterPiece {
    std::u32string_view separator;
    size_t kana = 1;
    size_t word = 0;
};

// A sound found in the text: the characters [start, end) are written as korean.
struct SoundMatch {
    size_t start = 0, end = 0, keyLen = 0;
    std::u32string_view key;  // in katakana
    std::string korean;
    std::string_view root;
    bool intj = false, lead = false, open = false;
    bool spaceAfter = false;  // a word that starts inside the match took its end
    bool phrase = false;      // an interjection of phrases.tsv, a word rather than a sound
    bool drawn = false;       // the text ends in a kana that draws out the vowel before it (ひぃ, ふぁー)
    bool cry = false;         // a predicate said as a cry (SoundRow::cry)
    // The Korean drawn out vowel by vowel, for a cry drawn out by two vowel kana, which only a
    // copy of it right before draws out so (イっちゃう、イっちゃうぅぅっ 가버려, 가버려어엇).
    std::string redrawn;
    std::string alone;  // SoundRow::alone
    bool adj = false;   // SoundRow::adj
    bool state = false; // SoundRow::state
    std::string ni;     // SoundRow::ni
    const SoundRow* row = nullptr;
    std::string again;   // SoundRow::again drawn out as korean is
    std::string quoted;  // SoundRow::quoted drawn out as korean is
};

// Whether the ono sound m is said once as written: its key alone, or a state row with the one
// ッ of stress that MatchSound lets it take (ガリッガリ; LEX-5905).
bool AsWritten(const SoundMatch& m, std::u32string_view f) {
    const size_t n = m.end - m.start;
    if (n == m.keyLen) return true;
    const std::u32string_view said = f.substr(m.start, n);
    return m.state && n == m.keyLen + 1 &&
           std::count(said.begin(), said.end(), U'ッ') == std::count(m.key.begin(), m.key.end(), U'ッ') + 1;
}

// Whether the ono sound m, the last of its chain, writes the root of a Korean 하다 adjective
// (ko-root.mimetic-adjective: ふんわり 폭신) as an adverb, with or without its と: a と that ends it is
// its key's or one it took, not the last kana of a doubled key (べとべと).
bool MimeticAdjectiveAdverb(const SoundMatch& m, char32_t last) {
    if (m.intj || !dict::InClass(HDTRANS_CLASS("ko-root.mimetic-adjective"), m.korean)) return false;
    const std::u32string_view k = m.key;
    return last != U'と' || !(k.ends_with(U'ト') && k.size() % 2 == 0 && k.substr(0, k.size() / 2) == k.substr(k.size() / 2));
}

// Whether key is one unit said twice, a final ト included (ヘトヘト).
bool UnitKey(std::u32string_view k) {
    return k.size() >= 2 && k.size() % 2 == 0 && k.substr(0, k.size() / 2) == k.substr(k.size() / 2);
}

// Whether the key of the ono sound m, without a final ト, is one unit said twice (ポンポン, ヌルヌル).
bool DoubledKey(const SoundMatch& m) {
    std::u32string_view k = m.key;
    if (k.ends_with(U'ト')) k.remove_suffix(1);
    return k.size() >= 2 && k.size() % 2 == 0 && k.substr(0, k.size() / 2) == k.substr(k.size() / 2);
}

// Whether the Korean s ends in an open syllable without an initial consonant that draws
// out the vowel before it (히이, 아우; not 아앗).
bool EndsDrawn(std::string_view s) {
    const std::u32string k = DecodeText(s);
    return k.size() > 1 && k.back() >= 0xAC00 && k.back() <= 0xD7A3 && (k.back() - 0xAC00) / 588 == 11 &&
           (k.back() - 0xAC00) % 28 == 0;
}

// The text of the sound without the small kana, ー and ～ that draw it out or clip it (ヤダ of
// ヤダァッ; keys are in katakana).
std::u32string_view CryStem(const SoundMatch& m) {
    std::u32string_view k = m.key;
    while (!k.empty() && In(k.back(), U"ッァィゥェォー～")) k.remove_suffix(1);
    return k;
}

// Whether b says the cry a again with the same Korean, as it is, drawn out or clipped (やだ+やだぁ,
// やだ+やだっ, やだっ+やだっ; not いやっ+やだっ).
bool CryCopies(const SoundMatch& a, const SoundMatch& b) {
    // The Korean of one may draw out the other's (가버려, 가버려어어엇).
    const std::string_view x = WithoutLengthening(a.korean), y = WithoutLengthening(b.korean);
    return a.cry && b.cry && (x.starts_with(y) || y.starts_with(x)) && CryStem(a) == CryStem(b);
}

// Whether the text of the sound ends in a clipping っ or ッ of mark.clip (やだっ).
bool ClippedSound(const SoundMatch& m) {
    return !m.key.empty() && dict::InClass(HDTRANS_CLASS("mark.clip"), EncodeText(m.key.substr(m.key.size() - 1)));
}

// Whether two sounds in a row are written apart: both have two or more syllables, b does
// not continue a by starting with its last kana (うふふ+ふっ), and a is not a cry that ends
// drawing out its vowel before another cry (ひぃ+やあっ 히이야앗, ふぁー+ふぁー 후아아후아아).
// Whether s is one Hangul syllable written one or more times (네, 네네).
bool OneSyllableRepeated(std::string_view s) {
    const text::Rune r = text::DecodeRune(s);
    if (s.empty() || r.cp < text::kBase || r.cp > text::kLast) return false;
    for (std::size_t at = 0; at < s.size(); at += r.size) {
        if (s.substr(at, r.size) != s.substr(0, r.size)) return false;
    }
    return true;
}

// The syllables of a sound: those of its Korean, but one for a key of one kana and a small ャ, ュ or
// ョ, however many its Korean has (ひゃ 히야).
size_t Syllables(const SoundMatch& m) {
    const std::u32string_view k = m.key;
    if (k.size() >= 2 && k.size() <= 3 && In(k[1], U"ャュョ") && (k.size() == 2 || k[2] == U'ッ')) return 1;
    return text::RuneCount(m.korean);
}

bool Separate(const SoundMatch& a, const SoundMatch& b) {
    if (a.intj && !a.lead && !a.phrase && b.intj && !b.lead && !b.phrase && a.drawn && EndsDrawn(a.korean)) {
        return false;
    }
    // A word of two kana or more read as one syllable, said again right after itself, is
    // written as one word (はいはい|はいはい 네네네네; not a drawn-out あ).
    if (a.end == b.start && a.key == b.key && a.key.size() >= 2 && a.korean == b.korean && OneSyllableRepeated(a.korean)) {
        return false;
    }
    return Syllables(a) > 1 && Syllables(b) > 1 && (a.key == b.key || b.key.empty() || b.key[0] != a.key.back());
}

bool IsAsciiLetter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool IsAsciiDigit(char c) { return c >= '0' && c <= '9'; }
bool IsAsciiAlnum(char c) { return IsAsciiLetter(c) || IsAsciiDigit(c); }
bool IsHexDigit(char c) { return IsAsciiDigit(c) || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'); }

bool EqualFoldAscii(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) {
        char x = a[i], y = b[i];
        if (x >= 'a' && x <= 'z') x = static_cast<char>(x - 'a' + 'A');
        if (y >= 'a' && y <= 'z') y = static_cast<char>(y - 'a' + 'A');
        if (x != y) return false;
    }
    return true;
}

// A markup tag <...> of up to 1024 characters other than <BR> and <LI>.
size_t TagLength(std::string_view s) {
    if (s.size() < 2 || s[0] != '<' || !(IsAsciiLetter(s[1]) || s[1] == '!' || s[1] == '/' || s[1] == '?')) return 0;
    const size_t end = s.find_first_of("<>", 1);
    if (end == std::string_view::npos || s[end] != '>') return 0;
    const std::string_view tag = s.substr(0, end + 1);
    if (text::RuneCount(tag) > 1024 || EqualFoldAscii(tag, "<BR>") || EqualFoldAscii(tag, "<LI>")) return 0;
    return tag.size();
}

// A BBCode tag [b], [/b], [color=red] of up to 128 characters.
size_t BbCodeLength(std::string_view s) {
    size_t i = 0;
    if (i >= s.size() || s[i] != '[') return 0;
    i++;
    if (i < s.size() && s[i] == '/') i++;
    if (i >= s.size() || !IsAsciiLetter(s[i])) return 0;
    while (i < s.size() && (IsAsciiAlnum(s[i]) || s[i] == '_')) i++;
    if (i < s.size() && s[i] == '=') {
        const size_t close = s.find_first_of("]\n", i);
        if (close != std::string_view::npos && s[close] == ']') i = close;
    }
    if (i >= s.size() || s[i] != ']') return 0;
    const std::string_view tag = s.substr(0, i + 1);
    return text::RuneCount(tag) > 128 ? 0 : tag.size();
}

// An entity &name; (a letter and 1..31 letters or digits), &#123; (1..7 digits) or
// &#x1F; (1..6 hex digits).
size_t EntityLength(std::string_view s) {
    if (s.size() < 3 || s[0] != '&') return 0;
    const auto run = [&](size_t from, size_t max, bool (*in)(char)) {
        size_t n = from;
        while (n < s.size() && n - from < max && in(s[n])) n++;
        return n;
    };
    const auto closed = [&](size_t from, size_t to, size_t min) {
        return to - from >= min && to < s.size() && s[to] == ';' ? to + 1 : 0;
    };
    if (IsAsciiLetter(s[1])) return closed(2, run(2, 31, IsAsciiAlnum), 1);
    if (s[1] != '#') return 0;
    if (const size_t n = closed(2, run(2, 7, IsAsciiDigit), 1); n > 0) return n;
    if (s[2] == 'x') return closed(3, run(3, 6, IsHexDigit), 1);
    return 0;
}

size_t MarkerLength(std::string_view s, std::span<const std::string> markers) {
    size_t n = 0;
    for (const std::string& m : markers) {
        if (m.size() > n && s.starts_with(m)) n = m.size();
    }
    return n;
}

// The length of the opaque span at the start of s: a tag, BBCode tag, entity, style code
// or marker.
size_t OpaqueLength(std::string_view s, char before, std::span<const std::string> markers) {
    if (const size_t n = TagLength(s); n > 0) return n;
    if (const size_t n = BbCodeLength(s); n > 0) return n;
    if (const size_t n = EntityLength(s); n > 0) return n;
    if (const size_t n = StyleCodeLength(s, before); n > 0) return n;
    return MarkerLength(s, markers);
}

// Characters of one AB unit of a mimetic key.
constexpr size_t kAbabUnit = 2;

// An ono row whose key is ABAB (four kana, A other than B) with a Korean of two
// equal blocks (うずうず 근질근질).
bool AbabKey(const SoundRow& row) {
    if (row.intj || row.lead || row.phrase || row.key.size() != 2 * kAbabUnit) return false;
    const std::u32string_view key = row.key;
    if (key[0] != key[2] || key[1] != key[3] || key[0] == key[1]) return false;
    const std::u32string ko = DecodeText(row.korean);
    return ko.size() >= 2 && ko.size() % 2 == 0 && ko.substr(0, ko.size() / 2) == ko.substr(ko.size() / 2);
}

// The length in characters of the run of three or more AB units at f[p:], 0 for a
// shorter one. Each unit is written as one half of the row's Korean (うずうずうず
// 근질근질근질).
size_t AbabRun(const SoundRow& row, std::u32string_view f, size_t p) {
    const std::u32string_view unit = std::u32string_view(row.key).substr(0, kAbabUnit);
    size_t n = 0;
    while (p + n + unit.size() <= f.size() && f.substr(p + n, unit.size()) == unit) n += unit.size();
    return n >= 3 * unit.size() ? n : 0;
}

// Scans one text for sounds and stutters.
class SoundText {
public:
    SoundText(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap)
        : text_(text), ctx_(ctx), snap_(snap), rs_(DecodeText(text)), f_(ToKatakana(rs_)) {
        offsets_.reserve(rs_.size() + 1);
        size_t off = 0;
        for (const char32_t r : rs_) {
            offsets_.push_back(off);
            off += r >= kInvalidByte ? 1 : text::DecodeRune(text.substr(off)).size;
        }
        offsets_.push_back(off);
        nextDrawl_.assign(rs_.size() + 1, rs_.size());
        for (size_t k = rs_.size(); k-- > 0;) nextDrawl_[k] = In(rs_[k], U"ー～") ? k : nextDrawl_[k + 1];
    }

    std::string Write();
    std::string WriteCries();
    // The spans [from, to) in characters that the last Write read as sound lexicon keys.
    const std::vector<std::pair<size_t, size_t>>& Spans() const { return spans_; }
    const std::vector<std::pair<size_t, size_t>>& KeySpans() const { return keySpans_; }

private:
    std::string_view Bytes(size_t from, size_t to) const {
        return text_.substr(offsets_[from], offsets_[to] - offsets_[from]);
    }
    bool UtteranceStart(size_t p) const;
    bool AfterCaptionMark(size_t p) const;
    bool AfterInterjection(size_t p) const;
    bool PauseAt(size_t p) const;
    size_t LaughterEnd(size_t p) const;
    // With ending, the end rows go there instead of into user.
    void LongestKeys(size_t p, size_t& base, size_t& user, size_t& name, bool skipEnds = false,
                     size_t* ending = nullptr) const;
    bool LongerWordAt(size_t p, size_t n) const;
    bool DrawnInWord(size_t p, size_t end) const;
    // The first ー or ～ at or after each character; and the run start (0 for none) and sound end
    // DrawnInWord read last, and whether that run draws out a word.
    std::vector<size_t> nextDrawl_;
    mutable size_t drawnFrom_ = 0, drawnEnd_ = 0;
    mutable bool drawn_ = false;
    bool WordAt(size_t p, size_t n) const;
    bool WordAfterCry(size_t p, size_t n) const;
    bool CryBeforeWord(const SoundMatch& m) const;
    bool DrawnBeforeWord(size_t start, size_t end) const;
    bool NounAt(size_t p, size_t n, bool common) const;
    bool MatchAt(size_t p, SoundMatch& best, bool inChain = false, bool afterParticle = false) const;
    std::string Reading(const SoundRow& s, size_t p, size_t end) const;
    bool PoliteAt(size_t p) const;
    // The quote PoliteAt read last, [politeFrom_, politeTo_], and whether it speaks politely.
    std::vector<std::pair<size_t, size_t>> spans_;
    std::vector<std::pair<size_t, size_t>> keySpans_;  // each key of the spans
    // Each sound written so far, in order, with its row (nullptr for a voice of no row: LoneVoice,
    // LoneCatch, Burst), for SaidAgain.
    struct RunSound {
        size_t start, end;
        const SoundRow* row;
    };
    std::vector<RunSound> said_;
    mutable size_t politeFrom_ = 1, politeTo_ = 0;
    mutable bool politeQuote_ = false;
    bool PresentTime(size_t end) const;
    bool Scoff(size_t p, size_t end) const;
    std::u32string_view Clause(size_t i) const;
    std::u32string_view Line(size_t p) const;
    bool AfterClause(size_t p, size_t end) const;
    size_t NextWord(size_t i) const;
    std::string IyaReading(size_t p, size_t end) const;
    bool SaysIn(size_t i) const;
    bool NameEndsAt(size_t i) const;
    bool CallAfter(size_t q) const;
    bool PhraseAfter(size_t q, std::u32string_view key) const;
    bool GreetedAt(size_t p, size_t end) const;
    bool Stopped(const SoundMatch& m) const;
    bool VerbStemAt(size_t p, size_t n) const;
    bool MimeticAfterWord(const SoundMatch& m) const;
    bool StateAfterWord(const SoundMatch& m) const;
    bool PredicateStartsAt(size_t start, size_t p) const;
    bool WordStartsSound(size_t p, const SoundMatch& last, size_t end) const;
    bool StemAt(size_t p, size_t n) const;
    bool GodanRuStemAt(size_t p, size_t n) const;
    bool EndsInsideKatakana(size_t p, size_t end) const;
    std::vector<SoundMatch> Sounds(size_t p, bool afterParticle, bool afterWord = false) const;
    // The length of a final particle at character i (よ, ね, な, わ, ぞ, ぜ, さ) drawn out or not,
    // when no kana follow it; 0 otherwise.
    size_t FinalParticleAt(size_t i) const;
    bool CryCopyBefore(const SoundMatch& before, const SoundMatch& m) const;
    bool CryCopyAfter(const SoundMatch& m, SoundMatch& next) const;
    bool ClippedCryCopy(const SoundMatch& m, bool copyBefore) const;
    bool SaidAgain(const std::vector<SoundMatch>& chain, size_t k) const;
    size_t VoiceEnd(size_t p) const;
    bool QuotedSound(const std::vector<SoundMatch>& chain) const;
    bool Manner(const SoundMatch& m, size_t i) const;
    bool Adnominal(const SoundMatch& m, size_t i) const;
    bool StateWord(const SoundMatch& m) const;
    bool StatePredicate(const SoundMatch& m) const;
    std::string StateKey(const SoundMatch& m) const;
    size_t StateManner(const SoundMatch& m, size_t i) const;
    bool StartsAdjective(size_t i) const;
    bool StartsConjugatedVerb(size_t i, bool te = false) const;
    size_t QuotingAt(size_t i) const;
    size_t Quoting(size_t i) const;
    bool Spaced(size_t i) const;
    bool StartsVerb(size_t i) const;
    size_t WordLen(size_t p) const;
    size_t RunningWordLen(size_t p) const;
    bool GoesOnAt(size_t e) const;
    size_t Adverbial(size_t i) const;
    bool StartsLongerWord(size_t i) const;
    enum class TteNamed { None, Called, Quoted, Noun };
    TteNamed NamedAfterTte(size_t i) const;
    size_t PausedTo(size_t i) const;
    size_t QuotedBy(const SoundMatch& m, size_t p, bool* say = nullptr) const;
    size_t EchoedBy(const SoundMatch& m, size_t p) const;
    bool NameSoundsLike(size_t p, std::u32string_view mora) const;
    bool EchoLength(const SoundMatch& m, size_t i) const;
    size_t Stutter(size_t p, std::vector<StutterPiece>& pieces) const;
    size_t Burst(size_t p) const;
    size_t Cry(size_t p, std::string& korean) const;
    bool ReadsAsWords(std::u32string_view kana) const;
    size_t MimeticTo(size_t p, size_t end, bool& hiragana) const;
    bool KanaWord(size_t p) const;
    size_t HiraganaMimeticTo(size_t p) const;
    std::string ExclaimedSound(size_t p, size_t end) const;
    size_t LoneCatch(size_t p) const;
    std::string_view LoneVoice(size_t p) const;

    std::string_view text_;
    const LineContext& ctx_;
    const dict::Snapshot& snap_;
    std::u32string rs_;
    std::u32string f_;  // rs_ in katakana
    std::vector<size_t> offsets_;  // byte offset of each character, and the end
    // The keys LongestKeys found at each character, read once: the look-up depends on the character alone. The
    // name-layer and plain keys are kept apart for end rows and the others, as the callers count end rows apart.
    struct KeyLengths {
        bool known = false;
        size_t base = 0, user = 0, userEnd = 0, name = 0, nameEnd = 0;
    };
    mutable std::vector<KeyLengths> keyLengths_;
    size_t stutterEnd_ = static_cast<size_t>(-1);  // the character after the last stutter
    size_t intjEnd_ = static_cast<size_t>(-1);     // the end of the last interjection that opened an utterance
};

// Whether character p starts an utterance: the start of the text or of a line, after an
// opening bracket, a sentence end, a space or a stutter (お、おい), or after the comma of an
// interjection or laugh of two or more characters that opened one (おほほ、で、ですわよね), not a
// set phrase (ふぁいと、おー！).
bool SoundText::UtteranceStart(size_t p) const {
    if (p == 0 || p == stutterEnd_) return true;
    if (AfterInterjection(p)) return true;
    return In(rs_[p - 1], U"\n「『（(。！？!?♪♡♥❤ 　―");
}

// Whether speech opens at character p after a mark of a caption: an opening mark (≫おーっと), two ＞ (＞＞おーっと), or a label in
// brackets that opens its line ((父)おーっと; not 彼氏（仮）っていうか, whose bracket belongs to the word before it).
bool SoundText::AfterCaptionMark(size_t p) const {
    if (p == 0) return false;
    const std::u32string_view rs = rs_;
    if (In(rs[p - 1], U"《≫〈⚟")) return true;
    if (In(rs[p - 1], U"＞>")) return p >= 2 && In(rs[p - 2], U"＞>");
    if (!In(rs[p - 1], U")）")) return false;
    const size_t line = rs.rfind(U'\n', p - 1);
    const size_t first = rs.find_first_not_of(U" 　", line == std::u32string_view::npos ? 0 : line + 1);
    return In(rs[first], U"(（") && rs.find_first_of(U")）", first) == p - 1;
}

size_t SoundText::FinalParticleAt(size_t i) const {
    const std::u32string_view rs = rs_;
    if (i >= rs.size() || !In(rs[i], U"よねなわぞぜさ")) return 0;
    size_t j = i + 1;
    while (j < rs.size() && In(rs[j], U"ーっ～〜ぇぉ")) j++;
    // Then a mark, a space or the end, not a word (やったよ高いところに: the や of やった is no cry).
    return j >= rs.size() || !(IsKana(rs[j]) || IsKanjiRune(rs[j]) || text::IsLetter(rs[j]) || text::IsDigit(rs[j])) ? j - i : 0;
}

bool SoundText::AfterInterjection(size_t p) const { return p > 0 && p == intjEnd_ + 1 && In(rs_[p - 1], U"、，,"); }

// The end of a run of mark.laughter letters at character p that no Latin letter or digit follows
// (ｗｗ, not www.example), or p.
size_t SoundText::LaughterEnd(size_t p) const {
    size_t e = p;
    while (e < rs_.size() && dict::InClassRune(HDTRANS_CLASS("mark.laughter"), rs_[e])) e++;
    const bool latin = e < rs_.size() && (rs_[e] < 0x2000 || (rs_[e] >= 0xFF01 && rs_[e] <= 0xFF5E)) &&
                       (text::IsLetter(rs_[e]) || text::IsDigit(rs_[e]));
    return latin ? p : e;
}

// Whether there is a pause at character p: the end of the text or a comma, sentence end,
// closing bracket or drawn end mark (not an ellipsis: ちょっと…痛い).
bool SoundText::PauseAt(size_t p) const {
    return p >= rs_.size() || In(rs_[p], U"、，,！？!?。」』）)\n") || output::IsDrawnEndMark(rs_[p]);
}

// The length in characters of the longest base key, plain-dictionary key and name-layer
// key that start at character p; kana spellings do not count, nor with skipEnds the
// endings of end rows.
void SoundText::LongestKeys(size_t p, size_t& base, size_t& user, size_t& name, bool skipEnds, size_t* ending) const {
    if (keyLengths_.empty()) keyLengths_.resize(rs_.size() + 1);
    KeyLengths& k = keyLengths_[p];
    if (!k.known) {
        k.known = true;
        const size_t end = std::min(rs_.size(), p + 24);
        const dict::Candidates rd = snap_.GetWordInfo(Bytes(p, end), dict::LookupMode::General, ctx_.lookup);
        for (const dict::Candidate& c : rd.list) {
            if (c.user != nullptr && c.user->kana) continue;
            const size_t n = text::RuneCount(c.source);
            if (c.user == nullptr) {
                k.base = std::max(k.base, n);
            } else if (c.user->nameLayer) {
                (c.user->end ? k.nameEnd : k.name) = std::max(c.user->end ? k.nameEnd : k.name, n);
            } else {
                (c.user->end ? k.userEnd : k.user) = std::max(c.user->end ? k.userEnd : k.user, n);
            }
        }
    }
    base = k.base;
    if (ending != nullptr) {
        // the end rows go to ending, whatever their layer
        *ending = std::max(k.userEnd, k.nameEnd);
        user = k.user;
        name = k.name;
    } else if (skipEnds) {
        user = k.user;
        name = k.name;
    } else {
        user = std::max(k.user, k.userEnd);
        name = std::max(k.name, k.nameEnd);
    }
}

// Whether a dictionary word of n or more characters, and two at least, starts at character p: no
// kana spelling, name, particle, ending or suffix that joins the word before it (すいません; not ても,
// nor the ちゃん of はっちゃん).
bool SoundText::WordAfterCry(size_t p, size_t n) const {
    const size_t end = std::min(rs_.size(), p + 24);
    bool word = false;
    for (const dict::Candidate& c : snap_.GetWordInfo(Bytes(p, end), dict::LookupMode::General, ctx_.lookup).list) {
        if (c.codes == nullptr || (c.user != nullptr && (c.user->kana || c.user->nameLayer || c.user->end))) continue;
        if (text::RuneCount(c.source) < std::max<size_t>(n, 2)) continue;
        if (c.codes->part.TagIn("PSTU") || c.codes->gram.HasCode("Tu")) return false;
        word = true;
    }
    return word;
}

// Whether a dictionary word other than a kana spelling or a name is exactly the n
// characters at p.
bool SoundText::WordAt(size_t p, size_t n) const {
    const dict::Candidates rd = snap_.GetWordInfo(Bytes(p, p + n), dict::LookupMode::General, ctx_.lookup);
    for (const dict::Candidate& c : rd.list) {
        if (c.user != nullptr && (c.user->kana || c.user->nameLayer)) continue;
        if (text::RuneCount(c.source) == n) return true;
    }
    return false;
}

// Whether the n characters at p are the stem of a godan verb in る of the dictionary
// (パク of パクる, チク of チクる), whose て or past form the っ before て or た makes.
bool SoundText::GodanRuStemAt(size_t p, size_t n) const {
    std::u32string hira(rs_.substr(p, n));
    for (char32_t& c : hira) {
        if (c >= U'ァ' && c <= U'ヶ') c -= 0x60;
    }
    const std::string hiraText = EncodeText(hira);
    for (const std::string_view key : {Bytes(p, p + n), std::string_view(hiraText)}) {
        const dict::Candidates rd = snap_.GetWordInfo(key, dict::LookupMode::General, ctx_.lookup);
        for (const dict::Candidate& c : rd.list) {
            if (text::RuneCount(c.source) != n || c.codes == nullptr || (c.user != nullptr && c.user->nameLayer)) continue;
            const std::string_view pc = c.codes->partText;
            if (pc.size() == 4 && pc[0] == 'M' && pc[1] == '4' && pc[3] == '8') return true;
        }
    }
    return false;
}

// Whether the n characters at p are in the dictionary only as the stem of a verb or
// adjective, which its ending goes on from (しつこ of しつこく; not ただ, also an adverb).
bool SoundText::StemAt(size_t p, size_t n) const {
    const dict::Candidates rd = snap_.GetWordInfo(Bytes(p, p + n), dict::LookupMode::General, ctx_.lookup);
    bool stem = false;
    for (const dict::Candidate& c : rd.list) {
        if (text::RuneCount(c.source) != n || c.codes == nullptr) continue;
        if (c.codes->part.ClassDigit() != '4' && c.codes->part.ClassDigit() != '7') return false;
        stem = true;
    }
    return stem;
}

// Whether a dictionary word longer than n characters, and longer than any sound read
// there, starts at character p (うずら, not がくっ or ざっと).
bool SoundText::LongerWordAt(size_t p, size_t n) const {
    std::string units;
    for (const SoundRow& s : SoundRows(f_[p], ctx_.extraBuiltin)) {
        size_t end = 0;
        if (MatchSound(s, f_, p, end, units)) n = std::max(n, end - p);
    }
    size_t base = 0, user = 0, name = 0;
    LongestKeys(p, base, user, name);
    return base > n || user > n;
}

// Whether the sound at [p, end), in hiragana, draws out a kana of a word with its first run
// of ー or ～ (internal::DrawnInWord, with the sound and its adverbial と holding the run: べーつに
// べつに, ざーんねん ざんねん; not へーそうなんだ, えーっと or どーんと).
bool SoundText::DrawnInWord(size_t p, size_t end) const {
    if (!IsHiraganaRune(rs_[p])) return false;
    const size_t i = nextDrawl_[p + 1];
    if (i >= end) return false;
    const size_t soundEnd = end + Adverbial(end);  // どーんと: as far as どんと
    if (i != drawnFrom_ || soundEnd != drawnEnd_) {
        size_t j = i;
        while (j < rs_.size() && In(rs_[j], U"ー～")) j++;
        drawnFrom_ = i;
        drawnEnd_ = soundEnd;
        drawn_ = internal::DrawnInWord(rs_, i, j, soundEnd, ctx_, snap_);
    }
    return drawn_;
}

// The sound at character p: the longest key, then the longest match. A dictionary word
// that is longer, or a plain-dictionary entry that is at least as long as the key,
// rules it out; a name-layer sense does not (ドーン, ガチャ).
bool SoundText::MatchAt(size_t p, SoundMatch& best, bool inChain, bool afterParticle) const {
    const SoundRow* chosen = nullptr;
    std::string units;
    const std::u32string_view f = f_;
    const bool ababText = p + 3 * kAbabUnit <= f.size() && f[p] != f[p + 1] &&
                          f.substr(p, kAbabUnit) == f.substr(p + kAbabUnit, kAbabUnit) &&
                          f.substr(p, kAbabUnit) == f.substr(p + 2 * kAbabUnit, kAbabUnit);
    bool skipped = false;  // a shorter key was passed over; only a run may follow
    // A small vowel that starts a word looks up the rows of its plain vowel (ぅあっ).
    const char32_t first = p == 0 || !text::IsLetter(f_[p - 1]) ? PlainVowel(f_[p]) : 0;
    for (const SoundRow& s : SoundRows(first != 0 ? first : f_[p], ctx_.extraBuiltin)) {
        const bool abab = s.abab;
        if (chosen != nullptr && s.key.size() < chosen->key.size() && !abab) {
            if (!ababText) break;
            skipped = true;  // a run of AB units may still outrun the key (はあはあはあはあ)
            continue;
        }
        size_t end = 0;
        bool ok = MatchSound(s, f_, p, end, units);
        // A small ャ, ュ or ョ right after a mimetic belongs to its last kana: the sound ends inside a word
        // (するりょうり: する + りょうり, not するり; spec LEX-5115).
        if (ok && !s.intj && end < f_.size() && In(f_[end], U"ャュョゃゅょ")) ok = false;
        // A sound in ッ before て or た of a godan verb in る that its kana spell is that verb's
        // form (パクって 훔쳐, チクってやる 고자질해 줄게; not パクッと). A one-kana stem is a cry (あったたた).
        if (ok && s.key.size() >= 3 && s.key.back() == U'ッ' && end == p + s.key.size() && end < f_.size() &&
            In(f_[end], U"テタ") && GodanRuStemAt(p, s.key.size() - 1)) {
            // た is the past; て goes on as the verb's only before an auxiliary or a negative (パクってない,
            // パクってる, パクってくる, チクってやる), not before する, なる or another verb (パクってした,
            // ブチってなってた, パクって食いつく), where the sound is said with its て.
            bool verb = f_[end] == U'タ';
            if (!verb) {
                const std::u32string_view next = std::u32string_view(f_).substr(end + 1);
                for (const std::u32string_view w : {U"ル", U"ナイ", U"ナカ", U"ナク", U"ネ", U"マス", U"クレ", U"クル", U"キタ", U"キテ", U"モラ", U"アゲ", U"イル", U"イタ",
                                                    U"イテ", U"イマ", U"シマ", U"チャ", U"ヤル", U"ヤッ", U"ヤラ", U"オク", U"オイ", U"ン", U"タ"}) {
                    verb = verb || next.starts_with(w);
                }
            }
            if (verb) ok = false;
        }
        if (ok && s.open) {
            end = p + s.key.size();  // not lengthened: ていうかあたし, つーかあの
            units.clear();
        }
        std::string runKorean;
        bool spaceAfter = false;
        if (ok && abab) {
            const size_t plainEnd = end;
            size_t n = AbabRun(s, f_, p);
            // The end of a run at character e with the ー, ～ and ッ that close it
            // (ドキドキドキドキッ, ドキドキドキドキーッ, ドキドキドキドキー).
            const auto closed = [&](size_t e) {
                size_t j = e;
                while (j < f_.size() && In(f_[j], U"～ー")) j++;
                while (j < f_.size() && f_[j] == U'ッ') j++;
                if (j == e || (j < f_.size() && IsKana(f_[j]) && !In(f_[j], U"トテ～ー"))) return e;
                while (j < f_.size() && In(f_[j], U"～ー")) j++;
                return j;
            };
            // A word that starts in the last unit and runs past it (うずら in
            // うずうずうずら) takes that unit: the run ends before it and the word is
            // written apart from the run.
            while (n >= 3 * kAbabUnit && LongerWordAt(p + n - kAbabUnit, closed(p + n) - (p + n - kAbabUnit))) {
                n -= kAbabUnit;
                spaceAfter = true;
            }
            if (n >= 2 * kAbabUnit) {
                end = spaceAfter ? p + n : closed(p + n);
                const std::string_view half = std::string_view(s.korean).substr(0, s.korean.size() / 2);
                for (size_t i = 0; i < n / kAbabUnit; i++) runKorean += half;
                const std::u32string_view tail = f.substr(p + n, end - (p + n));
                if (tail.find_first_of(U"ー～") != std::u32string_view::npos) runKorean += '~';
            }
            // A run that does not end by itself is not one (タッタッタッする: タッタッタ + っする).
            SoundMatch run;
            run.start = p;
            run.end = end;
            if (runKorean.empty() || !Stopped(run)) {
                end = plainEnd;
                runKorean.clear();
                spaceAfter = false;
            }
        }
        if (skipped && runKorean.empty()) continue;
        bool open = s.open;
        if (ok && s.lead) {
            size_t from = p;
            if (s.open) {
                while (from > 0 && In(rs_[from - 1], U"…‥")) from--;  // ……ってか
            }
            // No word starts with っ, so a key in っ (ったく, ってか) also starts a clause after a
            // comma (なんだよ、ったく…).
            bool start = UtteranceStart(from) || (s.open && AfterCaptionMark(from)) ||
                         (s.key.front() == U'ッ' && from > 0 && In(rs_[from - 1], U"、，,")),
                 pause = PauseAt(end) || (In(rs_[end - 1], U"？?") && p != stutterEnd_);  // a key that asks ends in its own pause (ね？)
            // After an interjection a ね agrees (まぁ、ね、), it calls no one; only a bare ね？ asks.
            if (s.key == U"ネ" && AfterInterjection(from) && (end != p + s.key.size() || !(end < rs_.size() && In(rs_[end], U"？?")))) {
                start = false;
            }
            // A lead that is a syllable of sound.stutter-alone and opens an utterance, not after a
            // space (そうだ ね……), stands alone before a dash or an ellipsis too (さ……行こう,
            // う……多分, ちょ……待って) and, unless it is a conjunction (で 그리고), before a space or
            // laughter (ちょ 待って, ちょｗｗ落ち着け). Not when the syllable is said again after the
            // marks (む…、むっ), nor before a space when it starts the reading of the kanji word after
            // it (む 無理, う 動き).
            const std::string key = EncodeText(s.key);
            const bool spaced = end < rs_.size() && text::IsSpace(rs_[end]);
            if (start && end == p + s.key.size() && end < rs_.size() && (p == 0 || !text::IsSpace(rs_[p - 1])) &&
                (dict::InClassRune(HDTRANS_CLASS("mark.pause"), rs_[end]) || DotRun(rs_, end) ||
                 ((spaced || LaughterEnd(end) > end) && !dict::InClass(HDTRANS_CLASS("sound.stutter-conjunction"), key))) &&
                dict::InClass(HDTRANS_CLASS("sound.stutter-alone"), key)) {
                size_t again = end;
                while (again < rs_.size()) {
                    if (const size_t step = StutterSeparator(rs_, again); step > 0) {
                        again += step;
                    } else if (text::IsSpace(rs_[again])) {
                        again++;
                    } else {
                        break;
                    }
                }
                again = LaughterEnd(again);
                pause = std::u32string_view(f_).substr(again, s.key.size()) != s.key &&
                        !(spaced && again < rs_.size() && IsKanjiRune(rs_[again]) && StutterHeadMora(rs_, again, false) == s.key);
            }
            // A lead asked on its own, or before a comma or ！, after an ellipsis that opens an utterance
            // is one too (！…そう？ 그래?, ………おい、 어이,); after words the ellipsis only pauses them
            // (したい…ね？).
            size_t asked = end, opened = from;
            while (asked < rs_.size() && In(rs_[asked], U"ッっー～")) asked++;
            while (opened > 0 && In(rs_[opened - 1], U"…‥")) opened--;
            if (!start && opened < from && UtteranceStart(opened) &&
                (In(rs_[end - 1], U"？?") || (asked < rs_.size() && In(rs_[asked], U"？?、，,！!")))) {
                start = true;
            }
            // A lead of sound.quoted-lead opens an utterance only right after an opening bracket, before more words
            // that do not go on with its quote: no member of sound.quote-goes-on after its pause and, for a row
            // that needs a pause, no word of saying, thinking or perceiving in the clause and no subject left
            // without its predicate (って、彼が) (「って、敵！？」 아니; not a line that starts with it, one
            // after an ellipsis, 「って？」, 「って、言ってるけど」, 「って、先生が言ってた」).
            if (start && dict::InClass(HDTRANS_CLASS("sound.quoted-lead"), key)) {
                size_t next = end;
                while (next < rs_.size() && (In(rs_[next], U"、，,！!？?…‥") || text::IsSpace(rs_[next]))) next++;
                if (from == 0 || !In(rs_[from - 1], U"「『（(") || next >= rs_.size() || In(rs_[next], U"」』）)\n") ||
                    dict::StartsWithMember(HDTRANS_CLASS("sound.quote-goes-on"), Bytes(next, rs_.size())) > 0 ||
                    (!s.open && (SaysIn(next) || Clause(next).ends_with(U"ガ")))) {
                    start = false;
                }
            }
            // A lead of sound.exasperated (もう, ああもう) opens no words spaced out (脚は もう…) and stands only where
            // nothing but marks follows it in its utterance (「もう……」, 「もう！」), which also makes the ellipsis its
            // pause, or where a member of sound.exasperated-end after a name or a title ends a phrase of its clause
            // (もう、先輩ったら 정말, 선배도 참; not もう、無理, もう、読んだってば, もう、子供じゃない).
            if (start && dict::InClass(HDTRANS_CLASS("sound.exasperated"), key) && p > 0 && text::IsSpace(rs_[p - 1])) start = false;
            if (start && dict::InClass(HDTRANS_CLASS("sound.exasperated"), key)) {
                size_t q = end;
                while (q < rs_.size() && (In(rs_[q], U"…‥！!？?っッー～、，,") || text::IsSpace(rs_[q]))) q++;
                const bool alone = q >= rs_.size() || In(rs_[q], U"」』）)\n");
                bool cue = false;
                const size_t clauseFrom = NextWord(end);
                const std::u32string_view clause = Clause(clauseFrom);
                for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("sound.exasperated-end"))) {
                    const std::u32string tail = DecodeText(m);
                    for (size_t at = clause.find(tail); at != std::u32string_view::npos && !cue; at = clause.find(tail, at + 1)) {
                        size_t after = at + tail.size();
                        while (after < clause.size() && In(clause[after], U"ーっッ～")) after++;
                        if (after < clause.size() && !In(clause[after], U"、，,…‥")) continue;
                        cue = NameEndsAt(clauseFrom + at);
                    }
                }
                if (alone) pause = true;
                if (!alone && !cue) start = false;
            }
            // A kana in brackets right after a kanji is its reading (々(う)), and one after a dash
            // after kana draws out that word (じゅ――う), not an utterance.
            if (from > 1 && In(rs_[from - 1], U"（(") && IsKanjiRune(rs_[from - 2])) start = false;
            if (s.key.size() == 1 && from > 0 && In(rs_[from - 1], U"―─—")) {
                size_t d = from;
                while (d > 0 && In(rs_[d - 1], U"―─—")) d--;
                if (d > 0 && IsKana(rs_[d - 1])) start = false;
            }
            // いえ that opens an utterance right before a word of three or more characters is the
            // answer 아뇨, read like an open row (いえなんでも 아뇨, 아무것도); 言え would take an
            // ending there (いえば, いえない).
            if (s.key == U"イエ" && start && !pause) {
                size_t base = 0, user = 0, name = 0;
                LongestKeys(end, base, user, name, true);
                open = std::max(base, user) >= 3;
            }
            if (s.key == U"ハ" || s.key == U"ヘ") {
                // A bare は or へ is the particle after a word, a dash or a space ((人形) は、,
                // 私――は――) and before a closing bracket (「は」); it is a lead only where it
                // opens a line or a quote, and there a dash or an ellipsis after it is a pause
                // too (へ――面白い).
                size_t q = p;
                while (q > 0 && text::IsSpace(rs_[q - 1])) q--;
                start = q == 0 || In(rs_[q - 1], U"\n「『（(");
                pause = (pause && (end == rs_.size() || !In(rs_[end], U"」』）)"))) ||
                        (end == p + 1 && end < rs_.size() && In(rs_[end], U"―─—…‥"));
            }
            // おい also calls right before a name or a word in kanji or katakana (おい田中,
            // おいチビ), which no verb form of 置く or 老いる starts; 生い spelled in kana starts
            // おい茂る there.
            if (s.key == U"オイ" && end < rs_.size() && (text::IsKanji(rs_[end]) || IsKatakanaRune(rs_[end])) &&
                rs_[end] != U'茂') {
                pause = true;
            }
            // The call なあ that opens an utterance calls the name in kanji or katakana right after it (なあ鈴木 저기
            // 스즈키) and pauses before an ellipsis (なあ…… 저기……; spec LEX-5053), as おい does; the drawn な of a
            // predicate never opens an utterance.
            if (s.key == U"ナア" && end < rs_.size() && rs_[end] != U'ン' &&
                (text::IsKanji(rs_[end]) || IsKatakanaRune(rs_[end]) || In(rs_[end], U"…‥"))) {
                pause = true;
            }
            if (!start || (!pause && !open) || IsKatakanaRune(rs_[p])) continue;
            // Nor where it ends inside a word in katakana (、ってカンジ: the quoting って).
            if (end < rs_.size() && IsKatakanaRune(rs_[end - 1]) && IsKatakanaRune(rs_[end]) && rs_[end] != U'ー') continue;
            if (open && end < rs_.size() && In(rs_[end], U"？?")) continue;  // 見ゆ！ってか？ quotes
            std::erase(units, '!');  // よしっ 좋아, not 좋앗
        }
        // A final と is the particle, not katakana ト, unless the ト ends the unit of a doubled key
        // (ヘトヘト, ベトベト).
        if (ok && runKorean.empty() && s.key.back() == U'ト' && !UnitKey(s.key) &&
            !EndsInTo(std::u32string_view(rs_).substr(p, end - p))) {
            ok = false;
        }
        if (ok && EndsInsideKatakana(p, end)) ok = false;  // するリスク is する and リスク, not するり
        // An interjection drawn out by three or more vowel kana draws out its last syllable
        // whatever its initial (だめぇぇぇっ 안 돼애애애, not 안 돼~).
        std::string copyDrawn;
        if (ok && s.intj && runKorean.empty()) {
            size_t vowels = 0;
            for (size_t k = p + 1; k < end; k++) vowels += PlainVowel(f_[k]) != 0 && Lengthens(f_[k], f_[k - 1]);
            if (vowels >= 3) units += 'd';
            if (vowels == 2 && s.cry && units.find('h') == std::string::npos) copyDrawn = Lengthen(Reading(s, p, end), units + 'd');
        }
        // An exclamation said as written before a question mark asks for the words
        // (よかった？ 좋았어?); drawn out it stays the exclamation (よかったぁ? 다행이다~?),
        // and so does one in katakana, which no word of the dictionary reads (ヨカッタ？).
        if (ok && s.exclaim && end == p + s.key.size() && IsHiraganaRune(rs_[p])) {
            if (AskedAt(rs_, end)) ok = false;
            // A predicate row after a noun in kanji or katakana marked as topic or subject and
            // a comma or another pause is the predicate (あの頃は、よかった 좋았다); not after a
            // pronoun in kana (それは、).
            if (s.predicate && p >= 3 && In(rs_[p - 1], kSoundSeparators) && In(rs_[p - 2], U"はが") &&
                (text::IsKanji(rs_[p - 3]) || IsKatakanaRune(rs_[p - 3]))) {
                ok = false;
            }
        }
        // The cry やった before a word in kanji or katakana is the verb that describes it
        // (ぎゅっとやった瞬間 한 순간), and so is one whose sentence goes on with の or ん after a pause
        // (ヤッタ…ノ); よかった before a word stays relief (よかった心配した 다행이다).
        if (ok && s.exclaim && s.key.starts_with(U"ヤッタ") && end == p + s.key.size() && end < rs_.size()) {
            size_t after = end;
            while (after < rs_.size() && In(rs_[after], U"…‥")) after++;
            if ((after == end && (text::IsKanji(rs_[end]) || IsKatakanaRune(rs_[end]))) ||
                (after > end && after < rs_.size() && In(rs_[after], U"のノんン"))) {
                ok = false;
            }
        }
        // A final row needs the end of the utterance after it and any spaces: no letter, digit, comma or
        // question mark. Laughter ends the utterance too (ウケるｗｗ).
        if (ok && s.final) {
            size_t q = end;
            while (q < rs_.size() && text::IsSpace(rs_[q])) q++;
            q = LaughterEnd(q);
            const std::string next = q < rs_.size() ? EncodeText(f.substr(q, 1)) : std::string();
            // A comma before a call that ends the utterance ends it too (どうも、望月さん 네, 모치즈키 씨).
            const bool call = CallAfter(q) || PhraseAfter(q, s.key);
            if (!call && q < rs_.size() && (text::IsLetter(rs_[q]) || text::IsDigit(rs_[q]) || dict::InClass(HDTRANS_CLASS("mark.comma"), next) ||
                                            dict::InClass(HDTRANS_CLASS("mark.question"), next))) {
                ok = false;
            }
            // Nor the last of copies said apart, which the dictionary reads together (どうも どうも).
            size_t b = p;
            while (b > 0 && text::IsSpace(rs_[b - 1])) b--;
            if (b < p && b >= s.key.size() && std::u32string_view(f_).substr(b - s.key.size(), s.key.size()) == s.key) ok = false;
        }
        // Of two keys as long that reach as far, one whose Korean draws the vowel out wins
        // over one that can only add ~ (ひぎぃぃぃっ: ひぎぃ 히기이이익, not ひぎっ 히긱~).
        const bool redrawn = ok && chosen != nullptr && end == best.end && s.key.size() == chosen->key.size() &&
                             runKorean.empty() && s.intj && !s.phrase && EndsLengthened(best.korean) &&
                             !EndsLengthened(Lengthen(Reading(s, p, end), units));
        if (ok && (chosen == nullptr || end > best.end || redrawn)) {
            const bool plain = runKorean.empty() && units.find('h') == std::string::npos;
            std::string korean = !runKorean.empty()
                                     ? std::move(runKorean)
                                     : units.find('h') != std::string::npos
                                           ? text::FromKana(EncodeText(std::u32string_view(f_).substr(p, end - p)),
                                                            text::Preset::Fan)
                                           : Lengthen(Reading(s, p, end), units);
            if (plain && !s.ask.empty() && AskedRightAfter(rs_, end)) korean = Lengthen(s.ask, units);
            // An open row before no pause is followed by a comma, so the words after it read as the
            // start of a clause; the source has none, so it is not written (ってかなんで 그보다 왜).
            if (open && !PauseAt(end)) {
                if (IsHiraganaRune(rs_[end])) {
                    korean += ',';
                    text::AppendRune(korean, output::kSilentComma);
                }
                spaceAfter = !In(rs_[end], U"…‥―─—");
            }
            // A small ぅ that opens a cry before 아 is the weak vowel 으 (ぅあ 으아; not ぅお 우오,
            // ぅぇ 우에 or ぅわぁ 우와아).
            if (f_[p] == U'ゥ') {
                std::u32string ko = DecodeText(korean);
                if (ko.size() > 1 && BareVowel(ko[1], kVowelA) && BareVowel(ko[0], kVowelU)) {
                    ko[0] = WeakU(ko[0]);
                    korean = EncodeText(ko);
                }
            }
            // An acts row describing a noun keeps its own reading before する (ぷるぷるした身).
            const bool describes = s.acts && end + 2 < rs_.size() && In(rs_[end], U"しす") && In(rs_[end + 1], U"たる") &&
                                   (IsKanjiRune(rs_[end + 2]) || IsKatakanaRune(rs_[end + 2]));
            const std::string_view root = describes ? std::string_view() : std::string_view(s.root);
            best = SoundMatch{p, end, s.key.size(), s.key, std::move(korean), root, s.intj, s.lead, open, spaceAfter, s.phrase,
                              end - p >= 2 && Lengthens(f_[end - 1], f_[end - 2]), s.cry, std::move(copyDrawn), s.alone,
                              s.adj, s.state, s.ni, &s, plain && !s.again.empty() ? Lengthen(s.again, units) : std::string(),
                              plain && !s.quoted.empty() ? Lengthen(s.quoted, units) : std::string()};
            chosen = &s;
        }
    }
    if (chosen == nullptr) return false;
    if (!Stopped(best) && !(inChain && best.intj && !chosen->phrase)) return false;
    // A phrase does not end at a ッ before テ: that is its verb in the te-form (イっちゃってぇ).
    if (chosen->phrase && best.end < f_.size() && f_[best.end - 1] == U'ッ' && f_[best.end] == U'テ') return false;
    if (DrawnInWord(p, best.end)) return false;
    if (best.lead) return true;  // an utterance-initial interjection before a pause wins over words
    // An interjection before a pause or an ellipsis is not the ending of an end row there
    // (見て！ぽい～！ 포이~!), nor is a sound that an ending cannot follow: after another sound
    // of its chain, at the start of an utterance or after a pause or an ellipsis, when it ends
    // in its と or comes before no kanji or katakana (ありがとぴょん 고마워뿅, 敬礼！ぴょん！ 뿅,
    // ぴょんと跳ねた 폴짝; not ぽい捨て, nor やん after another mark: た↓ん↑やん↓).
    const auto pauseAt = [&](size_t k) { return PauseAt(k) || (k < rs_.size() && In(rs_[k], U"…‥")); };
    const bool beforePause = pauseAt(best.end);
    size_t keyLen = chosen->key.size();
    if (chosen->key.back() == U'ト') keyLen--;
    const bool alone = (inChain || UtteranceStart(p) || pauseAt(p - 1)) &&
                       (keyLen < chosen->key.size() || best.end >= rs_.size() ||
                        (!IsKanjiRune(rs_[best.end]) && !IsKatakanaRune(rs_[best.end])));
    // The ending of an end row ends a predicate: it does not win after a lone particle, where no
    // predicate stands for it to end, nor where kana go on after it (うさぎがぴょんと 폴짝,
    // 読んでぴょん 읽어 뿅, 猫ぴょんと跳ねた; but 報告ぴょん 보고다뿅, でたっぴょん 나왔다뿅).
    size_t base = 0, user = 0, name = 0, ending = 0;
    LongestKeys(p, base, user, name, false, &ending);
    const bool kanaGoOn = GoesOnAt(p + ending) && !IsKanjiRune(rs_[p + ending]);
    if (!(best.intj && beforePause) && !alone && !afterParticle && !kanaGoOn) user = std::max(user, ending);
    const size_t surface = best.end - p;
    // A name-layer key that runs on from the sound into kanji and ends with the kanji word
    // names a thing (ニコニコ動画 니코니코 동화, ニコニコ大百科).
    const size_t nameEnd = p + name;
    if (name > surface && IsKanjiRune(rs_[best.end]) && IsKanjiRune(rs_[nameEnd - 1]) &&
        (nameEnd == rs_.size() || !IsKanjiRune(rs_[nameEnd]))) {
        return false;
    }
    // A katakana sound that the name layer reads as it stands names someone right before an
    // honorific (ガリガリ君 가리가리 군).
    if (IsKatakanaRune(rs_[p]) && best.end < rs_.size() &&
        dict::StartsWithMember(HDTRANS_CLASS("honorific.candidate"), Bytes(best.end, rs_.size())) > 0) {
        if (!snap_.NameRecords(Bytes(p, best.end)).empty()) return false;
    }
    // Right before を or が the sound is a noun when the dictionary reads it only as one
    // (ガチャを回す 가챠를, トーンを落とす 톤을; but モヤモヤが, also an adverb), and so is a
    // word in katakana said once that the dictionary reads only as a common noun before
    // another case or topic particle or right after a word in kanji (ガチャで引く, ガチャの確率,
    // 人生ガチャ; but ガチャと, the quoted sound, シャキっと and the mimetic ツルツルの).
    if (base == surface) {
        const std::u32string_view word = std::u32string_view(f_).substr(p, surface);
        const bool doubled = surface % 2 == 0 && word.substr(0, surface / 2) == word.substr(surface / 2);
        const bool more = best.end < rs_.size();
        if ((more && In(rs_[best.end], U"をが") && NounAt(p, surface, false)) ||
            (IsKatakanaRune(rs_[p]) && !doubled && chosen->key.back() != U'ト' &&
             ((more && In(rs_[best.end], U"はでのにへもや")) || (p > 0 && IsKanjiRune(rs_[p - 1]))) &&
             NounAt(p, surface, true))) {
            return false;
        }
    }
    // A word that ends right before a small っ of the sound does not stand there (ベター in ベターッと 철썩~), but before って (ベターって何).
    if (user > 0 && user < surface && f_[p + user] == U'ッ' && (p + user + 1 >= f_.size() || f_[p + user + 1] != U'テ')) user = 0;
    return !(base > surface || (base == surface && surface > best.keyLen) || user >= keyLen);
}

// Whether a match at [p, end) that starts in hiragana ends on a katakana letter other than
// ッ and ー inside a katakana run that begins after p and goes on past end (する+リ of
// するリスク; not へッ of へッへッ).
bool SoundText::EndsInsideKatakana(size_t p, size_t end) const {
    if (end >= rs_.size() || !IsKatakanaRune(rs_[end]) || In(rs_[end], U"ッー") || In(rs_[end - 1], U"ッー") ||
        !IsHiraganaRune(rs_[p])) {
        return false;
    }
    size_t k = end;
    while (k > p && IsKatakanaRune(rs_[k - 1])) k--;
    return k > p && k < end;
}

// Whether the dictionary reads the n characters at p as a noun and as nothing else (kana
// spellings and names aside); with common, as a common noun, proper nouns aside.
bool SoundText::NounAt(size_t p, size_t n, bool common) const {
    const dict::Candidates rd = snap_.GetWordInfo(Bytes(p, p + n), dict::LookupMode::General, ctx_.lookup);
    bool noun = false;
    for (const dict::Candidate& c : rd.list) {
        if ((c.user != nullptr && (c.user->kana || c.user->nameLayer)) || text::RuneCount(c.source) != n) continue;
        if (common && c.codes->partText.starts_with("N13")) continue;
        if (!c.codes->partText.starts_with(common ? "N11" : "N1")) return false;
        noun = true;
    }
    return noun;
}

// The Korean of the sound s at characters [p, end), for the sounds whose reading
// depends on the words around them:
//   - なっ after a clause on its line is "right?" (行こうぜ！ なっ！ 그치!);
//   - ぽりぽり on a line about eating is crunching (오독오독), unless the line is about
//     scratching;
//   - いやぁ (いやあ, いやー) is 싫어 when a refusal follows (やめて, だめ, …ないで), another
//     いや is next to it, or it stands alone before ！; 아니 before a clause that
//     declines (無理, 違う, 遠慮); 이야 otherwise;
//   - いざ is 막상 in a conditional clause (いざ講義になると), 자 otherwise;
//   - ただいま is 지금 before a clause (PresentTime), 다녀왔습니다 otherwise;
//   - はん is a scoff (흥) where it opens an utterance before ！ 、 or 。 and no sound
//     follows (Scoff), a moan (하앙) otherwise;
//   - a phrase that states a past event in the plain form is asked before ？ (できた？
//     다 됐어?, できた……？, ヤッタ？ 해냈어?); an exclaim row in hiragana is no sound there (やった？).
std::string SoundText::Reading(const SoundRow& s, size_t p, size_t end) const {
    const std::u32string_view key = s.key;
    if (key == U"ナッ") {
        if (AfterClause(p, end)) return "그치";
    } else if (key == U"サア" || key == U"サァ") {
        // さあ asked back (さあ？) is the shrug 글쎄, not the call 자.
        if (end < rs_.size() && In(rs_[end], U"？?")) return "글쎄";
    } else if (key == U"ヘ") {
        if (end < rs_.size() && In(rs_[end], U"？?")) return "어";  // へ？ asked back
    } else if (key == U"ウウン") {
        // ううん is the answer no (아니) said once and plainly; drawn out, cut off by っ or
        // asking before ？ it is a hum or a moan (으응).
        const bool asked = end < rs_.size() && In(rs_[end], U"？?");
        if (end - p != key.size() || asked || (end < rs_.size() && In(rs_[end], U"ッっー～"))) return "으응";
    } else if (key == U"ポリポリ") {
        const std::u32string_view line = Line(p);
        if (ContainsAny(line, kEatingCues) && !ContainsAny(line, kScratchingCues)) return "오독오독";
    } else if (key == U"イヤァ" || key == U"イヤア" || key == U"イヤー") {
        return IyaReading(p, end);
    } else if (key == U"イザ") {
        if (ContainsAny(Clause(end), kConditionals)) return "막상";
    } else if (key == U"タダイマ") {
        if (PresentTime(end)) return "지금";
    } else if (key == U"ハン") {
        if (Scoff(p, end)) return "흥";
    }
    // The cry やった asked (ヤッタ？) asks about the success (해냈어?).
    if (key.starts_with(U"ヤッタ") && s.korean == "앗싸" && AskedAt(rs_, end)) return "해냈어";
    if (s.phrase && AskedAt(rs_, end)) return AskedPast(s.korean);
    if (!s.greet.empty() && GreetedAt(p, end)) return s.greet;
    if (!s.polite.empty() && PoliteAt(p)) {
        const size_t space = s.korean.rfind(' ');
        return (space == std::string::npos ? std::string() : s.korean.substr(0, space + 1)) + s.polite;
    }
    return s.korean;
}

// Whether the row at character p is said politely: its quote, or the line outside quotes, holds
// a mark of speech.polite-grammar outside the words of speech.polite-lookalike (ありがとうございました。
// では、また明日; not ますます), or an honoured person is called with a comma right before it
// (先生、また来週; not the greeting お疲れさま of greeting.honorific-end). The quote is read once.
bool SoundText::PoliteAt(size_t p) const {
    constexpr std::u32string_view kQuoteEnds = U"「『」』\n";
    if (p < politeFrom_ || p > politeTo_) {
        size_t start = p, end = p;
        while (start > 0 && !In(rs_[start - 1], kQuoteEnds)) start--;
        while (end < rs_.size() && !In(rs_[end], kQuoteEnds)) end++;
        std::string quote = EncodeText(std::u32string_view(rs_).substr(start, end - start));
        for (const std::string_view w : dict::ClassMembers(HDTRANS_CLASS("speech.polite-lookalike"))) {
            for (size_t at = quote.find(w); at != std::string::npos; at = quote.find(w, at + w.size())) {
                quote.replace(at, w.size(), w.size(), ' ');
            }
        }
        politeFrom_ = start;
        politeTo_ = end;
        politeQuote_ = std::ranges::any_of(dict::ClassMembers(HDTRANS_CLASS("speech.polite-grammar")),
                                           [&](std::string_view m) { return quote.find(m) != std::string::npos; });
    }
    if (politeQuote_) return true;
    size_t q = p;
    while (q > politeFrom_ && text::IsSpace(rs_[q - 1])) q--;
    if (q == politeFrom_ || !dict::InClassRune(HDTRANS_CLASS("mark.comma"), rs_[q - 1])) return false;
    const size_t from = std::max(politeFrom_, q - 1 > kLongestCall ? q - 1 - kLongestCall : 0);
    const std::string called = EncodeText(std::u32string_view(rs_).substr(from, q - 1 - from));
    return dict::EndsWithMember(HDTRANS_CLASS("honorific.honoured-person"), called) > 0 &&
           dict::EndsWithMember(HDTRANS_CLASS("greeting.honorific-end"), called) == 0;
}

// Whether the ただいま that ends at character end means "now": a kanji follows it
// (ただいま満室です), or a comma and a clause of something in progress (ただいま、電話が
// 混雑しております).
bool SoundText::PresentTime(size_t end) const {
    if (end >= f_.size()) return false;
    if (IsKanjiRune(f_[end])) return true;
    return f_[end] == U'、' && ContainsAny(Clause(end), kProgressCues);
}

// Whether the はん at characters [p, end) is a scoff: it opens an utterance, ！ 、 or 。 follows,
// and the word after them is no sound (はん！こんなの; not はんっ、あんっ).
bool SoundText::Scoff(size_t p, size_t end) const {
    if (!UtteranceStart(p) || end >= rs_.size() || !In(rs_[end], U"！!、，。")) return false;
    size_t i = end;
    while (i < rs_.size() && In(rs_[i], U"！!、，。　 ")) i++;
    SoundMatch m;
    return i == rs_.size() || !MatchAt(i, m);
}

// The text from character i to the end of its sentence, in katakana.
std::u32string_view SoundText::Clause(size_t i) const {
    size_t end = i;
    while (end < rs_.size() && !In(rs_[end], U"。！？!?」』\n")) end++;
    return std::u32string_view(f_).substr(i, end - i);
}

// The line around character p, in katakana.
std::u32string_view SoundText::Line(size_t p) const {
    size_t start = p, end = p;
    while (start > 0 && f_[start - 1] != U'\n') start--;
    while (end < f_.size() && f_[end] != U'\n') end++;
    return std::u32string_view(f_).substr(start, end - start);
}

// Whether the sound なっ at characters [p, end) follows a clause on its line: a letter,
// digit or closing bracket comes before it with spaces and sentence punctuation (one at
// least) between, the kana word that ends there is not a sound nor a single kana (ん、
// なっ, ひぃっ！ なっ), and no word starting with な follows (なっ、なに, なっ…何).
bool SoundText::AfterClause(size_t p, size_t end) const {
    ptrdiff_t i = static_cast<ptrdiff_t>(p) - 1;
    while (i >= 0 && In(rs_[i], U" 　、。！？!?…‥・")) i--;
    if (i < 0 || i == static_cast<ptrdiff_t>(p) - 1 ||
        (!text::IsLetter(rs_[i]) && !text::IsDigit(rs_[i]) && !In(rs_[i], U"」』）)"))) {
        return false;
    }
    ptrdiff_t j = i;
    while (j >= 0 && IsKana(rs_[j])) j--;
    const std::u32string_view word = std::u32string_view(f_).substr(j + 1, i - j);
    if ((j < 0 || !text::IsLetter(rs_[j])) && (word.size() == 1 || (word.size() > 1 && IsSoundKey(word, ctx_.extraBuiltin)))) return false;
    const size_t next = NextWord(end);
    return next == f_.size() || !In(f_[next], U"ナ何");
}

// The first character at or after i that is not a sound separator.
size_t SoundText::NextWord(size_t i) const {
    while (i < rs_.size() && In(rs_[i], kSoundSeparators)) i++;
    return i;
}

// Whether the clause from character i holds a word in kanji of saying, thinking or perceiving (sem codes UTs, UTh,
// USe: 言う, 聞く, 話, 噂).
bool SoundText::SaysIn(size_t i) const {
    const size_t end = i + Clause(i).size();
    for (size_t k = i; k < end; k++) {
        if (!IsKanjiRune(rs_[k])) continue;
        for (size_t n = 1; n <= 3 && k + n <= end; n++) {
            for (const dict::Candidate& c : snap_.GetWordInfo(Bytes(k, k + n), dict::LookupMode::General, ctx_.lookup).list) {
                if (text::RuneCount(c.source) != n || c.codes == nullptr) continue;
                if (c.codes->sem.HasCode("UTs") || c.codes->sem.HasCode("UTh") || c.codes->sem.HasCode("USe")) return true;
            }
        }
    }
    return false;
}

// Whether a name or a title ends right before character i: a member of honorific.name, or a kanji or katakana that
// ends no verb stem (先輩, 高峰君, ゆうくん; not 読ん of 読んだ, あ of あった).
bool SoundText::NameEndsAt(size_t i) const {
    if (i == 0) return false;
    const std::u32string_view before = std::u32string_view(rs_).substr(0, i);
    for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("honorific.name"))) {
        if (before.ends_with(DecodeText(m))) return true;
    }
    if (!IsKanjiRune(rs_[i - 1]) && !IsKatakanaRune(rs_[i - 1])) return false;
    return !VerbStemAt(i - 1, 1) && !(i > 1 && VerbStemAt(i - 2, 2));
}

// Whether a comma at q starts a call that ends the utterance: a name or word with an honorific of honorific.name
// (どうも、望月さん, どうも、先生).
bool SoundText::CallAfter(size_t q) const {
    if (q >= rs_.size() || !In(rs_[q], U"、，,")) return false;
    size_t c = q + 1;
    while (c < rs_.size() && text::IsSpace(rs_[c])) c++;
    size_t e = c;
    while (e < rs_.size() && !In(rs_[e], U"。！？!?」』）)…‥、，,\n")) e++;
    if (e == c || e - c > 12 || (e < rs_.size() && In(rs_[e], U"、，,"))) return false;
    const std::u32string_view call = std::u32string_view(rs_).substr(c, e - c);
    // A phrase of the lexicon or an interjection of the dictionary (part A) is no call (どうも、お疲れさん,
    // どうも、ごちそうさま).
    for (const SoundRow& row : SoundRows(f_[c], ctx_.extraBuiltin)) {
        if (row.key == std::u32string_view(f_).substr(c, e - c)) return false;
    }
    for (const dict::Candidate& cand : snap_.GetWordInfo(Bytes(c, e), dict::LookupMode::General, ctx_.lookup).list) {
        if (text::RuneCount(cand.source) == e - c && cand.codes != nullptr && cand.codes->part.Tag() == 'A') return false;
    }
    for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("honorific.name"))) {
        if (call.ends_with(DecodeText(m))) return true;
    }
    return false;
}

// Whether a comma at q starts an interjection of the lexicon or a copy of key that ends the utterance
// (どうも、お疲れさん, どうも、どうも).
bool SoundText::PhraseAfter(size_t q, std::u32string_view key) const {
    if (q >= rs_.size() || !In(rs_[q], U"、，,")) return false;
    size_t c = q + 1;
    while (c < rs_.size() && text::IsSpace(rs_[c])) c++;
    size_t e = c;
    while (e < rs_.size() && !In(rs_[e], U"。！？!?」』）)…‥、，,\n")) e++;
    if (e == c || (e < rs_.size() && In(rs_[e], U"、，,"))) return false;
    const std::u32string_view said = std::u32string_view(f_).substr(c, e - c);
    if (said == key) return true;
    for (const SoundRow& row : SoundRows(f_[c], ctx_.extraBuiltin)) {
        if (row.intj && row.key == said) return true;
    }
    return false;
}

// Whether a row said at [p, end) greets: before a call, after a stammer or an ellipsis that opens the utterance
// (or follows one kana said alone), or after a word of
// sound.greeting-lead that opens the utterance (どうも、望月さん, ど、どうも, ……どうも, やあ、どうも).
bool SoundText::GreetedAt(size_t p, size_t end) const {
    size_t q = end;
    while (q < rs_.size() && text::IsSpace(rs_[q])) q++;
    if (CallAfter(q) || (p > 0 && p == stutterEnd_)) return true;
    size_t b = p;
    while (b > 0 && text::IsSpace(rs_[b - 1])) b--;
    // An ellipsis that opens the utterance, or that follows one kana said alone (あ……どうも; not え、はあ……どうも).
    if (b > 0 && In(rs_[b - 1], U"…‥")) {
        size_t e = b;
        while (e > 0 && In(rs_[e - 1], U"…‥")) e--;
        if (UtteranceStart(e) || (e > 0 && IsKana(rs_[e - 1]) && UtteranceStart(e - 1))) return true;
    }
    while (b > 0 && (In(rs_[b - 1], U"、，,") || text::IsSpace(rs_[b - 1]))) b--;
    for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("sound.greeting-lead"))) {
        const std::u32string w = DecodeText(m);
        if (b < p && b >= w.size() && std::u32string_view(f_).substr(b - w.size(), w.size()) == w && UtteranceStart(b - w.size())) return true;
    }
    return false;
}

// The reading of いやぁ at characters [p, end) (see Reading).
std::string SoundText::IyaReading(size_t p, size_t end) const {
    size_t before = p;
    while (before > 0 && In(rs_[before - 1], kSoundSeparators)) before--;
    if (before < p) {
        const size_t from = before >= 4 ? before - 4 : 0;
        if (std::u32string_view(f_).substr(from, before - from).find(U"イヤ") != std::u32string_view::npos) return "싫어";
    }
    const size_t i = NextWord(end);
    const std::u32string_view next = Clause(i);
    if (next.empty() && i < rs_.size() && In(rs_[i], U"！!")) {
        size_t j = i;
        while (j < rs_.size() && In(rs_[j], U"！!？?")) j++;
        if (j == rs_.size() || In(rs_[j], U"」』 　\n")) return "싫어";
    }
    for (const auto r : kRefusals) {
        if (next.starts_with(r)) return "싫어";
    }
    if (next.find(U"ナイデ") != std::u32string_view::npos) return "싫어";
    if (ContainsAny(next, kDeclines)) return "아니";
    return "이야";
}

// Whether a sound that ends in ッ ends there: what follows is no kana, or ト, テ, ー, ～,
// the copula ダ or デ, which no verb ending starts with after ッ (サクッだった), or the
// sound's first kana again (ぶるっぶる); otherwise the ッ belongs to a verb (くらっちゃった).
bool SoundText::Stopped(const SoundMatch& m) const {
    if (f_[m.end - 1] != U'ッ' || m.end == f_.size()) return true;
    const char32_t r = f_[m.end];
    // テ after the ッ of a verb's stem, with the いる or ます of its て form after it, is that
    // verb (ビビってた, ビビってんの); a quoting or joining て stays after the sound (ブチってなった).
    if (r == U'テ' && m.end + 1 < f_.size() && In(f_[m.end + 1], U"タルンイマ") && m.end - 1 > m.start &&
        VerbStemAt(m.start, m.end - 1 - m.start)) {
        return false;
    }
    return !IsKana(r) || In(r, U"トテー～ダデ") || r == f_[m.start] || CryBeforeWord(m);
}

// Whether the interjection m, a vowel and っ (あっ, えっ, おっ), opens an utterance (also after the
// speaker's name in brackets of a caption) right before a word
// in hiragana that a key starting with its っ would cut (あっすいません 앗 죄송합니다, not 아 + っす +
// いません): no word goes on from the cry, no て, た or ち of a verb form follows it (あって, あった,
// うっちゃう), and the word after it, no particle, ending or suffix, reaches further than the keys at
// the っ.
bool SoundText::CryBeforeWord(const SoundMatch& m) const {
    if (!m.intj || m.end != m.start + 2 || m.end >= rs_.size() || !In(rs_[m.start], U"あいうえお") || rs_[m.end - 1] != U'っ' ||
        !IsHiraganaRune(rs_[m.end]) || In(rs_[m.end], U"てたちつでだ") ||
        !(UtteranceStart(m.start) || In(rs_[m.start - 1], U"）)⟨"))) {
        return false;
    }
    size_t base = 0, user = 0, name = 0;
    LongestKeys(m.start, base, user, name, true);
    if (std::max(base, user) > m.end - m.start) return false;
    LongestKeys(m.end - 1, base, user, name, true);
    const size_t tsu = std::max(base, user);
    return tsu >= 2 && WordAfterCry(m.end, tsu);
}

// Whether the sound at [start, end) opens an utterance drawn out by two or more vowel kana that end in a small vowel
// (はぁぁ, はあぁ, ふぅぅ, へぇぇ) right before a word in hiragana that the dictionary reads: a key of two kana
// or more, or the stem of a verb or adjective that is no particle (はぁぁいいね 하아아 좋네, ふぅぅすごい); the word
// stage would split the drawl into empty kana that join the cry to the word. Not before a lone particle or the quoting
// って (はぁぁと, はぁぁって), nor before the ん that ends the cry (わああぁん), and not after a word, where the kana
// draw out a particle (あたしはぁぁ; spec SND-24).
bool SoundText::DrawnBeforeWord(size_t start, size_t end) const {
    if (end >= rs_.size() || end < start + 3 || !UtteranceStart(start) || !IsHiraganaRune(rs_[end]) ||
        !In(rs_[end - 1], U"ぁぃぅぇぉ") || In(rs_[end], U"ぁぃぅぇぉっゃゅょゎーん")) {
        return false;
    }
    size_t vowels = 0;
    for (size_t k = start + 1; k < end; k++) vowels += PlainVowel(f_[k]) != 0 && Lengthens(f_[k], f_[k - 1]);
    if (vowels < 2 || std::u32string_view(rs_).substr(end).starts_with(U"って")) return false;
    size_t base = 0, user = 0, name = 0;
    LongestKeys(end, base, user, name, true);
    return std::max(base, user) >= 2 || (std::max(base, user) == 1 && !In(rs_[end], kParticles));
}

// Whether the n characters at p are in the dictionary as the stem of a verb (ビビ of ビビる),
// also when they are a name too.
bool SoundText::VerbStemAt(size_t p, size_t n) const {
    for (const dict::Candidate& c : snap_.GetWordInfo(Bytes(p, p + n), dict::LookupMode::General, ctx_.lookup).list) {
        if (text::RuneCount(c.source) == n && c.codes != nullptr && c.codes->part.Tag() == 'M') return true;
    }
    return false;
}

// Whether the hiragana at p, after katakana sounds from start, start a verb: every longest
// dictionary key there, of two or more characters, is a verb or adjective stem and not a light
// verb that a katakana noun takes; and the katakana are no adjective stem and no dictionary word
// runs on from start past p (ハイハイわかりました: わかる; but ハイハイして, ハイハイできた,
// アカンやつ, ヤバいな, グッてやる, キャえらさん).
bool SoundText::PredicateStartsAt(size_t start, size_t p) const {
    const std::string_view rest = Bytes(p, rs_.size());
    if (f_[p - 1] == U'ッ' || dict::StartsWithMember(HDTRANS_CLASS("follower.verbal-noun"), rest) > 0) return false;
    // A particle or suffix of two or more kana that a katakana noun takes (だけ, たち, から); one of one
    // kana is shorter than the verb (ヤダやめて: やめる, not や).
    for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("follower.kata-noun"))) {
        if (text::RuneCount(m) > 1 && rest.starts_with(m)) return false;
    }
    size_t end = p;
    while (end < rs_.size() && IsHiraganaRune(rs_[end])) end++;
    size_t longest = 0;
    bool verb = false;
    for (const dict::Candidate& c : snap_.GetWordInfo(Bytes(p, end), dict::LookupMode::General, ctx_.lookup).list) {
        if ((c.user != nullptr && (c.user->kana || c.user->nameLayer)) || c.codes == nullptr) continue;
        const size_t n = text::RuneCount(c.source);
        const bool stem = (c.codes->part.Tag() == 'M' && c.codes->part.At(1) == '4') ||
                          (c.codes->part.Tag() == 'H' && c.codes->part.At(1) == '7');
        if (n > longest) {
            longest = n;
            verb = stem;
        } else if (n == longest) {
            verb = verb && stem;
        }
    }
    // Nor a stem that an honorific follows: the kana spell a name (キャえらさん).
    if (!verb || longest < 2 ||
        dict::StartsWithMember(HDTRANS_CLASS("honorific.candidate"), Bytes(p + longest, rs_.size())) > 0) {
        return false;
    }
    for (const dict::Candidate& c : snap_.GetWordInfo(Bytes(start, end), dict::LookupMode::General, ctx_.lookup).list) {
        const size_t n = text::RuneCount(c.source);
        if (n > p - start || (n == p - start && c.codes != nullptr && c.codes->part.Tag() == 'H' && c.codes->part.At(1) == '7')) {
            return false;
        }
    }
    return true;
}

// Whether the ono sound m is one or two syllables and ッ followed by と (時折ぶるっと, 一瞬ぞっと):
// kana of that shape never continue the word before them, so the sound stands after a
// kanji word too. A long vowel in it may be a volitional ending (治そーっと, 休もうっと).
// Whether the ono sound m is a state mimetic of one doubled unit of two kana said once as written
// (毎日へとへとになる 매일 녹초가 되다), which starts after a word even with the kana of a particle.
bool SoundText::StateAfterWord(const SoundMatch& m) const {
    return m.state && !m.intj && m.keyLen == 4 && AsWritten(m, f_) && UnitKey(m.key);
}

bool SoundText::MimeticAfterWord(const SoundMatch& m) const {
    return !m.intj && (m.keyLen == 2 || m.keyLen == 3) && f_[m.end - 1] == U'ッ' && !In(f_[m.start + 1], U"ーウ") &&
           !In(rs_[m.start], kParticles) && m.end < rs_.size() && rs_[m.end] == U'と';
}

// The chain of sounds that starts at character p, the last one taking the と that
// follows it, or an empty chain. afterParticle tells that the token before p is a lone
// particle, afterWord that it is a hiragana word of the dictionary of two or more kana that
// is no verb or adjective stem (ただぼーっと, またぶるっと); after such a word only an ono
// sound of three or more kana
// starts, and only as WordStartsSound allows.
std::vector<SoundMatch> SoundText::Sounds(size_t p, bool afterParticle, bool afterWord) const {
    const std::u32string_view rs = rs_;
    const char32_t r = rs[p];
    const char32_t prev = p > 0 ? rs[p - 1] : 0;
    const bool katakana = IsKatakanaRune(r) && !IsKatakanaRune(prev);
    const bool runStart = IsHiraganaRune(r) && !IsHiraganaRune(prev) && prev != U'ー' && prev != U'～';
    afterParticle = afterParticle && IsHiraganaRune(r);
    afterWord = afterWord && IsHiraganaRune(r) && !runStart && !afterParticle;
    // The conditional たら, だら or れば of a predicate ends a word as one in hiragana does (来たらどーんと,
    // 見ればばーんと): an ono sound may start after it as WordStartsSound allows.
    afterWord = afterWord || (IsHiraganaRune(r) && !runStart && !afterParticle && p >= 3 &&
                              ((prev == U'ら' && In(rs[p - 2], U"ただ")) || (prev == U'ば' && rs[p - 2] == U'れ')) &&
                              (IsKanjiRune(rs[p - 3]) || IsHiraganaRune(rs[p - 3])));
    // After the て form of a verb only a phrase of phrases.tsv that closes the clause starts (騒いで
    // どうした; spec LEX-4825).
    // て after a kanji or kana, or で after the ん or い of a godan て form (騒いで, 読んで; not ままで, それで).
    const bool afterTe = IsHiraganaRune(r) && !runStart && !afterWord && p >= 2 &&
                         ((prev == U'て' && (IsKanjiRune(rs[p - 2]) || IsHiraganaRune(rs[p - 2]))) || (prev == U'で' && In(rs[p - 2], U"んい")));
    const bool teOnly = afterTe && !afterParticle;
    std::vector<SoundMatch> chain;
    if (!katakana && !runStart && !afterParticle && !afterWord && !afterTe) return chain;
    // Katakana that only draw out the vowel of the hiragana before them belong to it
    // (ひぃやアアア).
    if (katakana && IsHiraganaRune(prev)) {
        size_t k = p;
        while (k < rs.size() && IsKatakanaRune(rs[k]) && Lengthens(f_[k], f_[p - 1])) k++;
        if (k == KatakanaEnd(rs, p)) return chain;
    }
    bool loose = false;  // the first sound took a ッ that the next sound starts from
    // Whether the token before p keeps the chain that starts with first from being sounds (see below): quoted for a
    // laugh that って quotes, teClosing for どうした after a て form, last for the last sound, or nullptr while the
    // chain is still found (then a true answer holds for any last sound).
    auto rejected = [&](const SoundMatch& first, bool quoted, bool teClosing, const SoundMatch* last) {
        return (afterParticle && !teClosing && first.intj && (first.keyLen < 3 || (last != nullptr && QuotedBy(*last, p) == 0)) && !quoted) ||
               (afterWord && (first.intj || first.keyLen < 3) && !quoted) ||
               (runStart && InWord(prev) && !quoted && (first.intj || first.keyLen < 4 || In(r, kParticles)) &&
                !MimeticAfterWord(first) && !StateAfterWord(first)) ||
               // A particle after a closing bracket that a dictionary word goes on from past the first
               // sound is the particle of the quoted word (「メニュー」はわざわざ, not はわ ざわ; spec GRM-3668).
               (runStart && In(prev, U"」』）)") && In(r, kParticles) && LongerWordAt(p + 1, first.end - p - 1));
    };
    for (size_t i = p; i < rs.size();) {
        SoundMatch m;
        if (!MatchAt(i, m, i > p, afterParticle && i == p)) break;
        // ねぇ and なぁ right after another sound are its closing particle, not a call (やだねぇ
        // 싫어, not 싫어 저기); they call only where an utterance starts, after a pause or
        // after another call (ねぇねぇねぇ).
        auto call = [](std::u32string_view k) { return k.size() >= 2 && In(k[0], U"ネナ") && In(k[1], U"エェアァー"); };
        if (!chain.empty() && m.key.size() == 2 && call(m.key) && !call(chain.back().key)) {
            chain.back().end = i = m.end;
            break;
        }
        i = m.end;
        chain.push_back(std::move(m));
        // A chain of two sounds or more is no quoted laugh and no closing phrase, so the tests below that read only its
        // first sound already tell when it is dropped; finding the rest to the end of the run (ねぇねぇ…ね after a word)
        // would cost each later place of the run as much again.
        if (chain.size() == 2 && !katakana && (teOnly || rejected(chain[0], false, false, nullptr))) return {};
    }
    if (chain.empty()) {
        // A run whose first sound ends in a ッ that the next sound starts from
        // (はぎいっくしゅん): retry with the end rule of a chain's later sounds. A
        // single sound still has to end by itself, so the ッ of a word that follows
        // (はっきり) stays with its word. A burst of breath said as one syllable is
        // written as heard (ぎゃっはっ, げっほっ), so it is not a run of sounds.
        if (Burst(p) > 0) return {};
        loose = true;
        for (size_t i = p; i < rs.size();) {
            SoundMatch m;
            if (!MatchAt(i, m, true)) break;
            i = m.end;
            chain.push_back(std::move(m));
        }
        if (chain.size() < 2) return {};
    }
    const SoundMatch& first = chain[0];
    // A phrase of phrases.tsv of three kana or more, alone in the chain, that closes its clause: the
    // end of the text, no kana after it, or a final particle and then no kana (騒いでどうした).
    const bool closingPhrase = chain.size() == 1 && first.intj && (first.phrase || first.cry) && first.keyLen >= 3 &&
                               (first.end == rs.size() || !IsKana(rs[first.end]) || FinalParticleAt(first.end) > 0);
    // Only どうした and its forms (騒いでどうした): other phrases after a て form go on the verb (見てやった,
    // 来てくれた, 知ってよかった 알아서 좋았다, 宛てでしょうね).
    const bool asking = first.key.starts_with(U"ドウシ") || first.key.starts_with(U"ドシ");
    const bool teClosing = afterTe && closingPhrase && first.phrase && asking;
    if (teOnly && !teClosing) return {};
    if (katakana && IsKanjiRune(prev) && first.keyLen < 3) return {};
    // A short katakana interjection right before a kanji is the head of a word (ラメ入り), not a cry.
    if (katakana && chain.size() == 1 && first.intj && first.keyLen < 3 && first.end < rs.size() && IsKanjiRune(rs[first.end])) return {};
    // A laugh of three kana or more that って quotes or echoes stands after a word too (だからうふふって…… 그러니까 우후후라니……).
    const size_t q = first.end;
    const bool tteAfter = q < rs.size() && ((q + 1 < rs.size() && rs[q] == U'っ' && rs[q + 1] == U'て') || (rs[q - 1] == U'っ' && rs[q] == U'て'));
    // Only a laugh that ends in one kana other than a vowel said twice (うふふ, えへへ; not the ぽい of
    // 猫っぽいって or the いい of はいいって).
    const size_t laughEnd = q < rs.size() && rs[q - 1] == U'っ' && rs[q] == U'て' ? q - 1 : q;
    const bool laugh = laughEnd >= p + 3 && f_[laughEnd - 1] == f_[laughEnd - 2] && !In(f_[laughEnd - 1], U"アイウエオ");
    const bool quoted = !katakana && tteAfter && laugh && first.intj && first.keyLen >= 3 && chain.size() == 1 && (QuotedBy(first, p) > 0 || EchoedBy(first, p) > 0);
    if (katakana) {
        const size_t end = KatakanaEnd(rs, p);
        if (chain.back().end < end) return {};
        for (const SoundMatch& m : chain) {
            if (m.start < end && m.key != first.key && std::min(m.keyLen, first.keyLen) < 4) return {};
        }
    } else if (rejected(first, quoted, teClosing, &chain.back())) {
        return {};
    }
    while (!chain.empty()) {
        SoundMatch& last = chain.back();
        size_t end = last.end;
        if (!last.intj) end += Adverbial(end);
        const bool cry = CryBeforeWord(last);
        // よ or ね after a cry closes it and goes with it
        // (やだよ 싫어, あ〜ん やだね; spec LEX-4825).
        if (last.intj && last.cry && !last.lead && end < rs.size() && FinalParticleAt(end) > 0 && In(rs[end], U"よね")) {
            if (afterWord && !WordStartsSound(p, last, end)) return {};
            last.end = end + FinalParticleAt(end);
            return chain;
        }
        if (!last.intj || last.open || end == rs.size() || !IsKana(rs[end]) || In(rs[end - 1], U"？?") || QuotedBy(last, p) > 0 || EchoedBy(last, p) > 0 ||
            (IsHiraganaRune(rs[end - 1]) && IsKatakanaRune(rs[end])) || cry || (chain.size() == 1 && last.intj && !last.open && DrawnBeforeWord(last.start, last.end)) ||
            (katakana && IsKatakanaRune(rs[end - 1]) && IsHiraganaRune(rs[end]) && PredicateStartsAt(p, end))) {
            if (afterWord && !WordStartsSound(p, last, end)) return {};
            if (cry || (chain.size() == 1 && last.intj && !last.open && DrawnBeforeWord(last.start, last.end))) last.spaceAfter = true;
            last.end = end;
            if (loose && chain.size() < 2) return {};
            return chain;
        }
        chain.pop_back();
    }
    return chain;
}

// Whether a chain of sounds that starts at p right after a hiragana word, its last sound
// last ending at end with its adverbial と, is read as sounds: it does not start with a
// particle (はな|にやって, さん|がぶ), no dictionary word reads it, and it ends in と, its
// key's or one it took, or is a doubled unit (ぐさぐさ). Kana after a short hiragana word
// often go on as grammar (な|くたって, から|っと), which these conditions keep out.
bool SoundText::WordStartsSound(size_t p, const SoundMatch& last, size_t end) const {
    if (In(rs_[p], kParticles) && !StateAfterWord(last)) return false;
    const std::u32string_view key = last.key;
    // A dictionary word that reads the kana as far (ぶすっとした, ふわふわ, さらりと) is left
    // to the word stage, unless ー cuts it there (ぼーっと).
    // A state mimetic stays a sound, which hands the dictionary its state word only where that
    // reads it (StateWord; もうびしょびしょ。, もうびしょびしょに濡れた).
    if (key.find(U'ー') == std::u32string_view::npos && p + WordLen(p) >= last.end && !last.state) return false;
    // Three kana or more before the と (ぼーっと, not すっと of はぶ|すっと).
    if (key.size() - (key.ends_with(U'ト') ? 1 : 0) < 3) return false;
    // A laugh that って quotes or echoes (だからうふふって…… 그러니까 우후후라니……).
    if (last.intj && (QuotedBy(last, p) > 0 || EchoedBy(last, p) > 0)) return true;
    if (key.ends_with(U'ト') || (end > last.end && rs_[last.end] == U'と')) return true;
    // An ono sound that a form of する goes on from (ちょっとほっこりした; spec SND-20).
    if (!last.intj && end == last.end && end < rs_.size() && In(rs_[end], kSuruKana)) return true;
    return key.size() >= 4 && key.size() % 2 == 0 && key.substr(0, key.size() / 2) == key.substr(key.size() / 2);
}

// Whether the Korean of a sound is two equal halves of Hangul (꼬깃꼬깃), a mimetic that
// takes 하다 as one word.
bool DoubledHangul(std::string_view korean) {
    const std::u32string k = DecodeText(korean);
    if (k.size() < 2 || k.size() % 2 != 0) return false;
    for (const char32_t r : k) {
        if (r < U'가' || r > U'힣') return false;
    }
    return k.substr(0, k.size() / 2) == k.substr(k.size() / 2);
}

// Whether the ono sound m is followed at i by the に of manner or result that Korean writes
// as 하게 after a doubled mimetic (くしゃくしゃに丸める 꼬깃꼬깃하게, がちがちに固い 딱딱하게):
// m's Korean is two equal halves of Hangul, and に stands before no hiragana but a form of
// する or なる.
bool SoundText::Manner(const SoundMatch& m, size_t i) const {
    if (m.intj || i + 1 >= rs_.size() || rs_[i] != U'に') return false;
    if (IsHiraganaRune(rs_[i + 1]) && !In(rs_[i + 1], U"しすさせな")) return false;
    return DoubledHangul(m.korean);
}

// Whether the ono sound m of an adj row is followed at i by an の that makes it describe the noun
// in kanji or katakana after it, which Korean writes with the 하다 adjective (GRM-3252:
// ふわふわのクッション 푹신푹신한 쿠션, ぼさぼさの髪 부스스한 머리카락).
bool SoundText::Adnominal(const SoundMatch& m, size_t i) const {
    // A sound drawn out with ~ is no adjective stem (ふわふわーの).
    if (!m.adj || m.intj || EndsLengthened(m.korean) || i + 1 >= rs_.size() || rs_[i] != U'の') return false;
    // The noun may take the prefix お or ご (つやつやのご飯); before 音 or 声 the row is a heard sound.
    size_t noun = i + 1;
    if (In(rs_[noun], U"おご") && noun + 1 < rs_.size() && IsKanjiRune(rs_[noun + 1])) noun++;
    if (!IsKanjiRune(rs_[noun]) && !(IsKatakanaRune(rs_[noun]) && !In(rs_[noun], U"ーッ"))) return false;
    return !In(rs_[noun], U"音声");
}

// Whether the ono sound m of a state row is the state word the dictionary reads its hiragana
// spelling as (LEX-5900): a word of the dictionary that goes on from it into the text after it
// (がりがりの体 삐쩍 마른, 声ががらがらになった 목이 쉬었다), or its adjectival noun before a
// copula, な or になる (ぺらぺらだ 유창하다, ぺらぺらになった 유창해졌다, びしょびしょになった
// 흠뻑 젖었다).
// Said once as written, without a と or a drawn-out end.
bool SoundText::StateWord(const SoundMatch& m) const {
    if (!m.state || m.intj || !AsWritten(m, f_) || StateManner(m, m.end) > 0) return false;
    const bool predicate = StatePredicate(m);
    if (m.end >= rs_.size() && !predicate) return false;
    const std::string key = StateKey(m);
    const std::string text = key + std::string(Bytes(m.end, std::min(rs_.size(), m.end + 12)));
    bool na = false;
    for (const dict::Candidate& c : snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup).list) {
        if (c.codes == nullptr || (c.user != nullptr && (c.user->kana || c.user->nameLayer))) continue;
        const size_t n = text::RuneCount(c.source);
        if (n > m.keyLen) return true;
        if (n == m.keyLen && c.codes->part.ClassDigit() == '8') na = true;
    }
    // A state word of the dictionary that ends with the mimetic stands wherever it ends (お腹ぺこぺこ
    // 배가 고프다).
    for (size_t b = 1; b <= 4 && b <= m.start; b++) {
        const std::string before = std::string(Bytes(m.start - b, m.start)) + text;
        for (const dict::Candidate& c : snap_.GetWordInfo(before, dict::LookupMode::General, ctx_.lookup).list) {
            if (c.codes == nullptr || (c.user != nullptr && (c.user->kana || c.user->nameLayer))) continue;
            if (text::RuneCount(c.source) == b + m.keyLen && c.codes->part.ClassDigit() == '8') return true;
        }
    }
    if (!na) return false;
    if (predicate || In(rs_[m.end], U"だでじな")) return true;
    // Its に before なる, or at the end of a clause whose なる or する is left unsaid (タオルがカチカチに).
    return rs_[m.end] == U'に' && (m.end + 1 == rs_.size() || In(rs_[m.end + 1], U"な。！？!?」』）)＞>"));
}

// Whether the state mimetic m said as written stands as the predicate that closes its clause after
// a word or particle (席はガラガラ。 자리는 텅 비어 있다, 「もうびしょびしょ」 이제 흠뻑 젖어 있어): the end
// of the text, a full stop, ！, ？ or a closing bracket follows. At the start of an utterance or
// before a pause it is a sound (「ガラガラ」, 戸がガラガラ……; LEX-5904).
bool SoundText::StatePredicate(const SoundMatch& m) const {
    if (!m.state || m.intj || !AsWritten(m, f_) || m.start == 0) return false;
    const char32_t prev = rs_[m.start - 1];
    if (!IsHiraganaRune(prev) && !IsKanjiRune(prev)) return false;
    return m.end == rs_.size() || In(rs_[m.end], U"。！？!?」』）)");
}

// The hiragana spelling of the key of the state mimetic m, which the dictionary reads.
std::string SoundText::StateKey(const SoundMatch& m) const {
    std::u32string hira(m.key);
    for (char32_t& c : hira) {
        if (c >= U'ァ' && c <= U'ヶ') c -= 0x60;
    }
    return EncodeText(hira);
}

// The start of the verb after the に at i that a state mimetic m is the manner of, which drops
// the に (びしょびしょに濡れた 흠뻑 젖었다), or 0: a verb in kanji or in hiragana other than
// なる and する, the mimetic said once as written.
size_t SoundText::StateManner(const SoundMatch& m, size_t i) const {
    if (!m.state || m.intj || !AsWritten(m, f_) || i != m.end || i + 1 >= rs_.size() || rs_[i] != U'に') return 0;
    if (In(rs_[i + 1], U"なしすさせ")) return 0;
    return StartsConjugatedVerb(i + 1, true) ? i + 1 : 0;
}

// The end of the quoting form at character i (sound.quoting: という) that describes the word in
// kanji or katakana after a sound (カタカタという音 달각달각하는 소리, ドンという衝撃 쾅 하는 충격),
// or 0.
size_t SoundText::QuotingAt(size_t i) const {
    const size_t end = Quoting(i);
    if (end == 0 || end >= rs_.size()) return 0;
    return IsKanjiRune(rs_[end]) || (IsKatakanaRune(rs_[end]) && !Lengthens(rs_[end], rs_[end - 1])) ? end : 0;
}

// The end of the member of sound.quoting at character i, or 0.
size_t SoundText::Quoting(size_t i) const {
    if (i >= rs_.size()) return 0;
    const std::string_view at = text_.substr(offsets_[i]);
    const size_t n = dict::StartsWithMember(HDTRANS_CLASS("sound.quoting"), at);
    if (n == 0) return 0;
    size_t end = i;
    while (end < rs_.size() && offsets_[end] < offsets_[i] + n) end++;
    return end;
}

// Whether a space goes between a sound and rs[i]: a kanji, katakana after hiragana, or
// kana that start a verb other than する or the quoting form (sound.quoting: カタカタという。
// 달각달각이라고 한다), or follow a dropped と or て.
bool SoundText::Spaced(size_t i) const {
    const std::u32string_view rs = rs_;
    if (i >= rs.size() || Quoting(i) > 0) return false;
    if (IsKanjiRune(rs[i]) || (IsKatakanaRune(rs[i]) && IsHiraganaRune(rs[i - 1]))) return true;
    // A し or さ said with a small ゃ, ゅ or ょ starts no form of する (ペラペラしゃべる 유창하게 말하다).
    if (!IsKana(rs[i]) || (In(rs[i], kSuruKana) && !(i + 1 < rs.size() && In(rs[i + 1], U"ゃゅょ")))) return false;
    // The に of a result before なる is the 가 of 되다 on the sound (クタクタになった 녹초가 되었다).
    if (rs[i] == U'に' && i + 2 < rs.size() && rs[i + 1] == U'な' && In(rs[i + 2], U"るっらりれろ")) return false;
    if (In(rs[i - 1], U"とて")) return true;
    return IsHiraganaRune(rs[i]) && StartsVerb(i);
}

// Whether the longest dictionary word at character i is a verb. Of the kana spellings only the verbs
// count, which the word stage reads after a sound in Hangul (폴짝폴짝 뛴다 for ぴょんぴょんはねる; LEX-5830).
bool SoundText::StartsVerb(size_t i) const {
    const dict::Candidates rd =
        snap_.GetWordInfo(Bytes(i, std::min(rs_.size(), i + 24)), dict::LookupMode::General, ctx_.lookup);
    size_t longest = 0;
    bool verb = false;
    for (const dict::Candidate& c : rd.list) {
        const bool isVerb = c.codes != nullptr && !c.codes->part.Empty() && c.codes->part.Tag() == 'M';
        if (c.user != nullptr && c.user->kana && !isVerb) continue;
        if (c.source.size() > longest) {
            longest = c.source.size();
            verb = isVerb;
        } else if (c.source.size() == longest && isVerb) {
            verb = true;
        }
    }
    return verb && longest > offsets_[i + 1] - offsets_[i];
}

// Whether an adjective that is no adverb starts at character i: a dictionary stem of an i-adjective
// before い, か, け or the negative くない, or of an adjectival noun before な, だ, で or no kana (甘い,
// 柔らかかった, 甘くない, 滑らかな; not 優しく or 甘くなる).
bool SoundText::StartsAdjective(size_t i) const {
    const dict::Candidates rd =
        snap_.GetWordInfo(Bytes(i, std::min(rs_.size(), i + 24)), dict::LookupMode::General, ctx_.lookup);
    for (const dict::Candidate& c : rd.list) {
        if ((c.user != nullptr && c.user->kana) || c.codes == nullptr || c.codes->part.Empty()) continue;
        const size_t after = i + text::RuneCount(c.source);
        const char digit = c.codes->part.ClassDigit();
        if (after >= rs_.size() || !IsKana(rs_[after])) {
            if (digit == '8') return true;
            continue;
        }
        if ((digit == '7' && In(rs_[after], U"いかけ")) || (digit == '8' && In(rs_[after], U"なだで"))) return true;
        // The negative くない, くなかった of an i-adjective, not the くなる of a change.
        if (digit == '7' && rs_[after] == U'く' && after + 2 < rs_.size() && rs_[after + 1] == U'な' &&
            In(rs_[after + 2], U"いかく")) {
            return true;
        }
    }
    return false;
}

// Whether a verb conjugates at character i: the text there starts with no particle, and the longest
// dictionary key there is a verb stem, of one character or more, with kana that are no particle after
// it (膨らむ, 焼く, 笑って; not 光が, 締め付けに, 熱。).
bool SoundText::StartsConjugatedVerb(size_t i, bool te) const {
    if (i >= rs_.size() || In(rs_[i], kParticles) || In(rs_[i], U"だじ")) return false;
    const dict::Candidates rd =
        snap_.GetWordInfo(Bytes(i, std::min(rs_.size(), i + 24)), dict::LookupMode::General, ctx_.lookup);
    size_t longest = 0;
    bool verb = false;
    for (const dict::Candidate& c : rd.list) {
        if (c.user != nullptr && c.user->kana) continue;
        const bool isVerb = c.codes != nullptr && !c.codes->part.Empty() && c.codes->part.Tag() == 'M';
        const size_t n = text::RuneCount(c.source);
        if (n > longest) {
            longest = n;
            verb = isVerb;
        } else if (n == longest && isVerb) {
            verb = true;
        }
    }
    const size_t after = i + longest;
    // With te, the て or で of the te form also goes on from the stem (濡れて, 痩せている).
    return verb && after < rs_.size() && IsHiraganaRune(rs_[after]) && (!In(rs_[after], kParticles) || (te && In(rs_[after], U"てで")));
}

// The length in characters of the longest dictionary key at character p, at least 1.
size_t SoundText::WordLen(size_t p) const {
    size_t base = 0, user = 0, name = 0;
    LongestKeys(p, base, user, name);
    return std::max({base, user, name, size_t{1}});
}

// WordLen of the word the text goes on with at character p, where the ending of an end row
// counts only where the sentence may end after it, not before kana or a kanji that go on
// (関連でちょこっと: で, not the でち of 朝でち).
size_t SoundText::RunningWordLen(size_t p) const {
    size_t base = 0, user = 0, name = 0, ending = 0;
    LongestKeys(p, base, user, name, false, &ending);
    const size_t words = std::max({base, user, name, size_t{1}});
    const size_t all = std::max(words, ending);
    return words < all && GoesOnAt(p + all) ? words : all;
}

// Whether the sentence goes on at character e: a kanji, or a kana that does not draw out the
// one before it, follows.
bool SoundText::GoesOnAt(size_t e) const {
    return e > 0 && e < rs_.size() &&
           (IsKanjiRune(rs_[e]) || (IsKana(rs_[e]) && VowelOf(f_[e]) >= 0 && !Lengthens(f_[e], f_[e - 1])));
}

// The length of the と, or the て of って, that makes an ono row ending at character i
// an adverb, or 0: the particle must not start a longer word (とても) that reaches at
// least as far as the word after it (とお of とお尻 does not), nor join two sounds
// (ドキドキとワクワク); before another katakana word it stays adverbial (スタスタとベッドから).
// A と before a form of する is dropped even where a key such as としてい starts with it
// (トロンとしていた 몽롱했다).
size_t SoundText::Adverbial(size_t i) const {
    const std::u32string_view rs = rs_;
    if (i >= rs.size()) return 0;
    if (SoundMatch next; i + 1 < rs.size() && IsKatakanaRune(rs[i + 1]) && MatchAt(i + 1, next)) return 0;
    if (rs[i] != U'と' && !(rs[i] == U'て' && (rs[i - 1] == U'っ' || rs[i - 1] == U'ッ'))) return 0;
    if (rs[i] == U'て' && NamedAfterTte(i + 1) != TteNamed::None) return 0;
    if (rs[i] == U'と' && i + 1 < rs.size() && In(rs[i + 1], kSuruKana)) return 1;
    return StartsLongerWord(i) ? 0 : 1;
}

// How the って that ends before character i names or asks about the sound before it rather than
// saying how something is done (TteNamed::None where it is the adverb):
// - a noun of sound.tte-named starts there: the sound stage writes (이)라는 (TteNamed::Noun: ドキドキって音
//   두근두근이라는 소리, ドキドキって言葉の意味 두근두근이라는 말의 뜻), but the nominalizer の takes the って to the
//   later stages, which read it (TteNamed::Quoted: シャキってのが 아삭이라는 것이);
// - a word of sound.tte-called starts there (TteNamed::Called), the question word 何 or a verb of calling (ペコってなんですか
//   꾸벅이 뭡니까, ドキドキって呼んでる), which the later stages read after the Korean.
// Not where a dictionary word of any part of speech or a name starts there and runs past the member,
// but for a noun before a particle (ゴーンって響き渡った, ぐしゃぐしゃって何か踏んだ, ポンってなにげなく, ぎゅって音羽を), where the word in kanji
// heads a longer one (意味不明, 何度, ヤツオ), where hiragana other than a particle or だ goes on from a
// noun that ends in hiragana, the stem of a longer word (ドキドキって感じちゃう, ゴーンって響きわたった), or where a noun of
// sound.tte-noise takes を: the noise the sound makes (ガタンって音を鳴らした 덜컹 소리를 울렸다, ぎゃーって声を上げた).
// The question word followed by a copula form of sound.tte-asked-copula asks whatever word starts there
// (ドキドキってなんだろう), but not the indefinite of sound.tte-asked-indefinite (ふわってなんだか); a bare
// question word of sound.tte-asked asks only where the question ends after it (ドキドキって何？, not
// ガタガタってなにやってるの？).
SoundText::TteNamed SoundText::NamedAfterTte(size_t i) const {
    if (i >= rs_.size()) return TteNamed::None;
    const std::string_view at = text_.substr(offsets_[i]);
    const size_t nounBytes = dict::StartsWithMember(HDTRANS_CLASS("sound.tte-named"), at);
    const size_t n = std::max(nounBytes, dict::StartsWithMember(HDTRANS_CLASS("sound.tte-called"), at));
    if (n == 0) return TteNamed::None;
    const bool noun = nounBytes == n;
    const size_t member = text::RuneCount(at.substr(0, n));
    const size_t after = i + member;
    // A kanji after a word in kanji, or katakana after one in katakana, makes it the head of a longer
    // word or of a name (意味不明, 何度, ヤツオ).
    if (after < rs_.size() && ((IsKanjiRune(rs_[after]) && IsKanjiRune(rs_[after - 1])) ||
                               (IsKatakanaRune(rs_[after]) && IsKatakanaRune(rs_[after - 1]) && !Lengthens(rs_[after], rs_[after - 1])))) {
        return TteNamed::None;
    }
    if (noun && after < rs_.size() && rs_[after] == U'を' && dict::StartsWithMember(HDTRANS_CLASS("sound.tte-noise"), at) == n) {
        return TteNamed::None;
    }
    // A member noun that ends in hiragana, a verb's stem form (響き, 感じ), is the stem of a longer word
    // where hiragana other than a particle or だ goes on from it (ゴーンって響きわたった, ドキドキって
    // 感じちゃう); a noun in kanji (もふもふって意味わかる？) or one that ends in a particle (のが) is not.
    if (noun && after < rs_.size() && IsHiraganaRune(rs_[after]) && rs_[after] != U'だ' &&
        (rs_[after] == U'て' || !In(rs_[after], kParticles)) && IsHiraganaRune(rs_[after - 1]) &&
        !In(rs_[after - 1], kParticles)) {
        return TteNamed::None;
    }
    // The question word goes on in a copula form: that is the question itself, whatever dictionary
    // word starts there (なんだろう, なんだっけ, なんです？, 何なんだ), but not where the form makes an
    // indefinite (なんだか).
    if (!noun && after < rs_.size()) {
        const std::string_view rest = text_.substr(offsets_[after]);
        if (dict::StartsWithMember(HDTRANS_CLASS("sound.tte-asked-copula"), rest) > 0 &&
            dict::StartsWithMember(HDTRANS_CLASS("sound.tte-asked-indefinite"), rest) == 0) {
            return TteNamed::Called;
        }
        // A bare question word (sound.tte-asked) asks about the sound only where the question ends
        // there: at the end, before a sentence mark or a closing bracket, or before の; before a verb or
        // を it is the verb's object (ガタガタってなにやってるの？, ドンって何してるの？).
        if (dict::StartsWithMember(HDTRANS_CLASS("sound.tte-asked"), at) == n &&
            !In(rs_[after], U"？！。…‥?!」』）)の")) {
            return TteNamed::None;
        }
    }
    for (const dict::Candidate& c : snap_.GetWordInfo(Bytes(i, std::min(rs_.size(), i + 24)), dict::LookupMode::General, ctx_.lookup).list) {
        const size_t len = text::RuneCount(c.source);
        const bool verb = c.codes != nullptr && !c.codes->part.Empty() && c.codes->part.Tag() == 'M';
        const bool name = c.user != nullptr && c.user->nameLayer;
        // A noun before a particle and a verb, or before the copula, is a word of its own where a set
        // phrase goes on from it (音がする, 声が聞こえる, やつだ; not 声もなく or a name); a set phrase
        // in を is the noise rule above. A verb of calling goes on in its own stems (呼ばれ, 呼んで).
        if (len > member && !name && noun && after < rs_.size() &&
            (rs_[after] == U'だ' || (verb && In(rs_[after], kParticles)))) {
            continue;
        }
        if (len > member && !name && !noun && verb) continue;
        if (len > member) return TteNamed::None;
    }
    if (!noun) return TteNamed::Called;
    return rs_[i] == U'の' ? TteNamed::Quoted : TteNamed::Noun;
}

// Whether a dictionary word of two or more characters starts at the particle at character
// i and reaches at least as far as the word after the particle (とても, but not とお of とお尻).
bool SoundText::StartsLongerWord(size_t i) const {
    if (i + 1 >= rs_.size() || !IsJapaneseRune(rs_[i + 1])) return false;
    size_t base = 0, user = 0, name = 0;
    LongestKeys(i, base, user, name);
    if (base <= 1) return false;
    size_t nextBase = 0, nextUser = 0, nextName = 0;
    LongestKeys(i + 1, nextBase, nextUser, nextName);
    return base >= 1 + std::max(nextBase, nextUser);
}

// The character after the と that a sound ending at character i takes across a pause: a
// run of 、 ！ ？ or an ellipsis, spaces, then と that starts no longer word (ぱさり、と
// 툭, 하고; ダンッ！　と 쾅! 하고; but not うん、とても or ふふ、という) and is followed by
// neither another と nor, after an ellipsis, a pause, which make it a stutter or a filler
// (うわ！ ととと, やっ……と、 ううう……と、), nor by a form of する (ぎゅっ、として), and that
// starts no stutter (ひいい！？　と、とと、溶ける); 0 otherwise.
size_t SoundText::PausedTo(size_t i) const {
    const std::u32string_view rs = rs_;
    size_t j = i;
    while (j < rs.size() && In(rs[j], U"、，！!？?…‥")) j++;
    if (j == i) return 0;
    while (j < rs.size() && text::IsSpace(rs[j])) j++;
    if (j >= rs.size() || rs[j] != U'と') return 0;
    if (j + 1 < rs.size() && (In(rs[j + 1], U"とトしすさせ") ||
                              (In(rs[j + 1], U"、，…‥") && rs.substr(i, j - i).find_first_of(U"…‥") != std::u32string_view::npos))) {
        return 0;
    }
    // A と that starts a stutter is the first sound of the next word (と、とと、溶ける).
    std::vector<StutterPiece> pieces;
    if (Stutter(j, pieces) > 0) return 0;
    return StartsLongerWord(j) ? 0 : j + 1;
}

// The character after the と that quotes the interjection m, whose chain starts at character p,
// right after it: a と that starts no longer word, before no other と, form of する or pause, with
// a word of sound.quoted-by (笑, 叫, 頷) after it in its clause within eight characters
// (ふふふと笑った 후후후 하고 웃었다, がははと豪快に笑い 가하하 하고 호쾌하게 웃어); 0 otherwise, and
// where a dictionary word read from p takes the と (うんと, はっと).
size_t SoundText::QuotedBy(const SoundMatch& m, size_t p, bool* say) const {
    if (say != nullptr) *say = false;
    const std::u32string_view rs = rs_;
    // と, or って (ヤダって感じる; spec LEX-4825), whose っ a laugh may have taken (あははって笑った).
    const size_t i = m.end > m.start + 1 && m.end + 1 < rs.size() && rs[m.end] == U'て' && rs[m.end - 1] == U'っ' ? m.end - 1 : m.end;
    const bool tte = i + 2 < rs.size() && rs[i] == U'っ' && rs[i + 1] == U'て';
    if (!m.intj || (m.phrase && !m.cry) || m.lead || m.open || i + 1 >= rs.size() || (rs[i] != U'と' && !tte) ||
        (!tte && In(rs[i + 1], U"とトしすさせ、，…‥"))) {
        return 0;
    }
    size_t base = 0, user = 0, name = 0;
    // A verb of saying after って, past a comma (えへへって言われた, うふふっていう笑い方).
    const size_t sayAt = tte ? i + 2 + (In(rs[i + 2], U"、，") ? 1 : 0) : 0;
    const bool saying = tte && sayAt < rs.size() && dict::StartsWithMember(HDTRANS_CLASS("sound.quoted-say"), text_.substr(offsets_[sayAt])) > 0;
    if (tte) {
        if (!EchoLength(m, i)) return 0;
        // って itself is a key; only a longer word that starts with it takes it (ってば), but not
        // from a verb of saying (って言われ).
        size_t nextBase = 0, nextUser = 0, nextName = 0;
        LongestKeys(i, base, user, name);
        LongestKeys(i + 2, nextBase, nextUser, nextName);
        if (!saying && base > 2 && base >= 2 + std::max(nextBase, nextUser)) return 0;
    } else if (StartsLongerWord(i)) {
        return 0;
    }
    LongestKeys(p, base, user, name);
    if (p + std::max(base, user) > i) return 0;
    // Before a verb of saying (sound.quoted-say) って quotes the words, which the later stages read
    // (えへへって言った 에헤헤라고 말했다): say is set and the って is left to them; past a comma the sound
    // stage writes the quote (うふふって、言った 우후후라고, 말했다).
    if (saying) {
        if (say != nullptr) *say = true;
        return sayAt > i + 2 ? i + 2 : i;
    }
    for (size_t k = i + (tte ? 2 : 1); k < rs.size() && k <= i + 8; k++) {
        // A comma right after って keeps the quote (うふふって、笑った 우후후 하고, 웃었다).
        if (tte && k == i + 2 && In(rs[k], U"、，")) continue;
        if (In(rs[k], U"、，。．！？!?…‥「」『』（）()\n")) return 0;
        if (k > i + 1 && IsKanjiRune(rs[k]) && IsKanjiRune(rs[k - 1])) continue;  // inside a word (爆笑)
        const std::string_view at = text_.substr(offsets_[k]);
        if (dict::StartsWithMember(HDTRANS_CLASS("sound.quoted-by"), at) > 0) {
            // Xと言わせる is a set phrase (ギャフンと言わせる 꼼짝 못하게 만들다, アッと言わせる).
            // Before a verb of saying further on, the sound stage writes the quote (えへへって小さく言った
            // 에헤헤라고 작게 말했다).
            if (tte && dict::StartsWithMember(HDTRANS_CLASS("sound.quoted-say"), at) > 0) {
                if (say != nullptr) *say = true;
                return i + 2;
            }
            return at.starts_with("言わせ") || at.starts_with("いわせ") ? 0 : i + (tte ? 2 : 1);
        }
    }
    return 0;
}

// Whether a person's name of the name layer starts at character p whose Korean starts with the
// sound of mora, in katakana (拓也 타쿠야 after タ, 健太 켄타 after ケ): the same first consonant,
// voiced or not, and vowel; the name is the longest word that starts at p.
bool SoundText::NameSoundsLike(size_t p, std::u32string_view mora) const {
    const std::u32string heard = DecodeText(ReadKana(EncodeText(mora)));
    if (heard.empty() || heard[0] < text::kBase || heard[0] > text::kLast) return false;
    // The plain and aspirated first consonants count as one (가 카, 다 타, 바 파, 자 차).
    const auto onset = [](char32_t syllable) {
        const int lead = static_cast<int>(syllable - text::kBase) / 588;
        constexpr int kPlain[19] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 12, 0, 3, 7, 18};
        return kPlain[lead] * 21 + static_cast<int>(syllable - text::kBase) % 588 / 28;
    };
    const size_t end = std::min(rs_.size(), p + 24);
    size_t name = 0, other = 0;
    for (const dict::Candidate& c : snap_.GetWordInfo(Bytes(p, end), dict::LookupMode::General, ctx_.lookup).list) {
        if (c.user != nullptr && (c.user->kana || c.user->end)) continue;
        const size_t n = text::RuneCount(c.source);
        const bool person = (c.user != nullptr && c.user->nameLayer) || (c.codes != nullptr && c.codes->sem.Contains("QPN"));
        if (!person) {
            other = std::max(other, n);
            continue;
        }
        if (c.target.empty()) continue;
        const char32_t first = text::DecodeRune(c.target).cp;
        if (first >= text::kBase && first <= text::kLast && onset(first) == onset(heard[0])) name = std::max(name, n);
    }
    return name > 0 && name >= other;
}

// Whether the sound m, before the って at character i, may take it: three kana or more before
// the って, or a laugh of one kana other than a vowel said twice (ふふって, ははって; not the ああ of
// こうやって、ああって); a sound of one or two kana other than that may be a verb's te form (はいって,
// いやって言った, ふって, やって).
bool SoundText::EchoLength(const SoundMatch& m, size_t i) const {
    return i >= m.start + 3 || (i == m.start + 2 && f_[m.start] == f_[m.start + 1] && !In(f_[m.start], U"アイウエオ"));
}

// The character after the って that echoes the interjection m, whose chain starts at character p,
// right after it (its っ may be the laugh's own: うふふって): before the end of the text, a pause, a
// closing bracket or a word of sound.echoed-by (うふふって…… 우후후라니……, えへへって何 에헤헤라니 뭐), where the sound is said
// back; 0 otherwise, where a longer word takes the って (ってば), or where a dictionary word read from p
// takes it.
size_t SoundText::EchoedBy(const SoundMatch& m, size_t p) const {
    const std::u32string_view rs = rs_;
    const size_t i = m.end > m.start + 1 && m.end < rs.size() && rs[m.end] == U'て' && rs[m.end - 1] == U'っ' ? m.end - 1 : m.end;
    if (!m.intj || (m.phrase && !m.cry) || m.lead || m.open || !EchoLength(m, i) || i + 1 >= rs.size() || rs[i] != U'っ' || rs[i + 1] != U'て') {
        return 0;
    }
    const size_t after = i + 2;
    size_t base = 0, user = 0, name = 0, nextBase = 0, nextUser = 0, nextName = 0;
    LongestKeys(i, base, user, name);
    if (after < rs.size()) LongestKeys(after, nextBase, nextUser, nextName);
    if (base > 2 && base >= 2 + std::max(nextBase, nextUser)) return 0;
    LongestKeys(p, base, user, name);
    if (p + std::max(base, user) > i) return 0;
    if (after == rs.size() || In(rs[after], U"、，。．！？!?…‥」』）)\n")) return after;
    return dict::StartsWithMember(HDTRANS_CLASS("sound.echoed-by"), text_.substr(offsets_[after])) > 0 ? after : 0;
}

// The end of the stutter at character p and its pieces, or 0: a kana syllable (with
// small ゃゅょ and ッ, but not a sound of sound.tsv such as あっ; phrases.tsv words such
// as おっ stutter; a small vowel stutters its plain vowel, ぃ――いや) at the start of a
// phrase, then a separator, repeated, then longer pieces that each begin the next (see
// the loops), before a word that starts with the same kana (but not で、 or じゃ、) or with
// a kanji that is no numeral (not for sound.stutter-alone, see there, unless the word's reading
// starts with the syllable; after a dash not for a sigh; any of these when the syllable
// is said twice; with ッ not for kSoundsBeforeKanji:
// えっ……本当); or a syllable with ッ directly before a kanji, unless kSoundsBeforeKanji
// holds it, with the separator 、.
// The separator after a stutter piece as StutterSeparator reads it, with one half-width space after
// it when it is a comma or kana follows the space (わ、 私は, どっ.. どうしよう 어.. 어떻게 하지); a full-width space keeps
// spaced copies apart (お　お…　俺), and after an ellipsis before a kanji word the kana cannot be compared.
size_t SpacedStutterSeparator(std::u32string_view rs, size_t i) {
    size_t n = StutterSeparator(rs, i);
    if (n == 0) return 0;
    // One space only; a run of them separates columns.
    const size_t sp = i + n;
    if (sp + 1 < rs.size() && rs[sp] == U' ' && rs[sp + 1] != U' ' &&
        (In(rs[i], U"、，") || IsHiraganaRune(rs[sp + 1]) || IsKatakanaRune(rs[sp + 1]))) {
        n++;
    }
    return n;
}

size_t SoundText::Stutter(size_t p, std::vector<StutterPiece>& pieces) const {
    const std::u32string_view rs = rs_, f = f_;
    pieces.clear();
    if (p > 0 && !text::IsSpace(rs[p - 1]) && !In(rs[p - 1], U"「『（(“‘〈《【。、，！？!?…‥―─—")) return 0;
    if ((!IsHiraganaRune(rs[p]) && !IsKatakanaRune(rs[p])) || In(f[p], U"ッンーャュョ")) return 0;
    // が that opens a line, not an utterance, is the conjunction (　が……本当に; 「が、頑張る」),
    // unless it is said again (が、が、頑張ります).
    if (rs[p] == U'が') {
        size_t q = p;
        while (q > 0 && In(rs[q - 1], U" 　")) q--;
        const size_t k = SpacedStutterSeparator(rs, p + 1);
        const bool again = k != 0 && p + 1 + k < rs.size() && rs[p + 1 + k] == U'が';
        if ((q == 0 || rs[q - 1] == U'\n') && !again) return 0;
    }
    // A small vowel or ゎ stutters only the plain kana that starts the word (ぃ――いや, ゎ、わたし).
    const char32_t smallOf = In(f[p], U"ァィゥェォ") ? PlainVowel(f[p]) : f[p] == U'ヮ' ? U'ワ' : 0;
    size_t n = 1;
    if (p + n < rs.size() && In(f[p + n], U"ャュョ")) n++;
    // A small vowel makes one syllable with the kana where loanwords write one: after a kana in u (ふぁ, うぃ,
    // つぁ), テ or デ before ィ or ュ (てぃ), ト or ド before ゥ, a kana in i before ェ (しぇ, ちぇ). After
    // other kana it draws out a sound (おぅ, もぅ, あぅ, えぃ).
    if (n == 1 && smallOf == 0 && p + n < rs.size() && In(f[p + n], U"ァィゥェォ") && !Lengthens(f[p + n], f[p])) {
        const char32_t small = f[p + n];
        const int vowel = VowelOf(f[p]);
        if (vowel == 2 || (In(f[p], U"テデ") && In(small, U"ィュ")) || (In(f[p], U"トド") && small == U'ゥ') ||
            (vowel == 1 && small == U'ェ')) {
            n++;
        }
    }
    const bool smallVowel = n == 2 && In(f[p + 1], U"ァィゥェォ");
    if (p + n < rs.size() && f[p + n] == U'ッ') n++;
    if (f[p + n - 1] == U'ッ' && p + n < rs.size() && IsKanjiRune(rs[p + n]) && !In(f[p], kSoundsBeforeKanji)) {
        pieces.push_back({U" "});  // the source writes no comma there (ちょっ待て 기 기다려)
        return p + n;
    }
    const std::u32string_view x = f.substr(p, n);
    // A sound of two or more kana says itself (あっ、), but a lead row may start the word it
    // stutters (ちょ、ちょっと).
    const auto rows = SoundRows(x[0], ctx_.extraBuiltin);
    if (n > 1 && std::any_of(rows.begin(), rows.end(), [&](const SoundRow& s) { return s.key == x && !s.phrase && !s.lead; })) {
        // A syllable with a small vowel said again before a longer word it starts stutters that
        // word (ふぁ、ファイト 파, 파이팅; ふぁ、ふぁいと, a loanword in hiragana), not a sound said twice (ふぁ、ふぁ).
        const size_t k = SpacedStutterSeparator(rs, p + n);
        if (!smallVowel || k == 0 || p + n + k >= rs.size() || f.substr(p + n + k, n) != x) return 0;
        if (std::max(WordLen(p + n + k), internal::HiraganaLoanwordLen(rs, p + n + k, ctx_, snap_)) <= n) return 0;
    }
    // A syllable said three or more times straight into the word it starts (つつつついに,
    // どどどどうしよう, ぼぼぼボク) or before a word in kanji (けけけ圭一): a piece without a
    // separator for each repeat, unless a word reads the run or a sound reads it before a
    // kanji or past it (むむむ, ははは笑う, くくくっ). A vowel said again is a cry (えええ).
    if (n == 1 && smallOf == 0 && !In(f[p], U"アイウエオ")) {
        size_t m = 1;
        while (p + m < rs.size() && f[p + m] == f[p] && IsKana(rs[p + m])) m++;
        if (m >= 3 && p + m < rs.size()) {
            const bool kanji = IsKanjiRune(rs[p + m]) && !NumeralRune(rs[p + m]);
            const size_t start = kanji ? p + m : p + m - 1;
            SoundMatch sound;
            const bool heard = MatchAt(p, sound) && (kanji || sound.end > p + m);
            if (!heard && !WordAt(p, m) && (kanji || start + WordLen(start) > p + m)) {
                pieces.assign(start - p, StutterPiece{});
                return start;
            }
        }
    }
    // A ～ or 〜 run separates a syllable said again only before a word that starts with it: a
    // word of more than the syllable that starts with its kana (そ～そんな 그~그런, う～うそ, お～お前),
    // or a word in kanji whose reading it starts: a person's name by the sound of its Korean
    // (た～拓也 타~타쿠야), another word by sound.stutter-head (き～君 너~너), as the dictionary keeps
    // no reading of other words; a drawn syllable before another word stays a sound (あ～あ, お～い).
    const auto tildeSeparator = [&](size_t j) -> size_t {
        size_t e = j;
        while (e < rs.size() && In(rs[e], U"～〜")) e++;
        if (e == j || e >= rs.size() || smallOf != 0) return 0;
        // The interjections drawn out before a kana word are a cry (あ～あいつか 아~저 녀석인가).
        if (f.substr(e, n) == x && WordLen(e) > n && !dict::InClass(HDTRANS_CLASS("sound.stutter-interjection"), EncodeText(x))) {
            // A vowel drawn into the same vowel and a sentence particle is a word stretched (い～いね
            // いいね 좋네, い～いよ), not a stutter of a word (い～いいよ 조~좋아).
            if (In(x[0], U"アイウエオ")) {
                const size_t q = e + n;
                const size_t particle = q < rs.size() ? dict::StartsWithMember(HDTRANS_CLASS("particle.final-after-past"), text_.substr(offsets_[q])) : 0;
                const size_t after = q + (particle > 0 ? text::RuneCount(text_.substr(offsets_[q], particle)) : 0);
                if (particle > 0 && (after >= rs.size() || !IsHiraganaRune(rs[after]) || In(rs[after], U"ーっ～ねよな") || Lengthens(f[after], f[after - 1]))) return 0;
            }
            return e - j;
        }
        if (IsKanjiRune(rs[e]) && (StutterHeadMora(rs, e, true) == x || NameSoundsLike(e, x))) return e - j;
        return 0;
    };
    size_t i = p;
    // A syllable said twice before a separator and a longer kana word that starts with it once (だだ、だって
    // 그그, 그래도; むむ、むりです): the first copy is a piece without a separator. A pair that a word reads
    // standing alone (ここ、こう, やや, もも; not the verb stems ささ, そそ) and a sound going on in the word
    // after (はは、ははは) are no stutter; a vowel said twice is a cry (ああ、あれ).
    if (n == 1 && smallOf == 0 && !In(f[p], U"アイウエオ") && p + 2 < rs.size() && f[p + 1] == f[p] && IsKana(rs[p + 1])) {
        const size_t k = SpacedStutterSeparator(rs, p + 2);
        const size_t a = p + 2 + k;
        bool word = false;
        const dict::Candidates rd = snap_.GetWordInfo(Bytes(p, p + 2), dict::LookupMode::General, ctx_.lookup);
        for (const dict::Candidate& c : rd.list) {
            if (text::RuneCount(c.source) != 2 || c.codes == nullptr || (c.user != nullptr && c.user->kana)) continue;
            word = word || !c.codes->part.TagIn("MHPS");
        }
        if (k > 0 && !word && a + 1 < rs.size() && f[a] == f[p] && f[a + 1] != f[p] && IsKana(rs[a + 1]) && WordLen(a) > 1) {
            pieces.push_back({});
            i = p + 1;
        }
    }
    while (f.substr(i, n) == x) {
        size_t k = SpacedStutterSeparator(rs, i + n);
        if (k == 0) k = tildeSeparator(i + n);
        if (k == 0) break;
        pieces.push_back({rs.substr(i + n, k)});
        i += n + k;
    }
    if (pieces.empty() || i >= rs.size()) {
        pieces.clear();
        return 0;
    }
    // Longer pieces that each begin the next (ご、ごめ、ごめんなさい): a piece is up to four
    // kana before a separator. The pieces are taken only as far as each begins the next
    // and the last begins the kana word after it, so a piece is never read as a word of
    // its own; a piece that does not chain is the word itself (わ、わ、わたし……).
    std::vector<std::pair<size_t, size_t>> longer;  // start and length of each longer piece
    for (size_t j = i; j < rs.size() && f.substr(j, n) == x;) {
        size_t e = j + n;
        while (e < rs.size() && e - j < 4 && IsKana(rs[e]) && SpacedStutterSeparator(rs, e) == 0) e++;
        const size_t k = SpacedStutterSeparator(rs, e);
        if (k == 0 || e == j + n) break;
        longer.push_back({j, e - j});
        j = e + k;
    }
    // The kana word at character a.
    const auto kanaWord = [&](size_t a) {
        size_t z = a;
        while (z < rs.size() && IsKana(rs[z])) z++;
        return f.substr(a, z - a);
    };
    while (!longer.empty()) {
        const auto& [lastStart, lastLength] = longer.back();
        const size_t after = lastStart + lastLength + SpacedStutterSeparator(rs, lastStart + lastLength);
        const std::u32string_view word = kanaWord(after);
        // The word without its lengthening, and without an ending the dictionary does not
        // hold in the word (すきです: すき). A word said again is no piece of it
        // (おのれ、おのれぇーっ; すき、すきです).
        std::u32string_view stem = word;
        while (!stem.empty() && In(stem.back(), U"ァィゥェォッー～")) stem.remove_suffix(1);
        size_t base = 0, user = 0, name = 0;
        LongestKeys(after, base, user, name);
        if (const size_t key = std::max(base, user); key > lastLength && key < stem.size()) stem = stem.substr(0, key);
        bool chained = stem.size() > lastLength && word.starts_with(f.substr(lastStart, lastLength));
        for (size_t k = 0; chained && k + 1 < longer.size(); k++) {
            const std::u32string_view next = f.substr(longer[k + 1].first, longer[k + 1].second);
            chained = next.size() > longer[k].second && next.starts_with(f.substr(longer[k].first, longer[k].second));
        }
        if (chained) {
            for (const auto& [start, length] : longer) {
                const size_t e = start + length;
                pieces.push_back({rs.substr(e, SpacedStutterSeparator(rs, e)), length, stem.size()});
            }
            return after;
        }
        longer.pop_back();
    }
    // Before a kanji word the kana cannot be compared: a speaker who starts the word again
    // after a restart (、 or a dash) says a piece of two kana at most (ち、ちが、違う), so the
    // piece is never translated. A dictionary word, a sound or a demonstrative says
    // something of its own (お、おい、魅; あ、あれ、何), and a pause after
    // a word keeps the word (そ、そんな……嘘).
    for (size_t j = i; j < rs.size() && f.substr(j, n) == x;) {
        size_t e = j + n;
        while (e < rs.size() && e - j < 4 && IsKana(rs[e]) && SpacedStutterSeparator(rs, e) == 0) e++;
        const size_t k = SpacedStutterSeparator(rs, e);
        if (k == 0 || e == j + n || e - j > 2 || !In(rs[e], U"、，―─—") || e + k >= rs.size() ||
            !IsKanjiRune(rs[e + k]) || NumeralRune(rs[e + k])) {
            break;
        }
        const std::u32string_view piece = f.substr(j, e - j);
        bool word = IsSoundKey(piece, ctx_.extraBuiltin) || WordAt(j, e - j);
        for (const std::u32string_view w : kStandalonePieces) word = word || w == piece;
        if (word) break;
        pieces.push_back({rs.substr(e, k)});
        j = e + k;
        i = j;
    }
    std::u32string_view bare = x;
    if (bare.ends_with(U'ッ')) bare.remove_suffix(1);
    const std::string bareText = EncodeText(bare);
    bool notStutter = dict::InClass(HDTRANS_CLASS("sound.stutter-alone"), bareText);
    size_t q = p;
    while (q > 0 && text::IsSpace(rs[q - 1])) q--;
    const bool conjunction =
        x == bare && (q == 0 || rs[q - 1] == U'\n') && dict::InClass(HDTRANS_CLASS("sound.stutter-conjunction"), bareText);
    // Before an ellipsis or a dash the syllables stand alone only where they open an utterance
    // (あ……先輩; but 司令、さ…頑張って), and the particles not even there; the interjections
    // stand alone anywhere.
    if (!dict::InClass(HDTRANS_CLASS("mark.comma"), Bytes(p + n, p + n + 1)) && !dict::InClass(HDTRANS_CLASS("sound.stutter-interjection"), bareText) &&
        (!UtteranceStart(p) || (dict::InClass(HDTRANS_CLASS("sound.stutter-particle"), bareText) && !conjunction))) {
        notStutter = false;
    }
    // Before a dash a sigh or groan stands alone too (う――痛い, ふ――危なかった).
    const bool dash = In(rs[p + n], U"―─—");
    if (dash && bare.size() == 1 && In(bare[0], U"ハヒフヘホ")) notStutter = true;
    // A syllable said twice is a stutter whatever it is (さ、さ、最低).
    if (pieces.size() > 1) notStutter = false;
    // The syllable said once is a stutter of a word whose reading it starts (ま、待って
    // 기, 기다려; お……俺は), but not as the conjunction.
    if (notStutter && x == bare && !conjunction && i < rs.size() && IsKanjiRune(rs[i]) &&
        StutterHeadMora(rs, i, !dict::InClass(HDTRANS_CLASS("mark.comma"), Bytes(p + n, p + n + 1))) == x) {
        notStutter = false;
    }
    // After a ～ it is a stutter of a person's name that sounds as it starts (ま～真琴 마~마코토), but
    // the interjections stay cries (あ～明日か).
    if (notStutter && x == bare && !conjunction && i < rs.size() && IsKanjiRune(rs[i]) && !pieces.empty() &&
        !dict::InClass(HDTRANS_CLASS("sound.stutter-interjection"), bareText) &&
        In(pieces.back().separator[0], U"～〜") && NameSoundsLike(i, x)) {
        notStutter = false;
    }
    // The restore stage copies the next Korean syllable, which a numeral does not give; a word of
    // sound.stutter-head that starts with one gives it (い、一回 하, 한 번).
    if (NumeralRune(rs[i]) &&
        StutterHeadMora(rs, i, !dict::InClass(HDTRANS_CLASS("mark.comma"), Bytes(p + n, p + n + 1))) != x) {
        pieces.clear();
        return 0;
    }
    if (smallOf != 0) {
        if (f[i] == smallOf) return i;
        pieces.clear();
        return 0;
    }
    // で、 and じゃ、 inside a line are the conjunction (それで、でも); opening an utterance
    // before a word they start again they stutter it (で、でも 그, 그래도).
    if (f[i] == f[p] && ((x != U"デ" && x != U"ジャ") || UtteranceStart(p))) return i;
    const bool sound = x.ends_with(U'ッ') && In(f[p], kSoundsBeforeKanji);
    if (IsKanjiRune(rs[i]) && !notStutter && !sound) return i;
    pieces.clear();
    return 0;
}

// The end of the burst at character p, or 0: a syllable, then ハ ヒ フ ヘ or ホ, with ッ
// after either or both (かはっ, だっは, かッハ, げはッ; hiragana, or hiragana and
// katakana), that starts an utterance or follows 、 or an ellipsis and ends before a
// pause, an ellipsis, a dash, ～ or a space, when no dictionary key of two or more
// characters other than an ending or the key of a sound row that is no lead row reaches
// into the second syllable (では, とは).
size_t SoundText::Burst(size_t p) const {
    const std::u32string_view rs = rs_, f = f_;
    if (!(IsHiraganaRune(rs[p]) || IsKatakanaRune(rs[p])) || In(f[p], U"ッンーァィゥェォャュョヮ")) return 0;
    if (!UtteranceStart(p) && !In(rs[p - 1], U"、…‥")) return 0;
    size_t i = p + 1;
    if (i < f.size() && In(f[i], U"ャュョ")) i++;
    const bool tsuBefore = i < f.size() && f[i] == U'ッ';
    if (tsuBefore) i++;
    if (i >= f.size() || !In(f[i], U"ハヒフヘホ")) return 0;
    const size_t second = i++;
    const bool tsuAfter = i < f.size() && f[i] == U'ッ';
    if (tsuAfter) i++;
    if (!tsuBefore && !tsuAfter) return 0;
    if (i < rs.size() && !PauseAt(i) && !In(rs[i], U"…‥―～ 　")) return 0;
    bool hiragana = false;
    for (size_t k = p; k < i; k++) hiragana = hiragana || IsHiraganaRune(rs[k]);
    if (!hiragana) return 0;
    for (size_t k = p; k <= second; k++) {
        const dict::Candidates rd = snap_.GetWordInfo(Bytes(k, i), dict::LookupMode::General, ctx_.lookup);
        for (const dict::Candidate& c : rd.list) {
            const size_t n = text::RuneCount(c.source);
            if (n < 2 || k + n <= second || c.codes == nullptr || c.codes->part.TagIn("SU")) continue;
            const std::u32string key = ToKatakana(DecodeText(c.source));
            const auto rows = SoundRows(key[0], ctx_.extraBuiltin);
            if (std::none_of(rows.begin(), rows.end(), [&](const SoundRow& r) { return r.key == key && !r.phrase && !r.lead; })) {
                return 0;
            }
        }
    }
    return i;
}

// The most syllables before the drawn vowel of a cry.
constexpr size_t kMaxCryHead = 3;

// The kana that may follow a word as a particle or an ending.
constexpr std::u32string_view kGrammarKana = U"ッテタダデルロヨゾゼカナネノワサイクケレバウ";

// Whether the dictionary reads kana (katakana), in hiragana, as words: a key of two or
// more characters or the stem of a verb or adjective, then keys or the kana of particles
// and endings to the end (いやだ, なんでよ, やってるよ, ヤメテヨ; not おり+ゃ, の+わ).
bool SoundText::ReadsAsWords(std::u32string_view kana) const {
    std::u32string h(kana);
    for (char32_t& r : h) {
        if (r >= U'ァ' && r <= U'ヶ') r -= 0x60;
    }
    size_t n0 = 0;  // the length of the first key
    for (size_t k = 0; k < h.size();) {
        const std::string text = EncodeText(std::u32string_view(h).substr(k));
        const dict::Candidates rd = snap_.GetWordInfo(text, dict::LookupMode::General, ctx_.lookup);
        size_t n = 0;
        bool stem = false;
        for (const dict::Candidate& c : rd.list) {
            if (c.user != nullptr && (c.user->kana || c.user->nameLayer)) continue;
            const size_t m = text::RuneCount(c.source);
            const bool s = c.codes != nullptr && !c.codes->part.Empty() && In(static_cast<char32_t>(c.codes->part.Tag()), U"MH");
            if (m > n) {
                n = m;
                stem = s;
            } else if (m == n) {
                stem = stem || s;
            }
        }
        if (k == 0 && n < 2 && !(n == 1 && stem)) return false;
        // A stem of one kana goes on with its ending (や+ってるよ; not ひ+ぃや).
        if (k == 1 && n0 == 1 && !In(kana[k], U"ッテタダデルロレナカケバウクグスツヌブム")) return false;
        if (k == 0) n0 = n;
        if (n == 0) {
            if (!In(kana[k], kGrammarKana)) return false;
            n = 1;
        }
        k += n;
    }
    return true;
}

// The end of a cry at p (see WriteCries) and its Korean, or 0.
size_t SoundText::Cry(size_t p, std::string& korean) const {
    const std::u32string_view rs = rs_, f = f_;
    if (!IsHiraganaRune(rs[p]) || In(f[p], U"ッンーァィゥェォャュョヮ")) return 0;
    if (!UtteranceStart(p) && !In(rs[p - 1], U"、，,…‥─—・♡♥☆★～~")) return 0;
    size_t e = p;
    while (e < rs.size() && (IsHiraganaRune(rs[e]) || IsKatakanaRune(rs[e]))) e++;
    size_t end = e;
    while (e > p && f[e - 1] == U'ー') e--;
    const size_t closing = e;
    while (e > p && f[e - 1] == U'ッ') e--;
    if (e == closing) e = end;  // ー after the vowel without ッ draws it too
    if (end < rs.size() && !PauseAt(end) && !In(rs[end], U"…‥―─—♡♥♪☆★～~ 　")) return 0;
    // The drawn vowel: the kana from h to e each lengthen the kana before h.
    size_t h = e;
    while (h - 1 > p && f[h - 1] != U'ン' && Lengthens(f[h - 1], f[h - 2])) h--;
    if (e - h < 2) return 0;
    size_t syllables = 0;
    for (size_t k = p; k < h; k++) {
        if (!In(f[k], U"ッンーァィゥェォャュョヮ")) syllables++;
    }
    if (syllables > kMaxCryHead) return 0;
    if (syllables > 1) {
        size_t base = 0, user = 0, name = 0;
        LongestKeys(p, base, user, name);
        if (std::max(base, user) >= h - p || ReadsAsWords(f.substr(p, h - p))) return 0;
    }
    std::u32string ko;
    int vowel = -1;      // the Korean vowel of the last syllable
    char32_t last = 0;  // the last kana that is no lengthening
    int added = 0;
    for (size_t k = p; k < e; k++) {
        const char32_t r = f[k];
        if (r == U'ッ' || r == U'ン') {
            if (!ko.empty() && (ko.back() - 0xAC00) % 28 == 0) ko.back() += r == U'ッ' ? 19 : 21;  // ㅅ, ㅇ
            continue;
        }
        if (last != 0 && Lengthens(r, last)) {
            if (k < h || added < kMaxLengthening) ko.push_back(Syllable(11, kLongVowel[vowel], 0));
            if (k >= h) added++;
            continue;
        }
        std::u32string kana(1, r);
        if (k + 1 < e && In(f[k + 1], U"ャュョ")) kana += f[++k];
        if (const char32_t plain = PlainVowel(r); plain != 0) kana = plain;
        std::u32string syllable = DecodeText(text::FromKana(EncodeText(kana), text::Preset::Fan));
        // A cry of the one vowel う is the weak vowel 으 (ううう 으으으).
        if (syllables == 1 && syllable.size() == 1 && BareVowel(syllable[0], kVowelU)) syllable[0] = WeakU(syllable[0]);
        if (syllable.size() != 1 || syllable[0] < 0xAC00 || syllable[0] > 0xD7A3) return 0;
        ko += syllable;
        vowel = static_cast<int>(syllable[0] - 0xAC00) % 588 / 28;
        last = kana.size() == 1 ? kana[0] : kana[1];
    }
    if (e < closing && (ko.back() - 0xAC00) % 28 == 0) {
        ko.back() += static_cast<char32_t>(text::kFinalSiot);
        if (In(f[e - 1], U"ウゥ")) ko.back() = WeakU(ko.back());  // a drawn う closed by っ: はうっ 하읏
    }
    korean = EncodeText(ko);
    return end;
}

// The end of a lone っ or ッ run at p that an utterance holds after nothing but an
// ellipsis or a dash, before a pause, an ellipsis, a dash or the end (……ッ！, ――っ、), or 0:
// a caught breath, written 읏.
size_t SoundText::LoneCatch(size_t p) const {
    const std::u32string_view rs = rs_;
    if (rs[p] != U'っ' && rs[p] != U'ッ') return 0;
    size_t q = p;
    while (q > 0 && In(rs[q - 1], U"…‥―─")) q--;
    if (!UtteranceStart(q)) return 0;
    size_t end = p;
    while (end < rs.size() && (rs[end] == U'っ' || rs[end] == U'ッ')) end++;
    if (end < rs.size() && !In(rs[end], U"、。！？!?…‥」』）―─")) return 0;
    return end;
}

// The Korean of a lone ん, small vowel or hiragana く ぐ や は ひ ふ つ at p that stands between
// punctuation as a voice of its own (んっ、ん、んくっ; ……ぅ……; あっ、く、うぅ; つ……), or "".
std::string_view SoundText::LoneVoice(size_t p) const {
    const std::u32string_view rs = rs_;
    constexpr std::u32string_view kVoices = U"ンァィゥェォくぐやはひふつ";
    constexpr std::string_view kKorean[] = {"응", "아", "이", "으", "에", "오", "크", "그", "야", "하", "히", "후", "읏"};
    size_t v = kVoices.find(f_[p]);
    if (v == std::u32string_view::npos) v = kVoices.find(rs[p]);  // hiragana only
    if (v == std::u32string_view::npos) return {};
    if (p > 0 && !In(rs[p - 1], U"「『（(、，…‥―─—\n！？!?。")) return {};
    if (p + 1 < rs.size() && !In(rs[p + 1], U"、，…‥―─—」』）)！？!?。\n")) return {};
    if (rs[p] == U'は') {
        // The particle after a word and a pause (木曾…は、, 私――は――) or before a closing
        // bracket (「は」).
        size_t q = p;
        while (q > 0 && In(rs[q - 1], U"…‥―─—")) q--;
        if (q < p && q > 0 && (text::IsLetter(rs[q - 1]) || In(rs[q - 1], U"）)」』"))) return {};
        if (p + 1 < rs.size() && In(rs[p + 1], U"」』）)")) return {};
    }
    return kKorean[v];
}

// The Korean of the ono row read by the katakana run [p, end) (or the run with ッ) when the
// run starts an utterance or follows 、 or an ellipsis and an exclamation mark and と or っと
// follow it (ドン！っと 쾅!), where a dictionary word would read it otherwise (ドン 돈); ""
// otherwise.
std::string SoundText::ExclaimedSound(size_t p, size_t end) const {
    const std::u32string_view rs = rs_;
    if (end + 1 >= rs.size() || !In(rs[end], U"！!") || !(UtteranceStart(p) || In(rs[p - 1], U"、…‥"))) return {};
    size_t i = end + 1;
    if (rs[i] == U'っ') i++;
    if (i >= rs.size() || rs[i] != U'と') return {};
    const std::u32string run(std::u32string_view(f_).substr(p, end - p));
    for (const SoundRow& s : SoundRows(f_[p], ctx_.extraBuiltin)) {
        if (!s.intj && !s.phrase && !s.lead && (s.key == run || s.key == run + U"ッ")) return s.korean;
    }
    return {};
}

// The end of the と or っと after the katakana run [p, end) when the run is a mimetic the
// sound lexicon lacks, or 0: a run of two or more characters ending in ッ (ジッと, バキャッと)
// or a unit of two to four characters said twice (メキメキと, ガッシャガッシャと), after a
// character other than katakana, that no dictionary or name-layer key reads whole, before
// と or っと that does not quote (メキメキという) or start する. hiragana is set when a
// dictionary word reads a run ending in ッ with と in hiragana (ジッと じっと), and for a
// unit said twice that is a word (KanaWord: ホラホラと, ネエネエと).
size_t SoundText::MimeticTo(size_t p, size_t end, bool& hiragana) const {
    hiragana = false;
    const std::u32string_view f = f_;
    const size_t n = end - p;
    if (n < 2 || (p > 0 && IsKatakanaRune(rs_[p - 1]))) return 0;
    const bool tsu = f[end - 1] == U'ッ' && f[end - 2] != U'ッ' && f[p] != U'ッ' && f[p] != U'ー';
    const bool doubled = n % 2 == 0 && n / 2 >= 2 && n / 2 <= 4 && f.substr(p, n / 2) == f.substr(p + n / 2, n / 2) &&
                         f[p] != U'ッ' && f[p] != U'ー';
    if (!tsu && !doubled) return 0;
    size_t i = end;
    if (i < rs_.size() && rs_[i] == U'っ') i++;
    if (i >= rs_.size() || rs_[i] != U'と') return 0;
    i++;
    const std::u32string_view rest = std::u32string_view(rs_).substr(i);
    for (const std::u32string_view q : {U"いう", U"いっ", U"言", U"思", U"か", U"は", U"も", U"の"}) {
        if (rest.starts_with(q)) return 0;
    }
    // A word said twice in katakana is that word in hiragana (ホラホラと ほらほらと, イクイクと).
    if (doubled && n == 4 && KanaWord(p)) {
        hiragana = true;
        return i;
    }
    // A key that covers the run, with the と or what follows (ホッと, デカデカと), reads it.
    const dict::Candidates rd =
        snap_.GetWordInfo(Bytes(p, std::min(rs_.size(), i + 4)), dict::LookupMode::General, ctx_.lookup);
    for (const dict::Candidate& c : rd.list) {
        if (text::RuneCount(c.source) >= n) return 0;
    }
    for (const char32_t r : std::u32string_view(rs_).substr(p, end - p)) {
        if (!IsKatakanaRune(r)) return 0;
    }
    std::u32string h(std::u32string_view(rs_).substr(p, i - p));
    for (char32_t& r : h) {
        if (r >= U'ァ' && r <= U'ヶ') r -= 0x60;
    }
    // An adverb with と in hiragana (じっと), but not before する (じっとして); a doubled
    // katakana unit is the sound rather than the hiragana adverb (メキメキと, not めきめきと).
    if (i < rs_.size() && In(rs_[i], kSuruKana)) return 0;
    if (!tsu) return i;
    // The candidates point into the key, so it lives as long as they do.
    const std::string key = EncodeText(h);
    const dict::Candidates kana = snap_.GetWordInfo(key, dict::LookupMode::General, ctx_.lookup);
    for (const dict::Candidate& c : kana.list) {
        if (text::RuneCount(c.source) == i - p) hiragana = true;
    }
    return i;
}

// Whether the two kana at character p (hiragana or katakana) are a word rather than a
// sound, so that the unit said twice repeats the word: a call or discourse word of the
// sound lexicon (a lead row or a phrases.tsv row: ねえ, ほら, こら, いざ) or a verb in the
// dictionary form whose kana stem the dictionary reads by default (XXX: いく 가다; not
// ふる, which has no default).
bool SoundText::KanaWord(size_t p) const {
    const std::u32string_view unit = std::u32string_view(f_).substr(p, 2);
    for (const SoundRow& s : SoundRows(unit[0], ctx_.extraBuiltin)) {
        if (s.key == unit && (s.lead || s.phrase)) return true;
    }
    std::u32string kana(std::u32string_view(rs_).substr(p, 2));
    for (char32_t& r : kana) {
        if (r >= U'ァ' && r <= U'ヶ') r -= 0x60;
    }
    const std::string word = EncodeText(kana);
    const std::string_view stem = std::string_view(word).substr(0, word.size() / 2),
                           ending = std::string_view(word).substr(word.size() / 2);
    const dict::Candidates rd = snap_.GetWordInfo(word, dict::LookupMode::General, ctx_.lookup);
    for (const dict::Candidate& c : rd.list) {
        if (c.source != stem || c.codes == nullptr || c.codes->part.Empty() || c.codes->part.Tag() != 'M') continue;
        if (c.codes->sem.HasCode("XXX") && word::Conjugation(c.codes->part.VerbKind(), 0) == ending) return true;
    }
    return false;
}

// The end of the と or っと after a hiragana mimetic the sound lexicon lacks at character
// p, or 0: a unit of two plain kana said twice (とてとてと, ふるふると) that is no word
// (KanaWord: ねえねえと, いくいくと) and that no dictionary or name-layer key of four or
// more characters reads there, before と or っと that does not quote (ふるふるという) or
// start する.
size_t SoundText::HiraganaMimeticTo(size_t p) const {
    const std::u32string_view rs = rs_, f = f_;
    constexpr size_t n = 4;
    if (p + n >= rs.size()) return 0;
    for (size_t k = p; k < p + n; k++) {
        if (!IsHiraganaRune(rs[k]) || In(rs[k], U"っゃゅょぁぃぅぇぉゎ")) return 0;
    }
    if (f.substr(p, 2) != f.substr(p + 2, 2) || f[p] == f[p + 1]) return 0;
    size_t i = p + n;
    if (rs[i] == U'っ') i++;
    if (i >= rs.size() || rs[i] != U'と') return 0;
    i++;
    const std::u32string_view rest = rs.substr(i);
    for (const std::u32string_view q : {U"いう", U"いっ", U"言", U"思", U"か", U"は", U"も", U"の"}) {
        if (rest.starts_with(q)) return 0;
    }
    if (i < rs.size() && In(rs[i], kSuruKana)) return 0;
    if (KanaWord(p)) return 0;
    const dict::Candidates rd =
        snap_.GetWordInfo(Bytes(p, std::min(rs.size(), i + 4)), dict::LookupMode::General, ctx_.lookup);
    for (const dict::Candidate& c : rd.list) {
        if (text::RuneCount(c.source) >= n) return 0;
    }
    return i;
}

// Whether the sound before, which ended an earlier chain, is the cry m said with only marks of
// pause.copy between (やだっ、やだっ).
bool SoundText::CryCopyBefore(const SoundMatch& before, const SoundMatch& m) const {
    if (!CryCopies(before, m) || before.end > m.start) return false;
    for (size_t k = before.end; k < m.start; k++) {
        if (!dict::InClassRune(HDTRANS_CLASS("pause.copy"), rs_[k])) return false;
    }
    return true;
}

// Whether the cry m is said again right after it, or after marks of pause.copy, as next
// (やだっやだっ, やだっ、やだっ).
bool SoundText::CryCopyAfter(const SoundMatch& m, SoundMatch& next) const {
    size_t q = m.end;
    while (q < rs_.size() && dict::InClassRune(HDTRANS_CLASS("pause.copy"), rs_[q])) q++;
    if (q >= rs_.size()) return false;
    if (q == m.end) return MatchAt(q, next, true) && CryCopies(m, next);
    const std::vector<SoundMatch> after = Sounds(q, false);
    if (after.empty()) return false;
    next = after.front();
    return CryCopies(m, next);
}

// Whether the clipped cry m closes with ㅅ: it is said again before or after it, and the last
// copy of the run is clipped too (やだっ、やだっ 싫엇, 싫엇; not やだっ、やだ).
bool SoundText::ClippedCryCopy(const SoundMatch& m, bool copyBefore) const {
    if (!ClippedSound(m)) return false;
    SoundMatch last = m, next;
    bool copyAfter = false;
    for (int n = 0; n < 64 && CryCopyAfter(last, next); n++) {
        last = next;
        copyAfter = true;
    }
    return (copyBefore || copyAfter) && ClippedSound(last);
}

// The end of a voice of no row at p that Write writes as a sound (LoneCatch, LoneVoice, Burst), or 0.
size_t SoundText::VoiceEnd(size_t p) const {
    if (const size_t lone = LoneCatch(p); lone > 0) return lone;
    if (!LoneVoice(p).empty()) return p + 1;
    return Burst(p);
}

// Whether the row of chain[k] is the row of another sound of its run too (SoundRow::again): in the chain,
// or among the kRunReach sounds before or after the chain with only RunMarkAt between, other sounds and
// voices of no row included (はっ、はっ, はーっ……はっ, はっ……ん……はっ; not はっ……はぁっ, a row of its own,
// nor はっはっは).
bool SoundText::SaidAgain(const std::vector<SoundMatch>& chain, size_t k) const {
    const SoundRow* row = chain[k].row;
    for (size_t j = 0; j < chain.size(); j++) {
        if (j != k && chain[j].row == row) return true;
    }
    const auto marksOnly = [&](size_t from, size_t to) {
        for (size_t q = from; q < to; q++) {
            if (!RunMarkAt(rs_, q)) return false;
        }
        return true;
    };
    size_t from = chain.front().start;
    int read = 0;
    for (size_t j = said_.size(); j-- > 0 && read < kRunReach;) {
        const RunSound& r = said_[j];
        if (r.start >= chain.front().start) continue;
        if (r.end > from || !marksOnly(r.end, from)) break;
        if (r.row == row) return true;
        from = r.start;
        read++;
    }
    size_t q = chain.back().end;
    for (read = 0; read < kRunReach;) {
        size_t next = q;
        while (next < rs_.size() && RunMarkAt(rs_, next)) next++;
        if (next == q || next >= rs_.size()) break;
        const std::vector<SoundMatch> after = Sounds(next, false);
        if (after.empty()) {
            q = VoiceEnd(next);
            if (q == 0) break;
            read++;
            continue;
        }
        for (const SoundMatch& m : after) {
            if (m.row == row) return true;
            if (++read >= kRunReach) break;
        }
        q = after.back().end;
    }
    return false;
}

// Whether a と quotes the sound that ends the chain: right after it (QuotedBy), after a pause (PausedTo),
// or after the closing bracket of a quote that holds only the chain and pause marks (「はっ」と, 「はっ……」と).
bool SoundText::QuotedSound(const std::vector<SoundMatch>& chain) const {
    const SoundMatch& last = chain.back();
    const size_t end = last.end;
    if (QuotedBy(last, chain.front().start) > 0 || (!last.phrase && rs_[end - 1] != U'と' && PausedTo(end) > 0)) return true;
    size_t open = chain.front().start;
    while (open > 0 && In(rs_[open - 1], U"…‥")) open--;
    if (open == 0 || !In(rs_[open - 1], U"「『")) return false;
    size_t q = end;
    while (q < rs_.size() && In(rs_[q], U"、，！!？?…‥―─")) q++;
    if (q + 1 >= rs_.size() || !In(rs_[q], U"」』") || rs_[q + 1] != U'と') return false;
    q++;
    if (q + 1 < rs_.size() && In(rs_[q + 1], U"とトしすさせ")) return false;
    return !StartsLongerWord(q);
}

std::string SoundText::Write() {
    const std::u32string_view rs = rs_;
    std::string b;
    b.reserve(text_.size() + text_.size() / 2);
    bool afterParticle = false;  // the token before rs[i] is a lone particle
    bool afterWord = false;      // the token before rs[i] is a hiragana word of 2+ kana
    size_t wordEnd = 0;          // the end of the last word of more than one character
    std::vector<StutterPiece> pieces;
    SoundMatch lastCry;  // the last sound of the last chain
    for (size_t i = 0; i < rs.size();) {
        if (const size_t skip = OpaqueLength(text_.substr(offsets_[i]), offsets_[i] > 0 ? text_[offsets_[i] - 1] : '\0', ctx_.markers); skip > 0) {
            afterParticle = afterWord = false;
            b += text_.substr(offsets_[i], skip);
            const size_t end = offsets_[i] + skip;
            while (i < rs.size() && offsets_[i] < end) i++;
            continue;
        }
        // A particle right after the reading of brace ruby goes with its base (声がした, not the
        // sound がし), so it starts no sound unless it starts a doubled sound (がしがし).
        const bool doubled = i + 3 < rs.size() && rs[i] == rs[i + 2] && rs[i + 1] == rs[i + 3];
        if (!doubled && In(rs[i], kParticles) && text_.substr(0, offsets_[i]).ends_with("{/rt}")) {
            afterParticle = true;
            afterWord = false;
            b += Bytes(i, i + 1);
            i++;
            continue;
        }
        size_t next = i + 1;
        bool particle = false;
        bool word = false;
        std::vector<SoundMatch> chain;
        if (const size_t end = Stutter(i, pieces); end > 0) {
            for (const StutterPiece& piece : pieces) {
                text::AppendRune(b, kStutterMark);
                if (piece.word > 0) {
                    for (size_t k = 1; k < piece.kana; k++) text::AppendRune(b, kStutterMark);
                    for (size_t k = piece.kana; k < piece.word; k++) text::AppendRune(b, kStutterRest);
                }
                // A comma goes alone; the comma stage writes the space after it (あ、 あの 저, 저기).
                const bool comma = !piece.separator.empty() && In(piece.separator[0], U"、，");
                b += EncodeText(comma ? piece.separator.substr(0, 1) : piece.separator);
            }
            next = end;
            stutterEnd_ = end;
        } else if (chain = Sounds(i, afterParticle, afterWord); !chain.empty()) {
            next = chain.back().end;
            if (chain.size() == 1 && StateWord(chain[0])) {
                // A state word: the dictionary reads it, in hiragana (ビショビショだ びしょびしょだ), and
                // one that closes its clause with the copula it leaves out (席はガラガラ。 席はがらがらだ。).
                // Right after a word in kanji a space keeps the dictionary from reading a first kana of
                // a particle as that particle (毎日へとへとだ 毎日 へとへとだ, not 毎日 + へと).
                const std::string key = StateKey(chain[0]);
                if (i > 0 && IsKanjiRune(rs[i - 1]) && In(DecodeText(key)[0], kParticles)) b += ' ';
                b += key;
                if (StatePredicate(chain[0])) b += "だ";
                afterParticle = afterWord = false;
                i = next;
                continue;
            }
            if (next - i > 1 && UtteranceStart(i) &&
                std::all_of(chain.begin(), chain.end(), [](const SoundMatch& m) { return m.intj && !m.phrase; })) {
                intjEnd_ = next;
            }
            spans_.emplace_back(i, next);
            for (const SoundMatch& m : chain) {
                keySpans_.emplace_back(m.start, m.end);
                said_.push_back({m.start, m.end, m.row});
            }
            // The と that a key in と or the dropped と took may start the quoting form (ドンという音);
            // where the form describes no word, the と goes back to it (ドンという。 쾅이라고 한다).
            const size_t quoted = chain.back().intj ? 0 : std::max(QuotingAt(next - 1), QuotingAt(next));
            if (quoted == 0 && !chain.back().intj && Quoting(next - 1) > 0) next--;
            const bool doing = quoted > 0 || (next < rs.size() && In(rs[next], kSuruKana));
            // A lone mimetic with the root of a Korean 하다 adjective, with its と or not, joins an adjective
            // right after it with 하고 (ふんわりと甘い 폭신하고 달다). One said once, not a doubled sound that
            // stands as an adverb by itself (ポンポンと叩く 통통 두드리다), is the manner of a verb right after it, 하게
            // (ふんわりと膨らむ 폭신하게 부풀다; spec GRM-4041).
            std::string_view joined;
            // Without its と only a word in kanji starts there (すべすべそうだ: そう is no adjective of its own).
            if (!doing && quoted == 0 && chain.size() == 1 && next < rs.size() && MimeticAdjectiveAdverb(chain.back(), rs[next - 1]) &&
                (rs[next - 1] == U'と' || IsKanjiRune(rs[next]))) {
                if (StartsAdjective(next)) joined = "하고 ";
                else if (!DoubledKey(chain.back()) && StartsConjugatedVerb(next)) joined = "하게 ";
            }
            for (size_t k = 0; k < chain.size(); k++) {
                SoundMatch& m = chain[k];
                if (k > 0 && Separate(chain[k - 1], m)) b += ' ';
                if (k == chain.size() - 1 && doing && !m.root.empty()) {
                    b += m.root;
                } else if (const bool copy = k > 0 ? CryCopies(chain[k - 1], m) : CryCopyBefore(lastCry, m);
                           copy && !m.redrawn.empty()) {
                    b += m.redrawn;
                } else if (ClippedCryCopy(m, copy)) {
                    b += Lengthen(m.korean, "d!");  // a clipped copy of a cry closes with ㅅ (싫어 싫엇, 싫엇, 싫엇)
                } else if (SoundMatch after; !m.alone.empty() && !copy && !CryCopyAfter(m, after)) {
                    b += m.alone;
                    if (EndsLengthened(m.korean)) b += m.korean.substr(WithoutLengthening(m.korean).size());
                } else if (!m.again.empty() && SaidAgain(chain, k)) {
                    b += m.again;
                } else if (!m.quoted.empty() && k + 1 == chain.size() && QuotedSound(chain)) {
                    b += m.quoted;
                } else {
                    b += m.korean;
                }
            }
            lastCry = chain.back();
            // A と right after an interjection quotes it before a word of sound.quoted-by (ふふふと笑った 후후후 하고 웃었다).
            // A laugh that took the っ of って is said without it (あははって 아하하 하고, not 아하핫).
            const auto dropTsu = [&] {
                const size_t e = chain.back().end;
                if (e < rs.size() && rs[e] == U'て' && rs[e - 1] == U'っ') b = DropFinalS(std::move(b));
            };
            // A mimetic or a cry named by a noun after って (TteNamed): a ッ the sound took is the っ of that
            // って (ドキッて何 철렁이 뭐), and a stretch mark before it is not written (ドキーンって音 철렁이라는 소리).
            const TteNamed named = next < rs.size() && rs[next] == U'て' && In(rs[next - 1], U"っッ") ? NamedAfterTte(next + 1) : TteNamed::None;
            const auto nameTte = [&] {
                dropTsu();
                while (EndsLengthened(b)) b.resize(b.size() - (b.ends_with('~') ? 1 : kLengthenText.size()));
                b += "って";
                next++;
            };
            bool say = false;
            if (named == TteNamed::Noun) {
                // The noun that names the sound takes it with (이)라는 (ドキドキって言葉 두근두근이라는 말,
                // ガタンって音 덜컹이라는 소리), also before a verb a cry would otherwise quote; a noise after a cry
                // is the one it makes, 하는 (うふふって声が漏れた 우후후 하는 소리가 새어 나왔다).
                const size_t at = next + 1;
                nameTte();
                b.resize(b.size() - std::string_view("って").size());
                if (chain.back().intj && dict::StartsWithMember(HDTRANS_CLASS("sound.tte-noise"), text_.substr(offsets_[at])) > 0) {
                    b += " 하는 ";
                } else {
                    b += FinalConsonant(b) ? "이라는 " : "라는 ";
                }
            } else if (named == TteNamed::Quoted) {
                // The nominalizer の takes the って to the later stages (シャキってのが 아삭이라는 것이).
                nameTte();
            } else if (const size_t said = QuotedBy(chain.back(), chain.front().start, &say); said > 0 && say) {
                // The って right before a verb of saying goes on to the later stages (에헤헤라고 말했다);
                // before a comma or other words it is the quote (우후후라고, 말했다).
                dropTsu();
                if (rs[said - 1] == U'て') b += FinalConsonant(b) ? "이라고" : "라고";
                next = said;
                if (rs[said - 1] == U'て' && next < rs.size() && (IsKana(rs[next]) || IsKanjiRune(rs[next]))) b += ' ';
            } else if (said > 0) {
                dropTsu();
                b += " 하고";
                next = said;
                if (next < rs.size() && (IsKana(rs[next]) || IsKanjiRune(rs[next]))) b += ' ';
            } else if (const size_t echoed = EchoedBy(chain.back(), chain.front().start); echoed > 0) {
                // The sound said back with って (うふふって…… 우후후라니……).
                dropTsu();
                b += FinalConsonant(b) ? "이라니" : "라니";
                next = echoed;
                if (next < rs.size() && (IsKana(rs[next]) || IsKanjiRune(rs[next]))) b += ' ';
            } else if (named == TteNamed::Called && !chain.back().intj) {
                // The って that asks about a mimetic or says it is called so goes on to the later stages,
                // which read it after the Korean (スパって何だ 싹둑이 뭐야, ドキドキって呼んでる 두근두근이라고 부르고 있다).
                nameTte();
            } else if (const size_t to = chain.back().phrase || rs[next - 1] == U'と' ? 0 : PausedTo(next); to > 0) {
                // A と after a pause quotes the sound: 하고 after the pause (ぱさり、と落ちた 툭, 하고 떨어졌다).
                b += Bytes(next, to - 1);
                if (!text::IsSpace(rs[to - 2])) b += ' ';
                b += "하고";
                next = to;
                if (next < rs.size() && !In(rs[next], U"、。，！？!?…‥」』）)")) b += ' ';
            } else if (quoted > 0) {
                // The という that quotes a sound reads as する: one word with a 하다 stem or a doubled
                // mimetic (달각달각하는 소리), apart from other sounds (쾅 하는 소리).
                if (chain.back().root.empty() && !DoubledHangul(chain.back().korean)) b += ' ';
                b += "する";
                next = quoted;
            } else if (const size_t verb = StateManner(chain.back(), next); verb > 0) {
                // A state mimetic before に and a verb is the adverb of the verb without the に
                // (びしょびしょに濡れた 흠뻑 젖었다, くたくたに疲れた 녹초가 되도록 지쳤다).
                if (!chain.back().ni.empty()) {
                    b.resize(b.size() - chain.back().korean.size());
                    b += chain.back().ni;
                }
                b += ' ';
                next = verb;
            } else if (Manner(chain.back(), next)) {
                // An adverb of manner or result: 꼬깃꼬깃하게 말다, 딱딱하게 굳다.
                b += "하게";
                next++;
                if (next < rs.size() && (IsKana(rs[next]) || IsKanjiRune(rs[next]))) b += ' ';
            } else if (Adnominal(chain.back(), next)) {
                b += "한 ";
                next++;
            } else if (!joined.empty()) {
                b += joined;
            } else if (chain.back().lead && !chain.back().open && next + 1 < rs.size() && rs[next] == U'　' &&
                       !Sounds(next + 1, false, false).empty()) {
                // An ideographic space between a lead and another sound is a plain space (さ　じゃあ 자 그럼).
                b += ' ';
                next++;
            } else if (Spaced(next) || chain.back().spaceAfter) {
                b += ' ';
            } else if (SpacedFromText(rs, chain.front().start, next, snap_)) {
                text::AppendRune(b, output::kPhraseBreak);
            }
        } else if (const size_t lone = LoneCatch(i); lone > 0) {
            b += "읏";
            next = lone;
            said_.push_back({i, next, nullptr});
        } else if (const std::string_view voice = LoneVoice(i); !voice.empty()) {
            b += voice;
            said_.push_back({i, next, nullptr});
        } else if (const size_t burst = Burst(i); burst > 0) {
            b += text::FromKana(EncodeText(std::u32string_view(f_).substr(i, burst - i)), text::Preset::Fan);
            next = burst;
            said_.push_back({i, next, nullptr});
        } else if (const size_t to = IsHiraganaRune(rs[i]) && (i == 0 || !IsHiraganaRune(rs[i - 1]) || afterParticle)
                                         ? HiraganaMimeticTo(i)
                                         : 0;
                   to > 0) {
            // A hiragana sound the lexicon lacks, as heard, the と after it dropped (とてとてと 토테토테).
            b += text::FromKana(EncodeText(std::u32string_view(f_).substr(i, 4)), text::Preset::Fan);
            if (Spaced(to)) b += ' ';
            next = to;
        } else if (bool hiragana = false; IsKatakanaRune(rs[i]) && MimeticTo(i, KatakanaEnd(rs, i), hiragana) > 0) {
            const size_t run = KatakanaEnd(rs, i);
            if (hiragana) {
                // The dictionary reads it in hiragana (ジッと じっと 가만히).
                for (size_t k = i; k < run; k++) text::AppendRune(b, rs[k] >= U'ァ' && rs[k] <= U'ヶ' ? rs[k] - 0x60 : rs[k]);
                next = run;
            } else {
                // An ono sound: the と after it is dropped (メキメキと 메키메키).
                const size_t toEnd = MimeticTo(i, run, hiragana);
                b += text::FromKana(EncodeText(std::u32string_view(f_).substr(i, run - i)), text::Preset::Fan);
                if (Spaced(toEnd)) b += ' ';
                next = toEnd;
            }
        } else {
            if (IsKatakanaRune(rs[i])) {
                next = KatakanaEnd(rs, i);
                if (const std::string korean = ExclaimedSound(i, next); !korean.empty()) {
                    b += korean;
                    i = next;
                    afterParticle = afterWord = false;
                    continue;
                }
            } else if (IsHiraganaRune(rs[i]) || IsKanjiRune(rs[i])) {
                next = std::min(rs.size(), i + RunningWordLen(i));
                particle = next == i + 1 && In(rs[i], kParticles);
                word = next > i + 1 && IsHiraganaRune(rs[i]) && IsHiraganaRune(rs[next - 1]) && !StemAt(i, next - i);
                if (next > i + 1) wordEnd = next;
                // A word in kanji that takes its particle (煙が, 香りが) ends like a lone one.
                if (next > i + 1 && IsKanjiRune(rs[i]) && In(rs[next - 1], U"はがをにもでへ")) particle = true;
                // は, が or を after a word stays a particle before a sound adverb in と that a
                // kana word would swallow (彼はこくりと, not はこ; 香りがもわりと, not がも).
                if (!particle && In(rs[i], U"はがを") && i > 0 && (IsKanjiRune(rs[i - 1]) || wordEnd == i)) {
                    const std::vector<SoundMatch> after = Sounds(i + 1, true);
                    if (!after.empty() && rs[after.back().end - 1] == U'と') {
                        next = i + 1;
                        particle = true;
                    }
                }
            }
            b += Bytes(i, next);
        }
        afterParticle = particle;
        afterWord = word && !particle;
        i = next;
    }
    return b;
}

std::string SoundText::WriteCries() {
    std::string b;
    b.reserve(text_.size());
    std::string cry;
    for (size_t i = 0; i < rs_.size();) {
        if (const size_t skip = OpaqueLength(text_.substr(offsets_[i]), offsets_[i] > 0 ? text_[offsets_[i] - 1] : '\0', ctx_.markers); skip > 0) {
            b += text_.substr(offsets_[i], skip);
            const size_t end = offsets_[i] + skip;
            while (i < rs_.size() && offsets_[i] < end) i++;
            continue;
        }
        if (const size_t end = Cry(i, cry); end > 0) {
            b += cry;
            i = end;
            continue;
        }
        b += Bytes(i, i + 1);
        i++;
    }
    return b;
}

}  // namespace

namespace {

// The syllable a key repeats at its end, as kana: X or a small tsu with X (ハハ, ッハッハ,
// クッ+クッ), when the Korean also ends in a doubled syllable (아하하, 킥킥); empty otherwise
// and for a vowel, which lengthens instead (ぐおお).
std::u32string_view RepeatedUnit(const SoundRow& row) {
    const std::u32string_view key = row.key;
    const std::u32string ko = DecodeText(row.korean);
    if (ko.size() < 2 || ko[ko.size() - 1] != ko[ko.size() - 2]) return {};
    for (size_t n = 1; n <= 2 && 2 * n <= key.size(); n++) {
        const std::u32string_view unit = key.substr(key.size() - n);
        if (key.substr(key.size() - 2 * n, n) != unit) continue;
        size_t syllables = 0;
        for (size_t k = 0; k < unit.size(); k++) {
            const char32_t r = unit[k];
            if (r == U'ッ' || (k > 0 && In(r, U"ャュョ"))) continue;  // ヒャ is one syllable
            if (In(r, U"ンーァィゥェォャュョ") || PlainVowel(r) != 0) return {};
            syllables++;
        }
        if (syllables == 1) return unit;
    }
    return {};
}

// The characters after f[i:] that repeat unit, one unit for each: 'h' when unit holds ッ,
// 'r' otherwise.
size_t Repeats(std::u32string_view unit, std::u32string_view f, size_t i, std::string& units) {
    const char mark = unit.find(U'ッ') != std::u32string_view::npos ? 'h' : 'r';
    size_t n = 0;
    while (!unit.empty() && f.substr(i + n).starts_with(unit)) {
        n += unit.size();
        units += mark;
    }
    return n;
}

}  // namespace

void NoteRepeats(SoundRow& row) {
    row.abab = AbabKey(row);
    row.twice = UnitKey(row.key);
    row.repeated = RepeatedUnit(row).size();
}

// Whether key, an interjection with a ー before its last kana, is a word of sound.drawn-word whose ー
// draws out the word (すごーい 대단해~), not its usual spelling (はーい, おーい).
static bool DrawnWordRow(std::u32string_view key) {
    std::u32string h(key);
    for (char32_t& c : h) {
        if (c >= U'ァ' && c <= U'ヶ') c -= 0x60;
    }
    return dict::InClass(HDTRANS_CLASS("sound.drawn-word"), EncodeText(h));
}

bool MatchSound(const SoundRow& row, std::u32string_view f, size_t p, size_t& end, std::string& units) {
    units.clear();
    const std::u32string_view unit = std::u32string_view(row.key).substr(row.key.size() - row.repeated);
    std::u32string_view stem = row.key;
    char32_t tail = 0;
    // A final ン after another ン is part of the stem, which more ン lengthen (んん, んんん).
    if (const size_t n = row.key.size();
        n >= 2 && ((row.key[n - 1] == U'ン' && row.key[n - 2] != U'ン') || row.key[n - 1] == U'ッ')) {
        stem = stem.substr(0, n - 1);
        tail = row.key[n - 1];
    }
    if (p + stem.size() > f.size()) return false;
    bool tilde = false;  // a ～ stands for the key's ー (う～ん)
    size_t inner = 0;    // the ー that draw out the end of an interjection before its last kana
    const auto isMark = [](char32_t c) { return c == U'ー' || c == U'～'; };
    size_t q = p;
    // A state row of one unit said twice is said with stress by one ッ inside or after its first
    // unit (ビッショビショ, ガリッガリ, くったくた as びしょびしょ, がりがり, くたくた; LEX-5905).
    bool stressed = false;
    const bool stressable = row.state && row.twice;
    for (size_t k = 0; k < stem.size(); k++, q++) {
        if (q >= f.size()) return false;
        const char32_t r = stem[k];
        if (stressable && !stressed && k >= 1 && k <= row.key.size() / 2 && f[q] == U'ッ' && r != U'ッ' && q + 1 < f.size()) {
            stressed = true;
            q++;
        }
        if (r == U'ー' && k > 0 && k + 1 < stem.size() && row.intj) {
            // A ー inside the key of an interjection stands for a lengthening of any length, a
            // small vowel of the syllable before it included (わーーい, はぁーい).
            const size_t from = q;
            const int v = VowelOf(stem[k - 1]);
            bool mark = false;
            while (q < f.size() && (isMark(f[q]) || (q == from && v >= 0 && f[q] == kSmallVowels[v]))) {
                mark = mark || isMark(f[q]);
                tilde = tilde || f[q] == U'～';
                q++;
            }
            if (!mark) return false;
            // Before the last kana of the key it draws out the word's end (すごーい 대단해~, すごーーい
            // 대단해애애; spec SND-23): a lengthening unit for each ー.
            if (k + 2 == stem.size() && !tilde && DrawnWordRow(row.key)) {
                for (size_t m = from; m < q; m++) {
                    if (f[m] == U'ー') inner++;
                }
            }
            q--;
            continue;
        }
        if (r == U'ー' && f[q] == U'～') {
            tilde = true;
            continue;
        }
        // The first syllable of a two-syllable interjection that ends in イ or ウ may be
        // lengthened before it with ー where no kana of a word follows (えーい！, ほーう、; not
        // えーいくら).
        if (k == 1 && stem.size() == 2 && row.intj && In(r, U"イウ") && isMark(f[q])) {
            size_t j = q;
            while (j < f.size() && f[j] != r && Lengthens(f[j], stem[0])) j++;
            if (j < f.size() && f[j] == r && (j + 1 == f.size() || !IsKana(f[j + 1]) || In(f[j + 1], U"ッー～ァィゥェォ"))) q = j;
        }
        // A small vowel that starts a word stands for the plain one (ぅあっ as うあっ).
        const bool weakOnset = k == 0 && In(f[p], kSmallVowels) && PlainVowel(f[p]) == r && (p == 0 || !text::IsLetter(f[p - 1]));
        if (f[q] != r && !weakOnset && (row.key.size() < 3 || PlainVowel(r) == 0 || PlainVowel(f[q]) != PlainVowel(r))) {
            return false;
        }
    }
    units.append(inner, 'i');
    char32_t last = stem.back();
    if (last == U'ー' && stem.size() > 1) last = stem[stem.size() - 2];
    size_t i = q;
    if (tail == 0) i += Repeats(unit, f, i, units);
    for (; i < f.size() && Lengthens(f[i], last); i++) {
        if (tail == 0 && stem.ends_with(U"ンン") && isMark(f[i])) {
            tilde = true;  // a hum drawn out with ー or ～ ends in ~ (んんー 으응~)
        } else if (f[i] != U'～') {
            units += 'v';
            if (f[i] == U'ー') units += 'b';  // the ー among them, which alone count for a word of more syllables
        } else if (units.empty() || units.back() != '~') {
            units += '~';
        }
    }
    if (tail != 0) {
        if (i >= f.size() || f[i] != tail) return false;
        i++;
        i += Repeats(unit, f, i, units);
        for (; i < f.size() && (f[i] == U'ー' || f[i] == U'～' || f[i] == U'ッ' || f[i] == tail); i++) {
        }
        end = i;
        if (tilde) units += 't';
        return true;
    }
    size_t j = i;
    while (j < f.size() && f[j] == U'ッ') j++;
    if (j > i && (j == f.size() || !IsKana(f[j]) || In(f[j], U"トテ～ー") || (row.intj && !row.phrase))) {
        units += '!';
        if (In(f[i - 1], U"ウゥ")) units += 'u';  // the っ closes a drawn う: 읏 (はうっ 하읏)
        for (i = j; i < f.size() && In(f[i], U"～ー"); i++) {
        }
    }
    end = i;
    if (tilde) units += 't';
    return true;
}

std::string Lengthen(std::string_view korean, std::string_view units) {
    // The ー that drew out the end of an interjection's key (すごーい): one is ~ after the word, more
    // a lengthening each, which the restore stage writes drawn out at the end of a phrase.
    if (const size_t inner = static_cast<size_t>(std::count(units.begin(), units.end(), 'i')); inner > 0) {
        std::string rest(units);
        std::erase(rest, 'i');
        std::string out = Lengthen(korean, rest);
        if (out.ends_with('~') || out.ends_with(kLengthenText)) return out;
        if (inner == 1) return out + "~";
        for (size_t k = 0; k < std::min<size_t>(inner, 5); k++) text::AppendRune(out, output::kLengthenMark);
        return out;
    }
    if (const size_t d = units.find('d'); d != std::string_view::npos) {
        std::string rest(units);
        std::erase(rest, 'd');
        std::u32string rs = DecodeText(korean);
        if (rs.empty() || rs.back() < 0xAC00 || rs.back() > 0xD7A3) return Lengthen(korean, rest);
        // The last syllable carries the sound: it is lengthened as a word of one syllable.
        const size_t last = rs.size() - 1;
        return EncodeText(std::u32string_view(rs).substr(0, last)) + Lengthen(EncodeText(rs.substr(last)), rest);
    }
    if (const size_t t = units.find('t'); t != std::string_view::npos) {
        std::string rest(units);
        std::erase(rest, 't');
        std::string out = Lengthen(korean, rest);
        if (!out.empty() && out.find('~') == std::string::npos) out += '~';
        return out;
    }
    std::u32string rs = DecodeText(korean);
    if (rs.empty() || units.empty()) return std::string(korean);
    if (units[0] == 'r') {
        const size_t n = std::min(units.find_first_not_of('r'), units.size());
        rs.append(n, rs.back());
        std::string rest(units.substr(n));
        if (std::erase(rest, '!') > 0 && rs.back() >= 0xAC00 && rs.back() <= 0xD7A3 && (rs.back() - 0xAC00) % 28 == 0) {
            rs.back() += static_cast<char32_t>(text::kFinalSiot);
            if (rest.find('u') != std::string::npos) rs.back() = WeakU(rs.back());
        }
        return Lengthen(EncodeText(rs), rest);
    }
    const char32_t last = rs.back();
    if (last < 0xAC00 || last > 0xD7A3) return std::string(korean);
    const int s = static_cast<int>(last - 0xAC00);
    const int initial = s / 588, vowel = s % 588 / 28;
    int final = s % 28;
    if (rs.size() > 1 && initial != 11) {
        // A word of more syllables keeps its last one and takes a ~ for one unit, a lengthening for
        // each of more, which the restore stage writes drawn out at the end of a phrase (잠깐~, 잠까아아안).
        // A ～ ends the run (あらぁ～ 어머~), and where the run has ー only those count (あらぁー 어머~).
        const size_t bars = static_cast<size_t>(std::count(units.begin(), units.end(), 'b'));
        const size_t n = units.find('~') != std::string_view::npos ? 1 : bars > 0 ? bars : static_cast<size_t>(std::count(units.begin(), units.end(), 'v'));
        if (n <= 1) return n == 1 ? std::string(korean) + "~" : std::string(korean);
        std::string out(korean);
        for (size_t k = 0; k < std::min<size_t>(n, 5); k++) text::AppendRune(out, output::kLengthenMark);
        return out;
    }
    rs.back() = Syllable(initial, vowel, 0);
    int added = 0;
    bool closed = false;  // っ added the ㅅ
    for (const char u : units) {
        if (u == 'v' && added < kMaxLengthening) {
            rs.push_back(Syllable(11, kLongVowel[vowel], 0));
            added++;
        } else if (u == '~') {
            rs.push_back(U'~');
        } else if (u == '!' && final == 0) {
            final = text::kFinalSiot;
            closed = true;
        }
    }
    if (final != 0) {
        if (rs.back() == U'~') {
            rs.push_back(Syllable(11, kLongVowel[vowel], final));
        } else {
            rs.back() += static_cast<char32_t>(final);
        }
    }
    if (closed && units.find('u') != std::string_view::npos) rs.back() = WeakU(rs.back());  // はうっ 하읏, not 하웃
    return EncodeText(rs);
}

std::string WriteSounds(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    SoundText t(text, ctx, snap);
    return t.Write();
}

std::string WriteSpacedCopies(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    if (text.find(' ') == std::string_view::npos && text.find("　") == std::string_view::npos) return std::string(text);
    const std::u32string rs = DecodeText(text);
    const auto space = [](char32_t r) { return r == U' ' || r == U'　'; };
    const auto word = [](char32_t r) {
        return IsKana(r) || IsKanjiRune(r) || text::IsLetter(r) || text::IsDigit(r) || In(r, U"~〜");
    };
    const auto first = [](char32_t r) {
        return (IsHiraganaRune(r) || IsKatakanaRune(r)) && !In(r, U"ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶーヽヾゝゞ・");
    };
    const auto hangul = [](std::u32string_view k) {
        return !k.empty() && std::all_of(k.begin(), k.end(), [](char32_t r) { return r >= text::kBase && r <= text::kLast; });
    };
    // Whether a piece of one character stands at [p, p + 1) after a space or the start of the text.
    const auto lone = [&](size_t p) {
        return p < rs.size() && word(rs[p]) && (p == 0 || space(rs[p - 1])) && (p + 1 == rs.size() || !word(rs[p + 1]));
    };
    std::u32string out;
    size_t at = 0;
    for (size_t i = 0; i < rs.size(); i++) {
        if (!first(rs[i]) || (i > 0 && word(rs[i - 1]))) continue;
        size_t unit = 1;
        while (i + unit < rs.size() && ((IsKatakanaRune(rs[i + unit]) && IsKatakanaRune(rs[i])) ||
                                        (IsHiraganaRune(rs[i + unit]) && IsHiraganaRune(rs[i])))) {
            unit++;
        }
        const std::u32string_view piece = std::u32string_view(rs).substr(i, unit);
        size_t end = i + unit, copies = 1;
        while (end + unit < rs.size() && space(rs[end]) && std::u32string_view(rs).substr(end + 1, unit) == piece &&
               (end + 1 + unit >= rs.size() || !word(rs[end + 1 + unit]))) {
            end += 1 + unit;
            copies++;
        }
        if (copies < 2 || (end < rs.size() && word(rs[end]))) continue;
        // A stutter before the word it starts (お お お前, ど ど… どうして, む む 無理) is left to the
        // stutter reading, a small kana or a long mark after the space goes on from the last copy
        // (お お っ！), and copies inside text spaced out character by character stay for JoinSpacedOut
        // (こ こ か ら).
        size_t next = end;
        while (next < rs.size() && (space(rs[next]) || In(rs[next], U"…‥、,・―"))) next++;
        // A copy said on into a word (そう そう そういい, あら あら私) is no sound said again either.
        if (next < rs.size() && (std::u32string_view(rs).substr(next).starts_with(piece) ||
                                 (unit == 1 && IsKanjiRune(rs[next])) ||
                                 In(rs[next], U"ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮー～~〜"))) {
            continue;
        }
        if (unit == 1 && ((next == end + 1 && lone(next)) || (i >= 2 && lone(i - 2)))) continue;
        // Copies that spell a word with the piece before them are that word said haltingly (とっ と と…
        // とっとと).
        if (i >= 2 && space(rs[i - 1]) && IsKana(rs[i - 2])) {
            size_t from = i - 1;
            while (from > 0 && IsKana(rs[from - 1])) from--;
            std::u32string joined(rs.substr(from, i - 1 - from));
            for (size_t k = i; k < end; k += unit + 1) joined += piece;
            const std::string bytes = EncodeText(joined);
            if (snap.WordAt(bytes) == bytes.size()) continue;
        }
        // Copies read as an interjection said twice open an utterance and follow no subject (not
        // 新ギャグ ない ない, 財布が、ない ない).
        size_t before = i;
        while (before > 0 && (space(rs[before - 1]) || rs[before - 1] == U'、')) before--;
        const bool utterance = OpensUtterance(rs, i) &&
                               dict::EndsWithMember(HDTRANS_CLASS("particle.copies-subject"), EncodeText(rs.substr(0, before))) == 0;
        std::u32string korean;
        if (unit == 1) {
            // A kana alone reads as the sound lexicon has it (お 오, う 으, ね 저기) or as heard (あ 아, ん 응).
            korean = DecodeText(WriteSounds(EncodeText(piece), ctx, snap));
            if (!hangul(korean)) korean = DecodeText(ReadKana(EncodeText(piece)));
            if (!hangul(korean)) continue;
        } else {
            // Two copies that an interjection of the sound lexicon reads as two equal halves (ないない
            // 아냐 아냐; not the mimetic ぼうぼう 활활, whose half is no sound of its own, nor a half in 해요).
            const std::u32string pair = ToKatakana(std::u32string(piece) + std::u32string(piece));
            for (const SoundRow& row : SoundRows(pair[0], ctx.extraBuiltin)) {
                if (row.key != pair || !row.intj || !utterance) continue;
                const std::u32string k = DecodeText(row.korean);
                const size_t half = k.size() / 2;
                if (k.size() % 2 == 0 && k.substr(0, half) == k.substr(half)) korean = k.substr(0, half);
                if (k.size() % 2 == 1 && k[half] == U' ' && k.substr(0, half) == k.substr(half + 1)) korean = k.substr(0, half);
                if (row.haeyo) korean.clear();
                break;
            }
            if (korean.empty() || !std::all_of(korean.begin(), korean.end(), [&](char32_t r) { return r == U' ' || hangul(std::u32string(1, r)); })) {
                continue;
            }
        }
        out.append(rs, at, i - at);
        for (size_t k = i; k < end; k += unit + 1) {
            out += korean;
            if (k + unit < end) out.push_back(U' ');
        }
        if (SpacedFromText(rs, i, end, snap)) out.push_back(output::kPhraseBreak);
        at = end;
        i = end - 1;
    }
    if (at == 0) return std::string(text);
    out.append(rs, at, std::u32string::npos);
    return EncodeText(out);
}

std::vector<std::pair<size_t, size_t>> SoundSpans(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    SoundText t(text, ctx, snap);
    t.Write();
    return t.Spans();
}

std::vector<std::pair<size_t, size_t>> SoundKeySpans(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    SoundText t(text, ctx, snap);
    t.Write();
    return t.KeySpans();
}

std::string WriteCries(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    SoundText t(text, ctx, snap);
    return t.WriteCries();
}

namespace {

// Whether a dash or an ellipsis starts at rs[i]: ― — … ‥, or a run of two ・ or ー.
bool CutMarkAt(std::u32string_view rs, size_t i) {
    if (i >= rs.size()) return false;
    if (In(rs[i], U"―—…‥")) return true;
    return In(rs[i], U"・ー") && i + 1 < rs.size() && rs[i + 1] == rs[i];
}

// The kana that complete the cut-off verb frag (kanji up to kanjiEnd, then hiragana),
// or "".
std::string Completion(std::u32string_view frag, size_t kanjiEnd, const LineContext& ctx, const dict::Snapshot& snap) {
    for (size_t s = 0; s < kanjiEnd; s++) {
        const std::string text = EncodeText(frag.substr(s));
        const dict::Candidates rd = snap.GetWordInfo(text, dict::LookupMode::General, ctx.lookup);
        for (const dict::Candidate& c : rd.list) {
            if (c.codes == nullptr || c.codes->part.Tag() != 'M' || c.codes->part.ClassDigit() != '4') continue;
            if (s + text::RuneCount(c.source) < kanjiEnd || !text.starts_with(c.source)) continue;
            const std::string_view rest = std::string_view(text).substr(c.source.size());
            const int kind = c.codes->part.VerbKind();
            const std::string_view te = word::Conjugation(kind, 7), neg = word::Conjugation(kind, 8);
            if (!rest.empty() && te.size() > rest.size() && te.starts_with(rest)) return std::string(te.substr(rest.size()));
            if (!neg.empty() && rest.size() == neg.size() + 3 && rest.starts_with(neg) && rest.ends_with("な")) return "い";
        }
    }
    return "";
}

// The longest stem, noun or て form that the contractions look back over, in characters.
constexpr size_t kLongestStem = 8;

// Where needle first occurs in text from from on, npos for none. Japanese characters share their
// first byte, so the search goes by the last byte of needle.
size_t FindFrom(std::string_view text, std::string_view needle, size_t from) {
    if (needle.empty()) return from <= text.size() ? from : std::string_view::npos;
    for (size_t at = from + needle.size() - 1; (at = text.find(needle.back(), at)) != std::string_view::npos; at++) {
        if (text.substr(at + 1 - needle.size(), needle.size()) == needle) return at + 1 - needle.size();
    }
    return std::string_view::npos;
}

// Whether text holds a member of one of sets, right after one of the strings of before when that is
// not empty: the contractions look closer only then. The members are compared only where one of
// before, or else their first character, occurs.
bool HoldsMember(std::string_view text, std::initializer_list<std::span<const std::string_view>> sets,
                 std::initializer_list<std::string_view> before = {}) {
    const auto startsMember = [&](size_t at) {
        for (const std::span<const std::string_view> set : sets) {
            for (const std::string_view m : set) {
                if (text.substr(at).starts_with(m)) return true;
            }
        }
        return false;
    };
    for (const std::string_view b : before) {
        for (size_t at = FindFrom(text, b, 0); at != std::string_view::npos; at = FindFrom(text, b, at + 1)) {
            if (startsMember(at + b.size())) return true;
        }
    }
    if (before.size() > 0) return false;
    std::string_view previous;  // the first character of the members before, searched already
    for (const std::span<const std::string_view> set : sets) {
        for (const std::string_view m : set) {
            const std::string_view lead = m.substr(0, text::DecodeRune(m).size);
            if (lead == previous) continue;
            previous = lead;
            for (size_t at = FindFrom(text, lead, 0); at != std::string_view::npos; at = FindFrom(text, lead, at + 1)) {
                if (startsMember(at)) return true;
            }
        }
    }
    return false;
}

// The length of the first of members that starts s, 0 for none.
size_t StartLength(std::string_view s, std::span<const std::string_view> members) {
    for (const std::string_view m : members) {
        if (s.starts_with(m)) return m.size();
    }
    return 0;
}

// Whether rs[from, to) is the て form of a verb the dictionary has (連れて, 持って, 遊んで).
bool TeForm(std::u32string_view rs, size_t from, size_t to, const LineContext& ctx, const dict::Snapshot& snap) {
    const std::string text = EncodeText(rs.substr(from, to - from));
    const dict::Candidates rd = snap.GetWordInfo(text, dict::LookupMode::General, ctx.lookup);
    for (const dict::Candidate& c : rd.list) {
        if (c.codes == nullptr || c.codes->part.Tag() != 'M' || c.codes->part.ClassDigit() != '4') continue;
        if (!text.starts_with(c.source) || c.source.size() == text.size()) continue;
        if (std::string_view(text).substr(c.source.size()) == word::Conjugation(c.codes->part.VerbKind(), 7)) return true;
    }
    return false;
}

}  // namespace

std::string CompleteCutOffs(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    const std::u32string rs = DecodeText(text);
    std::string out;
    size_t done = 0;
    for (size_t i = 1; i < rs.size(); i++) {
        if (!CutMarkAt(rs, i)) continue;
        size_t kana = i;
        while (kana > 0 && i - kana < 4 && IsHiraganaRune(rs[kana - 1])) kana--;
        if (kana == i || kana == 0 || !IsKanjiRune(rs[kana - 1])) continue;
        size_t start = kana - 1;
        while (start > 0 && IsKanjiRune(rs[start - 1])) start--;
        const std::string add = Completion(std::u32string_view(rs).substr(start, i - start), kana - start, ctx, snap);
        if (add.empty()) continue;
        out += EncodeText(std::u32string_view(rs).substr(done, i - done)) + add;
        done = i;
    }
    if (done == 0) return std::string(text);
    return out + EncodeText(std::u32string_view(rs).substr(done));
}

std::string RewriteContractedIku(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    constexpr int kPrefixSuruTe = 57;  // して, the て form of the する of word::PrefixForm
    constexpr std::string_view kI = "い";
    constexpr std::string_view kTe = "て", kDe = "で";  // the end of a て form
    if (!HoldsMember(text,
                     {dict::ClassMembers(HDTRANS_CLASS("contraction.te-iku")), dict::ClassMembers(HDTRANS_CLASS("contraction.te-iku-listed")),
                      dict::ClassMembers(HDTRANS_CLASS("contraction.te-iku-final"))},
                     {kTe, kDe})) {
        return std::string(text);
    }
    const std::u32string rs = DecodeText(text);
    const std::string s = EncodeText(rs);
    const std::vector<size_t> byte = EncodedOffsets(rs);
    std::string out;
    size_t done = 0;
    for (size_t i = 1; i < rs.size(); i++) {
        const std::string_view rest = std::string_view(s).substr(byte[i]);
        if (dict::StartsWithMember(HDTRANS_CLASS("contraction.te-iku-not"), rest) > 0) continue;
        bool compound = false;  // only when the dictionary holds the verb with ていく
        size_t repeatAt = 0, formEnd = 0;  // a final form before more text: where that text and the form end
        if (dict::StartsWithMember(HDTRANS_CLASS("contraction.te-iku"), rest) == 0) {
            compound = true;
            if (dict::StartsWithMember(HDTRANS_CLASS("contraction.te-iku-listed"), rest) == 0) {
                const size_t n = dict::StartsWithMember(HDTRANS_CLASS("contraction.te-iku-final"), rest);
                if (n == 0) continue;
                size_t after = byte[i] + n;
                // A small っ or ッ, a long mark or a small vowel only draws the order out (出てけッ！, 持ってけーっ).
                while (after < s.size()) {
                    const text::Rune r = text::DecodeRune(std::string_view(s).substr(after));
                    if (std::u32string_view(U"っッーぁぃぅぇぉァィゥェォ").find(r.cp) == std::u32string_view::npos) break;
                    after += r.size;
                }
                if (after < s.size()) {
                    const char32_t next = text::DecodeRune(std::string_view(s).substr(after)).cp;
                    // Before more text it ends nothing, unless the same order is said again (出てけ出てけッ).
                    if (IsHiraganaRune(next) || IsKatakanaRune(next) || IsKanjiRune(next)) {
                        repeatAt = after;
                        formEnd = byte[i] + n;
                    }
                }
            }
        }
        // The longest て form of a verb before i, not the end of a longer word that is no verb
        // (どうやって 어떻게).
        size_t start = i;
        while (start > 0 && i - start < kLongestStem && (IsKanjiRune(rs[start - 1]) || IsHiraganaRune(rs[start - 1]))) start--;
        size_t from = start;
        // して of する too (勉強してく 勉強していく), but not where the dictionary holds the verb with ていく only.
        const auto teForm = [&](size_t f) {
            return TeForm(rs, f, i, ctx, snap) || (!compound && EncodeText(std::u32string_view(rs).substr(f, i - f)) == word::PrefixForm(kPrefixSuruTe));
        };
        while (from + 1 < i && !teForm(from)) from++;
        if (from + 1 >= i) continue;
        if (repeatAt > 0 && !std::string_view(s).substr(repeatAt).starts_with(std::string_view(s).substr(byte[from], formEnd - byte[from]))) {
            continue;
        }
        // The ってね after a request to stop or wait quotes it (やめてってね 그만두라고).
        bool quoted = false;
        for (size_t w = from; w < i && !quoted; w++) {
            quoted = dict::StartsWithMember(HDTRANS_CLASS("contraction.te-iku-quoted"), std::string_view(s).substr(byte[w])) > 0;
        }
        if (quoted) continue;
        bool inWord = false;
        for (size_t w = start; w < from && !inWord; w++) {
            const std::string key = s.substr(byte[w], byte[i] - byte[w]);
            for (const dict::Candidate& c : snap.RetrieveRecords(key, dict::LookupMode::General)) {
                inWord = inWord || (c.codes != nullptr && !(c.codes->part.Tag() == 'M' && c.codes->part.ClassDigit() == '4'));
            }
        }
        bool found = !inWord && !compound;
        if (!inWord && compound) {
            const std::string key = s.substr(byte[from], byte[i] - byte[from]) + std::string(kI);
            for (const dict::Candidate& c : snap.RetrieveRecords(key, dict::LookupMode::General)) {
                found = found || (c.codes != nullptr && c.codes->part.Tag() == 'M' && c.codes->part.ClassDigit() == '4');
            }
        }
        if (!found) continue;
        out.append(s, byte[done], byte[i] - byte[done]);
        out += kI;
        done = i;
    }
    if (done == 0) return std::string(text);
    out.append(s, byte[done], std::string::npos);
    return out;
}

namespace {

// Whether an ichidan verb of the dictionary has text as its stem, so that rest, one of its forms,
// conjugates that verb (捨て of 捨てた, 育て of 育てる), not an auxiliary after a て form (歩いて of
// 歩いてくる, 受けて of 受けて立つ).
bool VerbStem(std::string_view text, std::string_view rest, const LineContext& ctx, const dict::Snapshot& snap) {
    constexpr int kIchidan = 7;
    const dict::Candidates rd = snap.GetWordInfo(text, dict::LookupMode::General, ctx.lookup);
    for (const dict::Candidate& c : rd.list) {
        if (c.codes == nullptr || c.codes->part.Tag() != 'M' || c.codes->part.ClassDigit() != '4' || c.source != text ||
            c.codes->part.VerbKind() != kIchidan) {
            continue;
        }
        for (int branch = 0; branch < word::kConjugationBranches; branch++) {
            const std::string_view form = word::Conjugation(kIchidan, branch);
            if (!form.empty() && rest.starts_with(form)) return true;
        }
    }
    return false;
}

// The length of the member of set, or of final before no kana, kanji or letter, that starts rest; 0
// for none.
size_t AuxiliaryLength(std::string_view rest, std::span<const std::string_view> set, std::span<const std::string_view> final) {
    if (const size_t n = StartLength(rest, set); n > 0 || final.empty()) return n;
    const size_t n = StartLength(rest, final);
    if (n == 0 || n == rest.size()) return n;
    return text::IsLetter(text::DecodeRune(rest.substr(n)).cp) ? 0 : n;
}

// Whether the text after a word of the dictionary goes on as that word: any text after a word that is
// no verb, a form of the verb after a verb stem (受けてた of 受けて立つ before つ, not before んだ).
bool Fits(const dict::Candidate& c, std::string_view after) {
    if (c.codes->part.Tag() != 'M' || c.codes->part.ClassDigit() != '4') return true;
    for (int branch = 0; branch < word::kConjugationBranches; branch++) {
        const std::string_view form = word::Conjugation(c.codes->part.VerbKind(), branch);
        if (!form.empty() && after.starts_with(form)) return true;
    }
    return false;
}

// Whether a word of the dictionary starts rest and reaches two or more characters past its first n
// bytes, the contracted form: then rest is that word after the て form (負けてたまるか, 当ててたいへん,
// 割ってちゃわん), not a contraction. A verb reaches over the form of it that follows its stem.
bool WordAfter(std::string_view rest, size_t n, const LineContext& ctx, const dict::Snapshot& snap) {
    const size_t past = text::RuneCount(rest.substr(0, n)) + 2;
    const dict::Candidates rd = snap.GetWordInfo(rest, dict::LookupMode::General, ctx.lookup);
    for (const dict::Candidate& c : rd.list) {
        if (c.codes == nullptr || !rest.starts_with(c.source)) continue;
        size_t reach = c.source.size();
        if (c.codes->part.Tag() == 'M' && c.codes->part.ClassDigit() == '4') {
            size_t form = 0;
            for (int branch = 0; branch < word::kConjugationBranches; branch++) {
                const std::string_view f = word::Conjugation(c.codes->part.VerbKind(), branch);
                if (f.size() > form && rest.substr(c.source.size()).starts_with(f)) form = f.size();
            }
            reach += form;
        }
        if (text::RuneCount(rest.substr(0, reach)) >= past) return true;
    }
    return false;
}

// Whether the text after a predicate ends the sentence: nothing, or a mark of contraction.sentence-end.
bool SentenceEnd(std::string_view after) {
    return after.empty() || dict::StartsWithMember(HDTRANS_CLASS("contraction.sentence-end"), after) > 0;
}

// Whether an ending row of branch spells the contracted text rest (見てるの, 見てるん before じゃ):
// for the past た any row longer than it, an end row too (見てたんだ before と, 見てたじゃんの, where
// the word stage reads the ending on the past of いる), but not た alone before more kana (見てた
// before ところ) other than contraction.past-end, after which the predicate ends (忘れてたですわ,
// 待ってたああ); otherwise an end or pattern row only where the sentence ends. With toEnd every row
// must reach where the predicate ends (寝ちゃってるのかな…, not 寝ちゃってるんでしょ).
bool SpelledEnding(std::string_view rest, size_t member, int branch, const LineContext& ctx, const dict::Snapshot& snap,
                   bool toEnd = false) {
    const bool past = branch == 7 && member == word::Conjugation(7, 6).size() && rest.starts_with(word::Conjugation(7, 6));
    const dict::Candidates rd = snap.GetWordInfo(rest, dict::LookupMode::VerbEnding, ctx.lookup);
    for (const dict::Candidate& c : rd.list) {
        if (c.codes == nullptr || c.codes->part.Tag() != 'S' || c.codes->part.EndingBranch() != branch) continue;
        if (!rest.starts_with(c.source)) continue;
        if (c.source.size() == rest.size()) return true;
        const char32_t next = text::DecodeRune(rest.substr(c.source.size())).cp;
        if (past && !toEnd && c.source.size() > member && (c.user == nullptr || c.user->registerLevel == 0)) return true;
        // An end or pattern row only where the predicate ends the sentence, and none of a register.
        if (c.user != nullptr && (c.user->registerLevel != 0 || !SentenceEnd(rest.substr(c.source.size())))) continue;
        if ((!past && !toEnd) || !IsHiraganaRune(next) ||
            (past && dict::StartsWithMember(HDTRANS_CLASS("contraction.past-end"), rest.substr(c.source.size())) > 0)) {
            return true;
        }
    }
    return false;
}

}  // namespace

std::string RewriteContractedAuxiliaries(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    // The auxiliaries: the members that start the text after the て form, those that do only before
    // no letter, the kana dropped, and whether the て form is said as the past (た, だ).
    struct Auxiliary {
        std::span<const std::string_view> set, final;
        std::string_view kana;
        bool past;
    };
    const Auxiliary auxiliaries[] = {
        {dict::ClassMembers(HDTRANS_CLASS("contraction.te-iru")), {}, "い", false},
        {dict::ClassMembers(HDTRANS_CLASS("contraction.ta-ageru")), {}, "あ", true},
        {dict::ClassMembers(HDTRANS_CLASS("contraction.ta-yaru")), dict::ClassMembers(HDTRANS_CLASS("contraction.ta-yaru-final")), "や", true},
    };
    constexpr std::string_view kTe = "て", kDe = "で", kTa = "た", kDa = "だ", kJi = "じ", kYa = "や";
    constexpr int kPrefixSuru = 50, kPrefixKuru = 100;  // the groups of word::PrefixForm
    constexpr size_t kChauTe = 4;                       // characters of ちゃって
    bool holds = false;
    for (const Auxiliary& a : auxiliaries) {
        holds = holds || HoldsMember(text, {a.set, a.final}, a.past ? std::initializer_list<std::string_view>{kTa, kDa}
                                                                    : std::initializer_list<std::string_view>{kTe, kDe});
    }
    if (!holds) return std::string(text);
    const std::u32string rs = DecodeText(text);
    const std::string s = EncodeText(rs);
    const std::vector<size_t> byte = EncodedOffsets(rs);
    std::string out;
    size_t done = 0;
    for (size_t i = 2; i < rs.size(); i++) {
        const std::string_view rest = std::string_view(s).substr(byte[i]);
        // The て form ends at i: its last kana, said た or だ before あげる and やる.
        const std::string_view last = std::string_view(s).substr(byte[i - 1], byte[i] - byte[i - 1]);
        const Auxiliary* a = nullptr;
        size_t n = 0;  // bytes of the member
        std::string_view te;
        for (const Auxiliary& b : auxiliaries) {
            if (a != nullptr) break;
            if (b.past) te = last == kTa ? kTe : last == kDa ? kDe : std::string_view();
            else te = last == kTe || last == kDe ? last : std::string_view();
            if (!te.empty() && (n = AuxiliaryLength(rest, b.set, b.final)) > 0) a = &b;
        }
        if (a == nullptr || WordAfter(rest, n, ctx, snap)) continue;
        // The longest て form, with a ちゃって after the stem (言いそびれちゃって), katakana too (ズレてた).
        size_t start = i;
        while (start > 0 && i - start < kLongestStem + kChauTe &&
               (IsKanjiRune(rs[start - 1]) || IsHiraganaRune(rs[start - 1]) || IsKatakanaRune(rs[start - 1]))) {
            start--;
        }
        std::u32string spoken(rs.substr(0, i - 1));
        spoken += DecodeText(te);
        // The て form of a verb of the dictionary, of する and くる alone (してた, きてた) or of the ちゃう
        // after a て form (寝ちゃってた: 寝て).
        bool viaChau = false;  // the て form is that of ちゃう
        const auto teForm = [&](size_t f) {
            const std::string form = EncodeText(std::u32string_view(spoken).substr(f, i - f));
            // ちゃう first, a verb of the dictionary too (になっちゃって of になっちゃう).
            for (const std::string_view chau : dict::ClassMembers(HDTRANS_CLASS("contraction.chau-te"))) {
                const size_t len = DecodeText(chau).size();
                if (i - f <= len || !std::string_view(form).ends_with(chau)) continue;
                // ちゃって after the stem of a て form, じゃって after that of a で form.
                std::u32string stemTe(std::u32string_view(spoken).substr(0, i - len));
                stemTe += DecodeText(chau.starts_with(kJi) ? kDe : kTe);
                if (TeForm(stemTe, f, i - len + 1, ctx, snap)) return viaChau = true;
            }
            if (TeForm(spoken, f, i, ctx, snap)) return true;
            return form == word::PrefixForm(kPrefixSuru + 7) || form == word::PrefixForm(kPrefixKuru + 7);
        };
        size_t from = start;
        while (from + 1 < i && !teForm(from)) from++;
        if (from + 1 >= i) continue;
        // The greeting いってらっしゃい, drawn out too (いってらっしゃーい).
        if (dict::StartsWithMember(HDTRANS_CLASS("contraction.te-iru-greeting"), std::string_view(s).substr(byte[from])) > 0) continue;
        if (!viaChau && dict::StartsWithMember(HDTRANS_CLASS("contraction.te-iru-past"), rest) > 0) continue;
        // After ちゃう only its る and た (寝ちゃってる, 寝ちゃってた), which the word stage reads as done.
        if (viaChau && rest.substr(0, n) != word::Conjugation(7, 0) && rest.substr(0, n) != word::Conjugation(7, 6)) continue;
        // A contraction that an ending row spells keeps that row's reading: a row of the て form for
        // いる, after ちゃう one of its ちゃ form from the って or of the て form that reaches where the
        // predicate ends (寝ちゃってるのかな…, 行っちゃってるもんね…; never before its past た, which the
        // word stage reads as done), of the past for あげる (作ったげる。). やる has no such rows.
        constexpr int kTeBranch = 7, kPastBranch = 6, kChaBranch = 17;
        const std::string_view tte = std::string_view(s).substr(byte[i - 2]);
        const bool chauPast = viaChau && rest.starts_with(word::Conjugation(7, 6));
        if (a->kana != kYa && !chauPast &&
            (viaChau ? SpelledEnding(tte, n + byte[i] - byte[i - 2], kChaBranch, ctx, snap, true) ||
                           SpelledEnding(rest, n, kTeBranch, ctx, snap, true)
                     : SpelledEnding(rest, n, a->past ? kPastBranch : kTeBranch, ctx, snap))) {
            continue;
        }
        // The past of a いる that the dictionary holds with the て form as a word of its own (困ってい)
        // stays contracted, which the word stage reads on the past of いる (困ってたところ).
        if (!a->past && !viaChau && n == word::Conjugation(7, 6).size() && rest.starts_with(word::Conjugation(7, 6))) {
            const std::string withI = s.substr(byte[from], byte[i] - byte[from]) + std::string(a->kana);
            bool own = false;
            for (const dict::Candidate& c : snap.GetWordInfo(withI, dict::LookupMode::General, ctx.lookup).list) {
                own = own || (c.codes != nullptr && c.codes->part.Tag() == 'M' && c.source == withI);
            }
            if (own) continue;
        }
        // Not the stem of a verb (捨てた, 育てる) nor a word that goes on past the て form (来たる,
        // いってらっしゃい). A word that ends in the て (として, どうやって) is no word before these kana.
        bool inWord = false;
        for (size_t w = start; w <= from && !inWord; w++) {
            const std::string key = s.substr(byte[w], byte[i] - byte[w]);
            inWord = !a->past && VerbStem(key, rest, ctx, snap);
            const dict::Candidates rd = snap.GetWordInfo(std::string_view(s).substr(byte[w]), dict::LookupMode::General, ctx.lookup);
            for (const dict::Candidate& c : rd.list) {
                inWord = inWord || (c.codes != nullptr && c.source.size() > key.size() && c.source.starts_with(key) &&
                                    Fits(c, std::string_view(s).substr(byte[w] + c.source.size())));
            }
        }
        if (inWord) continue;
        out.append(s, byte[done], byte[i - 1] - byte[done]);
        out += te;
        out += a->kana;
        done = i;
    }
    if (done == 0) return std::string(text);
    out.append(s, byte[done], std::string::npos);
    return out;
}

std::string RewriteRaLessKuru(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    if (!HoldsMember(text, {dict::ClassMembers(HDTRANS_CLASS("contraction.ra-less-kuru"))})) return std::string(text);
    // The ら that the potential られ of an ichidan verb starts with.
    const std::string_view potential = word::Conjugation(7, 4);
    const std::string_view ra = potential.substr(0, text::DecodeRune(potential).size);
    const std::u32string rs = DecodeText(text);
    const std::string s = EncodeText(rs);
    const std::vector<size_t> byte = EncodedOffsets(rs);
    std::string out;
    size_t done = 0;
    for (size_t i = 1; i + 1 < rs.size(); i++) {
        if (dict::StartsWithMember(HDTRANS_CLASS("contraction.ra-less-kuru"), std::string_view(s).substr(byte[i])) == 0) continue;
        size_t from = i;
        while (from > 0 && i - from < kLongestStem && (IsKanjiRune(rs[from - 1]) || IsHiraganaRune(rs[from - 1]))) from--;
        while (from + 1 < i && !TeForm(rs, from, i, ctx, snap)) from++;
        if (from + 1 >= i) continue;
        out.append(s, byte[done], byte[i + 1] - byte[done]);
        out += ra;
        done = i + 1;
    }
    if (done == 0) return std::string(text);
    out.append(s, byte[done], std::string::npos);
    return out;
}

namespace {

// What follows the れ of an ichidan potential said without its ら: the forms of the potential stem
// (逃げれる, 起きれない, 来れた, 見れて, 寝れます, 起きれず, 起きれん, 起きれねえ, 起きれそう), not
// the conditional ば (考えれば) or the northern imperative standing alone (やめれ).
constexpr std::string_view kRaLessAfter[] = {"る", "な", "た", "て", "ま", "ず", "ん", "ね", "そう"};

// Whether a word of the dictionary that starts the text s at byte reaches the byte offset at.
bool WordReaches(std::string_view s, size_t byte, size_t at, const LineContext& ctx, const dict::Snapshot& snap) {
    const dict::Candidates rd = snap.GetWordInfo(s.substr(byte), dict::LookupMode::General, ctx.lookup);
    for (const dict::Candidate& c : rd.list) {
        if (c.codes != nullptr && byte + c.source.size() >= at && s.substr(byte).starts_with(c.source)) return true;
    }
    return false;
}

// Whether a verb of the dictionary that starts the text s at byte has a form there that reaches the
// byte offset at: the plain reading of a れ (畳まれる of 畳む, 取れる of 取る, たたまれない of たたむ).
bool PlainVerbOver(std::string_view s, size_t byte, size_t at, const LineContext& ctx, const dict::Snapshot& snap) {
    const std::string_view text = s.substr(byte);
    const dict::Candidates rd = snap.GetWordInfo(text, dict::LookupMode::General, ctx.lookup);
    for (const dict::Candidate& c : rd.list) {
        if (c.codes == nullptr || c.codes->part.Tag() != 'M' || c.codes->part.ClassDigit() != '4' || !text.starts_with(c.source)) {
            continue;
        }
        const std::string_view rest = text.substr(c.source.size());
        for (int branch = 0; branch < word::kConjugationBranches; branch++) {
            const std::string_view form = word::Conjugation(c.codes->part.VerbKind(), branch);
            if (!form.empty() && rest.starts_with(form) && byte + c.source.size() + form.size() >= at) return true;
        }
    }
    return false;
}

// Whether the stem from..i of hiragana is the end of a particle of particle.kana-word-after that starts before it, after
// which a word in kana starts: the で of まで (朝までれんしゅう 아침까지 연습, not 朝ま + 出られ).
bool StemEndsParticle(std::string_view s, const std::u32string& rs, const std::vector<size_t>& byte, size_t from, size_t i) {
    for (size_t k = from; k < i; k++) {
        if (!IsHiraganaRune(rs[k])) return false;
    }
    return dict::EndsWithMember(HDTRANS_CLASS("particle.kana-word-after"), s.substr(0, byte[i])) > byte[i] - byte[from];
}

// Whether head, the text of a sentence before a verb, has a subject は, が or も after a person the
// speaker honours (honorific.honoured-person: 社長は, 王子様が), as the word stage reads the respect of
// られる (grammar.cpp RespectfulReading).
bool HonouredSubjectBefore(std::string_view head) {
    std::size_t start = 0;
    for (const std::string_view mark : {"。", "！", "？", "!", "?", "「", "」", "『", "』"}) {
        if (const std::size_t m = head.rfind(mark); m != std::string_view::npos) start = std::max(start, m + mark.size());
    }
    head = head.substr(start);
    for (std::size_t at = 0; at < head.size(); at += text::DecodeRune(head.substr(at)).size) {
        for (const std::string_view p : {"は", "が", "も"}) {
            if (head.substr(at).starts_with(p) && dict::EndsWithMember(HDTRANS_CLASS("honorific.honoured-person"), head.substr(0, at)) > 0) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

std::string RewriteRaLessIchidan(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    constexpr std::string_view kRe = "れ", kRu = "る", kCan = "ることができ";
    if (text.find(kRe) == std::string_view::npos) return std::string(text);
    // The ら that the potential られ of an ichidan verb starts with.
    const std::string_view potential = word::Conjugation(7, 4);
    const std::string_view ra = potential.substr(0, text::DecodeRune(potential).size);
    const std::u32string rs = DecodeText(text);
    const std::string s = EncodeText(rs);
    const std::vector<size_t> byte = EncodedOffsets(rs);
    std::string out;
    size_t done = 0;
    for (size_t i = 1; i + 1 < rs.size(); i++) {
        if (rs[i] != U'れ' || StartLength(std::string_view(s).substr(byte[i + 1]), kRaLessAfter) == 0) continue;
        size_t from = i;
        while (from > 0 && i - from < kLongestStem && (IsKanjiRune(rs[from - 1]) || IsHiraganaRune(rs[from - 1]))) from--;
        // The longest stem first; a word of the dictionary over the れ from where a stem would start
        // (入れる, 切れない, 呆れない, 忘れない) keeps the text.
        bool found = false;
        for (; from < i; from++) {
            if (WordReaches(s, byte[from], byte[i + 1], ctx, snap)) break;
            const std::string stem = s.substr(byte[from], byte[i] - byte[from]);
            if (VerbStem(stem, kRu, ctx, snap)) {
                found = !PlainVerbOver(s, byte[from], byte[i + 1], ctx, snap) && !StemEndsParticle(s, rs, byte, from, i);
                break;
            }
        }
        if (!found) continue;
        out.append(s, byte[done], byte[i] - byte[done]);
        // The ら-less form is only ever the potential: after an honoured subject, where the word stage
        // would read られる as respect (社長は起きられる 일어나신다), it is ることができ (일어날 수가 있다).
        // A negative stays られ: the word stage reads it as the potential (社長は起きられない).
        const std::string_view after = std::string_view(s).substr(byte[i + 1]);
        const bool negative = after.starts_with("な") || after.starts_with("ず") || after.starts_with("ん") || after.starts_with("ね");
        if (!negative && HonouredSubjectBefore(std::string_view(s).substr(0, byte[from]))) {
            out += kCan;
            done = i + 1;
        } else {
            out += ra;
            done = i;
        }
    }
    if (done == 0) return std::string(text);
    out.append(s, byte[done], std::string::npos);
    return out;
}

std::string RewriteContractedNo(std::string_view text, const dict::Snapshot& snap) {
    constexpr std::string_view kNo = "の";
    if (!HoldsMember(text, {dict::ClassMembers(HDTRANS_CLASS("contraction.n-no"))})) return std::string(text);
    const std::u32string rs = DecodeText(text);
    const std::string s = EncodeText(rs);
    const std::vector<size_t> byte = EncodedOffsets(rs);
    std::string out;
    size_t done = 0;
    for (size_t i = 1; i < rs.size(); i++) {
        if (!IsKanjiRune(rs[i - 1]) && !IsKatakanaRune(rs[i - 1])) continue;
        const std::string_view rest = std::string_view(s).substr(byte[i]);
        // The characters of the member.
        const size_t length = DecodeText(rest.substr(0, dict::StartsWithMember(HDTRANS_CLASS("contraction.n-no"), rest))).size();
        // A member that ends in kanji goes on as a word before more kanji (いったん中断).
        if (length == 0 || (IsKanjiRune(rs[i + length - 1]) && i + length < rs.size() && IsKanjiRune(rs[i + length]))) continue;
        size_t start = i;
        while (start > 0 && i - start < kLongestStem && (IsKanjiRune(rs[start - 1]) || IsKatakanaRune(rs[start - 1]))) start--;
        bool noun = false, word = false;
        for (size_t w = start; w < i && !word; w++) {
            const std::string spanned = s.substr(byte[w], byte[i + length] - byte[w]);
            word = !snap.RetrieveRecords(spanned, dict::LookupMode::General).empty();
            const std::string head = s.substr(byte[w], byte[i] - byte[w]);
            for (const dict::Candidate& c : snap.RetrieveRecords(head, dict::LookupMode::General)) {
                noun = noun || (c.codes != nullptr && c.codes->part.Tag() == 'N');
            }
        }
        if (!noun || word) continue;
        out.append(s, byte[done], byte[i] - byte[done]);
        out += kNo;
        done = i + 1;
    }
    if (done == 0) return std::string(text);
    out.append(s, byte[done], std::string::npos);
    return out;
}

namespace {

// The verb kinds and form branches of word::Conjugation that a contracted ん or っ stands in.
constexpr int kIchidan = 7, kRaGodan = 8, kSuru = 9, kKuru = 11, kKuruKanji = 13;
constexpr int kPrefixSuru = 50, kPrefixKuru = 100, kPrefixKuruKanji = 150;  // the groups of word::PrefixForm
constexpr int kDictionaryForm = 0, kPassive = 1, kCausative = 2, kPotential = 4, kPastBranch = 6, kTeBranch = 7, kNegativeStem = 8, kStemForm = 10;

// Filters of the verbs that VerbFormIs counts, by kind and codes (none for する and くる).
bool Godan(int kind, const dict::Codes*) { return kind >= 0 && kind <= kRaGodan && kind != kIchidan; }
bool AnyKind(int, const dict::Codes*) { return true; }
bool IchidanKind(int kind, const dict::Codes*) { return kind == kIchidan; }
bool RaGodanKind(int kind, const dict::Codes*) { return kind == kRaGodan; }
bool IchidanOrKuru(int kind, const dict::Codes*) { return kind == kIchidan || kind == kKuruKanji; }
bool IchidanOrAnyKuru(int kind, const dict::Codes*) { return kind == kIchidan || kind == kKuru || kind == kKuruKanji; }
bool SuruKind(int kind, const dict::Codes*) { return kind == kSuru; }
// Whether rest is か, then drawn or clipped kana (kana.drawn-out, mark.clip), then an exclamation
// mark (か！, かッ!!, かぁ！).
bool ReproachKa(std::string_view rest) {
    if (!rest.starts_with("か")) return false;
    rest.remove_prefix(std::string_view("か").size());
    for (;;) {
        const std::size_t size = text::DecodeRune(rest).size;
        if (size == 0) return false;
        const std::string_view rune = rest.substr(0, size);
        if (rune == "！" || rune == "!") return true;
        if (!dict::InClass(HDTRANS_CLASS("kana.drawn-out"), rune) && !dict::InClass(HDTRANS_CLASS("mark.clip"), rune)) {
            return false;
        }
        rest.remove_prefix(size);
    }
}

// The verbs whose dictionary form a ん before な says: not a godan verb in る, whose ん before な is as
// often the imperative り (頑張んなよ 頑張りなよ).
bool ProhibitedKind(int kind, const dict::Codes*) { return kind == kIchidan || kind == kSuru || kind == kKuru || kind == kKuruKanji; }
// A verb of ability (できる, 食える with the gram code Ke), which no prohibition takes.
bool AbilityVerb(int, const dict::Codes* c) { return c != nullptr && c->gram.HasCode("Ke"); }

// Whether form is the form branch of a verb of the dictionary whose kind passes keep: the verb's
// stem and that form spell it whole. する, くる and 来る count by their forms.
bool VerbFormIs(std::string_view form, int branch, bool (*keep)(int, const dict::Codes*), const LineContext& ctx,
                const dict::Snapshot& snap) {
    for (const auto& [group, kind] : {std::pair{kPrefixSuru, kSuru}, {kPrefixKuru, kKuru}, {kPrefixKuruKanji, kKuruKanji}}) {
        if (const std::string_view f = word::PrefixForm(group + branch); !f.empty() && form == f && keep(kind, nullptr)) return true;
    }
    const dict::Candidates rd = snap.GetWordInfo(form, dict::LookupMode::General, ctx.lookup);
    for (const dict::Candidate& c : rd.list) {
        if (c.codes == nullptr || c.codes->part.Tag() != 'M' || c.codes->part.ClassDigit() != '4') continue;
        const int kind = c.codes->part.VerbKind();
        if (c.source.empty() || !form.starts_with(c.source) || !keep(kind, c.codes)) continue;
        if (form.substr(c.source.size()) == word::Conjugation(kind, branch)) return true;
    }
    return false;
}

// Whether a word of the dictionary that starts in [start, at) of the text s (with the byte offsets
// byte of its characters) goes on past at.
bool InsideWord(std::string_view s, const std::vector<size_t>& byte, size_t start, size_t at, const LineContext& ctx,
                const dict::Snapshot& snap) {
    for (size_t w = start; w < at; w++) {
        const dict::Candidates rd = snap.GetWordInfo(s.substr(byte[w]), dict::LookupMode::General, ctx.lookup);
        for (const dict::Candidate& c : rd.list) {
            if (c.codes != nullptr && byte[w] + c.source.size() > byte[at] && s.substr(byte[w]).starts_with(c.source)) return true;
        }
    }
    return false;
}

// What a ん or っ says by the text after it.
enum class Says {
    None,
    Ru,        // the る of the dictionary form, before the な of a prohibition
    RuTsu,     // the る of the dictionary form said っ, before から
    Nai,       // the ら of a negative stem or the れ of a stem, before ない (or ねえ)
    Negative,  // the negative ない after an ichidan or potential stem
    PotentialEnd,   // the negative ない after a potential stem, ending the sentence
    PotentialPast,  // the な of the negative past なかった after a potential stem
    GodanNen,       // the negative ない after the negative stem of a godan verb, before Kansai ねん
    RuNoda,         // the る of the dictionary form and the ん of んだ, before its だ
    RuNo,           // the る of the dictionary form of a verb of no ability, before の
    RuNoAbility,    // the same of any verb
};

// Whether stem and る is a verb that a prohibition takes, not one of ability or of a perceived state (想像できんな is できないな,
// 見えんな 見えないな).
bool ProhibitionStem(const std::string& stem, const LineContext& ctx, const dict::Snapshot& snap) {
    return VerbFormIs(stem + "る", kDictionaryForm, ProhibitedKind, ctx, snap) &&
           !VerbFormIs(stem + "る", kDictionaryForm, AbilityVerb, ctx, snap) &&
           !dict::InClass(HDTRANS_CLASS("verb.observed-state"), stem);
}

// Whether stem says that one can: the られ of an ichidan verb (いられ, not the passive なぐられ of なぐる), or the え of a godan
// verb that is no verb of its own (ごまかせ, not つづけ).
bool AbilityStem(const std::string& stem, const LineContext& ctx, const dict::Snapshot& snap) {
    if (VerbFormIs(stem, kPotential, IchidanOrKuru, ctx, snap)) return true;
    if (stem.ends_with("られ")) return !VerbFormIs(stem, kPassive, Godan, ctx, snap);
    return VerbFormIs(stem, kPotential, Godan, ctx, snap) && !VerbFormIs(stem + "る", kDictionaryForm, IchidanKind, ctx, snap);
}

// The kana that the ん or っ says after stem, a verb's text before it, or "" for none.
std::string_view ContractedKana(Says says, std::string_view stem, const std::u32string& rs, size_t from,
                                size_t i, const LineContext& ctx, const dict::Snapshot& snap) {
    constexpr std::string_view kRu = "る", kRa = "ら", kRe = "れ", kNai = "ない", kRun = "るん";
    const std::string s(stem);
    // A stem of two kana or more without kanji is too often a word of its own (もがみん, せつぶん);
    // only the て form before the contracted いられる is read there (やってらんねえ).
    const bool kanaOnly = i - from > 1 && std::none_of(rs.begin() + static_cast<std::ptrdiff_t>(from),
                                                       rs.begin() + static_cast<std::ptrdiff_t>(i), IsKanjiRune);
    if (kanaOnly) {
        if (says == Says::Nai && stem.ends_with(kRa) && from + 2 < i && TeForm(rs, from, i - 1, ctx, snap)) return kRe;
        // The され and させ of する after its noun (入部させんの？, オーディションされんの？).
        const bool suru = s == word::PrefixForm(kPrefixSuru + kPassive) || s == word::PrefixForm(kPrefixSuru + kCausative);
        if (suru && from > 0 && (IsKanjiRune(rs[from - 1]) || IsKatakanaRune(rs[from - 1])) &&
            (says == Says::RuNoda || says == Says::RuNo || says == Says::RuNoAbility)) {
            return says == Says::RuNoda ? kRun : kRu;
        }
        // An ichidan verb of three kana or more (くっつけんのよ; the prohibition of ふざけんなって). A stem in え before な as often
        // says what one can do or perceives (わらえんな, きこえんな).
        const bool prohibited = says == Says::Ru && rs[i - 1] != U'え' && ProhibitionStem(s, ctx, snap) && !AbilityStem(s, ctx, snap);
        if ((says == Says::RuNoda || says == Says::RuNo || says == Says::RuNoAbility || prohibited) && i - from >= 3 &&
            RuneIn(rs[i - 1], U"えけせてねへめれげぜでべぺ") &&
            VerbFormIs(s + std::string(kRu), kDictionaryForm, IchidanKind, ctx, snap)) {
            return says == Says::RuNoda ? kRun : kRu;
        }
        if (says == Says::RuTsu && TeForm(rs, from, i, ctx, snap)) return kRu;
        return {};
    }
    switch (says) {
        case Says::Ru:
            if (ProhibitionStem(s, ctx, snap)) return kRu;
            // The potential of a godan verb takes no prohibition either: its ん is the negative (許せんな 許せないな).
            if (VerbFormIs(s, kPotential, Godan, ctx, snap)) return kNai;
            return {};
        case Says::RuTsu:
            if (s == "で") return {};  // でっけど, a slurred ですけど
            if (VerbFormIs(s + std::string(kRu), kDictionaryForm, AnyKind, ctx, snap) || VerbFormIs(s, kPassive, AnyKind, ctx, snap) ||
                TeForm(rs, from, i, ctx, snap)) {
                return kRu;
            }
            return {};
        case Says::RuNoda:
        case Says::RuNo:
        case Says::RuNoAbility: {
            const bool own = VerbFormIs(s + std::string(kRu), kDictionaryForm, IchidanOrKuru, ctx, snap);
            // The slurred い of an adjective (臭えんだよ 臭いんだよ), not the potential of 臭う.
            if (!own && rs[i - 1] == U'え') {
                const std::string adjective = EncodeText(std::u32string_view(rs).substr(from, i - 1 - from));
                for (const dict::Candidate& c : snap.GetWordInfo(adjective, dict::LookupMode::General, ctx.lookup).list) {
                    if (c.codes != nullptr && c.source == adjective && c.codes->part.ClassDigit() == '7') return {};
                }
            }
            const bool passive = VerbFormIs(s, kPassive, AnyKind, ctx, snap) || VerbFormIs(s, kCausative, AnyKind, ctx, snap);  // or causative
            const bool potential = VerbFormIs(s, kPotential, Godan, ctx, snap) || VerbFormIs(s, kPotential, IchidanOrKuru, ctx, snap);
            if (!own && !passive && !potential) return {};
            if (says == Says::RuNoda) return kRun;
            // What is seen or known denies itself before の (そうは見えんのよ, かもしれんの).
            if (dict::InClass(HDTRANS_CLASS("verb.observed-state"), s)) return {};
            const bool ability = potential || VerbFormIs(s + std::string(kRu), kDictionaryForm, AbilityVerb, ctx, snap);
            // The られ of an ichidan verb is as often the negative of what one cannot do (信じられんの？).
            if (potential && VerbFormIs(s, kPotential, IchidanOrKuru, ctx, snap)) return {};
            return ability && says == Says::RuNo ? std::string_view() : kRu;
        }
        case Says::Nai:
            // The られ of an ichidan or くる verb, or of the いる after a て form (信じらんない,
            // やってらんない); the ら of a godan verb in る (分かんない); the れ ending the stem of an
            // ichidan verb (くんない, しんない).
            if (stem.ends_with(kRa) &&
                (VerbFormIs(s + std::string(kRe), kPotential, IchidanOrKuru, ctx, snap) ||
                 VerbFormIs(s + std::string(kRe), kPassive, IchidanOrKuru, ctx, snap) ||
                 (from + 2 < i && TeForm(rs, from, i - 1, ctx, snap)))) {
                return kRe;
            }
            // After かも the し is that of しれない, not of 知らない (かもしんない).
            if (s == "し" && from >= 2 && rs[from - 2] == U'か' && rs[from - 1] == U'も') return kRe;
            if (VerbFormIs(s + std::string(kRa), kNegativeStem, RaGodanKind, ctx, snap)) return kRa;
            if (VerbFormIs(s + std::string(kRe), kStemForm, IchidanKind, ctx, snap)) return kRe;
            return {};
        case Says::Negative:
            if (VerbFormIs(s, kNegativeStem, IchidanOrKuru, ctx, snap) || VerbFormIs(s, kPotential, Godan, ctx, snap)) {
                return kNai;
            }
            return {};
        case Says::PotentialEnd:
        case Says::PotentialPast:
            // The potential of a godan verb (許せん 許せない, 言い返せんかった 言い返せなかった) or the られ of
            // an ichidan one (信じられんかった); the stem of an ichidan verb of the dictionary keeps its ん,
            // which the end rows read (思えん, 見えんかった).
            if (VerbFormIs(s + std::string(kRu), kDictionaryForm, IchidanKind, ctx, snap)) return {};
            if (VerbFormIs(s, kPotential, Godan, ctx, snap) || VerbFormIs(s, kPotential, IchidanOrKuru, ctx, snap)) {
                return says == Says::PotentialPast ? std::string_view("な") : kNai;
            }
            return {};
        case Says::GodanNen: return {};
        case Says::None: break;
    }
    return {};
}

// Whether text, the kana stem before a Kansai へん (and the kanji before it), is a form of a verb of the
// dictionary that the negative ない follows: the stem of an ichidan verb (くれ, なれ, 足り), the ichidan stem
// before a られ (合わせられ, やめられ), the negative stem of a godan verb (なら, つか) or its potential (もらえ).
bool KansaiNegativeStem(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    const std::string s(text);
    if (VerbFormIs(s + "る", kDictionaryForm, IchidanKind, ctx, snap)) return true;
    if (s.ends_with("られ") && VerbFormIs(s.substr(0, s.size() - std::string_view("られ").size()) + "る", kDictionaryForm,
                                         IchidanKind, ctx, snap)) {
        return true;
    }
    return VerbFormIs(s, kNegativeStem, Godan, ctx, snap) || VerbFormIs(s, kPotential, Godan, ctx, snap);
}

}  // namespace

// The Kansai negative へん after a kana stem the spoken forms leave (足りへん, ならへん, くれへん,
// もらえへん, 合わせられへん, 格好がつかへん) or a stem in katakana (バレへん) as ない; KansaiNegativeTail after it reads with it.
std::string RewriteKansaiNegativeKana(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    constexpr std::string_view kHen = "へん";
    if (!ctx.dialectForms || text.find(kHen) == std::string_view::npos) return std::string(text);
    const std::u32string rs = DecodeText(text);
    const std::string s = EncodeText(rs);
    const std::vector<size_t> byte = EncodedOffsets(rs);
    std::string out;
    size_t done = 0;
    for (size_t h = 1; h + 1 < rs.size(); h++) {
        if (rs[h] != U'へ' || rs[h + 1] != U'ん') continue;
        const std::string_view head = std::string_view(s).substr(0, byte[h]);
        // The polite まへん is the word stage's; the へん of 辺 after ここら, そこら, あそこら, どこら.
        if (rs[h - 1] == U'ま' || head.ends_with("ここら") || head.ends_with("そこら") || head.ends_with("どこら")) continue;
        // The へんな of 変な before a noun in kanji or katakana (またへんな奴).
        if (h + 3 < rs.size() && rs[h + 2] == U'な' && (IsKanjiRune(rs[h + 3]) || IsKatakanaRune(rs[h + 3]))) continue;
        // The へんだ of 変だ (またへんだ): だ or です never follows the negative, but だけ, だろ and でしょ do (見せへんだけ).
        if (dict::MemberAtStart(HDTRANS_CLASS("dialect.after-hen-word"), std::string_view(s).substr(byte[h + 2])).note == "word") continue;
        size_t hs = h;
        while (hs > 0 && h - hs < 12 && IsHiraganaRune(rs[hs - 1])) hs--;
        size_t ks = hs;
        while (ks > 0 && hs - ks < 3 && IsKanjiRune(rs[ks - 1])) ks--;
        bool found = false;
        if (ks == hs) {
            // A run of katakana, alone or before the kana, spells the stem in the place of its hiragana (バレへん, ハマらへん).
            size_t run = hs;
            while (run > 0 && IsKatakanaRune(rs[run - 1])) run--;
            found = run < hs && run + 1 < h &&
                    KansaiNegativeStem(KatakanaToHiragana(std::string_view(s).substr(byte[run], byte[h] - byte[run])), ctx, snap);
        }
        // The verb starts at a kanji before the kana, where the kana start, or after a particle or a て
        // form among them (脱いでくれへん, 格好がつかへん), and spans two characters or more.
        for (size_t st = ks; st + 1 < h && !found; st++) {
            if (st > hs && !In(rs[st - 1], U"がをにはもてでと")) continue;
            found = KansaiNegativeStem(std::string_view(s).substr(byte[st], byte[h] - byte[st]), ctx, snap);
        }
        if (!found) continue;
        size_t end = h + 2;
        std::string_view negative = "ない";
        const std::string_view rest = std::string_view(s).substr(byte[end]);
        if (rest.starts_with("かった")) {
            negative = "なかった";
            end += 3;
        } else if (const NegativeTail t = KansaiNegativeTail(rest); t.length > 0) {
            negative = t.negative;
            end += text::RuneCount(rest.substr(0, t.length));
        }
        out.append(s, byte[done], byte[h] - byte[done]);
        out += negative;
        done = end;
        h = end - 1;
    }
    if (done == 0) return std::string(text);
    out.append(s, byte[done], std::string::npos);
    return out;
}

namespace {

// Whether a standalone いざ stands before pos in its sentence, since the last 。！？ or bracket: one after no hiragana
// and before a kanji, a comma or a space, not the いざ of いざとなったら, いざという時, いざこざ or いざかや. A ん before と
// there is the literary volitional (いざ行かんと思う), no negative.
bool IzaBefore(std::string_view s, size_t pos) {
    constexpr std::string_view kIza = "いざ";
    const std::string_view head = s.substr(0, pos);
    size_t clause = 0;
    for (const std::string_view mark : {"。", "！", "？", "!", "?", "「", "」", "『", "』"}) {
        if (const size_t m = head.rfind(mark); m != std::string_view::npos) clause = std::max(clause, m + mark.size());
    }
    for (size_t at = head.find(kIza, clause); at != std::string_view::npos; at = head.find(kIza, at + kIza.size())) {
        if (at > 0 && IsHiraganaRune(LastRune(s.substr(0, at)).cp)) continue;
        const std::string_view after = s.substr(at + kIza.size());
        if (after.empty()) continue;
        const char32_t next = text::DecodeRune(after).cp;
        if (IsKanjiRune(next) || RuneIn(next, U"、，, 　")) return true;
    }
    return false;
}

// Whether the ん at i ends a noun of the dictionary of three kana or more, which the kana stem at from only cuts: one that starts before the
// stem (かいじけん 怪事件, no いじける) or, before だ, after the は of これは or それは that the stem takes (これは|じけんだ 事件だ, no はじける).
// There a row of dicts/kana.tsv does not count, for the word stage reads the verb (これはじめんだよ 始めるんだよ, no 地面).
bool NounOverStem(const std::string& s, const std::u32string& rs, const std::vector<size_t>& byte, size_t from, size_t i, bool beforeDa,
                  const LineContext& ctx, const dict::Snapshot& snap) {
    constexpr size_t kLongestNoun = 12, kShortestNoun = 3;  // runes
    const auto nounFrom = [&](size_t at, bool kanaRows) {
        const dict::Candidates rd = snap.GetWordInfo(std::string_view(s).substr(byte[at]), dict::LookupMode::General, ctx.lookup);
        return std::any_of(rd.list.begin(), rd.list.end(), [&](const dict::Candidate& c) {
            return c.codes != nullptr && c.codes->part.TagIn("NI") && (kanaRows || c.user == nullptr || !c.user->kana) &&
                   c.source.size() == byte[i + 1] - byte[at] && std::string_view(s).substr(byte[at]).starts_with(c.source);
        });
    };
    for (size_t at = from; at > 0 && i - at < kLongestNoun && IsHiraganaRune(rs[at - 1]);) {
        if (nounFrom(--at, true)) return true;
    }
    return beforeDa && rs[from] == U'は' && i - from >= kShortestNoun && nounFrom(from + 1, false) &&
           dict::EndsWithMember(HDTRANS_CLASS("pronoun.demonstrative"), std::string_view(s).substr(0, byte[from])) > 0;
}

// Whether the せ before the ん or ぬ at i of rs (s, with the byte offsets byte) is the old negative stem of する:
// after は, も or を that follow a word (許しはせん, 何もせん, 支度をせん), after こと, そう or そんなん (そんなことせん, そうせん), or after a
// verb of する of the dictionary (気にせん) or a noun of an act (Hd: 勉強せん, 容赦せぬ) of two characters or more,
// and before the end, a mark, a kanji or the kana of an ending or particle (せんぞ, せんかった, せんのか). Not a word
// that goes on in kana (せんせい, せんぱい, せんべい), after one kanji, whose する conjugates otherwise (愛せん), the
// potential of a godan verb in す (許せん, 誤魔化せん), a word of the dictionary that spans the せ and its ん or ぬ
// (如何せん, 処方せん, 予期せぬ), or the literary volitional of a spell where it ends the clause (浄化せん！:
// verb.chant-volitional).
bool OldSuruNegative(const std::u32string& rs, const std::string& s, const std::vector<size_t>& byte, size_t i,
                     const LineContext& ctx, const dict::Snapshot& snap) {
    const size_t se = i - 1;
    if (se == 0 || rs[se] != U'せ') return false;
    const bool kanaAfter = i + 1 < rs.size() && (IsHiraganaRune(rs[i + 1]) || IsKatakanaRune(rs[i + 1]));
    if (kanaAfter && std::u32string_view(U"ぞよわかのなねでとさしけじやがもは").find(rs[i + 1]) == std::u32string_view::npos &&
        !std::u32string_view(rs).substr(i + 1).starts_with(U"だろ")) {
        return false;
    }
    // せんじ but for せんじゃ is 煎じる written in kana (お茶をせんじる, 薬はせんじて), not the negative of する.
    if (i + 1 < rs.size() && rs[i + 1] == U'じ' && !(i + 2 < rs.size() && rs[i + 2] == U'ゃ')) return false;
    // After a particle or こと the せ may start a noun in kana: a word of the dictionary that starts there and goes
    // on past the kana after the ん (せんしゅ, せんじつ, せんもんか), but for one that ends with an ending after the
    // ん before the end, a mark or a sentence particle (せんねん, せんのう, せんじゃろう; not せんのうだ), and せんぞ
    // before a case particle (せんぞが).
    const auto noun = [&] {
        const std::u32string_view rest = std::u32string_view(rs).substr(i + 1);
        if (rest.starts_with(U"ぞ") && rest.size() > 1 && std::u32string_view(U"がをにの").find(rest[1]) != std::u32string_view::npos) {
            return true;
        }
        for (const dict::Candidate& c : snap.GetWordInfo(std::string_view(s).substr(byte[se]), dict::LookupMode::General, ctx.lookup).list) {
            if (c.codes == nullptr || !std::string_view(s).substr(byte[se]).starts_with(c.source) || i + 2 >= byte.size() ||
                byte[se] + c.source.size() <= byte[i + 2]) {
                continue;
            }
            bool ending = false;
            for (const std::u32string_view e : {U"ねん", U"のう", U"もん", U"じゃ", U"かい"}) {
                const char32_t next = rest.size() > e.size() ? rest[e.size()] : 0;
                ending = ending || (rest.starts_with(e) && byte[se] + c.source.size() == byte[i + 1 + e.size()] &&
                                    (next == 0 || std::u32string_view(U"よねなぞかわさろ").find(next) != std::u32string_view::npos ||
                                     !(IsHiraganaRune(next) || IsKatakanaRune(next) || IsKanjiRune(next))));
            }
            if (!ending) return true;
        }
        return false;
    };
    if ((rs[se - 1] == U'は' || rs[se - 1] == U'も' || rs[se - 1] == U'を') && se >= 2 &&
        (IsKanjiRune(rs[se - 2]) || IsHiraganaRune(rs[se - 2]) || IsKatakanaRune(rs[se - 2]))) {
        return !noun();
    }
    const std::u32string_view before(rs.data(), se);
    if (before.ends_with(U"こと") || before.ends_with(U"そう") || before.ends_with(U"んなん")) return !noun();  // そんなんせんでええ
    size_t start = se;
    while (start > 0 && se - start < kLongestStem &&
           (IsKanjiRune(rs[start - 1]) || IsKatakanaRune(rs[start - 1]) || rs[start - 1] == U'に')) {
        start--;
    }
    if (start == se) return false;
    const std::string_view head = std::string_view(s).substr(0, byte[se]);
    if (!kanaAfter && dict::EndsWithMember(HDTRANS_CLASS("verb.chant-volitional"), head) > 0) return false;
    for (size_t w = start; w < se; w++) {
        for (const dict::Candidate& c : snap.GetWordInfo(std::string_view(s).substr(byte[w]), dict::LookupMode::General, ctx.lookup).list) {
            if (c.codes != nullptr && byte[w] + c.source.size() > byte[i] && std::string_view(s).substr(byte[w]).starts_with(c.source)) {
                return false;
            }
        }
    }
    for (size_t from = start; from + 1 < se; from++) {
        const std::string_view stem = std::string_view(s).substr(byte[from], byte[se] - byte[from]);
        if (VerbFormIs(std::string(stem) + "せ", kPotential, Godan, ctx, snap)) return false;
        if (VerbFormIs(std::string(stem) + "し", kNegativeStem, SuruKind, ctx, snap)) return true;
        for (const dict::Candidate& c : snap.GetWordInfo(stem, dict::LookupMode::General, ctx.lookup).list) {
            if (c.codes != nullptr && c.source == stem && c.codes->part.Tag() == 'N' && c.codes->gram.HasCode("Hd")) return true;
        }
    }
    return false;
}

}  // namespace

bool IsDictionaryVerb(std::string_view form, const LineContext& ctx, const dict::Snapshot& snap) {
    return VerbFormIs(form, kDictionaryForm, AnyKind, ctx, snap);
}

bool IsDictionaryIchidan(std::string_view form, const LineContext& ctx, const dict::Snapshot& snap) {
    return VerbFormIs(form, kDictionaryForm, IchidanKind, ctx, snap);
}

bool IsDictionaryVowelStem(std::string_view stem, const LineContext& ctx, const dict::Snapshot& snap) {
    return !stem.empty() && VerbFormIs(stem, kStemForm, IchidanOrAnyKuru, ctx, snap);
}

bool EndsInDictionaryVerb(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap, bool strict) {
    // the hiragana that end text: the okurigana of a verb in kanji or katakana, or a verb in kana
    constexpr int kLongestKanaRun = 8;  // runes
    size_t kana = text.size();
    for (int n = 0; n < kLongestKanaRun && kana > 0 &&
                    (IsHiraganaRune(LastRune(text.substr(0, kana)).cp) || LastRune(text.substr(0, kana)).cp == U'ー');
         n++)
        kana -= LastRune(text.substr(0, kana)).size;
    const size_t okurigana = text::RuneCount(text.substr(kana));
    if (okurigana == 0) return false;
    const char32_t before = kana == 0 ? 0 : LastRune(text.substr(0, kana)).cp;
    if (kana > 0 && (IsKanjiRune(before) || IsKatakanaRune(before))) {
        // a verb of the dictionary whose stem ends in the kanji or katakana (気を抜く, ビビる, 盛り上がる), or
        // a longer form of a kanji verb (困らせる); not a name and one kana (翔く of 翔くん)
        size_t start = kana;
        for (int n = 0; n < 4 && start > 0; n++) {
            const char32_t c = LastRune(text.substr(0, start)).cp;
            if (!IsKanjiRune(c) && !IsKatakanaRune(c)) break;
            start -= LastRune(text.substr(0, start)).size;
            if (VerbFormIs(text.substr(start), kDictionaryForm, AnyKind, ctx, snap)) return true;
        }
        for (size_t at = kana; at < text.size(); at += text::DecodeRune(text.substr(at)).size)
            if (VerbFormIs(text.substr(at), kDictionaryForm, AnyKind, ctx, snap)) return true;
        return !strict && okurigana >= 2 && !snap.NamePerson(text.substr(0, text.size() - LastRune(text).size).substr(start));
    }
    // a verb in kana of three kana or more anywhere in the kana run (そんなせっつく), or a shorter one that starts
    // the run or follows a particle of particle.verb-boundary (ふざける, 冗談を言う); not two kana inside a longer kana
    // word (まく of おーしまく, a name and くん)
    for (size_t at = kana; at < text.size(); at += text::DecodeRune(text.substr(at)).size) {
        const bool boundary = at == kana || text::RuneCount(text.substr(at)) >= 3 ||
                              dict::InClassRune(HDTRANS_CLASS("particle.verb-boundary"), LastRune(text.substr(0, at)).cp);
        if (boundary && VerbFormIs(text.substr(at), kDictionaryForm, AnyKind, ctx, snap)) return true;
    }
    if (strict) return false;
    // A kana verb the dictionary lacks still counts (がっつく, わめく), but not where the kana before the last
    // one end in a person's name of the name layer or hold a long-vowel mark, as a name before くん does
    // (ゆきあくん, おーしまくん).
    const std::string_view head = text.substr(0, text.size() - LastRune(text).size);
    if (head.substr(kana).find("ー") != std::string_view::npos) return false;
    for (size_t at = head.size(); at > kana;) {
        at -= LastRune(head.substr(0, at)).size;
        const std::string_view name = head.substr(at);
        // the name starts the kana run or follows a particle (あら、ゆきあ|くん; not しこ inside ふかしこく)
        if (text::RuneCount(name) < 2 ||
            (at != kana && !dict::InClassRune(HDTRANS_CLASS("particle.verb-boundary"), LastRune(head.substr(0, at)).cp)))
            continue;
        if (snap.NamePerson(name)) return false;
        const std::vector<std::size_t> person = snap.PersonKeysAt(name);
        if (std::find(person.begin(), person.end(), name.size()) != person.end()) return false;
    }
    return true;
}

std::string RewriteContractedN(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    constexpr std::string_view kN = "ん", kSmallTsu = "っ", kNai = "ない";
    const std::span<const std::string_view> kara = dict::ClassMembers(HDTRANS_CLASS("contraction.tsu-ru"));
    if (text.find(kN) == std::string_view::npos && text.find("せぬ") == std::string_view::npos &&
        !HoldsMember(text, {kara}, {kSmallTsu})) {
        return std::string(text);
    }
    const std::u32string rs = DecodeText(text);
    const std::string s = EncodeText(rs);
    const std::vector<size_t> byte = EncodedOffsets(rs);
    // Whether rest starts with no kana, kanji or letter.
    const auto ends = [](std::string_view rest) {
        if (rest.empty()) return true;
        const char32_t r = text::DecodeRune(rest).cp;
        return !IsHiraganaRune(r) && !IsKatakanaRune(r) && !IsKanjiRune(r) && !text::IsLetter(r);
    };
    std::string out;
    size_t done = 0;
    for (size_t i = 1; i < rs.size(); i++) {
        const bool tsu = rs[i] == U'っ';
        if (rs[i] != U'ん' && rs[i] != U'ぬ' && !tsu) continue;
        const std::string_view rest = std::string_view(s).substr(byte[i + 1]);
        // The いけん of western speech is いけない, and いけんかった いけなかった: after the と, ちゃ or ば of an obligation or a
        // prohibition (行かないといけん, 食べちゃいけんのじゃ), and after は or も that follow a word (not the kana 拝見 of
        // では、はいけん), after て or where a clause starts before the end, a
        // mark or a final よ, ぞ, わ or ね (それはいけん, ああ、いけん！). The dictionary reads いけ alone as a negative
        // already, which the ん would deny again. Elsewhere before の or じゃ the ん may be the の of いける
        // (やっていけんのかな, 生きていけんじゃね).
        const auto afterWord = [&](size_t k) {  // rs[k] follows a word
            return k > 0 && (IsHiraganaRune(rs[k - 1]) || IsKatakanaRune(rs[k - 1]) || IsKanjiRune(rs[k - 1]));
        };
        if (rs[i] == U'ん' && ctx.dialectForms && i >= 2 && rs[i - 2] == U'い' && rs[i - 1] == U'け' &&
            ((i > 2 && RuneIn(rs[i - 3], U"とゃば")) ||
             ((i == 2 || RuneIn(rs[i - 3], U"てで、，,「『　 …‥") || (RuneIn(rs[i - 3], U"はも") && afterWord(i - 3))) &&
              (ends(rest) || rest.starts_with("かった") || SentenceFinalParticle(rest, "よ") > 0 ||
               SentenceFinalParticle(rest, "ぞ") > 0 || SentenceFinalParticle(rest, "わ") > 0 || SentenceFinalParticle(rest, "ね") > 0)))) {
            out.append(s, byte[done], byte[i] - byte[done]);
            out += rest.starts_with("かった") ? std::string_view("な") : kNai;
            done = i + 1;
            continue;
        }
        // The ん of a negative before a tail of KansaiNegativeTail reads with it (知らんで 知らないよ, 許せんで 許せないよ,
        // 勉強せんで 勉強しないよ, 知らんでも 知らなくても), and before any other で it is the ない of ないで (知らんで書くな).
        // Not the polite ませんで (すみませんでした), the の said ん after an adjective's い (強いんです, 痛いんで), では
        // (休めんではないか, read as written), nor a stem whose て form ends in that んで (浮かんで, 膨らんでも), which the
        // stem loop leaves.
        const NegativeTail tail = rs[i] == U'ん' && ctx.dialectForms ? KansaiNegativeTail(rest) : NegativeTail{};
        // A kana that ends a dictionary form, a past or the な of a noun (行くんです, 来たんで, 大変なんです) starts no
        // negative stem before the other で.
        const bool beforeDe = rs[i] == U'ん' && ctx.dialectForms &&
                              (tail.length > 0 || (rest.starts_with("で") && !RuneIn(rs[i - 1], U"うくぐすつぬぶむるただな"))) &&
                              !rest.starts_with("では") && rs[i - 1] != U'い' && !(i >= 2 && rs[i - 1] == U'せ' && rs[i - 2] == U'ま');
        // Writes the tail after the ない just written (whose い it rewrites) and moves done past it.
        const auto writeDe = [&] {
            if (!beforeDe || tail.length == 0) return;
            out.resize(out.size() - kNai.size());
            out += tail.negative;
            done += text::RuneCount(rest.substr(0, tail.length));
        };
        // The old negative せん or せぬ of する is しない (勉強せんぞ 勉強しないぞ, 気にせんかった 気にしなかった, 容赦せぬ),
        // but for the literary volitional before とする or がため (脱出せんとする) and the Kansai request of
        // んといて (気にせんといて).
        const bool volitional = rest.starts_with("とす") || rest.starts_with("とし") || rest.starts_with("とせ") ||
                                rest.starts_with("がため") || rest.starts_with("が為");
        if (!tsu && !volitional && !rest.starts_with("といて") && !(rest.starts_with("と") && IzaBefore(s, byte[i])) &&
            OldSuruNegative(rs, s, byte, i, ctx, snap)) {
            out.append(s, byte[done], byte[i - 1] - byte[done]);
            out += rest.starts_with("かっ") ? "しな" : "しない";
            done = i + 1;
            if (!rest.starts_with("かっ")) writeDe();
            continue;
        }
        if (rs[i] == U'ぬ') continue;
        Says says = Says::None;
        if (tsu) {
            if (dict::StartsWithMember(HDTRANS_CLASS("contraction.tsu-ru"), rest) > 0) says = Says::RuTsu;
        } else if (dict::StartsWithMember(HDTRANS_CLASS("contraction.n-ru"), rest) > 0 ||
                   (dict::StartsWithMember(HDTRANS_CLASS("contraction.n-ru-final"), rest) > 0 && ends(rest.substr(dict::StartsWithMember(HDTRANS_CLASS("contraction.n-ru-final"), rest))))) {
            says = Says::Ru;
        } else if (dict::StartsWithMember(HDTRANS_CLASS("contraction.n-ru-noda"), rest) > 0) {
            says = Says::RuNoda;
        } else if (dict::StartsWithMember(HDTRANS_CLASS("contraction.n-ru-no-ability"), rest) > 0) {
            says = Says::RuNoAbility;
        } else if (dict::StartsWithMember(HDTRANS_CLASS("contraction.n-ru-no"), rest) > 0) {
            says = Says::RuNo;
        } else if (dict::StartsWithMember(HDTRANS_CLASS("contraction.n-nai"), rest) > 0 || dict::StartsWithMember(HDTRANS_CLASS("contraction.n-nee"), rest) > 0) {
            says = Says::Nai;
        } else if (dict::StartsWithMember(HDTRANS_CLASS("contraction.n-negative"), rest) > 0 && dict::StartsWithMember(HDTRANS_CLASS("contraction.n-negative-not"), rest) == 0) {
            says = Says::Negative;
        } else if (const size_t final = dict::StartsWithMember(HDTRANS_CLASS("contraction.n-negative-final"), rest); final > 0 && ends(rest.substr(final))) {
            says = Says::Negative;
        } else if (beforeDe) {
            says = Says::Negative;
        } else if (std::u32string_view(U"えけせてねへめれげぜでべぺ").find(rs[i - 1]) != std::u32string_view::npos &&
                   (rest.starts_with("かった") || ends(rest) || SentenceFinalParticle(rest, "よ") > 0)) {
            // a potential stem ends in a kana of the え row, here also before a final よ (許せんよ 許せないよ)
            says = rest.starts_with("かった") ? Says::PotentialPast : Says::PotentialEnd;
        } else if (std::u32string_view(U"かがさたなばまらわ").find(rs[i - 1]) != std::u32string_view::npos && rest.starts_with("ねん")) {
            says = Says::GodanNen;
        }
        if (says == Says::None) continue;
        // These take a stem in a kana of the え row, which ends no past in んだ (読んだ, 死んだ).
        if ((says == Says::RuNoda || says == Says::RuNo || says == Says::RuNoAbility) && !RuneIn(rs[i - 1], U"えけせてねへめれげぜでべぺ")) continue;
        if (says == Says::Negative && rest.starts_with("と") && IzaBefore(s, byte[i])) continue;
        const bool nai = says == Says::Nai && dict::StartsWithMember(HDTRANS_CLASS("contraction.n-nai"), rest) > 0;
        size_t start = i;
        while (start > 0 && i - start < kLongestStem && (IsKanjiRune(rs[start - 1]) || IsHiraganaRune(rs[start - 1]))) start--;
        if (start == i) continue;
        std::string_view kana;
        size_t decided = start;  // the stem the last pass of the loop read
        for (size_t from = start; from < i && kana.empty(); from++) {
            decided = from;
            const std::string_view stem = std::string_view(s).substr(byte[from], byte[i] - byte[from]);
            // The ん after a dictionary form is the の said ん (書くんなら); the ん after the negative
            // stem of a godan verb is its negative (いかんな, 知らんぞ), read as such, but for one
            // before a written ない, which no negative takes (止まんない is 止まらない, not 止む). After a
            // stem with a kanji and before か, から, けど or し that negative is written ない, which the
            // word stage reads there (待たんか 待たないか, 分からんし 分からないし; not the かて of ても
            // in 喜ばんかて); and the ん after the past of a verb with a kanji before か is the の of a
            // question (来たんかい 来たのかい). Neither where a word in kanji that starts before the stem
            // goes on into it (the name or noun before the honorific さん of 主任さんから, 井出さんか).
            const bool kanji = std::any_of(rs.begin() + static_cast<std::ptrdiff_t>(from),
                                           rs.begin() + static_cast<std::ptrdiff_t>(i), IsKanjiRune);
            const bool inWord = from > 0 && IsKanjiRune(rs[from - 1]) && InsideWord(s, byte, start, from, ctx, snap);
            const bool godanNegative = !nai && VerbFormIs(stem, kNegativeStem, Godan, ctx, snap);
            if (!tsu && (VerbFormIs(stem, kDictionaryForm, AnyKind, ctx, snap) || godanNegative)) {
                // The question of an old speaker and the reproach before ！ keep their ん for the end
                // rows of んか (始まらんかのう, 黙らんか！), also with a drawn or clipped kana before the
                // mark (吐かんかッ!!, 持ってこんかぁ！).
                const bool endRow = rest.starts_with("かの") || ReproachKa(rest);
                // Before the な of a prohibition (n-ru) the ん after a negative stem whose stem and る is no verb is
                // the negative too (知らんな 知らないな; 止まんな is 止まるな).
                const bool negativeNa = says == Says::Ru && godanNegative &&
                                        !VerbFormIs(std::string(stem) + "る", kDictionaryForm, AnyKind, ctx, snap);
                if (godanNegative && kanji && !inWord &&
                    ((says == Says::Negative && !rest.starts_with("ぞ") && !rest.starts_with("わ") && !rest.starts_with("かて") &&
                      !endRow) ||
                     says == Says::GodanNen || negativeNa)) {
                    kana = kNai;
                }
                break;
            }
            if (!tsu && kanji && !inWord && says == Says::Negative && rest.starts_with("か") &&
                VerbFormIs(stem, kPastBranch, AnyKind, ctx, snap)) {
                kana = "の";
                break;
            }
            // A stem of one kana only after a particle or the て of a て form (気にすんな, してくんない,
            // 俺がやっから), where a clause starts before ない or ねえ (やんないと, これ　やんなきゃ), and す
            // of する after a noun (邪魔すんな); a kana after kanji is the end of another word there
            // (怖いんです).
            const bool clauseStart = from == 0 || !(IsHiraganaRune(rs[from - 1]) || IsKatakanaRune(rs[from - 1]) ||
                                                    IsKanjiRune(rs[from - 1]) || text::IsLetter(rs[from - 1]));
            if (i - from == 1 && !IsKanjiRune(rs[from]) && !(says == Says::Nai && clauseStart) &&
                !(from > 0 && dict::StartsWithMember(HDTRANS_CLASS("contraction.n-kana-stem-after"), std::string_view(s).substr(byte[from - 1])) > 0) &&
                !(rs[from] == U'す' && from > 0 && (IsKanjiRune(rs[from - 1]) || IsKatakanaRune(rs[from - 1])))) {
                continue;
            }
            // Not the end of a word in kanji that starts before the stem (天下 of 天下とらして).
            if (from > 0 && IsKanjiRune(rs[from - 1]) && InsideWord(s, byte, start, from, ctx, snap)) continue;
            // No word of the dictionary that starts with the stem and spans the ん (こんな, みんな,
            // ごめんな, すんなり); after the て of a て form a lone kana starts the auxiliary (してくんない
            // is no くん), and after かも the し is that of しれない (かもしんない, かもしんねえ).
            bool spanned = false, spannedPast = false;
            const bool afterTe = i - from == 1 && from > 0 &&
                                 (rs[from - 1] == U'て' || (rs[from] == U'し' && from > 1 && rs[from - 2] == U'か' && rs[from - 1] == U'も'));
            const dict::Candidates rd = snap.GetWordInfo(std::string_view(s).substr(byte[from]), dict::LookupMode::General, ctx.lookup);
            for (const dict::Candidate& c : rd.list) {
                if (c.codes == nullptr || !std::string_view(s).substr(byte[from]).starts_with(c.source)) continue;
                spanned = spanned || byte[from] + c.source.size() > byte[i];
                spannedPast = spannedPast || byte[from] + c.source.size() > byte[i + 1];
            }
            // Before a written ない a lone kana after a particle is a stem too where the word ends with the
            // ん (練習になんない is no なん; かかるとみんないい人 is みんな).
            if (spanned && !afterTe && !(nai && i - from == 1 && !spannedPast)) continue;
            kana = ContractedKana(says, stem, rs, from, i, ctx, snap);
            const bool kanaOnly = i - from > 1 && std::none_of(rs.begin() + static_cast<std::ptrdiff_t>(from),
                                                               rs.begin() + static_cast<std::ptrdiff_t>(i), IsKanjiRune);
            if (kanaOnly && !kana.empty() && (says == Says::RuNoda || says == Says::RuNo || says == Says::RuNoAbility) &&
                NounOverStem(s, rs, byte, from, i, says == Says::RuNoda, ctx, snap)) {
                kana = {};
                break;
            }
            // A verb's stem that takes none of these readings ends the search: the kana inside it
            // start no stem (でき of 想像できんな is no き). A stem of kana only, which is read only as a
            // て form, does not (になる of 練習になんない leaves the な after に), but for one of ability before な (まかせ
            // of ごまかせんな).
            if (kana.empty() && !kanaOnly && (VerbFormIs(std::string(stem) + "る", kDictionaryForm, AnyKind, ctx, snap) ||
                                 VerbFormIs(stem, kNegativeStem, AnyKind, ctx, snap))) {
                break;
            }
            if (kana.empty() && kanaOnly && says == Says::Ru && AbilityStem(std::string(stem), ctx, snap)) break;
        }
        if (kana.empty()) continue;
        // The stem that read the negative ends its て form in that んで (浮かんで): no negative.
        if (beforeDe && TeForm(rs, decided, i + 2, ctx, snap)) continue;
        out.append(s, byte[done], byte[i] - byte[done]);
        out += kana;
        done = i + 1;
        if (kana == kNai) writeDe();
        // ねえ after the ん is the casual ない, written as such.
        if (const size_t n = dict::StartsWithMember(HDTRANS_CLASS("contraction.n-nee"), rest); says == Says::Nai && n > 0 && dict::StartsWithMember(HDTRANS_CLASS("contraction.n-nai"), rest) == 0) {
            out += kNai;
            done += DecodeText(rest.substr(0, n)).size();
        }
    }
    if (done == 0) return std::string(text);
    out.append(s, byte[done], std::string::npos);
    return out;
}

std::string RewriteContractedOru(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    constexpr std::string_view kTo = "と", kDo = "ど", kTe = "て", kDe = "で", kO = "お";
    const std::span<const std::string_view> oru = dict::ClassMembers(HDTRANS_CLASS("contraction.te-oru"));
    if (!HoldsMember(text, {oru}, {kTo, kDo})) return std::string(text);
    const std::u32string rs = DecodeText(text);
    const std::string s = EncodeText(rs);
    const std::vector<size_t> byte = EncodedOffsets(rs);
    std::string out;
    size_t done = 0;
    for (size_t i = 1; i + 1 < rs.size(); i++) {
        if (rs[i] != U'と' && rs[i] != U'ど') continue;
        const std::string_view rest = std::string_view(s).substr(byte[i + 1]);
        if (dict::StartsWithMember(HDTRANS_CLASS("contraction.te-oru"), rest) == 0) continue;
        // The て form whose て or で the と or ど stands for, with the お of おる after it (聞いとる
        // 聞いておる, 読んどった 読んでおった, 苦労しとる 苦労しておる).
        const std::string_view te = rs[i] == U'と' ? kTe : kDe;
        size_t start = i;
        while (start > 0 && i - start < kLongestStem && (IsKanjiRune(rs[start - 1]) || IsHiraganaRune(rs[start - 1]))) start--;
        std::u32string spoken(rs.substr(0, i));
        spoken += DecodeText(te);
        // Whether a word of the dictionary starts at from and spans the と (見とれる, やっと).
        const auto spans = [&](size_t from) {
            const dict::Candidates rd = snap.GetWordInfo(std::string_view(s).substr(byte[from]), dict::LookupMode::General, ctx.lookup);
            return std::any_of(rd.list.begin(), rd.list.end(), [&](const dict::Candidate& c) {
                return c.codes != nullptr && byte[from] + c.source.size() > byte[i] &&
                       std::string_view(s).substr(byte[from]).starts_with(c.source);
            });
        };
        // Whether an adverb takes the head of a noun at from and leaves the stem of a て form (ちょっと見とかなきゃ, もう|ひとつ覚えとかなきゃ).
        // One character is chance (大事な|お知らせ has なお), but for a row bound to the word before it (先に引き換え has に引き換え).
        const auto adverb = [&](size_t from, bool bound) {
            for (size_t at = start; at <= from; at++) {
                const std::string_view key = std::string_view(s).substr(byte[at]);
                for (const dict::Candidate& c : snap.GetWordInfo(key, dict::LookupMode::General, ctx.lookup).list) {
                    if (c.codes == nullptr || !key.starts_with(c.source)) continue;
                    if (c.codes->part.Tag() != 'E' && !(bound && c.codes->part.ClassDigit() == '3')) continue;
                    const size_t end = at + text::RuneCount(c.source);
                    if (end > from + (bound ? 0 : 1) && end < i && TeForm(spoken, end, i + 1, ctx, snap)) return true;
                }
            }
            return false;
        };
        // Whether a noun lies between from and the と of とか or ときたら (お知らせとかなきゃ, 送り迎えとかな). One that is also the
        // stem of a verb before て (差し入れ, 取り出し; not 戦い, for 戦う has 戦って) is a noun after の (お菓子の差し入れとかな),
        // and with no を before it (薬を出しとかない) where the dictionary has it before an ichidan verb (売り上げとかな; not
        // 片付けとかな); as one kanji with its kana only before what no ておく has after it (話しとかなら; not 先に話しとかな). Before
        // what one must do it is the stem (明日の仕入れとかなきゃ, 次の決めとかないと), and neither the name layer nor a row bound to
        // the word before makes a noun (ゴミ捨てとかないと, 期限まで|に引き換えとかなきゃ).
        const bool must = dict::StartsWithMember(HDTRANS_CLASS("contraction.te-oku-must"), rest) > 0;
        const bool other = dict::StartsWithMember(HDTRANS_CLASS("contraction.te-oku-not"), rest) > 0;
        const auto listed = [&](size_t from) {
            if (rs[i] != U'と' || (rs[i + 1] != U'か' && !other)) return false;
            const std::string_view key = std::string_view(s).substr(byte[from], byte[i] - byte[from]);
            bool noun = false, verb = false, verbFirst = false, bound = false;
            for (const dict::Candidate& c : snap.GetWordInfo(key, dict::LookupMode::General, ctx.lookup).list) {
                if (c.codes == nullptr || !key.starts_with(c.source) || (must && c.user != nullptr && c.user->nameLayer)) continue;
                const dict::PartCode part = c.codes->part;
                const std::string_view ending = key.substr(c.source.size());
                if (ending.empty() && part.ClassDigit() == '1') {
                    const bool tied = c.codes->gram.HasCode("Tu");
                    noun = noun || !(must && tied);
                    bound = bound || tied;
                }
                if (part.ClassDigit() != '4' || part.Tag() == 'N') continue;
                const bool stem = ending == word::Conjugation(part.VerbKind(), kStemForm) &&
                                  word::Conjugation(part.VerbKind(), kTeBranch) == std::string(ending) + std::string(kTe);
                // A causative before the noun is read first (噛み合わせ, of 噛み合う).
                const bool causative = !noun && !ending.empty() && ending == word::Conjugation(part.VerbKind(), kCausative);
                verb = verb || stem || causative;
                verbFirst = verbFirst || causative || (stem && part.VerbKind() == kIchidan && !noun);
            }
            if (!noun || !verb) return noun && !adverb(from, bound);
            if (must) return false;
            if (from > 0 && rs[from - 1] == U'の') return true;
            const std::u32string_view before = std::u32string_view(rs).substr(0, i);
            const bool oneKanji = IsKanjiRune(rs[from]) && std::all_of(before.begin() + static_cast<std::ptrdiff_t>(from) + 1, before.end(), IsHiraganaRune);
            return before.find(U'を', start) == std::u32string_view::npos && (other || !oneKanji) && !(verbFirst && rs[i + 1] == U'か');
        };
        // Nor is the end of a noun whose first letters are in katakana a stem (テコ入れとかない).
        bool noun = false;
        for (size_t from = start; !noun && from > 0 && i - from < kLongestStem && IsKatakanaRune(rs[from - 1]);) noun = listed(--from);
        if (noun) continue;
        bool found = false;
        for (size_t from = start; from < i && !found; from++) {
            if (spans(from) || listed(from)) break;
            if (from > 0 && IsKanjiRune(rs[from - 1]) && InsideWord(s, byte, start, from, ctx, snap)) continue;
            const std::string form = EncodeText(std::u32string_view(spoken).substr(from, i + 1 - from));
            // A stem without kanji is no verb but し, the て form of する (でとれた is で and とれた,
            // じっとり no じる).
            found = std::any_of(rs.begin() + static_cast<std::ptrdiff_t>(from), rs.begin() + static_cast<std::ptrdiff_t>(i),
                                IsKanjiRune) &&
                    TeForm(spoken, from, i + 1, ctx, snap);
            // Nor a stem that is also a noun of the dictionary (天下とらして: 天下, not 天下る), but one in kana before the
            // forms of ておく (出しとくか, 決めとかないと).
            if (found && (IsKanjiRune(rs[i - 1]) || !RuneIn(rs[i + 1], U"いかきくけこ"))) {
                const std::string_view stem = std::string_view(s).substr(byte[from], byte[i] - byte[from]);
                for (const dict::Candidate& c : snap.GetWordInfo(stem, dict::LookupMode::General, ctx.lookup).list) {
                    found = found && !(c.codes != nullptr && c.codes->part.Tag() == 'N' && c.source == stem);
                }
                if (!found) break;
            }
            found = found || form == word::PrefixForm(kPrefixSuru + 7) ||
                    form == word::PrefixForm(kPrefixKuruKanji + 7);
            // Nor one from a later kanji before the forms of ておく (あと言っとくけど: 言っとくけど, not と言って).
            for (size_t later = from + 1; found && later < i && RuneIn(rs[i + 1], U"いかきくけこ"); later++) {
                if (IsKanjiRune(rs[later]) && !IsKanjiRune(rs[later - 1]) && spans(later)) found = false;
            }
        }
        if (!found) continue;
        out.append(s, byte[done], byte[i] - byte[done]);
        out += te;
        out += kO;
        done = i + 1;
    }
    if (done == 0) return std::string(text);
    out.append(s, byte[done], std::string::npos);
    return out;
}

std::string RewriteOnbinU(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    constexpr std::string_view kSmallTsu = "っ";
    if (!HoldsMember(text, {dict::ClassMembers(HDTRANS_CLASS("contraction.u-onbin"))})) return std::string(text);
    const std::u32string rs = DecodeText(text);
    const std::string s = EncodeText(rs);
    const std::vector<size_t> byte = EncodedOffsets(rs);
    std::string out;
    size_t done = 0;
    for (size_t i = 1; i < rs.size(); i++) {
        if (!IsKanjiRune(rs[i - 1])) continue;
        const std::string_view rest = std::string_view(s).substr(byte[i]);
        const size_t n = dict::StartsWithMember(HDTRANS_CLASS("contraction.u-onbin"), rest);
        if (n == 0 || dict::StartsWithMember(HDTRANS_CLASS("contraction.u-onbin-not"), rest) > 0) continue;
        const size_t end = byte[i] + n;  // the byte after the member
        const char32_t next = end < s.size() ? text::DecodeRune(std::string_view(s).substr(end)).cp : 0;
        const bool goesOn = IsHiraganaRune(next) || IsKanjiRune(next);
        size_t start = i - 1;
        while (start > 0 && i - start < kLongestStem && IsKanjiRune(rs[start - 1])) start--;
        bool verb = false, word = false;
        for (size_t w = start; w < i && !word; w++) {
            // A noun that spans the form (名うて), or another word there before no kana or kanji (言うて、
            // 그렇긴 해도; not 言うてる).
            const std::string spanned = s.substr(byte[w], end - byte[w]);
            for (const dict::Candidate& c : snap.RetrieveRecords(spanned, dict::LookupMode::General)) {
                word = word || (c.codes != nullptr && (c.codes->part.Tag() == 'N' || !goesOn));
            }
            const std::string stem = s.substr(byte[w], byte[i] - byte[w]);
            const dict::Candidates rd = snap.GetWordInfo(stem, dict::LookupMode::General, ctx.lookup);
            for (const dict::Candidate& c : rd.list) {
                verb = verb || (c.source == stem && c.codes != nullptr && c.codes->part.Tag() == 'M' &&
                                c.codes->part.ClassDigit() == '4' && c.codes->part.VerbKind() == 0);
            }
        }
        if (!verb || word) continue;
        out.append(s, byte[done], byte[i] - byte[done]);
        out += kSmallTsu;
        done = i + 1;
    }
    if (done == 0) return std::string(text);
    out.append(s, byte[done], std::string::npos);
    return out;
}

}  // namespace internal

namespace {

// text with an ideographic space that stands alone between two Hangul syllables written as an
// ASCII space, the space between words of the line (LAY-2: お　お　お 오 오 오, うわっ　あっ 우왓 앗).
std::string PlainSpaces(std::string text) {
    std::u32string rs = internal::DecodeText(text);
    bool changed = false;
    const auto syllable = [](char32_t r) { return r >= text::kBase && r <= text::kLast; };
    for (size_t i = 1; i + 1 < rs.size(); i++) {
        if (rs[i] == U'　' && syllable(rs[i - 1]) && syllable(rs[i + 1])) {
            rs[i] = U' ';
            changed = true;
        }
    }
    return changed ? internal::EncodeText(rs) : text;
}

std::string SoundRun(std::string_view normalized, const LineContext& ctx, const dict::Snapshot& snap) {
    const std::string completed = internal::RewriteDrawnHonorifics(
        internal::CompleteCutOffs(internal::WriteMasked(internal::ReadCommaSpelled(internal::JoinSpelledOut(internal::JoinSpacedOut(internal::WriteSpacedCopies(internal::WriteSpacedStutters(internal::RewriteStretchedWords(internal::JoinPauseCommas(normalized, snap), ctx, snap), ctx, snap), ctx, snap), ctx, snap), ctx, snap), ctx, snap), ctx, snap), ctx, snap),
        ctx, snap);
    std::string sounded = internal::WriteSounds(
        internal::RewriteCasualAdjectives(
            internal::RewriteOnbinU(
                internal::RewriteContractedNo(
                    internal::RewriteRaLessKuru(internal::RewriteContractedAuxiliaries(internal::RewriteContractedIku(internal::RewriteContractedOru(internal::RewriteContractedN(internal::RewriteKansaiNegativeKana(internal::RewriteRaLessIchidan(internal::RewriteVolitionalSo(internal::RewriteClippedVolitional(internal::RewriteDrawnObject(internal::RewriteDrawnQuotedOrder(internal::SpellDrawnUtterances(completed, ctx, snap), snap), snap), snap), snap), ctx, snap), ctx, snap), ctx, snap), ctx, snap), ctx, snap), ctx, snap), ctx, snap), snap),
                ctx, snap),
            ctx, snap),
        ctx, snap);
    if (std::string plain = internal::RewriteEmphasis(sounded, ctx, snap); plain != sounded) {
        sounded = internal::WriteSounds(plain, ctx, snap);
    }
    // What the sound passes leave in an unusual spelling (spec LEX-4822).
    if (std::string respelled = internal::RewriteSpellingVariants(sounded, ctx, snap); respelled != sounded) {
        sounded = internal::WriteSounds(respelled, ctx, snap);
    }
    // A ゔ that no pass has read as a key in katakana is heard (しゔぁるみゃー 시바루먀~).
    if (std::string heard = internal::ReadUnheldVu(sounded, ctx, snap); heard != sounded) {
        sounded = internal::WriteSounds(heard, ctx, snap);
    }
    return PlainSpaces(internal::WriteCries(sounded, ctx, snap));
}

}  // namespace

// A work title of the name layer that the sound passes would change goes through unchanged, so
// that its key still reads it (ぼっち・ざ・ろっく keeps the っ that would be emphasis elsewhere).
std::string Sound(std::string_view normalized, const LineContext& ctx, const dict::Snapshot& snap) {
    std::string whole = SoundRun(normalized, ctx, snap);
    if (whole == normalized) return whole;
    std::vector<std::pair<std::size_t, std::size_t>> titles;
    for (std::size_t i = 0; i < normalized.size();) {
        const std::size_t n = snap.TitleAt(normalized.substr(i));
        if (n == 0) {
            i += std::max<std::size_t>(1, text::DecodeRune(normalized.substr(i)).size);
            continue;
        }
        titles.emplace_back(i, n);
        i += n;
    }
    // A title the passes keep, keep standing alone (ドリドリ of ドリドリッと), or read as a sound in
    // Hangul (ククク) is left to them.
    std::erase_if(titles, [&](const auto& t) {
        const std::string_view key = normalized.substr(t.first, t.second);
        if (whole.find(key) != std::string::npos) return true;
        const std::string alone = SoundRun(key, ctx, snap);
        if (alone == key) return true;
        for (std::size_t i = 0; i < alone.size();) {
            const auto r = text::DecodeRune(std::string_view(alone).substr(i));
            if (r.cp >= text::kBase && r.cp <= text::kLast) return true;
            i += std::max<std::size_t>(1, r.size);
        }
        return false;
    });
    if (titles.empty()) return whole;
    std::string out;
    std::size_t done = 0;
    for (const auto& [at, n] : titles) {
        if (at > done) out += SoundRun(normalized.substr(done, at - done), ctx, snap);
        out.append(normalized.substr(at, n));
        done = at + n;
    }
    if (done < normalized.size()) out += SoundRun(normalized.substr(done), ctx, snap);
    return out;
}

}  // namespace hdTrans::pipeline
