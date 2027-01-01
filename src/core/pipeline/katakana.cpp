#include <algorithm>
#include <span>
#include <string>
#include <vector>

#include "core/dict/classes.h"
#include "core/names/given.h"
#include "core/names/labels.h"
#include "core/pipeline/protect.h"
#include "core/pipeline/runes.h"
#include "core/text/hangul.h"
#include "core/text/kana.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"
#include "core/word/conjugation.h"

namespace hdTrans::pipeline::internal {

namespace {

constexpr dict::LookupMode kAllModes[] = {dict::LookupMode::General, dict::LookupMode::AdjectivalNounEnding,
                                          dict::LookupMode::AdjectiveEnding, dict::LookupMode::VerbEnding,
                                          dict::LookupMode::PrefixVerb};

// Calls f for each plain entry stored under exactly key, kana spellings left out. The
// modes partition the tags, so every entry comes once.
template <class F>
void ForUserEntries(std::string_view key, const LineContext& ctx, F f) {
    if (ctx.lookup.plain == nullptr) return;
    for (const dict::LookupMode mode : kAllModes) {
        for (const dict::UserEntry* e : ctx.lookup.plain->Search(key, mode)) {
            if (e->key.size() == key.size() && !e->kana) f(*e);
        }
    }
}

bool HasUserEntries(std::string_view key, const LineContext& ctx) {
    bool found = false;
    ForUserEntries(key, ctx, [&](const dict::UserEntry&) { found = true; });
    return found;
}

std::u32string Runes(std::string_view s) {
    std::u32string out;
    while (!s.empty()) {
        const text::Rune r = text::DecodeRune(s);
        out.push_back(r.cp);
        s.remove_prefix(r.size);
    }
    return out;
}

std::string Utf8(std::u32string_view rs) {
    std::string out;
    for (const char32_t r : rs) text::AppendRune(out, r);
    return out;
}

template <class Pred>
int CountRunes(std::string_view s, Pred f) {
    int n = 0;
    while (!s.empty()) {
        const text::Rune r = text::DecodeRune(s);
        if (f(r.cp)) n++;
        s.remove_prefix(r.size);
    }
    return n;
}

bool IsKatakanaLetter(char32_t r) { return r >= U'ァ' && r <= U'ヶ'; }

// Katakana ァ..ヶ in hiragana.
std::string ToHiragana(std::string_view s) {
    std::string out;
    while (!s.empty()) {
        const text::Rune r = text::DecodeRune(s);
        if (r.size == 1 && r.cp == text::kReplacement) {
            out += s[0];
        } else {
            text::AppendRune(out, IsKatakanaLetter(r.cp) ? r.cp - 0x60 : r.cp);
        }
        s.remove_prefix(r.size);
    }
    return out;
}

// ---- katakana speech ----

// A part of a run's reading: kana[from:to] of the run.
enum class PieceKind : char {
    Word = 'w',  // a dictionary word in hiragana
    Func = 'f',  // an entry of kFuncWords
    Conj = 'c',  // one kana that conjugates the verb or adjective stem before it
    Kata = 'k',  // a katakana dictionary word, kept in katakana
};

struct KataPiece {
    size_t from = 0;
    size_t to = 0;
    PieceKind kind = PieceKind::Word;
    int morae = 0;     // the length of its reading, small ゃゅょ not counted
    std::string tags;  // of a Word, see KeyTags
};

// A run of katakana in a line.
struct KataRun {
    size_t start = 0;  // byte offsets in the line
    size_t end = 0;
    std::u32string kana;
    // The run read as Japanese words; empty when it does not, or when hiragana or kanji
    // touch the run.
    std::vector<KataPiece> pieces;
    // The other lines of the document write the run in their prose.
    bool prose = false;
};

// Particles and endings with what each follows: kana of the vowel rows a, i, u, e, o
// or the kana given; "" for anything.
struct FuncWord {
    std::u32string_view word;
    std::u32string_view after;
};

constexpr FuncWord kFuncWords[] = {
    {U"は", U""}, {U"が", U""}, {U"を", U""}, {U"に", U""}, {U"の", U""}, {U"で", U""}, {U"と", U""},
    {U"も", U""}, {U"へ", U""}, {U"や", U""}, {U"か", U""}, {U"よ", U""}, {U"ね", U""}, {U"ぞ", U""},
    {U"ぜ", U""}, {U"さ", U""}, {U"な", U""}, {U"わ", U""}, {U"から", U""}, {U"まで", U""}, {U"より", U""},
    {U"って", U""}, {U"けど", U""}, {U"のに", U""}, {U"ので", U""}, {U"ても", U""}, {U"でも", U""},
    {U"だけ", U""}, {U"しか", U""}, {U"ほど", U""}, {U"なら", U""}, {U"よね", U""}, {U"かな", U""},
    {U"かしら", U""}, {U"こそ", U""}, {U"たち", U""}, {U"ども", U""}, {U"です", U""}, {U"ですか", U""},
    {U"でした", U""}, {U"でしょう", U""}, {U"でしょうか", U""}, {U"でしょ", U""}, {U"だ", U""},
    {U"だった", U""}, {U"だろう", U""}, {U"だろ", U""}, {U"じゃ", U""}, {U"じゃう", U""}, {U"だら", U""},
    {U"だり", U""}, {U"ん", U""}, {U"し", U""}, {U"する", U""}, {U"して", U""}, {U"した", U""},
    {U"しない", U""}, {U"しよう", U""}, {U"ござい", U""}, {U"ございます", U""}, {U"ございません", U""},
    {U"ください", U""}, {U"います", U""}, {U"いました", U""}, {U"いません", U""}, {U"いる", U""},
    {U"いた", U""}, {U"いない", U""}, {U"あります", U""}, {U"ありません", U""}, {U"します", U""},
    {U"しました", U""}, {U"しません", U""}, {U"じゃない", U""}, {U"ではない", U""},
    {U"ます", U"ie"}, {U"ますか", U"ie"}, {U"ました", U"ie"}, {U"ません", U"ie"}, {U"ましょう", U"ie"},
    {U"ませ", U"ie"}, {U"まし", U"ie"}, {U"たい", U"ie"}, {U"たく", U"ie"}, {U"なさい", U"ie"}, {U"ろ", U"ie"},
    {U"ない", U"aie"}, {U"なかった", U"aie"}, {U"なく", U"aie"}, {U"なきゃ", U"aie"},
    {U"た", U"ieっ"}, {U"たら", U"ieっ"}, {U"たり", U"ieっ"}, {U"ちゃ", U"ieっ"}, {U"ちゃう", U"ieっ"},
    {U"ちゃった", U"ieっ"},
    {U"て", U"ieっく"}, {U"てる", U"ieっく"}, {U"てた", U"ieっく"}, {U"ている", U"ieっく"}, {U"ていた", U"ieっく"},
    {U"ば", U"e"},
};

const FuncWord* FindFuncWord(std::u32string_view w) {
    for (const FuncWord& f : kFuncWords) {
        if (f.word == w) return &f;
    }
    return nullptr;
}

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
        if (RuneIn(r, kVowelRows[v])) return v;
    }
    return -1;
}

// Whether hiragana prev may come before an ending that follows after.
bool Follows(char32_t prev, std::u32string_view after) {
    if (after.empty() || RuneIn(prev, after)) return true;
    const int v = VowelOf(prev + 0x60);
    return v >= 0 && RuneIn(static_cast<char32_t>("aiueo"[v]), after);
}

// The kana that conjugate a verb or adjective stem.
constexpr std::u32string_view kConjKana =
    U"かきくけこがぎぐげごさしすせそたちつてとなにぬねのばびぶべぼまみむめもらりるれろわいうえおっん";

// Piece costs of SegmentRun: kCostWord by length in morae (1..4 or more), kCostFunc by
// length (1, 2 or more).
constexpr int kCostWord[4] = {12, 11, 10, 9};
constexpr int kCostFunc[2] = {10, 8};
constexpr int kCostConj = 5;
constexpr int kCostKata = 17;

int Morae(std::u32string_view h) {
    int n = 0;
    for (const char32_t r : h) {
        if (!RuneIn(r, U"ゃゅょ")) n++;
    }
    return n;
}

// Whether more than half of the tags are in set.
bool MostlyTags(std::string_view tags, std::string_view set) {
    size_t n = 0;
    for (const char t : tags) {
        if (set.find(t) != std::string_view::npos) n++;
    }
    return 2 * n > tags.size();
}

bool HasTag(std::string_view tags, std::string_view any) { return tags.find_first_of(any) != std::string_view::npos; }

// The run with its pieces other than Kata in hiragana.
std::string RunHiragana(const KataRun& r) {
    std::u32string out;
    for (const KataPiece& p : r.pieces) {
        for (size_t i = p.from; i < p.to; i++) {
            char32_t c = r.kana[i];
            if (p.kind != PieceKind::Kata && IsKatakanaLetter(c)) c -= 0x60;
            out.push_back(c);
        }
    }
    return Utf8(out);
}

// The weight of a piece that is a particle, an ending or a conjugation; 0 for others.
int Grammar(const KataPiece& p) {
    if (p.kind == PieceKind::Conj || (p.kind == PieceKind::Func && p.morae == 1)) return 1;
    if (p.kind == PieceKind::Func || (p.kind == PieceKind::Word && p.morae >= 2 && MostlyTags(p.tags, "PSTU"))) return 2;
    return 0;
}

// The grammar evidence of a run's reading: the particles, endings and conjugations of
// a run that ends in one, each after a word or after counted grammar (but not a
// one-mora particle after another), two for one of two or more morae and one for a
// shorter one. A run that ends in a one-mora ン weighs nothing (ゴロン). A run of one
// piece weighs two if it is a func word or a greeting (デス, ゴザイマス, アリガトウ) and
// one if it is a word that is mostly a particle or an ending.
int Evidence(const KataRun& r) {
    if (r.pieces.size() == 1) {
        const KataPiece& p = r.pieces[0];
        if ((p.kind == PieceKind::Func && p.morae >= 2) || (p.kind == PieceKind::Word && HasTag(p.tags, "A"))) return 2;
        if (p.kind == PieceKind::Word && MostlyTags(p.tags, "PSTU")) return 1;
        return 0;
    }
    switch (Grammar(r.pieces.back())) {
        case 0:
            return 0;
        case 1: {
            std::u32string_view k = r.kana;
            while (!k.empty() && RuneIn(k.back(), U"ーッァィゥェォ")) k.remove_suffix(1);
            if (!k.empty() && k.back() == U'ン') return 0;
            break;
        }
        default:
            break;
    }
    int n = 0;
    bool open = false;         // grammar may follow the piece before
    bool afterSingle = false;  // the piece before is a one-mora particle
    for (size_t i = 0; i < r.pieces.size(); i++) {
        const KataPiece& p = r.pieces[i];
        const int g = Grammar(p);
        const bool single = p.kind == PieceKind::Func && p.morae == 1;
        const bool counted = i > 0 && g > 0 && open && !(single && afterSingle);
        if (counted) n += g;
        open = g == 0 || (i == 0 && !single) || counted;
        afterSingle = single;
    }
    return n;
}

bool OnlyLengthening(std::u32string_view kana) {
    for (const char32_t r : kana) {
        if (!RuneIn(r, U"ーッァィゥェォ")) return false;
    }
    return true;
}

// The hiragana of kana without the marks that only lengthen a sound (ー, a small vowel
// repeating the vowel before it, ッ before the end), and for each character of the
// reading its index in kana. Empty for kana with a small vowel of a loanword (ティ,
// ファ) or a kana that has no hiragana (ヴ, ヵ, ヶ).
void Reading(std::u32string_view kana, std::u32string& h, std::vector<size_t>& at) {
    h.clear();
    at.clear();
    for (size_t i = 0; i < kana.size(); i++) {
        const char32_t r = kana[i];
        if (r == U'ー') continue;
        if (r == U'ッ' && OnlyLengthening(kana.substr(i + 1))) continue;
        if (RuneIn(r, U"ァィゥェォ")) {
            if (i == 0 || VowelOf(kana[i - 1]) == VowelOf(r) || kana[i - 1] == U'ー') continue;
            h.clear();
            at.clear();
            return;
        }
        if (r >= U'ヴ') {
            h.clear();
            at.clear();
            return;
        }
        h.push_back(r - 0x60);
        at.push_back(i);
    }
}

// Whether h is three or more of あいうえお and はひふへほ (laughter).
bool Laughter(std::u32string_view h) {
    if (h.size() < 3) return false;
    for (const char32_t r : h) {
        if (!RuneIn(r, U"あいうえおはひふへほ")) return false;
    }
    return true;
}

// Whether h without っ is a part of two or more kana written twice.
bool Doubled(std::u32string_view h) {
    std::u32string s;
    for (const char32_t r : h) {
        if (r != U'っ') s.push_back(r);
    }
    const size_t n = s.size() / 2;
    return n >= 2 && s.size() == 2 * n && s.compare(0, n, s, n, n) == 0;
}

