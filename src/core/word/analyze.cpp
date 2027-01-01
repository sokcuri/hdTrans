#include "core/word/analyze.h"

#include <algorithm>
#include <compare>
#include <iterator>
#include <utility>

#include "core/dict/classes.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"
#include "core/word/experiment.h"
#include "core/word/util.h"
#include "core/word/worker.h"

namespace hdTrans::word {

Analysis::Analysis() = default;
Analysis::~Analysis() = default;
Analysis& Analysis::operator=(Analysis&&) noexcept = default;

namespace {

bool Hira(char32_t r) { return r >= U'ぁ' && r <= U'ゖ'; }

// Whether s holds a character of a script.
bool Holds(std::string_view s, bool (*script)(char32_t)) {
    while (!s.empty()) {
        const text::Rune r = text::DecodeRune(s);
        if (script(r.cp)) return true;
        s.remove_prefix(std::max<std::size_t>(r.size, 1));
    }
    return false;
}

// Whether no row reads it: it has none, or only its sound.
bool SoundOnly(const Item& it) {
    const Entry* const e = it.group == nullptr || it.group->entries.empty() ? nullptr : it.group->entries.front();
    return e == nullptr || (e->field.empty() && Has(e->gattr, "Nm"));
}

// Whether it is a piece of text that no word reads: no row, or its sound alone, or a word of one hiragana that is no
// particle (し is する, a verb before に is its stem). A particle of one hiragana that starts a phrase is one too, and
// so is the auxiliary たい with no word it can follow (たい|ほ); open says that no word stands before it.
template <class Open>
bool Defective(const Item& it, Open open) {
    if (SoundOnly(it)) return true;
    const Entry* const e = it.group->entries.front();
    const std::string_view text = it.text.substr(static_cast<std::size_t>(it.start));
    const text::Rune first = text::DecodeRune(text);
    const auto particle = [](const Item* p) { return p != nullptr && !p->group->entries.empty() && p->group->entries.front()->cls == 'P'; };
    if (e->cls == 'H' && dict::StartsWithMember(HDTRANS_CLASS("aux.stem-only"), text) > 0) {
        return open() || (it.start > 0 && it.prev != nullptr && it.prev->tokenIndex == it.tokenIndex && particle(it.prev));
    }
    if (static_cast<int>(first.size) != it.length || !Hira(first.cp)) return false;
    if (e->cls == 'P') return open();
    if (e->cls == 'M') return first.cp != U'し' && !text.substr(static_cast<std::size_t>(first.size)).starts_with("に");
    return std::string_view("NGEKCIQ").find(e->cls) != std::string_view::npos;
}

// Defective for a word of the reading of w.
bool Defective(const Item& it, const Worker& w) {
    return Defective(it, [&] { return it.start == 0 && !w.JoinsBefore(it.tokenIndex); });
}

// A token of more bytes (80 kana with no mark or space) is a word said again and again, not worth a second reading.
constexpr std::size_t kMaxText = 240;

// The keys of the layer kana-fallback that hold a piece the reading out left with a defect.
std::vector<Worker::KanaLicense> FallbackKeys(const tokenizer::Tokens& tokens, const Analysis& out, const dict::UserText& rows) {
    std::vector<Worker::KanaLicense> keys;
    for (const Sentence& s : out.sentences) {
        const Item* from = s.chain.head;
        while (from != nullptr) {
            // The items of one token, and the spans of its text they leave with a defect.
            const std::string_view text = from->text;
            std::vector<std::pair<int, int>> bad;
            int at = 0;
            const Item* it = from;
            for (; it != nullptr && it->tokenIndex == from->tokenIndex && it->text.data() == text.data() && it->text.size() == text.size(); it = it->next) {
                if (it->start > at) bad.emplace_back(at, it->start);
                if (Defective(*it, *out.worker)) bad.emplace_back(it->start, it->start + it->length);
                at = std::max(at, it->start + it->length);
            }
            const Item* const past = it;
            if (at < static_cast<int>(text.size())) bad.emplace_back(at, static_cast<int>(text.size()));
            if (tokens.Canonical(static_cast<std::size_t>(from->tokenIndex)).size() > kMaxText) bad.clear();
            for (std::size_t p = 0; p < text.size() && !bad.empty();) {
                const text::Rune r = text::DecodeRune(text.substr(p));
                if (r.size == 0) break;
                const int here = static_cast<int>(p), reach = here + static_cast<int>(rows.LongestKey());
                if (Hira(r.cp) && std::any_of(bad.begin(), bad.end(), [&](const auto& b) { return here < b.second && b.first < reach; })) {
                    for (const dict::UserEntry* e : rows.Search(text.substr(p), dict::LookupMode::General)) {
                        const int start = static_cast<int>(p), end = start + static_cast<int>(e->key.size());
                        // A word that runs over an edge of the key and is as long without its ending stands (お|つかれはて
                        // is no おつかれ, but よ|ういして is ようい).
                        bool cut = false;
                        for (const Item* w = from; w != past && !cut; w = w->next) {
                            const int last = w->start + w->length;
                            cut = ((w->start < start && start < last) || (w->start < end && end < last)) && w->group->length >= end - start &&
                                  std::none_of(bad.begin(), bad.end(), [&](const auto& b) { return b.first == w->start; });
                        }
                        if (std::any_of(bad.begin(), bad.end(), [&](const auto& b) { return b.first < end && start < b.second; }) && !cut) {
                            keys.push_back({from->tokenIndex, std::string(text.substr(p)), e});
                        }
                    }
                }
                p += static_cast<std::size_t>(r.size);
            }
            from = it;
        }
    }
    return keys;
}

// A piece of a token as the reading left it: a word, or text that no word covers (item null), which is defective.
struct Piece {
    const Item* item;
    int start;
    int end;
    bool defective;
    bool unread;  // no row reads it and it holds a hiragana
};

// A stretch of a token between two firm cuts (cuts between two pieces with no defect; the ends of the token are firm) that
// holds a defective piece.
struct Segment {
    std::size_t from;  // its pieces [from, to)
    std::size_t to;
    bool armed;  // one of them is unread
    std::vector<std::pair<std::size_t, std::size_t>> runs;  // the defective pieces in a row that hold an unread one
};

// The pieces of the token that from is the first word of, in order, and its text. Returns the word after the token.
const Item* TokenPieces(const Item* from, const Worker& w, std::string_view& text, std::vector<Piece>& pieces) {
    pieces.clear();
    text = from->text;
    const auto add = [&](const Item* it, int start, int end, bool defective) {
        const bool unread = (it == nullptr || SoundOnly(*it)) && Holds(text.substr(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start)), Hira);
        pieces.push_back({it, start, end, defective, unread});
    };
    int at = 0;
    const Item* it = from;
    for (; it != nullptr && it->tokenIndex == from->tokenIndex && it->text.data() == text.data(); it = it->next) {
        // A copy of a word said again is read as if the text ended after it (Worker::CopyEnd).
        if (it->text.size() > text.size()) text = it->text;
        if (it->start > at) add(nullptr, at, it->start, true);
        add(it, it->start, it->start + it->length, Defective(*it, w));
        at = std::max(at, it->start + it->length);
    }
    if (at < static_cast<int>(text.size())) add(nullptr, at, static_cast<int>(text.size()), true);
    return it;
}

// Whether piece k is the ん that explains, before a copula that is read (んです): no part of the word before it.
bool Explains(const std::vector<Piece>& pieces, std::size_t k, std::string_view text) {
    const std::string_view rest = text.substr(static_cast<std::size_t>(pieces[k].start));
    return k + 1 < pieces.size() && !pieces[k + 1].defective &&
           pieces[k].end - pieces[k].start == static_cast<int>(text::DecodeRune(rest).size) &&
           dict::StartsWithMember(HDTRANS_CLASS("verb.lookalike-tail"), rest) > 0;
}

// The dirty segments of a token.
std::vector<Segment> Segments(const std::vector<Piece>& pieces, std::string_view text) {
    std::vector<Segment> out;
    for (std::size_t a = 0, b = 0; a < pieces.size(); a = b) {
        for (b = a + 1; b < pieces.size() && (pieces[b - 1].defective || pieces[b].defective);) b++;
        if (b == a + 1 && !pieces[a].defective) continue;
        Segment& s = out.emplace_back(Segment{a, b, false, {}});
        for (std::size_t k = a, end; k < b; k = std::max(end, k + 1)) {
            bool unread = false;
            for (end = k; end < b && pieces[end].defective && !Explains(pieces, end, text); end++) unread = unread || pieces[end].unread;
            if (unread) s.runs.emplace_back(k, end);
            s.armed = s.armed || unread || pieces[k].unread;
        }
    }
    return out;
}

// A note for each dirty segment of a Japanese token of the reading out (spec LEX-8921).
std::vector<std::string> DefectNotes(const tokenizer::Tokens& tokens, const Analysis& out) {
    std::vector<std::string> notes;
    std::vector<Piece> pieces;
    for (const Sentence& sentence : out.sentences) {
        for (const Item* from = sentence.chain.head; from != nullptr;) {
            const int token = from->tokenIndex;
            std::string_view text;
            from = TokenPieces(from, *out.worker, text, pieces);
            if (tokens.TypeAfter(static_cast<std::size_t>(token)) != tokenizer::kTypeJapanese) continue;
            for (const Segment& s : Segments(pieces, text)) {
                std::string note = std::to_string(token) + ':' + std::to_string(pieces[s.from].start) + (s.armed ? "\tarmed\t" : "\tweak\t");
                auto run = s.runs.begin();
                for (std::size_t k = s.from; k < s.to; k++) {
                    const Piece& p = pieces[k];
                    const bool inRun = run != s.runs.end() && k >= run->first;
                    if (k > s.from) note += " | ";
                    if (inRun && k == run->first) note += '[';
                    note += text.substr(static_cast<std::size_t>(p.start), static_cast<std::size_t>(p.end - p.start));
                    if (p.item == nullptr) {
                        note += "/gap";
                    } else if (SoundOnly(*p.item)) {
                        note += "/snd";
                    } else {
                        const Entry& e = *p.item->group->entries.front();
                        note += '/';
                        note += e.cls ? e.cls : '?';
                        note += e.code;
                    }
                    if (p.defective && !inRun) note += '*';
                    if (inRun && k + 1 == run->second) {
                        note += ']';
                        ++run;
                    }
                }
                notes.push_back(std::move(note));
            }
        }
    }
    return notes;
}

// The words that take in the unread kana of the reading out, one at most in an armed segment (spec LEX-8923): a verb or
// adjective that starts with the word before a run, has its stem in kanji in that word, and whose ending covers the run.
std::vector<Worker::Join> Joins(const tokenizer::Tokens& tokens, const Analysis& out) {
    std::vector<Worker::Join> joins;
    std::vector<Piece> pieces;
    for (const Sentence& sentence : out.sentences) {
        for (const Item* from = sentence.chain.head; from != nullptr;) {
            const int token = from->tokenIndex;
            std::string_view text;
            from = TokenPieces(from, *out.worker, text, pieces);
            if (tokens.TypeAfter(static_cast<std::size_t>(token)) != tokenizer::kTypeJapanese || text.size() > kMaxText) continue;
            for (const Segment& s : Segments(pieces, text)) {
                std::vector<Worker::Join> found;
                for (const auto& [first, past] : s.runs) {
                    if (first == s.from) continue;
                    const Piece& anchor = pieces[first - 1];
                    // The end of the run and the cuts after it in the segment, but none at or inside another run: the word
                    // before a run decides whether it is written as heard.
                    std::vector<int> ends;
                    for (std::size_t k = past; k <= s.to; k++) {
                        if (Skipped("JoinEnd") || std::ranges::none_of(s.runs, [&](const auto& run) { return run.first <= k && k < run.second; })) {
                            ends.push_back(pieces[k - 1].end);
                        }
                    }
                    const auto fits = [&](const Record& r) {
                        return (Skipped("JoinStem") || static_cast<int>(r.source.size()) <= anchor.end - anchor.start) &&
                               (Skipped("JoinKanji") || Holds(r.source, text::IsKanji));
                    };
                    Worker::Join join;
                    if (out.worker->FindJoin(text, anchor.start, token, ends, fits, join)) found.push_back(std::move(join));
                }
                if (found.size() == 1 || (!found.empty() && Skipped("JoinOnly"))) joins.push_back(std::move(found.front()));
            }
        }
    }
    return joins;
}

// The joins that hold in the reading again: one fails where a word at its place or after it, before the next join, is not that of
// the reading out with each join in place of the words it covers.
std::vector<Worker::Join> Holding(const Analysis& out, const Analysis& again, const std::vector<Worker::Join>& joins) {
    struct Word {
        int token, start, end, key;  // key: the length of the key of a join, which stands for its row
        std::string_view surface, code, text;
        bool sound;
        auto operator<=>(const Word&) const = default;
    };
    // The number of joins up to a place; they are in the order of the line.
    const auto upTo = [&](int token, int start) {
        const auto place = [](const Worker::Join& j) { return std::pair(j.token, j.start); };
        return static_cast<std::size_t>(std::ranges::upper_bound(joins, std::pair(token, start), {}, place) - joins.begin());
    };
    const auto words = [&](const Analysis& a) {
        const bool first = &a == &out;
        std::vector<Word> all;
        for (const Sentence& s : a.sentences) {
            for (const Item* it = s.chain.head; it != nullptr; it = it->next) {
                const int end = it->start + it->length;
                const std::size_t k = upTo(it->tokenIndex, it->start);
                const Worker::Join* const join = k > 0 && joins[k - 1].token == it->tokenIndex && it->start < joins[k - 1].end ? &joins[k - 1] : nullptr;
                if (join != nullptr && it->start == join->start) {
                    all.push_back({it->tokenIndex, it->start, first ? join->end : end, first ? join->key : it->group->length, "", "", "", false});
                } else if (join == nullptr || !first) {
                    all.push_back({it->tokenIndex, it->start, end, 0, it->group->surface, it->Code(0), it->EntryText(0), SoundOnly(*it)});
                }
            }
        }
        std::ranges::sort(all);
        return all;
    };
    std::vector<Word> other;
    std::ranges::set_symmetric_difference(words(out), words(again), std::back_inserter(other));
    std::vector<bool> fails(joins.size());
    for (const Word& word : other) fails[std::max<std::size_t>(upTo(word.token, word.start), 1) - 1] = true;
    std::vector<Worker::Join> holding;
    for (std::size_t k = 0; k < joins.size(); k++) {
        if (!fails[k]) holding.push_back(joins[k]);
    }
    return holding;
}

void Read(const tokenizer::Tokens& tokens, const dict::Snapshot& snapshot, const dict::LookupContext& lookup, const Settings& settings,
          Arena& arena, Analysis& out, LookupObserver observer, std::vector<Worker::KanaLicense> licenses, std::vector<Worker::Join> joins) {
    arena.Reset();
    out.sentences.clear();
    out.fault = false;
    out.splits.clear();
    out.worker = std::make_unique<Worker>(tokens, snapshot, lookup, settings, arena, observer);
    Worker& w = *out.worker;
    w.kanaLicenses = std::move(licenses);
    w.wordJoins = std::move(joins);
    const auto& markers = tokens.markers;
    int first = 0;
    for (int i = 0; i < w.TokenCount(); i++) {
        int last = i;
        const bool end = w.Dispatch(i, last);
        if (w.fault) {
            out.fault = true;
            break;
        }
        if (end) {
            Sentence& s = out.sentences.emplace_back();
            s.first = first;
            s.last = last;
            s.chain = w.chain;
            auto byToken = [](const tokenizer::ControlMarker& m, int t) { return m.tokenIndex < t; };
            s.markerBegin = static_cast<int>(std::lower_bound(markers.begin(), markers.end(), first, byToken) - markers.begin());
            s.markerEnd = static_cast<int>(std::lower_bound(markers.begin(), markers.end(), last + 1, byToken) - markers.begin());
            s.current = w.current;
            s.transformSurface = w.transformSurface;
            w.chain = {};
            first = last + 1;
        }
        i = last;
    }
    out.spaced = w.spaced;
    out.splits = std::move(w.splitNotes);
}

}  // namespace

