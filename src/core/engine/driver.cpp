#include "core/engine/driver.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/dict/char_readings.h"
#include "core/dict/classes.h"
#include "core/dict/row_readings.h"
#include "core/engine/glue.h"
#include "core/engine/resolve.h"
#include "core/engine/rules.h"
#include "core/engine/wrapped.h"
#include "core/filter/filter.h"
#include "core/names/document.h"
#include "core/names/registry.h"
#include "core/names/ruby.h"
#include "core/output/cleanup.h"
#include "core/output/compose.h"
#include "core/pipeline/normalize.h"
#include "core/pipeline/protect.h"
#include "core/pipeline/restore.h"
#include "core/pipeline/ruby_reading.h"
#include "core/pipeline/runes.h"
#include "core/pipeline/segment.h"
#include "core/pipeline/sound.h"
#include "core/pipeline/speech.h"
#include "core/register/retrofit.h"
#include "core/tokenizer/tokenize.h"
#include "core/text/hangul.h"
#include "core/text/lines.h"
#include "core/text/unicode.h"
#include "core/text/kana.h"
#include "core/text/utf8.h"
#include "core/userdict/userdict.h"
#include "core/word/conjugation.h"
#include "core/word/flush.h"
#include "core/word/util.h"

namespace hdTrans::internal {

namespace {

// The class digit of a dictionary candidate ('4' a verb, '1' a noun, '2' a particle).
char ClassOf(const dict::Candidate& c) {
    return c.codes ? c.codes->part.ClassDigit() : '\0';
}

// Whether the dictionary has an ending row whose key is text (こと, もの, ところ): a noun
// that the ending of the word before it reads with it.
bool EndingKey(const dict::Snapshot& snap, std::string_view text) {
    const dict::Candidates found = snap.GetWordInfo(text, dict::LookupMode::VerbEnding, dict::LookupContext{});
    return std::any_of(found.list.begin(), found.list.end(),
                       [&](const dict::Candidate& c) { return c.source == text; });
}

// The first word of the word analysis of base + kana when it is a verb or adjective that
// starts the text and takes some of the kana; null otherwise.
const word::Item* InflectedBase(const word::Analysis& analysis, std::size_t base) {
    if (analysis.sentences.empty()) return nullptr;
    const word::Item* first = analysis.sentences.front().chain.head;
    if (first == nullptr || first->tokenIndex != 0 || first->start != 0) return nullptr;
    const int kind = first->detail->cls;
    if (kind != word::kDetailVerb && kind != word::kDetailKeiyo) return nullptr;
    return static_cast<std::size_t>(first->length) > base ? first : nullptr;
}

// The Korean of the candidates of class digit cls whose key is text.
std::vector<std::string_view> Targets(const dict::Snapshot& snap, std::string_view text, char cls) {
    std::vector<std::string_view> out;
    for (const dict::Candidate& c : snap.GetWordInfo(text, dict::LookupMode::General, dict::LookupContext{}).list) {
        if (c.source == text && ClassOf(c) == cls) out.push_back(c.target);
    }
    return out;
}

// Whether the verb stem group of base and the particle that starts kana conjugates as する,
// ずる, くる or 来る (kind 9, 10, 11 or 13 of its part code "429"), no local rule reads it, and
// a Korean of it splits into a noun of base, the particle and the verb (word::IdiomNoun): the
// word stage reads it around the ruby tags (word::RubyIdiomVerb: 声が 목소리가 들&AA@).
bool SplitIdiomStem(const dict::Snapshot& snap, const word::Group& group, std::string_view base, std::string_view kana) {
    if (std::any_of(group.entries.begin(), group.entries.end(), [](const word::Entry* e) { return e->ruleId > 0; })) {
        return false;
    }
    const std::vector<std::string_view> nouns = Targets(snap, base, '1');
    const std::vector<std::string_view> particles = Targets(snap, kana.substr(0, text::DecodeRune(kana).size), '2');
    return std::any_of(group.entries.begin(), group.entries.end(), [&](const word::Entry* e) {
        if (e->code.size() < 3) return false;
        const char kind = e->code[2];
        return (kind == '9' || kind == ':' || kind == ';' || kind == '=') && word::IdiomNoun(e->dst, nouns, particles) >= 0;
    });
}

// Whether the word analysis of kana alone starts with a verb, or with a particle and a verb: the
// light verb that word::RubyIdiomVerb reads after a ruby base (がした, にした; not がしない,
// whose しな is no verb there).
bool StartsLightVerb(const dict::Snapshot& snap, std::string_view kana) {
    tokenizer::Tokens tokens;
    tokenizer::Tokenize(kana, tokens);
    word::Settings settings;
    settings.text = true;
    word::Arena arena;
    word::Analysis analysis;
    word::Analyze(tokens, snap, dict::LookupContext{}, settings, arena, analysis);
    if (analysis.sentences.empty()) return false;
    const word::Item* it = analysis.sentences.front().chain.head;
    if (it != nullptr && it->Code(0).starts_with("2")) it = it->next;
    return it != nullptr && it->detail->cls == word::kDetailVerb;
}

// The bytes of base + kana that the inflected base word takes when the next word inside the
// kana is a dictionary noun that is not also an ending (掬った|まぐろ, not 躓いてるって|こと)
// or an auxiliary verb (Ds, Du, Da: 庇って|くれた, 囚われて|いる); 0 otherwise. Endings read
// with the word (呟いたあと, 寂しいけれど) and verbs it compounds with (尋ね|かける) stay with it.
std::size_t BaseWordEnd(const dict::Snapshot& snap, std::string_view text, const word::Item& first) {
    const auto end = static_cast<std::size_t>(first.length);
    const word::Item* next = first.next;
    if (end >= text.size() || next == nullptr || next->tokenIndex != 0 || static_cast<std::size_t>(next->start) != end) {
        return 0;
    }
    const std::string_view code = next->Code(0);
    const char cls = code.empty() ? '\0' : code[0];
    if (cls == '1') return word::Has(next->GAttr(0), "Nm") || EndingKey(snap, next->group->surface) ? 0 : end;
    if (cls != '4') return 0;
    for (int i = 0; next->group->At(i) != nullptr; i++) {
        const std::string_view g = next->GAttr(i);
        if (word::Has(g, "Ds") || word::Has(g, "Du") || word::Has(g, "Da")) return end;
    }
    return 0;
}

// How the dictionary reads a ruby base with the kana after it (pipeline::JoinBraceRuby).
pipeline::BaseReading ReadBase(const void* context, std::string_view base, std::string_view kana) {
    const auto& snap = *static_cast<const dict::Snapshot*>(context);
    const std::string text = std::string(base) + std::string(kana);
    const std::size_t okurigana = base.size() + text::DecodeRune(kana).size;
    pipeline::BaseReading r;
    const dict::Candidates found = snap.GetWordInfo(text, dict::LookupMode::General, dict::LookupContext{});
    for (const dict::Candidate& c : found.list) {
        const char cls = ClassOf(c);
        if (cls == '4' || cls == '7' || cls == '8') r.continues = r.continues || c.source.size() >= base.size();
    }

    tokenizer::Tokens tokens;
    tokenizer::Tokenize(text, tokens);
    word::Settings settings;
    settings.text = true;
    word::Arena arena;
    word::Analysis analysis;
    word::Analyze(tokens, snap, dict::LookupContext{}, settings, arena, analysis);
    if (const word::Item* first = InflectedBase(analysis, base.size())) {
        // A stem key that goes on into the kana past their first character is an idiom
        // (人気があ), not the base's inflection, and so is a key that takes the first kana
        // as the particle of a noun before する or 来る (声がした, 手にした).
        const std::size_t key = static_cast<std::size_t>(first->group->length);
        r.inflected = key <= okurigana &&
                     !(key > base.size() && SplitIdiomStem(snap, *first->group, base, kana) && StartsLightVerb(snap, kana));
        // The end cuts the kana, so it must fall inside them on a character boundary.
        const std::size_t end = BaseWordEnd(snap, text, *first);
        if (end > base.size() && end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) != 0x80) {
            r.wordEnd = end - base.size();
        }
    }
    return r;
}

// The dictionary for pipeline::DropRubyReadings, and the readings it left the lookup to follow.
struct RubyLookup {
    const dict::Snapshot& snap;
    std::string_view line;  // as written
    dict::RubyReadings read{};
    dict::RubyReadings names{};  // names read by their ruby
    dict::StemReadings stems{};  // verbs and adjectives read by their ruby
    std::set<std::string, std::less<>> mixed{};  // the keys of stems that the line reads in more than one way
    std::set<std::string, std::less<>> words{};  // the bases of one kanji read as words of their own
    std::map<char32_t, std::vector<std::size_t>> places{};  // where each character of the line stands
    std::map<std::string, bool, std::less<>> single{};     // what StandsOnce said of each base
};

const dict::Snapshot& SnapOf(const void* context) { return static_cast<const RubyLookup*>(context)->snap; }

// ReadBase(...).inflected for pipeline::DropRubyReadings.
bool InflectsRubyBase(const void* context, std::string_view base, std::string_view kana) {
    return ReadBase(&SnapOf(context), base, kana).inflected;
}

// Whether base is a word of the base dictionary, not a person or a place of any, for pipeline::DropRubyReadings.
bool CommonRubyBase(const void* context, std::string_view base) {
    const auto& snap = SnapOf(context);
    if (snap.NamePerson(base)) return false;
    bool word = false;
    for (const dict::Candidate& c : snap.RetrieveRecords(base, dict::LookupMode::General)) {
        if (c.source != base || c.codes == nullptr) continue;
        if (c.codes->sem.HasCode("QPN") || c.codes->sem.HasCode("QCT")) return false;
        word = true;
    }
    return word;
}

// The start of after that a key over a base with ruby may take.
std::string_view Near(std::string_view after) {
    constexpr std::size_t kNear = 48;
    std::size_t end = std::min(after.size(), kNear);
    while (end < after.size() && (static_cast<unsigned char>(after[end]) & 0xC0) == 0x80) end--;
    return after.substr(0, end);
}

// Whether the kana after base, read as reading, are its okurigana and not a particle (笑《わら》う, not 実《み》の).
bool RubyInflects(const dict::Snapshot& snap, std::string_view base, std::string_view reading, std::string_view after) {
    const char32_t next = after.empty() ? U'\0' : text::DecodeRune(after).cp;
    if (next < U'ぁ' || next > U'ゖ') return false;
    const bool noun = snap.NounReadAs(base, reading);
    const bool okurigana = pipeline::internal::OkuriganaOf(base, reading, after);
    if (noun != okurigana) return okurigana;
    return ReadBase(&snap, base, pipeline::internal::HiraganaStart(Near(after))).inflected;
}

// The size of the honorific after starts with; 0 for none.
std::size_t HonorificSize(std::string_view after) {
    std::size_t size = 0;
    for (const std::string_view h : dict::ClassMembers(HDTRANS_CLASS("honorific.constraint"))) {
        if (after.starts_with(h)) size = std::max(size, h.size());
    }
    return size;
}

// Where base stands in the line, by its first character.
const std::vector<std::size_t>& PlacesOf(RubyLookup& lookup, std::string_view base) {
    if (lookup.places.empty()) {
        for (std::size_t p = 0; p < lookup.line.size();) {
            const text::Rune r = text::DecodeRune(lookup.line.substr(p));
            lookup.places[r.cp].push_back(p);
            p += r.size;
        }
    }
    return lookup.places[text::DecodeRune(base).cp];
}

// Whether base is the end of a word whose start is written in katakana (サボ子), first where it stands in line.
bool EndsKatakana(RubyLookup& lookup, std::string_view base) {
    const std::vector<std::size_t>& places = PlacesOf(lookup, base);
    const auto at = std::find_if(places.begin(), places.end(), [&](std::size_t p) { return lookup.line.substr(p).starts_with(base); });
    if (at == places.end() || *at == 0) return false;
    const char32_t last = pipeline::internal::LastRune(lookup.line.substr(0, *at)).cp;
    return last >= U'ァ' && last <= U'ー';
}

// Whether base stands once in line outside longer words of the dictionary (子 beside 女子, 陰 beside 陰陽師).
bool StandsOnce(RubyLookup& lookup, std::string_view base) {
    if (const auto known = lookup.single.find(base); known != lookup.single.end()) return known->second;
    const dict::Snapshot& snap = lookup.snap;
    const std::string_view line = lookup.line;
    constexpr int kBack = 4;  // kanji before base that a word around it may start with
    const auto inWord = [&](size_t at) {
        const text::Rune next = at + base.size() < line.size() ? text::DecodeRune(line.substr(at + base.size())) : text::Rune{};
        if (text::IsKanji(next.cp) && snap.WordAt(Near(line.substr(at))) > base.size()) return true;
        size_t start = at;
        for (int k = 0; k < kBack && start > 0; k++) {
            const text::Rune last = pipeline::internal::LastRune(line.substr(0, start));
            if (!text::IsKanji(last.cp)) break;
            start -= last.size;
            if (snap.WordAt(Near(line.substr(start))) >= at + base.size() - start) return true;
        }
        return false;
    };
    int count = 0;
    for (const std::size_t at : PlacesOf(lookup, base)) {
        if (count > 1) break;
        count += line.substr(at).starts_with(base) && !inWord(at);
    }
    return lookup.single.emplace(base, count <= 1).first->second;
}

// Whether a plain entry, which the lookup takes before the rows, holds base.
bool HasPlainEntry(const dict::Snapshot& snap, std::string_view base) {
    const std::vector<const dict::UserEntry*> entries = snap.TextPlain().Search(base, dict::LookupMode::General);
    return std::any_of(entries.begin(), entries.end(), [&](const dict::UserEntry* e) { return e->key == base; });
}

// The character before base, over the markup of its ruby (三{rb}日); 0 for none.
char32_t CharacterBefore(RubyLookup& lookup, std::string_view base) {
    constexpr std::size_t kMarkup = 48;
    for (const std::size_t at : PlacesOf(lookup, base)) {
        if (!lookup.line.substr(at).starts_with(base)) continue;
        std::string_view before = lookup.line.substr(0, at);
        const auto open = [&](std::string_view tag) {
            const std::size_t from = before.rfind(tag);
            if (from != std::string_view::npos && before.size() - from <= kMarkup) before = before.substr(0, from);
        };
        if (before.ends_with("{rb}")) before.remove_suffix(std::string_view("{rb}").size());
        else if (before.ends_with(">")) open("<");
        else if (before.ends_with("]")) open("[");
        if (before.ends_with("{/rt}")) open("{rt}");
        if (before.ends_with("{/rb}")) before.remove_suffix(std::string_view("{/rb}").size());
        return before.empty() ? U'\0' : pipeline::internal::LastRune(before).cp;
    }
    return U'\0';
}

bool IsNumber(char32_t c) {
    constexpr std::u32string_view kNumbers = U"0123456789０１２３４５６７８９〇一二三四五六七八九十百千万億数何";
    return c != U'\0' && kNumbers.find(c) != std::u32string_view::npos;
}

// The ruby over a base at p of line, and where the text after its markup goes on; an empty reading for none.
struct RubyAt {
    std::string_view reading;
    std::size_t end = 0;
};

RubyAt RubyOverPlace(std::string_view line, std::size_t p, std::size_t size) {
    constexpr std::size_t kMarkup = 96;
    const std::size_t end = p + size;
    const std::string_view after = line.substr(end);
    struct Form {
        std::string_view open, close, tail;
    };
    constexpr Form kForms[] = {{"{/rb}{rt}", "{/rt}", ""}, {"<rt>", "</rt>", "</ruby>"}, {"《", "》", ""}, {"（", "）", ""}, {"(", ")", ""}};
    for (const Form& f : kForms) {
        if (!after.starts_with(f.open)) continue;
        const std::size_t close = after.substr(0, kMarkup).find(f.close);
        if (close == std::string_view::npos) break;
        const std::string_view reading = after.substr(f.open.size(), close - f.open.size());
        std::size_t next = close + f.close.size();
        if (after.substr(next).starts_with(f.tail)) next += f.tail.size();
        if (pipeline::internal::HiraganaStart(reading).size() != reading.size()) break;
        return {reading, end + next};
    }
    const std::size_t near = p - std::min(p, kMarkup);
    const std::string_view before = line.substr(near, p - near);
    const auto opened = [&](std::string_view open, std::string_view close) -> std::string_view {
        if (!before.ends_with(close)) return {};
        const std::size_t from = before.rfind(open);
        if (from == std::string_view::npos) return {};
        return pipeline::internal::HiraganaStart(before.substr(from + open.size(), before.size() - close.size() - from - open.size()));
    };
    if (after.starts_with("</R>")) return {opened("<R ", ">"), end + std::string_view("</R>").size()};
    return {opened("[", "]"), end};
}

// Whether the dictionary has a verb or an adjective of base, before the okurigana after, by that reading and others.
bool StemRead(const dict::Snapshot& snap, std::string_view base, std::string_view reading, std::string_view after) {
    constexpr int kOkurigana = 4;  // kana a stem key takes
    const std::string text = std::string(base) + std::string(pipeline::internal::HiraganaStart(Near(after)));
    std::size_t end = base.size();
    for (int n = 0; n <= kOkurigana; n++) {
        const std::string_view source = std::string_view(text).substr(0, end);
        if (snap.StemRows(std::string(reading) + std::string(source.substr(base.size())), text, source, nullptr)) return true;
        if (end >= text.size()) return false;
        end += text::DecodeRune(std::string_view(text).substr(end)).size;
    }
    return false;
}

// StemRead for pipeline::DropRubyReadings.
bool SpellsRubyBase(const void* context, std::string_view base, std::string_view reading, std::string_view after) {
    return StemRead(SnapOf(context), base, reading, after);
}

// Kana take three bytes each in UTF-8.
constexpr std::string_view kHiragana = "あ";
bool EndsInHiragana(std::string_view s) {
    return s.size() >= kHiragana.size() && pipeline::internal::HiraganaStart(s.substr(s.size() - kHiragana.size())).size() == kHiragana.size();
}

// Lets the lookup read base, before the okurigana after, as its ruby where the dictionary has a verb or an adjective of
// another reading too (止《や》めた is not とめた), and base has the same ruby wherever it stands before that kana. Okurigana
// under the ruby (<R やめ>止め</R>た) is okurigana after a shorter base. Whether the dictionary has such a word.
bool ReadStem(RubyLookup& lookup, std::string_view base, std::string_view reading, std::string_view after) {
    const std::string_view written = base, over = reading;
    while (EndsInHiragana(base) && base.size() > kHiragana.size() && reading.size() > kHiragana.size() &&
           reading.ends_with(base.substr(base.size() - kHiragana.size()))) {
        base.remove_suffix(kHiragana.size());
        reading.remove_suffix(kHiragana.size());
    }
    const std::string okurigana = std::string(written.substr(base.size())) + std::string(after);
    const std::string_view next = std::string_view(okurigana).substr(0, static_cast<std::size_t>(text::DecodeRune(okurigana).size));
    const std::string key = std::string(base) + std::string(next);
    if (lookup.stems.contains(key) || lookup.mixed.contains(key)) return true;
    if (!StemRead(lookup.snap, base, reading, okurigana)) return false;
    for (const std::size_t at : PlacesOf(lookup, base)) {
        const std::string_view rest = lookup.line.substr(at);
        if (rest.starts_with(written) && RubyOverPlace(lookup.line, at, written.size()).reading == over) continue;
        const RubyAt ruby = RubyOverPlace(lookup.line, at, base.size());
        if (rest.starts_with(base) && lookup.line.substr(ruby.end).starts_with(next) && ruby.reading != reading) {
            lookup.mixed.insert(key);
            return true;
        }
    }
    lookup.stems.emplace(key, reading);
    return true;
}

// Whether the word analysis of base + kana starts with a verb or an adjective of base that inflects in kana, the plain
// entries among the words (うごか for 動か).
bool InflectsIn(const dict::Snapshot& snap, std::string_view base, std::string_view kana) {
    const std::string text = std::string(base) + std::string(kana);
    tokenizer::Tokens tokens;
    tokenizer::Tokenize(text, tokens);
    dict::LookupContext lookup;
    lookup.plain = &snap.TextPlain(true);
    word::Settings settings;
    settings.text = true;
    word::Arena arena;
    word::Analysis analysis;
    word::Analyze(tokens, snap, lookup, settings, arena, analysis);
    return InflectedBase(analysis, base.size()) != nullptr;
}

// Whether a word of base takes some of kana: a longer key, or a verb or an adjective that inflects in it.
bool TakesKana(const dict::Snapshot& snap, std::string_view base, std::string_view kana) {
    const std::string text = std::string(base) + std::string(kana);
    return snap.WordAt(text) > base.size() || snap.TextPlain(true).KeyPast(text, base.size()) || InflectsIn(snap, base, kana);
}

// base with its old forms of kanji written in their new forms (亂 乱).
std::string NewForms(std::string_view base) {
    std::string out;
    for (std::size_t p = 0; p < base.size();) {
        const std::string_view c = base.substr(p, text::DecodeRune(base.substr(p)).size);
        p += c.size();
        std::string_view as = c;
        for (const std::string_view pair : dict::ClassMembers(HDTRANS_CLASS("spelling.old-form"))) {
            if (pair.starts_with(c)) as = pair.substr(pair.find('=') + 1);
        }
        out.append(as);
    }
    return out;
}

// Whether kana start like a particle or だ.
bool StartsLikeParticle(std::string_view kana) {
    return !kana.empty() && std::u32string_view(U"はがをにのともやへかでだな").find(text::DecodeRune(kana).cp) != std::u32string_view::npos;
}

// Whether the dictionary knows the word of base and its okurigana, which after starts with, by its kana alone
// (翔《と》ぶ), for pipeline::DropRubyReadings.
bool KanaWordAlone(const void* context, std::string_view base, std::string_view reading, std::string_view after) {
    const dict::Snapshot& snap = SnapOf(context);
    const std::string_view kana = pipeline::internal::HiraganaStart(Near(after));
    if (kana.empty() || TakesKana(snap, base, kana)) return false;
    if (const std::string as = NewForms(base); as != base && TakesKana(snap, as, kana)) return false;
    // Kana that start like a particle or だ may be no okurigana (舎《や》です), and the table of readings lacks some (緋《あか》い).
    const bool okurigana = pipeline::internal::OkuriganaOf(base, reading, after);
    if (StartsLikeParticle(kana) == okurigana) return InflectsIn(snap, reading, kana);
    return okurigana && TakesKana(snap, reading, kana);
}

// Whether a person row of kanji, of any dictionary, passes test(codes, Korean).
template <class Test>
bool AnyPerson(const dict::Snapshot& snap, std::string_view kanji, Test test) {
    const auto person = [&](const dict::Codes* codes, std::string_view korean) { return codes != nullptr && codes->sem.HasCode("QPN") && test(*codes, korean); };
    const std::vector<dict::Record> rows = snap.NameRecords(kanji);
    if (std::any_of(rows.begin(), rows.end(), [&](const dict::Record& r) { return person(r.codes, r.target); })) return true;
    const std::vector<dict::Candidate> words = snap.RetrieveRecords(kanji, dict::LookupMode::General);
    return std::any_of(words.begin(), words.end(), [&](const dict::Candidate& c) { return c.source == kanji && person(c.codes, c.target); });
}

// Whether さん before the kana rest is the honorific of a name of base read as reading, not the ん of a verb in す: before a
// particle that hardly follows such a verb and before たち (諭《さと》さんが), or where nothing or only と, の or だ follows in kana and
// a name of base sounds like reading or, where reading is a name itself, starts with it (諭《さと》さんと会った, not
// 諭《さと》さんといかん nor 渡《わた》さんと言った).
bool NameBeforeSan(const dict::Snapshot& snap, std::string_view base, std::string_view reading, std::string_view rest) {
    const text::Rune next = text::DecodeRune(rest);
    const auto in = [&](std::u32string_view set) { return !rest.empty() && set.find(next.cp) != std::u32string_view::npos; };
    if (in(U"がはをにもへ") || rest.starts_with("たち")) return AnyPerson(snap, base, [](const dict::Codes&, std::string_view) { return true; });
    if (!rest.empty() && (rest.size() != next.size || !in(U"とのだ"))) return false;
    const std::string sound = text::FromKana(reading, text::Preset::Fan);
    const bool named = snap.NamePerson(reading);
    return AnyPerson(snap, base, [&](const dict::Codes&, std::string_view korean) { return named ? korean.starts_with(sound) : korean == sound; });
}

// Whether the kana after base are okurigana that reading leaves out, so the ruby is over a verb or an adjective and names nobody:
// 前｜話《はな》した, and before what starts like an honorific 離《はな》さんか, 帰《かえ》っちゃった and 高《たか》さまで. Where reading is sure to
// be a whole name, what starts like a particle or って goes on from it only as する does (武井｜渡《わたる》が, not 武井｜諦《あきら》めた).
bool RubyOverStem(const dict::Snapshot& snap, std::string_view base, std::string_view reading, std::string_view after, bool sure = false) {
    using pipeline::internal::Okurigana;
    std::string_view kana = pipeline::internal::HiraganaStart(Near(after));
    const Okurigana okurigana = pipeline::internal::OkuriganaAfter(base, reading, kana);
    if (okurigana == Okurigana::None ||
        (sure && okurigana != Okurigana::Suru && (StartsLikeParticle(kana) || kana.starts_with("っ")))) return false;
    if (HonorificSize(kana) > 0) {
        std::string_view said, form;
        for (const std::string_view pair : dict::ClassMembers(HDTRANS_CLASS("honorific.okurigana"))) {
            const std::size_t equals = pair.find('=');
            const std::string_view start = pair.substr(0, equals);
            if (start.size() > said.size() && kana.starts_with(start)) said = start, form = pair.substr(equals + 1);
        }
        // さまで is the さ of an adjective.
        if (form.empty() || okurigana == Okurigana::Suru || (okurigana == Okurigana::Adjective) != (form == said)) return false;
        if (said == "さん" && NameBeforeSan(snap, base, reading, kana.substr(said.size()))) return false;
        kana = form;
    }
    if (okurigana == Okurigana::Suru) return InflectsIn(snap, base, kana);
    const std::string as = NewForms(base);
    return TakesKana(snap, base, kana) || (as != base && TakesKana(snap, as, kana));
}

pipeline::RubyName RubyPerson(const void* context, std::string_view base, std::string_view kana) {
    using pipeline::RubyName;
    const dict::Snapshot& snap = SnapOf(context);
    bool being = false;
    for (const dict::Candidate& c : snap.RetrieveRecords(base, dict::LookupMode::General)) {
        if (c.source != base || c.codes == nullptr || c.codes->sem.HasCode("QPN")) continue;
        // A word for a person is no name (村人).
        if (c.codes->sem.HasCode("VHn")) return RubyName::None;
        // One for a tool too is not sure to be a being (駒).
        being = being || (word::Person(c.codes->sem.Text()) && !c.codes->sem.HasCode("VPe"));
    }
    const std::string sound = text::FromKana(kana, text::Preset::Fan);
    if (AnyPerson(snap, base, [&](const dict::Codes&, std::string_view korean) { return korean == sound; })) return RubyName::Listed;
    if (!snap.NamePerson(kana)) return RubyName::None;
    if (!being) return RubyName::Kana;
    const bool usual = text::RuneCount(base) == 1 ? pipeline::internal::KunReadingOf(base, kana) : pipeline::internal::ReadingOf(base, kana, {});
    return usual ? RubyName::Being : RubyName::Kana;
}

// Whether the honorific that after starts with calls a person by base: it makes no word with it (神様), it is no okurigana
// (離《はな》さんか), and base is no being (天使《てんし》様, 狐《きつね》さん) but before an honorific of persons alone (狐《きつね》殿, not
// 狐《きつね》殿堂).
bool Addressed(const RubyLookup& lookup, std::string_view base, std::string_view reading, std::string_view after) {
    const dict::Snapshot& snap = lookup.snap;
    const std::size_t honorific = HonorificSize(after);
    if (honorific == 0 || snap.WordAt(std::string(base) + std::string(Near(after))) >= base.size() + honorific) return false;
    if (RubyOverStem(snap, base, reading, after)) return false;
    const std::size_t only = dict::StartsWithMember(HDTRANS_CLASS("honorific.person-only"), after);
    return (only > 0 && !text::IsKanji(text::DecodeRune(after.substr(only)).cp)) || RubyPerson(&lookup, base, reading) != pipeline::RubyName::Being;
}

bool SettlesWord(RubyLookup& lookup, std::string_view base, std::string_view reading, std::string_view after, bool& inflects) {
    const dict::Snapshot& snap = lookup.snap;
    dict::RubyReading read{std::string(base), std::string(reading), after.empty() ? U'\0' : text::DecodeRune(after).cp};
    // Before an honorific the lookup may take a name with another reading (桜樹《おうじゅ》さん), and one kanji may go
    // on into the honorific (重《え》さん is not 重さ).
    const std::size_t honorific = HonorificSize(after);
    const bool addressed = honorific > 0 && Addressed(lookup, base, reading, after);
    if (addressed && (snap.WordAt(std::string(base) + std::string(after)) > base.size() || text::RuneCount(base) == 1 || snap.NamePerson(base) ||
                      ReadBase(&snap, base, pipeline::internal::HiraganaStart(after)).inflected)) return false;
    inflects = RubyInflects(snap, base, reading, after);
    if (inflects) {
        ReadStem(lookup, base, reading, after);
        return true;
    }
    switch (snap.ReadRows(read, after, read.rare)) {
        case dict::Snapshot::RubyRows::Picked:
            if (addressed || HasPlainEntry(snap, base)) return false;
            // The lookup reads a base by its text, so one that stands again in the line is read as without ruby.
            if (!StandsOnce(lookup, base) || EndsKatakana(lookup, base)) return false;
            lookup.read.emplace(base, std::move(read));
            return true;
        case dict::Snapshot::RubyRows::Same: return true;
        // Beside the ruby of another kanji it is a part of their compound ({rb}学{/rb}{rt}がっ{/rt}{rb}校{/rb}{rt}こう{/rt}).
        case dict::Snapshot::RubyRows::Piece:
            // In a phrase it is the reading there (根《こん》を詰める), but 妹さん is not まいさん.
            if (honorific > 0) return false;
            if (IsNumber(CharacterBefore(lookup, base))) return true;
            return after.starts_with("{rb}") || after.starts_with("<R ") ||
                   snap.WordAt(std::string(base) + std::string(after)) > base.size() + text::DecodeRune(after).size;
        case dict::Snapshot::RubyRows::Other: {
            // The second part of a compound is voiced (喩え話《ばなし》).
            const std::string plain = dict::Voiceless(reading);
            const char32_t before = CharacterBefore(lookup, base);
            return plain != reading && honorific == 0 && (text::IsKanji(before) || (before >= U'ぁ' && before <= U'ゖ')) &&
                   snap.NounReadAs(base, plain);
        }
        // The senses of a compound read by its on readings, the plain way to read one, are those of the word.
        case dict::Snapshot::RubyRows::Several:
            return pipeline::internal::OnReadingOf(base, reading);
        case dict::Snapshot::RubyRows::None: break;
    }
    // A base no dictionary holds under a reading that is a word says that word.
    return text::RuneCount(base) < 2 || snap.DictionaryWord(base) || !snap.NameRecords(base).empty() || !snap.DictionaryWord(reading) ||
           snap.WordAt(std::string(base) + std::string(after)) > base.size();
}

bool SettlesRuby(void* context, std::string_view base, std::string_view reading, std::string_view rest) {
    const std::string_view after = Near(rest);
    RubyLookup& lookup = *static_cast<RubyLookup*>(context);
    if (EndsInHiragana(base) && ReadStem(lookup, base, reading, after)) return true;
    bool inflects = false;
    if (!SettlesWord(lookup, base, reading, after, inflects)) return false;
    if (!inflects && pipeline::internal::KunReadingOf(base, reading)) lookup.words.emplace(base);
    return true;
}

bool KanjiPerson(const void* context, std::string_view kanji) { return SnapOf(context).NamePerson(kanji); }

// The kanji at the end of s, the last few of a longer run.
std::string_view LastKanji(std::string_view s) {
    constexpr int kFew = 4;
    std::size_t start = s.size();
    for (int n = 0; n < kFew && start > 0; n++) {
        const text::Rune last = pipeline::internal::LastRune(s.substr(0, start));
        if (!text::IsKanji(last.cp)) break;
        start -= last.size;
    }
    return s.substr(start);
}

// Whether the kanji at the end of before make a word of the dictionary with base (花|壇), or a name where they are one too
// (佐|藤, not 今|雪).
bool EndsRubyWord(const void* context, std::string_view before, std::string_view base) {
    const dict::Snapshot& snap = SnapOf(context);
    const std::string_view kanji = LastKanji(before);
    if (kanji.empty()) return false;
    const std::string whole = std::string(kanji) + std::string(base);
    if (CommonRubyBase(context, whole)) return true;
    return snap.NamePerson(kanji) && (snap.WordAt(whole) == whole.size() || !snap.NameRecords(whole).empty());
}

bool AloneOnLine(std::string_view before, std::string_view after) {
    return pipeline::internal::OnlySpaces(before) && pipeline::internal::OnlySpaces(after);
}

// The surname that before ends in, or another name of the dictionary: few rows say which it is (宮野, 美咲).
enum class Surname {
    None,
    Word,  // kanji that are another word too (森)
    Only
};
Surname SurnameBefore(const dict::Snapshot& snap, std::string_view before) {
    std::string_view name = LastKanji(before);
    if (name.empty()) return Surname::None;
    const bool ruby = before.substr(0, before.size() - name.size()).ends_with("]");
    const auto surname = [](const dict::Codes& codes, std::string_view) { return codes.gram.HasCode("Wa"); };
    bool person = snap.NamePerson(name);
    // The end of a longer word is none (この前, お前) unless that is a surname (山ノ内).
    constexpr int kKana = 3;
    std::size_t start = before.size() - name.size();
    for (int n = 0; n < kKana && start > 0; n++) {
        start -= pipeline::internal::LastRune(before.substr(0, start)).size;
        const std::string_view longer = before.substr(start);
        if (snap.WordAt(longer) != longer.size()) continue;
        person = AnyPerson(snap, longer, surname);
        if (!person) return Surname::None;
        name = longer;
    }
    bool word = false, city = false;
    for (const dict::Candidate& c : snap.RetrieveRecords(name, dict::LookupMode::General)) {
        if (c.source != name || c.codes == nullptr) continue;
        const bool place = c.codes->sem.HasCode("QCT");
        word = word || (!place && !c.codes->part.ProperNoun() && !c.codes->sem.HasCode("QPN"));
        city = city || (place && c.codes->gram.HasCode("Qq"));
    }
    // A name that is another word (前｜話《はな》した) or a city (九州｜南部《なんぶ》) too needs a surname row; kanji with ruby of their own
    // that are neither are the surname of a name written in two parts ([まさき,1]真崎[あらた]新).
    if (word || city ? !person || !AnyPerson(snap, name, surname) : !person && !ruby) return Surname::None;
    return word ? Surname::Word : Surname::Only;
}

bool RubyCalled(const void* context, std::string_view before, std::string_view base, std::string_view reading, std::string_view after) {
    using pipeline::RubyName;
    const RubyLookup& lookup = *static_cast<const RubyLookup*>(context);
    const RubyName name = RubyPerson(context, base, reading);
    if (name == RubyName::None) return false;
    if (Addressed(lookup, base, reading, after)) return true;
    // After a surname a being's word is a name too (田中｜兎《うさぎ》).
    const Surname surname = SurnameBefore(lookup.snap, before);
    return surname != Surname::None && !RubyOverStem(lookup.snap, base, reading, after, surname == Surname::Only && name == RubyName::Listed);
}

// Whether m, between before and after, reads a person's name: before an honorific, after a surname or alone.
bool NamedByRuby(const RubyLookup& lookup, std::string_view before, const names::internal::RubyMatch& m, std::string_view after) {
    // A number before the base makes one word with it (５日《いつか》).
    if (!before.empty() && IsNumber(pipeline::internal::LastRune(before).cp)) return false;
    return AloneOnLine(before, after) ? RubyPerson(&lookup, m.base, m.reading) != pipeline::RubyName::None
                                      : RubyCalled(&lookup, before, m.base, m.reading, after);
}

void NameRuby(void* context, std::string_view base, std::string_view reading) {
    static_cast<RubyLookup*>(context)->names.emplace(base, dict::RubyReading{std::string(base), std::string(reading)});
}

bool RubyRepeats(void* context, std::string_view base) {
    RubyLookup& lookup = *static_cast<RubyLookup*>(context);
    int count = 0;
    for (const std::size_t at : PlacesOf(lookup, base)) {
        count += lookup.line.substr(at).starts_with(base);
        if (count > 1) return true;
    }
    return false;
}

// The plain entries of a line with the names its ruby reads.
struct RubyNames {
    RubyNames(const dict::Snapshot& snap, const pipeline::DocumentContext& doc, const dict::LookupContext& lookup,
              const dict::RubyReadings& names) {
        std::string rows;
        for (const auto& [base, n] : names) rows += base + "\t" + doc.registry->Written(n.reading) + "\tname\n";
        userdict::Context context{&codes, &families, &snap.Base()};
        std::vector<dict::UserEntry> entries = userdict::Parse(rows, -1, context).entries;
        for (std::size_t i = 0, n = codes.Size(); i < n; i++) {
            codes.SetWithXXX(static_cast<int32_t>(i));
            codes.SetAsPlain(static_cast<int32_t>(i));
        }
        for (dict::UserEntry& e : entries) {
            e.file = dict::kListedFile;
            e.force = true;
        }
        plain.emplace(lookup.plain != nullptr ? *lookup.plain : snap.TextPlain(doc.extraBuiltin), std::move(entries));
        if (lookup.named != nullptr) named = *lookup.named;
        for (const auto& [base, n] : names) named.insert(base);
    }