// The cheapest cover of h, the reading of kana (at maps it back), by pieces: a
// dictionary word of two or more morae that is not a func word, a func word after what
// it follows, a conjugating kana after a verb or adjective stem (with the stem when it
// has one mora), or a part of kana of two or more kana that is a katakana dictionary
// word. Only katakana pieces hold a long mark ー that is not at the end of the run.
// Empty when nothing covers h.
std::vector<KataPiece> SegmentRun(std::u32string_view kana, std::u32string_view h, const std::vector<size_t>& at,
                               const LineContext& ctx, const dict::Snapshot& snap) {
    constexpr size_t kMaxKey = 10;
    struct State {
        int cost = -1;
        size_t from = 0;  // the previous state
        PieceKind kind = PieceKind::Word;
        std::string tags;
    };
    // State 2i reaches h[:i], state 2i+1 reaches h[:i] after a stem.
    const size_t n = h.size();
    std::vector<State> best(2 * (n + 1));
    best[0].cost = 0;
    auto relax = [&](size_t to, size_t from, int cost, PieceKind kind, std::string_view tags) {
        if (best[to].cost < 0 || cost < best[to].cost) best[to] = {cost, from, kind, std::string(tags)};
    };
    // The kana index of h[i], with the marks before it.
    auto start = [&](size_t i) { return i == 0 ? size_t{0} : at[i]; };
    // The kana index after h[:j], with its marks.
    auto end = [&](size_t j) { return j == n ? kana.size() : at[j]; };
    // No ー in the kana of h[i:j] but at the end of the run.
    auto plain = [&](size_t i, size_t j) {
        const size_t e = j == n ? at[j - 1] : end(j);
        const size_t s = start(i);
        return s >= e || kana.substr(s, e - s).find(U'ー') == std::u32string_view::npos;
    };
    // Whether kana of h[i:j] (two to kMaxKey) is a katakana word, at kataKey[i * kMaxKey + j - i - 1], and the
    // end in h of the longest one of three kana or more that starts at h[i], or i.
    // What a word adds that starts with a katakana word of three kana or more and ends inside it, not as a
    // stem: it cuts a loanword (ぴあ|のです of ピアノデス, not ピアノ|です); seg cost kata-speech-cut, 0 without
    // the file.
    const dict::SegCosts& segCosts = snap.SegCostTable();
    const int cutKata = segCosts.loaded ? segCosts[dict::kSegKataSpeechCut] : 0;
    std::vector<char> kataKey(n * kMaxKey, 0);
    std::vector<size_t> kataEnd(n);
    for (size_t i = 0; i < n; i++) {
        kataEnd[i] = i;
        for (size_t j = i + 2; j <= n && j - i <= kMaxKey; j++) {
            if (KeyTags(Utf8(kana.substr(start(i), end(j) - start(i))), ctx, snap).empty()) continue;
            kataKey[i * kMaxKey + j - i - 1] = 1;
            if (end(j) - start(i) >= 3) kataEnd[i] = j;
        }
    }
    for (size_t i = 0; i < n; i++) {
        for (size_t s = 2 * i; s <= 2 * i + 1; s++) {
            const int c = best[s].cost;
            if (c < 0) continue;
            if (s == 2 * i + 1 && RuneIn(h[i], kConjKana) && plain(i, i + 1)) {
                relax(2 * (i + 1), s, c + kCostConj, PieceKind::Conj, "");
            }
            for (size_t j = i + 1; j <= n && j - i <= kMaxKey; j++) {
                if (j - i >= 2 && (i > 0 || j < n) && kataKey[i * kMaxKey + j - i - 1]) {
                    relax(2 * j, s, c + kCostKata, PieceKind::Kata, "");
                }
                if (!plain(i, j)) continue;
                const std::u32string_view w = h.substr(i, j - i);
                const std::string word = Utf8(w);
                const int m = Morae(w);
                const FuncWord* f = FindFuncWord(w);
                if (f != nullptr && (i == 0 || Follows(h[i - 1], f->after))) {
                    relax(2 * j, s, c + kCostFunc[std::clamp(m, 1, 2) - 1], PieceKind::Func, "");
                }
                // An ending that starts with a kana of kana.ending-start-only (っしゅ, っしょ) is no
                // piece of the run: after a word it would cut a katakana word whose ッ is part of
                // it (トリッシュ).
                const std::string tags = KeyTags(word, ctx, snap, !dict::InClass(HDTRANS_CLASS("kana.ending-start-only"), Utf8(w.substr(0, 1))));
                if (m == 1) {
                    // A one-mora verb stem is a piece with its conjugation.
                    if (j < n && HasTag(tags, "M") && RuneIn(h[j], kConjKana) && plain(i, j + 1)) {
                        relax(2 * (j + 1), s, c + kCostWord[0] + kCostConj, PieceKind::Conj, "");
                    }
                } else if (!tags.empty() && f == nullptr) {
                    // A stem goes on into its conjugation, so it cuts no katakana word (かわ|ら|ない of カワラナイ).
                    const int cost = c + kCostWord[std::clamp(m, 1, 4) - 1];
                    relax(2 * j, s, cost + (j < kataEnd[i] ? cutKata : 0), PieceKind::Word, tags);
                    if (HasTag(tags, "MH")) relax(2 * j + 1, s, cost, PieceKind::Word, tags);
                }
            }
        }
    }
    size_t last = 2 * n;
    if (best[last].cost < 0 || (best[last + 1].cost >= 0 && best[last + 1].cost < best[last].cost)) last++;
    if (best[last].cost < 0) return {};
    std::vector<KataPiece> pieces;
    for (size_t s = last; s != 0; s = best[s].from) {
        const size_t i = best[s].from / 2, j = s / 2;
        pieces.push_back({start(i), end(j), best[s].kind, Morae(h.substr(i, j - i)), best[s].tags});
    }
    std::reverse(pieces.begin(), pieces.end());
    return pieces;
}

// Whether the name layer reads s as a person.
bool LayerPerson(std::string_view s, const dict::Snapshot& snap) { return snap.NamePerson(s); }

// Whether the Korean of a dictionary row only spells the sound of its katakana key
// (パラパラ 파라파라): such a row gives the run no meaning.
bool SoundGloss(const dict::Candidate& c) { return text::SpellsSound(c.source, c.target, true); }

// The length of the katakana name that kana ends in an honorific after (ヨウタサマ: 3), or
// 0: a name of the name layer only or of rows that spell its sound (フタバ 후타바), or no
// dictionary word, not after オ (オジサン) nor a run the document shows to be a name whole, before
// サマ サン クン チャン or ドノ, the whole run no dictionary word in katakana or hiragana.
size_t KataNameBeforeHonorific(std::u32string_view kana, const LineContext& ctx, const dict::Snapshot& snap) {
    for (const std::u32string_view h : {std::u32string_view(U"サマ"), std::u32string_view(U"サン"),
                                        std::u32string_view(U"クン"), std::u32string_view(U"チャン"),
                                        std::u32string_view(U"ドノ")}) {
        if (kana.size() < h.size() + 2 || !kana.ends_with(h)) continue;
        const std::u32string_view name = kana.substr(0, kana.size() - h.size());
        if (name[0] == U'オ' || name.back() == U'ー' || name.back() == U'ッ') return 0;
        // A name the document shows whole (サーラサン beside サーライチ and サーラニ).
        if (ctx.named != nullptr && ctx.named->contains(Utf8(kana))) return 0;
        // A word whole, in katakana or hiragana (タクサン たくさん, ネエサン ねえさん).
        if (!KeyTags(Utf8(kana), ctx, snap).empty() || !KeyTags(ToHiragana(Utf8(kana)), ctx, snap).empty()) return 0;
        // A name of the name layer only, or no word (タン of タンサン is a word).
        const std::string key = Utf8(name);
        for (const dict::Candidate& c : snap.RetrieveRecords(key, dict::LookupMode::General)) {
            if (c.codes != nullptr && !c.codes->sem.HasPrefix("QPN") && !SoundGloss(c)) return 0;
        }
        return name.size();
    }
    return 0;
}

// kana read as Japanese words; empty when it does not. A katakana word of the base
// dictionary reads as words only when its hiragana is a word too or reads as a stem and
// its conjugation (コロス); one of a plain dictionary or a name registry never does,
// nor do laughter (アハハ, ウフフッ), doubled sounds (ネバネバ, バシッバシッ) and runs
// that end in ー, as loanwords do (スカイライナー). A run that starts with a katakana
// word reads as words only when its other words have three or more morae and do not
// conjugate (アリスデス, not ウルトラマンネクサス). One kana reads only as a particle
// (ハ, ヲ).
bool ConjugatesWith(int kind, std::string_view text);

std::vector<KataPiece> ReadRun(std::u32string_view kana, const LineContext& ctx, const dict::Snapshot& snap) {
    std::u32string h;
    std::vector<size_t> at;
    Reading(kana, h, at);
    if (h.size() == 1) {
        if (FindFuncWord(h) != nullptr) return {{0, kana.size(), PieceKind::Func, 1, ""}};
        return {};
    }
    if (h.empty() || Laughter(h) || Doubled(h) || kana.back() == U'ー') return {};
    if (const size_t n = KataNameBeforeHonorific(kana, ctx, snap); n > 0) {
        // A name kept in katakana and its honorific in hiragana (ヨウタサマ ヨウタさま).
        return {{0, n, PieceKind::Kata, 0, ""}, {n, kana.size(), PieceKind::Word, 2, "N"}};
    }
    const std::string key = Utf8(kana);
    if (HasUserEntries(key, ctx)) return {};
    if (KeyTags(key, ctx, snap).empty()) {
        std::vector<KataPiece> p = SegmentRun(kana, h, at, ctx, snap);
        if (!p.empty() && p[0].kind == PieceKind::Kata &&
            std::any_of(p.begin(), p.end(), [](const KataPiece& x) {
                return (x.kind == PieceKind::Word && x.morae < 3) || x.kind == PieceKind::Conj;
            })) {
            return {};
        }
        return p;
    }
    if (std::string tags = KeyTags(Utf8(h), ctx, snap); !tags.empty()) {
        return {{0, kana.size(), PieceKind::Word, Morae(h), std::move(tags)}};
    }
    std::vector<KataPiece> p = SegmentRun(kana, h, at, ctx, snap);
    if (p.size() == 2 && p[0].kind == PieceKind::Word && p[1].kind == PieceKind::Conj) {
        // A stem of one kana or one that ends in っ must be a verb that conjugates into the rest: a
        // loanword the dictionary has in katakana is no such stem and a stray ending (セット; コロス stays 殺す).
        const std::string stem = ToHiragana(Utf8(kana.substr(p[0].from, p[0].to - p[0].from)));
        const std::string rest = ToHiragana(Utf8(kana.substr(p[0].to)));
        if (p[0].to - p[0].from > 1 && !stem.ends_with("っ")) return p;
        for (const dict::Candidate& c : snap.RetrieveRecords(stem, dict::LookupMode::General)) {
            const std::string_view part = c.codes != nullptr ? c.codes->partText : std::string_view();
            if (part.size() == 4 && part[0] == 'M' && part[1] == '4' && ConjugatesWith(part[3] - '0', rest)) return p;
        }
    }
    return {};
}

}  // namespace