void Analyze(const tokenizer::Tokens& tokens, const dict::Snapshot& snapshot, const dict::LookupContext& lookup,
             const Settings& settings, Arena& arena, Analysis& out, LookupObserver observer) {
    Read(tokens, snapshot, lookup, settings, arena, out, observer, {}, {});
    std::vector<Worker::KanaLicense> keys;
    if (settings.text && !out.fault && snapshot.KanaFallback() != nullptr) {
        // LEX-8371: a key of the layer kana-fallback is a word only where the reading without it has a defect inside the key.
        keys = FallbackKeys(tokens, out, *snapshot.KanaFallback());
        if (!keys.empty()) Read(tokens, snapshot, lookup, settings, arena, out, observer, keys, {});
    }
    // LEX-8923: the line once more with the words that take in its unread kana, and once more without those that
    // change another word; else the reading out stands.
    std::vector<Worker::Join> joins;
    if (settings.text && !out.fault) joins = Joins(tokens, out);
    for (int readings = keys.empty() ? 1 : 2; readings < 3 && !joins.empty(); readings++) {
        Arena kept;  // the words of out
        std::swap(arena, kept);
        Analysis again;
        Read(tokens, snapshot, lookup, settings, arena, again, observer, keys, joins);
        std::vector<Worker::Join> holding;
        if (!again.fault) holding = Skipped("JoinCheck") ? joins : Holding(out, again, joins);
        if (holding.size() == joins.size()) {
            out = std::move(again);
            break;
        }
        std::swap(arena, kept);
        joins = std::move(holding);
    }
    if (settings.splitWhy) out.defects = DefectNotes(tokens, out);
}