    dict::CodeTable codes;
    userdict::Families families;
    std::optional<dict::UserText> plain;
    dict::KeySet named;
};

// The dictionary as the line's lookup sees it, for pipeline::RespellVariants.
struct RespellLookup {
    const dict::Snapshot& snap;
    const dict::LookupContext& lookup;
    const pipeline::LineContext* line = nullptr;    // for EndsInVerb
    bool predicateVariants = true;                  // word::Improvements::predicateVariants
    const dict::RubyReadings* rubyNames = nullptr;  // for RubyNameIs
};

dict::Candidates Find(const RespellLookup& d, std::string_view text) {
    return d.snap.GetWordInfo(text, dict::LookupMode::General, d.lookup);
}

bool HasKey(const RespellLookup& d, std::string_view key) {
    const dict::Candidates found = Find(d, key);
    return std::any_of(found.list.begin(), found.list.end(), [&](const dict::Candidate& c) { return c.source == key; });
}

// Whether the candidate is an ending (S, T) or a particle (P) row rather than a word of its own.
bool Grammar(const dict::Candidate& c) { return c.codes != nullptr && c.codes->part.TagIn("STP"); }

// Words are looked for from up to this many runes before a variant, and the respelled text is
// looked up with this many bytes after it; a longer key around a variant is not seen.
constexpr int kLookBackRunes = 4;
constexpr size_t kLookAheadBytes = 192;
constexpr int kPredicateRunes = 48;

// Whether the kanji variant at line[at] of spelling.variant-after-predicate is the grammatical word
// (様 read as よう, spec LEX-1050): a word of the class's next starts follows it (not 様子, 様々), no
// dictionary word that starts before it holds it whose respelled text is no key (あなた様, お互い様),
// and the analysis of the text before it ends in an adjective or a verb in an adnominal form (慌てた,
// 静かな, 失ってる) or the particle の; a phrase of spelling.variant-after-predicate-phrase (その様な)
// is the grammatical word too. After a noun or a name (ひなた様, 王様) or a word of
// spelling.variant-after-predicate-kept-after (そんな様) it stays. A variant of
// spelling.variant-after-form (事) needs no next word and only the form of a verb or an adjective
// before it, of any kind before に (書いた事, 見る事に), not の (自分の事).
bool StandsAfterPredicate(const RespellLookup& d, std::string_view line, size_t at, std::string_view variant,
                          std::string_view spelling) {
    const size_t end = at + variant.size();
    const std::string_view rest = line.substr(end);
    const bool form = dict::InClass(HDTRANS_CLASS("spelling.variant-after-form"), variant);
    if (!form && dict::StartsWithMember(HDTRANS_CLASS("spelling.variant-after-predicate-next"), rest) == 0) return false;
    // A word of the dictionary other than an ending or particle that starts with the variant holds it
    // (事実, 事件): no next word guards a variant of spelling.variant-after-form.
    if (form) {
        for (const dict::Candidate& c : Find(d, line.substr(at)).list) {
            if (c.source.size() > variant.size() && line.substr(at).starts_with(c.source) && !Grammar(c)) return false;
        }
    }
    for (const std::string_view phrase : dict::ClassMembers(HDTRANS_CLASS("spelling.variant-after-predicate-phrase"))) {
        const size_t k = phrase.find(variant);
        if (k != std::string_view::npos && k <= at && line.substr(at - k).starts_with(phrase)) return true;
    }
    if (dict::EndsWithMember(HDTRANS_CLASS("spelling.variant-after-predicate-kept-after"), line.substr(0, at)) > 0 ||
        (form && dict::EndsWithMember(HDTRANS_CLASS("spelling.variant-after-form-kept-after"), line.substr(0, at)) > 0)) {
        return false;
    }
    const auto respelledKey = [&](size_t start, std::string_view source) {
        std::string respelled(source.substr(0, at - start));
        respelled += spelling;
        respelled += source.substr(end - start);
        return HasKey(d, respelled) || EndingKey(d.snap, respelled);
    };
    size_t start = at;
    for (int back = 0; back < kLookBackRunes && start > 0; back++) {
        start -= pipeline::internal::LastRune(line.substr(0, start)).size;
        for (const dict::Candidate& c : Find(d, line.substr(start)).list) {
            if (start + c.source.size() >= end && !respelledKey(start, c.source)) return false;
        }
    }
    // The text of the clause before the variant, as the word stage reads it (at most kPredicateRunes
    // runes, so a long line costs no more than a short one).
    size_t from = at;
    for (int runes = 0; from > 0 && runes < kPredicateRunes; runes++) {
        const text::Rune last = pipeline::internal::LastRune(line.substr(0, from));
        if (std::u32string_view(U"。！？!?「」『』、，,\n").find(last.cp) != std::u32string_view::npos) break;
        from -= last.size;
    }
    if (from == at) return false;
    tokenizer::Tokens tokens;
    tokenizer::Tokenize(line.substr(from, at - from), tokens);
    word::Settings settings;
    settings.text = true;
    word::Arena arena;
    word::Analysis analysis;
    word::Analyze(tokens, d.snap, d.lookup, settings, arena, analysis);
    if (analysis.sentences.empty()) return false;
    const word::Item* last = analysis.sentences.back().chain.head;
    while (last != nullptr && last->next != nullptr) last = last->next;
    if (last == nullptr || last->IsNameItem()) return false;
    // A verb in an adnominal form (慌てた, 言う, 寝ている, 行かない), not its stem (すれ違い様, 振り向き様).
    // Before に only the past form or なる follows: the present form there reads 것처럼 as written
    // (踊る様に 춤추는 것처럼), where its kana form takes the purpose 도록.
    // An adjective follows the same rule before に (痛い様に言う 아프게 말하다, not 아프도록).
    const std::string_view written =
        last->text.substr(static_cast<size_t>(last->start), static_cast<size_t>(last->length));
    const bool past = dict::EndsWithMember(HDTRANS_CLASS("spelling.variant-after-predicate-past"), written) > 0;
    const bool beforeNi = !form && rest.starts_with("に") &&
                          dict::StartsWithMember(HDTRANS_CLASS("spelling.variant-after-predicate-naru"), rest) == 0;
    if (last->detail->cls == word::kDetailVerb) {
        if (past) return true;
        if (beforeNi) return false;
        return dict::EndsWithMember(HDTRANS_CLASS("spelling.variant-after-predicate-end"), written) > 0;
    }
    // A variant of spelling.variant-after-form needs the adnominal form of an adjective (楽しい事, 大変な事),
    // not its condition (そうなら事は).
    if (last->detail->Yougo() && form) {
        return past || written.ends_with("い") || written.ends_with("な") ||
               dict::EndsWithMember(HDTRANS_CLASS("spelling.variant-after-predicate-end"), written) > 0;
    }
    if (last->detail->Yougo()) return past || !beforeNi;
    const std::string_view surface = last->group->surface;
    return !form && surface == "の" && last->Code(last->selected < 0 ? 0 : last->selected).starts_with("2");
}

// Whether a dictionary word cuts across line[at, end) or holds it (pipeline::RespellVariants): a word
// that starts before it and ends inside it, one that starts inside it and ends past it, or one that
// holds all of it and more (身の程, 先程, ときめく), or a word other than an ending or particle that
// the respelled text would make before it (ある時 from あるとき). An ending or particle row holding
// the variant does not keep one respelled in kana when its kana respelling is also a key (程に ほどに).
bool WordKeepsVariant(const void* context, std::string_view line, size_t at, std::string_view variant,
                      std::string_view spelling) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    if (dict::InClass(HDTRANS_CLASS("spelling.variant-after-predicate"), variant)) {
        return !d.predicateVariants || !StandsAfterPredicate(d, line, at, variant, spelling);
    }
    const size_t end = at + variant.size();
    const bool toKana = !text::IsKanji(text::DecodeRune(spelling).cp);
    const auto keeps = [&](size_t start) {
        for (const dict::Candidate& c : Find(d, line.substr(start)).list) {
            const size_t stop = start + c.source.size();
            if (stop <= at || (start == at && stop <= end)) continue;
            if (start > at) {
                if (stop > end) return true;
                continue;
            }
            if (stop < end || !toKana || !Grammar(c)) return true;
            std::string respelled(c.source.substr(0, at - start));
            respelled += spelling;
            respelled += c.source.substr(end - start);
            if (!HasKey(d, respelled)) return true;
        }
        return false;
    };
    size_t first = at;
    for (int back = 0; back < kLookBackRunes && first > 0; back++) first -= pipeline::internal::LastRune(line.substr(0, first)).size;
    // The respelled text from first, so that the spelling starts at at - first.
    std::string respelled(line.substr(first, at - first));
    respelled += spelling;
    respelled += line.substr(end, kLookAheadBytes);
    const size_t spelled = at - first;
    const auto joins = [&](size_t from) {
        for (const dict::Candidate& c : Find(d, std::string_view(respelled).substr(from)).list) {
            if (from + c.source.size() < spelled + spelling.size() || Grammar(c)) continue;
            std::string original(c.source.substr(0, spelled - from));
            original += variant;
            original += c.source.substr(spelled - from + spelling.size());
            if (!HasKey(d, original)) return true;
        }
        return false;
    };
    for (size_t start = at;; start -= pipeline::internal::LastRune(line.substr(0, start)).size) {
        if (start < at && joins(start - first)) return true;
        if (keeps(start)) return true;
        if (start == first) break;
    }
    for (size_t inner = at + text::DecodeRune(line.substr(at)).size; !toKana && inner < end;
         inner += text::DecodeRune(line.substr(inner)).size) {
        if (keeps(inner)) return true;
    }
    return false;
}

