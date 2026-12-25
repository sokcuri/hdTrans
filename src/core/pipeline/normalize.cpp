// The rewrites of Normalize, in order:
//   0. canonical kana letter pairs composed, then private-use characters escaped (EscapePrivateUse);
//   1. on a document line, the kin terms for the speaker's sex (WriteKinTerms), then
//      ruby markup removed (StripRuby);
//   2. character forms: half-width katakana, CP932 mapping differences, kanji forms
//      (NormalizeForms);
//   3. runs of っ inside a word as one (CollapseTsuRuns);
//   4. small katakana vowels that draw out a hiragana in hiragana (SmallVowelsInHiragana), then an apology
//      or greeting cut before なさい joined (JoinNasai);
//   5. words said with an emphatic っ or ん written plain (RewriteEmphaticSpellings);
//   6. a polite ending cut off or inside joined (JoinMasu);
//   7. slurred spellings (RewriteSlurred), the forms of regional and old speech (DialectForms), then
//      spoken and old-fashioned spellings (SpokenForms);
//   8. あれ, え and じゃあ at the start of a sentence (RewriteInterjections);
//   9. casual contractions (RewriteCasual);
//  10. the military time in digits (RewriteMilitaryTime);
//  11. a word cut from the copula by a pause joined (JoinPausedCopula);
//  12. a doubled を after a word written once (CollapseDoubledWo).
// Each step reads the output of the step before.
#include "core/pipeline/normalize.h"

#include <algorithm>
#include <vector>

#include "core/dict/classes.h"
#include "core/output/pieces.h"
#include "core/pipeline/pattern.h"
#include "core/pipeline/restore.h"
#include "core/pipeline/runes.h"
#include "core/text/utf8.h"
#include "core/tokenizer/canonical.h"

