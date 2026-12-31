#include "core/engine/wrapped.h"

#include <algorithm>

#include "core/dict/classes.h"
#include "core/names/labels.h"
#include "core/output/pieces.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"
#include "core/word/terminal.h"
#include "core/word/util.h"

namespace hdTrans::internal {

// The segment stage cuts a chunk at the phrase break and keeps the break spans in their chunk.
static_assert(kBreakSpan != output::kPhraseGap && kCutBreakSpan != output::kPhraseGap);

namespace {

constexpr std::string_view kBlanks[] = {" ", "\t", "\r", "　"};

std::string_view Trim(std::string_view s) {
    for (bool again = true; again;) {
        again = false;
        for (const std::string_view b : kBlanks) {
            if (s.starts_with(b)) {
                s.remove_prefix(b.size());
                again = true;
            }
            if (s.ends_with(b)) {
                s.remove_suffix(b.size());
                again = true;
            }
        }
    }
    return s;
}

char32_t FirstRune(std::string_view s) { return s.empty() ? 0 : text::DecodeRune(s).cp; }

char32_t LastRune(std::string_view s) {
    std::size_t at = s.size();
    while (at > 0 && (static_cast<unsigned char>(s[at - 1]) & 0xC0) == 0x80) at--;
    return at == 0 ? 0 : text::DecodeRune(s.substr(at - 1)).cp;
}

bool In(char32_t r, std::u32string_view set) { return r != 0 && set.find(r) != std::u32string_view::npos; }

constexpr std::u32string_view kCommas = U"、，,､";
// Small kana and ン, which start no word.
constexpr std::u32string_view kSmallKana = U"ぁぃぅぇぉゃゅょゎァィゥェォャュョヮン";
// Opening brackets, and the marks of a speaker, a turn or a voice off screen (≫, 》, ⚟) at the start
// of a caption.
constexpr std::u32string_view kOpeners = U"「『（(【〈《［[〔｛{＜<“‘｢⟨｟≫》⚟";
constexpr std::u32string_view kItemMarks = U"・●○◎■□◆◇▼▽▲△▶▷★☆※→⇒♪#＃-－*＊•‣";
constexpr std::u32string_view kNumberEnds = U".．)）、:：";
constexpr std::u32string_view kTrailingMarks = U",.!?、。，．！？)）」』】〉》］｡､｣";

// A speaker label: a short run without spaces or marks before ：, : or ≫ (太郎：, Ａ:, 記者≫) or before 》 and speech
// (太郎》はい, not the end of a narration, 始まる》; spec LAY-45), or a
// name with a name in brackets after it that is not a reading in hiragana (吉澤(俳優)).
bool Labelled(std::string_view s) {
    std::size_t runes = 0;
    for (std::size_t at = 0; at < s.size() && runes <= 12; runes++) {
        const text::Rune r = text::DecodeRune(s.substr(at));
        if (r.cp == U'：' || r.cp == U':' || r.cp == U'≫') return runes > 0;
        if (r.cp == U'》') return runes > 0 && names::internal::SpeechAfterMark(s.substr(at + r.size));
        if ((r.cp == U'(' || r.cp == U'（') && runes > 0) {
            const std::size_t close = s.find(r.cp == U'(' ? ")" : "）", at);
            if (close == std::string_view::npos) return false;
            const std::string_view inner = s.substr(at + r.size, close - at - r.size);
            bool kana = !inner.empty();
            for (std::size_t i = 0; i < inner.size();) {
                const text::Rune c = text::DecodeRune(inner.substr(i));
                kana = kana && ((c.cp >= U'ぁ' && c.cp <= U'ゖ') || c.cp == U'ー');
                i += c.size;
            }
            return !kana && text::RuneCount(inner) <= 12;
        }
        if (text::IsSpace(r.cp) || In(r.cp, U"、。！？!?「」『』…")) return false;
        at += r.size;
    }
    return false;
}

// Whether s starts an item of its own: a bracket, a list or heading mark, a number of a list
// (1. , ２）, ①) or a speaker label.
bool StartsItem(std::string_view s) {
    const char32_t r = FirstRune(s);
    if (In(r, kOpeners) || In(r, kItemMarks) || (r >= U'①' && r <= U'⑳')) return true;
    std::size_t at = 0;
    while (at < s.size() && text::IsDigit(text::DecodeRune(s.substr(at)).cp)) at += text::DecodeRune(s.substr(at)).size;
    if (at > 0 && In(FirstRune(s.substr(at)), kNumberEnds)) return true;
    return Labelled(s);
}

// The Korean of an ending without its form code and a bracketed alternative (2면(자) 면).
std::string_view KoreanEnding(std::string_view k) {
    if (!k.empty() && static_cast<unsigned char>(k.front()) < 0x80) k.remove_prefix(1);
    if (const std::size_t open = k.find('('); open != std::string_view::npos) k = k.substr(0, open);
    while (!k.empty() && k.back() == ' ') k.remove_suffix(1);
    return k;
}

bool Polite(std::string_view e) {
    for (const std::string_view p : {"ます", "ました", "ません", "です", "でした", "ましょう"}) {
        if (e.ends_with(p)) return true;
    }
    return false;
}

// Whether the line cannot end with word w, whatever follows.
bool OpenEnd(const WrapWord& w, const WrapEdges& edges) {
    const char c = w.code.empty() ? '\0' : w.code.front();
    if (w.detail == output::DetailClass::None) {
        if (c == '2') return edges.words > 1 && dict::InClass(HDTRANS_CLASS("wrap.open-particle"), w.surface);
        if (dict::InClass(HDTRANS_CLASS("wrap.open-word"), w.surface)) return true;
        // An adverb in に or と (一緒に, 随分と), not an interjection or a conjunction, after words of
        // its clause but no predicate, which an adverb said after its predicate would follow
        // (美味しいよ、本当に).
        if (c == '3' && w.code.size() > 1 && In(static_cast<char32_t>(w.code[1]), U"015") &&
            (w.surface.ends_with("に") || w.surface.ends_with("と"))) {
            return edges.words > 1 && !edges.predicate;
        }
        return c == '0';  // an attributive word (その, 大きな)
    }
    const std::string_view e = w.ending;
    for (const std::string_view s : {"ば", "たら", "だら", "ながら", "つつ", "ずに", "と", "とは"}) {
        if (e.ends_with(s)) return true;
    }
    if (dict::EndsWithMember(HDTRANS_CLASS("wrap.open-ending"), e) > 0) return true;
    if (w.detail == output::DetailClass::Dakeiyo && (e == "な" || e == "で")) return true;
    if (w.detail == output::DetailClass::Yougo && w.kind == 10 && text::RuneCount(e) == 1) return true;
    // The Korean the engine chose is a connective ending (읽고, 즐거워서, 하면서, 먹어도).
    const std::string_view k = KoreanEnding(w.koEnding);
    return LastRune(k) != 0 && In(LastRune(k), U"고서며면도러록");
}

// The bytes of the member of wrap.bound-start that s is or starts with before a particle or the copula; 0 for none.
std::size_t BoundNoun(std::string_view s) {
    for (const std::string_view b : dict::ClassMembers(HDTRANS_CLASS("wrap.bound-start"))) {
        if (!s.starts_with(b)) continue;
        const std::string_view rest = s.substr(b.size());
        if (rest.empty() || In(FirstRune(rest), U"にがをはもでのだかとなじ")) return b.size();
    }
    return 0;
}

// Whether next starts with a word that needs w before it: an auxiliary after a て form (読んで /
// いる), a noun or particle that needs a predicate (行かない / ことにした).
// te says that the line ends in a て form, by its last word or by its text (始めて read alone as an
// adverb).
bool BoundStart(const WrapWord& w, bool te, const WrapWord& n) {
    const std::string_view e = w.ending;
    if (te || e.ends_with("て") || e.ends_with("で")) {
        if (n.detail != output::DetailClass::None && dict::StartsWithMember(HDTRANS_CLASS("aux.te-start"), n.surface) > 0) {
            return true;
        }
        if (dict::InClass(HDTRANS_CLASS("wrap.te-word"), n.surface)) return true;
        // ても and ては broken before their particle (して / もいい).
        if (n.code.starts_with('2') && (n.surface == "も" || n.surface == "は")) return true;
    }
    if (w.detail == output::DetailClass::None || Polite(e)) return false;
    if (dict::StartsWithMember(HDTRANS_CLASS("aux.bound-pause"), n.surface) > 0) return true;
    if (n.surface == "ところで" || n.surface == "ところが") return false;
    return BoundNoun(n.surface) > 0;
}

// Whether w, the last word of a line read alone, is a bare verb or adjective that the line made
// terminal (与える 준다, 作った 만들었다, 高い 높다), the same in Japanese as the attributive before a
// noun (与える印象); not a polite form, an explanation, hearsay, a guess or a command (行くんだ,
// 行くそうだ, 行くだろう, 行こう, 見なさい).
bool BareEnd(const WrapWord& w) {
    const char cls = w.detail == output::DetailClass::Yougo   ? '4'
                     : w.detail == output::DetailClass::Keiyo ? '7'
                                                              : '\0';
    const std::string_view e = w.ending;
    if (cls == '\0' || Polite(e) || !KoreanEnding(w.koEnding).ends_with("다")) return false;
    if (e.ends_with("だ") && e != "んだ" && e != "いだ") return false;
    if (e.ends_with("さい")) return false;
    if (e.size() > std::string_view("う").size() && e.ends_with("う") &&
        In(LastRune(e.substr(0, e.size() - std::string_view("う").size())), U"おこごそぞとどのほぼぽもよょろ")) {
        return false;
    }
    const std::string full = w.surface + w.ending;
    for (const word::TerminalForm& f : word::kTerminalForms) {
        if (f.cls != cls) continue;
        for (int i = 0; i < f.lastCount; i++) {
            if (std::string_view(full).ends_with(f.last[i])) return true;
        }
    }
    return false;
}

// Whether n, the first word of a line, is a noun that a bare attributive at the end of the line
// before can describe: not a pronoun, which mostly opens a sentence of its own (おいしい / これ何？),
// an interjection the dictionary has as a noun (はい, えっ) or a sound that the sound stage wrote in
// Korean.
bool Head(const WrapWord& n) {
    if (n.detail != output::DetailClass::None || !n.code.starts_with('1') || n.code.starts_with("12")) return false;
    const char32_t r = FirstRune(n.surface);
    if (r >= U'가' && r <= U'힣') return false;
    return !dict::InClass(HDTRANS_CLASS("wrap.sentence-start"), n.surface);
}

// The longest member of class set that s starts with; empty for none.
std::string_view LongestStart(dict::ClassId set, std::string_view s) {
    std::string_view best;
    for (const std::string_view m : dict::ClassMembers(set)) {
        if (m.size() > best.size() && s.starts_with(m)) best = m;
    }
    return best;
}

// Whether s, what follows the と that starts a line, is a verb in a form that is read with the
// clause before it: a member of wrap.quote-verb that no longer member of wrap.quote-verb-apart covers.
// となると takes only a noun or a bare predicate (冬 / となると); after any other end it opens a sentence,
// 그렇게 되면 (無理ですね / となると).
bool QuoteVerb(const WrapEdges& edges, std::string_view s) {
    if (s.starts_with("なると") && edges.last &&
        !(edges.last->detail == output::DetailClass::None ? edges.last->code.starts_with('1') : BareEnd(*edges.last))) {
        return false;
    }
    return LongestStart(HDTRANS_CLASS("wrap.quote-verb"), s).size() > LongestStart(HDTRANS_CLASS("wrap.quote-verb-apart"), s).size();
}

// Whether next starts with a quotative particle, not one before a comma (と、その時), that closes
// what the line before said (なってくる / と思います, いなかった / ということです): read alone as
// that particle, or as a verb of two kana or more that starts it (という read as とい + う).
// edges are those of the line before.
bool QuoteStart(std::string_view line, const WrapEdges& edges, std::string_view next, const WrapWord& n) {
    const std::string_view q = LongestStart(HDTRANS_CLASS("wrap.quote-start"), next);
    if (q.empty()) return false;
    const bool saying = q == "という" || q == "っていう";
    const std::string_view rest = next.substr(q.size());
    const std::string_view word = n.surface;
    const bool particle = n.code.starts_with('2') && (word == q || (saying && q.starts_with(word)));
    // って and a verb of saying of its own (って言われても) keep their line. After と only the forms of
    // wrap.quote-verb join: といわれ, といった and a stem that goes on in another word (といいながら) keep theirs.
    // といいな after a predicate is the wish it closes (晴れる / といいな).
    const bool wish = edges.last && edges.last->detail == output::DetailClass::Yougo &&
                      LongestStart(HDTRANS_CLASS("wrap.quote-wish"), rest).size() >
                          LongestStart(HDTRANS_CLASS("wrap.quote-verb-apart"), rest).size();
    const bool verb = n.detail == output::DetailClass::Yougo && text::RuneCount(word) >= 2 &&
                      (word.size() < q.size() ? q.starts_with(word)
                                              : word.starts_with(q) && q != "って" && (q != "と" || QuoteVerb(edges, rest) || wish));
    if (!particle && !verb) return false;
    const char32_t after = FirstRune(rest);
    if (In(after, kCommas) || In(after, U"…‥。｡！？!?")) return false;
    // The past of an adjectival noun loses its tense before a verb of appearing (残念だった / とみられます).
    if (edges.last && edges.last->detail == output::DetailClass::Dakeiyo && line.ends_with("だった") &&
        dict::StartsWithMember(HDTRANS_CLASS("wrap.quote-seen"), rest) > 0) {
        return false;
    }
    if (!saying) return true;
    // という and っていう close a clause before a noun that takes it up, こと or わけ; before another noun the
    // joined reading takes the verb 言う (だった / という見方). ということで and ということは mostly open the next
    // sentence (しちゃう / ということで), unless the copula follows (ということです).
    const bool copula = rest.starts_with("ことです") || rest.starts_with("ことでし");
    const bool fact = rest.starts_with("こと") || rest.starts_with("わけ") || rest.starts_with("訳");
    for (const std::string_view e : {"た", "だ", "い"}) {
        if (line.ends_with(e)) return fact && !(e == "い" && rest.starts_with("ことにな"));
    }
    const bool so = rest.starts_with("わけで") && !rest.starts_with("わけです") && !rest.starts_with("わけでし") &&
                    !rest.starts_with("わけでは") && !rest.starts_with("わけでも");
    const bool opens = so || (rest.starts_with("ことで") && !copula) || rest.starts_with("ことは") || rest.starts_with("ことに");
    if (q == "っていう" || !fact || opens || edges.words < 2) return false;
    const WrapWord& w = *edges.last;
    // A clause of more words than its predicate, or one that ends in a noun or in か.
    if (w.detail == output::DetailClass::Yougo) return !Polite(w.ending) && KoreanEnding(w.koEnding).ends_with("다");
    return w.detail == output::DetailClass::None &&
           ((w.code.starts_with('1') && !w.code.starts_with("12")) || (w.code.starts_with('2') && w.surface.ends_with("か")));
}

// Whether next starts with a case particle (wrap.case-start) before a letter or digit, read alone as
// that particle or as the start of a verb row with a kanji after it (へ向かう): the line before named
// what it marks (男子高校生 / がクマに). Not before a comma, a mark, a space or a long mark (で、, で その,
// へー), nor at the start of a word in kana (がっかり, にこにこ).
bool CaseStart(std::string_view next, const WrapWord& n) {
    const std::string_view p = LongestStart(HDTRANS_CLASS("wrap.case-start"), next);
    if (p.empty() || !std::string_view(n.surface).starts_with(p)) return false;
    const std::string_view rest = std::string_view(n.surface).substr(p.size());
    if (rest.empty() ? !n.code.starts_with('2') : !text::IsKanji(FirstRune(rest))) return false;
    const char32_t after = FirstRune(next.substr(p.size()));
    // A hiragana after a particle of one kana starts a conjunction or a phrase of its own (でも, では;
    // をとめて is left alone); からには stays a particle.
    if (after >= U'ぁ' && after <= U'ゖ' && text::RuneCount(p) == 1) return false;
    return (text::IsLetter(after) || text::IsDigit(after)) && !In(after, kSmallKana) && after != U'ー';
}

bool Kana(char32_t r) { return (r >= U'ぁ' && r <= U'ゖ') || (r >= U'ァ' && r <= U'ヺ'); }

// Whether it is a run the dictionary did not read, written as it sounds (る 루).
bool Unread(const output::ResolvedItem& it) {
    const output::ResolvedEntry& e = !it.entry.code.empty() ? it.entry : it.first;
    return e.code == "110" && word::Has(e.gattr, "Nm");
}

bool Hiragana(std::string_view s) {
    for (std::size_t at = 0; at < s.size();) {
        const text::Rune r = text::DecodeRune(s.substr(at));
        if (r.cp < U'ぁ' || r.cp > U'ゖ') return false;
        at += std::max<std::size_t>(1, r.size);
    }
    return true;
}

bool HoldsKanji(std::string_view s) {
    for (std::size_t at = 0; at < s.size();) {
        const text::Rune r = text::DecodeRune(s.substr(at));
        if (text::IsKanji(r.cp)) return true;
        at += std::max<std::size_t>(1, r.size);
    }
    return false;
}

// The bytes of the dictionary key of a word up to a mark that the key holds (か、).
int KeyLetters(const output::ResolvedItem& it) {
    const std::string_view key = std::string_view(it.surface).substr(0, static_cast<std::size_t>(std::min(it.keyLength, it.length)));
    std::size_t at = 0;
    while (at < key.size() && !In(text::DecodeRune(key.substr(at)).cp, kCommas) && !In(text::DecodeRune(key.substr(at)).cp, U"。｡！？!?…")) {
        at += std::max<std::size_t>(1, text::DecodeRune(key.substr(at)).size);
    }
    return static_cast<int>(at);
}

WrapWord WordOf(const output::ResolvedItem& it) {
    WrapWord w;
    w.surface = it.surface;
    w.code = !it.entry.code.empty() ? it.entry.code : it.first.code;
    w.detail = it.detailClass;
    w.kind = it.detailKind;
    w.ending = it.endingSurface;
    w.koEnding = it.ending.text;
    return w;
}

// Whether the last word of line stands alone after a mark or a space (ほんとに？ うん, あのね、いま):
// it is all of the line's last clause.
bool LoneTail(std::string_view line, const WrapEdges& edges) {
    std::size_t from = 0;
    for (std::size_t at = 0; at < line.size();) {
        const text::Rune r = text::DecodeRune(line.substr(at));
        at += std::max<std::size_t>(1, r.size);
        if (In(r.cp, kCommas) || In(r.cp, U"。｡！？!?…‥ 　")) from = at;
    }
    return edges.lastLength > 0 && line.size() - from <= static_cast<std::size_t>(edges.lastLength);
}

// Whether w is an interjection or an answer: a member of wrap.sentence-start, a sound written in
// Korean, or a word of code 3 (うん) without conjugation.
bool Interjection(const WrapWord& w) {
    const char32_t lead = FirstRune(w.surface);
    return w.detail == output::DetailClass::None &&
           ((lead >= U'가' && lead <= U'힣') || w.code.starts_with('3') ||
            dict::InClass(HDTRANS_CLASS("wrap.sentence-start"), w.surface));
}

}  // namespace

void AddWrapEdges(const std::vector<output::ResolvedItem>& items, WrapEdges& edges) {
    int headToken = -1, tailToken = -1, tailEnd = 0;
    std::vector<const output::ResolvedItem*> tail;
    for (const output::ResolvedItem& it : items) {
        const std::string_view code = !it.entry.code.empty() ? it.entry.code : it.first.code;
        if (it.surface.empty() || code.starts_with('6')) continue;
        if (!text::IsLetter(FirstRune(it.surface))) continue;
        // A word an earlier stage wrote in Korean (ねっ 저기) has no place in the Japanese text.
        const char32_t lead = FirstRune(it.surface);
        const bool written = lead >= U'가' && lead <= U'힣';
        if (written) {
            edges.headDone = true;
            tail.clear();
            edges.tail.clear();
            tailToken = -1;
        }
        if (!written && headToken < 0) headToken = it.tokenIndex;
        // A particle after the first word may belong to an ending (ある + かもしれないよ), and a case particle that
        // starts the line to a compound one (などに / より).
        const bool particle = code.starts_with('2') &&
                              (!edges.head.empty() || dict::InClass(HDTRANS_CLASS("wrap.case-start"), it.surface));
        if (!edges.headDone && !written && !particle && it.tokenIndex == headToken && headToken == 0 && !Unread(it)) {
            const bool conjugates = it.detailClass != output::DetailClass::None;
            const bool suru = conjugates ? it.surface.starts_with("する") || it.surface.starts_with("して")
                                         : it.surface.starts_with("し") && it.entry.text.find(' ') != std::string::npos;
            edges.head.push_back({.start = it.offset,
                                  .keyEnd = it.offset + KeyLetters(it),
                                  .conjugates = conjugates || suru,
                                  .content = conjugates ? HoldsKanji(it.surface) : code.starts_with('1'),
                                  .suru = suru,
                                  .particle = it.entry.gattr.find("Pj") != std::string::npos});
            edges.headText.push_back(it.surface);
        }
        if (!written) {
            if (it.tokenIndex != tailToken) tail.clear();
            tailToken = it.tokenIndex;
            tailEnd = std::max(tail.empty() ? 0 : tailEnd, it.offset + it.length);
            tail.push_back(&it);
        }
        const bool unread = Unread(it) && Kana(FirstRune(it.surface));
        if (!edges.first) {
            edges.first = WordOf(it);
            edges.firstLength = it.length;
        }
        if (unread && !edges.wordRead) {
            edges.unreadStart += it.surface;
        } else {
            edges.wordRead = true;
        }
        if (edges.last && edges.last->detail != output::DetailClass::None) edges.predicate = true;
        edges.attributive = edges.last && tail.size() > 1 &&
                            (edges.last->detail == output::DetailClass::None ? edges.last->code.starts_with('0')
                                                                             : edges.last->detail == output::DetailClass::Dakeiyo && edges.last->ending == "な");
        edges.last = WordOf(it);
        edges.looseEnd = unread;
        edges.lastLength = it.length;
        edges.words++;
    }
    if (headToken >= 0) edges.headDone = true;
    if (tail.empty()) return;
    edges.tail.clear();
    for (auto it = tail.rbegin(); it != tail.rend(); ++it) {
        if (Unread(**it)) continue;
        const int start = tailEnd - (*it)->offset;
        const std::string& code = (*it)->entry.code.empty() ? (*it)->first.code : (*it)->entry.code;
        if (code.starts_with("13")) continue;  // a name may hide the start of a word (今入って / いる read as 今入)
        edges.tail.push_back({.start = start,
                              .keyEnd = start - KeyLetters(**it),
                              .conjugates = (*it)->detailClass != output::DetailClass::None,
                              .particle = code.starts_with('2')});
    }
}

namespace {

// Whether one of members is cut by the break between line and next.
bool CutsMember(std::span<const std::string_view> members, std::string_view line, std::string_view next) {
    for (const std::string_view m : members) {
        for (std::size_t at = text::DecodeRune(m).size; at < m.size(); at += std::max<std::size_t>(1, text::DecodeRune(m.substr(at)).size)) {
            if (line.ends_with(m.substr(0, at)) && next.starts_with(m.substr(at))) return true;
        }
    }
    return false;
}

// Whether line shouts a だ and next starts with a verb, an adverb or an adnominal of its own (だめだっ / たすけて, あれだっ /
// ただの箱だ), not with た before a noun that a past takes (指定制だっ / たわけです).
bool ShoutsBeforeWord(std::string_view line, std::string_view next, const WrapEdges& nextEdges) {
    if (!line.ends_with("だっ") || !nextEdges.first || !nextEdges.unreadStart.empty() || text::RuneCount(nextEdges.first->surface) < 2) return false;
    const bool word = nextEdges.first->detail != output::DetailClass::None || nextEdges.first->code.starts_with('3') || nextEdges.first->code.starts_with('0');
    return word && dict::StartsWithMember(HDTRANS_CLASS("wrap.bound-start"), next.substr(text::DecodeRune(next).size)) == 0;
}

// Whether line ends in a piece that ends no line and goes on in next, so that the break cuts a word whatever the two lines
// read alone: っ before た, て or と (ちょっ / と, 大会だっ / たな), the い of いう (そうい / う), and a も after a comma or after
// a word that needs a noun (広がっていて、も / う, 必要なも / の).
bool EndsInPiece(std::string_view line, const WrapEdges& edges, std::string_view next, const WrapEdges& nextEdges) {
    if (!edges.last || Interjection(*edges.last)) return false;
    if (LastRune(line) == U'っ') return In(FirstRune(next), U"たてと") && !ShoutsBeforeWord(line, next, nextEdges);
    if (edges.last->surface == "い" && edges.last->ending.empty()) return next.starts_with("う") && !line.ends_with("はい");
    return edges.last->surface == "も" && line.ends_with("も") &&
           (edges.attributive || In(LastRune(line.substr(0, line.size() - std::string_view("も").size())), kCommas));
}

}  // namespace

tokenizer::LineBreak WordsAt(std::string_view line, const WrapEdges& edges, std::string_view next, const WrapEdges& nextEdges) {
    tokenizer::LineBreak at;
    // The next line read alone hides the word that the break cuts (段階からも / うそんな: もう).
    if (CutsMember(dict::ClassMembers(HDTRANS_CLASS("wrap.cut-hidden")), Trim(line), Trim(next))) return at;
    if (EndsInPiece(Trim(line), edges, Trim(next), nextEdges)) return at;
    if (text::IsLetter(LastRune(Trim(line)))) at.before = edges.tail;
    next = Trim(next);
    if (dict::StartsWithMember(HDTRANS_CLASS("wrap.ending-start"), next) > 0) return {};
    if (!text::IsLetter(FirstRune(next))) return at;
    // Kana read as no word are a part of a word that the break cuts (ぜいた / くに, 隊員とも / う１人, やっても / らったり).
    if (edges.looseEnd || !nextEdges.unreadStart.empty() ||
        (nextEdges.first && nextEdges.first->code.starts_with('1') && text::RuneCount(nextEdges.first->surface) == 1 && Hiragana(nextEdges.first->surface))) {
        return {};
    }
    at.after = nextEdges.head;
    for (std::size_t i = 0; i < at.after.size(); i++) at.after[i].text = nextEdges.headText[i];
    const std::size_t bound = BoundNoun(next);
    if (bound > 0 && edges.last && BareEnd(*edges.last)) {
        // After a predicate that can describe it, it is that noun, however the line alone reads it (弱い / ままだと:
        // not ま and まだ).
        at.after = {{.start = 0, .keyEnd = static_cast<int>(bound), .content = true}};
    } else if (nextEdges.first && !at.after.empty() && at.after.front().start == 0) {
        tokenizer::BreakWord& head = at.after.front();
        // The particle of a quotation that closes the line before (離れない / といいます, 柔らかい / という数値) may
        // belong to its ending.
        if (next.starts_with("という") || next.starts_with("って") ||
            (next.starts_with("と") && QuoteVerb(edges, next.substr(std::string_view("と").size()))) || QuoteStart(line, edges, next, *nextEdges.first)) {
            head.start = std::min(head.keyEnd, static_cast<int>(std::string_view(next.starts_with("と") ? "と" : "って").size()));
            head.text.remove_prefix(std::min(head.text.size(), static_cast<std::size_t>(head.start)));
        } else if (bound > 0) {
            // A noun that needs the predicate before it, with its particle (となったと / ころも, not 衣).
            head.keyEnd = std::min(head.keyEnd, static_cast<int>(bound));
        } else if (Trim(line).ends_with("と") && next.starts_with("か") &&
                   In(FirstRune(next.substr(std::string_view("か").size())), U"にがをはもので")) {
            head.keyEnd = std::min(head.keyEnd, static_cast<int>(std::string_view("か").size()));  // ６切れと / かに
        }
    }
    const char32_t lead = nextEdges.first ? FirstRune(nextEdges.first->surface) : 0;
    if (lead >= U'가' && lead <= U'힣') {
        // A sound written in Korean (う〜ん 으응) reaches to the first mark or space.
        std::size_t to = 0;
        while (to < next.size()) {
            const text::Rune r = text::DecodeRune(next.substr(to));
            if (!text::IsLetter(r.cp) && !In(r.cp, U"〜～ー")) break;
            to += std::max<std::size_t>(1, r.size);
        }
        at.after = {{.start = 0, .keyEnd = static_cast<int>(to), .sound = true}};
    }
    return at;
}

std::string_view ArrowOf(std::string_view line) {
    line = Trim(line);
    for (const std::string_view arrow : kArrows) {
        if (line.ends_with(arrow)) return arrow;
    }
    return {};
}

namespace {

// The length of s without the white space it ends with.
std::size_t ContentEnd(std::string_view s) {
    for (bool again = true; again;) {
        again = false;
        for (const std::string_view b : kBlanks) {
            if (s.ends_with(b)) {
                s.remove_suffix(b.size());
                again = true;
            }
        }
    }
    return s.size();
}

}  // namespace

std::string WithoutArrow(std::string_view line) {
    const std::string_view arrow = ArrowOf(line);
    if (arrow.empty()) return std::string(line);
    const std::size_t end = ContentEnd(line);
    const std::size_t start = ContentEnd(line.substr(0, end - arrow.size()));
    return std::string(line.substr(0, start)) + std::string(line.substr(end));
}

std::string AloneText(std::string_view line) {
    const std::string_view arrow = ArrowOf(line);
    if (arrow.empty()) return std::string(line);
    const std::size_t end = ContentEnd(line);
    const std::size_t start = ContentEnd(line.substr(0, end - arrow.size()));
    const std::string_view goesOn = text::IsLetter(LastRune(line.substr(0, start))) ? kGoesOn : std::string_view();
    return std::string(line.substr(0, start)) + std::string(goesOn) + std::string(line.substr(end));
}

std::string WithArrow(std::string_view translated, std::string_view arrow) {
    const std::size_t end = ContentEnd(translated);
    std::string out(translated.substr(0, end));
    if (!out.empty()) out += ' ';
    out += arrow;
    out += translated.substr(end);
    return out;
}

bool GoesOn(std::string_view line, const WrapEdges& edges, std::string_view next, const WrapEdges& nextEdges) {
    line = Trim(line);
    next = Trim(next);
    if (line.empty() || next.empty() || line.find(kBreakMark) != std::string_view::npos ||
        next.find(kBreakMark) != std::string_view::npos || StartsItem(next)) {
        return false;
    }
    if (!ArrowOf(line).empty()) return true;
    const char32_t end = LastRune(line);
    if (In(end, kCommas)) return true;
    if (!text::IsLetter(end) || !edges.last) return false;
    // The negative of the copula broken before its ない (いいんじゃ / ないかな).
    if ((line.ends_with("じゃ") || line.ends_with("では")) &&
        dict::StartsWithMember(HDTRANS_CLASS("wrap.negative-start"), next) > 0) {
        return true;
    }
    if (OpenEnd(*edges.last, edges)) return true;
    // A bare adjectival-noun stem before the な of a noun or the になる that the next line starts with
    // (すてき / な人ね, きれい / になった).
    if (edges.last->detail == output::DetailClass::Dakeiyo && edges.last->ending.empty()) {
        const char32_t after = FirstRune(next.substr(std::min(next.size(), std::string_view("な").size())));
        if ((next.starts_with("な") && (text::IsKanji(after) || (after >= U'ァ' && after <= U'ヺ'))) || next.starts_with("にな")) {
            return true;
        }
    }
    if (!nextEdges.first) return false;
    // A quotative or case particle after a word of a clause, never after an interjection or after a
    // last clause of one word that is no noun or predicate (はい / ということで, ほんとに？ うん / で、).
    const bool clause = !Interjection(*edges.last) &&
                        (!LoneTail(line, edges) || edges.last->detail != output::DetailClass::None ||
                         edges.last->code.starts_with('1'));
    if (clause && (QuoteStart(line, edges, next, *nextEdges.first) || CaseStart(next, *nextEdges.first))) return true;
    const bool te = line.ends_with("て") || line.ends_with("で");
    if (BoundStart(*edges.last, te, *nextEdges.first)) return true;
    // A line of the predicate alone is mostly said on its own (分かった / じゃあ行こう).
    return edges.words > 1 && BareEnd(*edges.last) && Head(*nextEdges.first);
}

WrapCut CutRun(std::string_view line, const WrapEdges& edges, std::string_view next, const WrapEdges& nextEdges) {
    line = Trim(line);
    next = Trim(next);
    if (line.empty() || next.empty() || line.find(kBreakMark) != std::string_view::npos ||
        next.find(kBreakMark) != std::string_view::npos || StartsItem(next)) {
        return {};
    }
    const char32_t end = LastRune(line);
    if (!Kana(end) && !text::IsKanji(end)) return {};
    const std::string_view run = nextEdges.unreadStart;
    if (!run.empty()) return next.starts_with(run) ? WrapCut{std::string(run)} : WrapCut{};
    if (Kana(end)) {
        // Only where the next line alone starts with a piece of one or two kana (す。, した), after a
        // last clause of more than one word (not あのね、いま / すごく).
        // An adverb or a conjunction is a word of its own (ことにして / ただ、).
        const bool shortStart = nextEdges.firstLength > 0 && !nextEdges.first->code.starts_with('3') &&
                                text::RuneCount(next.substr(0, std::min<std::size_t>(next.size(), nextEdges.firstLength))) <= 2;
        const std::string_view head = next.substr(0, text::DecodeRune(next).size);
        return shortStart && !LoneTail(line, edges) && !Interjection(*edges.last) && Kana(FirstRune(next)) && CutEnding(head, edges)
                   ? WrapCut{std::string(head), false, false}
                   : WrapCut{};
    }
    if (!nextEdges.first || !edges.last) return {};
    const std::string_view first = nextEdges.first->surface;
    if (first.empty() || !next.starts_with(first)) return {};
    if (!Kana(FirstRune(first)) && !text::IsKanji(FirstRune(first))) return {};
    const std::string_view word = edges.last->surface;
    if (line.ends_with(word) && text::IsDigit(LastRune(line.substr(0, line.size() - word.size())))) return {};
    const auto oneKanji = [](std::string_view w) { return text::RuneCount(w) == 1 && text::IsKanji(FirstRune(w)); };
    if (dict::InClass(HDTRANS_CLASS("wrap.kanji-word-start"), first)) return {};
    // A relational or body noun of one kanji after の is a word of its own (机の上 / 手を置いて).
    const std::size_t lastKanji = line.size() - std::string_view("上").size();
    if (line.substr(0, lastKanji).ends_with("の") && dict::InClass(HDTRANS_CLASS("wrap.kanji-relational"), line.substr(lastKanji))) {
        return {};
    }
    const bool lineCut = oneKanji(word) && edges.last->ending.empty() && line.ends_with(word);
    // The last kana of a verb before its negative, which the line alone reads into a noun (許 / せない, 届 / かない).
    if (const std::size_t kana = text::DecodeRune(next).size; lineCut && In(FirstRune(next), U"かがさたなばまらわえけげせてねべめれ") &&
                                                              dict::StartsWithMember(HDTRANS_CLASS("wrap.negative-rest"), next.substr(kana)) > 0) {
        return WrapCut{std::string(next.substr(0, kana)), true, true};
    }
    return lineCut || oneKanji(first) ? WrapCut{std::string(first), true, true} : WrapCut{};
}

namespace {

// Whether an ending or a particle row starts with the last characters of line, goes on into next and has no
// shorter row that ends at the break.
bool RowSpans(const dict::Snapshot& snap, std::string_view line, std::string_view next) {
    std::size_t from = line.size();
    for (int n = 0; n < 4 && from > 0; n++) {
        from--;
        while (from > 0 && (static_cast<unsigned char>(line[from]) & 0xC0) == 0x80) from--;
        if (!Kana(FirstRune(line.substr(from)))) return false;
        const std::string_view tail = line.substr(from);
        std::string query(tail);
        query += next.substr(0, std::min<std::size_t>(next.size(), 24));
        for (const dict::LookupMode mode : {dict::LookupMode::VerbEnding, dict::LookupMode::AdjectiveEnding, dict::LookupMode::General}) {
            if (mode == dict::LookupMode::General && n == 0) continue;  // a particle of one kana is a word
            bool spans = false, whole = false;
            for (const dict::Candidate& c : snap.GetWordInfo(query, mode, {}).list) {
                if (c.codes == nullptr || (mode == dict::LookupMode::General && c.codes->part.Tag() != 'P')) continue;
                spans = spans || c.source.size() > tail.size();
                whole = whole || c.source.size() == tail.size();
            }
            if (spans && !whole) return true;
        }
    }
    return false;
}

// The う that the volitional or でしょ and だろ before it takes.
bool LongVowel(std::string_view line, std::string_view next) {
    return next.starts_with("う") && In(LastRune(line), U"ょろ");
}

bool AdjectiveTail(std::string_view next) { return In(FirstRune(next), U"いかくけさ"); }

// Whether line ends in the stem of an adjective in し before the い that next starts with (正し / いんです, すばらし / い
// きれいな): not before an adverb (いつも, いろいろ), nor after を, where it is a verb (誤りを正し / いえに), nor where the
// stem is a noun as well (おかし / いただきます).
bool AdjectiveStem(const dict::Snapshot& snap, std::string_view line, std::string_view next, const WrapEdges& nextEdges) {
    if (!line.ends_with("し") || !next.starts_with("い") || (nextEdges.first && nextEdges.first->code.starts_with('3'))) return false;
    std::size_t from = line.size();
    for (int n = 0; n < 6 && from > 0; n++) {
        from--;
        while (from > 0 && (static_cast<unsigned char>(line[from]) & 0xC0) == 0x80) from--;
        const std::string_view stem = line.substr(from);
        if (!text::IsLetter(FirstRune(stem))) return false;
        if (n == 0) continue;
        bool adjective = false, noun = false;
        for (const dict::Candidate& c : snap.GetWordInfo(stem, dict::LookupMode::General, {}).list) {
            if (c.source != stem || c.codes == nullptr) continue;
            adjective = adjective || c.codes->part.ClassDigit() == '7';
            noun = noun || c.codes->part.ClassDigit() == '1';
        }
        if (adjective) return !noun && !line.substr(0, from).ends_with("を");
    }
    return false;
}

// Whether s is a particle that an ending may end with (たら, とは).
bool ParticleWord(std::string_view s) {
    return dict::InClass(HDTRANS_CLASS("wrap.aux-start"), s) || dict::InClass(HDTRANS_CLASS("wrap.open-particle"), s) ||
           dict::InClass(HDTRANS_CLASS("wrap.quote-start"), s) || s == "て" || s == "た" || s == "か";
}

// Whether the line after the break starts with a word without conjugation that goes on past its first bytes bytes
// (ただ after た).
bool LongerWord(const tokenizer::LineBreak& words, std::size_t bytes) {
    return !words.after.empty() && words.after.front().start == 0 && !words.after.front().conjugates &&
           words.after.front().keyEnd > static_cast<int>(bytes);
}

}  // namespace

WrapCut CutFormRun(const dict::Snapshot& snap, std::string_view line, const WrapEdges& edges, std::string_view next,
                   const WrapEdges& nextEdges) {
    line = Trim(line);
    next = Trim(next);
    if (line.empty() || next.empty() || !Kana(LastRune(line)) || !Kana(FirstRune(next)) || !edges.last ||
        line.find(kBreakMark) != std::string_view::npos || next.find(kBreakMark) != std::string_view::npos || StartsItem(next)) {
        return {};
    }
    if (Interjection(*edges.last) && LoneTail(line, edges)) return {};
    if (CutsMember(dict::ClassMembers(HDTRANS_CLASS("wrap.cut-apart")), line, next)) return {};
    // One kana left at the end of line, read as a word (難 + し) or not at all.
    const bool loose = edges.looseEnd || edges.lastLength == static_cast<int>(std::string_view("し").size());
    // A particle, or a longer word with its ending, that the line read whole: no row of the endings goes on from it.
    const bool whole = !edges.looseEnd && (edges.last->code.starts_with('2') ||
                                           (!edges.last->ending.empty() && edges.lastLength > static_cast<int>(std::string_view("けれ").size())));
    const std::size_t aux = LongestStart(HDTRANS_CLASS("wrap.aux-start"), next).size();
    const tokenizer::LineBreak words = WordsAt(line, edges, next, nextEdges);
    // An auxiliary, not the start of a longer word (ことにして / ただ、).
    const bool auxiliary = aux > 0 && !LongerWord(words, aux);
    const bool adjective = AdjectiveStem(snap, line, next, nextEdges);
    if (!auxiliary && !adjective && LastRune(line) != U'っ' && !(edges.looseEnd && !nextEdges.unreadStart.empty()) && !LongVowel(line, next) &&
        !(loose && AdjectiveTail(next)) && !CutsMember(dict::ClassMembers(HDTRANS_CLASS("wrap.cut-word")), line, next) && (whole || !RowSpans(snap, line, next))) {
        return {};
    }
    std::size_t run = text::DecodeRune(next).size;
    // A particle of the line read alone may be the end of an ending (なってくれ / たらいい, というこ / とは).
    const bool te = next.starts_with("て") &&
                    dict::StartsWithMember(HDTRANS_CLASS("aux.te-start"), next.substr(std::string_view("て").size())) > 0;
    if (auxiliary && aux > run) {
        run = aux;
    } else if (!te && !adjective && !words.after.empty() && words.after.front().start == 0 && !(nextEdges.first && ParticleWord(nextEdges.first->surface))) {
        run = std::max(run, static_cast<std::size_t>(words.after.front().keyEnd));
    }
    // An interjection of its own (さあ, うん), but not the last kana of a word (山里さ / ん、).
    if (const std::size_t cry = LongestStart(HDTRANS_CLASS("wrap.sentence-start"), next).size();
        cry > text::DecodeRune(next).size && !Kana(FirstRune(next.substr(cry)))) {
        return {};
    }
    return WrapCut{std::string(next.substr(0, std::min(run, next.size())))};
}

bool CutForm(const dict::Snapshot& snap, const output::ResolvedItem* previous, const output::ResolvedItem& item, std::string_view text, std::size_t head,
             std::string_view next, std::string_view run, std::size_t unread) {
    const std::string_view before = text.substr(0, head);
    const std::string_view code = !item.entry.code.empty() ? item.entry.code : item.first.code;
    if (CutsMember(dict::ClassMembers(HDTRANS_CLASS("wrap.cut-word")), before, next)) {
        // An honorific of its own needs the name or the noun it honours (佐藤さ / ん; not それでさ / ん？, 俺さ / ん？).
        const std::string_view key = item.surface;
        if (key != "さん" && key != "くん") return true;
        const std::string_view who = previous == nullptr                ? std::string_view()
                                     : !previous->entry.code.empty() ? std::string_view(previous->entry.code)
                                                                      : std::string_view(previous->first.code);
        return who.starts_with('1') && !who.starts_with("12") && previous->tokenIndex == item.tokenIndex &&
               previous->offset + previous->length == item.offset &&
               !(previous->entry.gattr.find("Nn") != std::string::npos) && dict::EndsWithMember(HDTRANS_CLASS("noun.time-end"), previous->surface) == 0;
    }
    // A word in hiragana of four characters or more whose two parts neither line reads (たっぷ / り), but not one
    // that takes the particle of the word before it (左上がきょ / う: がきょう).
    const bool particleFirst = previous != nullptr && previous->tokenIndex == item.tokenIndex &&
                               dict::StartsWithMember(HDTRANS_CLASS("wrap.case-start"), text) > 0;
    if (before.size() <= unread && !particleFirst && Hiragana(text) && item.detailClass == output::DetailClass::None && text::RuneCount(text) >= 4) return true;
    const bool particle = item.detailClass == output::DetailClass::None && code.starts_with('2');
    if (item.detailClass == output::DetailClass::None && !particle) return false;
    if (before.ends_with("っ") || LongVowel(before, next)) return true;
    const auto isRow = [&](std::string_view s, dict::LookupMode mode) {
        for (const dict::Candidate& c : snap.GetWordInfo(s, mode, {}).list) {
            if (c.source == s) return true;
        }
        return false;
    };
    if (particle) return text::RuneCount(before) > 1 && !isRow(before, dict::LookupMode::General);
    // Not where the line starts with a longer word (ことにして / ただ、).
    if (LongestStart(HDTRANS_CLASS("wrap.aux-start"), next).size() >= run.size()) return true;
    const std::size_t stem = text.size() - std::min(text.size(), item.endingSurface.size());
    const bool adjective = item.detailClass == output::DetailClass::Keiyo;
    if (head <= stem) return adjective && head == stem && AdjectiveTail(next);
    return !isRow(before.substr(stem), adjective ? dict::LookupMode::AdjectiveEnding
                                       : item.detailClass == output::DetailClass::Dakeiyo ? dict::LookupMode::AdjectivalNounEnding
                                                                                          : dict::LookupMode::VerbEnding);
}

bool CutStem(std::string_view head, std::string_view run, char32_t after) {
    if (HoldsKanji(head)) return true;
    const char32_t first = FirstRune(run);
    if (In(first, kSmallKana)) return true;
    const char32_t last = LastRune(head);
    return ((last >= U'ァ' && last <= U'ヺ') || last == U'ー') && first >= U'ァ' && first <= U'ヺ' &&
           (Kana(after) || text::IsKanji(after));
}

bool CutEnding(std::string_view run, const WrapEdges& edges) {
    return In(FirstRune(run), kSmallKana) || !edges.last || edges.last->detail == output::DetailClass::None ||
           edges.last->ending.empty();
}

bool ReadWord(const output::ResolvedItem& item) {
    const std::string_view code = !item.entry.code.empty() ? item.entry.code : item.first.code;
    return !code.empty() && !Unread(item) && text::IsLetter(FirstRune(item.surface));
}

namespace {

// Shares the words of held, the piece of a word that a break cuts, with the empty piece after it, or before it
// with first.
bool ShareWord(std::string& held, std::string& empty, bool first) {
    const std::size_t space = first ? held.find(' ') : held.rfind(' ');
    std::size_t at = space;
    if (space == std::string::npos) {
        std::vector<std::size_t> starts;
        for (std::size_t i = 0; i < held.size(); i += std::max<std::size_t>(1, text::DecodeRune(std::string_view(held).substr(i)).size)) {
            const char32_t r = text::DecodeRune(std::string_view(held).substr(i)).cp;
            if (r < U'가' || r > U'힣') return false;
            starts.push_back(i);
        }
        if (starts.size() < 2) return false;
        at = starts[(starts.size() + 1) / 2];
    }
    std::string head = held.substr(0, at), tail = held.substr(space == std::string::npos ? at : at + 1);
    if (head.empty() || tail.empty()) return false;
    held = first ? tail : head;
    empty = first ? head : tail;
    return true;
}

}  // namespace

std::vector<std::string> SplitAtBreaks(std::string_view translated, std::size_t count, std::span<const char> cuts) {
    std::vector<std::string> out;
    std::size_t from = 0;
    for (std::size_t at = translated.find(kBreakMark); at != std::string_view::npos;
         at = translated.find(kBreakMark, from)) {
        out.emplace_back(translated.substr(from, at - from));
        from = at + kBreakMark.size();
    }
    out.emplace_back(translated.substr(from));
    if (out.size() != count) return {};
    for (std::size_t i = 0; i < out.size(); i++) {
        std::string& piece = out[i];
        if (i + 1 < out.size()) piece.erase(piece.find_last_not_of(' ') + 1);
        if (i > 0) piece.erase(0, std::min(piece.size(), piece.find_first_not_of(' ')));
        // Marks that close what the line before wrote go back to it (비쳐 있어 / , 곧바로).
        std::size_t marks = 0;
        while (marks < piece.size() && In(FirstRune(std::string_view(piece).substr(marks)), kTrailingMarks)) {
            marks += text::DecodeRune(std::string_view(piece).substr(marks)).size;
        }
        if (i > 0 && marks > 0 && marks < piece.size()) {
            out[i - 1] += piece.substr(0, marks);
            piece.erase(0, marks);
            piece.erase(0, std::min(piece.size(), piece.find_first_not_of(' ')));
        }
        if (piece.empty()) {
            const bool after = i > 0 && i - 1 < cuts.size() && cuts[i - 1] != 0;
            const bool before = i + 1 < out.size() && i < cuts.size() && cuts[i] != 0;
            if (before && !after) {
                out[i + 1].erase(0, std::min(out[i + 1].size(), out[i + 1].find_first_not_of(' ')));
                if (!ShareWord(out[i + 1], piece, true)) return {};
            } else if (!after || !ShareWord(out[i - 1], piece, false)) {
                return {};
            }
        }
        // A line that keeps only marks lost its words to a line beside it (♪ / 君の声が).
        const bool cutBefore = i > 0 && i - 1 < cuts.size() && cuts[i - 1] != 0;
        if (i + 1 < out.size() || cutBefore) {
            bool letter = false;
            for (std::size_t at = 0; at < piece.size() && !letter;) {
                const text::Rune r = text::DecodeRune(std::string_view(piece).substr(at));
                letter = text::IsLetter(r.cp) || text::IsDigit(r.cp);
                at += std::max<std::size_t>(1, r.size);
            }
            if (!letter) {
                // The rest of a word that the break cuts comes back to it (ですけれど / も、).
                std::string word;
                if (cutBefore && ShareWord(out[i - 1], word, false)) {
                    piece.insert(0, word);
                } else if (i + 1 < out.size()) {
                    return {};
                }
            }
        }
    }
    return out;
}

}  // namespace hdTrans::internal