namespace {

// The katakana runs of line.
std::vector<KataRun> KataRuns(std::string_view line, const LineContext& ctx, const dict::Snapshot& snap) {
    std::vector<KataRun> runs;
    char32_t prev = 0;
    for (size_t i = 0; i < line.size();) {
        const text::Rune r = text::DecodeRune(line.substr(i));
        if (!IsKatakanaRune(r.cp)) {
            prev = r.cp;
            i += r.size;
            continue;
        }
        const size_t start = i;
        i += RunOf(line.substr(i), IsKatakanaRune);
        const char32_t next = text::DecodeRune(line.substr(i)).cp;
        KataRun run;
        run.start = start;
        run.end = i;
        run.kana = Runes(line.substr(start, i - start));
        if (ctx.prose != nullptr) {
            const std::string_view t = line.substr(start, i - start);
            const auto found = ctx.prose->find(t);
            const auto own = ctx.lineProse == nullptr ? 0 : std::count(ctx.lineProse->begin(), ctx.lineProse->end(), t);
            run.prose = found != ctx.prose->end() && found->second > own;
        }
        if (!IsJapaneseRune(prev) && !IsJapaneseRune(next)) run.pieces = ReadRun(run.kana, ctx, snap);
        runs.push_back(std::move(run));
    }
    return runs;
}

// Whether the reading of a run of four kana or fewer is a verb stem followed by a geminate っ
// ending that the stem does not conjugate into (アレッタ: 荒れ takes た, not った), so that it is no verb form but a word of its own.
bool StemMisconjugated(const KataRun& r, const dict::Snapshot& snap) {
    const std::vector<KataPiece>& p = r.pieces;
    if (r.kana.size() > 4) return false;
    for (size_t k = 0; k + 1 < p.size(); k++) {
        const bool ending = p[k + 1].kind == PieceKind::Conj || (p[k + 1].kind == PieceKind::Word && MostlyTags(p[k + 1].tags, "S"));
        if (p[k].kind != PieceKind::Word || !ending || !MostlyTags(p[k].tags, "M")) continue;
        const std::string stem = ToHiragana(Utf8(std::u32string_view(r.kana).substr(p[k].from, p[k].to - p[k].from)));
        const std::string rest = ToHiragana(Utf8(std::u32string_view(r.kana).substr(p[k].to)));
        if (!rest.starts_with("っ")) continue;
        bool verb = false, conjugates = false;
        for (const dict::Candidate& c : snap.RetrieveRecords(stem, dict::LookupMode::General)) {
            const std::string_view part = c.codes != nullptr ? c.codes->partText : std::string_view();
            if (part.size() != 4 || part[0] != 'M' || part[1] != '4') continue;
            verb = true;
            conjugates = conjugates || ConjugatesWith(part[3] - '0', rest);
        }
        if (verb && !conjugates) return true;
    }
    return false;
}

// The particles that speech in katakana writes after a kanji word (依頼者ハ, 工場カラ).
constexpr std::u32string_view kParticleRuns[] = {U"ハ",   U"ガ",   U"ヲ",   U"ニ",   U"ノ",   U"デ",   U"ト",
                                                 U"モ",   U"ヘ",   U"カラ", U"ヨリ", U"マデ", U"ニハ", U"デハ",
                                                 U"トハ", U"ニモ", U"デモ", U"ヘノ", U"カラハ"};

// Whether a piece of a reading is its content: a word that is not mostly a particle or an ending, a
// katakana word, or a one-kana verb with its kana (ヤッ of ヤッタネ).
bool Content(const KataPiece& p) {
    return (p.kind == PieceKind::Word && !MostlyTags(p.tags, "PSTU")) || p.kind == PieceKind::Kata ||
           (p.kind == PieceKind::Conj && p.to - p.from >= 2);
}

// Whether the reading of a run has an ending: it is one piece, has a func word of two or more morae
// after its first piece (ピアノ|デス, ワカラ|ナイ), ends in a verb or adjective of three morae or more,
// ends in a particle, an ending or a conjugation right after its content (ゲンキ|ダヨ, イヤ|ダ,
// オイシ|イネ) or in a stem and its one conjugating kana (オマエヲコロ|ス), or ends in a one-kana verb
// with its kana after one such (マッ|テ|テネ). Grammar after grammar does not end a run (ナカ|ニ|シ,
// トラ|ジャ|モン, ニノミ|ヤ|ユイ are names or unknown words).
bool HasEnding(const KataRun& r) {
    const std::vector<KataPiece>& p = r.pieces;
    if (p.size() == 1) return true;
    for (size_t i = 1; i < p.size(); i++) {
        if (p[i].kind == PieceKind::Func && p[i].morae >= 2) return true;
    }
    const KataPiece& last = p.back();
    const KataPiece& prev = p[p.size() - 2];
    if (last.kind == PieceKind::Word && last.morae >= 3 && MostlyTags(last.tags, "MH")) return true;
    if (Grammar(last) > 0 && Content(prev)) return true;
    if (last.kind == PieceKind::Conj && last.to - last.from == 1 && prev.kind == PieceKind::Word) return true;
    return last.kind == PieceKind::Conj && last.to - last.from >= 2 && p.size() >= 3 && Grammar(prev) > 0 &&
           Content(p[p.size() - 3]);
}

// Whether the run is a katakana word and a particle of kParticleRuns that ends it (ゾンビ|ハ, コレラ|ノ).
bool KataWordAndParticle(std::u32string_view kana, const LineContext& ctx, const dict::Snapshot& snap) {
    for (const std::u32string_view x : kParticleRuns) {
        if (kana.size() >= x.size() + 2 && kana.ends_with(x) &&
            !KeyTags(Utf8(kana.substr(0, kana.size() - x.size())), ctx, snap).empty()) {
            return true;
        }
    }
    return false;
}

// Whether a line with japanese Japanese characters is speech written in katakana: the
// runs that read as words hold at least half of its Japanese characters and weigh at
// least two in grammar. A bare line, with no punctuation (brackets, ～ and ♪ are none), whose
// only run that reads has no ending (HasEnding) and is no katakana word with its particle
// (ゾンビハ) is not: it is a name, a label or an unknown word that reads as words and particles
// (ナカ|ニ|シ, トラ|ジャ|モン).
bool IsKataSpeech(int japanese, const std::vector<const KataRun*>& runs, bool bare, const LineContext& ctx,
                  const dict::Snapshot& snap) {
    int speech = 0, evidence = 0, reading = 0;
    bool ending = false;
    for (const KataRun* r : runs) {
        if (r->pieces.empty()) continue;
        reading++;
        speech += static_cast<int>(r->kana.size());
        evidence += Evidence(*r);
        ending = ending || HasEnding(*r) || (bare && KataWordAndParticle(r->kana, ctx, snap));
    }
    return evidence >= 2 && 2 * speech >= japanese && !(bare && reading == 1 && !ending);
}

// Whether the hiragana hira at the start of spelled, hira and the text after it, reads as hira whole before
// the function word that starts the rest (kFuncWords): no row but a name's runs from the start to that word's
// end or past it (わき+が わきが 액취, ごす+の), unless it reads as the noun korean and that word (われは 나는;
// not まどか, which ends inside まど+から), and no verb stem in hira takes a conjugation past hira's end or
// its plain, past or te form at hira's end (ご+す 期す before の; not そ+り, わ+れ), as the katakana run is
// checked in NativeSpelling.
bool WholeInText(const std::string& hira, const std::string& spelled, std::string_view korean, const LineContext& ctx,
                 const dict::Snapshot& snap) {
    const std::u32string next = Runes(std::string_view(spelled).substr(hira.size()));
    size_t func = 0;
    for (const FuncWord& f : kFuncWords) {
        if (next.starts_with(f.word)) func = std::max(func, f.word.size());
    }
    const size_t reach = hira.size() + Utf8(std::u32string_view(next).substr(0, func)).size();
    for (const dict::Candidate& c : snap.GetWordInfo(spelled, dict::LookupMode::General, ctx.lookup).list) {
        if (c.codes == nullptr || (c.user != nullptr && c.user->nameLayer) || c.codes->sem.HasPrefix("QPN")) continue;
        if (c.source.size() > hira.size()) {
            if (c.source.size() >= reach && !c.target.starts_with(korean)) return false;
            continue;
        }
        const std::string_view part = c.codes->partText;
        if (part.size() != 4 || (part[0] != 'M' && part[0] != 'H')) continue;
        if (part[0] == 'H') {
            if (c.source.size() == hira.size()) return false;
            continue;
        }
        const std::string_view after = std::string_view(spelled).substr(c.source.size());
        const size_t need = hira.size() - c.source.size();
        for (int branch = 0; branch < word::kConjugationBranches; branch++) {
            const std::string_view conj = word::Conjugation(part[3] - '0', branch);
            // A form that ends with hira reads as the verb only as its plain, past or te form (ご+す 期す); the
            // continuative is also a noun (そ+り 橇) and the conditional stem no word before a particle (わ+れ).
            const bool plain = branch == 0 || branch == 6 || branch == 7;
            if (!conj.empty() && (conj.size() > need || (conj.size() == need && plain)) && conj.find_first_of("(X") == std::string_view::npos &&
                after.starts_with(conj)) {
                return false;
            }
        }
    }
    return true;
}

// The first noun row of key that is no name's (class N or I), as its Korean and whether it reads key
// as a pronoun: of class N120 or I120, meaning more than the sound of key (これ 이것, カレ 그). The class
// also holds proper nouns: こんどう, whose first noun row is 混同 혼동, and かつやま 가츠야마, which only spells
// its sound (SameSound), read as none. found is false for a key with no noun row.
// pronouns holds the Korean of every pronoun row of key once the first is (ぼく 내, 나). common tells that
// the first noun row is keyed by key itself and is a common noun or pronoun (class N11, N12, I11 or I12) that
// means more than the sound of key, that no other noun row of key means another thing and that key has no
// particle or suffix row (まど 창문, かいてき 쾌적; not ゆき 행, a proper noun, しんせん 신선, 영묘한 샘, nor ごと 마다),
// and that no rule chooses a noun row of key by context (not くれ 줘).
struct NounRow {
    bool found = false;
    bool pronoun = false;
    bool common = false;
    std::string korean;
    std::vector<std::string> pronouns;
};
NounRow FirstNounRow(const std::string& key, const dict::Snapshot& snap) {
    NounRow out;
    bool functional = false;
    for (const dict::Candidate& c : snap.RetrieveRecords(key, dict::LookupMode::General)) {
        if (c.codes == nullptr || c.codes->sem.HasPrefix("QP")) continue;
        const std::string_view part = c.codes->partText;
        // A particle or suffix row makes key a function word (ごと 마다), no single word.
        if (!part.empty() && (part[0] == 'P' || part[0] == 'S') && c.source == key) functional = true;
        if (part.empty() || (part[0] != 'N' && part[0] != 'I')) continue;
        const bool pronoun = (part == "N120" || part == "I120") && !SoundGloss(c) &&
                             !text::SameSound(c.target, text::FromKana(c.source, text::Preset::Fan));
        if (!out.found) {
            const bool meaning = !SoundGloss(c) && !text::SameSound(c.target, text::FromKana(c.source, text::Preset::Fan));
            out = {true, pronoun,
                   c.source == key && part.size() >= 3 && part[1] == '1' && (part[2] == '1' || part[2] == '2') && meaning,
                   std::string(c.target), {}};
        }
        if (out.pronoun && pronoun) out.pronouns.emplace_back(c.target);
        // Another meaning of key makes the noun no single word (しんせん 신선, 영묘한 샘), and so does a noun row
        // that a rule chooses by context (くれ 줘, むき 사람들).
        if (c.source == key && (c.target != out.korean || c.rule != 0)) out.common = false;
    }
    out.common = out.common && !functional;
    return out;
}

// The kana at the start of the run r that read as Japanese when the line is no speech in katakana
// or r has no reading of its own: a pronoun of two to four kana (FirstNounRow of its hiragana) and
// the particle of kParticleRuns after it that ends the run (コレハ これは, ワタシモ わたしも; not
// キミノウタ, a title, nor ココノエ), a particle that ends in ノ only before a kanji (ワタシノ邪魔; not
// ウチノが or ウチノ、, a name); or the whole run when it reads as one adverb or na-word of four morae
// or more (ホントウニ ほんとうに, ダイジョウブ だいじょうぶ; not コレラノ, a katakana word and its
// particle). 0 for none. A run with a katakana row, a pronoun with a katakana row of its own that is
// not a pronoun's (ドイツ, ウチ), or a run or a pronoun that the name layer or the document reads as a
// name (キミ) does not read so; a katakana pronoun row (カレ, コイツ) outweighs the name layer. after
// is the character after the run.
size_t SpeechStart(const KataRun& r, char32_t after, const LineContext& ctx, const dict::Snapshot& snap) {
    const std::u32string_view kana = r.kana;
    const auto named = [&](std::u32string_view k) {
        const std::string key = Utf8(k);
        if (ctx.named != nullptr && ctx.named->contains(key)) return true;
        for (const dict::Record& rec : snap.NameRecords(key)) {
            if (rec.codes != nullptr && rec.codes->sem.HasPrefix("QP")) return true;
        }
        return false;
    };
    if (named(kana) || !KeyTags(Utf8(kana), ctx, snap).empty()) return 0;
    const std::vector<KataPiece>& p = r.pieces;
    if (p.size() == 1 && p[0].kind == PieceKind::Word && p[0].morae >= 4 && HasTag(p[0].tags, "EG") &&
        !KataWordAndParticle(kana, ctx, snap)) {
        return kana.size();
    }
    for (size_t n = std::min<size_t>(4, kana.size()); n >= 2; n--) {
        size_t particle = 0;
        for (const std::u32string_view x : kParticleRuns) {
            if (kana.substr(n).starts_with(x)) particle = std::max(particle, x.size());
        }
        if (particle == 0 || n + particle != kana.size()) continue;
        // A pronoun and its particle that the name layer has whole, of any class, is that name (ソコデ, a place).
        if (!snap.NameRecords(Utf8(kana)).empty()) return 0;
        if (kana.back() == U'ノ' && !IsKanjiRune(after)) continue;
        const std::string head = Utf8(kana.substr(0, n));
        if (ctx.named != nullptr && ctx.named->contains(head)) return 0;
        const NounRow hira = FirstNounRow(ToHiragana(head), snap);
        if (!KeyTags(head, ctx, snap).empty()) {
            // The katakana row of the head is a pronoun's: its own (カレ 그) or the Korean of the hiragana
            // pronoun (ボク 나 as ぼく 나), not another word (ドイツ 독일 beside どいつ 어느 놈, ウチ 안).
            const NounRow own = FirstNounRow(head, snap);
            const bool same =
                own.found && std::find(hira.pronouns.begin(), hira.pronouns.end(), own.korean) != hira.pronouns.end();
            return own.pronoun || same ? n + particle : 0;
        }
        if (named(kana.substr(0, n))) return 0;
        if (hira.pronoun) return n + particle;
    }
    return 0;
}

// Whether a line written only in katakana and with the punctuation of speech (…、！？。)
// is speech when IsKataSpeech says no: two or more of its runs, of two or more kana,
// read as words, or one with grammar evidence next to a sound or phrase already written
// in Hangul (コレデ…シズメェッ！). A run of a name of the name layer or one joined to
// another by ・ or ＝ (トワ・エ・モワ) does not count, nor does one of katakana words
// only (ラブライブ).
bool IsPlainKataSpeech(const output::Pieces& line, const std::vector<const KataRun*>& runs,
                       const dict::Snapshot& snap) {
    std::string text;
    int sounds = 0;
    for (const output::Piece& p : line) {
        text += TextOf(p);
        if (p.span != output::SpanText) {
            bool syllable = false;
            for (std::string_view s = p.text; !s.empty() && !syllable;) {
                const text::Rune r = text::DecodeRune(s);
                syllable = r.cp >= U'가' && r.cp <= U'힣';
                s.remove_prefix(r.size);
            }
            if (syllable) sounds++;
        }
    }
    bool punctuated = false, joined = false;
    for (std::string_view s = text; !s.empty();) {
        const text::Rune r = text::DecodeRune(s);
        punctuated = punctuated || RuneIn(r.cp, U"…‥、！？。!?");
        joined = joined || RuneIn(r.cp, U"・＝");
        s.remove_prefix(r.size);
    }
    if (!punctuated || joined) return false;
    int words = 0, evidence = 0;
    for (const KataRun* r : runs) {
        if (r->pieces.empty() || r->kana.size() < 2 || !snap.NameRecords(Utf8(r->kana)).empty()) continue;
        if (std::none_of(r->pieces.begin(), r->pieces.end(), [](const KataPiece& p) { return p.kind != PieceKind::Kata; })) {
            continue;
        }
        words++;
        evidence += Evidence(*r);
    }
    return words >= 2 || (words == 1 && sounds > 0 && evidence > 0);
}

// Whether a katakana run after a kanji is its okurigana or particle: a particle of
// kParticleRuns, or a run without a dictionary sense that starts with a kana that
// may follow a stem (来マシタ, 困ッタ).
bool Okurigana(const KataRun& r, const LineContext& ctx, const dict::Snapshot& snap) {
    if (std::find(std::begin(kParticleRuns), std::end(kParticleRuns), r.kana) != std::end(kParticleRuns)) return true;
    if (!KeyTags(Utf8(r.kana), ctx, snap).empty()) return false;
    return RuneIn(r.kana[0] - 0x60, kConjKana) || r.kana[0] == U'ッ' || r.kana[0] == U'ヲ';
}

// Whether a line without hiragana writes its okurigana and particles in katakana
// (痛イ……沈マナイ, 目ヲ開ケテ): two or more katakana runs follow a kanji, start with a
// kana that may follow a stem or is a particle, and are not katakana words.
bool IsOkuriganaSpeech(const output::Pieces& line, const std::vector<std::vector<KataRun>>& runs,
                       const LineContext& ctx, const dict::Snapshot& snap) {
    int n = 0;
    for (size_t k = 0; k < line.size(); k++) {
        const std::string_view text = TextOf(line[k]);
        for (const KataRun& r : runs[k]) {
            if (IsKanjiRune(LastRune(text.substr(0, r.start)).cp) && Okurigana(r, ctx, snap)) n++;
        }
    }
    return n >= 2;
}

// ---- katakana words ----

// Pronouns, demonstratives and adjectives that fiction writes in katakana for
// emphasis; adjective marks the adjectives. Each is also a possible character name.
// オレ and オマエ are not here: the base dictionary reads them as 나 and 너, and おれ
// also reads as 折れ.
// A verb is written in its kanji form (as), which keeps it apart from the kana around
// it (出さないとコロス 出さないと殺す), and reads as a predicate like an adjective.
struct KataWord {
    std::string_view word;
    bool adjective;
    std::string_view as = {};
};

constexpr KataWord kKataWords[] = {
    {"アレ", false}, {"ソレ", false}, {"コレ", false}, {"ドレ", false}, {"ナニ", false},
    {"ダレ", false}, {"ココ", false}, {"ソコ", false}, {"ドコ", false}, {"アタシ", false},
    {"アンタ", false}, {"ダメ", true}, {"ヤバイ", true}, {"スゴイ", true}, {"カワイイ", true},
    {"ウルサイ", true}, {"ヒドイ", true}, {"コワイ", true}, {"ウザイ", true}, {"マズイ", true},
    {"コロス", true, "殺す"}, {"ブチコロス", true, "ぶっ殺す"}, {"シネ", true, "死ね"}, {"キエロ", true, "消えろ"},
    {"ユルサナイ", true, "許さない"}, {"ヤメテ", true, "やめて"}, {"タスケテ", true, "助けて"},
};

constexpr std::u32string_view kSentenceEnd = U"。！？!?…‥」』";
// What may follow a word clipped by a closing ッ: a pause as well as an end (コワイッ、).
constexpr std::u32string_view kClippedEnd = U"！？!?…‥。、」』）)～― 　";

// The stem of 行く written in katakana with its conjugation in hiragana, as fiction writes
// the verb for climax (イっちゃう, イッた, イクの, イきそう, イかせて): the katakana run and the
// hiragana it must be followed by, and its kanji spelling. イケ is left out (イケる, イケてる).
struct KataStem {
    std::string_view run;
    std::string_view as;
    std::string_view next[12];
};

constexpr KataStem kKataStems[] = {
    {"イ", "行", {"った", "って", "っち", "っし", "く", "き", "か", "こ"}},
    {"イッ", "行っ", {"た", "て", "ち", "し"}},
    {"イク", "行く", {"の", "ん", "っ", "ぅ", "よ", "ね", "わ", "ぞ", "から", "まで", "時", "とき"}},
    {"イキ", "行き", {"そう", "そ", "ま", "た", "す", "っぱ", "続"}},
    {"イカ", "行か", {"せ", "され", "な"}},
    {"イコ", "行こ", {"う"}},
};

// The length of the longest key a lookup of s matches.
size_t Longest(std::string_view s, const LineContext& ctx, const dict::Snapshot& snap) {
    size_t n = 0;
    for (const dict::Candidate& c : snap.GetWordInfo(s, dict::LookupMode::General, ctx.lookup).list) {
        n = std::max(n, c.source.size());
    }
    return n;
}

// Whether the hiragana word w, with its follower, would join the text around it into
// a dictionary word: one that starts in the hiragana before it and reaches into w
// (からだめ, じゃあだめ), or one that starts with w and ends after its follower (あれだけ).
bool JoinsWord(std::string_view before, const std::string& w, std::string_view after, const LineContext& ctx,
               const dict::Snapshot& snap) {
    std::string_view tail = after.substr(0, 12);
    while (!tail.empty() && !ValidUtf8(tail)) tail.remove_suffix(1);
    const std::string word = w + std::string(tail);
    if (Longest(word, ctx, snap) > w.size()) return true;
    size_t k = before.size();
    for (int i = 0; i < 3; i++) {
        const text::Rune r = LastRune(before.substr(0, k));
        if (!IsHiraganaRune(r.cp) || r.size == 0 || r.size > k) break;
        k -= r.size;
        if (Longest(std::string(before.substr(k)) + word, ctx, snap) > before.size() - k) return true;
    }
    return false;
}

// Whether a plain dictionary (a name registry included) or the name layer gives the key
// s a sense in a lookup.
bool HasUserSense(std::string_view s, const LineContext& ctx, const dict::Snapshot& snap) {
    for (const dict::Candidate& c : snap.GetWordInfo(s, dict::LookupMode::General, ctx.lookup).list) {
        if (c.user != nullptr && c.user->key.size() == s.size()) return true;
    }
    return false;
}

// Whether a plain dictionary other than the name layer gives the key s a sense.
bool HasPlainSense(std::string_view s, const LineContext& ctx, const dict::Snapshot& snap) {
    for (const dict::Candidate& c : snap.GetWordInfo(s, dict::LookupMode::General, ctx.lookup).list) {
        if (c.user != nullptr && !c.user->nameLayer && c.user->key.size() == s.size()) return true;
    }
    return false;
}

// How a dictionary word other than a name reads the katakana run word with rest, the text
// after it: a verb whose conjugation rest goes on with (イキった), or another word that rest
// leaves or continues with a particle (イカなんて). 0 for none, 1 for the text as written, 2
// when the first kana of rest is in katakana in the word (イかれてる: イカれ).
int KnownWord(std::string_view word, std::string_view rest, const LineContext& ctx, const dict::Snapshot& snap) {
    std::string spellings[2] = {std::string(word) + std::string(rest), {}};
    const text::Rune first = text::DecodeRune(rest);
    if (IsHiraganaRune(first.cp)) {
        spellings[1] = std::string(word);
        text::AppendRune(spellings[1], first.cp + 0x60);
        spellings[1] += rest.substr(first.size);
    }
    for (int k = 0; k < 2; k++) {
        const std::string& text = spellings[k];
        if (text.empty()) continue;
        const size_t least = k == 0 ? word.size() : word.size() + 3;  // a katakana is three bytes
        for (const dict::Candidate& c : snap.GetWordInfo(text, dict::LookupMode::General, ctx.lookup).list) {
            if (c.codes == nullptr || c.source.size() < least || (c.user != nullptr && c.user->nameLayer) ||
                c.codes->sem.HasPrefix("QPN")) {
                continue;
            }
            const std::string_view tail = std::string_view(text).substr(c.source.size());
            const std::string_view part = c.codes->partText;
            if (part.size() == 4 && part[0] == 'M') {
                const int kind = part[3] - '0';
                for (int branch = 0; branch < word::kConjugationBranches; branch++) {
                    const std::string_view conj = word::Conjugation(kind, branch);
                    if (!conj.empty() && conj.find_first_of("(X") == std::string_view::npos && tail.starts_with(conj)) {
                        return k + 1;
                    }
                }
                continue;
            }
            const text::Rune next = text::DecodeRune(tail);
            if (tail.empty() || !IsHiraganaRune(next.cp)) return k + 1;
            if (dict::StartsWithMember(HDTRANS_CLASS("follower.kata-noun"), tail) > 0) return k + 1;
        }
    }
    return 0;
}

// The word a katakana run that ends in ッ before punctuation or the end clips (テメェッ！
// テメェ, バカッ！ バカ): the run without ッ when it is a dictionary word other than a name;
// empty otherwise.
std::string_view ClippedWord(std::string_view run, std::string_view rest, const LineContext& ctx,
                             const dict::Snapshot& snap) {
    constexpr std::string_view kTsu = "ッ";
    if (!run.ends_with(kTsu) || text::RuneCount(run) < 3) return {};
    const char32_t next = text::DecodeRune(rest).cp;
    if (next != 0 && !RuneIn(next, kClippedEnd)) return {};
    const std::string_view bare = run.substr(0, run.size() - kTsu.size());
    if (ctx.named != nullptr && ctx.named->contains(std::string(run))) return {};
    // A plain row that holds the run with its ッ is that word (コケッ, the cry of a hen, not コケ).
    if (HasPlainSense(run, ctx, snap)) return {};
    for (const dict::Candidate& c : snap.RetrieveRecords(bare, dict::LookupMode::General)) {
        if (c.codes != nullptr && !c.codes->sem.HasPrefix("QPN")) return bare;
    }
    return HasPlainSense(bare, ctx, snap) ? bare : std::string_view{};
}

// Whether the katakana run has the shape of a native adverb: two or more kana said twice
// (ジワジワ, see Doubled), or four kana framed as
// kana.mimetic-adverb-frame (シッカリ, ヒンヤリ).
bool AdverbShape(std::u32string_view k) {
    if (Doubled(k)) return true;
    if (k.size() != 4) return false;
    const std::u32string frame = {k[1], k[3]};
    return dict::InClass(HDTRANS_CLASS("kana.mimetic-adverb-frame"), ToHiragana(Utf8(frame)));
}

// Whether text starts with a conjugation of the verb kind.
bool ConjugatesWith(int kind, std::string_view text) {
    for (int branch = 0; branch < word::kConjugationBranches; branch++) {
        const std::string_view conj = word::Conjugation(kind, branch);
        if (!conj.empty() && conj.find_first_of("(X") == std::string_view::npos && text.starts_with(conj)) return true;
    }
    return false;
}

// Whether ending, the hiragana of a katakana run right after prev, is a polite ending or the copula
// written in katakana (kana.spelled-ending): ます and its forms after a verb stem in い or え or a kanji
// (伝えマシタ, 思いマス; not the マス of 堅実なマス), です and its forms after a kana or a kanji (悪いデスよ),
// and っす after a kanji or a kana (校舎内ッスよ, 行きましたッスよ).
bool SpelledEnding(std::string_view ending, char32_t prev) {
    if (!dict::InClass(HDTRANS_CLASS("kana.spelled-ending"), ending)) return false;
    // A numeral before マス counts squares (一マス), and ends nothing.
    if (ending.starts_with("ま")) {
        return (IsKanjiRune(prev) && !RuneIn(prev, U"一二三四五六七八九十百千万何数両半")) ||
               RuneIn(prev, U"いきしちにひみりぎじびぴえけせてねへめれげぜでべぺ");
    }
    if (ending.starts_with("で")) return IsKanjiRune(prev) || IsHiraganaRune(prev);
    return IsKanjiRune(prev) || (IsHiraganaRune(prev) && !RuneIn(prev, U"ぁぃぅぇぉっゃゅょゎえけげせぜてでねへべぺめれ"));
}

// Whether ending, the kana of a katakana run after an i-adjective stem, is a whole ending of it:
// い, く, かっ, さ and the like of follower.kata-adjective-stem, alone or with た or て (かった, くて).
bool WholeAdjective(std::string_view ending) {
    const std::size_t n = dict::StartsWithMember(HDTRANS_CLASS("follower.kata-adjective-stem"), ending);
    if (n == 0) return false;
    const std::string_view more = ending.substr(n);
    return more.empty() || more == "た" || more == "て";
}

// Whether ending, the hiragana of a katakana run after the stem of a verb of kind, is a whole
// form of the verb: a conjugation and what may end the form after it, as
// follower.kata-verb-whole lists them (マッテ 待っ+て, ワカラナイ 分から+ない, ヤメロ やめ+ろ,
// コロシテヤル 殺し+て+やる). The conjugation of an ichidan verb may be empty (ヤメナイ). The
// dictionary form alone needs a run of three kana or more with something after it that does not
// leave the run standing as a call (long_: …ワラエルッ！; not タツ or ネル, nor ノボル！ or
// ノボル、 at the start of a line, 「ノボル」と, read as a given name); with an ending in the run it
// may stand as a call (イクヨ！ 行くよ) but for one before a comma (comma: テルヨ、来て, a name).
bool WholeVerb(int kind, std::string_view ending, bool long_, bool comma, std::size_t& afterSize) {
    static constexpr std::pair<std::string_view, int> kBranches[] = {
        {"dict", 0}, {"past", 6}, {"te", 7}, {"neg", 8}, {"stem", 10}, {"imp", 11}, {"imp2", 12}, {"cha", 17},
    };
    for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("follower.kata-verb-whole"))) {
        const std::size_t colon = m.find(':');
        if (colon == std::string_view::npos) continue;
        const std::string_view name = m.substr(0, colon), after = m.substr(colon + 1);
        for (const auto& [n, branch] : kBranches) {
            if (n != name || (branch == 0 && (after.empty() ? !long_ : comma))) continue;
            const std::string_view conj = word::Conjugation(kind, branch);
            if (conj.find_first_of("(X") != std::string_view::npos || (conj.empty() && after.empty())) continue;
            if (ending.size() == conj.size() + after.size() && ending.starts_with(conj) && ending.ends_with(after)) {
                afterSize = after.size();
                return true;
            }
        }
    }
    return false;
}