// The lookups of a FusedTest (pipeline::CasualQuotes, pipeline::SpokenLine).
struct FusedLookup {
    const pipeline::LineContext& ctx;
    const dict::Snapshot& snap;
};

bool HoldsFusedAdjective(const void* context, std::string_view text) {
    const auto& f = *static_cast<const FusedLookup*>(context);
    return pipeline::internal::HoldsCasualAdjective(text, f.ctx, f.snap);
}

// Whether a line asks which of its polite quotes seek agreement politely with でしょ: it has
// でしょ and a quote of polite speech (TranslateBody).
bool PoliteTalkAsked(std::string_view text, const std::vector<std::uint8_t>& styles) {
    return text.find("でしょ") != std::string_view::npos &&
           std::ranges::any_of(styles, [](std::uint8_t style) { return (style & output::kPoliteStyle) != 0; });
}

// Keys holding a run are looked for from up to this many runes before it (a long name).
constexpr int kRunLookBackRunes = 32;

// Whether a dictionary word holds line[at, end) (pipeline::CollapseTsuRuns, pipeline::RespellOldForms):
// a key that starts at or up to kRunLookBackRunes letters before it and reaches its end.
bool WordHoldsRun(const void* context, std::string_view line, size_t at, size_t end) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    size_t start = at;
    for (int back = 0;; back++) {
        for (const dict::Candidate& c : Find(d, line.substr(start)).list) {
            if (start + c.source.size() >= end) return true;
        }
        if (back == kRunLookBackRunes || start == 0) break;
        const text::Rune last = pipeline::internal::LastRune(line.substr(0, start));
        if (!pipeline::internal::IsJapaneseRune(last.cp) && last.cp != U'・') break;
        start -= last.size;
    }
    return false;
}

// Whether a word of the dictionary holds the old form of kanji line[at, end) (pipeline::RespellOldForms), so it
// stays: as WordHoldsRun, but a common word holds it only if the new form makes no word reach further from its
// start or an earlier one (效 of 有效期限 is 効 of 有効期限; spec LEX-38). A name always holds it (創眞, 両國).
bool OldFormHeld(const void* context, std::string_view line, size_t at, size_t end) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    // A name or a place (QPN, QCT).
    const auto name = [](const dict::Candidate& c) { return c.codes != nullptr && c.codes->sem.Text().starts_with("Q"); };
    // A row of the name layer (沢家 사와가) makes no common word longer.
    const auto nameRow = [&](const dict::Candidate& c) { return name(c) || (c.user != nullptr && c.user->nameLayer); };
    std::string_view spelling;
    const char32_t old = text::DecodeRune(line.substr(at)).cp;
    for (const std::string_view pair : dict::ClassMembers(HDTRANS_CLASS("spelling.old-form"))) {
        if (text::DecodeRune(pair).cp == old) spelling = pair.substr(pair.find('=') + 1);
    }
    size_t start = at;
    for (int back = 0;; back++) {
        for (const dict::Candidate& c : Find(d, line.substr(start)).list) {
            if (start + c.source.size() < end) continue;
            // A name holds it as written (創眞, 両國). A person's name that is a common word in the new form (未來
            // 未来) holds it only with a cue of a person: an honorific or a speaker's bracket after it, or a name the
            // document has learned (未來ちゃん 미라이짱; 輝く未來へ 미래로).
            if (name(c)) {
                const bool person = c.codes->sem.Text().starts_with("QPN");
                if (!person || spelling.empty()) return true;
                const std::string respelled = std::string(line.substr(start, at - start)) + std::string(spelling) +
                                              std::string(line.substr(end, start + c.source.size() - end));
                bool word = false;
                for (const dict::Candidate& n : Find(d, respelled).list) {
                    if (n.source == respelled && !nameRow(n) && !Grammar(n)) word = true;
                }
                const std::string_view after = line.substr(start + c.source.size());
                const bool cue = dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), after) > 0 || after.starts_with("「") ||
                                 after.starts_with("『") || after.starts_with("：") || after.starts_with(":") ||
                                 (d.line != nullptr && d.line->named != nullptr && d.line->named->contains(std::string(c.source)));
                // A common word spelled the same old way (雲龍 운룡) keeps the old form as well.
                bool common = false;
                for (const dict::Candidate& o : Find(d, line.substr(start)).list) {
                    if (o.source == c.source && !nameRow(o) && !Grammar(o)) common = true;
                }
                if (!word || cue || common) return true;
                continue;
            }
            // A word that the new form makes reach further, from this start or an earlier one (有效 of 有效期限 as
            // 有効期限, 未來 as 未来).
            if (!spelling.empty()) {
                const size_t held = start + c.source.size();
                bool longer = false;
                size_t from = at;
                for (int b = 0; b <= 4 && !longer; b++) {
                    const std::string respelled = std::string(line.substr(from, at - from)) + std::string(spelling) + std::string(line.substr(end));
                    for (const dict::Candidate& n : Find(d, respelled).list) {
                        if (n.source.size() < at - from + spelling.size() || nameRow(n) || Grammar(n)) continue;
                        // The longer word holds another kanji (有効期限, 未来, 虫使い), not kana alone after the new form
                        // (虫がいい of 蟲がいない, 灯をつける).
                        int kanji = 0;
                        for (std::string_view k = n.source; !k.empty();) {
                            const text::Rune r = text::DecodeRune(k);
                            if (text::IsKanji(r.cp)) kanji++;
                            k.remove_prefix(std::max<size_t>(1, r.size));
                        }
                        // and joins the new form to a kanji right before or after it, as one compound (有効期限), or is a
                        // noun (髪の毛, 虫の知らせ); not a phrase across a particle (虫を殺す).
                        const size_t pos = at - from;
                        const bool before = pos > 0 && text::IsKanji(pipeline::internal::LastRune(n.source.substr(0, pos)).cp);
                        const bool after = pos + spelling.size() < n.source.size() &&
                                           text::IsKanji(text::DecodeRune(n.source.substr(pos + spelling.size())).cp);
                        const bool noun = n.codes != nullptr && n.codes->part.TagIn("NI");  // 髪の毛, 虫の知らせ
                        // It starts where the held word starts or before (not 桜の花 inside あだ櫻の花).
                        const size_t reach = from + n.source.size() - spelling.size() + (end - at);
                        if (kanji >= 2 && (before || after || noun) && from <= start && reach > held) {
                            longer = true;
                        }
                    }
                    if (from == 0) break;
                    const text::Rune last = pipeline::internal::LastRune(line.substr(0, from));
                    if (!pipeline::internal::IsJapaneseRune(last.cp)) break;
                    from -= last.size;
                }
                if (longer) continue;
            }
            return true;
        }
        if (back == kRunLookBackRunes || start == 0) break;
        const text::Rune last = pipeline::internal::LastRune(line.substr(0, start));
        if (!pipeline::internal::IsJapaneseRune(last.cp) && last.cp != U'・') break;
        start -= last.size;
    }
    return false;
}

// Whether line[at, end) is a kanji that the dictionary holds as a common noun read other than
// by its Hangul reading (星 별, not 易 역), which 々 makes plural (pipeline::RespellIterationMarks).
bool KanjiNoun(const void* context, std::string_view line, size_t at, size_t end) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    const std::string_view kanji = line.substr(at, end - at);
    const auto reading = dict::Written(text::DecodeRune(kanji).cp);
    std::string sound;
    if (reading) text::AppendRune(sound, *reading);
    for (const dict::Candidate& c : Find(d, kanji).list) {
        if (c.source != kanji || c.codes == nullptr || c.codes->part.Tag() != 'N' || c.codes->part.ClassDigit() != '1' ||
            c.codes->part.Sub() != '1' || c.target.empty() || c.target == sound) {
            continue;
        }
        return true;
    }
    return false;
}

// Whether text ends with a verb (pipeline::RunLookup::verb, the rebuke of SpokenForms).
bool EndsInVerb(const void* context, std::string_view text) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    return d.line != nullptr && pipeline::internal::EndsInDictionaryVerb(text, *d.line, d.snap);
}

// Whether text ends with a verb of the dictionary, no guess (pipeline::RunLookup::dictionaryVerb).
bool EndsInDictionaryVerb(const void* context, std::string_view text) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    return d.line != nullptr && pipeline::internal::EndsInDictionaryVerb(text, *d.line, d.snap, true);
}

// Whether form, whole, is a verb of the dictionary in its dictionary form (pipeline::RunLookup::verbForm).
bool DictionaryVerbIs(const void* context, std::string_view form) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    return d.line != nullptr && pipeline::internal::IsDictionaryVerb(form, *d.line, d.snap);
}

// Whether form, whole, is an ichidan verb of the dictionary in its dictionary form (pipeline::RunLookup::ichidanVerb).
bool DictionaryIchidanIs(const void* context, std::string_view form) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    return d.line != nullptr && pipeline::internal::IsDictionaryIchidan(form, *d.line, d.snap);
}

// Whether stem, whole, is the stem of an ichidan verb or of くる of the dictionary (pipeline::RunLookup::vowelStem).
bool DictionaryVowelStemIs(const void* context, std::string_view stem) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    return d.line != nullptr && pipeline::internal::IsDictionaryVowelStem(stem, *d.line, d.snap);
}