bool LineHolds(std::string_view line, std::span<const std::string_view> cues, std::span<const std::string_view> skip) {
    std::string text(line);
    for (const std::string_view m : skip) {
        for (std::size_t at = hdTrans::text::Find(text, m); at != std::string::npos; at = hdTrans::text::Find(text, m, at + 1)) text.replace(at, m.size(), m.size(), '|');
    }
    return std::ranges::any_of(cues, [&](std::string_view m) { return hdTrans::text::Contains(text, m); });
}

bool LineCue::Held() const {
    if (!held_) held_ = LineHolds(line_, cues_, {});
    return *held_;
}

bool PoiTicLine(std::string_view line) {
    const auto closes = [](std::string_view s) {
        while (s.starts_with("ー") || s.starts_with("～") || s.starts_with("〜")) s.remove_prefix(std::string_view("ー").size());
        return s.empty() || RuneIn(text::DecodeRune(s).cp, "。！？!?…‥」』）　 ♪");
    };
    int finals = 0;
    for (std::size_t at = line.find("ぽ"); at != std::string::npos; at = line.find("ぽ", at + 1)) {
        std::string_view rest = line.substr(at + std::string_view("ぽ").size());
        while (rest.starts_with("ー") || rest.starts_with("～") || rest.starts_with("〜")) rest.remove_prefix(std::string_view("ー").size());
        if (!rest.starts_with("い")) continue;
        rest.remove_prefix(std::string_view("い").size());
        if (rest.starts_with("ぽい")) rest.remove_prefix(std::string_view("ぽい").size());
        if (!closes(rest)) continue;
        std::string_view before = line.substr(0, at);
        if (before.ends_with("っ")) before.remove_suffix(std::string_view("っ").size());
        if (before.empty() || RuneIn(DecodeLastRune(before).cp, "。！？!?…‥「『（、　 ♪～ー")) return true;
        finals++;
    }
    return finals >= 2;
}