// Whether rest, the text after a katakana run, is what follows a predicate: the end of the line, a
// sentence end, a closing mark after a closing ッ (tsu), a final particle (final: after a form in い),
// a particle or a predicate of follower.kata-adjective or follower.kata-verb (の only before an end), or,
// after a form in い, a kanji noun it describes (イイ男).
bool PredicateFollows(std::string_view rest, bool tsu, bool final) {
    const char32_t next = text::DecodeRune(rest).cp;
    if (rest.empty() || next == U'\n' || next == U'\r' || RuneIn(next, kSentenceEnd) || (tsu && RuneIn(next, kClippedEnd))) return true;
    // の after the run is the nominal の of a predicate only before an end or a final particle (ヨカッタの？);
    // before a noun it is the genitive of a name or a noun (タイの).
    if (rest.starts_with("の")) {
        const std::string_view after = rest.substr(std::string_view("の").size());
        const char32_t r = text::DecodeRune(after).cp;
        return after.empty() || RuneIn(r, kSentenceEnd) || RuneIn(r, U"かよねにで");
    }
    if (dict::StartsWithMember(HDTRANS_CLASS("follower.kata-adjective"), rest) > 0 ||
        dict::StartsWithMember(HDTRANS_CLASS("follower.kata-verb"), rest) > 0) {
        return true;
    }
    return final && (dict::StartsWithMember(HDTRANS_CLASS("follower.kata-adjective-final"), rest) > 0 || IsKanjiRune(next));
}

// The hiragana spelling of a katakana run that writes a native word for emphasis, or "":
//   - a verb or i-adjective stem that the hiragana after the run conjugates (カブれない
//     かぶれない, ナメられ なめられ, ビビッた びびった) or that runs on into the text after it
//     (ブッ放す ぶっ放す, ベタぼれ べたぼれ), unless a particle, an honorific or a drawn
//     honorific follows the run (サッちゃん, サラったら, アルくぅん) or the run is a person of the
//     name layer before suru.verbal-noun-start (ナオして, ナオすごい);
//   - a verb written whole in katakana before what follows a predicate, a comma or a quoting と:
//     its stem and a whole form of it (WholeVerb) fill the run but for a closing ッ or a drawn
//     tail (マッテ！ まって, ワカッタ… わかった, ヤメテェ…… やめて), when the run is no katakana key
//     at all, no name of the name layer and no stem with a particle after it;
//   - an adverb of AdverbShape (シッカリと しっかりと, ヤッパリ やっぱり), a unit said twice only
//     before と that does not quote it, a kanji or a hiragana word other than a particle or the
//     copula (ソロソロ帰ろう; not マルマルです, メキメキという, ウソウソ！).
// The run must be no katakana word: no key other than a name, a row that spells its sound
// (パラパラ 파라파라) or a stem the text does not conjugate reads it, and no name of the document.
std::string NativeSpelling(std::string_view word, bool tsu, std::string_view rest, const LineContext& ctx,
                           const dict::Snapshot& snap, bool call, bool afterKanji) {
    const std::u32string k = Runes(word);
    if (k.size() < 2) return {};
    if (ctx.named != nullptr && ctx.named->contains(std::string(word))) return {};
    std::string_view tail = rest.substr(0, 15);
    while (!tail.empty() && !ValidUtf8(tail)) tail.remove_suffix(1);
    const std::string written = std::string(word) + std::string(tail);
    for (const dict::Candidate& c : snap.GetWordInfo(written, dict::LookupMode::General, ctx.lookup).list) {
        if (c.codes == nullptr || c.source.size() < word.size() || (c.user != nullptr && c.user->nameLayer) ||
            c.codes->sem.HasPrefix("QPN")) {
            continue;
        }
        if (c.source.size() > word.size()) return {};
        const std::string_view part = c.codes->partText;
        if (part.size() == 4 && (part[0] == 'M' || part[0] == 'H')) {
            if (part[0] == 'H' || ConjugatesWith(part[3] - '0', rest)) return {};
        } else if (!SoundGloss(c)) {
            return {};
        }
    }
    const std::string hira = ToHiragana(word);
    const std::string spelled = hira + std::string(tail);
    const std::u32string next = Runes(tail);
    const auto drawn = [&](size_t n) { return n < next.size() && dict::InClassRune(HDTRANS_CLASS("kana.drawn-out"), next[n]); };
    // A person's name before し, さ, す or せ stays the name: they start する or a word of their
    // own (ナオして, ナオすごい), not the conjugation of a stem.
    bool nameThenSuru = dict::StartsWithMember(HDTRANS_CLASS("suru.verbal-noun-start"), rest) > 0;
    if (nameThenSuru) {
        const std::vector<dict::Record> names = snap.NameRecords(word);
        nameThenSuru = std::any_of(names.begin(), names.end(), [](const dict::Record& r) { return r.codes != nullptr && r.codes->sem.HasPrefix("QPN"); });
    }
    // A run that the name layer reads as a person or a place (アオイ, ミドリ) is no whole word in katakana.
    const std::vector<dict::Record> nameRows = snap.NameRecords(word);
    const bool named = std::any_of(nameRows.begin(), nameRows.end(), [](const dict::Record& r) { return r.codes != nullptr && r.codes->sem.HasPrefix("QP"); });
    // A particle, an honorific or a drawn honorific (くぅん) after the run.
    const bool nounFollows = drawn(1) || dict::StartsWithMember(HDTRANS_CLASS("follower.kata-noun"), rest) > 0 ||
                             dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), rest) > 0;
    const bool quoted = dict::StartsWithMember(HDTRANS_CLASS("follower.quoting-to"), rest) > 0;
    const bool adverbial = !next.empty() && !quoted && !drawn(0) &&
                           (IsKanjiRune(next[0]) || dict::InClassRune(HDTRANS_CLASS("follower.kata-adverb"), next[0]) ||
                            (IsHiraganaRune(next[0]) && !nounFollows));
    // The reading of the run without a closing ッ or a drawn tail of ー or small vowels (ヤメテェ,
    // マッテー; a small vowel only after a form of three kana or more, as it also spells a contracted
    // word: イテェ 痛え), the tail ～ when it holds a ー, and whether a row other than a name has the run as
    // its katakana key, a loanword even when its Korean spells the sound (ネタ 네타, カット 컷).
    std::string core = hira, drawnTail;
    bool hasTail = false;  // the drawn tail has a small vowel
    bool teDrawl = false;  // the tail is two え after a te form
    {
        std::u32string h = Runes(hira);
        size_t e = h.size();
        if (tsu && e > 0 && h[e - 1] == U'っ') e--;
        bool dash = false;
        while (e > 1 && (h[e - 1] == U'ー' || (RuneIn(h[e - 1], U"ぁぃぅぇぉ") && VowelOf(h[e - 1] + 0x60) == VowelOf(h[e - 2] + 0x60)))) {
            dash = dash || h[e - 1] == U'ー';
            hasTail = hasTail || h[e - 1] != U'ー';
            e--;
        }
        // Two え that draw out the て or で of a te form before a shout's end (ヤメテエエ！ やめて), as
        // RewriteEmphasis drops them in hiragana.
        const char32_t r0 = text::DecodeRune(rest).cp;
        if (!hasTail && !dash && e >= 3 && h[e - 1] == U'え' && h[e - 2] == U'え' && RuneIn(h[e - 3], U"てで") &&
            (rest.empty() || RuneIn(r0, U"！!…‥"))) {
            e -= 2;
            teDrawl = true;
        }
        core = Utf8(std::u32string_view(h).substr(0, e));
        if (dash) drawnTail = "～";
    }
    // A key that reads into the drawn tail makes it part of a word, not a tail; a key may take one
    // of two drawn え (ミテエエ: みてえ).
    bool tailWord = false;
    const std::size_t tailFrom = core.size() + (teDrawl ? std::string_view("え").size() : 0);
    for (const dict::Candidate& c : snap.GetWordInfo(hira, dict::LookupMode::General, ctx.lookup).list) {
        tailWord = tailWord || (c.codes != nullptr && c.source.size() > tailFrom && !(c.user != nullptr && c.user->nameLayer));
    }
    const auto keyed = [&](std::string_view w) {
        for (const dict::Candidate& c : snap.GetWordInfo(w, dict::LookupMode::General, ctx.lookup).list) {
            if (c.codes != nullptr && c.source == w && !(c.user != nullptr && c.user->nameLayer) && !c.codes->sem.HasPrefix("QP")) return true;
        }
        return false;
    };
    const bool kataRow = keyed(word);
    std::size_t afterSize = 0;  // the ending WholeVerb found in the run after the form (ワカッタヨ: よ)
    for (const dict::Candidate& c : snap.GetWordInfo(spelled, dict::LookupMode::General, ctx.lookup).list) {
        if (c.codes == nullptr || (c.user != nullptr && c.user->nameLayer) || c.codes->sem.HasPrefix("QPN")) continue;
        const std::string_view part = c.codes->partText;
        if (part.size() != 4) continue;
        const std::string_view after = std::string_view(spelled).substr(std::min(c.source.size(), spelled.size()));
        const bool runsOn = c.source.size() > hira.size();
        if (part[0] == 'M' && !nameThenSuru && (runsOn || (!next.empty() && IsHiraganaRune(next[0]) && !nounFollows))) {
            // The stem covers the run, but for a closing ッ that starts the conjugation.
            if (c.source.size() + (tsu ? 3 : 0) < hira.size()) continue;
            // An ichidan stem that takes in okurigana after the run may stand bare (カブれない).
            if (ConjugatesWith(part[3] - '0', after) || (runsOn && part[3] == '7')) return hira;
        } else if (part[0] == 'M' && part[1] == '4' && !runsOn && !named && !nameThenSuru && !nounFollows && !kataRow && !tailWord &&
                   c.source.size() < core.size() && (!hasTail || text::RuneCount(core) >= 3) &&
                   WholeVerb(part[3] - '0', std::string_view(core).substr(c.source.size()), text::RuneCount(core) >= 3 && !rest.empty() && !call, rest.starts_with("、") || rest.starts_with("，"), afterSize) &&
                   // nor a katakana key before that ending (カッタヨ: カッタ, a cutter)
                   (afterSize == 0 || !keyed(word.substr(0, core.size() - afterSize))) &&
                   (PredicateFollows(rest, tsu, false) || quoted || rest.starts_with("、"))) {
            // A verb written whole in katakana (マッテ！ 待って, ワカッタ… 分かった, ヤメテェ！ やめて):
            // the stem and a whole form of it fill the run, but for a closing ッ or a drawn tail, before
            // what follows a predicate, a comma or a quoting と (ワカッタと言った).
            return core + drawnTail;
        } else if (part[0] == 'H' && part[1] == '7' && c.source.size() == hira.size() && !tsu && !nounFollows) {
            if (dict::StartsWithMember(HDTRANS_CLASS("follower.kata-adjective-stem"), after) > 0) return hira;
        } else if (part[0] == 'H' && part[1] == '7' && c.source.size() < hira.size() &&
                   (c.source.size() >= 6 || c.source == "い" || c.source == "よ") && !named &&
                   WholeAdjective(std::string_view(hira).substr(c.source.size())) && PredicateFollows(rest, tsu, hira.ends_with("い"))) {
            // An i-adjective written whole in katakana (ズルイわね, イイんだ, マズカッタ), before what
            // follows a predicate: the stem and its ending fill the run. A stem of one kana is that of
            // いい or よい (ヨカッタ), not an auxiliary such as たい (タイの is the country).
            return hira;
        } else if ((part[0] == 'E' || part[0] == 'N') && part[1] == '3' && c.source.size() >= hira.size() &&
                   AdverbShape(k) && !quoted && (!Doubled(k) || adverbial)) {
            const std::string_view more = std::string_view(c.source).substr(hira.size());
            if (more.empty() || dict::InClass(HDTRANS_CLASS("follower.kata-adverb"), more)) return hira;
        } else if ((part[0] == 'E' || part[0] == 'N') && part[1] == '3' && tsu && !named &&
                   std::string_view(c.source) == hira + "と") {
            // A mimetic adverb whose っ closes the run before its と (ジッと じっと, ホッと): no name ends so.
            return hira;
        }
    }
    // A noun written in katakana for emphasis before a particle or the copula (マドが 窓が, カイテキに 快適に;
    // LEX-4823): the run has no katakana row, no ending ッ or drawn tail, and no honorific after it; neither the
    // run nor its hiragana is a name of the name layer; the first noun row of the hiragana is a common noun or
    // pronoun with one meaning that means more than its sound (FirstNounRow; not ゆき 행, かつやま 가츠야마 nor
    // しんせん 신선, 영묘한 샘, which may be a place); the hiragana stays that word before the text after it
    // (WholeInText; not ワキが わきが, ゴスの ごすの); and the run is of
    // two morae or of four or more. Three morae is the common shape of the names that the name layer lacks
    // (ソウトは, シャオンと), and two-mora names are mostly in it (ユキ, ハナ, ミナ). After a kanji the run ends a
    // compound in its own sense (小ザル 小猿).
    const int morae = Morae(Runes(hira));
    if (morae != 3 && !afterKanji && !kataRow && !named && !tsu && core == hira && !tailWord && nounFollows && !drawn(1) &&
        dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), rest) == 0) {
        const std::vector<dict::Record> hiraNames = snap.NameRecords(hira);
        const bool hiraNamed = std::any_of(hiraNames.begin(), hiraNames.end(), [](const dict::Record& r) {
            return r.codes != nullptr && r.codes->sem.HasPrefix("QP");
        });
        if (!hiraNamed) {
            const NounRow noun = FirstNounRow(hira, snap);
            if (noun.common && WholeInText(hira, spelled, noun.korean, ctx, snap)) return hira;
        }
    }
    return {};
}