// Whether text, whole, is a key of the dictionary (pipeline::RunLookup::word).
bool WordIs(const void* context, std::string_view text) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    for (const dict::Candidate& c : Find(d, text).list) {
        if (c.source == text) return true;
    }
    return false;
}

// The length of the longest key of the dictionary that text starts with, names left out: a name (ダズ, ゲデ)
// is no evidence of how a word is spelled (pipeline::RunLookup::keyReach).
size_t KeyReach(const void* context, std::string_view text) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    const dict::Candidates found = Find(d, text);
    size_t reach = 0;
    for (const dict::Candidate& c : found.list) {
        const bool name = c.user != nullptr && !found.names.empty() && c.user >= found.names.data() &&
                          c.user < found.names.data() + found.names.size();
        if (!name) reach = std::max(reach, c.source.size());
    }
    return reach;
}

// Whether stem, whole, is the stem of an adjective in い of the dictionary (pipeline::RunLookup::adjectiveStem).
bool AdjectiveStemIs(const void* context, std::string_view stem) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    for (const dict::Candidate& c : Find(d, stem).list) {
        if (c.source == stem && c.codes != nullptr && (c.codes->part.Tag() == 'H' || c.codes->part.Tag() == 'M') && c.codes->part.ClassDigit() == '7') return true;
    }
    return false;
}

// Whether stem, whole, is an adjectival noun of the dictionary, and no counter or adverb (一杯 is a counter too; 一生懸命,
// 一緒 are adverbs that go with やる); a noun too is one (無理, 暇, 残念) (pipeline::RunLookup::naStem).
bool NaStemIs(const void* context, std::string_view stem) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    bool na = false;
    for (const dict::Candidate& c : Find(d, stem).list) {
        if (c.source != stem || c.codes == nullptr) continue;
        if (c.codes->part.Tag() == 'K' || c.codes->part.Tag() == 'E') return false;
        na = na || (c.codes->part.Tag() == 'G' && c.codes->part.ClassDigit() == '8');
    }
    return na;
}

// Whether key, whole, is a person's name of the name layer (pipeline::RunLookup::personName).
bool PersonNameIs(const void* context, std::string_view key) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    return !key.empty() && d.snap.NamePerson(key);
}

// Whether key, whole, is a name the document proves: a person of its name list or a surface it writes where a name
// stands (pipeline::RunLookup::documentName).
bool DocumentNameIs(const void* context, std::string_view key) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    if (key.empty() || d.line == nullptr) return false;
    return (d.line->named != nullptr && d.line->named->contains(std::string(key))) ||
           (d.line->listed != nullptr && d.line->listed->contains(key));
}

// Whether key, whole, is a name the ruby of the line reads (pipeline::RunLookup::rubyName).
bool RubyNameIs(const void* context, std::string_view key) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    return d.rubyNames != nullptr && d.rubyNames->contains(key);
}

// Whether a dictionary word in hiragana starts before line[at] and reaches end (pipeline::RunLookup::kanaWord). It starts
// where a word can: where the kana starts, after a particle, or after another word of the dictionary (あとなんねん, もうなんねん),
// not inside the okurigana of a verb (聞いてん is no 移転) or an adjective (おいしいん is no 子音). One of two characters
// counts only where the kana starts (くん of いくん, たん).
bool KanaWordHolds(const void* context, std::string_view line, size_t at, size_t end) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    constexpr int kLongestKanaWord = 16;  // runes
    static constexpr std::u32string_view kParticles = U"はがもをにのと";
    const auto kana = [](char32_t c) { return pipeline::internal::IsHiraganaRune(c) || c == U'ー'; };
    const auto before = [&](size_t p) { return p == 0 ? U'\0' : pipeline::internal::LastRune(line.substr(0, p)).cp; };
    // Where the kana starts after neither a kanji nor katakana.
    const auto opens = [&](size_t p) {
        const char32_t c = before(p);
        return !kana(c) && !text::IsKanji(c) && !pipeline::internal::IsKatakanaRune(c);
    };
    const auto afterParticle = [&](size_t p) { return kParticles.find(before(p)) != std::u32string_view::npos; };
    const auto afterWord = [&](size_t p) {
        size_t from = p;
        for (int n = 1; n <= 4 && from > 0 && kana(before(from)); n++) {
            from -= pipeline::internal::LastRune(line.substr(0, from)).size;
            if (n >= 2 && !line.substr(from).starts_with("っ") && (opens(from) || afterParticle(from) || before(from) == U'て') && HasKey(d, line.substr(from, p - from))) return true;
        }
        return false;
    };
    // An adjective, or its past, that starts before p and ends before the last kana of the span.
    const auto adjective = [&](size_t p) {
        const std::string_view head = line.substr(0, at);
        const size_t ending = head.ends_with("い") ? std::string_view("い").size() : head.ends_with("かった") ? std::string_view("かった").size() : 0;
        if (ending == 0) return false;
        const size_t stemEnd = head.size() - ending;
        size_t from = std::min(p, stemEnd);
        // the kana of the stem, and the kanji it is written with (騒がしいん is no 子音)
        bool kanji = false;
        for (int n = 0; n < 5 && from > 0 && ((kana(before(from)) && !kanji) || text::IsKanji(before(from))); n++) {
            kanji = kanji || text::IsKanji(before(from));
            from -= pipeline::internal::LastRune(line.substr(0, from)).size;
            if (from < stemEnd && AdjectiveStemIs(context, line.substr(from, stemEnd - from))) return true;
        }
        return false;
    };
    size_t start = at;
    for (int back = 0; back < kLongestKanaWord && start > 0 && kana(before(start)); back++) {
        start -= pipeline::internal::LastRune(line.substr(0, start)).size;
        const bool first = opens(start);
        const std::string_view rest = line.substr(start);
        bool held = false;
        for (const dict::Candidate& c : Find(d, rest).list) held = held || (start + c.source.size() >= end && (first || text::RuneCount(c.source) > 2));
        if (held && (first || ((afterParticle(start) || afterWord(start)) && !rest.starts_with("っ") && !adjective(start)))) return true;
        // a name the lookups leave out in hiragana (かおるん)
        if (const std::string_view name = line.substr(start, end - start); first && text::RuneCount(name) > 2 && !d.snap.NameRecords(name).empty()) return true;
    }
    return false;
}

// Whether key, whole, is a noun of the dictionary and no stem of a verb (pipeline::RunLookup::plainNoun).
bool PlainNounIs(const void* context, std::string_view key) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    // one kanji may be the stem of a godan verb as well (話 of 話す), which never stands without its okurigana
    if (text::RuneCount(key) == 1) return KanjiNoun(context, key, 0, key.size());
    bool noun = false;
    for (const dict::Candidate& c : Find(d, key).list) {
        if (c.source != key || c.codes == nullptr) continue;
        // the verbal noun of する (問題, 運転) shows its し before what follows
        if (c.codes->part.Tag() == 'M') {
            if (c.codes->part.VerbKind() != 9) return false;
            continue;
        }
        noun = noun || c.codes->part.TagIn("NIG");
    }
    return noun;
}

// The start of the word other than an ending or a particle that holds the っ at line[at] and goes on
// past it, as written or with the っ dropped (あったりまえ as あたりまえ): the earliest that starts up
// to kRunLookBackRunes Japanese runes before it, npos for none (pipeline::CollapseTsuRuns).
size_t StressedWordStart(const void* context, std::string_view line, size_t at) {
    const auto& d = *static_cast<const RespellLookup*>(context);
    const size_t past = at + text::DecodeRune(line.substr(at)).size;
    size_t found = std::string::npos;
    size_t start = at;
    for (int back = 0; back < kRunLookBackRunes && start > 0; back++) {
        const text::Rune last = pipeline::internal::LastRune(line.substr(0, start));
        if (!pipeline::internal::IsJapaneseRune(last.cp)) break;
        start -= last.size;
        bool holds = false;
        for (const dict::Candidate& c : Find(d, line.substr(start)).list) holds = holds || (!Grammar(c) && start + c.source.size() > past);
        std::string dropped(line.substr(start, at - start));
        dropped += line.substr(past, kLookAheadBytes);
        for (const dict::Candidate& c : Find(d, dropped).list) holds = holds || (!Grammar(c) && start + c.source.size() > at);
        if (holds) found = start;
    }
    return found;
}

auto FallbackOf(const dict::Snapshot& snap) {
    const auto fallback = snap.Fallback();
    return std::pair{fallback, fallback ? NewGenerated(*fallback) : nullptr};
}

// The buffers of one translation, reused from chunk to chunk.
struct Scratch {
    tokenizer::Tokens tokens;
    word::Arena arena;
    std::vector<output::ResolvedItem> items;
    std::vector<output::TokenText> texts;
    std::vector<tokenizer::ControlMarker> markers;
    output::Composer composer;
    word::SessionSenses* sessionSenses = nullptr;
    // The decision of the speech-level stage for the line being translated when the stage writes it
    // (UseDecision), and the levels of its quotes.
    const reg::RegDecision* decision = nullptr;
    std::vector<word::Settings::LineLevel> quoteLevels;
    std::size_t breaksRead = 0;  // the breaks of the joined lines in the chunks tokenized so far
};

word::Settings::LineLevel LineLevelOf(reg::Level level) {
    using L = word::Settings::LineLevel;
    switch (level) {
        case reg::Level::none: return L::none;
        case reg::Level::haera: return L::plain;
        case reg::Level::hae: return L::casual;
        case reg::Level::haeyo: return L::polite;
        case reg::Level::hapsyo: return L::formal;
        default: return L::other;
    }
}

// Sets the decision of the stage for lines [first, last] after the context: that of the line, for a run of
// lines the one they all share, none where the stage does not write them.
void UseDecision(Scratch& s, const reg::SourceDecisions* d, std::size_t first, std::size_t last) {
    s.decision = nullptr;
    s.quoteLevels.clear();
    if (d == nullptr || last >= d->lines.size() || last >= d->dialogue.size()) return;
    const reg::RegDecision& one = d->lines[first];
    for (std::size_t k = first; k <= last; k++) {
        const reg::RegDecision& x = d->lines[k];
        if (!d->dialogue[k] || x.narration || x.level != one.level || x.authoritative != one.authoritative ||
            x.prose != one.prose || (first != last && !x.quotes.empty())) {
            return;
        }
    }
    s.decision = &one;
    for (const reg::RegDecision::Quote& q : one.quotes) s.quoteLevels.push_back(LineLevelOf(q.level));
}

// The pieces of the output as the tokenizer reads them (the span kinds are the same numbers).
std::vector<tokenizer::Piece> TokenizerPieces(const output::Pieces& pieces) {
    std::vector<tokenizer::Piece> out;
    out.reserve(pieces.size());
    for (const output::Piece& p : pieces) out.push_back({p.text, static_cast<int>(p.span)});
    return out;
}

// A word that ends where the source had a space between two copies (tokenizer::CopySpace) keeps
// that space before the next word, also where the last copy ends its token before a word after a
// source space (えっ えっ それは 어 어 그것은). A word that spells two or more such copies and reads
// as one copy's Korean or its sound said as often (毎日毎日 매일매일, プリプリプリ 프리프리프리) is
// written with a space between the copies (매일 매일); not where that Korean is no reading of the copy
// (これこれ 이러이러).
void MarkCopySpaces(const dict::Snapshot& snap, const dict::LookupContext& lookup, const tokenizer::Tokens& tokens,
                    std::vector<output::ResolvedItem>& items) {
    if (tokens.copySpaces.empty()) return;
    for (std::size_t k = 0; k < items.size(); k++) {
        output::ResolvedItem& it = items[k];
        if (it.tokenIndex < 0 || static_cast<std::size_t>(it.tokenIndex) >= tokens.size()) continue;
        const auto t = static_cast<std::size_t>(it.tokenIndex);
        const std::size_t unit = tokens.CopyUnitAt(t, static_cast<std::size_t>(it.offset));
        std::string& ko = it.entry.text;
        if (unit > 0 && it.length > static_cast<int>(unit) && it.length % unit == 0 && it.surface.size() == static_cast<std::size_t>(it.length)) {
            const std::size_t copies = static_cast<std::size_t>(it.length) / unit;
            bool apart = true;
            for (std::size_t c = 1; c < copies && apart; c++) {
                apart = tokens.CopySpaceAt(t, static_cast<std::size_t>(it.offset) + c * unit) &&
                        it.surface.compare(c * unit, unit, it.surface, 0, unit) == 0;
            }
            const std::u32string rs = pipeline::internal::DecodeText(ko);
            const std::size_t part = rs.size() / copies;
            apart = apart && part > 0 && rs.size() % copies == 0 &&
                    std::all_of(rs.begin(), rs.end(), [](char32_t r) { return r >= text::kBase && r <= text::kLast; });
            for (std::size_t c = 1; c < copies && apart; c++) apart = rs.compare(c * part, part, rs, 0, part) == 0;
            if (apart) {
                const std::string copy = it.surface.substr(0, unit);
                const std::string half = pipeline::internal::EncodeText(rs.substr(0, part));
                // A katakana run written as heard (Nm: プリ 프리), the copy as heard (コッ 콧) or a reading
                // of it (毎日 매일).
                bool reads = it.entry.gattr.find("Nm") != std::string::npos || pipeline::internal::ReadKana(copy) == half;
                for (const dict::Candidate& c : snap.GetWordInfo(copy, dict::LookupMode::General, lookup).list) {
                    reads = reads || (c.source == copy && c.target == half);
                }
                if (reads) {
                    ko = half;
                    for (std::size_t c = 1; c < copies; c++) ko += " " + half;
                }
            }
        }
        if (k + 1 == items.size()) continue;
        const output::ResolvedItem& next = items[k + 1];
        const auto end = static_cast<std::size_t>(it.offset + it.length);
        if (next.tokenIndex == it.tokenIndex && static_cast<std::size_t>(next.offset) == end) {
            if (tokens.CopySpaceAt(t, end)) it.spaceAfter = true;
        } else if (next.tokenIndex == it.tokenIndex + 1 && next.offset == 0 && tokens[t + 1].afterSpace &&
                   end == tokens.Raw(t).size()) {
            // The last copy of a run ends the token.
            for (auto c = tokens.FirstCopySpace(t, 0); c != tokens.copySpaces.end() && c->tokenIndex == it.tokenIndex; ++c) {
                it.spaceAfter = it.spaceAfter || c->at + c->unit == end;
            }
        }
    }
}

// A noun of one kanji that its ruby reads is a word of its own and stands apart from a noun of two characters or more
// before it (新型鎧《よろい》 신형 갑옷); a suffix and a counter join it.
void MarkRubyWords(const dict::LookupContext& lookup, std::vector<output::ResolvedItem>& items) {
    if (lookup.rubyWords == nullptr) return;
    const auto noun = [](const output::ResolvedItem& it, std::string_view affix) {
        return it.entry.code.starts_with("1") && !it.entry.text.empty() && it.entry.gattr.find(affix) == std::string::npos &&
               it.entry.gattr.find("Ct") == std::string::npos;
    };
    for (std::size_t k = 1; k < items.size(); k++) {
        output::ResolvedItem& before = items[k - 1];
        if (lookup.rubyWords->contains(items[k].surface) && noun(items[k], "Z7") && noun(before, "Z6") && text::RuneCount(before.surface) > 1) {
            before.spaceAfter = true;
        }
    }
}

// Each Japanese token of the sentence first..last that goes on after a space parting two words
// (Token::afterSpace) joined back to the Japanese token before it, so that the compose stage
// writes them as the one token they were typed as: its text, items and markers move into that
// token, it leaves texts, and the indices after it and last count one less. texts is BuildTexts
// of the sentence. Returns whether a token was joined, after which texts no longer lines up with
// tokens.
bool JoinAfterSpace(const tokenizer::Tokens& tokens, int first, int& last, std::vector<output::TokenText>& texts,
                    std::vector<output::ResolvedItem>& items, std::vector<tokenizer::ControlMarker>& markers) {
    const int n = static_cast<int>(std::min(texts.size(), tokens.size()));
    // The first and last place of the items of each token in items: a token joins only when its
    // items come after those of the token before it.
    std::vector<int> from(static_cast<std::size_t>(n), -1), to(static_cast<std::size_t>(n), -1);
    for (int k = 0; k < static_cast<int>(items.size()); k++) {
        const int t = items[static_cast<std::size_t>(k)].tokenIndex;
        if (t < 0 || t >= n) continue;
        if (from[static_cast<std::size_t>(t)] < 0) from[static_cast<std::size_t>(t)] = k;
        to[static_cast<std::size_t>(t)] = k;
    }
    std::vector<int> index(static_cast<std::size_t>(n));
    std::vector<int> shift(static_cast<std::size_t>(n), 0);
    std::vector<output::TokenText> joined;
    int into = -1;     // the token before, in joined
    int intoLast = -1; // the last place of the items joined into it
    for (int j = 0; j < n; j++) {
        output::TokenText& t = texts[static_cast<std::size_t>(j)];
        const int head = from[static_cast<std::size_t>(j)];
        if (j > first && j <= last && tokens[static_cast<std::size_t>(j)].afterSpace && into >= 0 &&
            t.type == tokenizer::kTypeJapanese && joined[static_cast<std::size_t>(into)].type == tokenizer::kTypeJapanese &&
            (head < 0 || head > intoLast)) {
            const int tail = to[static_cast<std::size_t>(j - 1)];
            if (tail >= 0) {
                output::ResolvedItem& previous = items[static_cast<std::size_t>(tail)];
                // A noun after the space starts a word of its own, as the space shows (海斗 お前 카이토 너,
                // あんた これ 너 이것); a particle, a copula, a quoting と or a する after it still attaches
                // (関係 している 관계하고), and so do the letters of a word spaced out one by one (ミ ラ ノ,
                // 明 家が) and a word after a mark (スプリット･ ドロー).
                // The lead is the first item that writes text: a prefix left empty (お倫, お車) does not
                // start the word.
                const output::ResolvedItem* lead = nullptr;
                for (int k = head; k >= 0 && k <= to[static_cast<std::size_t>(j)] && lead == nullptr; k++) {
                    const output::ResolvedItem& item = items[static_cast<std::size_t>(k)];
                    if (item.tokenIndex == j && !item.entry.text.empty()) lead = &item;
                    else if (item.tokenIndex == j && !item.entry.code.starts_with("1")) break;
                }
                if (lead == nullptr && head >= 0) lead = &items[static_cast<std::size_t>(head)];
                const auto one = [&](int k) { return text::RuneCount(tokens.Raw(static_cast<std::size_t>(k))) == 1; };
                // A kanji standing alone before kanji, after the start or a mark, may spell a compound
                // across the space (明 家が, (避 難者).
                const auto lastRune = [](std::string_view s) {
                    std::size_t at = s.size();
                    while (at > 0 && (static_cast<unsigned char>(s[at - 1]) & 0xC0) == 0x80) at--;
                    return at > 0 ? std::pair{text::DecodeRune(s.substr(at - 1)).cp, at - 1} : std::pair{char32_t{0}, std::size_t{0}};
                };
                const auto [lastCp, at] = lastRune(tokens.Raw(static_cast<std::size_t>(j - 1)));
                const char32_t prior = lastRune(tokens.Raw(static_cast<std::size_t>(j - 1)).substr(0, at)).first;
                const bool kanjiAlone = text::IsKanji(lastCp) && !text::IsKanji(prior) && !(prior >= U'ぁ' && prior <= U'ヿ') &&
                                        text::IsKanji(text::DecodeRune(tokens.Raw(static_cast<std::size_t>(j))).cp);
                const bool spelled = kanjiAlone ||
                                     (one(j) && (one(j - 1) || (j + 1 < n && tokens[static_cast<std::size_t>(j + 1)].afterSpace && one(j + 1))));
                const bool noun = lead != nullptr && lead->entry.code.starts_with("1") && !lead->entry.text.empty() &&
                                  !previous.entry.code.starts_with("6") && !previous.entry.text.empty() && !spelled;
                // An unknown kana word after the space (ぞうれっしゃ合唱団) is a word of its own too: the
                // compose stage reads it by sound (KeepDropped) or leaves the space.
                const bool unknownLead = head >= 0 && items[static_cast<std::size_t>(head)].entry.text.empty() &&
                                         items[static_cast<std::size_t>(head)].entry.gattr.find("Nm") != std::string::npos &&
                                         !previous.entry.text.empty() && !spelled;
                if (previous.entry.code.starts_with("32") || unknownLead ||
                    (previous.detailClass == output::DetailClass::None &&
                     dict::InClass(HDTRANS_CLASS("word.pause-filler"), tokens.Raw(static_cast<std::size_t>(j - 1)))) ||
                    noun) {
                    previous.spaceAfter = true;
                }
            }
            intoLast = std::max(intoLast, to[static_cast<std::size_t>(j)]);
            index[static_cast<std::size_t>(j)] = into;
            shift[static_cast<std::size_t>(j)] = static_cast<int>(joined[static_cast<std::size_t>(into)].text.size());
            joined[static_cast<std::size_t>(into)].text += t.text;
            continue;
        }
        into = static_cast<int>(joined.size());
        intoLast = to[static_cast<std::size_t>(j)];
        index[static_cast<std::size_t>(j)] = into;
        joined.push_back(std::move(t));
    }
    if (static_cast<int>(joined.size()) == n) {
        for (int j = 0; j < n; j++) texts[static_cast<std::size_t>(j)] = std::move(joined[static_cast<std::size_t>(j)]);
        return false;
    }
    texts = std::move(joined);
    for (output::ResolvedItem& it : items) {
        if (it.tokenIndex < 0 || it.tokenIndex >= n) continue;
        it.offset += shift[static_cast<std::size_t>(it.tokenIndex)];
        it.tokenIndex = index[static_cast<std::size_t>(it.tokenIndex)];
    }
    for (tokenizer::ControlMarker& m : markers) {
        if (m.tokenIndex < 0 || m.tokenIndex >= n) continue;
        m.textLength += shift[static_cast<std::size_t>(m.tokenIndex)];
        m.tokenIndex = index[static_cast<std::size_t>(m.tokenIndex)];
    }
    last = index[static_cast<std::size_t>(last)];
    return true;
}