namespace hdTrans::pipeline {

using namespace internal;

namespace {

constexpr std::u32string_view kDakutenBases =
    U"かきくけこさしすせそたちつてとはひふへほカキクケコサシスセソタチツテトハヒフヘホ";
constexpr std::u32string_view kHandakutenBases = U"はひふへほハヒフヘホ";

char32_t ComposeKanaPair(char32_t base, char32_t mark) {
    if (mark == U'\u3099') {
        if (In(base, kDakutenBases)) return base + 1;
        if (base == U'う') return U'ゔ';
        if (base == U'ウ') return U'ヴ';
        if (base >= U'ワ' && base <= U'ヲ') return U'ヷ' + (base - U'ワ');
    } else if (mark == U'\u309A' && In(base, kHandakutenBases)) {
        return base + 2;
    }
    return 0;
}

}  // namespace

namespace internal {

std::string ComposeKanaPairs(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    for (size_t at = 0; at < in.size();) {
        const text::Rune r = At(in, at);
        at += r.size;
        if (r.cp == text::kReplacement && r.size == 1) {
            out.push_back(in[at - 1]);
            continue;
        }
        char32_t c = r.cp;
        const text::Rune mark = At(in, at);
        if (const char32_t composed = ComposeKanaPair(c, mark.cp)) {
            c = composed;
            at += mark.size;
        }
        text::AppendRune(out, c);
    }
    return out;
}

}  // namespace internal

std::string Normalize(std::string_view line, const LineContext& ctx, const RunLookup& runs) {
    std::string canonical;
    if (line.find("\u3099") != std::string_view::npos || line.find("\u309A") != std::string_view::npos) {
        canonical = ComposeKanaPairs(line);
        line = canonical;
    }
    std::string text = EscapePrivateUse(line);
    if (ctx.document) text = StripRuby(WriteKinTerms(text, ctx.female, runs.holds, runs.context));
    text = RewriteEmphaticSpellings(JoinNasai(SmallVowelsInHiragana(CollapseTsuRuns(NormalizeForms(text, runs), runs), runs)));
    text = JoinMasu(RewriteSlurred(text, runs));
    if (ctx.dialectForms) text = DialectForms(text, runs);
    text = RewriteCasual(RewriteInterjections(SpokenForms(text, ctx.exclamationNa, ctx.dialectForms, runs)), runs, ctx.dialectForms);
    return CollapseDoubledWo(JoinPausedCopula(RewriteMilitaryTime(text)));
}

namespace internal {

namespace {

// Whether the hiragana c ends in the vowel that the small katakana vowel draws out (ね ェ, だ ァ).
bool DrawnBy(char32_t c, char32_t vowel) {
    switch (vowel) {
        case U'ァ': return In(c, U"ぁあかがさざただなはばぱまゃやらゎわ");
        case U'ィ': return In(c, U"ぃいきぎしじちぢにひびぴみり");
        case U'ゥ': return In(c, U"ぅうくぐすずつづぬふぶぷむゅゆる");
        case U'ェ': return In(c, U"ぇえけげせぜてでねへべぺめれ");
        case U'ォ': return In(c, U"ぉおこごそぞとどのほぼぽもょよろを");
        default: return false;
    }
}

}  // namespace

std::string SmallVowelsInHiragana(std::string text, const RunLookup& runs) {
    char32_t before = 0, second = 0;  // the character before p and the one before that
    size_t start = 0;                 // where before starts
    for (size_t p = 0; p < text.size();) {
        const text::Rune r = text::DecodeRune(std::string_view(text).substr(p));
        if (r.size == 0) break;
        char32_t c = r.cp;
        if (In(c, U"ァィゥェォ") && DrawnBy(before, c)) {
            const text::Rune next = At(text, p + r.size);
            // After a long vowel that is written already the small one adds nothing inside a word of the dictionary
            // (じいィさん じいさん).
            if (In(before, U"あいうえお") && DrawnBy(second, c) && IsHiraganaRune(next.cp) && runs.holds != nullptr) {
                const std::string plain = std::string(text).erase(p, r.size);
                if (runs.holds(runs.context, plain, start, p + next.size)) {
                    text = plain;
                    continue;
                }
            }
            // One before ～ stays, which draws the word out itself (やかましいぜェ～), and so does a ァ before a
            // kanji, which parts the words (さァ行くぞ), and one after the な of a verb, which may forbid (泣くなァ;
            // なぁ would be the musing one).
            const bool forbids = before == U'な' && In(second, U"うくぐすつぬぶむる");
            if ((!IsKatakanaRune(next.cp) || In(next.cp, U"ーッァィゥェォ")) && next.cp != U'～' &&
                !(c == U'ァ' && IsKanjiRune(next.cp)) && !forbids) {
                c -= 0x60;
                text[p + 1] = '\x81';
                text[p + 2] = static_cast<char>(0x80 | (c & 0x3F));
            }
        }
        second = before;
        before = c;
        start = p;
        p += r.size;
    }
    return text;
}

namespace {

struct CharMap {
    char32_t from;
    char32_t to;
};

// Characters mapped to the form CP932 encodes for them.
constexpr CharMap kCp932Forms[] = {
    {U'〜', U'～'},
};

// The words of the squared katakana U+3300..U+3357 (㌔ キロ, ㍍ メートル).
constexpr std::string_view kSquareWords[] = {
    "アパート", "アルファ", "アンペア", "アール", "イニング", "インチ", "ウォン", "エスクード", "エーカー", "オンス", "オーム", "カイリ", "カラット", "カロリー",
    "ガロン", "ガンマ", "ギガ", "ギニー", "キュリー", "ギルダー", "キロ", "キログラム", "キロメートル", "キロワット", "グラム", "グラムトン", "クルゼイロ",
    "クローネ", "ケース", "コルナ", "コーポ", "サイクル", "サンチーム", "シリング", "センチ", "セント", "ダース", "デシ", "ドル", "トン", "ナノ", "ノット",
    "ハイツ", "パーセント", "パーツ", "バーレル", "ピアストル", "ピクル", "ピコ", "ビル", "ファラッド", "フィート", "ブッシェル", "フラン", "ヘクタール", "ペソ",
    "ペニヒ", "ヘルツ", "ペンス", "ページ", "ベータ", "ポイント", "ボルト", "ホン", "ポンド", "ホール", "ホーン", "マイクロ", "マイル", "マッハ", "マルク",
    "マンション", "ミクロン", "ミリ", "ミリバール", "メガ", "メガトン", "メートル", "ヤード", "ヤール", "ユアン", "リットル", "リラ", "ルピー", "ルーブル",
    "レム", "レントゲン", "ワット",
};

// Whether the 〇 at byte at of text is a digit. The run of 〇 it is in is a number when a kanji
// numeral, a digit or another run of 〇 is written next to it (二〇二六, 三〇, 百〇八) or across a
// colon (〇〇:〇〇), when it is the hour, minute or second of a time (〇時, 二時〇〇分, 十時〇分), when
// it counts a year, month or day of a date written with numerals (二〇二六年〇月), or when it is
// four 〇 standing alone, a time (現在時刻、〇〇〇〇、です). Elsewhere it is the circle mark ○
// (〇〇さん, 答えは〇, 〇〇年〇月〇日).
bool CircleIsDigit(std::string_view text, size_t at) {
    constexpr std::u32string_view kNumerals = U"一二三四五六七八九十百千万億0123456789０１２３４５６７８９";
    const auto before = [&](size_t p) { return p > 0 ? LastRune(text.substr(0, p)) : text::Rune{0, 0}; };
    const auto after = [&](size_t p) { return p < text.size() ? At(text, p) : text::Rune{0, 0}; };
    size_t begin = at;
    while (before(begin).cp == U'〇') begin -= before(begin).size;
    size_t end = begin;
    int run = 0;
    for (; after(end).cp == U'〇'; run++) end += after(end).size;
    const char32_t prev = before(begin).cp;
    const char32_t next = after(end).cp;
    if (In(prev, kNumerals) || In(next, kNumerals) || In(next, U"時分秒")) return true;
    // Across a colon: a number or a run of 〇 on the other side.
    if (In(prev, U":：") && begin > before(begin).size) {
        const char32_t other = before(begin - before(begin).size).cp;
        if (other == U'〇' || In(other, kNumerals)) return true;
    }
    if (In(next, U":：")) {
        const char32_t other = after(end + after(end).size).cp;
        if (other == U'〇' || In(other, kNumerals)) return true;
    }
    // A unit of a date or time before the run, after a number (二時〇〇分, 二〇二六年〇月).
    if (In(next, U"年月日") || In(prev, U"時分年月")) {
        size_t p = begin;
        while (p > 0 && (In(before(p).cp, kNumerals) || In(before(p).cp, U"〇年月日時分"))) {
            if (In(before(p).cp, kNumerals)) return true;
            p -= before(p).size;
        }
    }
    const auto word = [](char32_t r) { return IsKanjiRune(r) || IsHiraganaRune(r) || IsKatakanaRune(r) || r == U'○'; };
    return run == 4 && !word(prev) && !word(next);
}

// The era names of the squared eras.
std::string_view SquareEra(char32_t c) {
    switch (c) {
        case U'㍻': return "平成";
        case U'㍼': return "昭和";
        case U'㍽': return "大正";
        case U'㍾': return "明治";
        case U'㋿': return "令和";
        default: return {};
    }
}

// Kanji forms outside JIS X 0208 (the JIS X 0213 forms of web text) with the form the
// dictionary holds.
constexpr CharMap kKanjiForms[] = {
    {U'頰', U'頬'}, {U'閒', U'間'}, {U'摑', U'掴'}, {U'𠮟', U'叱'}, {U'剝', U'剥'}, {U'繫', U'繋'}, {U'噓', U'嘘'},
    {U'搔', U'掻'}, {U'鷗', U'鴎'}, {U'屛', U'屏'}, {U'餠', U'餅'}, {U'塡', U'填'}, {U'醬', U'醤'},
    {U'蔣', U'蒋'}, {U'﨑', U'崎'}, {U'髙', U'高'}, {U'德', U'徳'}, {U'淸', U'清'}, {U'靑', U'青'},
    {U'瀨', U'瀬'}, {U'吞', U'呑'}, {U'揭', U'掲'}, {U'涉', U'渉'}, {U'焰', U'焔'}, {U'狀', U'状'},
    {U'卽', U'即'}, {U'蟬', U'蝉'},
    // the CJK compatibility ideographs of CP932 with their unified forms
    {U'\uF929', U'朗'}, {U'\uF9DC', U'隆'}, {U'\uFA10', U'塚'}, {U'\uFA12', U'晴'}, {U'\uFA15', U'凞'}, {U'\uFA16', U'猪'}, {U'\uFA17', U'益'},
    {U'\uFA18', U'礼'}, {U'\uFA19', U'神'}, {U'\uFA1A', U'祥'}, {U'\uFA1B', U'福'}, {U'\uFA1C', U'靖'}, {U'\uFA1D', U'精'}, {U'\uFA1E', U'羽'},
    {U'\uFA20', U'蘒'}, {U'\uFA22', U'諸'}, {U'\uFA25', U'逸'}, {U'\uFA26', U'都'}, {U'\uFA2A', U'飯'}, {U'\uFA2B', U'飼'}, {U'\uFA2C', U'館'},
    {U'\uFA2D', U'鶴'},
};

char32_t MapForm(char32_t c) {
    for (const CharMap& m : kCp932Forms) {
        if (m.from == c) return m.to;
    }
    for (const CharMap& m : kKanjiForms) {
        if (m.from == c) return m.to;
    }
    return c;
}

bool TsuRune(char32_t c) { return c == U'っ' || c == U'ッ'; }

bool LetterRune(char32_t c) { return IsHiraganaRune(c) || IsKatakanaRune(c) || IsKanjiRune(c); }

// (ごめん|ゴメン|おやすみ|おかえり|お帰り)[、，…‥・]+(なさい)
bool SplitNasai(std::string_view s, size_t pos, Match& m) {
    for (std::string_view w : {"ごめん", "ゴメン", "おやすみ", "おかえり", "お帰り"}) {
        size_t p = pos;
        if (!Lit(s, p, w)) continue;
        const bool ok = Repeat(s, p, InSet(U"、，…‥・"), 1, kUnbounded, [&](size_t q) {
            size_t r = q;
            if (!Lit(s, r, "なさい")) return false;
            m.group[1] = Span(s, pos, p);
            m.group[2] = Span(s, q, r);
            m.end = r;
            return true;
        });
        if (ok) return true;
    }
    return false;
}

// Whether marks is a run of pause marks a drawl span carries: …‥―─ and runs of two or
// more ・ (one ・ separates words).
bool DrawlMarks(std::string_view marks) {
    if (marks.empty()) return false;
    size_t dots = 0;
    for (size_t i = 0; i < marks.size();) {
        const text::Rune r = At(marks, i);
        if (!In(r.cp, U"…‥・―─")) return false;
        if (r.cp != U'・' && dots == 1) return false;
        dots = r.cp == U'・' ? dots + 1 : 0;
        i += r.size;
    }
    return dots != 1;
}

// The end of a polite ending that ends at r: with particles an optional かね よね わね わよ
// か ね よ わ, then ([^ぁ-ゖァ-ヺー～]|$). e is set after the particles, t after the
// character that follows.
bool EndingEnd(std::string_view s, size_t r, bool particles, size_t& e, size_t& t) {
    e = r;
    if (particles) {
        for (std::string_view w : {"かね", "よね", "わね", "わよ", "か", "ね", "よ", "わ"}) {
            if (Lit(s, e, w)) break;
        }
    }
    t = e;
    const bool tail = Take(s, t, [](char32_t c) {
        return !IsHiraganaClass(c) && !(c >= U'ァ' && c <= U'ヺ') && c != U'ー' && c != U'～';
    });
    return tail || e == s.size();
}

// ([いきぎしじちにひびみりえけげせぜてでねへべめれ])([、，…‥]+)(ます|ました|ません|ましょう)(P?)([^ぁ-ゖァ-ヺー～]|$)
// as groups 1, 4, 2, 5 and 3, with P the particles of EndingEnd after marks of DrawlMarks.
bool SplitMasu(std::string_view s, size_t pos, Match& m) {
    size_t p = pos;
    if (!OneOf(s, p, U"いきぎしじちにひびみりえけげせぜてでねへべめれ")) return false;
    return Repeat(s, p, InSet(U"、，…‥"), 1, kUnbounded, [&](size_t q) {
        for (std::string_view w : {"ます", "ました", "ません", "ましょう"}) {
            size_t r = q, e = 0, t = 0;
            if (!Lit(s, r, w) || !EndingEnd(s, r, DrawlMarks(Span(s, p, q)), e, t)) continue;
            m.group[1] = Span(s, pos, p);
            m.group[2] = Span(s, q, r);
            m.group[3] = Span(s, e, t);
            m.group[4] = Span(s, p, q);
            m.group[5] = Span(s, r, e);
            m.end = t;
            return true;
        }
        return false;
    });
}

// A polite ending cut inside or spelled with っ or ス: a head, a run of marks, an
// optional っ and a tail, then ([^ぁ-ゖァ-ヺー～]|$). The heads and tails are
//   ([いきぎしじちにひびみりえけげせぜてでねへべめれ一-龥々]ま) (す|ス|した|せん|しょう)
//   (で) (す|ス|しょう)
// with marks [、，…‥・―─ー～]*; した, せん and しょう only after a mark other than ー ～
// and without っ, and す only after such a mark or っ (ー ～ alone are left as they are).
// After marks of DrawlMarks the particles of EndingEnd may follow the tail. Not for the
// word いま or 今ま (今ま…す、すぐ), nor before 、 or ， and a kanji or the tail's first kana,
// a restarted word (ここで…す、すみません). Group 1 is the head, group 2 the tail (ス as す),
// group 3 the character after, group 4 the marks, group 5 the particles.
bool SplitCutPolite(std::string_view s, size_t pos, Match& m) {
    size_t p = pos;
    bool masu = false;
    if (OneOf(s, p, U"いきぎしじちにひびみりえけげせぜてでねへべめれ") || Take(s, p, IsKanjiClass)) masu = Lit(s, p, "ま");
    if (masu && s.substr(pos).starts_with("今")) return false;
    if (masu && s.substr(pos).starts_with("い")) {
        const char32_t prev = LastRune(s.substr(0, pos)).cp;
        if (!IsHiraganaClass(prev) && !IsKanjiClass(prev) && !(prev >= U'ァ' && prev <= U'ヺ')) return false;
    }
    if (!masu) {
        p = pos;
        if (!Lit(s, p, "で")) return false;
    }
    const size_t cut = p;
    bool marked = false;
    while (true) {
        const text::Rune r = At(s, p);
        if (r.size == 0 || !In(r.cp, U"、，…‥・―─ー～")) break;
        if (r.cp != U'ー' && r.cp != U'～') marked = true;
        p += r.size;
    }
    const size_t marks = p;
    const bool tsu = OneOf(s, p, U"っッ");
    const bool particles = !tsu && DrawlMarks(Span(s, cut, marks));
    const std::initializer_list<std::string_view> masuTails = {"す", "ス", "した", "せん", "しょう"};
    const std::initializer_list<std::string_view> desuTails = {"す", "ス", "しょう"};
    for (std::string_view w : masu ? masuTails : desuTails) {
        size_t r = p, e = 0, t = 0;
        if (!Lit(s, r, w)) continue;
        const bool su = w == "す" || w == "ス";
        if (w == "す" ? !marked && !tsu : !su && (!marked || tsu)) continue;
        if (!EndingEnd(s, r, particles, e, t)) continue;
        if (const text::Rune comma = At(s, e); comma.size > 0 && (comma.cp == U'、' || comma.cp == U'，')) {
            const text::Rune next = At(s, t);
            const std::string_view first = su ? std::string_view("す") : w.substr(0, std::string_view("し").size());
            if (next.size > 0 && (IsKanjiClass(next.cp) || s.substr(t).starts_with(first))) continue;
        }
        m.group[1] = Span(s, pos, cut);
        m.group[2] = su ? std::string_view("す") : Span(s, p, r);
        m.group[3] = Span(s, e, t);
        m.group[4] = Span(s, cut, marks);
        m.group[5] = Span(s, r, e);
        m.end = t;
        return true;
    }
    return false;
}

// Whether the kana run is a predicate by itself: an adjective in い other than はい, a run
// ending in そう どう こう ありがとう おめでとう よろしく だめ, or one of those with の or ん,
// or なの なん (そうなの).
bool PredicateKana(std::string_view run) {
    for (std::string_view w : {"なの", "なん", "の", "ん"}) {
        if (run.ends_with(w) && run.size() > w.size()) return PredicateKana(run.substr(0, run.size() - w.size()));
    }
    if (run.ends_with("い")) return run != "はい";
    for (std::string_view w : {"そう", "どう", "こう", "ありがとう", "おめでとう", "よろしく", "だめ"}) {
        if (run.ends_with(w)) return true;
    }
    return false;
}

// Whether the text before ends in a word that can take a pause before the copula: a kanji,
// a katakana (or ー after one), or kana after such a word (嬉しい, 好き, 静か, 沈むん)
// that are no particle (は も に へ と で が を や ね よ から まで より って けど, の right
// after the kanji) nor a request form (ください, なさい); or kana alone that PredicateKana
// takes. Fillers and conjunctions (えっと, つまり, だから, うーん) are none of these.
bool PredicateBefore(std::string_view before) {
    const text::Rune last = LastRune(before);
    if (IsKanjiClass(last.cp) || (last.cp >= U'ァ' && last.cp <= U'ヺ')) return true;
    if (last.cp == U'ー') {
        const text::Rune prev = LastRune(before.substr(0, before.size() - last.size));
        return prev.cp >= U'ァ' && prev.cp <= U'ヺ';
    }
    if (!IsHiraganaClass(last.cp)) return false;
    size_t start = before.size();
    while (start > 0) {
        const text::Rune r = LastRune(before.substr(0, start));
        if (!IsHiraganaClass(r.cp) || r.size == 0 || r.size > start) break;
        start -= r.size;
    }
    const std::string_view run = before.substr(start);
    for (std::string_view w : {"は", "も", "に", "へ", "と", "で", "が", "を", "や", "ね", "よ", "から",
                               "まで", "より", "って", "けど", "ください", "なさい"}) {
        if (run.ends_with(w)) return false;
    }
    if (start > 0 && PredicateBefore(before.substr(0, start))) return run != "の";
    return PredicateKana(run);
}

// A word cut from the copula by a pause: ([ぁ-ゖァ-ヺー一-龥々])([…‥・―─]+)(です|でした|でしょう)
// (P?)([^ぁ-ゖァ-ヺー～]|$) as groups 1, 4, 2, 5 and 3, with P the particles of EndingEnd,
// when PredicateBefore holds for the text up to the marks.
bool SplitPausedCopula(std::string_view s, size_t pos, Match& m) {
    size_t p = pos;
    const auto wordChar = [](char32_t c) {
        return IsHiraganaClass(c) || (c >= U'ァ' && c <= U'ヺ') || c == U'ー' || IsKanjiClass(c);
    };
    if (!Take(s, p, wordChar)) return false;
    const size_t word = p;
    while (OneOf(s, p, U"…‥・―─")) continue;
    if (!DrawlMarks(Span(s, word, p))) return false;
    // The marks and the copula first: PredicateBefore scans back over the kana before them.
    for (std::string_view w : {"です", "でした", "でしょう"}) {
        size_t r = p, e = 0, t = 0;
        if (!Lit(s, r, w) || !EndingEnd(s, r, true, e, t)) continue;
        if (!PredicateBefore(s.substr(0, word))) return false;
        m.group[1] = Span(s, pos, word);
        m.group[2] = Span(s, p, r);
        m.group[3] = Span(s, e, t);
        m.group[4] = Span(s, word, p);
        m.group[5] = Span(s, r, e);
        m.end = t;
        return true;
    }
    return false;
}

// marks as a drawl span (mark, marks, mark) when DrawlMarks holds; nothing for other
// marks (、 ー).
std::string DrawlSpan(std::string_view marks, char32_t mark) {
    if (!DrawlMarks(marks)) return {};
    std::string out;
    text::AppendRune(out, mark);
    out += marks;
    text::AppendRune(out, mark);
    return out;
}

// The character before pos, past a stress mark (CollapseTsuRuns), U+0000 at the start of s.
char32_t Before(std::string_view s, size_t pos) {
    while (pos > 0) {
        size_t q = pos - 1;
        while (q > 0 && (static_cast<unsigned char>(s[q]) & 0xC0) == 0x80) q--;
        if (At(s, q).cp != output::kStressMark) return At(s, q).cp;
        pos = q;
    }
    return 0;
}

// (?<=^|[\n「『（。！？!?])([ 　―…‥]*) as group 2 (group 1 empty), then rest(end of group 2).
// The character before is not taken, so a sentence that starts right after a match
// starts its own (え？え？).
template <class Rest>
bool SentenceStart(std::string_view s, size_t pos, Match& m, Rest rest) {
    if (pos != 0 && !In(Before(s, pos), U"\n「『（。！？!?")) return false;
    size_t p = pos;
    return Repeat(s, p, InSet(U" 　―…‥"), 0, kUnbounded, [&](size_t q) {
        m.group[1] = Span(s, pos, pos);
        m.group[2] = Span(s, p, q);
        return rest(q);
    });
}

// start (あれ[～ーぇ]*|え)([、，！？…‥―─—]); not あれ when a run of …‥―─— ends before a
// particle (あれ――は何だ, the pronoun). あれ drawn out with ぇ is the interjection also before 。, a
// closing bracket or the end (あれぇ。) and after 、 (って、あれぇ？).
bool StartInterjection(std::string_view s, size_t pos, Match& m) {
    auto rest = [&](size_t q, bool drawnOnly) {
        for (std::string_view w : {"あれ", "え"}) {
            size_t r = q;
            if (!Lit(s, r, w)) continue;
            size_t t = r;
            bool drawn = false;
            if (w == "あれ") {
                for (size_t k = t; OneOf(s, t, U"～ーぇ"); k = t) drawn = drawn || s.substr(k).starts_with("ぇ");  // あれ～？, あれぇ？ (the ぇ is written ー)
            }
            if (drawnOnly && !drawn) continue;
            if (!OneOf(s, t, U"、，！？…‥―─—")) {
                if (!drawn || (t < s.size() && !In(At(s, t).cp, U"。」』）\n"))) continue;
            }
            size_t after = t;
            while (OneOf(s, after, U"…‥―─—")) continue;
            if (w == "あれ" && In(At(s, r).cp, U"…‥―─—") && OneOf(s, after, U"はがをもにのでと")) continue;
            m.group[3] = Span(s, q, r);
            m.group[4] = Span(s, r, t);
            m.end = t;
            return true;
        }
        return false;
    };
    if (pos != 0 && In(Before(s, pos), U"、，")) {
        m.group[1] = Span(s, pos, pos);
        m.group[2] = Span(s, pos, pos);
        return rest(pos, true);
    }
    return SentenceStart(s, pos, m, [&](size_t q) { return rest(q, false); });
}

// start え[ぇえー]+([…‥]*[？?])
bool StartEe(std::string_view s, size_t pos, Match& m) {
    return SentenceStart(s, pos, m, [&](size_t q) {
        size_t r = q;
        if (!Lit(s, r, "え")) return false;
        return Repeat(s, r, InSet(U"ぇえー"), 1, kUnbounded, [&](size_t t) {
            return Repeat(s, t, InSet(U"…‥"), 0, kUnbounded, [&](size_t u) {
                size_t v = u;
                if (!OneOf(s, v, U"？?")) return false;
                m.group[3] = Span(s, t, v);
                m.end = v;
                return true;
            });
        });
    });
}

// […‥―─—] え[ぇえー]* ([…‥]*[？?]): え after a pause inside an utterance that asks
// (へ……え？, ……て、…え？) as group 1 and the question as group 2; also え after a pause or
// a comma right before a pause, the hesitation (あっ、え…違う 어…), with an empty group 2.
bool PauseEe(std::string_view s, size_t pos, Match& m) {
    size_t p = pos;
    const auto rune = [&] { return p < s.size() ? s.substr(p, At(s, p).size) : std::string_view(); };
    bool comma = false;
    if (!OneOf(s, p, U"…‥―─—")) {
        if (!dict::InClass(HDTRANS_CLASS("mark.comma"), rune())) return false;
        p += At(s, p).size;
        comma = true;
    }
    const size_t at = p;
    if (!Lit(s, p, "え")) return false;
    if (dict::InClass(HDTRANS_CLASS("mark.pause"), rune())) {
        m.group[1] = Span(s, pos, at);
        m.group[2] = {};
        m.end = p;
        return true;
    }
    if (comma) return false;
    return Repeat(s, p, InSet(U"ぇえー"), 0, kUnbounded, [&](size_t t) {
        return Repeat(s, t, InSet(U"…‥"), 0, kUnbounded, [&](size_t u) {
            size_t v = u;
            if (!OneOf(s, v, U"？?")) return false;
            m.group[1] = Span(s, pos, at);
            m.group[2] = Span(s, t, v);
            m.end = v;
            return true;
        });
    });
}

// start じゃあ([^、，！？…ーねなぁっ。」』）\n])
bool StartJaa(std::string_view s, size_t pos, Match& m) {
    return SentenceStart(s, pos, m, [&](size_t q) {
        size_t r = q;
        if (!Lit(s, r, "じゃあ")) return false;
        size_t t = r;
        if (!NoneOf(s, t, U"、，！？…ーねなぁっ。」』）\n")) return false;
        m.group[3] = Span(s, r, t);
        m.end = t;
        return true;
    });
}

constexpr std::string_view kMilitaryWords[] = {"マル", "ヒト", "フタ", "ニー", "サン", "ヨン",   "ゴー",
                                               "ゴ",   "ロク", "ナナ", "ハチ", "キュー", "キュウ", "キュ"};
constexpr std::string_view kMilitaryKana[] = {"まる", "ひと", "ふた", "さん", "よん",
                                              "ごー", "ろく", "なな", "はち", "きゅう"};

// The digit words in the order the digits are read back, longest first.
struct MilitaryDigit {
    std::string_view word;
    char digit;
};
constexpr MilitaryDigit kMilitaryDigits[] = {
    {"キュウ", '9'}, {"キュ", '9'}, {"マル", '0'}, {"ヒト", '1'}, {"フタ", '2'}, {"ニ", '2'}, {"サン", '3'},
    {"ヨン", '4'},   {"ゴ", '5'},   {"ロク", '6'}, {"ナナ", '7'}, {"ハチ", '8'},
};

template <size_t N>
bool AnyWord(std::string_view s, size_t& pos, const std::string_view (&words)[N]) {
    for (std::string_view w : words) {
        if (Lit(s, pos, w)) return true;
    }
    return false;
}

// The separators a katakana military time may have between its words: ヒトマルーマルマル and
// ヒトハチ～マルマル draw a word out, マルサン…マルマル and マルサン・・マルマル pause.
constexpr std::u32string_view kMilitarySeparators = U"、・ ー～…‥";

// W(S?P*W){3} with W a katakana digit word, S one of kMilitarySeparators and P one of …‥・, or
// four hiragana digit words. A word never begins with a separator or ー, so the first word that
// fits is the only one that lets the rest match.
bool MilitaryTime(std::string_view s, size_t pos, Match& m) {
    size_t p = pos;
    if (AnyWord(s, p, kMilitaryWords)) {
        int n = 1;
        for (; n < 4; n++) {
            size_t q = p;
            OneOf(s, q, kMilitarySeparators);
            while (OneOf(s, q, U"…‥・")) {}  // マルサン……マルマル
            if (!AnyWord(s, q, kMilitaryWords)) break;
            p = q;
        }
        if (n == 4) {
            m.end = p;
            return true;
        }
    }
    p = pos;
    for (int n = 0; n < 4; n++) {
        if (!AnyWord(s, p, kMilitaryKana)) return false;
    }
    m.end = p;
    return true;
}

// A time cut off after two or three of its words, ヒト or フタ first, between pauses
// (ヒトサン…あっ, ヒトヨンマル わ): no katakana right before it, and a pause mark, a comma, a
// space, a cry or the end right after it.
bool ShortMilitaryTime(std::string_view s, size_t pos, Match& m) {
    if (pos > 0) {
        size_t b = pos;
        do { b--; } while (b > 0 && (static_cast<unsigned char>(s[b]) & 0xC0) == 0x80);
        const char32_t c = At(s, b).cp;
        if ((c >= U'ァ' && c <= U'ヶ') || c == U'ー') return false;
    }
    size_t p = pos;
    if (!Lit(s, p, "ヒト") && !Lit(s, p, "フタ")) return false;
    int n = 1;
    for (; n < 3; n++) {
        size_t q = p;
        if (!AnyWord(s, q, kMilitaryWords)) break;
        p = q;
    }
    if (n < 2) return false;
    if (p < s.size()) {
        size_t q = p;
        if (!OneOf(s, q, U"…‥、 　！？!?。")) return false;
    }
    m.end = p;
    return true;
}

bool IsKanaOrMark(char32_t c) {
    return (c >= U'ぁ' && c <= U'ゖ') || (c >= U'ァ' && c <= U'ヶ') || c == U'ー' || c == U'～';
}

// The end of a katakana time of day (hour 00 to 29 read as マル, ヒト or フタ first, not
// マルマルマルマル) before hiragana, or after a run of ー～ and small ゥッ that the time takes
// in, before anything but katakana: ヒトサンマルマルです, フタサンマルマルー！; before a ～ and
// another time, before the ～. 0 otherwise.
size_t TimeEnd(std::string_view text, const Match& m) {
    const std::string_view w = m.group[0];
    if (!w.starts_with("マル") && !w.starts_with("ヒト") && !w.starts_with("フタ")) return 0;
    if (w == "マルマルマルマル") return 0;
    size_t p = m.end;
    while (p < text.size() && In(At(text, p).cp, U"ー～ゥッ")) p += At(text, p).size;
    const char32_t c = p < text.size() ? At(text, p).cp : 0;
    if (p == m.end) return c >= U'ぁ' && c <= U'ゖ' ? p : 0;
    // A ～ before another time is a range (ヒトサンマルマル～フタマルマルマル 1300～2000).
    if (Match next; At(text, m.end).cp == U'～' && MilitaryTime(text, p, next)) return m.end;
    return (c >= U'ァ' && c <= U'ヶ') || (c >= U'一' && c <= U'鿿') ? 0 : p;
}

// A kana that a voiced or semi-voiced mark left after it strains rather than voices: any kana letter, ー or
// ～. A combining mark (U+3099, U+309A) has composed with a letter that takes it by then, so the mark left is a
// spacing one (゛, ﾞ, ゜, ﾟ) that the dictionary does not read as voicing (VoicingReads), or one after a kana
// with no such form (や, ま, な, ら rows, vowels, ん, っ, small kana) or one already voiced (だ, ガ, ぱ).
bool StrainedKana(char32_t c) {
    return (c >= U'ぁ' && c <= U'ゖ') || (c >= U'ァ' && c <= U'ヺ') || c == U'ー' || c == U'～';
}

bool VoicedMark(char32_t c) { return In(c, U"゛゙ﾞ"); }
bool AnyMark(char32_t c) { return In(c, U"゛゙ﾞ゜゚ﾟ"); }

// Whether a word goes on after the marks at text[at]: a Japanese letter, a mark that ends a sentence or a clause,
// a dash that stretches the voice (う゛――), a space or the line end follow them, not a symbol of a face
// (ヽ(´∀`)ノ゜. ☆゛￣).
bool WordGoesOn(std::string_view text, size_t at) {
    while (at < text.size() && AnyMark(At(text, at).cp)) at += At(text, at).size;
    if (at >= text.size()) return true;
    const char32_t r = At(text, at).cp;
    return (IsJapaneseRune(r) && r != U'・') || In(r, U"、。！？!?…‥」』～―─— 　");
}

// The combining mark that the spacing mark m stands for.
char32_t CombiningMark(char32_t m) { return VoicedMark(m) ? U'゙' : U'゚'; }

// The least cost of reading line, whole, as dictionary keys over every way to cut it: 2 for a key as written,
// 3 for a key in the other kana (ボラ for ほら, ヴァイオリン for ゔぁいおりん) and 4 for a syllable that is no key
// (a letter and the small kana after it).
size_t ReadingCost(const std::string& line, const RunLookup& runs) {
    const std::string spellings[] = {line, KatakanaToHiragana(line), HiraganaToKatakana(line)};
    std::vector<size_t> cost(line.size() + 1, std::string::npos);
    cost[0] = 0;
    const auto relax = [&](size_t to, size_t c) { cost[to] = std::min(cost[to], c); };
    for (size_t at = 0; at < line.size(); at += At(line, at).size) {
        if (cost[at] == std::string::npos) continue;  // inside a syllable
        size_t next = at + At(line, at).size;
        while (next < line.size() && In(At(line, next).cp, U"ぁぃぅぇぉゃゅょゎァィゥェォャュョヮ")) next += At(line, next).size;
        relax(next, cost[at] + 4);
        for (const std::string& spelling : spellings) {
            if (spelling.size() != line.size()) continue;
            const std::string_view rest = std::string_view(spelling).substr(at);
            for (size_t key = runs.keyReach(runs.context, rest); key > 0;
                 key = runs.keyReach(runs.context, rest.substr(0, key - LastRune(rest.substr(0, key)).size)))
                relax(at + key, cost[at] + (&spelling == &spellings[0] ? 2 : 3));
        }
    }
    return cost[line.size()];
}

// Whether a key of the dictionary holds the rune of line at through, as written or in the other kana.
bool KeyHolds(const std::string& line, size_t through, const RunLookup& runs) {
    for (const std::string& spelling : {line, KatakanaToHiragana(line), HiraganaToKatakana(line)}) {
        for (size_t start = 0; start <= through && start < spelling.size(); start += At(spelling, start).size)
            if (start + runs.keyReach(runs.context, std::string_view(spelling).substr(start)) > through) return true;
    }
    return false;
}

// How far VoicingReads reads around a mark, in letters.
constexpr int kVoicedLookBack = 8;
constexpr int kVoicedLookAhead = 16;

enum class Voicing { Strains, Voices, Stays };

// Whether out ends with the stem of a dictionary verb in る: やめ, たすけ.
bool VerbStemEnds(std::string_view out, const RunLookup& runs) {
    return runs.dictionaryVerb != nullptr && runs.dictionaryVerb(runs.context, std::string(out) + "る");
}

// How the spacing mark at text[at] reads after the kana base that out ends with: it voices it into letter unless the letter
// as written reads as a dictionary key fewer than the voiced one (ReadingCost) over the letters around it, from
// up to kVoicedLookBack before over up to kVoicedLookAhead after (た゛すけて たすけて, ほ゛ら ほら; but て゛す
// です, と゛こ どこ, た゛め だめ, それか゛いいの それがいいの, う゛ぁいおりん ゔぁいおりん). Each spelling is read with
// the later marks left out (た゛す゛け゛て゛) and with those that can voice their kana composed (カ゛ンハ゛レ).
// With no dictionary the mark voices. A ゔ before ー, っ, ん, small ぅ or another う is a cry (う゛ー, う゛ん); one
// that voices but that no key holds stays as written (しう゛ぁるみゃー), as ゔ has no place in the dictionary's
// character set.

Voicing VoicingReads(std::string_view out, char32_t base, char32_t letter, std::string_view text, size_t at,
                     const RunLookup& runs) {
    const char32_t following = At(text, at + At(text, at).size).cp;
    if (base == U'う' && (!IsJapaneseRune(following) || In(following, U"ーッゥンウっぅんう"))) return Voicing::Strains;
    // A て or た after っ or after the stem of a dictionary verb in る ends its te or past form (やめて゛ やめて,
    // たすけて゛, まって゛), where a で or だ is no word; not where the voiced spelling reads as a key fewer
    // (それて゛す です).
    const bool teForm = In(base, U"てた") && (LastRune(out).cp == U'っ' || VerbStemEnds(out, runs));
    if (runs.keyReach == nullptr) return teForm ? Voicing::Strains : base == U'う' ? Voicing::Stays : Voicing::Voices;
    size_t back = out.size();
    for (int n = 0; n < kVoicedLookBack && back > 0; n++) {
        const text::Rune last = LastRune(out.substr(0, back));
        if (!IsJapaneseRune(last.cp) || AnyMark(last.cp)) break;
        back -= last.size;
    }
    std::u32string plain, voiced;  // the letters after the mark, its later marks left out or composed
    for (int n = 0; n < kVoicedLookAhead && at < text.size();) {
        const text::Rune r = At(text, at);
        at += r.size;
        if (AnyMark(r.cp)) {
            if (const char32_t composed = voiced.empty() ? 0 : ComposeKanaPair(voiced.back(), CombiningMark(r.cp)))
                voiced.back() = composed;
            continue;
        }
        if (!IsJapaneseRune(r.cp)) break;
        plain.push_back(r.cp);
        voiced.push_back(r.cp);
        n++;
    }
    const auto spell = [&](char32_t first, const std::u32string& after) {
        std::string line(out.substr(back));
        text::AppendRune(line, first);
        for (const char32_t c : after) text::AppendRune(line, c);
        return line;
    };
    const auto cost = [&](char32_t first) {
        return std::min(ReadingCost(spell(first, plain), runs), ReadingCost(spell(first, voiced), runs));
    };
    // A key fewer decides; a key in the other kana alone does not (それか゛いいの それがいいの with ガイ).
    const size_t plainCost = cost(base), voicedCost = cost(letter);
    if (voicedCost > plainCost + 1 || (teForm && plainCost <= voicedCost + 1)) return Voicing::Strains;
    if (base != U'う') return Voicing::Voices;
    const size_t through = out.size() - back;
    return KeyHolds(spell(letter, plain), through, runs) || KeyHolds(spell(letter, voiced), through, runs) ? Voicing::Voices
                                                                                                           : Voicing::Stays;
}

// Whether a katakana word of two letters or more starts at text[at] (ローマ, not the ッ of ん゛ッ).
bool KatakanaWordAt(std::string_view text, size_t at) {
    size_t letters = 0;
    for (; at < text.size(); at += At(text, at).size) {
        const char32_t c = At(text, at).cp;
        if (!((c >= U'ァ' && c <= U'ヺ') || c == U'ー')) break;
        if (!In(c, U"ァィゥェォッャュョヮヵヶー")) letters++;
    }
    return letters >= 2;
}

bool IsAsciiLetterOrDigit(char32_t c) { return (c >= U'0' && c <= U'9') || (c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z'); }

// Where the spacing voiced marks are that the line quotes with, sorted: a pair of ゛ with no mark between,
// whose first opens a word after the line start or a character other than a letter (゛モーロック゛って何,
// 名作 ゛天使よ゛), or after a hiragana letter or a kanji before a kanji or a katakana word of two letters or more
// (映画の゛ローマの休日゛, 彼は゛正義の味方゛, 映画゛タイタニック゛), with no 、。！？ between the two and, after
// hiragana, a letter after the second. A mark with no closing one strains (え゛司令官).
std::vector<size_t> QuotingMarks(std::string_view text) {
    std::vector<size_t> marks;
    char32_t prev = 0;
    for (size_t at = 0; at < text.size();) {
        const text::Rune r = At(text, at);
        const size_t open = at;
        at += std::max<size_t>(1, r.size);
        const char32_t next = At(text, at).cp;
        const bool afterOther = !IsJapaneseRune(prev) && !IsAsciiLetterOrDigit(prev) && IsJapaneseRune(next) && !AnyMark(next);
        const bool afterHiragana = prev >= U'ぁ' && prev <= U'ゖ';
        const bool afterKana = (afterHiragana || IsKanjiRune(prev)) && (IsKanjiRune(next) || KatakanaWordAt(text, at));
        prev = r.cp;
        if (r.cp != U'゛' || !(afterOther || afterKana)) continue;
        size_t close = at;
        size_t letters = 0;
        bool pause = false;  // a mark that ends a sentence or a clause inside: no quote (え゛司令官、助けて゛)
        while (close < text.size() && !AnyMark(At(text, close).cp)) {
            pause = pause || In(At(text, close).cp, U"、。！？!?");
            close += std::max<size_t>(1, At(text, close).size);
            letters++;
        }
        if (close >= text.size() || At(text, close).cp != U'゛' || pause || letters < (afterOther ? size_t{1} : size_t{2})) continue;
        // After hiragana a word goes on past the closing mark (の゛…゛です, は゛…゛を), not a ！ or the line end (あ゛痛いよ゛！).
        const size_t past = close + At(text, close).size;
        if (afterHiragana && !afterOther && (past >= text.size() || !IsJapaneseRune(At(text, past).cp))) continue;
        marks.push_back(open);
        marks.push_back(close);
        prev = U'゛';
        at = close + At(text, close).size;
    }
    return marks;
}

}  // namespace

std::string NormalizeForms(std::string_view text, const RunLookup& runs) {
    std::string out;
    out.reserve(text.size());
    bool strained = false;  // the kana before had a voiced mark that strains it
    const std::vector<size_t> quoting = QuotingMarks(text);
    const auto quotes = [&](size_t at) { return std::binary_search(quoting.begin(), quoting.end(), at); };
    for (size_t i = 0; i < text.size();) {
        const text::Rune r = At(text, i);
        i += r.size;
        if (r.cp == text::kReplacement && r.size == 1) {
            out.push_back(text[i - 1]);
            continue;
        }
        char32_t c = r.cp;
        if (c >= 0xFF61 && c <= 0xFF9F && c != U'｢' && c != U'｣') {
            c = tokenizer::WidenHalfWidth(c);
            const text::Rune mark = At(text, i);
            if (mark.size > 0 && mark.cp == U'ﾞ' && ComposeKanaPair(c, U'\u3099') != 0) {
                c = ComposeKanaPair(c, U'\u3099');
                i += mark.size;
            } else if (mark.size > 0 && mark.cp == U'ﾟ' && In(c, kHandakutenBases)) {
                c = ComposeKanaPair(c, U'\u309A');
                i += mark.size;
            }
        } else if (c == U'〆' && (i == text.size() || In(At(text, i).cp, U"のはをがにでも」』、。！？…"))) {
            out += "締め";  // 〆の一杯, 〆はラーメン: the noun 締め (the finish)
            continue;
        } else if (c == U'〆' && i < text.size() &&
                   (In(At(text, i).cp, U"切めるり") || (At(text, i).cp >= U'一' && At(text, i).cp <= U'鿿'))) {
            c = U'締';  // 〆切, 〆る, 〆日: the kanji 締 written short
        } else if (c == U'〆' && i < text.size() && At(text, i).cp >= U'ぁ' && At(text, i).cp <= U'ゖ') {
            out += "しめ";  // 〆た: the kana しめ written short
            continue;
        } else if (c >= 0x3300 && c <= 0x3357) {
            out += kSquareWords[c - 0x3300];
            continue;
        } else if (const std::string_view era = SquareEra(c); !era.empty()) {
            out += era;
            continue;
        } else if (c == U'〇' && !CircleIsDigit(text, i - r.size)) {
            c = U'○';
        } else if (c <= 3) {
            c = U' ';
        } else if (c == U'‼' || c == U'⁉' || c == U'⁈') {
            text::AppendRune(out, c == U'⁈' ? U'？' : U'！');  // the marks CP932 has: ‼ ！！, ⁉ ！？
            c = c == U'‼' ? U'！' : c == U'⁉' ? U'？' : U'！';
            if (const text::Rune vs = At(text, i); vs.cp == 0xFE0E || vs.cp == 0xFE0F) i += vs.size;  // ‼︎
        } else {
            c = MapForm(c);
        }
        // A katakana コ alone after a number is the counter 個 written in katakana (784コ 784個, 三コ, 何コ);
        // before more katakana it starts a word (3コース, 5コマ).
        if (c == U'コ' && !out.empty()) {
            const char32_t prev = LastRune(out).cp;
            const char32_t next = At(text, i).cp;
            const bool number = (prev >= U'0' && prev <= U'9') || (prev >= U'０' && prev <= U'９') ||
                                In(prev, U"〇一二三四五六七八九十百千何数");
            const bool word = (next >= U'ァ' && next <= U'ヺ') || next == U'ー' || (next >= 0xFF66 && next <= 0xFF9F) ||
                              next == 0x3099 || next == 0x309A;
            if (number && !word) c = U'個';
        }
        const text::Rune mark = At(text, i);
        if (const char32_t composed = ComposeKanaPair(c, mark.cp)) {
            c = composed;
            i += mark.size;
        } else if (In(mark.cp, U"゛ﾞ゜ﾟ") && c != U'ウ' && !strained && !quotes(i) && WordGoesOn(text, i)) {
            // A spacing mark voices a kana that takes it (て゛す です, と゛こ どこ, か゛んばれ がんばれ, ワ゛ ヷ, は゜ ぱ)
            // unless the dictionary reads the kana as written (た゛すけて たすけて, ほ゛ら ほら, ワ゛タシ ワタシ);
            // then, and next to a strained kana (や゛め゛て゛, ご゛め゛ん゛な゛さ゛い゛), it strains it, as below.
            const char32_t voiced = ComposeKanaPair(c, CombiningMark(mark.cp));
            const Voicing reads = voiced == 0 ? Voicing::Strains : VoicingReads(out, c, voiced, text, i, runs);
            if (reads == Voicing::Voices) {
                c = voiced;
                i += mark.size;
            } else if (reads == Voicing::Stays) {
                text::AppendRune(out, c);
                out.append(text.substr(i, mark.size));
                i += mark.size;
                strained = false;
                continue;
            }
        }
        strained = false;
        // A mark that does not compose with the kana strains the voice of a cry or a word (あ゛っ, ん゛, ウ゛ー,
        // や゛めて, だ゛め, た゛す゛け゛て゛, や゜めて, ぱ゜んつ); the kana is read without it, and so is a kanji
        // (痛゛い). Katakana ウ with the mark before a small vowel or another katakana letter spells ヴ
        // (ウ゛ァイオリン). The marks the line quotes with stay (QuotingMarks).
        // A mark in a face (ヽ(´∀`)ノ゜.) stays, but for a voiced mark after a kana that cannot take it.
        const bool word = WordGoesOn(text, i);
        if (((StrainedKana(c) && (word || ComposeKanaPair(c, U'゙') == 0)) || (IsKanjiRune(c) && word)) && !quotes(i)) {
            size_t j = i;
            const std::u32string_view marks = IsKanjiRune(c) ? U"゛ﾞ゜ﾟ" : word ? U"゛゙ﾞ゜ﾟ" : U"゛゙ﾞ";
            while (j < text.size() && In(At(text, j).cp, marks)) j += At(text, j).size;
            // A run of ウ゛ reads by what follows the whole run (ウ゛ウ゛ッ ウウッ).
            size_t k = j;
            while (c == U'ウ' && k < text.size() && At(text, k).cp == U'ウ') {
                size_t m = k + At(text, k).size;
                if (m >= text.size() || !In(At(text, m).cp, U"゛゙ﾞ")) break;
                while (m < text.size() && In(At(text, m).cp, U"゛゙ﾞ")) m += At(text, m).size;
                k = m;
            }
            const char32_t next = k < text.size() ? At(text, k).cp : 0;
            if (j > i && c == U'ウ' && VoicedMark(At(text, i).cp) && IsKatakanaRune(next) && !In(next, U"ーッゥンウ")) {
                c = U'ヴ';
                i = j;
            } else if (j > i) {
                i = j;
                strained = true;
            }
        }
        text::AppendRune(out, c);
    }
    return out;
}

std::string CollapseTsuRuns(std::string_view in, const RunLookup& runs) {
    std::string out;
    std::vector<size_t> kept;  // where the っ kept of each run is in out
    size_t copied = 0;
    char32_t prev = 0;
    for (size_t pos = 0; pos < in.size();) {
        const text::Rune r = text::DecodeRune(in.substr(pos));
        if (!TsuRune(r.cp)) {
            prev = r.cp;
            pos += r.size;
            continue;
        }
        const size_t end = pos + RunOf(in.substr(pos), TsuRune);
        const char32_t next = end < in.size() ? text::DecodeRune(in.substr(end)).cp : 0;
        const bool small = RuneIn(next, U"ぁぃぅぇぉゃゅょゎァィゥェォャュョヮヵヶー");
        if (end - pos > r.size && LetterRune(prev) && LetterRune(next) && !small &&
            !(runs.holds && runs.holds(runs.context, in, pos, end))) {
            out.append(in.substr(copied, pos - copied));
            kept.push_back(out.size());
            out.append(in.substr(pos, r.size));
            copied = end;
        }
        prev = r.cp;
        pos = end;
    }
    if (copied == 0) return std::string(in);
    out.append(in.substr(copied));
    if (runs.start == nullptr) return out;
    std::vector<size_t> starts;
    for (const size_t at : kept) {
        if (const size_t start = runs.start(runs.context, out, at); start != std::string::npos) starts.push_back(start);
    }
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    for (size_t k = starts.size(); k-- > 0;) {
        std::string mark;
        text::AppendRune(mark, output::kStressMark);
        out.insert(starts[k], mark);
    }
    return out;
}

std::string JoinNasai(std::string_view text) {
    return ReplaceAll(text, SplitNasai, [](const Match& m) { return Cat({m.group[1], m.group[2]}); });
}

std::string JoinMasu(std::string_view text) {
    const auto join = [](const Match& m) {
        return Cat({m.group[1], m.group[2], m.group[5], DrawlSpan(m.group[4], kDrawlMark), m.group[3]});
    };
    return ReplaceAll(ReplaceAll(text, SplitMasu, join), SplitCutPolite, join);
}

std::string JoinPausedCopula(std::string_view text) {
    return ReplaceAll(text, SplitPausedCopula, [](const Match& m) {
        const char32_t mark = m.group[2] == "でした" ? kPastLeadDrawlMark : kLeadDrawlMark;
        return Cat({m.group[1], m.group[2], m.group[5], DrawlSpan(m.group[4], mark), m.group[3]});
    });
}

std::string RewriteInterjections(std::string_view text) {
    std::string s = ReplaceAll(text, StartInterjection, [](const Match& m) {
        std::string stretch(m.group[4]);
        for (size_t at; (at = stretch.find("ぇ")) != std::string::npos;) stretch.replace(at, std::string_view("ぇ").size(), "ー");
        return Cat({m.group[1], m.group[2], m.group[3], "っ", stretch});
    });
    s = ReplaceAll(s, StartEe, [](const Match& m) { return Cat({m.group[1], m.group[2], "えっ", m.group[3]}); });
    s = ReplaceAll(s, PauseEe, [](const Match& m) { return Cat({m.group[1], "えっ", m.group[2]}); });
    return ReplaceAll(s, StartJaa, [](const Match& m) {
        std::string comma = "、";
        text::AppendRune(comma, output::kSilentComma);
        return Cat({m.group[1], m.group[2], "じゃあ", comma, m.group[3]});
    });
}

// The cut-off times of ShortMilitaryTime in digits (ヒトサン… 13…).
std::string RewriteShortMilitaryTime(std::string_view text) {
    if (text.find("ヒト") == std::string_view::npos && text.find("フタ") == std::string_view::npos) {
        return std::string(text);
    }
    {
        std::string out;
        size_t at = 0;
        Match m;
        for (size_t from = 0; Find(text, from, ShortMilitaryTime, m); from = m.end) {
            out.append(text.substr(at, m.begin - at));
            for (std::string_view w = m.group[0]; !w.empty();) {
                const MilitaryDigit* digit = nullptr;
                for (const MilitaryDigit& d : kMilitaryDigits) {
                    if (w.starts_with(d.word)) {
                        digit = &d;
                        break;
                    }
                }
                if (digit == nullptr) break;
                out.push_back(digit->digit);
                w.remove_prefix(digit->word.size());
            }
            at = m.end;
        }
        out.append(text.substr(at));
        return out;
    }
}

std::string RewriteMilitaryTime(std::string_view text) {
    if (text.find("マル") == std::string_view::npos && text.find("まる") == std::string_view::npos) {
        return RewriteShortMilitaryTime(text);
    }
    std::string out;
    size_t at = 0;
    Match m;
    for (size_t from = 0; Find(text, from, MilitaryTime, m); from = m.end) {
        if (m.end < text.size() && IsKanaOrMark(At(text, m.end).cp)) {
            const size_t end = TimeEnd(text, m);
            if (end == 0) continue;
            m.end = end;
        }
        std::string words;
        for (size_t i = 0; i < m.group[0].size();) {
            const text::Rune r = At(m.group[0], i);
            i += r.size;
            if (In(r.cp, kMilitarySeparators)) continue;
            text::AppendRune(words, r.cp >= U'ぁ' && r.cp <= U'ゖ' ? r.cp + 0x60 : r.cp);
        }
        out.append(text.substr(at, m.begin - at));
        for (std::string_view w = words; !w.empty();) {
            const MilitaryDigit* digit = nullptr;
            for (const MilitaryDigit& d : kMilitaryDigits) {
                if (w.starts_with(d.word)) {
                    digit = &d;
                    break;
                }
            }
            if (digit == nullptr) break;  // unreachable: the match is made of digit words
            out.push_back(digit->digit);
            w.remove_prefix(digit->word.size());
        }
        at = m.end;
    }
    out.append(text.substr(at));
    return RewriteShortMilitaryTime(out);
}

std::string CollapseDoubledWo(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    char32_t before = 0, last = 0;  // the last two characters written
    for (size_t i = 0; i < text.size();) {
        const text::Rune r = text::DecodeRune(text.substr(i));
        if (r.cp != U'を' || last != U'を' || before == U'を' || !IsJapaneseRune(before)) {
            out.append(text.substr(i, r.size));
            before = last;
            last = r.cp;
        }
        i += r.size;
    }
    return out;
}

}  // namespace internal

}  // namespace hdTrans::pipeline