// The spelling that pairs, a class of katakana and the word it spells (サイコー=最高), gives the katakana run w, or "".
std::string_view SpelledAs(std::span<const std::string_view> pairs, std::string_view w) {
    for (const std::string_view pair : pairs) {
        const std::size_t eq = pair.find('=');
        if (eq != std::string_view::npos && pair.substr(0, eq) == w) return pair.substr(eq + 1);
    }
    return {};
}

// The spelling kana.native-katakana gives the katakana run w before rest, or "". Before a が that goes on with no pause an adjective of
// kana.native-katakana-noun is the noun (カワイイが止まらない; カワイイが、 is but).
std::string_view NativeKatakana(std::string_view w, std::string_view rest) {
    constexpr std::string_view kGa = "が";
    if (rest.starts_with(kGa) && rest.size() > kGa.size() && !RuneIn(text::DecodeRune(rest.substr(kGa.size())).cp, U"、，,。．…‥！？!?\n")) {
        if (const std::string_view noun = SpelledAs(dict::ClassMembers(HDTRANS_CLASS("kana.native-katakana-noun")), w); !noun.empty()) return noun;
    }
    return SpelledAs(dict::ClassMembers(HDTRANS_CLASS("kana.native-katakana")), w);
}

// Whether the hiragana h is a conjugation of the verb kind followed by nothing or by function words of
// kFuncWords that fill it (られ|ていた, っ|た; not さ|んらぐ nor し|にあでぃれくたー, loanwords after 正, 成).
// A stem form (the passive, causative or potential stem, the irrealis; the bare stem of an ichidan kind:
// 食べ|ない, 見|たい, 寝|ます) takes only the endings that follow a stem (FuncWord::after), not a particle
// (食べが, 力ま|な, 生ま|な). The continuative is also a noun (返り討ち|だ).
// Whether h is empty or particles of kFuncWords, those that follow anything, fill it (だ, には).
bool ParticlesFill(std::u32string_view h) {
    std::vector<char> filled(h.size() + 1, 0);
    filled[0] = 1;
    for (size_t i = 0; i < h.size(); i++) {
        if (!filled[i]) continue;
        for (const FuncWord& f : kFuncWords) {
            if (f.after.empty() && h.substr(i).starts_with(f.word)) filled[i + f.word.size()] = 1;
        }
    }
    return filled[h.size()] != 0;
}

bool ConjugationFills(int kind, std::u32string_view h) {
    enum : char { kNone, kStem, kWord };
    std::vector<char> filled(h.size() + 1, kNone);
    for (int branch = 0; branch < word::kConjugationBranches; branch++) {
        const std::u32string conj = Runes(word::Conjugation(kind, branch));
        if (conj.empty() || conj.find_first_of(U"(X") != std::u32string::npos || !h.starts_with(conj)) continue;
        const bool stem = branch == 1 || branch == 2 || branch == 4 || branch == 8 || branch == 13;
        filled[conj.size()] = std::max<char>(filled[conj.size()], stem ? kStem : kWord);
    }
    if (word::Conjugation(kind, 8).empty() || word::Conjugation(kind, 10).empty()) filled[0] = kStem;
    for (size_t i = 0; i < h.size(); i++) {
        if (filled[i] == kNone) continue;
        for (const FuncWord& f : kFuncWords) {
            if ((filled[i] == kWord || !f.after.empty()) && h.substr(i).starts_with(f.word)) filled[i + f.word.size()] = kWord;
        }
    }
    return filled[h.size()] != kNone;
}

// Whether a word or name that starts in the one to three characters of before ahead of its byte k ends where
// the run hira starts: the text from k ends that word (入力マナ 入力, 学生ミナ 学生), no verb stem of its own. A verb
// whose stem ends there and conjugates over hira (落ち着カナイ 落ち着く), or a word from there that ends in hira
// before nothing but particles (気持チ 気持ち, 返り討チダ 返り討ち|だ), reads the run as its okurigana.
bool WordEndsAtRun(std::string_view before, size_t k, std::string_view hira, std::string_view tail, const LineContext& ctx,
                   const dict::Snapshot& snap) {
    const std::u32string h = Runes(hira);
    bool ends = false;
    size_t j = k;
    for (int m = 0; m < 3 && j > 0; m++) {
        j -= LastRune(before.substr(0, j)).size;
        const size_t to = before.size() - j;
        const std::vector<dict::Record> names = snap.NameRecords(before.substr(j));
        ends = ends || std::any_of(names.begin(), names.end(), [](const dict::Record& r) { return r.codes != nullptr && r.codes->sem.HasPrefix("QP"); });
        const std::string spelled = std::string(before.substr(j)) + std::string(hira) + std::string(tail);
        for (const dict::Candidate& c : snap.GetWordInfo(spelled, dict::LookupMode::General, ctx.lookup).list) {
            if (c.codes == nullptr || c.source.size() < to) continue;
            const std::string_view part = c.codes->partText;
            const bool verb = part.size() == 4 && part[0] == 'M';
            if (c.source.size() == to) {
                if (verb && ConjugationFills(part[3] - '0', h)) return false;
                ends = true;
            } else if (!verb && c.source.size() <= to + hira.size() &&
                       ParticlesFill(Runes(std::string_view(hira).substr(c.source.size() - to)))) {
                return false;
            }
        }
    }
    return ends;
}

// Whether the katakana run word after before, which ends in a kanji, writes the okurigana of the verb
// whose stem those kanji are, as prose writes a verb for emphasis (見ラレテイタ 見られていた, 困ッタ): the run
// starts with a kana that conjugates a stem or ends an ichidan or ずる stem (信ジナイ, 撫デナイ) and has no
// katakana row but a proper noun's (Okurigana; 見タイ, not タイ the country), and a verb row keyed by the
// last one to three kanji, alone or with the start of the run, takes the rest of the run in hiragana as its
// conjugation; those kanji end no word that starts before them (WordEndsAtRun; 入力マナ). A loanword after a
// kanji (新アニメ, 米ツアー) has its own row or conjugates no stem.
bool KanjiOkurigana(std::string_view before, std::string_view word, std::string_view rest, const LineContext& ctx,
                    const dict::Snapshot& snap) {
    const std::string hira = ToHiragana(word);
    const char32_t first = text::DecodeRune(hira).cp;
    if (!RuneIn(first, kConjKana) && !RuneIn(first, U"ざじずぜぞだぢづでど")) return false;
    for (const dict::Candidate& c : snap.RetrieveRecords(word, dict::LookupMode::General)) {
        if (c.codes != nullptr && !c.codes->part.Empty() && !c.codes->sem.HasPrefix("Q")) return false;
    }
    bool userRow = false;
    ForUserEntries(word, ctx, [&](const dict::UserEntry& e) { userRow = userRow || !e.end; });
    if (userRow) return false;
    std::string_view tail = rest.substr(0, 15);
    while (!tail.empty() && !ValidUtf8(tail)) tail.remove_suffix(1);
    size_t k = before.size();
    for (int n = 0; n < 3; n++) {
        const text::Rune r = LastRune(before.substr(0, k));
        if (!IsKanjiRune(r.cp)) break;
        k -= r.size;
        if (WordEndsAtRun(before, k, hira, tail, ctx, snap)) continue;
        const std::string stem(before.substr(k));
        const std::string spelled = stem + hira + std::string(tail);
        for (const dict::Candidate& c : snap.GetWordInfo(spelled, dict::LookupMode::General, ctx.lookup).list) {
            if (c.codes == nullptr || (c.user != nullptr && c.user->nameLayer) || c.codes->sem.HasPrefix("QP")) continue;
            const std::string_view part = c.codes->partText;
            if (part.size() != 4 || part[0] != 'M' || c.source.size() < stem.size() ||
                c.source.size() >= stem.size() + hira.size()) {
                continue;
            }
            if (ConjugationFills(part[3] - '0', Runes(std::string_view(hira).substr(c.source.size() - stem.size())))) return true;
        }
    }
    return false;
}