// The token texts the compose stage reads for the sentence first..last. Tokens after the
// sentence are as scanned; the tokens of the sentence are as the token loop left them, and
// a wide space that the analysis reads as a space becomes one.
void BuildTexts(const tokenizer::Tokens& tokens, const word::Analysis& analysis, int first, int last,
                std::vector<output::TokenText>& texts) {
    if (texts.size() != tokens.size()) {
        texts.assign(tokens.size(), {});
        for (std::size_t j = 0; j < tokens.size(); j++) {
            texts[j].type = tokens[j].type;
            texts[j].span = tokens[j].span;
            texts[j].text = std::string(tokens.Raw(j));
            if (tokens[j].span != 0) {
                texts[j].spanText = std::string(tokens.Raw(j));
                texts[j].spanSource = texts[j].spanText.size();
            }
        }
    }
    for (int j = first; j <= last; j++) {
        const auto v = tokens.View(static_cast<std::size_t>(j), static_cast<std::size_t>(last));
        texts[static_cast<std::size_t>(j)].type = v.type;
        texts[static_cast<std::size_t>(j)].text = std::string(v.text);
        if (v.text == "!" || v.text == "?") {
            // A run of marks keeps every mark (！！ !!, ！？ !?); the analysis read its first.
            if (std::string run = tokenizer::MarkRun(tokens.Raw(static_cast<std::size_t>(j))); run.size() > 1) {
                texts[static_cast<std::size_t>(j)].text = std::move(run);
            }
        }
        if (analysis.spaced[static_cast<std::size_t>(j)]) {
            texts[static_cast<std::size_t>(j)].type = tokenizer::kTypeWideSpace;
            texts[static_cast<std::size_t>(j)].text = " ";
        }
    }
    if (static_cast<std::size_t>(last) + 1 < tokens.size()) {
        const std::size_t next = static_cast<std::size_t>(last) + 1;
        const auto v = tokens.View(next, static_cast<std::size_t>(last));
        texts[next].type = v.type;
        texts[next].text = std::string(v.text);
    }
}

output::Settings ComposeSettings(bool text) {
    output::Settings s;
    s.cleanup = text;
    s.text = text;
    return s;
}

// The lines a quote may run on without a closing bracket before it is taken as unclosed.
constexpr int kCarryLines = 5;

// Whether a line ends every quote (a blank line).
bool Blank(std::string_view line) { return word::TrimRunes(line, " 　\r\t").empty(); }

// The quotes of a line that starts after carry: the carry it starts in (a blank line, a
// line that opens its own quote at its start and a quote that ran for kCarryLines end the
// carried one), the carry it leaves and whether it closes the quote it starts in.
struct LineQuotes {
    QuoteCarry start;
    QuoteCarry end;
    bool closes = false;
};

LineQuotes QuotesOf(std::string_view line, QuoteCarry carry) {
    const std::string_view head = word::TrimRunes(line, " 　");
    if (Blank(line) || head.starts_with("「") || head.starts_with("『") || head.starts_with("｢") ||
        carry.lines >= kCarryLines) {
        carry = {};
    }
    LineQuotes q{carry, {}, false};
    int depth = carry.depth;
    for (std::size_t at = 0; at < line.size();) {
        const text::Rune r = text::DecodeRune(line.substr(at));
        at += r.size == 0 ? 1 : r.size;
        if (r.cp == U'「' || r.cp == U'『' || r.cp == U'｢') {
            depth++;
        } else if ((r.cp == U'」' || r.cp == U'』' || r.cp == U'｣') && depth > 0 && --depth == 0) {
            q.closes = q.closes || carry.depth > 0;
        }
    }
    q.end = {depth, depth > 0 ? (carry.depth > 0 && !q.closes ? carry.lines + 1 : 1) : 0};
    return q;
}

// For each line, whether the quote it starts in (from carry and the lines before it) is
// closed by it or a later line of lines; a quote that none of them closes is taken as
// unclosed and leaves the lines it reaches as they are.
std::vector<bool> ClosedCarries(std::span<const std::string> lines, QuoteCarry carry) {
    std::vector<LineQuotes> q(lines.size());
    for (std::size_t i = 0; i < lines.size(); i++) {
        q[i] = QuotesOf(lines[i], carry);
        carry = q[i].end;
    }
    std::vector<bool> closed(lines.size(), false);
    bool later = false;  // the quote the line after i starts in is closed
    for (std::size_t i = lines.size(); i-- > 0;) {
        closed[i] = q[i].start.depth > 0 && (q[i].closes || (q[i].end.depth > 0 && later));
        later = q[i].start.depth > 0 && (q[i].closes || later);
    }
    return closed;
}

// The speech of a line for the compose stage: whether its plain sentence ends become 해체,
// whether its questions take the forms of speech, its quotes at the start of the next chunk
// and the styles of its quotes.
struct LineSpeech {
    bool casual = false;
    bool narrated = false;
    pipeline::Spoken spoken = pipeline::Spoken::No;
    bool markedOnly = false;
    bool asked = false;
    bool blankAhead = false;  // a space and more of the line follow the chunk
    bool personAsked = false;  // with blankAhead: a call to a person and a question mark follow the space
    bool poiTic = false;
    bool humble = false;
    bool formal = false;
    bool politeAnswer = false;  // the line answers はい or いいえ (speech.polite-answer)
    std::string lineBefore;     // the source text of the line before the chunk, from the start of its column
    bool threat = false;
    bool setPhrase = false;
    bool oldSelf = false;
    const word::LineCue* taste = nullptr;
    bool kanaText = false;
    output::QuoteState quotes;
    std::vector<std::uint8_t> styles;
};

word::Settings AnalysisSettings(bool text, bool verse, const TranslationOptions& options,
                                word::SessionSenses* sessionSenses) {
    word::Settings s = options.reference ? word::Settings::Reference() : word::Settings{};
    if (!options.reference) s.improvements = options.wordImprovements;
    s.text = text;
    s.terminal = text;
    s.verse = verse;
    s.wrapped = options.wrapped;
    if (!options.reference) {
        s.scorers = options.scorers;
        s.shadowScorers = options.shadowScorers;
        s.selectShadow = options.selectShadow;
        s.splitWhy = options.splitWhy;
        s.selectRules = options.selectRules;
        s.misreadModel = options.misreadModel;
    }
    s.sessionSenses = text ? sessionSenses : nullptr;
    s.documentPacks = text ? options.documentPacks : nullptr;
    s.ruleTally = options.ruleTally;
    if (options.filters != nullptr) s.filterMarks = options.filters->Marks();
    s.filterWritten = options.filterWritten;
    return s;
}

// Adds a "&#CS" control marker to tokens for each byte offset of breaks in the text they were
// scanned from: inside the token that holds the offset, else after the last word before it, else
// before the first word after it.
// first is the break of the joined lines that breaks starts with.
void AddBreakMarkers(tokenizer::Tokens& tokens, std::span<const std::size_t> breaks, std::span<const char> inWord,
                     std::size_t first) {
    const auto word = [&](std::size_t t) {
        const int type = tokens.TypeAfter(t);
        return type != tokenizer::kTypeEnd && type != tokenizer::kTypeMarkup && type != tokenizer::kTypeAsciiSpace &&
               type != tokenizer::kTypeWideSpace && !tokens.Merged(t).empty();
    };
    for (std::size_t b = 0; b < breaks.size(); b++) {
        const std::size_t at = breaks[b];
        int index = -1, length = 0;
        for (std::size_t t = 0; t < tokens.size() && index < 0; t++) {
            const tokenizer::Token& token = tokens[t];
            if (word(t) && token.sourceBegin < at && at < token.sourceEnd) {
                // Counted in characters, as the token's text folds some (１ as 1) and may drop the
                // spaces between Japanese words: the spaces count when the token kept them.
                std::size_t all = 0, head = 0, headSpaces = 0;
                for (std::size_t c = 0; c < tokens.chars.size() && c < tokens.offsets.size(); c++) {
                    if (tokens.offsets[c] < token.sourceBegin || tokens.offsets[c] >= token.sourceEnd) continue;
                    all++;
                    if (tokens.offsets[c] >= at) continue;
                    head++;
                    if (tokens.chars[c] == U' ') headSpaces++;
                }
                const std::string_view merged = tokens.Merged(t);
                std::size_t runes = all == text::RuneCount(merged) ? head : head - headSpaces;
                std::size_t bytes = 0;
                for (; runes > 0 && bytes < merged.size(); runes--) bytes += std::max<std::size_t>(1, text::DecodeRune(merged.substr(bytes)).size);
                index = static_cast<int>(t);
                length = static_cast<int>(std::min(bytes, merged.size()));
            }
        }
        for (std::size_t t = tokens.size(); t-- > 0 && index < 0;) {
            if (word(t) && tokens[t].sourceEnd <= at) {
                index = static_cast<int>(t);
                length = static_cast<int>(tokens.Merged(t).size());
            }
        }
        for (std::size_t t = 0; t < tokens.size() && index < 0; t++) {
            if (word(t)) index = static_cast<int>(t);
        }
        if (index >= 0) {
            tokens.markers.push_back({index, length, 1, b < inWord.size() && inWord[b] != 0, static_cast<int>(first + b)});
        }
    }
    std::stable_sort(tokens.markers.begin(), tokens.markers.end(),
                     [](const tokenizer::ControlMarker& a, const tokenizer::ControlMarker& b) {
                         return a.tokenIndex < b.tokenIndex;
                     });
}

// The span piece of break k of joined lines.
std::string_view BreakSpan(std::span<const char> cutBreaks, std::size_t k) {
    return k < cutBreaks.size() && cutBreaks[k] != 0 ? kCutBreakSpan : kBreakSpan;
}

// marked with a kBreakSpan piece where each line of lines (the marked texts of joined lines through
// the stages one by one) ends: after the lines up to it when they start marked, else before the
// lines after it when they end it. None when a break falls in neither way or inside a span.
// cutBreaks says which breaks fall inside a word (kCutBreakSpan).
std::optional<output::Pieces> BreakAt(const output::Pieces& marked, std::span<const std::string> lines,
                                      std::span<const char> cutBreaks) {
    const std::string whole = output::String(marked);
    std::vector<std::size_t> breaks;
    for (std::size_t k = 0; k + 1 < lines.size(); k++) {
        std::string before, after;
        for (std::size_t i = 0; i <= k; i++) before += lines[i];
        for (std::size_t i = k + 1; i < lines.size(); i++) after += lines[i];
        std::size_t at = std::string::npos;
        if (whole.starts_with(before)) {
            at = before.size();
        } else if (whole.ends_with(after)) {
            at = whole.size() - after.size();
        }
        if (at == std::string::npos || (!breaks.empty() && at <= breaks.back())) return std::nullopt;
        breaks.push_back(at);
    }
    output::Pieces out;
    std::size_t pos = 0, next = 0;
    for (const output::Piece& p : marked) {
        std::size_t from = 0;
        for (; next < breaks.size() && breaks[next] <= pos + p.text.size(); next++) {
            const std::size_t cut = breaks[next] - pos;
            if (p.span != output::SpanText && cut > 0 && cut < p.text.size()) return std::nullopt;
            if (cut > from) out.push_back({p.text.substr(from, cut - from), p.span});
            out.push_back({std::string(BreakSpan(cutBreaks, next)), output::SpanOpen});
            from = cut;
        }
        if (from < p.text.size() || (from == 0 && p.text.empty())) out.push_back({p.text.substr(from), p.span});
        pos += p.text.size();
    }
    return out;
}

