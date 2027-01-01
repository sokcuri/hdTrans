#include "core/word/constructions.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstdint>
#include <iterator>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "core/dict/builtin.h"
#include "core/dict/classes.h"
#include "core/dict/codes.h"
#include "core/output/compose.h"
#include "core/output/korean.h"
#include "core/output/particle.h"
#include "core/output/pieces.h"
#include "core/output/inflect.h"
#include "core/rules/match.h"
#include "core/text/kana.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"
#include "core/tokenizer/classify.h"
#include "core/tokenizer/token.h"
#include "core/word/flush.h"
#include "core/word/util.h"

namespace hdTrans::word {

namespace internal {

namespace {

// Whether the word is only marks that may stand between copies (pause.copy: 、).
bool CopyPause(const Item* it) {
    const std::string_view text = Slice(it->text, it->start, it->length);
    for (std::string_view t = text; !t.empty();) {
        const text::Rune r = text::DecodeRune(t);
        if (!dict::InClassRune(HDTRANS_CLASS("pause.copy"), r.cp)) return false;
        t.remove_prefix(r.size);
    }
    return !text.empty();
}

// Whether the word is only the clipping っ or ッ of mark.clip (だめ|っ|だめっ).
bool ClipWord(const Item* it) {
    const std::string_view text = Slice(it->text, it->start, it->length);
    for (std::string_view t = text; !t.empty();) {
        const text::Rune r = text::DecodeRune(t);
        if (!dict::InClassRune(HDTRANS_CLASS("mark.clip"), r.cp)) return false;
        t.remove_prefix(r.size);
    }
    return !text.empty();
}

// Whether text holds a long mark of mark.long-vowel after its first character (すごーい).
bool LongMarked(std::string_view text) {
    for (std::string_view t = text.substr(text::DecodeRune(text).size); !t.empty();) {
        const text::Rune r = text::DecodeRune(t);
        if (dict::InClassRune(HDTRANS_CLASS("mark.long-vowel"), r.cp)) return true;
        t.remove_prefix(std::max<std::size_t>(r.size, 1));
    }
    return false;
}

// text without the long marks of mark.long-vowel after its first character (すごーい すごい).
std::string Unlengthened(std::string_view text) {
    std::string out;
    for (std::string_view t = text; !t.empty();) {
        const text::Rune r = text::DecodeRune(t);
        const std::string_view c = t.substr(0, std::max<std::size_t>(r.size, 1));
        if (out.empty() || !dict::InClassRune(HDTRANS_CLASS("mark.long-vowel"), r.cp)) out.append(c);
        t.remove_prefix(c.size());
    }
    return out;
}

// Whether a ends its token and the one token between it and the token of b is a run of the
// closing marks of the sound stage (output::IsClosingMark) or of mark.stretch, as after a drawn
// copy (痛いぃ、痛いぃ, 痛いー、痛いー).
bool MarksBetween(const Item* a, const Item* b) {
    if (a->tokenIndex + 2 != b->tokenIndex || !From(a->text, a->start + a->length).empty()) return false;
    const std::string_view t = a->detail->nextText;
    if (t.empty()) return false;
    for (std::string_view r = t; !r.empty();) {
        const text::Rune c = text::DecodeRune(r);
        if (!output::IsClosingMark(c.cp) && !dict::InClassRune(HDTRANS_CLASS("mark.stretch"), c.cp)) return false;
        r.remove_prefix(std::max<std::size_t>(c.size, 1));
    }
    return true;
}

// Whether b goes on the token of a, or comes right after the closing marks after a.
bool SameOrMarked(const Item* a, const Item* b) { return a->tokenIndex == b->tokenIndex || MarksBetween(a, b); }

// The word before it that it repeats: the same text with the same ending, of two
// characters or more, in the same token with nothing, a CopyPause word, or the ClipWord of
// the copy before it and maybe a CopyPause word after that between (いや|いや, 待って、待って,
// だめっ、だめっ); a copy drawn out with long marks of mark.long-vowel is the same (すごい|すごーい),
// and the closing marks after a drawn copy may stand between (痛いぃ、痛いぃ).
const Item* CopyBefore(const Item* it) {
    const Item* p = it->prev;
    const Item* at = it;
    if (p != nullptr && p->tokenIndex == it->tokenIndex && CopyPause(p)) {
        at = p;
        p = p->prev;
    }
    if (p != nullptr && SameOrMarked(p, at) && ClipWord(p)) {
        at = p;
        p = p->prev;
    }
    if (p == nullptr || !SameOrMarked(p, at)) return nullptr;
    const std::string_view text = Slice(it->text, it->start, it->length), before = Slice(p->text, p->start, p->length);
    if (text::RuneCount(text) < 2) return nullptr;
    if (before != text && (!(LongMarked(text) || LongMarked(before)) || Unlengthened(before) != Unlengthened(text))) return nullptr;
    return p;
}

}  // namespace

// A new epoch for the copy-run memo (CopyRunOf) at the start of a RunConstructions call.
void BeginCopyRuns();

// The word after it that repeats it.
const Item* CopyAfter(const Item* it) {
    const Item* n = it->next;
    if (n != nullptr && SameOrMarked(it, n) && ClipWord(n)) n = n->next;
    if (n != nullptr && SameOrMarked(it, n) && CopyPause(n)) n = n->next;
    return n != nullptr && CopyBefore(n) != nullptr ? n : nullptr;
}

namespace {

std::atomic<uint64_t> copyEpochs{0};
thread_local uint64_t copyEpoch = 0;  // of the RunConstructions call running on this thread

// The run of copies from it, forward through CopyAfter or back through CopyBefore: its end and
// the number of steps to it. Within one RunConstructions call each word is walked once: the walk
// stops at a word already walked and leaves its result on every word it passed.
Item::CopyRun CopyRunOf(const Item* it, bool forward) {
    auto step = [forward](const Item* x) { return forward ? CopyAfter(x) : CopyBefore(x); };
    const uint64_t epoch = copyEpoch;
    if (epoch == 0) {
        Item::CopyRun run{0, it, 0};
        while (const Item* n = step(run.end)) {
            run.end = n;
            run.steps++;
        }
        return run;
    }
    thread_local std::vector<const Item*> path;
    path.clear();
    Item::CopyRun run;
    for (const Item* x = it;;) {
        if (const Item::CopyRun& m = x->copyRuns[forward ? 1 : 0]; m.epoch == epoch) {
            run = m;
            break;
        }
        const Item* n = step(x);
        if (n == nullptr) {
            run = {epoch, x, 0};
            x->copyRuns[forward ? 1 : 0] = run;
            break;
        }
        path.push_back(x);
        x = n;
    }
    for (auto p = path.rbegin(); p != path.rend(); ++p) {
        run.steps++;
        (*p)->copyRuns[forward ? 1 : 0] = run;
    }
    return it->copyRuns[forward ? 1 : 0];
}

// The last copy of the run that it starts or goes on.
const Item* LastCopy(const Item* it) { return CopyRunOf(it, true).end; }

}  // namespace

void BeginCopyRuns() { copyEpoch = copyEpochs.fetch_add(1, std::memory_order_relaxed) + 1; }

namespace {

// Whether the copy after it follows it with no pause between, or only its clipping っ
// (いやだいやだ, だめっだめっ, not 好き、好き).
bool CopiedStraight(const Item* it) {
    const Item* n = CopyAfter(it);
    return n != nullptr && (it->next == n || (ClipWord(it->next) && it->next->next == n));
}

// Whether the copies of its run are the last predicate of their sentence: no word after the
// last copy conjugates and writes something, except one that modifies the noun after it
// (見て見て可愛いお菓子).
bool CopiesEnd(const Item* it) {
    for (const Item* n = LastCopy(it)->next; n != nullptr; n = n->next) {
        const Item* after = n->next;
        const bool modifies = after != nullptr && after->selected >= 0 && At(after->Code(after->selected), 0) == '1' &&
                              tokenizer::Class(text::DecodeRune(after->group->surface).cp) != 0;
        if (n->detail->Yougo() && n->selected >= 0 && !n->EntryText(n->selected).empty() && !modifies) return false;
    }
    return true;
}

// Whether the last copy of its run ends in a connective of form 6 (歩いて 걸어, 嬉しくて 기뻐서;
// not an imperative of the ; class, 寝ろ 자라).
bool ConnectiveCopies(const Item* it) {
    const Item* last = LastCopy(it);
    const int from = last->DirectIndex();
    return it->detail->Yougo() && from >= 0 && last->DirectText(from).starts_with("6") &&
           last->DirectCode(from).find(';') == std::string_view::npos;
}

// The first copy of the run that it ends or goes on.
const Item* FirstCopy(const Item* it) { return CopyRunOf(it, false).end; }

// Whether it is a copy of a run of an adjective or an adjectival noun said again whose last
// copy ends bare in い or だ, read 1다 or the exclamative 6 (痛い痛い, いやだいやだ, すごいすごい).
bool PredicateCopies(const Item* it) {
    if (CopyBefore(it) == nullptr && CopyAfter(it) == nullptr) return false;
    if (it->detail->cls != kDetailKeiyo && it->detail->cls != kDetailDakeiyo) return false;
    const Item* last = LastCopy(it);
    const int from = last->DirectIndex();
    if (from < 0) return false;
    // A drawn-out ending is the bare one (すごーい).
    const std::string_view ending = last->DirectSurface();
    const bool drawn = !ending.empty() && dict::InClassRune(HDTRANS_CLASS("kana.drawn-out"), text::DecodeRune(ending).cp);
    const std::string_view plain = drawn ? ending.substr(text::DecodeRune(ending).size) : ending;
    return dict::InClass(HDTRANS_CLASS("ending.copies-bare"), plain) && dict::InClass(HDTRANS_CLASS("ending.copies-plain"), last->DirectText(from));
}

// The text right after the word: the rest of its token, or the text after the token.
std::string_view TextAfter(const Item* it) {
    const std::string_view rest = From(it->text, it->start + it->length);
    return rest.empty() ? it->detail->nextText : rest;
}

// Whether a clipping っ or ッ of mark.clip, or the clipped cry mark of a drawn word that took
// one, follows the word right after it (痛いっ, 熱いぃっ).
bool Clipped(const Item* it) {
    const std::string_view rest = TextAfter(it);
    return dict::InClassRune(HDTRANS_CLASS("mark.clip"), text::DecodeRune(rest).cp) ||
           text::DecodeRune(rest).cp == output::kClippedCryMark;
}

// Whether its run of copies is a cry whatever the words: three copies or more, or a mark of
// mark.cry right after the last copy (寒い寒い寒い, 寒い寒いっ, 寒い寒い！, 寒い寒い……).
bool CriedCopies(const Item* it) {
    const int copies = 1 + CopyRunOf(FirstCopy(it), true).steps;
    if (copies >= 3) return true;
    const std::string_view rest = TextAfter(LastCopy(it));
    const std::string_view mark = rest.substr(0, text::DecodeRune(rest).size);
    const char32_t cp = text::DecodeRune(rest).cp;
    return dict::InClass(HDTRANS_CLASS("mark.cry"), mark) || output::IsDrawnEndMark(cp);
}

// Whether it stands in a thought between the marks of mark.thought-open and mark.thought-close
// （ああ、難しい〜）, or in a word spelled out (逃・が・さ・な・い), which the sound stage puts between
// output::kEmphasisOpen and output::kEmphasisClose, in the text of its line before it.
bool ThoughtOrSpelled(const Item* it) {
    const OpenMarks before = it->w != nullptr ? it->w->OpenMarksAt(it->tokenIndex) : OpenMarks{};
    const OpenMarks open = OpenMarksAfter(Slice(it->text, 0, it->start), before);
    return open.spelled > 0 || open.thought > 0;
}

// Whether it is an い-adjective ending bare in い, read 1다 or the exclamative 6, with a drawn end
// mark of the sound stage right after it (痛いいいいっ, 痛ーい, 熱いいいっ) or a run of mark.stretch
// that ends its utterance, no word or comma after it (暑いー！, 痛い～; not ずるいー、早く); not a
// copula drawn out after an adjectival noun (無事だああああ), nor in a thought or a word spelled
// out (ThoughtOrSpelled), which no one cries.
bool DrawnPredicate(const Item* it) {
    if (it->detail->cls != kDetailKeiyo) return false;
    const int from = it->DirectIndex();
    if (from < 0 || !dict::InClass(HDTRANS_CLASS("ending.copies-bare"), it->DirectSurface()) ||
        !dict::InClass(HDTRANS_CLASS("ending.copies-plain"), it->DirectText(from))) {
        return false;
    }
    // The drawn end marks and mark.stretch after the word, in its token and the next ones, and
    // the text after them: no word, and no comma, before which the phrase goes on (痛いぃ、やめて,
    // ずるいー、早く).
    const auto marked = [](std::string_view t) {
        const text::Rune r = text::DecodeRune(t);
        return output::IsDrawnEndMark(r.cp) || dict::InClassRune(HDTRANS_CLASS("mark.stretch"), r.cp);
    };
    std::string_view after = TextAfter(it);
    bool drawn = false;
    int tok = it->tokenIndex + (From(it->text, it->start + it->length).empty() ? 1 : 0);
    for (int k = 0; k < 3; k++) {
        while (!after.empty() && marked(after)) {
            after.remove_prefix(text::DecodeRune(after).size);
            drawn = true;
        }
        if (!after.empty() || it->w == nullptr || ++tok >= it->w->TokenCount()) break;
        after = it->w->tokens.Raw(static_cast<std::size_t>(tok));
    }
    const text::Rune next = text::DecodeRune(after);
    return drawn && !text::IsLetter(next.cp) && !dict::InClassRune(HDTRANS_CLASS("mark.comma"), next.cp) &&
           !ThoughtOrSpelled(it);
}

bool Exclaimed(Flusher& f, const Item* it) {
    const Item* tail = it;
    while (tail->next != nullptr) tail = tail->next;
    // The mark is the last word of the sentence, or the token after it.
    for (std::size_t j = static_cast<std::size_t>(tail->tokenIndex); j <= static_cast<std::size_t>(tail->tokenIndex) + 1; j++) {
        if (j >= f.w.tokens.size()) break;
        const std::string_view mark = f.w.tokens.Canonical(j);
        if (mark.starts_with("!") || mark.starts_with("?")) return true;
    }
    return false;
}

// Whether s holds only marks of a pause and spaces.
bool OnlyPauses(std::string_view s) {
    while (!s.empty()) {
        std::size_t n = dict::StartsWithMember(HDTRANS_CLASS("mark.pause"), s);
        if (n == 0 && text::IsSpace(text::DecodeRune(s).cp)) n = text::DecodeRune(s).size;
        if (n == 0) return false;
        s.remove_prefix(n);
    }
    return true;
}

// Whether the speech goes on after the item, past pause marks and spaces, within its sentence
// or past a ！ or ？ that ends it inside a quote the next sentence goes on: a word follows that
// is not a closing bracket (……そうだ、ほら, 「……そうだ！　田中さん」; not ……そうだ。 間違いない,
// ……そうだ！ 間違いない outside quotes, 「……そうだ」 or an unclosed 「……そうだ at the end of the text).
bool SpeechGoesOn(Worker& w, const Item* it) {
    const std::string_view rest = From(it->text, it->start + it->length);
    if (!rest.empty() && !OnlyPauses(rest)) return dict::StartsWithMember(HDTRANS_CLASS("mark.close-after-space"), rest) == 0;
    bool exclaimed = false;
    for (int j = it->tokenIndex + 1; j < w.TokenCount(); j++) {
        const int type = w.Tok(j).type;
        if (type == tokenizer::kTypeEnd) return exclaimed && w.QuoteDepth(j) > 0;
        if (type == tokenizer::kTypeNewline) return false;
        if (type == tokenizer::kTypeSentenceEnd || type == tokenizer::kTypeAsciiPunct) {
            const std::string_view mark = w.tokens.Canonical(static_cast<std::size_t>(j));
            if (!mark.starts_with("!") && !mark.starts_with("?")) return false;
            exclaimed = true;
            continue;
        }
        const std::string_view raw = w.tokens.Raw(static_cast<std::size_t>(j));
        if (!OnlyPauses(raw)) {
            return (!exclaimed || w.QuoteDepth(j) > 0) && dict::StartsWithMember(HDTRANS_CLASS("mark.close-after-space"), raw) == 0;
        }
    }
    return false;
}

// Whether only a space parts the word from more of its line.
bool BeforeBlank(Flusher& f, const Item* it) {
    return f.w.settings.blankAhead && it->After() == nullptr && From(it->text, it->start + it->length).empty() &&
           (it->tokenIndex + 1 >= f.w.TokenCount() || f.w.Tok(it->tokenIndex + 1).type == tokenizer::kTypeEnd);
}

bool Narrated(Flusher& f, const Item* it) {
    if (it->InQuote()) return false;
    const Item* tail = it;
    while (tail->next != nullptr) tail = tail->next;
    const auto j = static_cast<std::size_t>(tail->tokenIndex + 1);
    if (j >= f.w.tokens.size()) return false;
    const std::string_view mark = f.w.tokens.Canonical(j);
    return !mark.empty() && text::IsPunct(text::DecodeRune(mark).cp) && f.w.tokens.tokens[j].type == tokenizer::kTypeSymbol;
}

// The quote state at the start of the word, counted from the start of the line (output::QuotesAfter).
output::QuoteState QuoteAt(Flusher& f, const Item* it) { return f.w.QuotesAt(it->tokenIndex, it->text, it->start); }

// Whether the word stands in a quote whose text has no polite, old, written, reading or cited style
// (pipeline::QuoteStyles), as the compose stage gives questions their spoken form there. False without
// the styles (the reference path).
bool PlainQuote(Flusher& f, const Item* it) {
    const Settings& s = f.w.settings;
    if (s.quoteStyles.empty() || it->tokenIndex < 0) return false;
    const output::QuoteState q = QuoteAt(f, it);
    if (q.depth == 0) return false;
    const auto k = static_cast<std::size_t>(q.count);
    return k < s.quoteStyles.size() && (s.quoteStyles[k] & ~output::kCasualSpeech) == 0;
}

// The speech level of the word on a line the speech-level stage writes: the level for the line, or for
// the word's quote on a line of several quotes (spec REG-15); none on other lines.
Settings::LineLevel SpeechLevel(Flusher& f, const Item* it) {
    const Settings& s = f.w.settings;
    Settings::LineLevel level = s.lineLevel;
    if (level != Settings::LineLevel::none && s.quoteLevels.size() >= 2 && it->tokenIndex >= 0) {
        const output::QuoteState q = QuoteAt(f, it);
        if (q.depth > 0 && q.count >= 1) level = s.quoteLevels[std::min(static_cast<std::size_t>(q.count), s.quoteLevels.size()) - 1];
    }
    return level;
}

// Whether the questions of the word's speech are 해체: its speech level (SpeechLevel) is 해체 (REG-2) and
// the line does not speak in an authoritative voice (REG-14); on lines without a level the word stands in
// a plain quote (PlainQuote), whose questions the compose stage writes in 해체 (spec SPC-1).
bool CasualLevel(Flusher& f, const Item* it) {
    if (f.w.settings.lineLevel == Settings::LineLevel::none) return PlainQuote(f, it);
    return SpeechLevel(f, it) == Settings::LineLevel::casual && !f.w.settings.authoritative;
}

// Whether the word's speech level (SpeechLevel) is 해요체 or 합쇼체.
bool PoliteLevel(Flusher& f, const Item* it) {
    const Settings::LineLevel level = SpeechLevel(f, it);
    return level == Settings::LineLevel::polite || level == Settings::LineLevel::formal;
}

struct NamedFeature {
    std::string_view name;
    CxFeature test;
    // How many words away from its own the test reads a candidate, target or ending (what an action
    // changes, CxAtom::reach): 0 for a test of the word's own, kWideReach unless shown otherwise.
    uint8_t reach = kWideReach;
};

// The features a condition names with F. Each is a property of the item at the atom's position.
// Whether the word is an ellipsis or a dash, which ends a sound said on its own (ドキドキ……).
bool EllipsisItem(const Item* it) {
    const std::string_view s = it->group->surface;
    return s.find("…") != std::string_view::npos || s.find("‥") != std::string_view::npos ||
           s.find("―") != std::string_view::npos;
}

// A feature reads the chain and changes nothing: no surface, no link and no selection (the atom values
// RunConstructions keeps for a word, and its surface numbers, rely on it).
constexpr NamedFeature kFeatures[] = {
    {"exists", [](Flusher&, const Item*) { return true; }, 0},
    {"selected", [](Flusher&, const Item* it) { return it->selected >= 0; }, 0},
    {"conjugating", [](Flusher&, const Item* it) { return it->detail->Yougo(); }, 0},
    {"fixed", [](Flusher&, const Item* it) { return it->Fixed(); }, 0},
    {"first", [](Flusher&, const Item* it) { return it->prev == nullptr; }, 0},
    {"last", [](Flusher&, const Item* it) { return it->After() == nullptr; }, 0},
    {"verb", [](Flusher&, const Item* it) { return it->detail->cls == kDetailVerb; }, 0},
    {"boundary", [](Flusher&, const Item* it) { return PauseOrEnd(it); }, 0},
    // The Korean of the next word starts with this word's Korean and a space.
    {"lemma-starts-next",
     [](Flusher& f, const Item* it) {
         const std::string lemma = ItemLemma(f, it, it->selected);
         const Item* n = it->After();
         return !lemma.empty() && n != nullptr && ItemLemma(f, n, n->selected).starts_with(lemma + " ");
     }},
    // The Korean is a doubled mimetic (삐걱삐걱) whose half starts the Korean of a verb after it in its
    // clause (삐걱거리다): the verb already says the sound.
    {"echoed-by-verb",
     [](Flusher& f, const Item* it) {
         if (it->selected < 0) return false;
         const std::string_view ko = it->EntryText(it->selected);
         if (ko.size() < 6 || ko.size() % 2 != 0 || ko.substr(0, ko.size() / 2) != ko.substr(ko.size() / 2)) return false;
         const std::string half(ko.substr(0, ko.size() / 2));
         // Not a sound said on its own before a pause (ドキドキ……心臓が).
         if (const Item* n = it->After(); n != nullptr) {
             for (int j = it->tokenIndex + 1; j < n->tokenIndex; j++) {
                 const std::string_view t = f.w.Tok(j).text;
                 for (const std::string_view mark : {"…", "‥", "―", "、", "。", "！", "？", "!", "?"}) {
                     if (t.find(mark) != std::string_view::npos) return false;
                 }
             }
         }
         int words = 0;
         for (const Item* n = it->After(); n != nullptr && words < 4 && !PauseOrEnd(n) && !EllipsisItem(n);
              n = n->After(), words++) {
             if (n->detail->cls == kDetailVerb && n->selected >= 0 && ItemLemma(f, n, n->selected).starts_with(half)) return true;
         }
         return false;
     }},
    // A question mark follows the word, with only other marks between (ないの!? ないの？).
    {"question-after",
     [](Flusher& f, const Item* it) {
         // From at on in text: 1 for a question mark after marks that draw out or pause, 0 for
         // another rune, -1 for only such marks up to the end (MarksEnd: a long run asks once).
         const auto asks = [&](std::string_view text, std::size_t at) {
             const std::size_t end = MarksEnd(f.w, text, at, "!！…‥〜～~ーっッ");
             if (end >= text.size()) return -1;
             const char32_t r = text::DecodeRune(text.substr(end)).cp;
             return r == U'?' || r == U'？' ? 1 : 0;
         };
         const Item* cur = it;
         for (int n = 0; n < 4 && cur != nullptr; n++) {
             const auto at = static_cast<std::size_t>(cur->start + cur->length);
             const int after = at < cur->text.size() ? asks(cur->text, at) : asks(cur->detail->nextText, 0);
             if (after >= 0) return after == 1;
             cur = cur->After();
             if (cur == nullptr) return false;
             if (const int a = asks(cur->group->surface, 0); a >= 0) return a == 1;
         }
         return false;
     }, 0},
    {"opens-line", [](Flusher& f, const Item* it) { return OpensLine(f.w, it); }, 0},
    // A note of mark.note opens the line: its words are sung (♬「ぼくは あるく」).
    {"sung-line",
     [](Flusher& f, const Item*) {
         return f.w.tokens.size() > 0 && dict::InClassRune(HDTRANS_CLASS("mark.note"), text::DecodeRune(f.w.tokens.Canonical(0)).cp);
     }, 0},
    // Nothing but spaces, ……-like marks and a stutter of the word stands before it on its line (StartsLine).
    {"starts-line", [](Flusher& f, const Item* it) { return StartsLine(f.w, it); }},
    // The line uses the tic ぽい (PoiLine).
    {"poi-line", [](Flusher& f, const Item*) { return f.w.settings.poiTic; }},
    {"after-restart", [](Flusher& f, const Item* it) { return AfterRestart(f.w, it); }},
    // Earlier text on the line takes leave (word.leave-taking): a greeting after it parts.
    {"after-leave-taking", [](Flusher& f, const Item* it) { return AfterLeaveTaking(f.w, it); }},
    // The line holds a cue of humble speech to a superior (speech.humble-cue: ます, 申し上げ, 殿), or one of
    // threat or command (speech.threat-cue: 貴様, せよ, 斬る).
    {"humble-line", [](Flusher& f, const Item*) { return f.w.settings.humbleLine; }},
    {"threat-line", [](Flusher& f, const Item*) { return f.w.settings.threatLine; }},
    // The line holds a set phrase written in 합쇼체 (speech.set-cue: ようこそ 어서 오십시오).
    {"set-line", [](Flusher& f, const Item*) { return f.w.settings.setLine; }},
    {"formal-line", [](Flusher& f, const Item*) { return f.w.settings.formalLine; }},
    // The line speaks of food or drink (word.taste-cue): what お試し asks for is a taste.
    {"taste-line", [](Flusher& f, const Item*) { return f.w.settings.tasteLine != nullptr && f.w.settings.tasteLine->Held(); }},
    // The line holds a mark of old speech that makes a 妾 the speaker (speech.old-self-cue).
    {"old-self-line", [](Flusher& f, const Item*) { return f.w.settings.oldSelfLine; }},
    // The line opens with a word of wonder and a pause (へえ、): what follows is admired, not forbidden.
    {"after-wonder", [](Flusher& f, const Item* it) { return AfterWonder(f.w, it); }},
    // The line before the word ends in a word that answers a call and a mark (はい、, え？): AfterCallReply.
    {"after-call-reply", [](Flusher& f, const Item* it) { return AfterCallReply(f.w, it); }},
    // The same with a word that is no answer and a question mark (え？): AfterCallReply with puzzled.
    {"after-puzzled-question", [](Flusher& f, const Item* it) { return AfterCallReply(f.w, it, true); }},
    // The question before the word on its line asks whether one does the same act (飲んでるの？飲むよ): AnswersAct.
    {"answers-act", [](Flusher& f, const Item* it) { return AnswersAct(f.w, it); }},
    // The question before the word on its line asks how it is with its topic (英語はどうなの？しゃべるよ): AfterHowQuestion.
    {"after-how-question", [](Flusher& f, const Item* it) { return AfterHowQuestion(f.w, it); }},
    // An ellipsis or a dash stands right before the word (……そうだ).
    {"after-pause", [](Flusher&, const Item* it) { return it->AfterPause(false); }, 0},
    {"after-space", [](Flusher& f, const Item* it) {
         return it->start == 0 && it->tokenIndex >= 0 &&
                f.w.tokens[static_cast<std::size_t>(it->tokenIndex)].afterSpace;
     }, 0},
    {"after-blank", [](Flusher& f, const Item* it) {
         if (it->start != 0 || it->tokenIndex <= 0) return false;
         const int type = f.w.Tok(it->tokenIndex - 1).type;
         return type == tokenizer::kTypeAsciiSpace || type == tokenizer::kTypeWideSpace;
     }, 0},
    // Only a space parts the word from more of its line (それだけ　欲しい).
    {"before-blank", [](Flusher& f, const Item* it) { return BeforeBlank(f, it); }, 0},
    // As before-blank, with a call to a person and a question mark after the space (聞きました 先生？).
    {"person-asked-past-space", [](Flusher& f, const Item* it) { return f.w.settings.personAsked && BeforeBlank(f, it); }, 0},
    {"filler", [](Flusher&, const Item* it) {
         return (it->Code(it->selected).starts_with("32") ||
                 (it->detail->cls == kDetailInfo &&
                  dict::InClass(HDTRANS_CLASS("word.pause-filler"), it->group->surface)));
     }, 0},
    {"number", [](Flusher&, const Item* it) { return NumberSurface(it->group->surface); }, 0},
    // The chosen candidate reads the word as a count, as the rule code Nq (三, 三人, 半分, 十日).
    {"count", [](Flusher&, const Item* it) { return it->ReadsCount(it->selected); }},
    {"quote-verb", [](Flusher&, const Item* it) { return QuoteVerbFollows(it); }, 2},
    // A fixed word span that the phrase or sound stage already read (an utterance in brackets).
    {"word-span", [](Flusher& f, const Item* it) { return it->Fixed() && f.w.Span(it->tokenIndex) == tokenizer::kSpanWord; }, 0},
    // Some candidate of the word, chosen or not, is a noun that takes する (gram Hd): 休憩, whose chosen row may lack the code.
    {"suru-noun",
     [](Flusher&, const Item* it) {
         for (int i = 0; it->group != nullptr && i < static_cast<int>(it->group->entries.size()); i++) {
             if (it->GAttr(i).find("Hd") != std::string_view::npos) return true;
         }
         return false;
     }},
    // The sense table read the word as an adjectival noun (senses.tsv, adjective).
    {"adjectival", [](Flusher&, const Item* it) { return it->adjectival; }},
    // The word repeats the word before it (CopyBefore), or the word after it repeats it.
    {"copy", [](Flusher&, const Item* it) { return CopyBefore(it) != nullptr; }},
    {"copied", [](Flusher&, const Item* it) { return CopyAfter(it) != nullptr; }},
    // The word two before it has its text: the A of Aだ Aだって said again (バカだバカだって).
    {"said-again", [](Flusher&, const Item* it) {
         const Item* p = it->prev != nullptr ? it->prev->prev : nullptr;
         return p != nullptr && Slice(p->text, p->start, p->length) == Slice(it->text, it->start, it->length);
     }},
    // The predicate before the word is said again right after it: the 勝つ of 勝つには勝つ, the 抜ける of 抜くに抜けない, or
    // the noun before its する (参加するには参加する).
    {"said-over", [](Flusher&, const Item* it) {
         const Item* p = it->prev;
         const Item* n = it->After();
         if (p == nullptr || n == nullptr || !p->detail->Yougo()) return false;
         const std::string_view again = n->group->surface;
         if (!p->group->surface.empty() && again.starts_with(p->group->surface)) return true;
         return p->prev != nullptr && p->prev->tokenIndex == p->tokenIndex && p->prev->start + p->prev->length == p->start &&
                !again.empty() && p->prev->group->surface == again;
     }, 0},
    // The copy after it follows with no pause (CopiedStraight); the copies are the last
    // predicate of their sentence (CopiesEnd); they end in the connective form 6 (ConnectiveCopies).
    {"copied-straight", [](Flusher&, const Item* it) { return CopiedStraight(it); }},
    {"copies-end", [](Flusher&, const Item* it) { return CopiesEnd(it); }},
    {"connective-copies", [](Flusher&, const Item* it) { return ConnectiveCopies(it); }},
    // The copies are an adjective or adjectival noun whose last copy ends in 1다 or 6
    // (PredicateCopies); the run is a cry (CriedCopies).
    {"predicate-copies", [](Flusher&, const Item* it) { return PredicateCopies(it); }},
    {"cried-copies", [](Flusher&, const Item* it) { return CriedCopies(it); }},
    // The ending of the word starts with a mark of kana.drawn-out (すご|ーい).
    {"drawn-ending",
     [](Flusher&, const Item* it) {
         const int at = it->DirectIndex();
         const std::string_view ending = at >= 0 ? it->DirectSurface() : std::string_view();
         return !ending.empty() && dict::InClassRune(HDTRANS_CLASS("kana.drawn-out"), text::DecodeRune(ending).cp);
     }},
    // An い-adjective in 1다 or 6 drawn out right after it (DrawnPredicate).
    {"drawn-predicate", [](Flusher&, const Item* it) { return DrawnPredicate(it); }},
    // A clipping っ or ッ (mark.clip) follows the word right after it (痛いっ).
    {"clipped", [](Flusher&, const Item* it) { return Clipped(it); }},
    // The last copy of its run is Clipped (だめっ、だめっ; not ないっ、ない、ない).
    {"copies-clipped", [](Flusher&, const Item* it) { return Clipped(LastCopy(it)); }},
    // The sentence of the word ends in ! or ? (an utterance, not a narrated sentence).
    {"exclaimed", [](Flusher& f, const Item* it) { return Exclaimed(f, it); }},
    // The sentence of the word trails off in narration: outside quotes, it ends in an ellipsis
    // (a て form that ends a sentence with a period is a request: え、待って待って。).
    {"narrated", [](Flusher& f, const Item* it) { return Narrated(f, it); }},
    // The word stands outside quotes in a document that writes its speech in 「」: narration.
    {"narration", [](Flusher& f, const Item* it) { return f.w.settings.narrated && !it->InQuote(); }},
    // The word stands inside 「」 or 『』 (Item::InQuote).
    {"quoted", [](Flusher&, const Item* it) { return it->InQuote(); }, 0},
    // The questions of the word's speech are 해체 (CasualLevel).
    {"casual-level", CasualLevel},
    // The word's speech is 해요체 or 합쇼체 (PoliteLevel).
    {"polite-level", PoliteLevel},
    // The word's speech is 합쇼체: the speech-level stage keeps the line formal (spec REG-4).
    {"formal-level", [](Flusher& f, const Item* it) { return SpeechLevel(f, it) == Settings::LineLevel::formal; }},
    // The line is one the speech-level stage writes in 해체 from a plain end of the source (cue key casual), not a
    // line with no cue (spec REG-2).
    {"casual-cue",
     [](Flusher& f, const Item* it) { return f.w.settings.casualCue && SpeechLevel(f, it) == Settings::LineLevel::casual; }},
    // The line is a line of prose fiction that the speech-level stage writes (spec REG-20).
    {"prose", [](Flusher& f, const Item*) { return f.w.settings.lineLevel != Settings::LineLevel::none && f.w.settings.prose; }},
    // A digit ends the text before the word in its token (3から).
    {"after-digit", [](Flusher&, const Item* it) { return text::IsDigit(DecodeLastRune(Slice(it->text, 0, it->start)).cp); }},
    // The selected candidate has a sem code of a person, an animal or a god (Person).
    {"person", [](Flusher&, const Item* it) { return Person(it->Attr(it->selected)); }, 0},
    // The surface has a kanji and the name layer has it as a person's name (美咲, read as a town in
    // the base dictionary).
    {"person-name",
     [](Flusher& f, const Item* it) {
         const std::string_view s = it->group->surface;
         bool kanji = false;
         for (std::string_view t = s; !t.empty() && !kanji;) {
             const text::Rune r = text::DecodeRune(t);
             kanji = text::IsKanji(r.cp);
             t.remove_prefix(std::max<std::size_t>(r.size, 1));
         }
         if (!kanji) return false;
         const std::vector<dict::Record> names = f.w.snapshot.NameRecords(s);
         return std::any_of(names.begin(), names.end(), [](const dict::Record& r) { return r.codes->sem.HasPrefix("QPN"); });
     }, 0},
    // The verb was analysed as a causative.
    {"causative", [](Flusher&, const Item* it) {
         return it->detail->record == 2 ||
                (it->detail->syntheticCausative && it->detail->voice == Voice::Potential);
     }, 0},
    // The verb was analysed as a passive that no Korean passive word has taken over yet (撫でられ).
    {"passive", [](Flusher&, const Item* it) { return it->DetailRecord() == 1 && !it->lexical; }, 0},
    // A dictionary word that is the passive of a dictionary verb (書かれ, 使われ, 見られ; PassiveBaseVerb).
    {"lexical-passive", [](Flusher& f, const Item* it) { return !PassiveBaseVerb(f, it->group->surface).empty(); }, 0},
    // The verb was analysed as a causative-passive (待たされ, 読ませられ).
    {"causative-passive", [](Flusher&, const Item* it) {
         return it->DetailRecord() == 5 && it->detail->voice != Voice::Potential;
     }, 0},
    // The (ら)れ of the verb reads as the respectful form (DecideVoice: 確認されますか).
    {"respectful", [](Flusher&, const Item* it) { return it->detail->Yougo() && it->detail->voice == Voice::Respectful; }},
    // The word starts where the word before it ends: in the same token, or at the start of the next
    // token when the word before ends its token.
    {"touches-prev",
     [](Flusher&, const Item* it) {
         const Item* p = it->prev;
         if (p == nullptr) return false;
         const int end = p->start + p->length;
         return (it->tokenIndex == p->tokenIndex && it->start == end) ||
                (it->tokenIndex == p->tokenIndex + 1 && end == static_cast<int>(p->text.size()) && it->start == 0);
     }, 0},
    // The surface starts with a letter or a digit (Unicode L or Nd).
    {"alnum-start",
     [](Flusher&, const Item* it) {
         const char32_t r = text::DecodeRune(it->group->surface).cp;
         return text::IsLetter(r) || text::IsDigit(r);
     }, 0},
    // The surface holds a kanji other than 々.
    {"kanji",
     [](Flusher&, const Item* it) {
         for (std::string_view t = it->group->surface; !t.empty();) {
             const text::Rune r = text::DecodeRune(t);
             if (text::IsKanji(r.cp) && r.cp != U'々') return true;
             t.remove_prefix(std::max<std::size_t>(r.size, 1));
         }
         return false;
     }},
    // The surface is katakana only, with ー (KatakanaSurface).
    {"katakana", [](Flusher&, const Item* it) { return KatakanaSurface(it->group->surface); }},
    // The Korean of the selected candidate is empty or spaces.
    {"blank", [](Flusher&, const Item* it) { return TrimSpace(it->EntryText(it->selected)).empty(); }, 0},
    // The Korean lemma of the selected candidate ends in a final consonant (어떤 것, 책).
    {"final-consonant",
     [](Flusher& f, const Item* it) {
         const char c = output::ParticleClass(ItemLemma(f, it, it->selected));
         return c == 'c' || c == 'l';
     }},
    // The Korean of the selected candidate is in a copula family (큰일$AH@, output::CopulaTarget).
    {"copula-target", [](Flusher& f, const Item* it) { return output::CopulaTarget(it->EntryText(it->selected), f.families); }, 0},
    // The word is a みたい that can follow a clause (Item::MitaiLike).
    {"mitai-like", [](Flusher&, const Item* it) { return it->MitaiLike(); }},
    // A contrast goes on after the stem: ではないが (ContrastFollows).
    {"contrast", [](Flusher&, const Item* it) { return ContrastFollows(it); }},
    // The item ends the utterance or the quote (QuoteEnd); UtteranceEnd also passes over a comma,
    // a dash or a small つ.
    {"quote-end", [](Flusher& f, const Item* it) { return QuoteEnd(f.w, it); }, 0},
    // A full stop (。, ．, . as the canonical token) follows the word right after it, in its token or as the
    // next token.
    {"period-after",
     [](Flusher& f, const Item* it) {
         std::string_view rest = From(it->text, it->start + it->length);
         const auto next = static_cast<std::size_t>(it->tokenIndex + 1);
         if (rest.empty() && it->tokenIndex >= 0 && next < f.w.tokens.size()) rest = f.w.tokens.Canonical(next);
         return !rest.empty() && RuneIn(text::DecodeRune(rest).cp, "。．.");
     }},
    // Periods in a row follow the word and end the line or the quote (..., 。。。, ．．．, . . .): an ellipsis that trails off.
    {"period-run-end", [](Flusher& f, const Item* it) { return PeriodRunEnd(f.w, it); }},
    // An ellipsis or a dash of mark.pause, or two ・ (· in the canonical text), follows the word (失礼な・・・, 生意気な…).
    {"pause-after",
     [](Flusher& f, const Item* it) {
         std::string_view rest = From(it->text, it->start + it->length);
         const auto next = static_cast<std::size_t>(it->tokenIndex + 1);
         if (rest.empty() && it->tokenIndex >= 0 && next < f.w.tokens.size()) rest = f.w.tokens.Canonical(next);
         if (rest.empty()) rest = it->detail->nextText;
         const std::size_t size = text::DecodeRune(rest).size;
         return size != 0 && (dict::InClass(HDTRANS_CLASS("mark.pause"), rest.substr(0, size)) || rest.starts_with("・・") ||
                                rest.starts_with("··"));
     }},
    {"utterance-end", [](Flusher& f, const Item* it) { return UtteranceEnd(f.w, it); }},
    // More words follow on the line past the end of the sentence (SpeechGoesOn).
    {"speech-goes-on", [](Flusher& f, const Item* it) { return SpeechGoesOn(f.w, it); }},
    // The item ends its sentence: the end of the utterance, or ！？!? after it (SentenceEnd).
    {"sentence-end", [](Flusher& f, const Item* it) { return SentenceEnd(f.w, it); }, 0},
    // A verb follows in the sentence, not an auxiliary of the て form (PredicateFollows).
    {"predicate-follows", [](Flusher&, const Item* it) { return PredicateFollows(it); }},
    // The verb was analysed with no passive, potential or causative.
    {"plain-voice", [](Flusher&, const Item* it) { return it->detail->record == 0; }},
    // A noun that the word describes follows it in its token (DescribedNoun).
    {"described-noun", [](Flusher& f, const Item* it) { return DescribedNoun(f.w, it); }},
    // The Korean lemmas of the word and the word after it make a compound verb of
    // ko-verb.compound-motion (流れていく 흐르다 + 가다 흘러가다).
    {"motion-compound",
     [](Flusher& f, const Item* it) {
         const Item* n = it->After();
         return it->selected >= 0 && n != nullptr && n->selected >= 0 &&
                output::CompoundMotion(ItemLemma(f, it, it->selected), ItemLemma(f, n, n->selected),
                                       At(it->Code(it->selected), 1) < '3' || At(it->Code(it->selected), 1) > '6');
     }},
    // The Korean lemma is one of ko-verb.holding or a phrase that ends in one (이를 악물다).
    {"holding-verb",
     [](Flusher& f, const Item* it) {
         const std::string lemma = ItemLemma(f, it, it->selected);
         return std::ranges::any_of(dict::ClassMembers(HDTRANS_CLASS("ko-verb.holding")), [&](std::string_view v) {
             return lemma == v || (lemma.ends_with(v) && std::string_view(lemma).substr(0, lemma.size() - v.size()).ends_with(" "));
         });
     }},
    // The surface holds a hiragana.
    {"hiragana",
     [](Flusher&, const Item* it) {
         for (std::string_view t = it->group->surface; !t.empty();) {
             const text::Rune r = text::DecodeRune(t);
             if (tokenizer::ClassFlags(r.cp, 2) == tokenizer::kClassHiragana) return true;
             t.remove_prefix(r.size);
         }
         return false;
     }, 0},
    // The conjugation of a verb in the potential (潜れる, 使える).
    {"potential", [](Flusher&, const Item* it) {
         return it->DetailRecord() == 4 ||
                (it->detail->syntheticCausative && it->detail->voice == Voice::Potential);
     }, 0},
    // The Korean of the chosen candidate is an adjective or 있다, 없다 (배고프다, 효과가 있다): a
    // marker of an adjective family, of a family whose declarative is bare, or a stem that ends like
    // an adjective of ko-adjective.stem-end.
    {"ko-state",
     [](Flusher&, const Item* it) {
         namespace oi = output::internal;
         const std::string_view t = it->EntryText(it->selected);
         if (t.size() < 4 || t.back() != '@') return false;
         const oi::KoreanFamily* k = oi::FindKoreanFamily(t.substr(t.size() - 4));
         if (k == nullptr) return false;
         if (k->partOfSpeech == oi::KoreanPartOfSpeech::Adjective || k->inflectionClass == oi::InflectionClass::Existential ||
             (k->flags & oi::kBareDeclarative) != 0) {
             return true;
         }
         const std::string stem = std::string(t.substr(0, t.size() - 4)) + std::string(k->stem);
         return dict::EndsWithMember(HDTRANS_CLASS("ko-adjective.stem-end"), stem) > 0;
     }},
    // The Korean of the chosen candidate is an adjective (배고프다, 생생하다) or ends like one of ko-adjective.stem-end, not
    // 있다, 없다 or a verb.
    {"ko-adjective",
     [](Flusher&, const Item* it) {
         namespace oi = output::internal;
         const std::string_view t = it->EntryText(it->selected);
         if (t.size() < 4 || t.back() != '@') return false;
         const oi::KoreanFamily* k = oi::FindKoreanFamily(t.substr(t.size() - 4));
         if (k == nullptr) return false;
         if (k->partOfSpeech == oi::KoreanPartOfSpeech::Adjective) return true;
         const std::string stem = std::string(t.substr(0, t.size() - 4)) + std::string(k->stem);
         return dict::EndsWithMember(HDTRANS_CLASS("ko-adjective.stem-end"), stem) > 0;
     }},
    // A mark of mark.lengthening, or the lengthen or drawn mark that stands for one, is right after the
    // word (思うなぁ, 思うなー).
    {"lengthened",
     [](Flusher&, const Item* it) {
         const std::string_view rest = TextAfter(it);
         const text::Rune r = text::DecodeRune(rest);
         return r.cp == output::kLengthenMark || r.cp == output::kDrawnMark ||
                dict::InClassRune(HDTRANS_CLASS("mark.lengthening"), r.cp);
     }},
    // A vowel kana of mark.drawn follows the word (燃えるねぇ, 言うねェ).
    {"drawn",
     [](Flusher&, const Item* it) {
         std::string_view rest = From(it->text, it->start + it->length);
         if (rest.empty()) rest = it->detail->nextText;
         return dict::InClassRune(HDTRANS_CLASS("mark.drawn"), text::DecodeRune(rest).cp);
     }},
    // The text ends after the word, or a closing bracket or an exclamation mark follows it: a line
    // of speech ends there (授けよう」, 渡そう！), not a sentence of narration in 。.
    // Only final particles and sentence marks stand between the word and the closing bracket or the
    // end of the line (行くし」, 行くしね」, 行くし。」), no further sentence and no trailing ellipsis.
    {"speech-ends",
     [](Flusher& f, const Item* it) {
         // From at on in t: 1 for a closing bracket after final particles and sentence marks, -1
         // for another rune, 0 for only those up to the end (MarksEnd: a long run asks once).
         // A full stop or an exclamation mark among the marks ends the sentence of the word even where another
         // sentence of the same speech follows (気にしてないし。全然…, spec GRM-3770).
         bool stopped = false;
         const auto trailing = [&](std::string_view t, std::size_t at) {
             // A trailing ellipsis leaves the list open (待ってられないし……」), so it goes on.
             const std::size_t end = MarksEnd(f.w, t, at, "。．！!.ーねさなよっ〜~ 　");
             const std::string_view run = t.substr(std::min(at, t.size()), std::min(end, t.size()) - std::min(at, std::min(end, t.size())));
             // (the token text writes 。 as .)
             for (const std::string_view stop : {"。", "．", "！", "!", "."}) {
                 if (run.find(stop) != std::string_view::npos) stopped = true;
             }
             if (end >= t.size()) return 0;
             if (RuneIn(text::DecodeRune(t.substr(end)).cp, "」』）)")) return 1;
             if (!stopped) return -1;
             // The next sentence that adds to it (それに, それから, あと, しかも) goes on with the list.
             const std::string_view next = t.substr(end);
             for (const std::string_view more : {"それに", "それから", "それと", "あと", "しかも", "おまけに", "さらに", "加えて", "それで", "だから"}) {
                 if (next.starts_with(more)) return -1;
             }
             return 2;
         };
         // The chain ends at the sentence; the tokens after it go on to the end of the line.
         int state = trailing(it->text, static_cast<std::size_t>(it->start + it->length));
         int t = it->tokenIndex + 1;
         for (; state == 0 && t < f.w.TokenCount(); t++) state = trailing(f.w.Tok(t).text, 0);
         if (state != 2) return state >= 0;
         // Only a verb ends its sentence there (気にしてないし。); a noun or an adjective with し before another
         // sentence of the same speech still lists (茶髪だし。, 子供っぽいし。; spec GRM-3770).
         // The ない or たい of a verb counts with it (怒ってないし。, いないし。).
         const bool verbal = it->detail->cls == kDetailVerb || it->group->surface == "いな" ||
                             (it->prev != nullptr && it->prev->detail->cls == kDetailVerb &&
                              (it->group->surface == "な" || it->group->surface == "た"));
         if (!verbal) return false;
         // After the full stop the speech goes on with more of a list: a later し that goes on (高いし、, 大変だし……)
         // or a speech that trails off in an ellipsis (分からないが……」) keeps the し a link.
         std::string rest;
         for (int u = std::max(t - 1, it->tokenIndex + 1); u < f.w.TokenCount(); u++) {
             const std::string_view x = f.w.Tok(u).text;
             const std::size_t close = std::min(x.find("」"), x.find("』"));
             rest += std::string(x.substr(0, close));
             if (close != std::string_view::npos) break;
         }
         for (const std::string_view more : {"し、", "し,", "し…", "し‥"}) {
             if (rest.find(more) != std::string::npos) return false;
         }
         while (!rest.empty() && (rest.back() == ' ')) rest.pop_back();
         return !(rest.ends_with("…") || rest.ends_with("‥") || rest.ends_with("...") || rest.ends_with("、"));
     }},
    // An earlier predicate in the same quotation already lists a reason in し (痛いし眠いし,
    // わかりやすいし間違えないし, めがねだし、陰キャだし).
    {"after-listed-shi",
     [](Flusher&, const Item* it) {
         for (const Item* x = it->prev; x != nullptr; x = x->prev) {
             std::string_view s = x->group->surface;
             if (s == "「" || s == "『" || s.ends_with("「") || s.ends_with("『")) return false;
             // A full stop or an exclamation mark closes the earlier sentence: its し lists nothing with this one.
             if (s.ends_with("。") || s.ends_with("！") || s.ends_with("!") || s == ".") return false;
             if (s.ends_with("、")) s.remove_suffix(std::string_view("、").size());
             std::string_view d = x->DirectIndex() >= 0 ? x->DirectSurface() : std::string_view();
             if (d.ends_with("、")) d.remove_suffix(std::string_view("、").size());
             if (d.ends_with("し") || s.ends_with("だし") || s.ends_with("ですし") || s.ends_with("だったし") || s.ends_with("でしたし")) {
                 return true;
             }
         }
         return false;
     }},
    {"speech-close",
     [](Flusher&, const Item* it) {
         const std::string_view rest = TextAfter(it);
         return rest.empty() || RuneIn(text::DecodeRune(rest).cp, "！!」』）)≫》】〉＞");
     }},
    // An exclamation mark of mark.exclaim is one of the two characters after the word
    // (待ち伏せますか！, ますか？！, ますかっ！).
    {"exclaim-after",
     [](Flusher&, const Item* it) {
         std::string_view rest = From(it->text, it->start + it->length);
         if (rest.empty()) rest = it->detail->nextText;
         for (int n = 0; n < 2 && !rest.empty(); n++) {
             const std::size_t size = text::DecodeRune(rest).size;
             if (size == 0) break;
             if (dict::InClass(HDTRANS_CLASS("mark.exclaim"), rest.substr(0, size))) return true;
             rest.remove_prefix(size);
         }
         return false;
     }},
    // The text after the word, past white space, starts with one of mark.prompt-follow, which shows
    // a question as a prompt on screen: a quoting と, a closing 》 or the answers (開始しますか？という,
    // はい／いいえ, （はい／いいえ）), or holds one of the answers of mark.prompt-answer (乗るやめる).
    {"prompt-after",
     [](Flusher&, const Item* it) {
         std::string_view rest = From(it->text, it->start + it->length);
         if (rest.empty()) rest = it->detail->nextText;
         rest = TrimSpace(rest);
         return dict::StartsWithMember(HDTRANS_CLASS("mark.prompt-follow"), rest) > 0 ||
                std::ranges::any_of(dict::ClassMembers(HDTRANS_CLASS("mark.prompt-answer")),
                                    [&](std::string_view m) { return rest.find(m) != std::string_view::npos; });
     }},
};

struct FieldSpelling {
    char letter;
    CxField field;
};

constexpr FieldSpelling kFields[] = {
    {'S', CxField::Surface}, {'L', CxField::Lemma},         {'D', CxField::Target},
    {'P', CxField::Part},    {'A', CxField::Sem},           {'K', CxField::Class},
    {'U', CxField::EndingSurface}, {'Y', CxField::EndingTarget}, {'B', CxField::Word},
    {'I', CxField::Text},    {'H', CxField::Head},          {'F', CxField::Feature},
    {'C', CxField::Candidate}, {'G', CxField::Gram},        {'O', CxField::FirstWord},
    {'T', CxField::Tail},
};

bool SetField(CxField field) {
    return field == CxField::Surface || field == CxField::Lemma || field == CxField::Target ||
           field == CxField::EndingSurface || field == CxField::EndingTarget || field == CxField::Text ||
           field == CxField::Head || field == CxField::Word || field == CxField::Candidate || field == CxField::FirstWord ||
           field == CxField::Tail;
}

// The atoms of a table by their value.
using AtomsByValue = std::unordered_map<std::string, std::vector<uint32_t>>;

// The nodes of one condition appended to a table, and its atoms that the table lacks.
class CxSink final : public rules::BodySink {
public:
    CxSink(ConstructionTable& t, AtomsByValue& atoms) : t_(t), atoms_(atoms) {}