bool KanaTextLine(std::string_view line) {
    const auto kana = [](char32_t r) { return (r >= U'ぁ' && r <= U'ゖ') || (r >= U'ァ' && r <= U'ヶ') || r == U'ー'; };
    const auto kanji = [](std::string_view t) {
        while (!t.empty()) {
            const text::Rune r = text::DecodeRune(t);
            if (r.size == 0) return false;
            if (text::IsKanji(r.cp) || r.cp == U'々') return true;
            t.remove_prefix(r.size);
        }
        return false;
    };
    // One space between two kana.
    const auto spaced = [&](std::string_view t) {
        for (const std::string_view space : {" ", "　"}) {
            for (std::size_t at = t.find(space); at != std::string_view::npos; at = t.find(space, at + space.size())) {
                if (at > 0 && kana(DecodeLastRune(t.substr(0, at)).cp) && kana(text::DecodeRune(t.substr(at + space.size())).cp)) return true;
            }
        }
        return false;
    };
    if (!spaced(line)) return false;
    // A speaker label in kanji ((店員), 母≫) and a note in brackets ((笑)) are no part of the text.
    std::string bare;
    if (kanji(line)) {
        for (const std::string_view close : {"≫", "》"}) {
            const std::size_t at = line.find(close);
            if (at != std::string_view::npos && line.substr(0, at).find_first_of(" ") == std::string_view::npos && !text::Contains(line.substr(0, at), "　")) line.remove_prefix(at + close.size());
        }
        bare = line;
        for (const auto& [open, close] : {std::pair<std::string_view, std::string_view>{"(", ")"}, {"（", "）"}, {"【", "】"}}) {
            for (std::size_t at = bare.find(open); at != std::string::npos; at = bare.find(open, at)) {
                const std::size_t end = bare.find(close, at);
                if (end == std::string::npos) break;
                if (kanji(std::string_view(bare).substr(at, end - at))) {
                    bare.replace(at, end + close.size() - at, "|");
                } else {
                    at = end;
                }
            }
        }
        line = bare;
    }
    if (kanji(line)) return false;
    return spaced(line);
}

}  // namespace hdTrans::word