// Translates one chunk: its tokens, the word analysis, then per sentence the resolve stage
// and the compose stage. The sentences are appended to out with the chunk index.
// speech is read from the start of the chunk.
void TranslateChunk(const dict::Snapshot& snap, const dict::LookupContext& lookup, const output::Pieces& chunk,
                    int index, bool text, bool verse, std::string_view before, const LineSpeech& speech, Scratch& s,
                    Generated& generated, const StageObserver& observer, const TranslationOptions& options,
                    std::vector<output::Sentence>& out) {
    s.texts.clear();
    // Joined wrapped lines: the break spans become break markers at their places in the tokens.
    std::vector<std::size_t> breaks;
    std::vector<char> inWord;
    output::Pieces unbroken;
    if (options.joinedLines) {
        std::size_t at = 0;
        for (const output::Piece& p : chunk) {
            if (p.span == output::SpanOpen && (p.text == kBreakSpan || p.text == kCutBreakSpan)) {
                breaks.push_back(at);
                inWord.push_back(p.text == kCutBreakSpan);
                continue;
            }
            if (p.span == output::SpanText) {
                output::Add(unbroken, p.text);
            } else {
                unbroken.push_back(p);
            }
            at += p.text.size();
        }
    }
    const std::vector<tokenizer::Piece> pieces = TokenizerPieces(options.joinedLines ? unbroken : chunk);
    // A word of the dictionary that starts in the text before a space and goes on past it.
    const tokenizer::SpaceJoins joins = [&](std::string_view head, std::string_view after, tokenizer::SpaceWord word) {
        using tokenizer::SpaceWord;
        if (word == SpaceWord::Ending) return dict::InClass(HDTRANS_CLASS("particle.after-space"), after);
        if (word == SpaceWord::Compound) {
            // The kanji before the space is no word of its own (a pronoun, an adverb, a row read not
            // as a bare noun: 私 学校, 今 風が), and the piece after it starts with no conjugated verb
            // (先 行って, 右 上がり).
            for (const dict::Candidate& c : snap.GetWordInfo(head, dict::LookupMode::General, lookup).list) {
                if (c.source == head && c.codes != nullptr &&
                    (ClassOf(c) == '3' || (ClassOf(c) == '1' && c.codes->part.Sub() == '2') || c.codes->gram.HasCode("Nn"))) {
                    return false;
                }
            }
            for (const dict::Candidate& c : snap.GetWordInfo(after, dict::LookupMode::General, lookup).list) {
                if (ClassOf(c) != '4' || !after.starts_with(c.source)) continue;
                const std::string_view rest = after.substr(c.source.size());
                for (int branch = 0; branch < word::kConjugationBranches; branch++) {
                    const std::string_view form = word::Conjugation(c.codes->part.VerbKind(), branch);
                    if (!form.empty() && rest.starts_with(form)) return false;
                }
            }
        }
        if (word == SpaceWord::Filler) {
            if (dict::InClass(HDTRANS_CLASS("word.pause-filler"), head)) return true;
            const dict::Candidates found = snap.GetWordInfo(head, dict::LookupMode::General, lookup);
            return std::any_of(found.list.begin(), found.list.end(), [&](const dict::Candidate& c) {
                return c.source == head && c.codes != nullptr && c.codes->part.ClassDigit() == '3' &&
                       c.codes->part.Sub() == '2';
            });
        }
        const std::size_t letterEnd = after.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz");
        const std::size_t letters = word == SpaceWord::Any ? std::min(letterEnd, after.size()) : 0;
        for (std::size_t start = 0; start < head.size();) {
            const std::string_view left = head.substr(start);
            if (word == SpaceWord::Binding && text::RuneCount(left) < 2 &&
                !(start == 0 && text::IsKanji(text::DecodeRune(left).cp))) {
                break;
            }
            if (word == SpaceWord::Phrase && (start > 0 || text::RuneCount(left) < 2)) break;
            // The candidates point into the query, so it lives as long as they do.
            const std::string query = std::string(left) + std::string(after);
            if (!snap.KeyPast(query, left.size(), lookup)) {
                start += std::max<std::size_t>(1, text::DecodeRune(left).size);
                continue;
            }
            const dict::Candidates words = snap.GetWordInfo(query, dict::LookupMode::General, lookup);
            for (const dict::Candidate& c : words.list) {
                if (c.source.size() <= left.size()) continue;
                if (c.source.size() - left.size() < letters) continue;
                // A name: a person or a work, or a row of the name layer other than a place.
                const bool place = c.codes != nullptr && c.codes->sem.HasPrefix("QCT");
                const bool name = (c.codes != nullptr && (c.codes->sem.HasPrefix("QPN") || c.codes->sem.HasPrefix("QWK"))) ||
                                  (c.user != nullptr && c.user->nameLayer && !place);
                bool bound = false;
                if (word == SpaceWord::Binding && ClassOf(c) == '4' && c.codes->gram.HasCode("Pj") && c.codes->gram.HasCode("Tu") &&
                    c.codes->gram.HasCode("Ma")) {
                    const std::string_view rest = std::string_view(query).substr(c.source.size());
                    for (int branch = 0; branch < word::kConjugationBranches; branch++) {
                        const std::string_view form = word::Conjugation(c.codes->part.VerbKind(), branch);
                        if (!form.empty() && rest.starts_with(form)) bound = true;
                    }
                    if (bound) {
                        const dict::Candidates right = snap.GetWordInfo(after, dict::LookupMode::General, lookup);
                        // A verdict of word.copula-verdict (あり 괜찮다) is no word that the verb would cut
                        // into (では ありません).
                        for (const dict::Candidate& r : right.list) {
                            if (ClassOf(r) == '8' && dict::InClass(HDTRANS_CLASS("word.copula-verdict"), r.source)) continue;
                            if (r.source.size() > c.source.size() - left.size() && r.codes != nullptr &&
                                std::string_view("0134789").find(ClassOf(r)) != std::string_view::npos) {
                                bound = false;
                            }
                        }
                    }
                }
                const bool phrase = word == SpaceWord::Phrase && text::RuneCount(c.source.substr(left.size())) >= 2;
                // Spelled out, the word ends before no hiragana but a particle or a copula: it does not
                // take the stem of a word written after the space (通 知 表が; not 先 行くね, 先行 + くね).
                bool spelled = false;
                if (word == SpaceWord::Spelled) {
                    const std::string_view rest = std::string_view(query).substr(c.source.size());
                    const char32_t next = rest.empty() ? 0 : text::DecodeRune(rest).cp;
                    spelled = !(next >= U'ぁ' && next <= U'ゖ') || std::u32string_view(U"がをはもでとへのにやかだじ").find(next) != std::u32string_view::npos;
                }
                bool compound = false;
                if (word == SpaceWord::Compound && start == 0 && ClassOf(c) == '1') {
                    // A word of kanji read in Sino-Korean, each kanji by its own syllable (紅白 홍백, 人間 인간).
                    std::string_view key = c.source;
                    std::string sino;
                    bool kanji = true;
                    while (!key.empty() && kanji) {
                        const text::Rune r = text::DecodeRune(key);
                        const auto written = dict::Written(r.cp);
                        kanji = text::IsKanji(r.cp) && written.has_value();
                        if (kanji) text::AppendRune(sino, *written);
                        key.remove_prefix(r.size);
                    }
                    kanji = kanji && c.target == sino && !after.starts_with(head);
                    const std::string_view rest = std::string_view(query).substr(c.source.size());
                    const char32_t next = rest.empty() ? 0 : text::DecodeRune(rest).cp;
                    const bool japanese = text::IsKanji(next) || (next >= U'ぁ' && next <= U'ヿ');
                    compound = kanji && (!japanese || rest.starts_with("って") || rest.starts_with("じゃ") ||
                                         std::u32string_view(U"がをはもでとへのにやかだ").find(next) != std::u32string_view::npos);
                }
                const bool fits = word == SpaceWord::Any || spelled || compound ||
                                  (word == SpaceWord::Binding && (name || bound)) || phrase;
                if (fits) return true;
            }
            start += std::max<std::size_t>(1, text::DecodeRune(left).size);
        }
        return false;
    };
    tokenizer::TokenizeSpans(pieces, text, s.tokens, text && !options.reference ? &joins : nullptr);
    if (!breaks.empty()) {
        AddBreakMarkers(s.tokens, breaks, inWord, s.breaksRead);
        s.breaksRead += breaks.size();
    }
    if (observer.tokens) observer.tokens(observer.context, index, s.tokens);

    word::Analysis analysis;
    word::Settings settings = AnalysisSettings(text, verse, options, s.sessionSenses);
    settings.before = before;
    if (options.joinedLines) settings.lineBreaks = options.lineBreaks;
    settings.lineBefore = speech.lineBefore;
    settings.quoteDepth = speech.quotes.depth;
    settings.quoteCount = speech.quotes.count;
    settings.quoteStyles = speech.styles;
    if (s.decision != nullptr) {
        settings.lineLevel = LineLevelOf(s.decision->level);
        settings.authoritative = s.decision->authoritative;
        settings.prose = s.decision->prose;
        settings.casualCue = s.decision->key == "casual" && !speech.politeAnswer;
        settings.quoteLevels = s.quoteLevels;
    }
    settings.blankAhead = speech.blankAhead;
    settings.personAsked = speech.personAsked;
    settings.poiTic = speech.poiTic;
    settings.humbleLine = speech.humble;
    settings.formalLine = speech.formal;
    settings.threatLine = speech.threat;
    settings.setLine = speech.setPhrase;
    settings.oldSelfLine = speech.oldSelf;
    settings.tasteLine = speech.taste;
    settings.kanaText = speech.kanaText;
    settings.narrated = speech.narrated;
    word::Analyze(s.tokens, snap, lookup, settings, s.arena, analysis);
    if (observer.analysis) observer.analysis(observer.context, index, s.tokens, analysis);

    output::Settings composeSettings = ComposeSettings(text);
    composeSettings.casual = text && speech.casual;
    composeSettings.casualMarkedOnly = speech.markedOnly;
    composeSettings.asked = text && speech.asked;
    composeSettings.narrated = speech.narrated;
    composeSettings.spoken = speech.spoken != pipeline::Spoken::No;
    composeSettings.spokenByEnd = speech.spoken == pipeline::Spoken::End;
    composeSettings.literal = text && !options.reference && options.wordImprovements.literalCleanup;
    composeSettings.quotes = speech.quotes;
    composeSettings.quoteStyles = &speech.styles;
    composeSettings.markerBeforeWord = options.joinedLines;
    std::size_t counted = 0;  // tokens read into composeSettings.quotes
    for (std::size_t k = 0; k < analysis.sentences.size(); k++) {
        const word::Sentence& sentence = analysis.sentences[k];
        const std::size_t start = std::min(static_cast<std::size_t>(sentence.first), s.tokens.size());
        for (; (composeSettings.casual || composeSettings.asked) && counted < start; counted++) {
            composeSettings.quotes = output::QuotesAfter(composeSettings.quotes, s.tokens.Raw(counted));
        }
        output::Sentence done;
        done.chunk = index;
        {
            std::unique_lock<std::mutex> lock(generated.mu, std::defer_lock);
            if (options.ruleTally != nullptr) lock.lock();
            const rules::Program& program = options.rules ? *options.rules
                                             : generated.hasRules ? generated.rules : RulesProgram();
            ResolveSentence(program, generated.families, analysis, k);
            if (observer.resolved) observer.resolved(observer.context, index, static_cast<int>(k), sentence.chain);
            ResolvedItems(sentence.chain, s.items);
            MarkCopySpaces(snap, lookup, s.tokens, s.items);
            MarkRubyWords(lookup, s.items);
            BuildTexts(s.tokens, analysis, sentence.first, sentence.last, s.texts);
            s.markers.assign(s.tokens.markers.begin() + sentence.markerBegin,
                             s.tokens.markers.begin() + sentence.markerEnd);
            int last = sentence.last;
            const bool joined = JoinAfterSpace(s.tokens, sentence.first, last, s.texts, s.items, s.markers);
            s.composer.Compose(s.items, s.texts, sentence.first, last, s.markers, composeSettings,
                               generated.families, done.pieces);
            if (joined) s.texts.clear();
        }
        if (observer.composed) observer.composed(observer.context, index, static_cast<int>(k), done.pieces);
        if (observer.dropped) observer.dropped(observer.context, index, static_cast<int>(k), s.composer.Dropped());
        out.push_back(std::move(done));
    }
}

// Whether observer takes any stage of a line.
bool Observes(const StageObserver& o) {
    return !o.levelsOnly && (o.text || o.pieces || o.tokens || o.analysis || o.resolved || o.composed || o.dropped || o.cleaned || o.restored ||
                             o.filterLog);
}

// One line through every stage of the text path; the line's trailing "\r" is written
// back by the caller.
// carry is the quote an earlier line left open for this one.
// narrated, when set, replaces the document's narration (wrapped lines read it from their own text).
// parts, when given, are the lines that body joins: each is normalized, sounded and protected on its
// own, with a kBreakSpan between them that the chunks turn into break markers.
std::string TranslateBody(const dict::Snapshot& snap, pipeline::DocumentContext& doc, std::string_view asWritten,
                          QuoteCarry carry, Scratch& s, Generated& generated, const StageObserver& observer,
                          const TranslationOptions& options, std::optional<bool> narrated,
                          std::span<const std::string> parts) {
    RubyLookup ruby{snap, asWritten};
    const auto withoutReadings = [&](std::string_view text) {
        if (options.reference || !pipeline::HasRubyMarkup(text)) return std::string(text);
        std::string out = pipeline::DropRubyReadings(text, {InflectsRubyBase, SpellsRubyBase, CommonRubyBase, KanaWordAlone, SettlesRuby, EndsRubyWord, RubyPerson, KanjiPerson, RubyCalled, RubyRepeats, NameRuby, &ruby});
        // The forms whose reading StripRuby drops pick a row by it too.
        names::internal::RubyMatch m;
        for (std::size_t at = 0; names::internal::FindRuby(out, at, m); at = m.end) {
            const std::string_view after = std::string_view(out).substr(m.end);
            // The ruby of a person is the name as it is written.
            const std::string_view before = std::string_view(out).substr(0, m.begin);
            if (!NamedByRuby(ruby, before, m, after)) {
                if (pipeline::internal::ReadingOf(m.base, m.reading, after) || StemRead(snap, m.base, m.reading, after)) SettlesRuby(&ruby, m.base, m.reading, after);
            } else if (!AloneOnLine(before, after) && !RubyRepeats(&ruby, m.base)) {
                NameRuby(&ruby, m.base, m.reading);
            }
        }
        return out;
    };
    const std::string body = withoutReadings(asWritten);
    pipeline::LineFacts facts = pipeline::ReadLine(doc, body);
    if (body != asWritten) facts.verse = doc.verseLines.count(std::string(asWritten)) > 0;
    if (facts.wholeLine && parts.empty()) return *facts.wholeLine;
    const pipeline::LineLookup lookup = pipeline::LookupOf(doc, facts);
    pipeline::LineContext ctx = pipeline::ContextOf(doc, lookup);
    if (narrated) ctx.narrated = *narrated;
    if (options.filters) ctx.lookup.user = options.filters->User();
    if (!ruby.read.empty()) ctx.lookup.read = &ruby.read;
    if (!ruby.words.empty()) ctx.lookup.rubyWords = &ruby.words;
    if (!ruby.stems.empty()) ctx.lookup.stems = &ruby.stems;
    std::optional<RubyNames> names;
    if (!ruby.names.empty()) {
        names.emplace(snap, doc, ctx.lookup, ruby.names);
        ctx.lookup.plain = &*names->plain;
        ctx.named = ctx.lookup.named = &names->named;
    }
    const auto memo = std::make_unique<dict::LookupMemo>();
    ctx.lookup.memo = memo.get();
    ctx.exclamationNa = !options.reference && options.wordImprovements.exclamationNa;
    ctx.dialectForms = !options.reference && options.wordImprovements.dialectForms;

    const RespellLookup respell{snap, ctx.lookup, &ctx, options.wordImprovements.predicateVariants, &ruby.names};
    const auto normalize = [&](std::string_view text) {
        std::string normalized = pipeline::JoinBraceRuby(
            pipeline::Normalize(text, ctx,
                                {WordHoldsRun, options.reference ? nullptr : StressedWordStart, &respell,
                                 options.reference ? nullptr : EndsInVerb, options.reference ? nullptr : EndsInDictionaryVerb,
                                 options.reference ? nullptr : DictionaryVerbIs, options.reference ? nullptr : AdjectiveStemIs,
                                 options.reference ? nullptr : WordIs, options.reference ? nullptr : KeyReach,
                                 options.reference ? nullptr : DictionaryIchidanIs, options.reference ? nullptr : DictionaryVowelStemIs,
                                 options.reference ? nullptr : NaStemIs, options.reference ? nullptr : PersonNameIs,
                                 options.reference ? nullptr : DocumentNameIs, options.reference ? nullptr : KanaWordHolds,
                                 options.reference ? nullptr : PlainNounIs, options.reference ? nullptr : RubyNameIs}),
            ReadBase, &snap);
        if (!options.reference) {
            normalized = pipeline::RespellVariants(normalized, WordKeepsVariant, &respell);
            normalized = pipeline::RespellKatakanaEndings(normalized);
            normalized = pipeline::RespellKanjiCries(normalized);
            normalized = pipeline::RespellOldForms(normalized, OldFormHeld, &respell);
            normalized = pipeline::RespellIterationMarks(normalized, WordHoldsRun, KanjiNoun, &respell);
        }
        return normalized;
    };
    const auto front = [&](std::string_view text, output::Pieces& typedOut, output::Pieces& markedOut,
                           std::string& normalized, std::string& sounded) {
        normalized = normalize(text);
        sounded = pipeline::Sound(normalized, ctx, snap);
        typedOut = pipeline::ProtectTyped(sounded, ctx, snap);
        markedOut = pipeline::MarkCornerBrackets(typedOut);
    };
    output::Pieces typed, marked;
    std::string normalized, sounded;
    front(facts.text, typed, marked, normalized, sounded);
    if (!parts.empty()) {
        // The breaks fall where the lines through the stages one by one meet in the joined text;
        // where a stage changed the text across a break, the lines keep their own stages.
        std::vector<std::string> partMarked;
        output::Pieces partsTyped, partsMarked;
        std::string partsNormalized, partsSounded;
        for (std::size_t k = 0; k < parts.size(); k++) {
            output::Pieces partTyped, partMarkedPieces;
            std::string partNormalized, partSounded;
            front(pipeline::ReadLine(doc, withoutReadings(parts[k])).text, partTyped, partMarkedPieces, partNormalized, partSounded);
            partMarked.push_back(output::String(partMarkedPieces));
            if (k > 0) partsMarked.push_back({std::string(BreakSpan(options.cutBreaks, k - 1)), output::SpanOpen});
            output::Append(partsMarked, std::move(partMarkedPieces));
            output::Append(partsTyped, std::move(partTyped));
            partsNormalized += partNormalized;
            partsSounded += partSounded;
        }
        std::optional<output::Pieces> broken = BreakAt(marked, partMarked, options.cutBreaks);
        if (broken) {
            marked = std::move(*broken);
        } else {
            typed = std::move(partsTyped);
            marked = std::move(partsMarked);
            normalized = std::move(partsNormalized);
            sounded = std::move(partsSounded);
        }
    }
    if (observer.text) observer.text(observer.context, "N", normalized);
    if (observer.text) observer.text(observer.context, "SN", sounded);
    if (observer.pieces) observer.pieces(observer.context, "P", -1, marked);

    std::vector<std::string> gaps;
    const std::vector<pipeline::Chunk> chunks = pipeline::Segment(marked, &gaps, options.reference ? nullptr : &snap);
    LineSpeech speech;
    const word::LineCue taste(facts.text, dict::ClassMembers(HDTRANS_CLASS("word.taste-cue")));
    std::vector<bool> casual;
    if (!options.reference) {
        speech.asked = true;
        speech.poiTic = word::PoiTicLine(facts.text);
        speech.humble = word::LineHolds(facts.text, dict::ClassMembers(HDTRANS_CLASS("speech.humble-cue")),
                                        dict::ClassMembers(HDTRANS_CLASS("speech.humble-lookalike")));
        speech.formal = word::LineHolds(facts.text, dict::ClassMembers(HDTRANS_CLASS("speech.formal-cue")),
                                        dict::ClassMembers(HDTRANS_CLASS("speech.humble-lookalike")));
        speech.threat = word::LineHolds(facts.text, dict::ClassMembers(HDTRANS_CLASS("speech.threat-cue")), {});
        speech.setPhrase = word::LineHolds(facts.text, dict::ClassMembers(HDTRANS_CLASS("speech.set-cue")), {});
        speech.politeAnswer = word::LineHolds(facts.text, dict::ClassMembers(HDTRANS_CLASS("speech.polite-answer")), {});
        speech.taste = &taste;
        speech.kanaText = word::KanaTextLine(facts.text);
        speech.oldSelf = word::LineHolds(body, dict::ClassMembers(HDTRANS_CLASS("speech.old-self-cue")),
                                         dict::ClassMembers(HDTRANS_CLASS("speech.old-self-lookalike")));
        speech.narrated = ctx.narrated;
        speech.quotes = {carry.depth, carry.depth > 0 ? 1 : 0};
        speech.styles = pipeline::QuoteStyles(output::String(marked), carry.depth);
        // A ます drawn out before its す (行きま～す！) ends its own sentence politely and no other one (SND-40).
        if (text::Contains(facts.text, "ま～") || text::Contains(facts.text, "ま〜")) {
            const std::vector<std::uint8_t> written = pipeline::QuoteStyles(facts.text, carry.depth);
            for (std::size_t k = 0; k < speech.styles.size() && written.size() == speech.styles.size(); k++) {
                speech.styles[k] &= written[k] | static_cast<std::uint8_t>(~(pipeline::kPoliteSpeech | pipeline::kPoliteForm));
            }
        }
        speech.casual = options.speech == Speech::Soft;
        const std::string collapsed = pipeline::internal::CollapseTsuRuns(facts.text, {WordHoldsRun, nullptr, &respell});
        const FusedLookup fusedLookup{ctx, snap};
        const pipeline::FusedTest fused{HoldsFusedAdjective, &fusedLookup};
        // Soft reads the casual quotes only to tell polite talk in a line with でしょ (below).
        if (!speech.casual || PoliteTalkAsked(facts.text, speech.styles)) casual = pipeline::CasualQuotes(collapsed, carry.depth, fused);
        // Soft: a line of a document without 「」 that reads as speech (spec SPC-18).
        if (speech.casual && !speech.narrated) speech.spoken = pipeline::SpokenLine(collapsed, carry.depth, fused);
        if (!speech.casual) {
            // Strict: the quotes whose Japanese is casual speech, read before normalizing
            // (知らねえ, 言っとく).
            if (casual.size() == speech.styles.size()) {
                for (std::size_t k = 0; k < casual.size(); k++) {
                    if (!casual[k] || speech.styles[k] != 0) continue;
                    speech.styles[k] = output::kCasualSpeech;
                    speech.casual = speech.markedOnly = true;
                }
            }
        }
    }
    const auto compose = [&](LineSpeech pass, const StageObserver& watch, const TranslationOptions& opts) {
        std::vector<output::Sentence> sentences;
        std::string before;
        s.breaksRead = 0;
        if (watch.pass) watch.pass(watch.context);
        for (std::size_t i = 0; i < chunks.size(); i++) {
            if (watch.pieces) watch.pieces(watch.context, "CH", static_cast<int>(i), chunks[i]);
            if (!gaps[i].empty() && gaps[i] != output::kPhraseGap) {
                before.clear();  // a column starts as a line does
                pass.lineBefore.clear();
            }
            pass.blankAhead = i + 1 < chunks.size() && (gaps[i + 1].empty() || gaps[i + 1] == output::kPhraseGap) &&
                              !output::String(chunks[i + 1]).empty();
            pass.personAsked = pass.blankAhead && pipeline::internal::AskedPerson(output::String(chunks[i + 1]));
            TranslateChunk(snap, ctx.lookup, chunks[i], static_cast<int>(i), true, facts.verse, before, pass, s,
                           generated, watch, opts, sentences);
            std::string chunkText = output::String(chunks[i]);
            for (const std::string_view span : {kBreakSpan, kCutBreakSpan}) {
                for (std::size_t at; (at = chunkText.find(span)) != std::string::npos;) chunkText.erase(at, span.size());
            }
            pass.quotes = output::QuotesAfter(pass.quotes, chunkText);
            pass.lineBefore += chunkText;
            if (const std::string_view t = word::TrimRunes(chunkText, " 　"); !t.empty()) before = word::LastChar(t);
        }
        const output::Pieces cleaned = output::Cleanup(sentences, gaps);
        if (watch.cleaned) watch.cleaned(watch.context, cleaned);
        const pipeline::RestoreSteps steps = pipeline::RestoreAll(
            cleaned, typed, /*keepBrackets=*/true, !opts.reference && opts.wordImprovements.literalCleanup);
        if (watch.restored) watch.restored(watch.context, steps);
        return steps.line;
    };
    // でしょ in a quote of polite talk seeks agreement politely (知らなかったでしょ 몰랐죠): a quote of
    // polite speech whose Korean ends a sentence politely (그렇습니다, 봐 주세요; not 일어나 of
    // なさい, not a 済ませた or ますます) and whose Japanese has no casual mark (よ, ね).
    if (!options.reference && PoliteTalkAsked(facts.text, speech.styles)) {
        TranslationOptions trial = options;
        trial.ruleTally = nullptr;
        const std::vector<bool> polite =
            output::PoliteQuotes(compose(speech, observer.levelsOnly ? observer : StageObserver{}, trial), carry.depth);
        for (std::size_t k = 0; k < speech.styles.size() && k < polite.size(); k++) {
            const bool casualMark = k < casual.size() && casual[k];
            if ((speech.styles[k] & output::kPoliteStyle) != 0 && polite[k] && !casualMark) {
                speech.styles[k] |= output::kPoliteTalkStyle;
            }
        }
    }
    if (!speech.markedOnly) {
        if (!speech.casual) return output::SpokenWords(compose(speech, observer, options), carry.depth, speech.styles);
        // Soft: every plain quote is casual speech and takes the spoken words (것은 건).
        std::vector<std::uint8_t> spoken = speech.styles;
        for (std::uint8_t& style : spoken) {
            if (style == 0) style = output::kCasualSpeech;
        }
        return output::SpokenWords(compose(speech, observer, options), carry.depth, spoken,
                                   speech.spoken != pipeline::Spoken::No);
    }
    // A casual quote whose Korean keeps a polite end (고마워요, 좋네요) keeps its plain ends:
    // 해체 next to 해요체 reads as two speakers. The line is composed again without it, or
    // for an observer, which the first pass does not report to.
    // The first pass counts no rules either; the line is composed again when they are counted.
    TranslationOptions trial = options;
    trial.ruleTally = nullptr;
    const std::string first = compose(speech, observer.levelsOnly ? observer : StageObserver{}, trial);
    const std::vector<bool> polite = output::PoliteQuotes(first, carry.depth);
    bool again = Observes(observer) || options.ruleTally != nullptr;
    for (std::size_t k = 0; k < speech.styles.size(); k++) {
        if (speech.styles[k] != output::kCasualSpeech) continue;
        if (polite.size() == speech.styles.size() && !polite[k]) continue;
        speech.styles[k] = 0;
        again = true;
    }
    return output::SpokenWords(again ? compose(speech, observer, options) : first, carry.depth, speech.styles);
}