// KataWordsToHiragana on one text piece; spanBefore and spanAfter report the spans
// around it.
std::string KataWordsIn(std::string_view text, bool spanBefore, bool spanAfter, const LineContext& ctx,
                        const dict::Snapshot& snap) {
    std::string b;
    size_t at = 0;
    for (size_t i = 0; i < text.size();) {
        const text::Rune c = text::DecodeRune(text.substr(i));
        if (!IsKatakanaRune(c.cp)) {
            i += c.size;
            continue;
        }
        const size_t start = i;
        i += RunOf(text.substr(i), IsKatakanaRune);
        const std::string_view word = text.substr(start, i - start);
        const char32_t prev = LastRune(text.substr(0, start)).cp;
        if (const std::string_view bare = ClippedWord(word, text.substr(i), ctx, snap); !bare.empty()) {
            b.append(text.substr(at, start - at));
            // A clipped adjective of kKataWords ends its sentence and reads as the word
            // (ダメッ！ だめ！).
            const KataWord* kw = nullptr;
            for (const KataWord& x : kKataWords) {
                if (x.word == bare && x.adjective) kw = &x;
            }
            if (kw != nullptr && prev != U'・' && prev != U'＝' && prev != U'の' && !HasUserSense(bare, ctx, snap) &&
                (ctx.named == nullptr || ctx.named->find(std::string(bare)) == ctx.named->end())) {
                b += kw->as.empty() ? ToHiragana(bare) : std::string(kw->as);
            } else {
                b += bare;
            }
            at = i;
            continue;
        }
        const KataStem* stem = nullptr;
        for (const KataStem& x : kKataStems) {
            if (x.run != word) continue;
            for (const std::string_view n : x.next) {
                if (!n.empty() && text.substr(i).starts_with(n)) stem = &x;
            }
        }
        const int known = stem != nullptr ? KnownWord(word, text.substr(i), ctx, snap) : 0;
        if (known == 2) {
            const text::Rune first = text::DecodeRune(text.substr(i));
            b.append(text.substr(at, i - at));
            text::AppendRune(b, first.cp + 0x60);
            i += first.size;
            at = i;
            continue;
        }
        if (stem != nullptr && known == 0 && prev != U'・' && prev != U'＝' && !(start == 0 && spanBefore) &&
            !HasPlainSense(word, ctx, snap) && (ctx.named == nullptr || ctx.named->find(word) == ctx.named->end())) {
            b.append(text.substr(at, start - at));
            b += stem->as;
            at = i;
            continue;
        }
        const std::string_view rest = text.substr(i);
        const char32_t next = text::DecodeRune(rest).cp;
        // A small ッ closing the run is the sound of the word, not part of it (ウルサイッ！).
        const bool tsu = word.size() > std::string_view("ッ").size() && word.ends_with("ッ");
        const std::string_view base = tsu ? word.substr(0, word.size() - std::string_view("ッ").size()) : word;
        const KataWord* kw = nullptr;
        for (const KataWord& x : kKataWords) {
            if (x.word == base && (!tsu || x.adjective)) kw = &x;
        }
        // The run joins a name or the span before it.
        const bool joined = prev == U'・' || prev == U'＝' || (start == 0 && spanBefore);
        // A polite ending or the copula spelled in katakana right after the word it ends (分かりマシタ,
        // 悪いデスよ, 校舎内ッスよ) is the ending in hiragana (SpelledEnding).
        if (const std::string ending = ToHiragana(word); !(start == 0 && spanBefore) && SpelledEnding(ending, prev)) {
            b.append(text.substr(at, start - at));
            b += ending;
            at = i;
            continue;
        }
        // A katakana spelling of a native word of kana.native-katakana (サイコー 最高, ソノ その,
        // ドコ どこ; spec LEX-4823), not joined to a name, after no digit, before no honorific, and
        // no name of the document or plain entry of the user's.
        if (const std::string_view as = NativeKatakana(base, rest); !as.empty() && !joined && !text::IsDigit(prev) &&
            dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), rest) == 0 && !HasPlainSense(word, ctx, snap) &&
            (ctx.named == nullptr || (!ctx.named->contains(std::string(word)) && !ctx.named->contains(std::string(base))))) {
            b.append(text.substr(at, start - at));
            b += as;
            if (tsu) b += "っ";
            at = i;
            continue;
        }
        if (kw == nullptr && !joined && IsKanjiRune(prev) && KanjiOkurigana(text.substr(0, start), word, rest, ctx, snap)) {
            b.append(text.substr(at, start - at));
            b += ToHiragana(word);
            at = i;
            continue;
        }
        if (kw == nullptr) {
            // After a digit the run counts something (1モグり), not a native word.
            if (joined || text::IsDigit(prev)) continue;
            // The run stands as a call (ノボル！, おい、アタル…): after the start of the line, a bracket, a
            // comma or a space and before a mark, a comma, a closing bracket or the end (「ノボル」と).
            const bool call = (start == 0 || RuneIn(prev, U"「『（(、，,　 \n")) && (rest.empty() || RuneIn(next, U"！!？?…‥、，,」』）)\n"));
            if (const std::string native = NativeSpelling(word, tsu, rest, ctx, snap, call, IsKanjiRune(prev)); !native.empty()) {
                b.append(text.substr(at, start - at));
                b += native;
                at = i;
            }
            continue;
        }
        std::string_view follower;
        // Sets follower to the n bytes of rest; whether there are any.
        const auto follows = [&](std::size_t n) {
            follower = rest.substr(0, n);
            return n > 0;
        };
        bool ok;
        if (kw->adjective) {
            ok = follows(dict::StartsWithMember(HDTRANS_CLASS("follower.kata-adjective"), rest)) ||
                 ((word.ends_with("イ") || !kw->as.empty()) && follows(dict::StartsWithMember(HDTRANS_CLASS("follower.kata-adjective-final"), rest))) ||
                 (!kw->as.empty() && follows(dict::StartsWithMember(HDTRANS_CLASS("follower.kata-verb"), rest)));
            // An adjective drawn out at the end (スゴイ～！ 대단해~!).
            std::string_view undrawn = rest;
            while (undrawn.starts_with("～") || undrawn.starts_with("〜")) undrawn.remove_prefix(std::string_view("～").size());
            const char32_t afterDrawn = text::DecodeRune(undrawn).cp;
            const bool drawnEnd = undrawn.size() < rest.size() && (undrawn.empty() || afterDrawn == U'\n' || RuneIn(afterDrawn, kSentenceEnd));
            ok = ok || (rest.empty() && !spanAfter) || next == U'\n' || next == U'\r' || RuneIn(next, kSentenceEnd) ||
                 (tsu && RuneIn(next, kClippedEnd)) || (word.ends_with("イ") && drawnEnd);
        } else {
            ok = follows(dict::StartsWithMember(HDTRANS_CLASS("follower.kata-pronoun"), rest));
            ok = ok && !(word == "アレ" && RuneIn(next, U"？?"));
        }
        if (!ok || joined || prev == U'の') continue;
        if (HasUserSense(word, ctx, snap) || HasUserSense(base, ctx, snap)) continue;
        if (ctx.named != nullptr &&
            (ctx.named->find(std::string(word)) != ctx.named->end() || ctx.named->find(std::string(base)) != ctx.named->end())) {
            continue;
        }
        // The ッ stays as っ where it closes the word (ウルサイッ！ うるさいっ！) and goes before a
        // particle or copula, which carries the word on (ダメッだよ だめだよ).
        const std::string hiragana =
            (kw->as.empty() ? ToHiragana(base) : std::string(kw->as)) + (tsu && follower.empty() ? "っ" : "");
        const bool kanji = !kw->as.empty() && !IsHiraganaRune(text::DecodeRune(kw->as).cp);
        if (!kanji &&
            JoinsWord(text.substr(0, start), hiragana + std::string(follower), rest.substr(follower.size()), ctx, snap)) {
            // The word stays in katakana, and loses the ッ before its particle all the same.
            if (tsu && !follower.empty()) {
                b.append(text.substr(at, start - at));
                b += base;
                at = i;
            }
            continue;
        }
        b.append(text.substr(at, start - at));
        b += hiragana;
        at = i;
    }
    if (at == 0) return std::string(text);
    b.append(text.substr(at));
    return b;
}

}  // namespace

namespace {

// Whether before ends in a name written in hiragana or kanji: two to four hiragana or two to
// four kanji that the name layer reads as a person and the other dictionaries only as a proper
// noun or not at all (ふたば, not この).
bool NameEnds(std::string_view before, const dict::Snapshot& snap) {
    const char32_t last = LastRune(before).cp;
    const bool kanji = IsKanjiRune(last);
    if (!kanji && !IsHiraganaRune(last)) return false;
    size_t start = before.size();
    for (int n = 1; n <= 4 && start > 0; n++) {
        const text::Rune r = LastRune(before.substr(0, start));
        if (r.size == 0 || (kanji ? !IsKanjiRune(r.cp) : !IsHiraganaRune(r.cp))) break;
        start -= r.size;
        if (n < 2) continue;
        const std::string_view t = before.substr(start);
        if (!LayerPerson(t, snap)) continue;
        bool word = false;
        for (const dict::Candidate& c : snap.RetrieveRecords(t, dict::LookupMode::General)) {
            word = word || (c.codes != nullptr && !c.codes->sem.HasPrefix("QPN") && !c.codes->part.ProperNoun());
        }
        if (!word) return true;
    }
    return false;
}

// text with the katakana honorific that ends a katakana run after a name, written in
// hiragana (ヨウタサマ ヨウタさま), and so with a katakana run that is only the honorific
// after a name in hiragana or kanji (ふたばチャン ふたばちゃん).
std::string KataHonorificsIn(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap) {
    std::string b;
    size_t at = 0;
    for (size_t i = 0; i < text.size();) {
        const text::Rune r = text::DecodeRune(text.substr(i));
        if (!IsKatakanaRune(r.cp)) {
            i += std::max<size_t>(1, r.size);
            continue;
        }
        const size_t start = i;
        i += RunOf(text.substr(i), IsKatakanaRune);
        const std::u32string kana = Runes(text.substr(start, i - start));
        size_t n = KataNameBeforeHonorific(kana, ctx, snap);
        if (n == 0 && !(dict::InClass(HDTRANS_CLASS("honorific.katakana-name"), Utf8(kana)) && NameEnds(text.substr(0, start), snap))) {
            continue;
        }
        b.append(text.substr(at, start - at));
        b += Utf8(std::u32string_view(kana).substr(0, n));
        b += ToHiragana(Utf8(std::u32string_view(kana).substr(n)));
        at = i;
    }
    if (at == 0) return std::string(text);
    b.append(text.substr(at));
    return b;
}

}  // namespace

output::Pieces KataHonorifics(const output::Pieces& text, const LineContext& ctx, const dict::Snapshot& snap) {
    output::Pieces out = text;
    for (output::Piece& p : out) {
        if (p.span == output::SpanText) p.text = KataHonorificsIn(p.text, ctx, snap);
    }
    return out;
}

output::Pieces KataSpeech(const output::Pieces& text, const LineContext& ctx, const dict::Snapshot& snap) {
    std::vector<output::Pieces> byLine = Lines(text);
    for (output::Pieces& line : byLine) {
        // A line whose katakana are all in a speaker label in round brackets that opens it is no
        // speech in katakana: the label names who speaks (（アマリヤ）ん ん…).
        size_t label = 0;
        if (!line.empty() && line[0].span == output::SpanText) {
            std::string head;
            for (const output::Piece& p : line) {
                if (p.span != output::SpanText && p.span != output::SpanWord) break;
                head += p.text;
            }
            label = std::min(names::internal::CaptionLabelEnd(head), line[0].text.size());
        }
        int kata = 0, japanese = ctx.labelKana, hira = ctx.labelKana;
        for (const output::Piece& p : line) {
            const std::string_view t = TextOf(p);
            kata += CountRunes(t, IsKatakanaRune);
            japanese += CountRunes(t, IsJapaneseRune);
            hira += CountRunes(t, IsHiraganaRune);
        }
        if (label > 0 && kata == CountRunes(std::string_view(line[0].text).substr(0, label), IsKatakanaRune)) continue;
        // Not speech whatever the runs read as, unless kanji words take their particles and
        // okurigana in katakana (発信源ハ、物置ノ、内部).
        if (2 * kata < japanese && hira > 0) continue;
        std::vector<std::vector<KataRun>> runs(line.size());
        std::vector<const KataRun*> all;
        for (size_t k = 0; k < line.size(); k++) {
            runs[k] = KataRuns(TextOf(line[k]), ctx, snap);
            for (const KataRun& r : runs[k]) all.push_back(&r);
        }
        // Two or more runs that read as words, all of which the document's prose writes,
        // are the document's katakana words, a list of names (サーラ、ミナ、サーライチ).
        int words = 0;
        bool prose = true;
        for (const KataRun* r : all) {
            if (r->pieces.empty()) continue;
            words++;
            prose = prose && r->prose;
        }
        if (words >= 2 && prose) continue;
        // A line whose runs that read as words are all names of the document or persons or places
        // of the name layer, spelling no native word whole, is those names called (「――コレット！！」,
        // トウヤ、…トウヤ。); so is one whose only such run conjugates a stem wrongly (アレッタ……).
        if (words >= 1) {
            bool names = true;
            const KataRun* only = nullptr;
            for (const KataRun* r : all) {
                if (r->pieces.empty()) continue;
                only = r;
                const std::string key = Utf8(r->kana);
                bool name = ctx.named != nullptr && ctx.named->contains(key);
                for (const dict::Record& rec : snap.NameRecords(key)) name = name || (rec.codes != nullptr && rec.codes->sem.HasPrefix("QP"));
                names = names && name && KeyTags(ToHiragana(key), ctx, snap).empty();
            }
            if (names) continue;
            if (words == 1 && StemMisconjugated(*only, snap)) continue;
        }
        bool okurigana = false, local = false;
        bool bare = true;
        for (const output::Piece& p : line) {
            for (std::string_view t = TextOf(p); !t.empty() && bare;) {
                const text::Rune r = text::DecodeRune(t);
                bare = !RuneIn(r.cp, U"…‥、，。．！？!?,.");
                t.remove_prefix(std::max<size_t>(1, r.size));
            }
        }
        if (IsKataSpeech(japanese, all, bare, ctx, snap)) {
        } else if (kata == japanese && IsPlainKataSpeech(line, all, snap)) {
        } else if (hira == 0 && IsOkuriganaSpeech(line, runs, ctx, snap)) {
            okurigana = true;
        } else {
            local = true;
        }
        for (size_t k = 0; k < line.size(); k++) {
            std::string b;
            size_t at = 0;
            for (const KataRun& r : runs[k]) {
                std::string h;
                const std::string_view piece = TextOf(line[k]);
                const bool afterKanji = IsKanjiRune(LastRune(piece.substr(0, r.start)).cp);
                const bool honorific = (r.kana == U"オ" || r.kana == U"ゴ") && IsKanjiRune(text::DecodeRune(piece.substr(r.end)).cp);
                // The start of a run that reads as Japanese alone (SpeechStart), in a line that is no
                // speech or a run with no reading of its own, not joined to another by ・ or ＝.
                size_t alone = 0;
                if (local || r.pieces.empty()) {
                    const char32_t before = LastRune(piece.substr(0, r.start)).cp, after = text::DecodeRune(piece.substr(r.end)).cp;
                    if (!RuneIn(before, U"・＝") && !RuneIn(after, U"・＝")) alone = SpeechStart(r, after, ctx, snap);
                    if (local && alone == 0) continue;
                }
                if (alone > 0) {
                    h = ToHiragana(Utf8(r.kana));
                } else if (!r.pieces.empty()) {
                    h = RunHiragana(r);
                } else if ((okurigana && KeyTags(Utf8(r.kana), ctx, snap).empty()) ||
                           (afterKanji && Okurigana(r, ctx, snap)) || honorific) {
                    h = ToHiragana(Utf8(r.kana));
                } else {
                    continue;
                }
                b.append(line[k].text, at, r.start - at);
                b += h;
                at = r.end;
            }
            if (at > 0) {
                b.append(line[k].text, at);
                line[k].text = std::move(b);
            }
        }
    }
    return JoinLines(byLine);
}

output::Pieces KataWordsToHiragana(const output::Pieces& text, const LineContext& ctx, const dict::Snapshot& snap) {
    output::Pieces out = text;
    for (size_t k = 0; k < out.size(); k++) {
        if (out[k].span == output::SpanText) out[k].text = KataWordsIn(text[k].text, k > 0, k + 1 < text.size(), ctx, snap);
    }
    return out;
}