    std::size_t List(rules::BodyKind kind, int count) override {
        t_.nodes.push_back({kind, false, static_cast<uint32_t>(count), 0});
        return t_.nodes.size() - 1;
    }

    void End(std::size_t list) override { t_.nodes[list].end = static_cast<uint32_t>(t_.nodes.size()); }

    bool Atom(char letter, int8_t delta, std::string_view op, std::string_view arg, rules::Tokens& tokens) override {
        CxAtom a;
        a.delta = delta;
        const FieldSpelling* field = nullptr;
        for (const FieldSpelling& s : kFields) {
            if (s.letter == letter) field = &s;
        }
        if (field == nullptr) return tokens.Fail("unknown field");
        a.field = field->field;
        if (op != "==" && op != "!=") return tokens.Fail("unknown operator");
        a.negated = op == "!=";
        if (arg[0] == '@') {
            std::string_view name = arg.substr(1);
            if (!SetField(a.field)) return tokens.Fail("this field takes no word class");
            a.match = CxMatch::Member;
            if (name.starts_with('L') || name.starts_with('R')) {
                if (a.field == CxField::Word) return tokens.Fail("B takes a whole word class");
                a.match = name[0] == 'L' ? CxMatch::MemberStart : CxMatch::MemberEnd;
                name.remove_prefix(1);
            }
            a.set = dict::internal::FindClass(dict::internal::BuiltinClasses(), name, dict::internal::ClassHash(name));
            if (a.set == nullptr) return tokens.Fail("no such word class");
        } else {
            const char* error = nullptr;
            std::string raw;
            if (!rules::AppendLiteral(arg, raw, error)) return tokens.Fail(error);
            if (a.field == CxField::Part) raw = dict::PartPatternOf('P', raw);
            if (a.field == CxField::Feature) {
                for (const NamedFeature& n : kFeatures) {
                    if (n.name == raw) {
                        a.feature = n.test;
                        a.reach = n.reach;
                    }
                }
                if (a.feature == nullptr) return tokens.Fail("no such feature");
                a.match = CxMatch::Feature;
            }
            if (a.field == CxField::Class && raw.size() != 1) return tokens.Fail("K takes one letter");
            if (a.field == CxField::Gram && (raw.empty() || raw.size() % 2 != 0)) return tokens.Fail("G takes two-letter codes");
            // Qw reads whether a question word comes before the word in its sentence.
            for (std::size_t off = 0; a.field == CxField::Gram && off < raw.size(); off += 2) {
                if (std::string_view(raw).substr(off, 2) == "Qw") a.reach = kWideReach;
            }
            a.value = std::move(raw);
        }
        std::vector<uint32_t>& alike = atoms_[a.value];
        const auto found = std::ranges::find_if(alike, [&](uint32_t n) { return t_.atoms[n] == a; });
        const uint32_t number = found != alike.end() ? *found : static_cast<uint32_t>(t_.atoms.size());
        if (found == alike.end()) {
            alike.push_back(number);
            t_.atoms.push_back(std::move(a));
        }
        t_.nodes.push_back({rules::BodyKind::Or, true, number, 0});
        t_.nodes.back().end = static_cast<uint32_t>(t_.nodes.size());
        return true;
    }

private:
    ConstructionTable& t_;
    AtomsByValue& atoms_;
};

std::string_view Chomp(std::string_view line) {
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.remove_suffix(1);
    return line;
}

std::vector<std::string_view> SplitTabs(std::string_view s) {
    std::vector<std::string_view> out;
    for (;;) {
        const std::size_t tab = s.find('\t');
        out.push_back(s.substr(0, tab));
        if (tab == std::string_view::npos) return out;
        s.remove_prefix(tab + 1);
    }
}

bool FamilyName(std::string_view s) {
    if (s.empty() || s[0] < 'a' || s[0] > 'z') return false;
    return std::ranges::all_of(s, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

bool ParseActions(std::string_view text, const std::vector<CxMap>& maps, std::vector<CxAction>& out, const char*& error) {
    constexpr std::pair<std::string_view, CxVerb> kVerbs[] = {
        {"select-lemma", CxVerb::SelectLemma},
        {"select-target", CxVerb::SelectTarget},
        {"take-target", CxVerb::TakeTarget},
        {"set-target", CxVerb::SetTarget},
        {"append-target", CxVerb::AppendTarget},
        {"prepend-target", CxVerb::PrependTarget},
        {"set-ending", CxVerb::SetEnding},
        {"replace-head", CxVerb::ReplaceHead},
        {"replace-ending-head", CxVerb::ReplaceEndingHead},
        {"replace-ending-tail", CxVerb::ReplaceEndingTail},
        {"map-ending-tail", CxVerb::MapEndingTail},
        {"map-target-tail", CxVerb::MapTargetTail},
        {"map-lemma", CxVerb::MapLemma},
        {"map-target", CxVerb::MapTarget},
        {"select-map", CxVerb::SelectMap},
        {"set-verb", CxVerb::SetVerb},
        {"set-verb-from", CxVerb::SetVerbFrom},
        {"copy-ending", CxVerb::CopyEnding},
        {"copy-word", CxVerb::CopyWord},
        {"set-sound", CxVerb::SetSound},
        {"set-active", CxVerb::SetActive},
        {"clip-ending", CxVerb::ClipEnding},
        {"set-base-verb", CxVerb::SetBaseVerb},
        {"draw-ending", CxVerb::DrawEnding},
        {"take-prev-target", CxVerb::TakePrevTarget},
    };
    rules::Tokens tokens(text);
    while (!tokens.AtEnd()) {
        std::string_view word, literal;
        if (!tokens.Next(word)) break;
        CxAction a;
        const std::size_t at = word.find('@');
        const std::string_view verb = word.substr(0, at);
        std::string_view position = at == std::string_view::npos ? std::string_view() : word.substr(at + 1);
        a.scanned = position.starts_with("scan");
        if (a.scanned) position.remove_prefix(std::string_view("scan").size());
        if (at != std::string_view::npos && !position.empty() && !rules::ParseDelta(position, a.delta)) {
            tokens.Fail("bad action position");
            break;
        }
        if (at != std::string_view::npos && position.empty() && !a.scanned) {
            tokens.Fail("bad action position");
            break;
        }
        bool known = false;
        for (const auto& [name, v] : kVerbs) {
            if (name == verb) {
                a.verb = v;
                known = true;
            }
        }
        if (!known) {
            tokens.Fail("unknown action");
            break;
        }
        if (a.verb == CxVerb::MapLemma || a.verb == CxVerb::MapTarget || a.verb == CxVerb::SelectMap ||
            a.verb == CxVerb::MapEndingTail || a.verb == CxVerb::MapTargetTail) {
            if (!tokens.Next(literal) || !literal.starts_with('@')) {
                tokens.Fail("a map action takes @MAP");
                break;
            }
            const auto map = std::ranges::find(maps, literal.substr(1), &CxMap::name);
            if (map == maps.end()) {
                tokens.Fail("no such map");
                break;
            }
            a.map = static_cast<int>(map - maps.begin());
            out.push_back(std::move(a));
            continue;
        }
        const char* bad = nullptr;
        if (a.verb == CxVerb::CopyEnding || a.verb == CxVerb::CopyWord || a.verb == CxVerb::SetSound ||
            a.verb == CxVerb::SetActive || a.verb == CxVerb::ClipEnding ||
            a.verb == CxVerb::SetBaseVerb || a.verb == CxVerb::DrawEnding || a.verb == CxVerb::TakePrevTarget) {
            out.push_back(std::move(a));
            continue;
        }
        if (!tokens.Next(literal) || !rules::AppendLiteral(literal, a.value, bad)) {
            tokens.Fail(bad != nullptr ? bad : "an action takes a string literal");
            break;
        }
        if ((a.verb == CxVerb::ReplaceHead || a.verb == CxVerb::ReplaceEndingHead || a.verb == CxVerb::ReplaceEndingTail ||
             a.verb == CxVerb::SetVerbFrom) &&
            (!tokens.Next(literal) || !rules::AppendLiteral(literal, a.with, bad))) {
            tokens.Fail(bad != nullptr ? bad : "a replace action takes the old and the new text");
            break;
        }
        out.push_back(std::move(a));
    }
    error = tokens.error;
    if (error == nullptr && out.empty()) error = "no action";
    return error == nullptr;
}

// Adds to keys the surfaces one of which the word must have for the condition at node i to hold;
// false when it needs none: an atom S+0== with an exact surface or a class, a list && or & with
// such an operand (the one with the fewest), or a list || of such operands only.
bool SurfaceKeys(const ConstructionTable& t, uint32_t i, std::vector<std::string_view>& keys) {
    const CxNode& n = t.nodes[i];
    if (n.atom) {
        const CxAtom& a = t.atoms[n.count];
        if (a.field != CxField::Surface || a.delta != 0 || a.negated) return false;
        if (a.match == CxMatch::Member) {
            keys.insert(keys.end(), a.set->members.begin(), a.set->members.end());
            return true;
        }
        if (a.match != CxMatch::Literal) return false;
        const std::string_view v = a.value;
        if (v.starts_with("99")) {
            keys.push_back(v.substr(2));
            return true;
        }
        for (const std::string_view marker : {"L", "R", "11", "22", "00"}) {
            if (v.starts_with(marker)) return false;
        }
        if (v.size() > 1 && v[0] == '~') return false;
        keys.push_back(v);
        return true;
    }
    if (n.kind != rules::BodyKind::Or && n.kind != rules::BodyKind::And && n.kind != rules::BodyKind::AndAll) return false;
    bool found = false;
    std::vector<std::string_view> best, own;
    uint32_t child = i + 1;
    for (uint32_t k = 0; k < n.count; k++, child = t.nodes[child].end) {
        own.clear();
        const bool has = SurfaceKeys(t, child, own);
        if (n.kind == rules::BodyKind::Or) {
            if (!has) return false;
            best.insert(best.end(), own.begin(), own.end());
            found = true;
        } else if (has && (!found || own.size() < best.size())) {
            best = own;
            found = true;
        }
    }
    if (found) keys.insert(keys.end(), best.begin(), best.end());
    return found;
}

// The number of surface key among the surfaces of t, numbering it when it is new.
uint32_t SurfaceNumber(ConstructionTable& t, std::string_view key) {
    if (const auto found = t.surfaces.find(key); found != t.surfaces.end()) return found->second;
    const auto number = static_cast<uint32_t>(t.surfaces.size());
    t.surfaces.emplace(std::string(key), number);
    return number;
}

// Fills the surface index of family c.
void IndexFamily(ConstructionTable& t, CxFamily& c) {
    if (std::vector<std::string_view> guard; c.guard != kNoGuard && SurfaceKeys(t, c.guard, guard)) {
        c.guardKeyed = true;
        for (const std::string_view key : guard) c.guardSurfaces.push_back(SurfaceNumber(t, key));
        std::ranges::sort(c.guardSurfaces);
        const auto [first, last] = std::ranges::unique(c.guardSurfaces);
        c.guardSurfaces.erase(first, last);
    }
    std::vector<std::vector<std::string_view>> keys(c.rows.size());
    std::vector<bool> keyed(c.rows.size());
    for (std::size_t k = 0; k < c.rows.size(); k++) {
        keyed[k] = SurfaceKeys(t, t.rows[static_cast<std::size_t>(c.rows[k])].root, keys[k]);
        if (!keyed[k]) c.open.push_back(c.rows[k]);
        c.indexed = c.indexed || keyed[k];
    }
    for (std::size_t k = 0; k < c.rows.size(); k++) {
        for (const std::string_view key : keys[k]) {
            const uint32_t number = SurfaceNumber(t, key);
            if (std::ranges::any_of(c.bySurface, [&](const auto& e) { return e.first == number; })) continue;
            std::vector<int>& rows = c.bySurface.emplace_back(number, std::vector<int>()).second;
            for (std::size_t j = 0; j < c.rows.size(); j++) {
                if (!keyed[j] || std::ranges::find(keys[j], key) != keys[j].end()) rows.push_back(c.rows[j]);
            }
        }
    }
    std::ranges::sort(c.bySurface, {}, [](const auto& e) { return e.first; });
}

// Adds to out the atoms the condition at node i needs to hold: itself, or the operands of an &&
// or &&n, nested ones too.
void NeededAtoms(const ConstructionTable& t, uint32_t i, std::vector<uint32_t>& out) {
    const CxNode& n = t.nodes[i];
    if (n.atom) {
        out.push_back(n.count);
        return;
    }
    if (n.kind != rules::BodyKind::And && n.kind != rules::BodyKind::AndAll) return;
    uint32_t child = i + 1;
    for (uint32_t k = 0; k < n.count; k++, child = t.nodes[child].end) NeededAtoms(t, child, out);
}

// Fills the atoms all rows of family c need, in the order of its first row.
void ShareAtoms(const ConstructionTable& t, CxFamily& c) {
    if (c.rows.empty()) return;
    std::vector<uint32_t> shared, needed;
    NeededAtoms(t, t.rows[static_cast<std::size_t>(c.rows.front())].root, shared);
    const auto in = [](const std::vector<uint32_t>& atoms, uint32_t a) { return std::ranges::find(atoms, a) != atoms.end(); };
    for (std::size_t k = 1; k < c.rows.size() && !shared.empty(); k++) {
        needed.clear();
        NeededAtoms(t, t.rows[static_cast<std::size_t>(c.rows[k])].root, needed);
        std::erase_if(shared, [&](uint32_t a) { return !in(needed, a); });
    }
    for (const uint32_t a : shared)
        if (!in(c.shared, a)) c.shared.push_back(a);
}

// Whether the atoms of field read only what no action changes: the text of the words, whose surfaces
// and links stay as they are (Apply).
bool FixedField(CxField field) {
    return field == CxField::Surface || field == CxField::Text || field == CxField::Head || field == CxField::Tail;
}

// Whether the atoms of field compare one value of the word, which an index of the values can find
// (Holds, FieldValue).
bool IndexedField(CxField field) {
    return field == CxField::Surface || field == CxField::Text || field == CxField::Lemma || field == CxField::Target ||
           field == CxField::EndingSurface || field == CxField::EndingTarget;
}

// How a literal v compares a value as MatchesLiteral and rules::MatchRuleSurface read it: equal to,
// starting with, ending with or holding key; false for 00 (the value is part of the literal).
bool LiteralProbe(std::string_view v, CxProbe& probe, std::string_view& key) {
    probe = CxProbe::Exact;
    if (v.size() > 1 && v[0] == '~') {
        probe = CxProbe::Contains;
        v.remove_prefix(1);
    } else if (v.starts_with("L") || v.starts_with("R")) {
        probe = v[0] == 'L' ? CxProbe::Prefix : CxProbe::Suffix;
        v.remove_prefix(1);
    } else if (v.starts_with("11") || v.starts_with("22")) {
        probe = v[0] == '1' ? CxProbe::Prefix : CxProbe::Suffix;
        v.remove_prefix(2);
    } else if (v.starts_with("00")) {
        return false;
    } else if (v.starts_with("99")) {
        v.remove_prefix(2);
    }
    key = v;
    return true;
}

// How an index of the values of field finds the words where atom a may hold: those whose value equals,
// starts with, ends with, is the start of or holds one of strings (MatchesValue: a class, or a literal
// with the surface markers of the rules but 00). A word (B) needs its surface to be the start of the
// word or of a class member (IsWord), and is found among the surfaces. False for another atom.
bool ProbeOf(const CxAtom& a, CxField& field, CxProbe& probe, std::vector<std::string_view>& strings) {
    if (a.negated) return false;
    field = a.field;
    if (a.field == CxField::Word) {
        field = CxField::Surface;
        probe = CxProbe::Within;
        if (a.set == nullptr) {
            strings.push_back(a.value);
        } else {
            strings.insert(strings.end(), a.set->members.begin(), a.set->members.end());
        }
        return true;
    }
    if (!IndexedField(a.field)) return false;
    switch (a.match) {
        case CxMatch::Member: probe = CxProbe::Exact; break;
        case CxMatch::MemberStart: probe = CxProbe::Prefix; break;
        case CxMatch::MemberEnd: probe = CxProbe::Suffix; break;
        case CxMatch::Literal: {
            std::string_view key;
            if (!LiteralProbe(a.value, probe, key)) return false;
            strings.push_back(key);
            return true;
        }
        case CxMatch::Feature: return false;
    }
    strings.insert(strings.end(), a.set->members.begin(), a.set->members.end());
    return true;
}

// Whether the words where atom a may hold are found once a run of the families: by an index of a
// field, or by the atom, that reads only what no action changes (a word, B, among the surfaces).
bool AnchorFixed(const CxAtom& a) { return a.field == CxField::Word || FixedField(a.field); }

// The most members of a word class whose surfaces count as exact surfaces in AnchorCost.
constexpr std::size_t kMostKeyMembers = 8;

// About how many words an anchor lets through, relative to an exact surface: an atom that tests the
// text of the word otherwise (a start, an end, a large class) a few more; one that compares a value
// of the chosen reading (D, L, Y, U, B, C, O) a few more again; one of a category many words share (a
// part of speech, a meaning, a class, a grammar code or a feature) many more.
std::size_t AnchorCost(const CxAtom& a) {
    CxProbe probe = CxProbe::Exact;
    std::string_view key;
    if (a.field == CxField::Surface && !a.negated &&
        ((a.match == CxMatch::Member && a.set->members.size() <= kMostKeyMembers) ||
         (a.match == CxMatch::Literal && LiteralProbe(a.value, probe, key) && probe == CxProbe::Exact))) {
        return 1;
    }
    if (FixedField(a.field)) return 3;
    switch (a.field) {
        case CxField::Part:
        case CxField::Sem:
        case CxField::Class:
        case CxField::Gram:
        case CxField::Feature: return 16;
        default: return 4;
    }
}

std::size_t AnchorCost(const ConstructionTable& t, const std::vector<uint32_t>& atoms) {
    std::vector<uint32_t> seen;
    std::size_t cost = 0;
    for (const uint32_t a : atoms) {
        if (std::ranges::find(seen, a) != seen.end()) continue;
        seen.push_back(a);
        cost += AnchorCost(t.atoms[a]);
    }
    return cost;
}

// Adds to clauses the clauses of the condition at node i: lists of atoms, one of each of which must
// hold at the word for the condition to hold; false when it adds none. An atom (not one written with
// !=, which holds on most words) is a clause; a list && or & has the clauses of its operands; a list
// || of operands that each have one has one, the cheapest of each (AnchorCost). Atoms under a scan
// or a ! are read at other words or negated, and give none.
bool AnchorClauses(const ConstructionTable& t, uint32_t i, std::vector<std::vector<uint32_t>>& clauses) {
    const CxNode& n = t.nodes[i];
    if (n.atom) {
        if (t.atoms[n.count].negated) return false;
        clauses.push_back({n.count});
        return true;
    }
    if (n.kind != rules::BodyKind::Or && n.kind != rules::BodyKind::And && n.kind != rules::BodyKind::AndAll) return false;
    bool found = false;
    std::vector<uint32_t> any;
    std::vector<std::vector<uint32_t>> own;
    uint32_t child = i + 1;
    for (uint32_t k = 0; k < n.count; k++, child = t.nodes[child].end) {
        if (n.kind != rules::BodyKind::Or) {
            found = AnchorClauses(t, child, clauses) || found;
            continue;
        }
        own.clear();
        if (!AnchorClauses(t, child, own)) return false;
        const auto cheapest = std::ranges::min_element(own, {}, [&t](const auto& c) { return AnchorCost(t, c); });
        any.insert(any.end(), cheapest->begin(), cheapest->end());
    }
    if (n.kind == rules::BodyKind::Or) {
        clauses.push_back(std::move(any));
        return true;
    }
    return found;
}

// v sorted, each number once.
std::vector<uint32_t> Distinct(std::vector<uint32_t> v) {
    std::ranges::sort(v);
    const auto [first, last] = std::ranges::unique(v);
    v.erase(first, last);
    return v;
}

// Fills anchors from the cheapest of clauses (AnchorCost).
void FillAnchors(const ConstructionTable& t, const std::vector<std::vector<uint32_t>>& clauses, CxAnchors& anchors) {
    anchors = CxAnchors{};
    if (clauses.empty()) return;
    anchors.atoms = Distinct(*std::ranges::min_element(clauses, {}, [&t](const auto& c) { return AnchorCost(t, c); }));
    anchors.found = true;
    for (const uint32_t a : anchors.atoms) {
        if (!AnchorFixed(t.atoms[a])) anchors.changing.push_back(a);
    }
}

// Fills the anchors of family c: the cheapest of the clauses of its guard, the clause with the cheapest
// clause of each row, and the clauses every row has.
void AnchorFamily(const ConstructionTable& t, CxFamily& c) {
    std::vector<std::vector<uint32_t>> all, common, own;
    if (c.guard != kNoGuard) AnchorClauses(t, c.guard, all);
    // Two clauses of the same atoms are one.
    std::vector<std::vector<uint32_t>> commonAtoms, ownAtoms;
    std::vector<uint32_t> any;
    bool each = !c.rows.empty();
    for (std::size_t k = 0; k < c.rows.size(); k++) {
        own.clear();
        if (!AnchorClauses(t, t.rows[static_cast<std::size_t>(c.rows[k])].root, own)) {
            each = false;
            common.clear();
            break;
        }
        ownAtoms.clear();
        for (const auto& clause : own) ownAtoms.push_back(Distinct(clause));
        if (k == 0) {
            common = own;
            commonAtoms = ownAtoms;
        } else {
            for (std::size_t j = common.size(); j-- > 0;) {
                if (std::ranges::find(ownAtoms, commonAtoms[j]) != ownAtoms.end()) continue;
                common.erase(common.begin() + static_cast<std::ptrdiff_t>(j));
                commonAtoms.erase(commonAtoms.begin() + static_cast<std::ptrdiff_t>(j));
            }
        }
        const auto cheapest = std::ranges::min_element(own, {}, [&t](const auto& o) { return AnchorCost(t, o); });
        any.insert(any.end(), cheapest->begin(), cheapest->end());
    }
    if (each) all.push_back(std::move(any));
    all.insert(all.end(), common.begin(), common.end());
    FillAnchors(t, all, c.anchors);
}

// A CxTrie being filled: the children of each node by byte, and the families of its keys.
struct TrieBuilder {
    std::vector<std::vector<std::pair<uint8_t, uint32_t>>> children{1};
    std::vector<std::vector<uint32_t>> whole{1}, part{1}, within{1};

    // Adds key, read backward when reversed, for family: whole, as a start, end or part (part), or
    // as what the value may start (within: on each node of its path).
    void Add(std::string_view key, bool reversed, CxProbe probe, uint32_t family) {
        const auto list = [&](std::vector<uint32_t>& families) {
            if (std::ranges::find(families, family) == families.end()) families.push_back(family);
        };
        uint32_t node = 0;
        if (probe == CxProbe::Within) list(within[0]);
        for (std::size_t k = 0; k < key.size(); k++) {
            const auto byte = static_cast<uint8_t>(key[reversed ? key.size() - 1 - k : k]);
            auto& edges = children[node];
            const auto found = std::ranges::find(edges, byte, [](const auto& e) { return e.first; });
            if (found != edges.end()) {
                node = found->second;
                if (probe == CxProbe::Within) list(within[node]);
                continue;
            }
            const auto child = static_cast<uint32_t>(children.size());
            edges.emplace_back(byte, child);
            children.emplace_back();
            whole.emplace_back();
            part.emplace_back();
            within.emplace_back();
            node = child;
            if (probe == CxProbe::Within) list(within[node]);
        }
        if (probe == CxProbe::Exact) list(whole[node]);
        if (probe != CxProbe::Exact && probe != CxProbe::Within) list(part[node]);
    }

    // The keys' first three bytes into heads (CxTrie::heads), below node, reached by the bytes of path.
    void Heads(uint32_t node, std::string& path, bool reversed, std::vector<uint64_t>& heads) const {
        if (path.size() == 3) {
            const auto at = [&](std::size_t k) { return static_cast<uint8_t>(path[reversed ? 2 - k : k]); };
            const std::size_t bit = CxTrie::HeadBit(at(0), at(1), at(2));
            heads[bit / 64] |= uint64_t{1} << (bit % 64);
            return;
        }
        if (!whole[node].empty() || !part[node].empty()) std::ranges::fill(heads, ~uint64_t{0});
        for (const auto& [byte, child] : children[node]) {
            path.push_back(static_cast<char>(byte));
            Heads(child, path, reversed, heads);
            path.pop_back();
        }
    }

    CxTrie Build(bool reversed) {
        CxTrie t;
        t.heads.assign(CxTrie::kHeadBits / 64, 0);
        std::string path;
        Heads(0, path, reversed, t.heads);
        for (std::size_t n = 0; n < children.size(); n++) {
            CxTrie::Node node;
            std::ranges::sort(children[n]);
            node.edges = static_cast<uint32_t>(t.edges.size());
            node.edgeCount = static_cast<uint32_t>(children[n].size());
            t.edges.insert(t.edges.end(), children[n].begin(), children[n].end());
            node.whole = static_cast<uint32_t>(t.families.size());
            node.wholeCount = static_cast<uint32_t>(whole[n].size());
            t.families.insert(t.families.end(), whole[n].begin(), whole[n].end());
            node.part = static_cast<uint32_t>(t.families.size());
            node.partCount = static_cast<uint32_t>(part[n].size());
            t.families.insert(t.families.end(), part[n].begin(), part[n].end());
            node.within = static_cast<uint32_t>(t.families.size());
            node.withinCount = static_cast<uint32_t>(within[n].size());
            t.families.insert(t.families.end(), within[n].begin(), within[n].end());
            t.nodes.push_back(node);
        }
        return t;
    }
};

// Fills the index of the families after each pass by their anchors (CxPassIndex).
void IndexPasses(ConstructionTable& t) {
    t.passIndex.assign(t.afterPass.size(), {});
    std::vector<std::string_view> strings;
    // The anchors that are tried on each word, numbered.
    std::unordered_map<uint32_t, uint32_t> numbers;
    const auto number = [&](uint32_t atom) {
        const auto [found, added] = numbers.try_emplace(atom, static_cast<uint32_t>(t.anchorAtoms.size()));
        if (added) t.anchorAtoms.push_back(atom);
        return found->second;
    };
    for (std::size_t pass = 0; pass < t.afterPass.size(); pass++) {
        CxPassIndex& index = t.passIndex[pass];
        std::vector<std::tuple<TrieBuilder, TrieBuilder, TrieBuilder>> builders;
        for (std::size_t place = 0; place < t.afterPass[pass].size(); place++) {
            const auto family = static_cast<uint32_t>(place);
            const CxAnchors& anchors = t.families[static_cast<std::size_t>(t.afterPass[pass][place])].anchors;
            if (!anchors.found) index.open.push_back(family);
            if (!anchors.changing.empty()) index.changers.push_back(family);
            for (const uint32_t i : anchors.atoms) {
                const CxAtom& a = t.atoms[i];
                CxField field = a.field;
                CxProbe probe = CxProbe::Exact;
                strings.clear();
                if (!ProbeOf(a, field, probe, strings)) {
                    (FixedField(a.field) ? index.slots : index.changing).emplace_back(number(i), family);
                    continue;
                }
                auto values = std::ranges::find_if(index.values, [&](const CxValueIndex& v) { return v.field == field && v.delta == a.delta; });
                if (values == index.values.end()) {
                    values = index.values.insert(index.values.end(), CxValueIndex{});
                    values->field = field;
                    values->delta = a.delta;
                    values->fixed = FixedField(field);
                    builders.emplace_back();
                }
                auto& [forward, backward, inner] = builders[static_cast<std::size_t>(values - index.values.begin())];
                for (const std::string_view key : strings) {
                    if (probe == CxProbe::Suffix) {
                        backward.Add(key, true, probe, family);
                    } else if (probe == CxProbe::Contains) {
                        inner.Add(key, false, probe, family);
                    } else {
                        forward.Add(key, false, probe, family);
                    }
                }
            }
        }
        for (std::size_t k = 0; k < index.values.size(); k++) {
            index.values[k].forward = std::get<0>(builders[k]).Build(false);
            index.values[k].backward = std::get<1>(builders[k]).Build(true);
            index.values[k].inner = std::get<2>(builders[k]).Build(false);
        }
        std::ranges::sort(index.slots);
        std::ranges::sort(index.changing);
        index.changes = !index.changing.empty() || std::ranges::any_of(index.values, [](const CxValueIndex& v) { return !v.fixed; });
    }
}

}  // namespace

namespace {

// About how many atoms the condition at node i tries. An unbounded scan is counted as kUnbounded
// words: it reads to the end of the chain, which a run of thousands of marks makes thousands of
// words long, so it goes after any operand that tries a bounded number of atoms.
constexpr uint64_t kUnbounded = 1024;
uint64_t Cost(const ConstructionTable& t, uint32_t i) {
    const CxNode& n = t.nodes[i];
    if (n.atom) return 1;
    if (n.kind == rules::BodyKind::Not) return Cost(t, i + 1);
    if (n.kind == rules::BodyKind::ScanLeft || n.kind == rules::BodyKind::ScanRight) {
        return (n.count == 0 ? kUnbounded : n.count) * (Cost(t, i + 1) + Cost(t, t.nodes[i + 1].end));
    }
    uint64_t cost = 0;
    for (uint32_t k = 0, child = i + 1; k < n.count; k++, child = t.nodes[child].end) cost += Cost(t, child);
    return cost;
}

// Appends the condition at node i to out, placed from node base, with the operands of each && and
// || cheapest first.
void Reordered(const ConstructionTable& t, uint32_t i, uint32_t base, std::vector<CxNode>& out) {
    const std::size_t at = out.size();
    out.push_back(t.nodes[i]);
    const CxNode& n = t.nodes[i];
    if (!n.atom) {
        std::vector<uint32_t> operands;
        const uint32_t count = n.kind == rules::BodyKind::Not ? 1
                               : n.kind == rules::BodyKind::ScanLeft || n.kind == rules::BodyKind::ScanRight ? 2
                                                                                                          : n.count;
        for (uint32_t k = 0, child = i + 1; k < count; k++, child = t.nodes[child].end) operands.push_back(child);
        if (n.kind == rules::BodyKind::Or || n.kind == rules::BodyKind::And) {
            std::ranges::stable_sort(operands, {}, [&](uint32_t child) { return Cost(t, child); });
        }
        for (const uint32_t child : operands) Reordered(t, child, base, out);
    }
    out[at].end = base + static_cast<uint32_t>(out.size());
}

// Reorders the condition at node root in place (Reordered).
void Reorder(ConstructionTable& t, uint32_t root) {
    std::vector<CxNode> out;
    Reordered(t, root, root, out);
    std::ranges::copy(out, t.nodes.begin() + root);
}

// A condition with each token :NAME replaced by the condition named so (a //: line above it).
bool ExpandNamed(std::string_view text, const std::vector<std::pair<std::string, std::string>>& named, std::string& out,
                 std::string& error) {
    out.clear();
    rules::Tokens tokens(text);
    for (std::string_view token; !tokens.AtEnd();) {
        if (!tokens.Next(token)) {
            error = tokens.error != nullptr ? tokens.error : "bad token";
            return false;
        }
        if (!out.empty()) out += ' ';
        if (!token.starts_with(':')) {
            out += token;
            continue;
        }
        const auto it = std::ranges::find(named, token.substr(1), &std::pair<std::string, std::string>::first);
        if (it == named.end()) {
            error = "no named condition " + std::string(token);
            return false;
        }
        out += it->second;
    }
    return true;
}

}  // namespace

ConstructionTable ParseConstructions(std::span<const std::string_view> lines, std::span<const std::string_view> passes) {
    ConstructionTable t;
    AtomsByValue atoms;
    std::unordered_map<std::string_view, std::size_t> families;
    std::vector<std::string> ids;
    std::vector<std::pair<std::string, std::string>> named;  // //: NAME <TAB> CONDITION, expanded
    std::string expanded, expandError;
    const auto fail = [&](int line, std::string message) { t.errors.push_back({line, std::move(message)}); };
    int number = 0;
    for (const std::string_view raw : lines) {
        number++;
        const std::string_view line = Chomp(raw);
        if (line.empty()) continue;
        if (line.starts_with("//=")) {
            std::string_view head = line.substr(3);
            while (head.starts_with(' ')) head.remove_prefix(1);
            const std::vector<std::string_view> f = SplitTabs(head);
            const bool guarded = f.size() == 4;
            const std::size_t space = f.size() == 3 || guarded ? f[1].rfind(' ') : std::string_view::npos;
            int stage = 0;
            if ((f.size() != 3 && !guarded) || !FamilyName(f[0]) || !f[1].starts_with("after ") || space < 6 ||
                !rules::ParseInt(f[1].substr(space + 1), 1, 1 << 20, stage) || f.back().empty() ||
                (guarded && !f[2].starts_with("guard "))) {
                fail(number, "a family line is //= FAMILY <TAB> after PASS STAGE [<TAB> guard CONDITION] <TAB> what it is for");
                continue;
            }
            if (families.contains(f[0])) {
                fail(number, "a second line for the family " + std::string(f[0]));
                continue;
            }
            uint32_t guard = internal::kNoGuard;
            if (guarded) {
                if (!ExpandNamed(f[2].substr(std::string_view("guard ").size()), named, expanded, expandError)) {
                    fail(number, "guard: " + expandError);
                    continue;
                }
                guard = static_cast<uint32_t>(t.nodes.size());
                rules::Tokens tokens(expanded);
                CxSink sink(t, atoms);
                if (!rules::ParseBody(tokens, sink, true) || !tokens.AtEnd()) {
                    fail(number, std::string("guard: ") + (tokens.error != nullptr ? tokens.error : "trailing tokens"));
                    continue;
                }
            }
            families.emplace(f[0], t.families.size());
            internal::CxFamily family;
            family.name = f[0];
            family.after = f[1].substr(6, space - 6);
            family.stage = stage;
            family.line = number;
            family.guard = guard;
            t.families.push_back(std::move(family));
            continue;
        }
        if (line.starts_with("//~")) {
            std::string_view head = line.substr(3);
            while (head.starts_with(' ')) head.remove_prefix(1);
            const std::vector<std::string_view> f = SplitTabs(head);
            CxMap map{f.empty() ? std::string() : std::string(f[0]), {}};
            bool ok = f.size() == 3 && FamilyName(f[0]) && !f[1].empty() && !f[2].empty();
            for (std::string_view rest = ok ? f[1] : std::string_view(); ok && !rest.empty();) {
                const std::size_t space = rest.find(' ');
                const std::string_view pair = rest.substr(0, space);
                const std::size_t eq = pair.find('=');
                ok = eq != 0 && eq != std::string_view::npos && eq + 1 < pair.size() &&
                     std::ranges::find(map.pairs, pair.substr(0, eq), &std::pair<std::string, std::string>::first) == map.pairs.end();
                if (ok) map.pairs.emplace_back(pair.substr(0, eq), pair.substr(eq + 1));
                rest = space == std::string_view::npos ? std::string_view() : rest.substr(space + 1);
                ok = ok && (space == std::string_view::npos || !rest.empty());
            }
            if (!ok) {
                fail(number, "a map line is //~ MAP <TAB> FROM=TO ... <TAB> what it is for, each FROM once");
            } else if (std::ranges::find(t.maps, map.name, &CxMap::name) != t.maps.end()) {
                fail(number, "a second line for the map " + map.name);
            } else {
                t.maps.push_back(std::move(map));
            }
            continue;
        }
        if (line.starts_with("//:")) {
            std::string_view head = line.substr(3);
            while (head.starts_with(' ')) head.remove_prefix(1);
            const std::vector<std::string_view> f = SplitTabs(head);
            if (f.size() != 3 || !FamilyName(f[0]) || f[1].empty() || f[2].empty()) {
                fail(number, "a named condition is //: NAME <TAB> CONDITION <TAB> what it is for");
                continue;
            }
            if (std::ranges::find(named, f[0], &std::pair<std::string, std::string>::first) != named.end()) {
                fail(number, "a second line for the condition " + std::string(f[0]));
                continue;
            }
            if (!ExpandNamed(f[1], named, expanded, expandError)) {
                fail(number, "condition: " + expandError);
                continue;
            }
            // The body is one expression, so that it counts as one operand where it is named.
            ConstructionTable scratch;
            AtomsByValue scratchAtoms;
            CxSink sink(scratch, scratchAtoms);
            rules::Tokens tokens(expanded);
            if (!rules::ParseBody(tokens, sink, true) || !tokens.AtEnd()) {
                fail(number, std::string("condition: ") + (tokens.error != nullptr ? tokens.error : "more than one expression"));
                continue;
            }
            named.emplace_back(f[0], expanded);
            continue;
        }
        if (line.starts_with("//")) continue;
        const std::vector<std::string_view> f = SplitTabs(line);
        if (f.size() != 5 || f[2].empty() || f[3].empty()) {
            fail(number, "a row is ID <TAB> SPEC <TAB> CONDITION <TAB> ACTIONS <TAB> NOTE");
            continue;
        }
        const std::string_view id = f[0];
        const std::size_t colon = id.rfind(':');
        int prio = 0;
        if (!id.starts_with("cx:") || colon <= 3 || !rules::ParseInt(id.substr(colon + 1), 0, 1 << 20, prio) ||
            id[colon + 1] < '0' || id[colon + 1] > '9') {
            fail(number, "an id is cx:FAMILY:PRIO");
            continue;
        }
        const auto family = families.find(id.substr(3, colon - 3));
        if (family == families.end()) {
            fail(number, "no family line for " + std::string(id));
            continue;
        }
        if (std::ranges::find(ids, id) != ids.end()) {
            fail(number, "a second row " + std::string(id));
            continue;
        }
        if (!ExpandNamed(f[2], named, expanded, expandError)) {
            fail(number, "condition: " + expandError);
            continue;
        }
        CxRow row{std::string(id), std::string(f[1]), prio, static_cast<uint32_t>(t.nodes.size()), {}, false, number};
        rules::Tokens tokens(expanded);
        CxSink sink(t, atoms);
        if (!rules::ParseBody(tokens, sink, true) || !tokens.AtEnd()) {
            fail(number, std::string("condition: ") + (tokens.error != nullptr ? tokens.error : "trailing tokens"));
            continue;
        }
        const char* error = nullptr;
        if (!ParseActions(f[3], t.maps, row.actions, error)) {
            fail(number, std::string("actions: ") + error);
            continue;
        }
        row.scans = std::ranges::any_of(row.actions, &internal::CxAction::scanned);
        ids.emplace_back(id);
        t.families[family->second].rows.push_back(static_cast<int>(t.rows.size()));
        t.rows.push_back(std::move(row));
    }
    t.afterPass.assign(passes.size(), {});
    for (std::size_t k = 0; k < t.families.size(); k++) {
        CxFamily& c = t.families[k];
        if (c.rows.empty()) fail(c.line, "no rows for the family " + c.name);
        std::ranges::stable_sort(c.rows, {}, [&](int r) { return t.rows[static_cast<std::size_t>(r)].prio; });
        for (std::size_t i = 1; i < c.rows.size(); i++) {
            const CxRow& r = t.rows[static_cast<std::size_t>(c.rows[i])];
            if (r.prio == t.rows[static_cast<std::size_t>(c.rows[i - 1])].prio) {
                fail(r.line, "two rows of " + c.name + " share a PRIO");
            }
        }
        IndexFamily(t, c);
        ShareAtoms(t, c);
        const auto pass = std::ranges::find(passes, c.after);
        if (pass == passes.end()) {
            fail(c.line, "the family " + c.name + " runs after " + c.after + ", which is no pass");
            continue;
        }
        t.afterPass[static_cast<std::size_t>(pass - passes.begin())].push_back(static_cast<int>(k));
    }
    // The families after a pass run by stage, each stage once.
    for (std::vector<int>& after : t.afterPass) {
        std::ranges::stable_sort(after, {}, [&](int k) { return t.families[static_cast<std::size_t>(k)].stage; });
        for (std::size_t i = 1; i < after.size(); i++) {
            const CxFamily& c = t.families[static_cast<std::size_t>(after[i])];
            if (c.stage == t.families[static_cast<std::size_t>(after[i - 1])].stage) {
                fail(c.line, "two families run after " + c.after + " at stage " + std::to_string(c.stage) + "; give one another stage");
            }
        }
    }
    for (CxFamily& c : t.families) AnchorFamily(t, c);
    IndexPasses(t);
    // The reach of each scan, from the atoms of its target and barrier (an operand order changes none).
    for (uint32_t i = 0; i < t.nodes.size(); i++) {
        CxNode& n = t.nodes[i];
        if (n.atom || (n.kind != rules::BodyKind::ScanLeft && n.kind != rules::BodyKind::ScanRight)) continue;
        int reach = 0;
        for (uint32_t k = i + 1; k < n.end && reach < kWideReach; k++) {
            const CxNode& m = t.nodes[k];
            if (!m.atom) {
                if (m.kind == rules::BodyKind::ScanLeft || m.kind == rules::BodyKind::ScanRight) reach = kWideReach;
                continue;
            }
            const CxAtom& a = t.atoms[m.count];
            reach = std::max(reach, a.reach == kWideReach ? int{kWideReach} : std::abs(int{a.delta}) + a.reach);
        }
        n.reach = static_cast<uint8_t>(std::min(reach, int{kWideReach}));
    }
    return t;
}

void OrderOperands(ConstructionTable& t) {
    // The first scan of a row whose actions are placed by it is found in the written order.
    for (const CxRow& r : t.rows) {
        if (!r.scans) Reorder(t, r.root);
    }
    for (const CxFamily& c : t.families) {
        if (c.guard != kNoGuard) Reorder(t, c.guard);
    }
}

ConstructionTable ParseBuiltinConstructions() {
    for (const dict::internal::BuiltinTable& b : dict::internal::BuiltinTables()) {
        if (b.name != "constructions.tsv") continue;
        ConstructionTable t = ParseConstructions(b.lines, TextPassNames());
        OrderOperands(t);
        return t;
    }
    return ConstructionTable{};
}

namespace {

// WriteConstructions and ReadConstructions visit every member of each struct in declaration order; the
// structured bindings stop the build when a member is added without its place here. Integers are LEB128
// (signed ones zigzag), strings their length and bytes, a word class its name, a feature its place in
// kFeatures plus one (0 for none). A node is written short: most of the table is nodes, and all of it is
// read at the first line of a run.
class CxWriter {
public:
    std::vector<uint8_t> out;

    template <class T>
    void Num(const T& v) {
        if constexpr (std::is_enum_v<T>) {
            Num(static_cast<std::underlying_type_t<T>>(v));
        } else if constexpr (std::is_same_v<T, bool>) {
            Unsigned(v ? 1 : 0);
        } else if constexpr (std::is_signed_v<T>) {
            const auto x = static_cast<int64_t>(v);
            Unsigned((static_cast<uint64_t>(x) << 1) ^ (x < 0 ? ~uint64_t{0} : uint64_t{0}));
        } else {
            Unsigned(static_cast<uint64_t>(v));
        }
    }
    void Str(std::string_view s) {
        Unsigned(s.size());
        out.insert(out.end(), s.begin(), s.end());
    }
    template <class T, class F>
    void Vec(const std::vector<T>& v, F each) {
        Unsigned(v.size());
        for (const T& x : v) each(x);
    }
    void Class(const dict::internal::WordClass* set) { Str(set != nullptr ? set->name : std::string_view()); }
    void Feature(CxFeature feature) {
        uint64_t number = 0;
        for (std::size_t i = 0; i < std::size(kFeatures) && feature != nullptr; i++) {
            if (kFeatures[i].test == feature) number = i + 1;
        }
        Unsigned(number);
    }
    void Surfaces(const std::unordered_map<std::string, uint32_t, CxSurfaceHash, std::equal_to<>>& surfaces) {
        std::vector<std::string_view> byNumber(surfaces.size());
        for (const auto& [key, number] : surfaces) byNumber[number] = key;
        Unsigned(byNumber.size());
        for (const std::string_view key : byNumber) Str(key);
    }

private:
    void Unsigned(uint64_t v) {
        for (; v >= 0x80; v >>= 7) out.push_back(static_cast<uint8_t>(v | 0x80));
        out.push_back(static_cast<uint8_t>(v));
    }
};

class CxReader {
public:
    explicit CxReader(std::span<const uint8_t> data) : in_(data) {}
    bool ok = true;
    bool AtEnd() const { return at_ == in_.size(); }

    template <class T>
    void Num(T& v) {
        if constexpr (std::is_enum_v<T>) {
            std::underlying_type_t<T> u{};
            Num(u);
            v = static_cast<T>(u);
        } else if constexpr (std::is_same_v<T, bool>) {
            v = Unsigned() != 0;
        } else if constexpr (std::is_signed_v<T>) {
            const uint64_t u = Unsigned();
            v = static_cast<T>(static_cast<int64_t>(u >> 1) ^ -static_cast<int64_t>(u & 1));
        } else {
            v = static_cast<T>(Unsigned());
        }
    }
    void Str(std::string& s) {
        const uint64_t n = Unsigned();
        if (!ok || n > in_.size() - at_) {
            ok = false;
            return;
        }
        s.assign(reinterpret_cast<const char*>(in_.data() + at_), static_cast<std::size_t>(n));
        at_ += static_cast<std::size_t>(n);
    }
    // Each element takes at least one byte, which bounds the size before it is allocated.
    template <class T, class F>
    void Vec(std::vector<T>& v, F each) {
        const uint64_t n = Unsigned();
        if (!ok || n > in_.size() - at_) {
            ok = false;
            return;
        }
        v.resize(static_cast<std::size_t>(n));
        for (T& x : v) {
            if (!ok) return;
            each(x);
        }
    }
    void Class(const dict::internal::WordClass*& set) {
        std::string name;
        Str(name);
        set = nullptr;
        if (!ok || name.empty()) return;
        set = dict::internal::FindClass(dict::internal::BuiltinClasses(), name, dict::internal::ClassHash(name));
        ok = set != nullptr;
    }
    void Feature(CxFeature& feature) {
        const uint64_t number = Unsigned();
        feature = nullptr;
        if (number > std::size(kFeatures)) ok = false;
        else if (number != 0) feature = kFeatures[number - 1].test;
    }
    void Surfaces(std::unordered_map<std::string, uint32_t, CxSurfaceHash, std::equal_to<>>& surfaces) {
        const uint64_t n = Unsigned();
        if (!ok || n > in_.size() - at_) {
            ok = false;
            return;
        }
        surfaces.clear();
        for (uint32_t i = 0; i < n && ok; i++) {
            std::string key;
            Str(key);
            surfaces.emplace(std::move(key), i);
        }
    }

private:
    uint64_t Unsigned() {
        uint64_t v = 0;
        for (int shift = 0; ok; shift += 7) {
            if (at_ == in_.size() || shift > 63) {
                ok = false;
                break;
            }
            const uint8_t b = in_[at_++];
            v |= static_cast<uint64_t>(b & 0x7f) << shift;
            if ((b & 0x80) == 0) return v;
        }
        return 0;
    }
    std::span<const uint8_t> in_;
    std::size_t at_ = 0;
};

template <class T, class U>
concept CxOf = std::same_as<std::remove_const_t<T>, U>;

template <class IO>
void VisitNums(IO& io, auto& v) {
    io.Vec(v, [&](auto& x) { io.Num(x); });
}

template <class IO>
void VisitPairs(IO& io, auto& v) {
    io.Vec(v, [&](auto& p) {
        io.Num(p.first);
        io.Num(p.second);
    });
}

template <class IO, CxOf<CxAtom> T>
void Visit(IO& io, T& a) {
    auto& [field, match, delta, negated, value, set, feature, reach] = a;
    io.Num(field);
    io.Num(match);
    io.Num(delta);
    io.Num(negated);
    io.Str(value);
    io.Class(set);
    io.Feature(feature);
    io.Num(reach);
}

// The node at place at: an atom is its number alone, its end the next place.
template <class IO, CxOf<CxNode> T>
void Visit(IO& io, T& n, uint32_t at) {
    auto& [kind, atom, count, end, reach] = n;
    uint32_t head = atom ? count << 1 | 1 : static_cast<uint32_t>(kind) << 1, size = end - at;
    io.Num(head);
    const bool list = (head & 1) == 0;
    if (list) {
        io.Num(count);
        io.Num(size);
        io.Num(reach);
    }
    if constexpr (!std::is_const_v<T>) {
        atom = !list;
        if (list) {
            kind = static_cast<rules::BodyKind>(head >> 1);
        } else {
            count = head >> 1;
        }
        end = at + (list ? size : 1);
    }
}

template <class IO, CxOf<CxAction> T>
void Visit(IO& io, T& a) {
    auto& [verb, delta, scanned, value, with, map] = a;
    io.Num(verb);
    io.Num(delta);
    io.Num(scanned);
    io.Str(value);
    io.Str(with);
    io.Num(map);
}

template <class IO, CxOf<CxMap> T>
void Visit(IO& io, T& m) {
    auto& [name, pairs] = m;
    io.Str(name);
    io.Vec(pairs, [&](auto& p) {
        io.Str(p.first);
        io.Str(p.second);
    });
}

template <class IO, CxOf<CxRow> T>
void Visit(IO& io, T& r) {
    auto& [id, spec, prio, root, actions, scans, line] = r;
    io.Str(id);
    io.Str(spec);
    io.Num(prio);
    io.Num(root);
    io.Vec(actions, [&](auto& a) { Visit(io, a); });
    io.Num(scans);
    io.Num(line);
}

template <class IO, CxOf<CxFamily> T>
void Visit(IO& io, T& c) {
    auto& [name, after, stage, rows, line, guard, guardSurfaces, guardKeyed, bySurface, open, indexed, anchors, shared] = c;
    io.Str(name);
    io.Str(after);
    io.Num(stage);
    VisitNums(io, rows);
    io.Num(line);
    io.Num(guard);
    VisitNums(io, guardSurfaces);
    io.Num(guardKeyed);
    io.Vec(bySurface, [&](auto& p) {
        io.Num(p.first);
        VisitNums(io, p.second);
    });
    VisitNums(io, open);
    io.Num(indexed);
    auto& [atoms, changing, found] = anchors;
    VisitNums(io, atoms);
    VisitNums(io, changing);
    io.Num(found);
    VisitNums(io, shared);
}

template <class IO, CxOf<CxTrie> T>
void Visit(IO& io, T& trie) {
    auto& [nodes, edges, families, heads] = trie;
    io.Vec(nodes, [&](auto& n) {
        auto& [edgeStart, edgeCount, whole, wholeCount, part, partCount, within, withinCount] = n;
        for (auto* x : {&edgeStart, &edgeCount, &whole, &wholeCount, &part, &partCount, &within, &withinCount}) io.Num(*x);
    });
    VisitPairs(io, edges);
    VisitNums(io, families);
    VisitNums(io, heads);
}

template <class IO, CxOf<CxPassIndex> T>
void Visit(IO& io, T& p) {
    auto& [values, slots, changing, changes, open, changers] = p;
    io.Vec(values, [&](auto& v) {
        auto& [field, delta, fixed, forward, backward, inner] = v;
        io.Num(field);
        io.Num(delta);
        io.Num(fixed);
        Visit(io, forward);
        Visit(io, backward);
        Visit(io, inner);
    });
    VisitPairs(io, slots);
    VisitPairs(io, changing);
    io.Num(changes);
    VisitNums(io, open);
    VisitNums(io, changers);
}

template <class IO, CxOf<ConstructionTable> T>
void Visit(IO& io, T& t) {
    auto& [rows, families, nodes, atoms, maps, surfaces, anchorAtoms, passIndex, afterPass, errors] = t;
    io.Vec(rows, [&](auto& r) { Visit(io, r); });
    io.Vec(families, [&](auto& c) { Visit(io, c); });
    io.Vec(nodes, [&](auto& n) { Visit(io, n, static_cast<uint32_t>(&n - nodes.data())); });
    io.Vec(atoms, [&](auto& a) { Visit(io, a); });
    io.Vec(maps, [&](auto& m) { Visit(io, m); });
    io.Surfaces(surfaces);
    VisitNums(io, anchorAtoms);
    io.Vec(passIndex, [&](auto& p) { Visit(io, p); });
    io.Vec(afterPass, [&](auto& v) { VisitNums(io, v); });
    io.Vec(errors, [&](auto& e) {
        auto& [line, message] = e;
        io.Num(line);
        io.Str(message);
    });
}

}  // namespace

std::vector<uint8_t> WriteConstructions(const ConstructionTable& t) {
    CxWriter w;
    Visit(w, t);
    return std::move(w.out);
}

bool ReadConstructions(std::span<const uint8_t> data, ConstructionTable& t) {
    CxReader r(data);
    t = {};
    Visit(r, t);
    return r.ok && r.AtEnd();
}

const ConstructionTable& BuiltinConstructions() {
    static const ConstructionTable table = [] {
        ConstructionTable t;
        if (const std::span<const uint8_t> data = CompiledConstructions(); !data.empty() && ReadConstructions(data, t)) return t;
        return ParseBuiltinConstructions();
    }();
    return table;
}

}  // namespace internal

namespace {

using internal::ConstructionTable;
using internal::CxAtom;
using internal::CxField;
using internal::CxMatch;
using internal::CxNode;

// The item delta items away; rightwards from a ruby base, past its reading (Item::Object).
template <typename T>
T* Neighbour(T* it, int delta) {
    for (; it != nullptr && delta < 0; delta++) it = it->prev;
    if (it == nullptr || delta == 0) return it;
    const bool base = it->w != nullptr && it->w->RubyPart(it->tokenIndex) == 1;
    for (; it != nullptr && delta > 0; delta--) it = base ? it->After() : it->next;
    return it;
}

// Whether v matches the literal of a condition: "~…" holds the value somewhere; the rest are the
// surface markers of the rules.
bool MatchesLiteral(std::string_view v, std::string_view literal) {
    if (literal.size() > 1 && literal[0] == '~') return Has(v, literal.substr(1));
    return rules::MatchRuleSurface(v, literal);
}

bool MatchesValue(const CxAtom& a, std::string_view v) {
    switch (a.match) {
        case CxMatch::Literal: return MatchesLiteral(v, a.value);
        case CxMatch::Member: return dict::internal::IsMember(*a.set, v);
        case CxMatch::MemberStart: return dict::internal::MemberAtStart(*a.set, v).size > 0;
        case CxMatch::MemberEnd: return dict::internal::MemberAtEnd(*a.set, v).size > 0;
        case CxMatch::Feature: break;
    }
    return false;
}

// Whether the atom holds at it; an atom whose item or ending is missing is false, negated or not.
bool Holds(Flusher& f, const Item* origin, const CxAtom& a) {
    const Item* it = Neighbour(origin, a.delta);
    if (it == nullptr) return false;
    bool v = false;
    switch (a.field) {
        case CxField::Surface: v = MatchesValue(a, it->group->surface); break;
        case CxField::Lemma: v = MatchesValue(a, ItemLemma(f, it, it->selected)); break;
        case CxField::Target: v = MatchesValue(a, it->EntryText(it->selected)); break;
        case CxField::Part: v = rules::MatchRuleCode(it->Code(it->selected), a.value); break;
        case CxField::Sem: v = rules::AttrChunksIn(it->Attr(it->selected), a.value); break;
        case CxField::Class: {
            const Entry* e = it->group->At(it->selected);
            if (e == nullptr) return false;
            v = e->cls == a.value[0];
            break;
        }
        case CxField::EndingSurface:
            if (it->DirectIndex() < 0) return false;
            v = MatchesValue(a, it->DirectSurface());
            break;
        case CxField::EndingTarget: {
            const Entry* e = it->DirectEntry(it->DirectIndex());
            if (e == nullptr) return false;
            v = MatchesValue(a, e->dst);
            break;
        }
        case CxField::Word:
            v = a.set != nullptr ? IsAny(it, a.set->members) : IsWord(it, a.value);
            break;
        case CxField::Text: v = MatchesValue(a, Slice(it->text, it->start, it->length)); break;
        case CxField::Head: v = MatchesValue(a, Slice(it->text, 0, it->start)); break;
        case CxField::Tail: v = MatchesValue(a, From(it->text, it->start + it->length)); break;
        case CxField::Feature: v = a.feature(f, it); break;
        case CxField::Candidate: {
            const int count = static_cast<int>(it->group->entries.size());
            for (int slot = 0; slot < count && !v; slot++) v = MatchesValue(a, ItemLemma(f, it, slot));
            break;
        }
        case CxField::Gram: {
            const std::string_view codes = it->GAttr(it->selected);
            for (std::size_t off = 0; off < a.value.size() && !v; off += 2) {
                const std::string_view code = std::string_view(a.value).substr(off, 2);
                // Qw: a question word is the word or comes before it in its sentence, as in rules.
                v = code == "Qw" ? it->AfterQuestionWord(false, internal::copyEpoch) : Has(codes, code);
            }
            break;
        }
        case CxField::FirstWord: {
            const std::string_view target = it->EntryText(it->selected);
            const std::size_t space = target.find(' ');
            if (space == std::string_view::npos) return false;
            v = MatchesValue(a, target.substr(0, space));
            break;
        }
    }
    return v != a.negated;
}

// The value of field on the word x as Holds reads it, into v (own holds a value made for it); false
// when the word has none.
bool FieldValue(Flusher& f, const Item* x, CxField field, std::string& own, std::string_view& v) {
    switch (field) {
        case CxField::Surface: v = x->group->surface; return true;
        case CxField::Text: v = Slice(x->text, x->start, x->length); return true;
        case CxField::Lemma:
            own = ItemLemma(f, x, x->selected);
            v = own;
            return true;
        case CxField::Target: v = x->EntryText(x->selected); return true;
        case CxField::EndingSurface:
            if (x->DirectIndex() < 0) return false;
            v = x->DirectSurface();
            return true;
        case CxField::EndingTarget: {
            const Entry* e = x->DirectEntry(x->DirectIndex());
            if (e == nullptr) return false;
            v = e->dst;
            return true;
        }
        default: return false;
    }
}

// Holds of the atom of t, remembered on the word being tried (Flusher::constructions), where nothing
// changes until a row fires.
bool Held(Flusher& f, const ConstructionTable& t, const Item* it, uint32_t atom) {
    Flusher::Constructions& c = f.constructions;
    if (it != c.word) return Holds(f, it, t.atoms[atom]);
    uint32_t& value = c.atomValues[atom];
    if (value >> 1 == c.stamp) return (value & 1) != 0;
    const bool v = Holds(f, it, t.atoms[atom]);
    value = c.stamp << 1 | static_cast<uint32_t>(v);
    return v;
}

// Starts a try of the families on it: the values Held remembers are those found on it from now.
void Try(Flusher& f, const Item* it) {
    Flusher::Constructions& c = f.constructions;
    if (++c.stamp == 1u << 31) {
        std::ranges::fill(c.atomValues, 0);
        c.stamp = 1;
    }
    c.word = it;
}

bool Eval(Flusher& f, const ConstructionTable& t, uint32_t i, const Item* it);

// The memo of the scan node i (Flusher::Constructions::scanValues), one value per word of the run.
std::vector<Flusher::Constructions::ScanValue>& ScanValues(Flusher::Constructions& c, uint32_t i) {
    const auto found = std::ranges::lower_bound(c.scanSlots, i, {}, [](const auto& e) { return e.first; });
    if (found != c.scanSlots.end() && found->first == i) {
        std::vector<Flusher::Constructions::ScanValue>& values = c.scanValues[found->second];
        if (values.size() < c.items.size()) values.resize(c.items.size());
        return values;
    }
    c.scanSlots.insert(found, {i, static_cast<uint32_t>(c.scanValues.size())});
    return c.scanValues.emplace_back(c.items.size());
}

// The last epoch in which an action changed a word at a place from first to last of the run.
uint32_t LastChange(const Flusher::Constructions& c, std::size_t first, std::size_t last) {
    uint32_t epoch = 0;
    for (std::size_t lo = c.leaves + first, hi = c.leaves + last + 1; lo < hi; lo >>= 1, hi >>= 1) {
        if ((lo & 1) != 0) epoch = std::max(epoch, c.changes[lo++]);
        if ((hi & 1) != 0) epoch = std::max(epoch, c.changes[--hi]);
    }
    return epoch;
}

// Notes that an action of this epoch changes the word x (Apply).
void Changed(Flusher::Constructions& c, const Item* x) {
    if (x->constructionPlace >= c.items.size() || c.items[x->constructionPlace] != x) {
        c.lasting = false;
        return;
    }
    for (std::size_t k = c.leaves + x->constructionPlace; k > 0; k >>= 1) c.changes[k] = std::max(c.changes[k], c.epoch);
}

// A scan: the first word in its direction where the target holds, before one where the barrier holds.
// An unbounded scan from a word is the scan from the next word unless that word decides it, so a long
// walk keeps its value for every word it passes; a later scan stops at one of them. The value holds
// while no condition it read changes: in its epoch (only a row that fires changes the chain, and starts
// a new one), and after while no action changed a word within the scan's reach of the words it walked.
bool EvalScan(Flusher& f, const ConstructionTable& t, uint32_t i, const Item* it) {
    using ScanValue = Flusher::Constructions::ScanValue;
    const CxNode& n = t.nodes[i];
    const uint32_t target = i + 1;
    const uint32_t barrier = t.nodes[target].end;
    const int step = n.kind == rules::BodyKind::ScanLeft ? -1 : 1;
    constexpr int kPlain = 8;  // steps walked before the memo is read (most scans end in a few)
    const Item* from = it;
    int k = 0;
    for (const Item* x = Neighbour(it, step); x != nullptr && (n.count == 0 || k < static_cast<int>(n.count));
         x = Neighbour(x, step), k++) {
        if (n.count == 0 && k == kPlain && f.constructions.word != nullptr) break;
        if (Eval(f, t, target, x)) return true;
        if (Eval(f, t, barrier, x)) return false;
        from = x;
    }
    if (n.count != 0 || k < kPlain || f.constructions.word == nullptr) return false;
    Flusher::Constructions& c = f.constructions;
    const auto placed = [&c](const Item* x) { return x->constructionPlace < c.items.size() && c.items[x->constructionPlace] == x; };
    // Whether the value m of the scan from the word at place p holds: the words its target and barrier
    // read are those within the reach of the words from the one after p to its stop.
    const auto holds = [&](uint32_t p, const ScanValue& m) {
        if (m.epoch == c.epoch) return true;
        if (!c.lasting || n.reach == internal::kWideReach || m.epoch < c.epochStart || m.stop == ScanValue::kNoStop) return false;
        const int64_t reach = n.reach, size = static_cast<int64_t>(c.items.size());
        const int64_t first = step > 0 ? int64_t{p} + 1 - reach : int64_t{m.stop} - reach;
        const int64_t last = step > 0 ? int64_t{m.stop} + reach : int64_t{p} - 1 + reach;
        return LastChange(c, static_cast<std::size_t>(std::max<int64_t>(first, 0)),
                          static_cast<std::size_t>(std::min<int64_t>(last, size - 1))) < m.epoch;
    };
    const auto stopAt = [&](const Item* x) { return placed(x) ? x->constructionPlace : ScanValue::kNoStop; };
    // from: the last word walked; the scan from it is the scan from it.
    std::vector<uint32_t> walked;
    bool v = false;
    uint32_t stop = ScanValue::kNoStop;
    for (const Item* y = from;;) {
        if (!placed(y)) {
            // Not a word of the run: walk on as the scan does.
            for (const Item* x = Neighbour(y, step); x != nullptr; x = Neighbour(x, step)) {
                if (Eval(f, t, target, x)) { v = true; break; }
                if (Eval(f, t, barrier, x)) break;
            }
            break;
        }
        if (const ScanValue m = ScanValues(c, i)[y->constructionPlace]; holds(y->constructionPlace, m)) {
            v = m.value;
            stop = m.stop;
            break;
        }
        walked.push_back(y->constructionPlace);
        const Item* x = Neighbour(y, step);
        if (x == nullptr) {
            stop = y->constructionPlace;
            break;
        }
        if (Eval(f, t, target, x)) {
            v = true;
            stop = stopAt(x);
            break;
        }
        if (Eval(f, t, barrier, x)) {
            stop = stopAt(x);
            break;
        }
        y = x;
    }
    std::vector<ScanValue>& values = ScanValues(c, i);
    for (const uint32_t place : walked) values[place] = {c.epoch, stop, v};
    return v;
}

bool Eval(Flusher& f, const ConstructionTable& t, uint32_t i, const Item* it) {
    const CxNode& n = t.nodes[i];
    if (n.atom) return Held(f, t, it, n.count);
    switch (n.kind) {
        case rules::BodyKind::Not: return !Eval(f, t, i + 1, it);
        case rules::BodyKind::ScanLeft:
        case rules::BodyKind::ScanRight: return EvalScan(f, t, i, it);
        case rules::BodyKind::Or:
        case rules::BodyKind::And:
        case rules::BodyKind::AndAll: break;
    }
    bool all = true;
    uint32_t child = i + 1;
    for (uint32_t k = 0; k < n.count; k++) {
        const bool v = Eval(f, t, child, it);
        if (n.kind == rules::BodyKind::Or && v) return true;
        if (n.kind == rules::BodyKind::And && !v) return false;
        all = all && v;
        child = t.nodes[child].end;
    }
    return n.kind != rules::BodyKind::Or && all;
}

// The word where the first scan of the condition at node i, outside a !1, finds its target at it;
// null for none. Tried only for a row that fired and places an action by @scan.
const Item* Scanned(Flusher& f, const ConstructionTable& t, uint32_t i, const Item* it) {
    const CxNode& n = t.nodes[i];
    if (n.atom || n.kind == rules::BodyKind::Not) return nullptr;
    if (n.kind == rules::BodyKind::ScanLeft || n.kind == rules::BodyKind::ScanRight) {
        const uint32_t target = i + 1;
        const uint32_t barrier = t.nodes[target].end;
        const int step = n.kind == rules::BodyKind::ScanLeft ? -1 : 1;
        int k = 0;
        for (const Item* x = Neighbour(it, step); x != nullptr && (n.count == 0 || k < static_cast<int>(n.count));
             x = Neighbour(x, step), k++) {
            if (Eval(f, t, target, x)) return x;
            if (Eval(f, t, barrier, x)) return nullptr;
        }
        return nullptr;
    }
    uint32_t child = i + 1;
    for (uint32_t k = 0; k < n.count; k++, child = t.nodes[child].end) {
        if (const Item* x = Scanned(f, t, child, it)) return x;
    }
    return nullptr;
}

// The marker a verb written into the word takes: '$' on an i-adjective, whose families conjugate
// with that sign (しな 하지 $DH@ becomes 하다 $Kz@), else '&'.
char VerbSigil(const Item* it) { return At(it->Code(it->selected), 0) == '7' ? '$' : '&'; }

// Whether a word holds a stem for an ending to conjugate (부&AA@) after the first n actions of a row.
bool HoldsStem(Flusher& f, Item* origin, Item* scanned, const internal::CxRow& row, std::size_t n, const Item* word) {
    while (n-- > 0) {
        const internal::CxAction& a = row.actions[n];
        const Item* it = Neighbour(a.scanned ? scanned : origin, a.delta);
        if (it == nullptr) continue;
        // The word after took it.
        if (a.verb == internal::CxVerb::TakePrevTarget && it->prev == word) return false;
        if (it != word) continue;
        switch (a.verb) {
            case internal::CxVerb::SetVerb:
            case internal::CxVerb::SetBaseVerb: return true;
            case internal::CxVerb::SetTarget:
            case internal::CxVerb::TakeTarget: return a.value.ends_with('@');
            case internal::CxVerb::SetVerbFrom:
                if (a.value.empty()) return true;
                break;
            case internal::CxVerb::TakePrevTarget:
                return word->prev != nullptr && HoldsStem(f, origin, scanned, row, n, word->prev);
            default: break;
        }
    }
    return word->selected >= 0 && ItemLemma(f, word, word->selected) != word->EntryText(word->selected);
}

// Whether a row leaves such a stem on a word of a plain row, which has no ending (a user's する 라자미 in 意地悪をする).
bool StemWithoutEnding(Flusher& f, Item* origin, Item* scanned, const internal::CxRow& row) {
    return std::ranges::any_of(row.actions, [&](const internal::CxAction& a) {
        const Item* it = Neighbour(a.scanned ? scanned : origin, a.delta);
        return it != nullptr && it->Fixed() && it->DirectGroup() == nullptr &&
               HoldsStem(f, origin, scanned, row, row.actions.size(), it);
    });
}

// An action may change the candidates, targets and endings of words but no surface and no link of the
// chain: RunConstructions numbers the surfaces of the chain once per pass.
void Apply(Flusher& f, const ConstructionTable& t, Item* origin, Item* scanned, const internal::CxAction& a,
           Selection source) {
    Item* it = Neighbour(a.scanned ? scanned : origin, a.delta);
    if (it == nullptr) return;
    Changed(f.constructions, it);
    switch (a.verb) {
        case internal::CxVerb::SelectLemma:
        case internal::CxVerb::SelectTarget: {
            const int count = static_cast<int>(it->group->entries.size());
            for (int slot = 0; slot < count; slot++) {
                const bool match = a.verb == internal::CxVerb::SelectLemma ? MatchesLiteral(ItemLemma(f, it, slot), a.value)
                                                                           : MatchesLiteral(it->EntryText(slot), a.value);
                if (match) {
                    it->SelectCandidate(slot, source);
                    break;
                }
            }
            break;
        }
        case internal::CxVerb::CopyWord: {
            // The copy takes the word of the last copy of its run (なんでなんで 왜 왜).
            // Not before a particle or a copula, whose word the last copy may read in a bound form
            // (まさかまさかの 설마 뜻밖의, ばかりばかりだ), nor from a last copy that writes nothing.
            const Item* last = internal::LastCopy(it);
            if (last == it || last->selected < 0 || it->selected < 0 || last->EntryText(last->selected).empty()) break;
            if (const Item* n = last->next; n != nullptr && n->selected >= 0) {
                if (const Entry* e = n->group->At(n->selected); e != nullptr && e->cls == 'P') break;
            }
            const std::string lemma = ItemLemma(f, last, last->selected);
            if (lemma == ItemLemma(f, it, it->selected)) break;
            bool found = false;
            for (int slot = 0; slot < static_cast<int>(it->group->entries.size()) && !found; slot++) {
                if (ItemLemma(f, it, slot) == lemma) {
                    it->SelectCandidate(slot, source);
                    found = true;
                }
            }
            // A pass may have rewritten the candidate the last copy reads (なんで 어째서 at the
            // start of a sentence): the copy then writes the last copy's Korean.
            if (!found) it->AssignEntrySurface(it->selected, std::string(last->EntryText(last->selected)), source);
            break;
        }
        case internal::CxVerb::CopyEnding: {
            // The copy takes the ending of the last copy of its run (copies rows). A copy reads
            // its own word: the same word may be written apart before a particle (私、私が 나, 내가).
            const Item* last = internal::LastCopy(it);
            if (last == it || last->selected < 0 || it->selected < 0 ||
                it->EntryText(it->selected) != last->EntryText(last->selected)) {
                break;
            }
            // The ending of the same kind as the last copy's: the slot with its code and Korean,
            // or the chosen slot of that code rewritten to its Korean.
            const int from = last->DirectIndex(), to = it->DirectIndex();
            if (from < 0 || to < 0) break;
            const std::string_view code = last->DirectCode(from), ending = last->DirectText(from);
            // Only an ending that starts with its form (6, 1고): a rule's own marker belongs to
            // the words after the last copy (照れ照れになり).
            if (ending.empty() || !text::IsDigit(static_cast<unsigned char>(ending[0])) ||
                (it->DirectCode(to) == code && it->DirectText(to) == ending)) {
                break;
            }
            int same = -1;
            for (int slot = 0; slot < it->DirectCount() && same < 0; slot++) {
                if (it->DirectCode(slot) == code && it->DirectText(slot) == ending) same = slot;
            }
            if (same >= 0) {
                it->SetDirectIndex(same, source);
            } else if (it->DirectCode(to) == code) {
                it->AssignDirectSlot(to, ending, source);
            }
            break;
        }
        case internal::CxVerb::TakeTarget: TakeTarget(it, At(it->Code(it->selected), 0), a.value, source); break;
        case internal::CxVerb::SetTarget: it->AssignEntrySurface(it->selected, a.value, source); break;
        case internal::CxVerb::AppendTarget:
            // The word keeps its candidate; -why names the row that wrote after it.
            it->appended += a.value;
            it->choice = source;
            break;
        case internal::CxVerb::PrependTarget:
            it->AssignEntrySurface(it->selected, a.value + std::string(it->EntryText(it->selected)), source);
            break;
        case internal::CxVerb::SetEnding: it->AssignDirectSlot(it->DirectIndex(), a.value, source); break;
        case internal::CxVerb::TakePrevTarget: {
            // The word writes the Korean of the word before it, which then writes nothing, word or
            // ending: the predicate moves onto this word's ending (堂々と + している 당당하다).
            Item* prev = it->prev;
            if (prev == nullptr || prev->selected < 0 || it->selected < 0) break;
            Changed(f.constructions, prev);
            it->AssignEntrySurface(it->selected, std::string(prev->EntryText(prev->selected)), source);
            prev->AssignEntrySurface(prev->selected, std::string(), source);
            if (const int at = prev->DirectIndex(); at >= 0) prev->AssignDirectSlot(at, std::string(), source);
            break;
        }
        case internal::CxVerb::ClipEnding:
        case internal::CxVerb::DrawEnding: {
            // The mark after the ending, or after the word that has none; the restore stage writes the
            // clip as ㅅ closing the last syllable (아팟, 안됏) and the lengthening as ~ at the end of
            // the phrase (대단해~).
            const char32_t mark = a.verb == internal::CxVerb::ClipEnding ? output::kClipMark : output::kLengthenMark;
            if (const int at = it->DirectIndex(); at >= 0) {
                std::string ending(it->DirectText(at));
                text::AppendRune(ending, mark);
                it->AssignDirectSlot(at, ending, source);
            } else if (it->selected >= 0) {
                std::string word(it->EntryText(it->selected));
                text::AppendRune(word, mark);
                it->AssignEntrySurface(it->selected, word, source);
            }
            break;
        }

        case internal::CxVerb::ReplaceHead: {
            const std::string_view target = it->EntryText(it->selected);
            if (target.starts_with(a.value)) {
                it->AssignEntrySurface(it->selected, a.with + std::string(target.substr(a.value.size())), source);
            }
            break;
        }
        case internal::CxVerb::ReplaceEndingHead: {
            const Entry* e = it->DirectEntry(it->DirectIndex());
            if (e != nullptr && e->dst.starts_with(a.value)) {
                it->AssignDirectSlot(it->DirectIndex(), a.with + e->dst.substr(a.value.size()), source);
            }
            break;
        }
        case internal::CxVerb::ReplaceEndingTail: {
            const Entry* e = it->DirectEntry(it->DirectIndex());
            if (e != nullptr && e->dst.ends_with(a.value)) {
                it->AssignDirectSlot(it->DirectIndex(), e->dst.substr(0, e->dst.size() - a.value.size()) + a.with, source);
            }
            break;
        }
        case internal::CxVerb::MapEndingTail: {
            // The longest tail of the map that the ending's Korean ends in is replaced by its pair.
            const Entry* e = it->DirectEntry(it->DirectIndex());
            if (e == nullptr) break;
            const std::pair<std::string, std::string>* best = nullptr;
            for (const auto& pair : t.maps[static_cast<std::size_t>(a.map)].pairs) {
                if (e->dst.ends_with(pair.first) && (best == nullptr || pair.first.size() > best->first.size())) best = &pair;
            }
            if (best != nullptr) {
                it->AssignDirectSlot(it->DirectIndex(), e->dst.substr(0, e->dst.size() - best->first.size()) + best->second,
                                     source);
            }
            break;
        }
        case internal::CxVerb::MapTargetTail: {
            // The same on the Korean of the selected candidate (돕겠습니다 → 돕겠으니까요).
            const std::string target(it->EntryText(it->selected));
            const std::pair<std::string, std::string>* best = nullptr;
            for (const auto& pair : t.maps[static_cast<std::size_t>(a.map)].pairs) {
                if (target.ends_with(pair.first) && (best == nullptr || pair.first.size() > best->first.size())) best = &pair;
            }
            if (best != nullptr) {
                it->AssignEntrySurface(it->selected, target.substr(0, target.size() - best->first.size()) + best->second, source);
            }
            break;
        }
        case internal::CxVerb::MapLemma:
        case internal::CxVerb::MapTarget: {
            const std::string key =
                a.verb == internal::CxVerb::MapLemma ? ItemLemma(f, it, it->selected) : std::string(it->EntryText(it->selected));
            for (const auto& [from, to] : t.maps[static_cast<std::size_t>(a.map)].pairs) {
                if (from == key) {
                    it->AssignEntrySurface(it->selected, to, source);
                    break;
                }
            }
            break;
        }
        case internal::CxVerb::SelectMap: {
            const std::string key = ItemLemma(f, it, it->selected);
            for (const auto& [from, to] : t.maps[static_cast<std::size_t>(a.map)].pairs) {
                if (from != key) continue;
                const int count = static_cast<int>(it->group->entries.size());
                for (int slot = 0; slot < count; slot++) {
                    if (ItemLemma(f, it, slot) == to) {
                        it->SelectCandidate(slot, source);
                        break;
                    }
                }
                break;
            }
            break;
        }
        case internal::CxVerb::SetVerb:
            it->AssignEntrySurface(it->selected, output::Conjugating(a.value, VerbSigil(it), "", f.families).target, source);
            break;
        case internal::CxVerb::SetVerbFrom: {
            // A translation that ends in the old tail is the verb whose dictionary form is its head
            // and the new tail (기다리게 &C6@ with "게 &C6@" "다" is 기다리다).
            const std::string_view target = it->EntryText(it->selected);
            // The head may be empty when the new tail is a verb of its own (시&AQ@ with "시&AQ@" "하다").
            const std::string lemma = target.ends_with(a.value)
                                          ? std::string(target.substr(0, target.size() - a.value.size())) + a.with
                                          : std::string();
            if (lemma.size() > std::string_view("다").size()) {
                // A stem whose class its spelling leaves open (붙이다: 붙여 or 붙이어) is a regular one.
                output::Conjugated c = output::Conjugating(lemma, VerbSigil(it), "", f.families);
                if (c.target.empty()) c = output::Conjugating(lemma, VerbSigil(it), "규칙", f.families);
                if (!c.target.empty()) it->AssignEntrySurface(it->selected, c.target, source);
            }
            break;
        }
        case internal::CxVerb::SetActive:
            // The verb is written in the plain voice: its Korean without the passive, the causative,
            // the potential or the causative-passive (읽혀지다, 읽게 하다, 읽을 수 있다, 읽게 되다 → 읽다).
            if (it->DetailRecord() == 1 || it->DetailRecord() == 2 || it->DetailRecord() == 4 || it->DetailRecord() == 5) {
                it->detail->record = 0;
                if (Entry* e = it->group->At(it->selected)) e->targetChoice = source;
                it->choice = source;
            }
            break;
        case internal::CxVerb::SetBaseVerb:
            // A dictionary word read as the passive of a verb is written as that verb (PassiveBaseVerb).
            if (std::string verb = PassiveBaseVerb(f, it->group->surface); !verb.empty()) {
                it->AssignEntrySurface(it->selected, verb, source);
            }
            break;
        case internal::CxVerb::SetSound: {
            if (std::string sound = text::FromKana(it->group->surface, text::Preset::Fan); !sound.empty()) {
                it->AssignEntrySurface(it->selected, sound, source);
            }
            break;
        }
    }
}

}  // namespace

void RunConstructions(Flusher& f, std::size_t pass, bool (*skip)(std::string_view name)) {
    internal::RunConstructions(f, internal::BuiltinConstructions(), pass, skip);
}

void internal::RunConstructions(Flusher& f, const ConstructionTable& t, std::size_t pass,
                                bool (*skip)(std::string_view name)) {
    if (pass >= t.afterPass.size()) return;
    rules::Tally* tally = f.w.settings.ruleTally;
    if (tally != nullptr && tally->constructionRuns.size() < t.rows.size()) {
        tally->constructionRuns.resize(t.rows.size());
        tally->constructionFires.resize(t.rows.size());
    }
    if (t.afterPass[pass].empty()) return;
    // The actions change no surface and no link of the chain.
    internal::BeginCopyRuns();
    Flusher::Constructions& c = f.constructions;
    if (c.atomValues.size() < t.atoms.size()) c.atomValues.resize(t.atoms.size());
    constexpr uint32_t kNoSurface = UINT32_MAX;
    c.surfaces.clear();
    c.items.clear();
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        const auto found = t.surfaces.find(std::string_view(it->group->surface));
        c.surfaces.push_back(found != t.surfaces.end() ? found->second : kNoSurface);
        it->constructionPlace = static_cast<uint32_t>(c.items.size());
        c.items.push_back(it);
    }
    c.lasting = std::ranges::none_of(c.items, [](const Item* x) { return x->w != nullptr && x->w->RubyPart(x->tokenIndex) == 1; });
    c.leaves = std::bit_ceil(std::max<std::size_t>(c.items.size(), 1));
    c.changes.assign(2 * c.leaves, 0);
    // The epochs: the stretches of this run between rows that fire. The places where an anchor holds
    // are found once in an epoch, or once in the run for one that reads what no action changes
    // (FixedField).
    if (c.slotEpochs.size() < t.anchorAtoms.size()) {
        c.slotEpochs.resize(t.anchorAtoms.size());
        c.slotPlaces.resize(t.anchorAtoms.size());
    }
    const auto nextEpoch = [&c] {
        if (++c.epoch == UINT32_MAX) {
            std::ranges::fill(c.slotEpochs, 0);
            for (auto& values : c.scanValues) std::ranges::fill(values, Flusher::Constructions::ScanValue{});
            std::ranges::fill(c.changes, 0);
            c.epoch = 1;
            c.epochStart = 1;
            c.changedEpoch = 0;
        }
    };
    nextEpoch();
    c.epochStart = c.epoch;
    const auto slotPlaces = [&](uint32_t slot) -> const std::vector<uint32_t>& {
        std::vector<uint32_t>& places = c.slotPlaces[slot];
        const CxAtom& a = t.atoms[t.anchorAtoms[slot]];
        if (c.slotEpochs[slot] < (FixedField(a.field) ? c.epochStart : c.epoch)) {
            places.clear();
            for (std::size_t at = 0; at < c.items.size(); at++) {
                if (Holds(f, c.items[at], a)) places.push_back(static_cast<uint32_t>(at));
            }
            c.slotEpochs[slot] = c.epoch;
        }
        return places;
    };
    // Adds to out the families from on after the pass, with the places of the words, where an anchor
    // of values holds.
    const internal::CxPassIndex& index = t.passIndex[pass];
    const auto probe = [&](const internal::CxValueIndex& values, uint32_t from, std::vector<std::pair<uint32_t, uint32_t>>& out) {
        for (std::size_t at = 0; at < c.items.size(); at++) {
            const Item* x = Neighbour(static_cast<const Item*>(c.items[at]), values.delta);
            std::string_view v;
            if (x == nullptr || !FieldValue(f, x, values.field, c.lemma, v)) continue;
            const auto add = [&](const internal::CxTrie& trie, uint32_t first, uint32_t count) {
                for (uint32_t k = first; k < first + count; k++) {
                    if (const uint32_t family = trie.families[k]; family >= from) out.emplace_back(family, static_cast<uint32_t>(at));
                }
            };
            // From the start: the keys v starts with, then those it equals or starts; from the end:
            // those it ends with; from each byte: those it holds.
            const auto walk = [&](const internal::CxTrie& trie, std::size_t start, bool reversed) {
                if (v.size() - start >= 3) {
                    const std::size_t head = reversed ? v.size() - start - 3 : start;
                    const auto byte = [&](std::size_t k) { return static_cast<uint8_t>(v[head + k]); };
                    if (!trie.Head(byte(0), byte(1), byte(2))) return;
                }
                uint32_t node = 0;
                for (std::size_t k = start;; k++) {
                    const internal::CxTrie::Node& n = trie.nodes[node];
                    add(trie, n.part, n.partCount);
                    if (k == v.size()) {
                        add(trie, n.whole, n.wholeCount);
                        add(trie, n.within, n.withinCount);
                        return;
                    }
                    const auto byte = static_cast<uint8_t>(v[reversed ? v.size() - 1 - k : k]);
                    const auto edges = std::span(trie.edges).subspan(n.edges, n.edgeCount);
                    const auto edge = std::ranges::lower_bound(edges, byte, {}, [](const auto& e) { return e.first; });
                    if (edge == edges.end() || edge->first != byte) return;
                    node = edge->second;
                }
            };
            if (!values.forward.families.empty()) walk(values.forward, 0, false);
            if (!values.backward.families.empty()) walk(values.backward, 0, true);
            if (!values.inner.families.empty()) {
                for (std::size_t start = 0; start <= v.size(); start++) walk(values.inner, start, false);
            }
        }
    };
    const auto settle = [](std::vector<std::pair<uint32_t, uint32_t>>& v) {
        std::ranges::sort(v);
        const auto [first, last] = std::ranges::unique(v);
        v.erase(first, last);
    };
    // The candidates of the anchors no action changes, once a run.
    c.candidates.clear();
    if (tally == nullptr) {
        for (const internal::CxValueIndex& values : index.values) {
            if (values.fixed) probe(values, 0, c.candidates);
        }
        for (const auto& [slot, family] : index.slots) {
            for (const uint32_t at : slotPlaces(slot)) c.candidates.emplace_back(family, at);
        }
        settle(c.candidates);
    }
    // The candidates of the other anchors, while no row of this run has fired (then a family tries
    // them on each word: finding them anew for the whole chain after each row that fires would take
    // time in the square of its length where rows fire often).
    const auto changed = [&] {
        if (c.changedEpoch == c.epoch) return;
        c.changed.clear();
        for (const internal::CxValueIndex& values : index.values) {
            if (!values.fixed) probe(values, 0, c.changed);
        }
        for (const auto& [slot, family] : index.changing) {
            for (const uint32_t at : slotPlaces(slot)) c.changed.emplace_back(family, at);
        }
        settle(c.changed);
        c.changedEpoch = c.epoch;
    };
    // The families in order, each from the next that has a candidate, no anchors or, once a row has
    // fired, anchors a row may change (rule counts: each).
    const std::size_t count = t.afterPass[pass].size();
    auto next = c.candidates.begin();
    std::size_t open = 0, changer = 0;  // into index.open and index.changers
    for (std::size_t place = 0; place < count; place++) {
        if (tally == nullptr) {
            std::size_t ahead = next != c.candidates.end() ? next->first : count;
            while (open < index.open.size() && index.open[open] < place) open++;
            if (open < index.open.size()) ahead = std::min<std::size_t>(ahead, index.open[open]);
            if (c.epoch != c.epochStart) {
                while (changer < index.changers.size() && index.changers[changer] < place) changer++;
                if (changer < index.changers.size()) ahead = std::min<std::size_t>(ahead, index.changers[changer]);
            } else if (index.changes) {
                changed();
                const auto e = std::ranges::lower_bound(c.changed, std::pair(static_cast<uint32_t>(place), uint32_t{0}));
                if (e != c.changed.end()) ahead = std::min<std::size_t>(ahead, e->first);
            }
            if (ahead >= count) break;
            place = ahead;
        }
        const internal::CxFamily& family = t.families[static_cast<std::size_t>(t.afterPass[pass][place])];
        const auto first = next;
        while (next != c.candidates.end() && next->first == place) ++next;
        if (skip != nullptr && skip(family.name)) continue;
        const auto tryAt = [&](std::size_t at) {
            Item* it = c.items[at];
            const uint32_t surface = c.surfaces[at];
            if (family.guardKeyed && !std::ranges::binary_search(family.guardSurfaces, surface)) return;
            Try(f, it);
            if (family.guard != internal::kNoGuard && !Eval(f, t, family.guard, it)) return;
            // Rule counts try every row.
            const std::vector<int>* rows = &family.rows;
            if (family.indexed && tally == nullptr) {
                rows = &family.open;
                if (surface != kNoSurface) {
                    const auto found =
                        std::ranges::lower_bound(family.bySurface, surface, {}, [](const auto& e) { return e.first; });
                    if (found != family.bySurface.end() && found->first == surface) rows = &found->second;
                }
                if (rows->empty()) return;
            }
            // An atom all rows need that is false here: none fires (rule counts try every row).
            if (tally == nullptr &&
                !std::ranges::all_of(family.shared, [&](uint32_t a) { return Held(f, t, it, a); }))
                return;
            for (const int r : *rows) {
                const internal::CxRow& row = t.rows[static_cast<std::size_t>(r)];
                if (skip != nullptr && skip(row.id)) continue;
                bool fired = Eval(f, t, row.root, it);
                // The chain is the flusher's; the conditions read it through const pointers.
                Item* found = fired && row.scans ? const_cast<Item*>(Scanned(f, t, row.root, it)) : nullptr;
                fired = fired && !StemWithoutEnding(f, it, found, row);
                if (tally != nullptr) {
                    tally->constructionRuns[static_cast<std::size_t>(r)]++;
                    if (fired) tally->constructionFires[static_cast<std::size_t>(r)]++;
                }
                if (!fired) continue;
                for (const internal::CxAction& a : row.actions) Apply(f, t, it, found, a, {Provenance::Rewrite, r});
                nextEpoch();
                break;
            }
        };
        // A word tries the family only where an anchor holds (rule counts try every row, and every word).
        const internal::CxAnchors& anchors = family.anchors;
        if (tally != nullptr || !anchors.found) {
            for (std::size_t at = 0; at < c.items.size(); at++) tryAt(at);
            continue;
        }
        // The candidates, with those of the anchors a row may change: found once, until a row fires in
        // this run; then tried on each word as the family reaches it.
        const auto family32 = static_cast<uint32_t>(place);
        if (!anchors.changing.empty() && c.epoch != c.epochStart) {
            auto fixed = first;
            for (std::size_t at = 0; at < c.items.size(); at++) {
                bool hit = fixed != next && fixed->second == at;
                if (hit) ++fixed;
                hit = hit || std::ranges::any_of(anchors.changing, [&](uint32_t a) { return Holds(f, c.items[at], t.atoms[a]); });
                if (hit) tryAt(at);
            }
            continue;
        }
        c.visit.clear();
        for (auto e = first; e != next; ++e) c.visit.push_back(e->second);
        if (!anchors.changing.empty()) {
            changed();
            const auto low = std::ranges::lower_bound(c.changed, std::pair(family32, uint32_t{0}));
            const auto high = std::ranges::lower_bound(c.changed, std::pair(family32 + 1, uint32_t{0}));
            for (auto e = low; e != high; ++e) c.visit.push_back(e->second);
            std::ranges::sort(c.visit);
            const auto [dup, end] = std::ranges::unique(c.visit);
            c.visit.erase(dup, end);
        }
        const uint32_t epoch = c.epoch;
        for (std::size_t k = 0; k < c.visit.size(); k++) {
            tryAt(c.visit[k]);
            // A row fired: the anchors a row may change are tried on each word after this one.
            if (!anchors.changing.empty() && c.epoch != epoch) {
                auto fixed = std::lower_bound(first, next, std::pair(family32, c.visit[k] + 1));
                for (std::size_t at = c.visit[k] + 1; at < c.items.size(); at++) {
                    bool hit = fixed != next && fixed->second == at;
                    if (hit) ++fixed;
                    hit = hit || std::ranges::any_of(anchors.changing, [&](uint32_t a) { return Holds(f, c.items[at], t.atoms[a]); });
                    if (hit) tryAt(at);
                }
                break;
            }
        }
    }
    c.word = nullptr;
}

std::string_view ConstructionId(int index) {
    const ConstructionTable& t = internal::BuiltinConstructions();
    if (index < 0 || static_cast<std::size_t>(index) >= t.rows.size()) return {};
    return t.rows[static_cast<std::size_t>(index)].id;
}

}  // namespace hdTrans::word