// TranslateBody with the ruby tags <R reading>base</R> read as brace ruby (LAY-4) and written back.
std::string TranslateRubyBody(const dict::Snapshot& snap, pipeline::DocumentContext& doc, std::string_view body,
                              QuoteCarry carry, Scratch& s, Generated& generated, const StageObserver& observer,
                              const TranslationOptions& options, std::optional<bool> narrated = std::nullopt,
                              std::span<const std::string> parts = {}) {
    const std::string braced = pipeline::RTagsAsBraceRuby(body);
    if (braced.empty() || !parts.empty()) {
        return TranslateBody(snap, doc, body, carry, s, generated, observer, options, narrated, parts);
    }
    return pipeline::BraceRubyAsRTags(
        TranslateBody(snap, doc, braced, carry, s, generated, observer, options, narrated, parts));
}

// Watches the resolved chains of a line for its first and last words.
struct EdgeWatch {
    std::vector<output::ResolvedItem> items;
    WrapEdges edges;
    // The speech-level stage, which reads the line's chains from this pass too; nullptr when it does not.
    const StageObserver* levels = nullptr;
};

void WatchEdges(void* context, int chunk, int sentence, const word::Chain& chain) {
    auto* watch = static_cast<EdgeWatch*>(context);
    ResolvedItems(chain, watch->items);
    AddWrapEdges(watch->items, watch->edges);
    if (watch->levels != nullptr && watch->levels->resolved)
        watch->levels->resolved(watch->levels->context, chunk, sentence, chain);
}

void WatchEdgePass(void* context) {
    const StageObserver* levels = static_cast<EdgeWatch*>(context)->levels;
    if (levels != nullptr && levels->pass) levels->pass(levels->context);
}

// Watches two joined lines (CutRun) for a word read across their break: a word the dictionary or a
// conjugation read (ReadWord) that starts before the break and covers the run after it, with the
// break in its stem where it makes a stem with the run (CutStem), or in its ending where that cuts the
// word (CutEnding), not after the ending (思います / よう).
struct CutWatch {
    std::string run;  // the start of the line after the break that the word covers (CutRun)
    char32_t after = 0;  // the character after run
    bool inStem = true;     // a break inside a stem may cut the word (WrapCut::stem)
    bool common = false;    // a proper noun needs a kanji, katakana or の after the run (WrapCut::common)
    bool inEnding = false;  // a break inside an ending cuts the word (CutEnding)
    const dict::Snapshot* snap = nullptr;
    std::string formRun;       // the start of the line after the break that a form cut short covers (CutForm)
    std::size_t lastNoun = 0;  // the bytes of the noun the line ends with, 0 for none
    std::string next;                      // the line after the break
    std::size_t unread = 0;                // the bytes before the break in kana that neither line read
    bool form = false;                     // the word across the break is cut in a form (CutForm)
    // The break markers of each chunk, with the text of the token each stands in.
    std::vector<std::vector<std::pair<tokenizer::ControlMarker, std::string>>> markers;
    std::vector<output::ResolvedItem> items;
    bool across = false;
};

void WatchCutTokens(void* context, int chunk, const tokenizer::Tokens& tokens) {
    auto* watch = static_cast<CutWatch*>(context);
    if (chunk < 0) return;
    if (watch->markers.size() <= static_cast<std::size_t>(chunk)) watch->markers.resize(static_cast<std::size_t>(chunk) + 1);
    watch->markers[static_cast<std::size_t>(chunk)].clear();
    for (const tokenizer::ControlMarker& m : tokens.markers) {
        if (m.markerKind == 1 && m.tokenIndex >= 0 && static_cast<std::size_t>(m.tokenIndex) < tokens.size()) {
            watch->markers[static_cast<std::size_t>(chunk)].emplace_back(m, std::string(tokens.Merged(static_cast<std::size_t>(m.tokenIndex))));
        }
    }
}

void WatchCutWords(void* context, int chunk, int, const word::Chain& chain) {
    auto* watch = static_cast<CutWatch*>(context);
    if (chunk < 0 || static_cast<std::size_t>(chunk) >= watch->markers.size()) return;
    ResolvedItems(chain, watch->items);
    for (std::size_t i = 0; i < watch->items.size() && !watch->across; i++) {
        const output::ResolvedItem& it = watch->items[i];
        for (const auto& [m, token] : watch->markers[static_cast<std::size_t>(chunk)]) {
            if (it.tokenIndex != m.tokenIndex || it.offset >= m.textLength || !ReadWord(it)) continue;
            const std::size_t covered = static_cast<std::size_t>(std::max(0, it.offset + it.length - m.textLength));
            const std::string_view word =
                std::string_view(token).substr(std::min<std::size_t>(it.offset, token.size()), static_cast<std::size_t>(it.length));
            const std::size_t head = static_cast<std::size_t>(m.textLength - it.offset);
            const std::string_view before = word.substr(0, head);
            if (!watch->formRun.empty() && covered >= watch->formRun.size() && before.size() >= watch->lastNoun &&
                CutForm(*watch->snap, i > 0 ? &watch->items[i - 1] : nullptr, it, word, head, watch->next, watch->formRun, watch->unread)) {
                watch->across = watch->form = true;
            }
            if (watch->run.empty() || covered < watch->run.size()) continue;
            // A proper noun read across a break between two kanji is a name or place before its title or suffix (大阪 /
            // 府の, 横 / 浜市の), not a word before a case particle (山 / 川が is no 山川 야마카와).
            if (watch->common && std::string_view(!it.entry.code.empty() ? it.entry.code : it.first.code).starts_with("13") &&
                !text::IsKanji(watch->after) && !(watch->after >= U'ァ' && watch->after <= U'ヺ') && watch->after != U'の') {
                continue;
            }
            const bool inStem = head + it.endingSurface.size() <= static_cast<std::size_t>(it.length);
            if (inStem ? watch->inStem && CutStem(before, watch->run, watch->after) : watch->inEnding) watch->across = true;
        }
    }
}

// The most lines one sentence is joined from; past it only a line whose last word goes on in the next is
// joined, up to twice as many.
constexpr std::size_t kMaxJoined = 12;

// The text of a line without its "\r" and the blanks around it, and those blanks.
struct LineParts {
    std::string_view lead, body, trail;
    bool cr = false;
};

LineParts PartsOf(std::string_view line) {
    LineParts p;
    p.cr = line.ends_with('\r');
    if (p.cr) line.remove_suffix(1);
    std::size_t from = 0, to = line.size();
    while (from < to) {
        if (line[from] == ' ' || line[from] == '\t') {
            from++;
        } else if (line.substr(from).starts_with("　")) {
            from += std::string_view("　").size();
        } else {
            break;
        }
    }
    while (to > from) {
        if (line[to - 1] == ' ' || line[to - 1] == '\t') {
            to--;
        } else if (line.substr(from, to - from).ends_with("　")) {
            to -= std::string_view("　").size();
        } else {
            break;
        }
    }
    p.lead = line.substr(0, from);
    p.body = line.substr(from, to - from);
    p.trail = line.substr(to);
    return p;
}

// The text path over wrapped lines (TranslationOptions::wrapped). Each line is translated on its
// own first, its narration read from its own text; a run of lines that go on in the next
// (GoesOn) is then translated as one line, its breaks carried to the translation as kBreakMark,
// and split back there. When the marks do not come back one for each break, with text between
// each two, the lines keep their own translations. The lines before context are read only.
std::vector<std::string> TranslateWrapped(const dict::Snapshot& snap, pipeline::DocumentContext& doc,
                                          std::span<const std::string> lines, const std::vector<bool>& closed,
                                          Scratch& s, Generated& generated, const StageObserver& observer,
                                          const TranslationOptions& options, std::size_t context) {
    const auto narratedOf = [](std::string_view text) { return text.find("「") != std::string_view::npos; };
    // The decision of the speech-level stage for lines [first, last] of the call.
    const auto use = [&](std::size_t first, std::size_t last) {
        UseDecision(s, first >= context ? options.sourceDecisions : nullptr, first - context, last - context);
    };
    // The lines are translated as AloneText; their translations keep the arrows they end with.
    std::vector<std::string> bare(lines.size()), alone(lines.size());
    std::vector<std::string_view> arrows(lines.size());
    std::vector<WrapEdges> edges(lines.size());
    std::vector<QuoteCarry> used(lines.size());
    QuoteCarry carry;
    for (std::size_t i = 0; i < lines.size(); i++) {
        arrows[i] = ArrowOf(lines[i]);
        bare[i] = WithoutArrow(lines[i]);
        const LineQuotes quotes = QuotesOf(lines[i], carry);
        used[i] = closed[i] ? quotes.start : QuoteCarry{};
        carry = quotes.end;
        EdgeWatch watch;
        StageObserver edgeObserver;
        edgeObserver.context = &watch;
        edgeObserver.resolved = WatchEdges;
        use(i, i);
        // a line translated on its own keeps this translation: the speech-level stage reads it here
        if (observer.levelsOnly && i >= context) {
            watch.levels = &observer;
            edgeObserver.pass = WatchEdgePass;
            if (observer.line) observer.line(observer.context, static_cast<int>(i - context));
        }
        alone[i] = TranslateRubyBody(snap, doc, AloneText(lines[i]), used[i], s, generated, edgeObserver, options,
                                 narratedOf(lines[i]));
        if (s.sessionSenses != nullptr) s.sessionSenses->FinishLine();
        edges[i] = std::move(watch.edges);
    }
    // Whether line k and the next one are read with a word across their break (始め / るとか), read as the
    // joined lines are: with the white space before line k when it starts them.
    // joined: the two lines are joined in any case, and only a form cut short is read again.
    // Where a group with a form cut short did not split, its lines, those before formsFrom, are joined again
    // without such forms and without the words beside their breaks.
    std::size_t formsFrom = 0;
    bool formRead = false;
    const auto readAcross = [&](std::size_t k, bool starts, bool joined = false) {
        WrapCut cut = CutRun(bare[k], edges[k], lines[k + 1], edges[k + 1]);
        const WrapCut form = k < formsFrom ? WrapCut{} : CutFormRun(snap, bare[k], edges[k], lines[k + 1], edges[k + 1]);
        if (form.run.empty() && (cut.run.empty() || joined)) return false;
        const LineParts head = PartsOf(bare[k]);
        const std::vector<std::string> texts{std::string(starts ? head.lead : std::string_view()) + std::string(head.body),
                                             std::string(PartsOf(bare[k + 1]).body)};
        CutWatch watch;
        watch.inEnding = CutEnding(cut.run, edges[k]);
        watch.inStem = cut.stem;
        watch.common = cut.common;
        watch.run = std::move(cut.run);
        const std::string_view rest = std::string_view(texts[1]).substr(std::min(watch.run.size(), texts[1].size()));
        watch.after = rest.empty() ? 0 : text::DecodeRune(rest).cp;
        watch.snap = &snap;
        watch.formRun = form.run;
        watch.next = texts[1];
        if (edges[k].looseEnd && !edges[k + 1].unreadStart.empty()) {
            watch.unread = edges[k].tail.empty() ? bare[k].size() : static_cast<std::size_t>(edges[k].tail.front().keyEnd);
        }
        // The noun in kana that the line ends with, which a word across the break may not start inside (ひまわり / ました).
        const std::optional<WrapWord>& last = edges[k].last;
        if (last && !edges[k].looseEnd && last->detail == output::DetailClass::None && last->code.starts_with('1')) {
            watch.lastNoun = static_cast<std::size_t>(edges[k].lastLength);
        }
        StageObserver cutObserver;
        cutObserver.context = &watch;
        cutObserver.tokens = WatchCutTokens;
        cutObserver.resolved = WatchCutWords;
        static constexpr char kInWord[] = {1};
        TranslationOptions joinedOptions = options;
        joinedOptions.joinedLines = true;
        joinedOptions.cutBreaks = kInWord;
        joinedOptions.ruleTally = nullptr;
        word::SessionSenses* const senses = s.sessionSenses;
        s.sessionSenses = nullptr;
        use(k, k + 1);
        TranslateRubyBody(snap, doc, texts[0] + texts[1], used[k], s, generated, cutObserver, joinedOptions,
                          narratedOf(lines[k]) || narratedOf(lines[k + 1]), texts);
        s.sessionSenses = senses;
        formRead = formRead || watch.form;
        return watch.across;
    };
    std::vector<std::string> out(lines.size());
    for (std::size_t i = 0; i < lines.size();) {
        std::size_t j = i;
        formRead = false;
        std::vector<char> cuts;
        while (j + 1 < lines.size() && j + 1 - i < 2 * kMaxJoined) {
            if (j + 1 - i >= kMaxJoined) {
                if (!readAcross(j, j == i)) break;
                cuts.push_back(1);
            } else if (GoesOn(lines[j], edges[j], lines[j + 1], edges[j + 1])) {
                // A line that ends in a particle read as one is not cut there.
                const bool whole = ArrowOf(lines[j]).empty() && !edges[j].looseEnd && edges[j].last &&
                                   edges[j].last->code.starts_with('2');
                cuts.push_back(!whole && readAcross(j, j == i, true) ? 1 : 0);
            } else if (readAcross(j, j == i)) {
                cuts.push_back(1);
            } else {
                break;
            }
            j++;
        }
        std::vector<std::string> pieces;
        std::vector<LineParts> parts;
        if (j > i && j >= context) {
            std::string joined;
            std::vector<std::string> texts;
            bool narrated = false;
            for (std::size_t k = i; k <= j; k++) {
                parts.push_back(PartsOf(bare[k]));
                texts.emplace_back(k == i ? parts.back().lead : std::string_view());
                texts.back() += parts.back().body;
                joined += texts.back();
                narrated = narrated || narratedOf(lines[k]);
            }
            std::vector<tokenizer::LineBreak> breaks(j - i);
            for (std::size_t k = i; k < j; k++) {
                if (cuts[k - i] == 0 && k >= formsFrom) breaks[k - i] = WordsAt(bare[k], edges[k], bare[k + 1], edges[k + 1]);
            }
            TranslationOptions joinedOptions = options;
            joinedOptions.joinedLines = true;
            joinedOptions.cutBreaks = cuts;
            joinedOptions.lineBreaks = breaks;
            if (observer.line) observer.line(observer.context, static_cast<int>(std::max(i, context) - context));
            use(i, j);
            pieces = SplitAtBreaks(
                TranslateRubyBody(snap, doc, joined, used[i], s, generated, observer, joinedOptions, narrated, texts),
                j - i + 1, cuts);
            if (pieces.empty() && formRead) {
                formsFrom = j;
                if (s.sessionSenses != nullptr) s.sessionSenses->pending.clear();
                continue;
            }
            if (s.sessionSenses != nullptr) s.sessionSenses->FinishLine();
        }
        for (std::size_t k = i; k <= j; k++) {
            if (k < context) continue;
            if (!pieces.empty()) {
                // the joined translation is read under its first line: the lines after it have no reading of
                // their own. The continuation lines of a joined group are read without items; before the
                // stage read each line from the pass that keeps its translation, they were read with the
                // items of their alone pass.
                // TODO: when pieceLine is set and pieces k-1 and k belong to one cut long line, the items of
                // k are not cleared.
                if (observer.levelsOnly && k > i && observer.line) observer.line(observer.context, static_cast<int>(k - context));
                const LineParts& p = parts[k - i];
                std::string piece = pieces[k - i];
                if (!arrows[k].empty()) piece = WithArrow(piece, arrows[k]);
                out[k] = std::string(k == i ? std::string_view() : p.lead) + piece + std::string(p.trail);
                if (p.cr) out[k] += '\r';
                continue;
            }
            if (Observes(observer)) {
                // The stages of the line on its own, for the observer; the translation stays the one made
                // before the joined lines (the speech-level stage alone read them then).
                if (observer.line) observer.line(observer.context, static_cast<int>(k - context));
                use(k, k);
                TranslateRubyBody(snap, doc, AloneText(lines[k]), used[k], s, generated, observer, options,
                              narratedOf(lines[k]));
            }
            if (arrows[k].empty()) {
                out[k] = alone[k];
            } else if (ArrowOf(alone[k]) == kGoesOn) {
                out[k] = WithArrow(WithoutArrow(alone[k]), arrows[k]);
            } else if (AloneText(lines[k]) == bare[k]) {
                out[k] = WithArrow(alone[k], arrows[k]);
            } else {
                // The stages did not keep kGoesOn at the end: the line without it.
                use(k, k);
                out[k] = WithArrow(
                    TranslateRubyBody(snap, doc, bare[k], used[k], s, generated, StageObserver{}, options, narratedOf(lines[k])),
                    arrows[k]);
                if (s.sessionSenses != nullptr) s.sessionSenses->FinishLine();
            }
            if (lines[k].ends_with('\r')) out[k] += '\r';
        }
        i = j + 1;
    }
    return out;
}