namespace {

constexpr std::u32string_view kParticleRunes = U"はがをにともへでや";

bool NicknameRune(char32_t r) { return IsHiraganaRune(r) || r == U'ー'; }

// Whether s is a person name of the name layer that no dictionary reads as a person noun
// (はとこ 육촌).
bool NameNotKin(std::string_view s, const dict::Snapshot& snap) {
    if (!LayerPerson(s, snap)) return false;
    for (const dict::Candidate& c : snap.RetrieveRecords(s, dict::LookupMode::General)) {
        if (c.codes == nullptr) continue;
        const std::string_view sem = c.codes->sem.Text();
        if (!sem.starts_with("QPN") && sem.find("VHn") != std::string_view::npos) return false;
    }
    return true;
}

// Whether the verb at the start of s conjugates there (話そう, 遊ぶ).
bool VerbAt(std::string_view s, const dict::Snapshot& snap) {
    dict::LookupContext lookup;
    lookup.plain = &snap.Plain();
    for (const dict::Candidate& c : snap.GetWordInfo(s, dict::LookupMode::General, lookup).list) {
        if (c.user != nullptr || c.codes == nullptr || c.codes->partText.size() != 4 || c.codes->partText[0] != 'M' ||
            c.source.size() > s.size()) {
            continue;
        }
        const std::string_view tail = s.substr(c.source.size());
        for (int branch = 0; branch < word::kConjugationBranches; branch++) {
            const std::string_view conj = word::Conjugation(c.codes->partText[3] - '0', branch);
            if (!conj.empty() && conj.find_first_of("(X") == std::string_view::npos && tail.starts_with(conj)) return true;
        }
    }
    return false;
}

// Whether the kana run name is a verb in its dictionary or imperative form, which ends a
// clause (しろ, 見ろ).
bool ClauseVerb(std::string_view name, const dict::Snapshot& snap) {
    for (int group = 1; group <= 3; group++) {
        for (const int branch : {0, 11, 12}) {
            if (word::PrefixForm(50 * group + branch) == name) return true;
        }
    }
    dict::LookupContext lookup;
    lookup.plain = &snap.Plain();
    for (const dict::Candidate& c : snap.GetWordInfo(name, dict::LookupMode::General, lookup).list) {
        if (c.user != nullptr || c.codes == nullptr || c.codes->partText.size() != 4 || c.codes->partText[0] != 'M' ||
            c.source.size() > name.size()) {
            continue;
        }
        const std::string_view tail = name.substr(c.source.size());
        for (const int branch : {0, 11, 12}) {
            if (word::Conjugation(c.codes->partText[3] - '0', branch) == tail) return true;
        }
    }
    return false;
}

// Whether the ちゃんと that starts rest, after the kana run name, is the adverb: after a run
// that the name layer reads as no person (ここにちゃんと), that is an adverb or a word that
// modifies (いつかちゃんと, もっとちゃんと) or a verb ending a clause (しろちゃんと), or
// after a common word before a verb that conjugates (りんごちゃんと遊ぶ). After a name of
// no other word, a proper noun included, ちゃん and と are the honorific and the particle
// (りこちゃんと目が合う, りこちゃんと遊ぶ, ふたばちゃんと遊ぶ). After a listed name, they are
// always the honorific and the particle (ゆきちゃんと遊んだ, しろちゃんと遊ぶ).
bool ChantoAdverb(std::string_view name, std::string_view rest, const dict::Snapshot& snap, bool listed) {
    if (listed) return false;
    if (!LayerPerson(name, snap) || ClauseVerb(name, snap)) return true;
    bool word = false;
    for (const dict::Candidate& c : snap.RetrieveRecords(name, dict::LookupMode::General)) {
        if (c.codes == nullptr || c.codes->part.Empty() || c.codes->sem.Text().starts_with("QPN")) continue;
        if (c.codes->part.ProperNoun()) continue;
        const char tag = c.codes->part.Tag();
        if (tag == 'E' || tag == 'P') return true;
        word = true;
    }
    return word && VerbAt(rest.substr(std::string_view("ちゃんと").size()), snap);
}

// The start of the nickname that ends at end in text, or npos: two to four kana after a
// character other than kana or a kanji, after a one-kana particle that follows a kanji,
// katakana or a span, or after a word and a case particle inside a longer kana run.
//
// What one text's honorifics share, read once for the text: the kana run start found for the last
// honorific, and where the dictionary words of two kana or more that start in a run end. Reading
// them again for each honorific took the square of a long kana run, and the cube for its words.
struct NicknameScan {
    size_t end = std::string_view::npos;  // the last honorific's end and the start of its run
    size_t start = 0;
    size_t run = std::string_view::npos;  // the run whose words are read, from its start up to read
    size_t read = 0;
    std::vector<bool> ends;  // a word ends at run + i
};

size_t NicknameStart(std::string_view text, size_t end, bool spanBefore, const dict::Snapshot& snap, NicknameScan& scan) {
    size_t start = end;
    while (start > 0) {
        if (start == scan.end) {  // the walk goes on as it went from the last honorific
            start = scan.start;
            break;
        }
        const text::Rune r = LastRune(text.substr(0, start));
        if (!NicknameRune(r.cp) || r.size == 0 || r.size > start) break;
        start -= r.size;
    }
    scan.end = end;
    scan.start = start;
    // The morae of the kana: a small ゃ, ゅ, ょ or vowel joins the kana before it (にょにょん: three). Only two to four
    // are read, so the count stops at five: counting each place of a long run to its end took the square of the run.
    const auto runes = [&](size_t from) {
        int n = 0;
        for (std::string_view s = text.substr(from, end - from); !s.empty() && n < 5;) {
            const text::Rune r = text::DecodeRune(s);
            if (!RuneIn(r.cp, U"ゃゅょぁぃぅぇぉゎ")) n++;
            s.remove_prefix(r.size);
        }
        return n;
    };
    const char32_t before = start == 0 ? 0 : LastRune(text.substr(0, start)).cp;
    const bool boundary = start == 0 || (!IsKanjiRune(before) && !IsKatakanaRune(before));
    if (start == end) return std::string_view::npos;
    if (boundary && runes(start) >= 2 && runes(start) <= 4) return start;
    const text::Rune first = text::DecodeRune(text.substr(start));
    const size_t after = start + first.size;
    if ((!boundary || (start == 0 && spanBefore)) && RuneIn(first.cp, kParticleRunes) && runes(after) >= 2 && runes(after) <= 4) {
        return after;
    }
    // Inside a longer run, the two to four kana after は, が, を, も, に or と that follows a
    // word of two kana or more, when the name layer reads them as a person and no dictionary
    // as a person noun (それはまきくん, それははとこちゃん: no はとこ; not
    // やはりのんちゃん).
    auto wordBefore = [&](size_t p) {
        if (!snap.Healthy()) {
            for (size_t from = start; from < p; from += std::max<size_t>(1, text::DecodeRune(text.substr(from)).size)) {
                const std::string_view w = text.substr(from, p - from);
                if (CountRunes(w, [](char32_t) { return true; }) >= 2 && !snap.RetrieveRecords(w, dict::LookupMode::General).empty()) {
                    return true;
                }
            }
            return false;
        }
        // One walk of the keys from each start in the run, as the lookup of each word.
        if (scan.run != start) {
            scan.run = start;
            scan.read = start;
            scan.ends.clear();
        }
        for (; scan.read < p; scan.read += std::max<size_t>(1, text::DecodeRune(text.substr(scan.read)).size)) {
            const size_t from = scan.read;
            snap.Base().Prefixes(text.substr(from), [&](int k, size_t length) {
                if (length == 0 || text::DecodeRune(text.substr(from, length)).size >= length) return;  // two kana or more
                bool records = false;
                snap.Base().EachRecord(k, [&records](const dict::Record&) { return !(records = true); });
                if (!records) return;
                const size_t at = from + length - start;
                if (scan.ends.size() <= at) scan.ends.resize(at + 1);
                scan.ends[at] = true;
            });
        }
        return p - start < scan.ends.size() && scan.ends[p - start];
    };
    // Only a p with two to four morae after it starts a name: the walk starts at the fifth mora from the end.
    size_t tail = end;
    for (int n = 0; tail > after && n < 5;) {
        const text::Rune r = LastRune(text.substr(0, tail));
        if (!RuneIn(r.cp, U"ゃゅょぁぃぅぇぉゎ")) n++;
        tail -= r.size;
    }
    for (size_t p = std::max(after, tail); p < end;) {
        const text::Rune r = text::DecodeRune(text.substr(p));
        const size_t next = p + std::max<size_t>(1, r.size);
        if (RuneIn(r.cp, U"はがをもにと") && runes(next) >= 2 && runes(next) <= 4 && wordBefore(p) &&
            NameNotKin(text.substr(next, end - next), snap)) {
            return next;
        }
        p = next;
    }
    return std::string_view::npos;
}

// Whether the kana of lead read as words, longest first: dictionary words of two kana or more
// and one-kana particles (もしもし, した, には).
bool ReadsAsWords(std::string_view lead, const dict::Snapshot& snap) {
    while (!lead.empty()) {
        size_t take = 0;
        if (snap.Healthy()) {
            // One walk of the keys that start lead, shortest first, as the lookup of each length.
            snap.Base().Prefixes(lead, [&](int k, size_t length) {
                if (CountRunes(lead.substr(0, length), [](char32_t) { return true; }) < 2) return;
                bool records = false;
                snap.Base().EachRecord(k, [&records](const dict::Record&) { return !(records = true); });
                if (records) take = length;
            });
        }
        for (size_t e = lead.size(); e > 0 && take == 0 && !snap.Healthy();) {
            const std::string_view w = lead.substr(0, e);
            if (CountRunes(w, [](char32_t) { return true; }) < 2) break;
            if (!snap.RetrieveRecords(w, dict::LookupMode::General).empty()) take = e;
            e -= std::max<size_t>(1, LastRune(w).size);
        }
        if (take == 0) {
            const text::Rune r = text::DecodeRune(lead);
            if (!RuneIn(r.cp, kParticleRunes)) return false;
            take = std::max<size_t>(1, r.size);
        }
        lead.remove_prefix(std::min(take, lead.size()));
    }
    return true;
}

// Whether w is a word that modifies the noun after it (あの, その).
bool Determiner(std::string_view w, const dict::Snapshot& snap) {
    for (const dict::Candidate& c : snap.RetrieveRecords(w, dict::LookupMode::General)) {
        if (c.codes != nullptr && c.codes->part.ClassDigit() == '0') return true;
    }
    return false;
}

// Whether s ends in a verb in its dictionary or past form, which may modify a name after it
// (謝る, かばった, している).
bool EndsInVerb(std::string_view s, const dict::Snapshot& snap) {
    for (size_t from = 0; from < s.size(); from += std::max<size_t>(1, text::DecodeRune(s.substr(from)).size)) {
        const std::string_view w = s.substr(from);
        for (int group = 1; group <= 3; group++) {
            if (word::PrefixForm(50 * group) == w || word::PrefixForm(50 * group + 6) == w) return true;
        }
        dict::LookupContext lookup;
        lookup.plain = &snap.Plain();
        for (const dict::Candidate& c : snap.GetWordInfo(w, dict::LookupMode::General, lookup).list) {
            if (c.user != nullptr || c.codes == nullptr || c.codes->partText.size() != 4 || c.codes->partText[0] != 'M' ||
                c.source.size() > w.size()) {
                continue;
            }
            const std::string_view tail = w.substr(c.source.size());
            const int kind = c.codes->partText[3] - '0';
            if (!tail.empty() && (word::Conjugation(kind, 0) == tail || word::Conjugation(kind, 6) == tail)) return true;
        }
    }
    return false;
}

// Whether a dictionary row or plain entry has the key s as written: a long mark is no vowel
// there (こーくん is no こうくん 교훈).
bool LiteralWord(std::string_view s, const LineContext& ctx, const dict::Snapshot& snap) {
    for (const dict::Candidate& c : snap.RetrieveRecords(s, dict::LookupMode::General)) {
        if (c.codes != nullptr && !c.codes->part.Empty() && (c.source == s || s.find("ー") == std::string_view::npos)) return true;
    }
    bool entry = false;
    ForUserEntries(s, ctx, [&](const dict::UserEntry& e) { entry = entry || !e.end; });
    return entry;
}

// Whether text[start, end), kana, ends a full name with a row of its own that a kanji before the
// kana begins (花柳はるみさん 하나야기 하루미 씨, no は and るみ; spec LEX-8488).
bool EndsFullName(std::string_view text, size_t start, size_t end, const dict::Snapshot& snap) {
    constexpr size_t kLongestName = 12;  // runes before start
    size_t from = start;
    for (size_t n = 0; n < kLongestName && from > 0; n++) {
        const text::Rune r = LastRune(text.substr(0, from));
        if (r.size == 0 || r.size > from || !text::IsLetter(r.cp)) return false;
        from -= r.size;
        if (IsKanjiRune(r.cp) && !snap.FullName(text.substr(from, end - from)).first.empty()) return true;
    }
    return false;
}

void NicknamesIn(std::string_view text, bool spanBefore, const LineContext& ctx, const dict::Snapshot& snap, output::Pieces& out) {
    size_t at = 0;
    NicknameScan scan;
    for (size_t i = 0; i < text.size();) {
        std::string_view honorific;
        for (const std::string_view h : dict::ClassMembers(HDTRANS_CLASS("honorific.nickname"))) {
            if (text.substr(i).starts_with(h)) honorific = h;
        }
        if (honorific.empty()) {
            i += std::max<size_t>(1, text::DecodeRune(text.substr(i)).size);
            continue;
        }
        const size_t end = i;
        i += honorific.size();
        size_t start = NicknameStart(text, end, spanBefore && at == 0, snap, scan);
        // The longest listed kana name before the honorific is the name, written as listed, where
        // a name starts: at the start of the kana run, where NicknameStart starts one, after kana
        // that read as words (もしもしみみちゃん, にはみみちゃん) or after a verb that modifies it
        // (謝るみみちゃん); not ゆき in みゆきちゃん. Where NicknameStart reads the whole run as
        // one nickname, only after a word that modifies a noun (あのゆきちゃん, not ともゆきくん).
        std::string_view listed;
        if (ctx.listed != nullptr) {
            size_t run = end;
            while (run > at) {
                const text::Rune r = LastRune(text.substr(0, run));
                if (!NicknameRune(r.cp) || r.size == 0 || r.size > run) break;
                run -= r.size;
            }
            const bool whole = start == run;
            for (size_t from = run; from < end; from += std::max<size_t>(1, text::DecodeRune(text.substr(from)).size)) {
                const auto l = ctx.listed->find(text.substr(from, end - from));
                if (l == ctx.listed->end()) continue;
                size_t verbFrom = run;  // the kanji before the run start the verb
                for (text::Rune r{}; verbFrom > 0 && (r = LastRune(text.substr(0, verbFrom))).size > 0 && r.size <= verbFrom &&
                                     IsKanjiRune(r.cp);) {
                    verbFrom -= r.size;
                }
                const std::string_view lead = text.substr(run, from - run);
                if (whole ? from == run || Determiner(lead, snap)
                          : from == run || from == start || ReadsAsWords(lead, snap) ||
                                EndsInVerb(text.substr(verbFrom, from - verbFrom), snap)) {
                    start = from;
                    listed = l->second;
                }
                break;
            }
        }
        if (start == std::string_view::npos || start < at || EndsFullName(text, start, end, snap)) continue;
        const std::string_view name = text.substr(start, end - start);
        const std::string_view rest = text.substr(i);
        if (name.starts_with("お") || name.starts_with("ご") || name.starts_with("ー")) continue;
        // No name starts with a small っ: the kana before it goes on into the run (上|がっていくんだ).
        if (name.starts_with("っ")) continue;
        const bool kin = dict::InClass(HDTRANS_CLASS("kana.kin-before-chan"), name);
        if (kin || (honorific == "ちゃん" && rest.starts_with("と") &&
                    ChantoAdverb(name, text.substr(end), snap, !listed.empty()))) {
            continue;
        }
        // An animal called with the honorific is the animal (ねこちゃん 고양이).
        bool animal = false;
        for (const dict::Candidate& c : snap.RetrieveRecords(name, dict::LookupMode::General)) {
            animal = animal || (c.codes != nullptr && c.codes->sem.Text().find("QAA") != std::string_view::npos);
        }
        if (animal) continue;
        // A verb before んだ, んで or んな (叩くんじゃねえ, しとくんで, 狙ってくんな), not a name
        // in っ (あっくん).
        if (honorific == "くん") {
            const bool predicate = rest.starts_with("じゃ") || rest.starts_with("だ") || rest.starts_with("で") ||
                                   rest.starts_with("な") || rest.starts_with("の");
            const char32_t last = LastRune(name).cp;
            bool verb = predicate && RuneIn(last, U"てでとっ");
            // The stem, of two kana or more, of a verb whose dictionary form ends in the く
            // of くん at the end of the name (まだあるくんだ 歩く), not a stem of another verb
            // (あおくんの: あおる, あおぐ).
            for (size_t from = 0; predicate && !verb && from < name.size();
                 from += std::max<size_t>(1, text::DecodeRune(name.substr(from)).size)) {
                const std::string_view stem = name.substr(from);
                if (CountRunes(stem, [](char32_t) { return true; }) < 2) break;
                for (const dict::Candidate& c : snap.RetrieveRecords(stem, dict::LookupMode::General)) {
                    if (c.codes == nullptr || c.codes->partText.size() != 4 || c.codes->partText[0] != 'M') continue;
                    if (word::Conjugation(c.codes->partText[3] - '0', 0) == "く") verb = true;
                }
            }
            if (verb) continue;
        }
        // A dictionary word ending in the honorific, with up to four characters after it
        // (どんちゃん騒ぎ, 群がるおばちゃん).
        bool word = false;
        for (size_t from = 0; from < name.size() && !word; from += std::max<size_t>(1, text::DecodeRune(name.substr(from)).size)) {
            for (size_t n = 0, e = 0; n <= 4 && !word; n++) {
                const std::string key = std::string(name.substr(from)) + std::string(honorific) + std::string(rest.substr(0, e));
                word = LiteralWord(key, ctx, snap);
                if (e >= rest.size()) break;
                e += std::max<size_t>(1, text::DecodeRune(rest.substr(e)).size);
            }
        }
        if (word) continue;
        // さん follows words as often as names (べっぴんさん, せっかちさん, あちらさん, 許さーん): the
        // kana before it are a name only where no dictionary has them as a word, and さん starts no
        // word with the kana after it (あおなみさんぽ 散歩).
        if (honorific == "さん") {
            std::string_view head = name;
            if (head.ends_with("っ")) head.remove_suffix(std::string_view("っ").size());  // もっさん
            bool common = !KeyTags(head, ctx, snap).empty();
            for (size_t e = 0, n = 0; !common && n < 3 && e < rest.size() && IsHiraganaRune(text::DecodeRune(rest.substr(e)).cp); n++) {
                e += std::max<size_t>(1, text::DecodeRune(rest.substr(e)).size);
                common = LiteralWord(std::string(honorific) + std::string(rest.substr(0, e)), ctx, snap);
            }
            if (common) continue;
        }
        // Long vowels are dropped as a Korean name drops them (ゆうくん 유군, みーちゃん 미짱), and the
        // っ of っさん (もっさん, つかっさん) is the honorific's.
        std::string kana(name);
        if (honorific == "さん" && kana.ends_with("っ")) kana.resize(kana.size() - std::string_view("っ").size());
        for (size_t p; (p = kana.find("ー")) != std::string::npos;) kana.erase(p, std::string_view("ー").size());
        const std::string hangul = listed.empty() ? text::FromKana(kana, text::Preset::FanShort) : std::string(listed);
        if (hangul.empty()) continue;
        if (start > at) output::Add(out, text.substr(at, start - at));
        out.push_back({hangul, output::SpanWord});
        at = end;
    }
    if (at < text.size()) output::Add(out, text.substr(at));
}

// Whether the name layer reads s as a person and no dictionary reads it as a word other than a
// name (ひより, あゆ 아유; not ある, あか).
bool PersonNotWord(std::string_view s, const LineContext& ctx, const dict::Snapshot& snap) {
    if (!snap.NamePerson(s)) return false;
    for (const dict::Candidate& c : snap.RetrieveRecords(s, dict::LookupMode::General)) {
        if (c.codes != nullptr && c.source == s && c.codes->sem.Text().starts_with("QPN")) return true;
    }
    return KeyTags(s, ctx, snap).empty();
}

// The particles that may follow a nickname of NicknameSuffixesIn in its run of hiragana.
constexpr std::string_view kNicknameParticles[] = {"とも", "には", "にも", "って", "とか", "は", "が", "を", "に", "と",
                                                    "も", "の", "や", "で", "へ", "か", "ね", "よ"};

// A name of the name layer and a nickname ending of name.nickname-suffix in one run of hiragana,
// or after the katakana of the name, written as one name (ひよりんと 히요린, かのちんとも 카노친,
// トモすけ 토모스케; spec LEX-4821): the run starts after the start, a mark or a space, and ends at
// its end or before a particle; no dictionary has the nickname, and the name is no other word.
void NicknameSuffixesIn(std::string_view text, const LineContext& ctx, const dict::Snapshot& snap, output::Pieces& out) {
    size_t at = 0;
    for (size_t i = 0; i < text.size();) {
        const text::Rune r = text::DecodeRune(text.substr(i));
        const size_t step = std::max<size_t>(1, r.size);
        if (!IsHiraganaRune(r.cp) || (i > 0 && IsHiraganaRune(LastRune(text.substr(0, i)).cp))) {
            i += step;
            continue;
        }
        size_t end = i;
        while (end < text.size() && IsHiraganaRune(text::DecodeRune(text.substr(end)).cp)) {
            end += std::max<size_t>(1, text::DecodeRune(text.substr(end)).size);
        }
        size_t from = i;
        while (from > at && IsKatakanaRune(LastRune(text.substr(0, from)).cp)) from -= LastRune(text.substr(0, from)).size;
        const bool afterKanji = from > 0 && IsKanjiRune(LastRune(text.substr(0, from)).cp);
        const std::string_view head = text.substr(from, i - from);
        const std::string_view run = text.substr(i, end - i);
        std::string hangul;
        size_t nameEnd = 0;
        for (size_t cut = 0; cut <= std::size(kNicknameParticles) && hangul.empty(); cut++) {
            std::string_view name = run;
            if (cut > 0) {
                const std::string_view p = kNicknameParticles[cut - 1];
                if (!run.ends_with(p) || run.size() == p.size()) continue;
                name.remove_suffix(p.size());
            }
            for (const std::string_view suffix : dict::ClassMembers(HDTRANS_CLASS("name.nickname-suffix"))) {
                if (!name.ends_with(suffix)) continue;
                const std::string_view base = name.substr(0, name.size() - suffix.size());
                // A ん that is 何, the explanatory ん or a contracted る (なんか, ワカんの, わかんの) makes
                // no nickname.
                if (suffix == "ん" && (!head.empty() || base.ends_with("な") || (cut > 0 && kNicknameParticles[cut - 1] == "か") ||
                                       KeyTags(std::string(base) + "る", ctx, snap).find('M') != std::string::npos)) {
                    continue;
                }
                if (head.empty()) {
                    // The name starts the run, after no kanji, or follows kana that read as words
                    // (それがちはやん, ならひよりんに), the longest name first. A verb, an adjective or a
                    // past before ん or やん is Kansai speech (あるやん, ええやん, 言うたやん).
                    const size_t baseEnd = i + base.size();
                    size_t start = std::string_view::npos;
                    for (size_t s = i; s < baseEnd && start == std::string_view::npos;
                         s += std::max<size_t>(1, text::DecodeRune(text.substr(s)).size)) {
                        const std::string_view named = text.substr(s, baseEnd - s);
                        if (text::DecodeRune(named).size >= named.size()) break;  // fewer than two runes
                        // the person test first: a walk of the kana before every start of a long run is quadratic
                        if (!PersonNotWord(named, ctx, snap)) continue;
                        if (s == i ? afterKanji : (afterKanji || !ReadsAsWords(text.substr(i, s - i), snap))) continue;
                        start = s;
                    }
                    if (start == std::string_view::npos) continue;
                    // The run up to the end of the nickname reads as no words, and no word of three kana or
                    // more of the lead runs into the name (もちろん, なんかごめん; not それがちはやん).
                    bool crossed = ReadsAsWords(text.substr(i, name.size()), snap);
                    // leadRunes: the runes from p to the start of the name.
                    size_t leadRunes = static_cast<size_t>(CountRunes(text.substr(i, start - i), [](char32_t) { return true; }));
                    for (size_t p = i; p < start && !crossed; p += std::max<size_t>(1, text::DecodeRune(text.substr(p)).size), leadRunes--) {
                        size_t runes = leadRunes;
                        for (size_t e = start; e < i + name.size() && !crossed;) {
                            e += std::max<size_t>(1, text::DecodeRune(text.substr(e)).size);
                            runes++;
                            const std::string_view w = text.substr(p, e - p);
                            crossed = runes >= 3 && !KeyTags(w, ctx, snap).empty();
                        }
                    }
                    if (crossed) continue;
                    const std::string_view whole = text.substr(start, i + name.size() - start);
                    bool kansai = false;
                    for (const std::string_view t : {std::string_view("やん"), std::string_view("ん")}) {
                        if (!whole.ends_with(t) || kansai) continue;
                        const std::string_view lead = text.substr(i, i + name.size() - t.size() - i);
                        kansai = lead.ends_with("い") || lead.ends_with("た") || lead.ends_with("だ") || EndsInVerb(lead, snap);
                    }
                    if (kansai || !KeyTags(whole, ctx, snap).empty()) continue;
                    hangul = text::FromKana(whole, text::Preset::FanShort);
                    from = start;
                } else {
                    if (!base.empty() || afterKanji || CountRunes(head, [](char32_t) { return true; }) < 2 || !snap.NamePerson(head)) {
                        continue;
                    }
                    // The name as its person row writes it, as the name standing alone reads (トウヤっち 토야치 beside
                    // トウヤ 토야).
                    std::string kr;
                    const std::string fan = snap.NameReading(head);
                    for (const dict::Record& rec : snap.NameRecords(head)) {
                        if (kr.empty() && !fan.empty() && rec.codes != nullptr && rec.codes->sem.HasPrefix("QPN") && text::SameSound(rec.target, fan)) {
                            kr = std::string(rec.target);
                        }
                    }
                    if (kr.empty()) kr = text::FromKana(head, text::Preset::FanShort);
                    if (kr.empty()) continue;
                    hangul = kr + text::FromKana(suffix, text::Preset::FanShort);
                }
                if (!hangul.empty()) {
                    nameEnd = i + name.size();
                    break;
                }
            }
        }
        if (!hangul.empty()) {
            if (from > at) output::Add(out, text.substr(at, from - at));
            out.push_back({hangul, output::SpanWord});
            at = nameEnd;
        }
        i = end;
    }
    if (at < text.size()) output::Add(out, text.substr(at));
}

// A one-kanji name of name.kanji-honorific before さん, くん, ちゃん or 様 and then a mark, the end or
// a particle, written as the name (成さん？ 나루 씨, not 成さん 이루지 않아, the negative of 成す; spec
// LEX-4824): the kanji starts its run, after no kanji.
void KanjiNamesIn(std::string_view text, output::Pieces& out) {
    size_t at = 0;
    for (size_t i = 0; i < text.size();) {
        const text::Rune r = text::DecodeRune(text.substr(i));
        const size_t step = std::max<size_t>(1, r.size);
        if (!IsKanjiRune(r.cp) || (i > 0 && IsKanjiRune(LastRune(text.substr(0, i)).cp))) {
            i += step;
            continue;
        }
        std::string_view korean;
        for (const std::string_view pair : dict::ClassMembers(HDTRANS_CLASS("name.kanji-honorific"))) {
            const std::size_t eq = pair.find('=');
            if (eq != std::string_view::npos && text.substr(i, step) == pair.substr(0, eq)) korean = pair.substr(eq + 1);
        }
        std::string_view rest = text.substr(i + step);
        // A one-kanji nickname drawn out, as the kanji's name reading and the vowel (魅ぃちゃん 미이짱,
        // 梨ぃちゃん; spec LEX-4827): the head reading names give the kanji, then the small vowel or long
        // mark said in full.
        std::string drawnKorean;
        size_t drawn = 0;
        // Not a title drawn out before the honorific (姉ぇさん).
        std::string kanji;
        text::AppendRune(kanji, r.cp);
        if (korean.empty() && !dict::InClass(HDTRANS_CLASS("honorific.person-title"), kanji)) {
            std::string vowels;
            while (drawn < rest.size()) {
                const text::Rune v = text::DecodeRune(rest.substr(drawn));
                const std::u32string_view small = U"ぁぃぅぇぉ", full = U"あいうえお";
                const size_t k = small.find(v.cp);
                if (k != std::u32string_view::npos) {
                    text::AppendRune(vowels, full[k]);
                } else if (v.cp == U'ー' || v.cp == U'～' || v.cp == U'〜') {
                    vowels += "ー";
                } else {
                    break;
                }
                drawn += std::max<size_t>(1, v.size);
            }
            std::string_view head = names::internal::HeadReading(r.cp);
            if (head.empty()) head = names::internal::NameKana(r.cp, false);
            if (drawn > 0 && !head.empty()) {
                std::string kana(head);
                for (size_t p = 0; p < vowels.size();) {
                    const text::Rune v = text::DecodeRune(std::string_view(vowels).substr(p));
                    // A long mark draws out the vowel of the kana before it.
                    if (v.cp == U'ー') {
                        const char32_t last = LastRune(kana).cp;
                        const int row = VowelOf(last + 0x60);
                        if (row >= 0) text::AppendRune(kana, U"あいうえお"[row]);
                    } else {
                        text::AppendRune(kana, v.cp);
                    }
                    p += std::max<size_t>(1, v.size);
                }
                drawnKorean = text::FromKana(kana, text::Preset::Fan);
                korean = drawnKorean;
                rest = rest.substr(drawn);
            }
        }
        std::string_view honorific;
        for (const std::string_view h : {std::string_view("さん"), std::string_view("くん"), std::string_view("ちゃん"), std::string_view("様")}) {
            if (rest.starts_with(h)) honorific = h;
        }
        const std::string_view after = rest.substr(honorific.size());
        const char32_t next = text::DecodeRune(after).cp;
        const bool closed = after.empty() || !(IsHiraganaRune(next) || IsKanjiRune(next) || IsKatakanaRune(next)) ||
                            RuneIn(next, U"はがをにともへでやの");
        if (korean.empty() || honorific.empty() || !closed) {
            i += step;
            continue;
        }
        if (i > at) output::Add(out, text.substr(at, i - at));
        out.push_back({std::string(korean), output::SpanWord});
        at = i + step + (drawnKorean.empty() ? 0 : drawn);
        i = at;
    }
    if (at < text.size()) output::Add(out, text.substr(at));
}

}  // namespace