std::vector<std::string> TranslateDocumentPieces(const dict::Snapshot& snap, Generated& generated,
                                                 std::span<const std::string> lines,
                                                 const StageObserver& observer, const TranslationOptions& options,
                                                 std::span<const std::string> sourceLines, std::size_t context) {
    if (!snap.Healthy()) {
        const auto [fallback, replacement] = FallbackOf(snap);
        if (!fallback) return std::vector<std::string>(lines.begin(), lines.end());
        return TranslateDocumentPieces(*fallback, *replacement, lines, observer, options, sourceLines, context);
    }
    if (std::any_of(lines.begin(), lines.end(), [](const std::string& line) {
            return line.size() > text::kMaxLineBytes;
        })) {
        // A call with a long line is not read as wrapped lines.
        std::vector<std::string> bounded;
        std::vector<std::size_t> ends;
        for (const std::string& line : lines) {
            for (std::string_view piece : text::TranslationPieces(line)) bounded.emplace_back(piece);
            ends.push_back(bounded.size());
        }
        TranslationOptions unwrapped = options;
        unwrapped.wrapped = false;
        const std::size_t boundedContext = context > 0 ? ends[context - 1] : 0;
        // Each piece of a line takes the line's decision.
        reg::SourceDecisions pieceDecisions;
        if (const reg::SourceDecisions* d = options.sourceDecisions; d != nullptr && !d->lines.empty()) {
            for (std::size_t i = context; i < lines.size() && i - context < d->lines.size(); i++) {
                for (std::size_t piece = i > 0 ? ends[i - 1] : 0; piece < ends[i]; piece++) {
                    pieceDecisions.lines.push_back(d->lines[i - context]);
                    pieceDecisions.dialogue.push_back(d->dialogue[i - context]);
                }
            }
        }
        unwrapped.sourceDecisions = &pieceDecisions;
        const auto translated =
            TranslateDocumentPieces(snap, generated, bounded, observer, unwrapped, sourceLines, boundedContext);
        if (translated.size() != bounded.size()) return std::vector<std::string>(lines.begin(), lines.end());
        std::vector<std::string> joined(lines.size());
        for (std::size_t i = 0, piece = 0; i < ends.size(); i++) {
            while (piece < ends[i]) joined[i] += translated[piece++];
        }
        return joined;
    }
    const std::unique_ptr<pipeline::DocumentContext> doc = pipeline::BuildDocument(
        snap, sourceLines, !options.reference && options.wordImprovements.extraBuiltin, options.names);
    TranslationOptions named = options;
    named.documentPacks = doc->packs;

    Scratch s;
    word::SessionSenses senses;
    if (!options.reference && (options.wordImprovements.documentSenses || options.selectShadow)) s.sessionSenses = &senses;
    std::vector<std::string> out;
    out.reserve(lines.size());
    QuoteCarry carry;
    const std::vector<bool> closed = ClosedCarries(lines, carry);
    if (options.wrapped) {
        out = TranslateWrapped(snap, *doc, lines, closed, s, generated, observer, named, context);
    } else {
        for (std::size_t i = 0; i < lines.size(); i++) {
            UseDecision(s, i >= context ? options.sourceDecisions : nullptr, i - context, i - context);
            const StageObserver& watch = i < context ? StageObserver{} : observer;
            if (watch.line) watch.line(watch.context, static_cast<int>(i - context));
            // ReadLine takes the line without its one trailing "\r"; the "\r" is written back.
            const bool cr = !lines[i].empty() && lines[i].back() == '\r';
            // A quote left open counts on a line only when the line or a later one closes it.
            const LineQuotes quotes = QuotesOf(lines[i], carry);
            const QuoteCarry used = closed[i] ? quotes.start : QuoteCarry{};
            std::string translated = TranslateRubyBody(snap, *doc, lines[i], used, s, generated, watch, named);
            carry = quotes.end;
            if (s.sessionSenses != nullptr) s.sessionSenses->FinishLine();
            if (cr) translated += '\r';
            out.push_back(std::move(translated));
        }
    }
    UseDecision(s, nullptr, 0, 0);
    if (!snap.Healthy()) {
        const auto [fallback, replacement] = FallbackOf(snap);
        if (!fallback) return std::vector<std::string>(lines.begin(), lines.end());
        return TranslateDocumentPieces(*fallback, *replacement, lines, observer, options, sourceLines, context);
    }
    return out;
}

// The columns of s, each with the column separator or escape after it ("" after the last),
// as pipeline::Segment cuts a line of the text path.
std::vector<std::pair<std::string_view, std::string_view>> Columns(std::string_view s) {
    std::vector<std::pair<std::string_view, std::string_view>> out;
    std::size_t from = 0;
    for (std::size_t i = 0; i < s.size();) {
        std::size_t end = pipeline::internal::ColumnGap(s, i, false, false);
        if (end == i) end = pipeline::internal::EscapeGap(s, i, false, false);
        if (end != i) {
            out.emplace_back(s.substr(from, i - from), s.substr(i, end - i));
            from = i = end;
            continue;
        }
        const text::Rune r = text::DecodeRune(s.substr(i));
        i += r.size == 0 ? 1 : r.size;
    }
    out.emplace_back(s.substr(from), std::string_view());
    return out;
}

// The raw path of TranslateRawLine, without the filters.
std::string RawLine(const dict::Snapshot& snap, Generated& generated, std::string_view line,
                    const StageObserver& observer, const TranslationOptions& options) {
    if (!snap.Healthy()) {
        const auto [fallback, replacement] = FallbackOf(snap);
        if (!fallback) return std::string(line);
        return RawLine(*fallback, *replacement, line, observer, options);
    }
    Scratch s;
    if (observer.line) observer.line(observer.context, 0);
    dict::LookupContext lookup;
    lookup.plain = &snap.Plain(!options.reference && options.wordImprovements.extraBuiltin);
    if (options.filters) lookup.user = options.filters->User();
    std::string result;
    for (std::string_view piece : text::TranslationPieces(line)) {
        for (const auto& [column, gap] : Columns(piece)) {
            output::Pieces chunk;
            if (!column.empty()) chunk.push_back({std::string(column), output::SpanText});
            std::vector<output::Sentence> sentences;
            TranslateChunk(snap, lookup, chunk, 0, false, false, {}, LineSpeech{}, s, generated, observer, options,
                           sentences);
            output::Pieces composed;
            for (const output::Sentence& sentence : sentences) output::Append(composed, sentence.pieces);
            result += output::String(composed);
            result += gap;
        }
    }
    if (!snap.Healthy()) {
        const auto [fallback, replacement] = FallbackOf(snap);
        if (!fallback) return std::string(line);
        return RawLine(*fallback, *replacement, line, observer, options);
    }
    return result;
}

void FilterSnapshot(const StageObserver& observer, std::string_view stage, std::string_view line) {
    if (!observer.filterLog) return;
    const std::string message = "[" + std::string(stage) + "] " + std::string(line) + "\n\n";
    observer.filterLog(observer.context, message);
}

// Runs a filter stage over line without its trailing "\r".
void Filter(const filter::Filters& f, filter::Stage stage, std::string& line, filter::Filters::Toggles& toggles,
            const StageObserver& observer) {
    const bool cr = line.ends_with('\r');
    if (cr) line.pop_back();
    f.Apply(stage, line, toggles, {observer.context, observer.filterLog});
    if (cr) line += '\r';
}

}  // namespace

namespace {

// What the speech-level stage reads of a call: the resolved chains of the lines after the context,
// taken ahead of the caller's observer.
struct LevelWatch {
    reg::Capture capture;
    StageObserver inner;
};

LevelWatch& Watched(void* context) { return *static_cast<LevelWatch*>(context); }

StageObserver WatchLevels(LevelWatch& w, const StageObserver& inner) {
    w.inner = inner;
    StageObserver o = inner;
    o.context = &w;
    o.levelsOnly = !Observes(inner) && !inner.line;
    o.line = [](void* c, int line) {
        LevelWatch& lw = Watched(c);
        lw.capture.Line(line);
        if (lw.inner.line) lw.inner.line(lw.inner.context, line);
    };
    o.resolved = [](void* c, int chunk, int sentence, const word::Chain& chain) {
        LevelWatch& lw = Watched(c);
        lw.capture.Resolved(sentence, chain);
        if (lw.inner.resolved) lw.inner.resolved(lw.inner.context, chunk, sentence, chain);
    };
    if (inner.text)
        o.text = [](void* c, std::string_view tag, std::string_view text) {
            Watched(c).inner.text(Watched(c).inner.context, tag, text);
        };
    o.pass = [](void* c) {
        LevelWatch& lw = Watched(c);
        lw.capture.Pass();
        if (lw.inner.pass) lw.inner.pass(lw.inner.context);
    };
    if (inner.pieces)
        o.pieces = [](void* c, std::string_view tag, int chunk, const output::Pieces& pieces) {
            Watched(c).inner.pieces(Watched(c).inner.context, tag, chunk, pieces);
        };
    if (inner.tokens)
        o.tokens = [](void* c, int chunk, const tokenizer::Tokens& tokens) {
            Watched(c).inner.tokens(Watched(c).inner.context, chunk, tokens);
        };
    if (inner.analysis)
        o.analysis = [](void* c, int chunk, const tokenizer::Tokens& tokens, const word::Analysis& analysis) {
            Watched(c).inner.analysis(Watched(c).inner.context, chunk, tokens, analysis);
        };
    if (inner.composed)
        o.composed = [](void* c, int chunk, int sentence, const output::Pieces& pieces) {
            Watched(c).inner.composed(Watched(c).inner.context, chunk, sentence, pieces);
        };
    if (inner.dropped)
        o.dropped = [](void* c, int chunk, int sentence, const std::vector<std::string>& runs) {
            Watched(c).inner.dropped(Watched(c).inner.context, chunk, sentence, runs);
        };
    if (inner.cleaned)
        o.cleaned = [](void* c, const output::Pieces& pieces) { Watched(c).inner.cleaned(Watched(c).inner.context, pieces); };
    if (inner.restored)
        o.restored = [](void* c, const pipeline::RestoreSteps& steps) {
            Watched(c).inner.restored(Watched(c).inner.context, steps);
        };
    if (inner.filterLog)
        o.filterLog = [](void* c, std::string_view message) { Watched(c).inner.filterLog(Watched(c).inner.context, message); };
    return o;
}

// The line of each piece after the context when a line of the call is cut into pieces
// (text::kMaxLineBytes), else empty: the observer then counts pieces.
std::vector<int> PieceLines(std::span<const std::string> lines, std::size_t context) {
    std::vector<int> out;
    if (std::none_of(lines.begin(), lines.end(), [](const std::string& l) { return l.size() > text::kMaxLineBytes; }))
        return out;
    for (std::size_t i = context; i < lines.size(); i++)
        out.insert(out.end(), text::TranslationPieces(lines[i]).size(), static_cast<int>(i - context));
    return out;
}

}  // namespace

std::vector<std::string> TranslateDocument(const dict::Snapshot& snap, Generated& generated,
                                           std::span<const std::string> lines,
                                           const StageObserver& observer, const TranslationOptions& options,
                                           std::size_t context) {
    context = std::min(context, lines.size());
    // The filter log of the lines translated: the context lines are read only.
    const auto logged = [&](std::size_t i) { return i >= context && !lines[i].empty() && lines[i] != "\r"; };
    // The speech-level stage, after the translation of the call and before the post-filter.
    const bool levelsAsked = !options.reference && options.speechLevels == SpeechLevels::Auto;
    LevelWatch levelWatch;
    bool levels = levelsAsked && !options.filters && reg::Prepare(lines.subspan(context), levelWatch.capture);
    if (levels) levelWatch.capture.pieceLine = PieceLines(lines, context);
    StageObserver watched = levels ? WatchLevels(levelWatch, observer) : observer;
    const auto translated = [&](std::span<std::string> out) {
        return out.size() >= context ? out.subspan(context) : std::span<std::string>();
    };
    if (!options.filters) {
        if (observer.filterLog) {
            for (std::size_t i = 0; i < lines.size(); ++i) {
                if (!logged(i)) continue;
                FilterSnapshot(observer, "REQUEST", lines[i]);
                FilterSnapshot(observer, "PRE", lines[i]);
            }
        }
        const reg::SourceDecisions decided = levels ? reg::DecideSource(lines.subspan(context)) : reg::SourceDecisions{};
        TranslationOptions decidedOptions = options;
        decidedOptions.sourceDecisions = &decided;
        auto out = TranslateDocumentPieces(snap, generated, lines, watched, decidedOptions, lines, context);
        if (levels)
            reg::Retrofit(lines.subspan(context), levelWatch.capture, translated(out), {}, options.levelChanges, &decided);
        if (observer.filterLog) {
            for (std::size_t i = context; i < out.size() && i < lines.size(); ++i) {
                if (!logged(i)) continue;
                FilterSnapshot(observer, "TRANS", out[i]);
                FilterSnapshot(observer, "POST", out[i]);
            }
        }
        out.erase(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(std::min(context, out.size())));
        return out;
    }
    const filter::Filters& f = *options.filters;
    std::vector<std::string> filtered(lines.begin(), lines.end());
    std::vector<filter::Filters::Toggles> toggles(filtered.size(), f.Start());
    for (std::size_t i = 0; i < filtered.size(); i++) {
        if (logged(i)) FilterSnapshot(observer, "REQUEST", lines[i]);
        Filter(f, filter::Stage::Pre, filtered[i], toggles[i], i < context ? StageObserver{} : observer);
        filter::KeepSpacesAfterNumbers(lines[i], filtered[i]);
        if (logged(i)) FilterSnapshot(observer, "PRE", filtered[i]);
    }
    // A character the pre-filter writes is its own only where the text before it did not hold it.
    std::vector<char32_t> written(f.Written().begin(), f.Written().end());
    for (const std::string& line : lines) {
        for (std::string_view rest = line; !rest.empty();) {
            const text::Rune r = text::DecodeRune(rest);
            std::erase(written, r.cp);
            rest.remove_prefix(std::max<std::size_t>(r.size, 1));
        }
    }
    TranslationOptions writtenOptions = options;
    writtenOptions.filterWritten = written;
    levels = levelsAsked && reg::Prepare(std::span<const std::string>(filtered).subspan(context), levelWatch.capture);
    const reg::SourceDecisions decided =
        levels ? reg::DecideSource(std::span<const std::string>(filtered).subspan(context)) : reg::SourceDecisions{};
    writtenOptions.sourceDecisions = &decided;
    if (levels) levelWatch.capture.pieceLine = PieceLines(filtered, context);
    watched = levels ? WatchLevels(levelWatch, observer) : observer;
    std::vector<std::string> out =
        TranslateDocumentPieces(snap, generated, filtered, watched, writtenOptions, filtered, context);
    if (levels)
        reg::Retrofit(std::span<const std::string>(filtered).subspan(context), levelWatch.capture, translated(out), {},
                      options.levelChanges, &decided);
    // An empty input line is not post-filtered either.
    for (std::size_t i = context; i < out.size() && i < lines.size(); i++) {
        if (!lines[i].empty() && lines[i] != "\r") {
            FilterSnapshot(observer, "TRANS", out[i]);
            Filter(f, filter::Stage::Post, out[i], toggles[i], observer);
            FilterSnapshot(observer, "POST", out[i]);
        }
    }
    out.erase(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(std::min(context, out.size())));
    return out;
}

std::string TranslateRawLine(const dict::Snapshot& snap, Generated& generated, std::string_view line,
                             const StageObserver& observer, const TranslationOptions& options) {
    if (line.empty()) return RawLine(snap, generated, line, observer, options);
    FilterSnapshot(observer, "REQUEST", line);
    if (!options.filters) {
        FilterSnapshot(observer, "PRE", line);
        std::string out = RawLine(snap, generated, line, observer, options);
        FilterSnapshot(observer, "TRANS", out);
        FilterSnapshot(observer, "POST", out);
        return out;
    }
    filter::Filters::Toggles toggles = options.filters->Start();
    std::string text(line);
    const filter::LogSink log{observer.context, observer.filterLog};
    options.filters->Apply(filter::Stage::Pre, text, toggles, log);
    filter::KeepSpacesAfterNumbers(line, text);
    FilterSnapshot(observer, "PRE", text);
    std::string out = RawLine(snap, generated, text, observer, options);
    FilterSnapshot(observer, "TRANS", out);
    options.filters->Apply(filter::Stage::Post, out, toggles, log);
    FilterSnapshot(observer, "POST", out);
    return out;
}

}  // namespace hdTrans::internal