output::Pieces NicknamesToHangul(const output::Pieces& text, const LineContext& ctx, const dict::Snapshot& snap) {
    output::Pieces out;
    for (size_t k = 0; k < text.size(); k++) {
        if (text[k].span == output::SpanText) NicknamesIn(text[k].text, k > 0, ctx, snap, out);
        else out.push_back(text[k]);
    }
    output::Pieces named;
    for (const output::Piece& p : out) {
        if (p.span == output::SpanText) NicknameSuffixesIn(p.text, ctx, snap, named);
        else named.push_back(p);
    }
    output::Pieces kanji;
    for (const output::Piece& p : named) {
        if (p.span == output::SpanText) KanjiNamesIn(p.text, kanji);
        else kanji.push_back(p);
    }
    return kanji;
}

std::string KeyTags(std::string_view s, const LineContext& ctx, const dict::Snapshot& snap, bool endRows) {
    std::string tags;
    for (const dict::Candidate& c : snap.RetrieveRecords(s, dict::LookupMode::General)) {
        if (c.codes != nullptr && !c.codes->part.Empty()) tags += c.codes->part.Tag();
    }
    ForUserEntries(s, ctx, [&](const dict::UserEntry& e) {
        if (endRows || !e.end) tags += e.Part().Tag();
    });
    return tags;
}

std::size_t KeyReach(std::string_view s, const LineContext& ctx, const dict::Snapshot& snap) {
    if (!snap.Healthy()) return s.size();
    std::size_t reach = 0;
    snap.Base().Prefixes(s, [&reach](int, std::size_t length) { reach = length; });
    if (ctx.lookup.plain != nullptr) {
        for (const dict::LookupMode mode : kAllModes) {
            for (const dict::UserEntry* e : ctx.lookup.plain->Search(s, mode)) reach = std::max(reach, e->key.size());
        }
    }
    // A walk cut short by a bad read leaves the fallback to RetrieveRecords.
    return snap.Healthy() ? reach : s.size();
}

}  // namespace hdTrans::pipeline::internal
