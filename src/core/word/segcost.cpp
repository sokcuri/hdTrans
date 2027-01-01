// The segmentation lattice (LEX-6720..6722, spec/words.md).
//
// A token read again as one best path over a lattice: an edge for every dictionary candidate
// Worker::WordInfo returns at every character, conjugated verbs and adjectives spanning their ending
// (InsertLateCandidate on the record alone), a run of Latin letters as one word, and fallback edges
// for unknown text. Every edge costs a sum of named, hand-set terms from the dictionary file of the
// layer seg-costs (dict/seg_costs.h); the cheapest path wins, and a tie keeps the order of the search.
// The lattice reads, and decides only one thing (LatticeKatakana): at the start of a katakana run
// where every reading by words has a stray piece, the run read whole by its sound goes first when
// the lattice reads it so more cheaply.
//
// Also:
// - SegReport with --why: per token the path the search took with the cost terms of each edge, and
//   the best path with another split.
// - ReadLeftOvers: the words around a kana that the search left over, read again.
//
// The work is linear in the length of the token: the edges at a character are the lookup's, the
// sound edge of a katakana run reads its end and length from a memo of the run, and labels are
// formatted only for the paths printed.

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/dict/char_readings.h"
#include "core/dict/classes.h"
#include "core/output/pieces.h"
#include "core/text/unicode.h"
#include "core/word/conjugation.h"
#include "core/word/strings.h"
#include "core/word/util.h"
#include "core/word/worker.h"

namespace hdTrans::word {

using dict::SegCost;
using dict::SegCosts;

struct SegEdge {
    SegEdge(int to, int price) : end(to), cost(price) {}
    int end;
    int cost;
    int key = 0;                        // the length of the dictionary key (a verb's stem), 0 for none
    std::string_view part;              // the part code of a dictionary edge
    const dict::UserEntry* user = nullptr;
    bool word = false;                  // a dictionary word (not unknown text read by sound)
    bool particle = false;              // a particle spelled in kana
    bool joined = false;                // a katakana word with the single kana that ends the run (ジャーニー|ズ)
    bool stem = false;                  // a verb or adjective stem with no ending matched
    bool conj = false;                  // a verb or adjective with its ending matched
    bool aux = false;                   // a verb that can follow a verb in て (aux.te-start)
    bool prefix = false;                // the honorific お, ご or 御 (ReadLeftOvers)
    int from = 0;                       // the start of the span
    int seam = 0;                       // what AddSeams added to cost
    // For --why only: the code, layer and gloss of the edge, and its cost terms, formatted by
    // EdgeLabel; label is set where it is formatted already.
    std::string code, gloss, terms, label;
    char layer = 0;
};

// One word of the search's reading of a token (ReadLeftOvers).
struct SegPiece {
    const Entry* entry = nullptr;  // its first entry; null for text no row reads
    int start = 0, end = 0;
    int key = 0;             // the length of its row's key
    char tag = 0, kind = 0;  // the first two characters of its part code
    bool left = false;       // left over by the words around it (LeftOver)
    bool planned = false;    // read as the lattice has it (ReadLeftOvers)
};

// The katakana run SegEdgesAt read last: text, the byte offsets [start, end) from where it was
// read to its end, and per byte offset from start the kana from there to end.
struct SegRunMemo {
    std::string_view text;
    int start = 0, end = 0;
    std::vector<int> chars;
};

// The lattice of a whole token and the search's path through it (SegTokenLattice).
struct SegTokenPaths {
    std::vector<std::vector<SegEdge>> edges;
    std::vector<int> bounds;                 // the search's path: 0 first, the size last
    std::vector<int> costs;
    std::vector<std::string> labels;
    std::vector<std::pair<int, int>> refs;   // where each item of the search sits in edges ({-1, -1} for a gap)
};

namespace {

constexpr int kInf = std::numeric_limits<int>::max() / 4;

int CharLen(std::string_view s, int p) {
    const int n = static_cast<int>(FirstChar(s.substr(static_cast<std::size_t>(p))).size());
    return n > 0 ? n : 1;
}

int Chars(std::string_view s) {
    int n = 0;
    for (int p = 0; p < static_cast<int>(s.size()); p += CharLen(s, p)) n++;
    return n;
}

char32_t RuneAt(std::string_view s, int p) {
    return p >= 0 && p < static_cast<int>(s.size()) ? text::DecodeRune(s.substr(static_cast<std::size_t>(p))).cp : 0;
}

// The start of the rune that ends at p.
int RuneBefore(std::string_view s, int p) {
    int q = p - 1;
    while (q > 0 && (static_cast<unsigned char>(s[static_cast<std::size_t>(q)]) & 0xC0) == 0x80) q--;
    return q;
}

bool KataRune(char32_t r) { return (r >= U'ァ' && r <= U'ヶ') || r == U'ー'; }

bool LatinRune(char32_t r) {
    return (r >= U'A' && r <= U'Z') || (r >= U'a' && r <= U'z') || (r >= U'Ａ' && r <= U'Ｚ') || (r >= U'ａ' && r <= U'ｚ');
}

bool AllOf(std::string_view span, bool (*pred)(char32_t)) {
    for (int p = 0; p < static_cast<int>(span.size()); p += CharLen(span, p)) {
        if (!pred(RuneAt(span, p))) return false;
    }
    return !span.empty();
}

bool AllHiragana(std::string_view span) {
    for (int p = 0; p < static_cast<int>(span.size()); p += CharLen(span, p)) {
        if (NameClassOf(span.substr(static_cast<std::size_t>(p))) != kClassHiragana) return false;
    }
    return !span.empty();
}

// Whether the katakana at p is a ー that starts or ends its run: a mark, not a kana of a word.
bool EdgeMark(std::string_view s, int p) {
    if (RuneAt(s, p) != U'ー') return false;
    const int next = p + CharLen(s, p);
    return p == 0 || !KataRune(RuneAt(s, RuneBefore(s, p))) || !KataRune(RuneAt(s, next));
}

// Whether the word at [p, end) of s has katakana of its run right before or after it (a ー that
// starts or ends the run does not count).
bool InKataRun(std::string_view s, int p, int end) {
    if (end < static_cast<int>(s.size()) && KataRune(RuneAt(s, end)) && !EdgeMark(s, end)) return true;
    if (p > 0) {
        const int q = RuneBefore(s, p);
        if (KataRune(RuneAt(s, q)) && !EdgeMark(s, q)) return true;
    }
    return false;
}

class Cost {
public:
    Cost(const SegCosts& table, std::string* terms) : table_(table), terms_(terms) {}
    // Saturates at kInf (a run long enough to reach it is no path), so no length overflows.
    void Add(SegCost c, int times = 1) {
        const int v = static_cast<int>(std::min<long long>(static_cast<long long>(table_[c]) * times, kInf));
        total_ = std::min(total_ + v, kInf);
        if (terms_ == nullptr) return;
        if (!terms_->empty()) *terms_ += ' ';
        *terms_ += dict::kSegCostNames[static_cast<std::size_t>(c)];
        if (times != 1) *terms_ += "x" + std::to_string(times);
        *terms_ += ' ';
        *terms_ += std::to_string(v);
    }
    int Total() const { return total_; }

private:
    const SegCosts& table_;
    std::string* terms_;
    int total_ = 0;
};

// The cost of the word at [p, end) of s; tag is the major part tag.
int WordCost(const SegCosts& t, std::string_view s, int p, int end, char tag, bool nameRow, bool kanaRow, bool proper,
             std::string* terms) {
    Cost c(t, terms);
    const std::string_view span = s.substr(static_cast<std::size_t>(p), static_cast<std::size_t>(end - p));
    if (AllOf(span, [](char32_t r) { return r == U'ー'; }) && EdgeMark(s, p)) {
        c.Add(dict::kSegLongMark);
        return c.Total();
    }
    const bool kata = AllOf(span, KataRune);
    const int n = Chars(span);
    if (kata && n >= 3) c.Add(dict::kSegKataLoan);
    else c.Add(dict::kSegWord);
    // A stray piece of a longer run: one kana, or a proper noun of two (LEX-95, LEX-7100).
    if (kata && (n == 1 || (n == 2 && proper)) && InKataRun(s, p, end)) c.Add(dict::kSegShortKataPiece);
    if (proper && !nameRow && !kata) c.Add(dict::kSegProper);
    if (tag == 'P' && AllHiragana(span)) c.Add(dict::kSegParticle);
    if (n == 1) {
        const int cls = NameClassOf(span);
        if (cls == kClassKanji) c.Add(dict::kSegLoneKanji);
        static constexpr std::string_view kContent = "NGEKCI";
        if (cls == kClassHiragana && kContent.find(tag) != std::string_view::npos) c.Add(dict::kSegLoneKana);
    }
    if (nameRow) c.Add(dict::kSegNameRow);
    if (kanaRow) c.Add(dict::kSegKanaRow);
    return c.Total();
}

int SoundRunCost(const SegCosts& t, int chars, std::string* terms) {
    Cost c(t, terms);
    c.Add(dict::kSegSoundRun);
    c.Add(dict::kSegSoundChar, chars);
    return c.Total();
}

int UnknownCost(const SegCosts& t, std::string_view ch, std::string* terms) {
    Cost c(t, terms);
    c.Add(KataRune(RuneAt(ch, 0)) ? dict::kSegKataSound : dict::kSegUnknownChar);
    return c.Total();
}

// The cost of text no dictionary word read (an unknown item of the search).
int UnreadCost(const SegCosts& t, std::string_view span, std::string* terms) {
    if (AllOf(span, LatinRune)) {
        Cost c(t, terms);
        c.Add(dict::kSegLatinRun);
        return c.Total();
    }
    if (Chars(span) == 1) return UnknownCost(t, span, terms);
    if (AllOf(span, KataRune)) return SoundRunCost(t, Chars(span), terms);
    Cost c(t, terms);
    c.Add(dict::kSegUnknownChar, Chars(span));
    return c.Total();
}

std::string Label(std::string_view span, std::string_view code, char layer, std::string_view gloss, std::string_view terms) {
    std::string s(span);
    s += '/';
    s += code;
    if (layer != 0) s += layer;
    s += '=';
    // The gloss up to 24 bytes, cut at a character.
    std::size_t cut = 0;
    while (cut < gloss.size()) {
        const std::size_t n = std::max<std::size_t>(1, FirstChar(gloss.substr(cut)).size());
        if (cut + n > 24) break;
        cut += n;
    }
    s += gloss.substr(0, cut);
    s += " (";
    s += terms;
    s += ')';
    for (char& ch : s) {
        if (ch == '\t' || ch == '\n') ch = ' ';
    }
    return s;
}

std::string EdgeLabel(std::string_view s, const SegEdge& e) {
    if (!e.label.empty()) return e.label;
    return Label(s.substr(static_cast<std::size_t>(e.from), static_cast<std::size_t>(e.end - e.from)), e.code, e.layer, e.gloss, e.terms);
}

// Adds a cost term to the label of e.
void AddTerm(SegEdge& e, std::string_view term) {
    if (!e.label.empty()) {
        e.label.insert(e.label.size() - 1, std::string(" ") + std::string(term));
    } else {
        if (!e.terms.empty()) e.terms += ' ';
        e.terms += term;
    }
}

// The fields of the label of e.
void SetLabel(SegEdge& e, int from, std::string_view code, char layer, std::string_view gloss, std::string terms) {
    e.from = from;
    e.code = code;
    e.layer = layer;
    e.gloss = gloss.substr(0, std::min<std::size_t>(gloss.size(), 32));
    e.terms = std::move(terms);
}

// A word whose span the lattice also reads as word + kana particle (+ word), or particle + word,
// costs no less than the cheapest reading of its span by those pieces: a row does not save the cost
// of the particle it holds, so on its own it ties with its pieces and the search's order stands.
void AddSeams(std::string_view s, std::vector<std::vector<SegEdge>>& edges, int base, int from, int to, bool detail) {
    auto at = [&](int p) -> std::vector<SegEdge>& { return edges[static_cast<std::size_t>(p - base)]; };
    auto wordTo = [&](int a, int b) {
        if (a == b) return false;
        for (const SegEdge& x : at(a)) {
            if (x.word && !x.particle && x.end == b) return true;
        }
        return false;
    };
    std::vector<std::pair<SegEdge*, int>> seams;  // the edge and the cost of its pieces
    for (int p = from; p < to; p++) {
        for (SegEdge& x : at(p)) {
            if (!x.word || Chars(s.substr(static_cast<std::size_t>(p), static_cast<std::size_t>(x.end - p))) < 2) continue;
            bool seam = false;
            for (int m = p; m < x.end && !seam && m < to; m++) {
                const bool before = m > p && wordTo(p, m);
                if (m > p && !before) continue;
                for (const SegEdge& y : at(m)) {
                    if (!y.particle || y.end > x.end || (m == p && y.end == x.end) || &y == &x) continue;
                    if (y.end != x.end && !wordTo(y.end, x.end)) continue;
                    if (before || y.end != x.end) {
                        seam = true;
                        break;
                    }
                }
            }
            if (!seam) continue;
            // The cheapest reading of [p, x.end) by edges inside it that are shorter than the span.
            std::vector<int> best(static_cast<std::size_t>(x.end - p) + 1, kInf);
            best[0] = 0;
            for (int q = p; q < x.end; q++) {
                if (best[static_cast<std::size_t>(q - p)] >= kInf) continue;
                for (const SegEdge& y : at(q)) {
                    if (y.end > x.end || (q == p && y.end == x.end)) continue;
                    int& slot = best[static_cast<std::size_t>(y.end - p)];
                    slot = std::min(slot, best[static_cast<std::size_t>(q - p)] + y.cost);
                }
            }
            seams.emplace_back(&x, best.back());
        }
    }
    for (auto& [x, pieces] : seams) {
        if (pieces >= kInf || pieces <= x->cost) continue;
        if (detail) AddTerm(*x, "particle-seam " + std::to_string(pieces - x->cost));
        x->seam = pieces - x->cost;
        x->cost = pieces;
    }
}

}  // namespace

Worker::ProbeMark Worker::MarkProbe() const {
    return {arena.items.Used(),   arena.groups.Used(),  arena.entries.Used(), arena.details.Used(),
            arena.records.Used(), arena.texts.size(), endings_.records};
}

// InsertLateCandidate links nothing it makes into the chain or into the records it is given, so a probe's items and
// records go back. What can outlive the probe stays: the records of a new ending table (endings_) and the name-layer
// rows of its lookups (arena.names). A text the probe kept goes back too; the search's last general lookup is dropped
// where it points into one, since a new text may take that address (the search then looks it up again).
void Worker::RewindProbeItems(const ProbeMark& m) {
    arena.items.Rewind(m.items);
    arena.groups.Rewind(m.groups);
    arena.entries.Rewind(m.entries);
    arena.details.Rewind(m.details);
}

void Worker::RewindProbe(const ProbeMark& m, bool texts) {
    RewindProbeItems(m);
    if (endings_.records != m.endings) return;
    arena.records.Rewind(m.records);
    if (texts && arena.texts.size() > m.texts) {
        for (std::size_t i = m.texts; i < arena.texts.size(); i++) {
            const std::string& kept = *arena.texts[i];
            if (!std::less<const char*>{}(lastGeneral_.data, kept.data()) && !std::less<const char*>{}(kept.data() + kept.size(), lastGeneral_.data)) {
                lastGeneral_.data = nullptr;
            }
        }
        arena.texts.resize(m.texts);
    }
}

// The ends at p of s of the verb or adjective that record reads there as longest, with each of its shorter endings.
void Worker::ShorterEnds(std::string_view s, int p, int token, Record* record, const Item& longest, std::vector<int>& out) {
    const std::string_view longer = longerEnding;
    const int cls = longest.detail->cls;
    int last = longest.length;
    for (const Item* v = &longest; (cls == kDetailVerb || cls == kDetailKeiyo) && v->detail->group != nullptr && v->detail->group->length > 0;) {
        longerEnding = v->detail->group->surface;
        v = InsertLateCandidate(s, p, token, record);
        if (v == nullptr || v->start != p || v->length <= 0 || v->length >= last || v->detail->cls != cls) break;
        last = v->length;
        // Without an ending row a verb ends in its dictionary form (branch 0), past (6) or て form (7), an adjective in い.
        const int branch = v->detail->kind;
        const bool ending = v->detail->group != nullptr && v->detail->group->length > 0;
        const std::string_view word = s.substr(static_cast<std::size_t>(p), static_cast<std::size_t>(last));
        const bool bare = cls == kDetailVerb ? branch == 0 || branch == 6 || branch == 7 : word.ends_with(kJaI);
        if (ending || bare) out.push_back(p + last);
    }
    longerEnding = longer;
}

// Whether a word at p of s holds the piece [start, end) of it and more; a verb or adjective with its longest ending.
bool Worker::WordHolds(std::string_view s, int p, int token, int start, int end) {
    const std::string_view rest = s.substr(static_cast<std::size_t>(p));
    const dict::Candidates found = WordInfo(rest, kModeGeneral);
    auto row = [&](const dict::Candidate& c) {
        return !c.source.empty() && c.codes != nullptr && rest.starts_with(c.source) && c.codes->partText.size() == 4 && c.codes->partText[1] != '5';
    };
    auto conjugates = [](std::string_view part) { return part[1] == '4' || part[1] == '7'; };
    auto holds = [&](int length) { return p + length >= end && length > end - start; };
    for (const dict::Candidate& c : found.list) {
        if (row(c) && !conjugates(c.codes->partText) && holds(static_cast<int>(c.source.size()))) return true;
    }
    prefixProbe_ = {s.data(), s.size(), p, token, false};
    bool longer = false;
    std::vector<const dict::Candidate*> seen;
    for (const dict::Candidate& c : found.list) {
        if (!row(c) || !conjugates(c.codes->partText)) continue;
        // One probe for the rows of one stem, class and conjugation.
        auto like = [&](const dict::Candidate* x) {
            const std::string_view a = x->codes->partText, b = c.codes->partText;
            return x->source.size() == c.source.size() && a[1] == b[1] && a[3] == b[3];
        };
        if (std::any_of(seen.begin(), seen.end(), like)) continue;
        seen.push_back(&c);
        const ProbeMark mark = MarkProbe();
        const Item* const v = InsertLateCandidate(s, p, token, RowRecord(c));
        longer = v != nullptr && v->start == p && holds(v->length);
        RewindProbe(mark);
        if (longer) break;
    }
    prefixProbe_ = {};
    return longer;
}

// The record of one row, as the search's lookup makes it.
Record* Worker::RowRecord(const dict::Candidate& c) {
    Record* r = NewRecord();
    r->source = c.source;
    r->target.assign(c.target);
    r->partCode = c.codes->partText;
    r->semantic = c.codes->sem.Text();
    r->attr.assign(c.codes->gram.Text());
    r->dictCode = c.codes->dict.Text();
    r->ruleNo = c.rule;
    r->id = c.id;
    r->user = c.user;
    return r;
}

// The edges at p of s: every dictionary candidate there, one unknown character, a run of Latin
// letters from its start, and a katakana run from its start read whole by its sound. A verb has one edge, with
// its longest ending; with endings, one more for each shorter ending it can take there.
void Worker::SegEdgesAt(std::string_view s, int p, int token, bool detail, std::vector<SegEdge>& out, bool endings) {
    const SegCosts& t = snapshot.SegCostTable();
    const int size = static_cast<int>(s.size());
    const std::string_view rest = s.substr(static_cast<std::size_t>(p));
    std::string terms;
    std::string* const tp = detail ? &terms : nullptr;
    dict::Candidates found = WordInfo(rest, kModeGeneral);
    if (settings.kanaText) {
        // The rows of the layer kana-text are edges of the lattice alone: the search meets one only as the word
        // LatticeKanaText puts first.
        for (const dict::UserEntry* e : KanaTextAt(rest)) {
            dict::Candidate c;
            c.source = e->key;
            c.target = e->target;
            c.codes = e->codes;
            c.user = e;
            found.list.push_back(c);
        }
    }
    if (endings) ApplyConstraints(found, rest);
    // The name-layer rows of found.list point into found.names; the edges and records keep those
    // pointers, so the names live in the arena as DoLookup keeps them.
    if (!found.names.empty()) {
        if (arena.namesUsed == arena.names.size()) arena.names.emplace_back();
        arena.names[arena.namesUsed++].swap(found.names);
    }
    prefixProbe_ = {s.data(), s.size(), p, token, false};
    std::vector<int> shorter;  // the ends of a verb or adjective with a shorter ending
    // One probe for the rows of one stem, class and conjugation, as in WordHolds.
    struct Probe {
        std::size_t key;
        char kind, pattern;
        bool stem;
        int end;
        std::vector<int> shorter;
    };
    std::vector<Probe> probes;
    for (const dict::Candidate& c : found.list) {
        if (c.source.empty() || c.codes == nullptr || !rest.starts_with(c.source)) continue;
        const std::string_view part = c.codes->partText;
        if (part.size() != 4 || part[1] == '5') continue;
        const bool nameRow = c.user != nullptr && c.user->nameLayer;
        const bool kanaRow = c.user != nullptr && c.user->kana;
        int end = p + static_cast<int>(c.source.size());
        bool stem = false;
        shorter.clear();
        const auto same = std::find_if(probes.begin(), probes.end(), [&](const Probe& x) {
            return x.key == c.source.size() && x.kind == part[1] && x.pattern == part[3];
        });
        if (same != probes.end()) {
            end = same->end;
            stem = same->stem;
            shorter = same->shorter;
        } else if (part[1] == '4' || part[1] == '7' || (endings && part[1] == '8')) {
            const ProbeMark mark = MarkProbe();
            Record* const r = RowRecord(c);
            if (const Item* v = InsertLateCandidate(s, p, token, r); v != nullptr && v->start == p && v->length > 0) {
                end = p + v->length;
                if (endings) ShorterEnds(s, p, token, r, *v, shorter);
            } else {
                stem = true;
            }
            RewindProbe(mark);
            probes.push_back({c.source.size(), part[1], part[3], stem, end, shorter});
        }
        if (end > size) continue;
        terms.clear();
        int cost = WordCost(t, s, p, end, part[0], nameRow, kanaRow, part == "N130", tp);
        if (stem) {
            Cost extra(t, tp);
            extra.Add(dict::kSegStemOnly);
            cost += extra.Total();
        }
        SegEdge e(end, cost);
        e.key = static_cast<int>(c.source.size());
        e.part = part;
        e.user = c.user;
        e.word = true;
        e.stem = stem;
        e.from = p;
        e.conj = (part[1] == '4' || part[1] == '7') && !stem;
        e.aux = e.conj && part[0] == 'M' && dict::StartsWithMember(HDTRANS_CLASS("aux.te-start"), rest) > 0;
        e.particle = part[0] == 'P' && AllHiragana(s.substr(static_cast<std::size_t>(p), static_cast<std::size_t>(end - p)));
        if (detail) SetLabel(e, p, part, nameRow ? 'n' : kanaRow ? 'k' : 0, c.target, terms);
        // A single kana that ends the run after a katakana word belongs to that word (ジャーニー|ズ,
        // LEX-95): the word with it costs what the word costs.
        const bool joins = end < size && KataRune(RuneAt(s, end)) && AllOf(s.substr(static_cast<std::size_t>(p), static_cast<std::size_t>(end - p)), KataRune) &&
                           !KataRune(RuneAt(s, end + CharLen(s, end)));
        if (joins) {
            SegEdge j = e;
            j.end = end + CharLen(s, end);
            j.joined = true;
            if (detail) AddTerm(j, "+kana");
            out.push_back(std::move(j));
        }
        for (const int to : shorter) {
            SegEdge x = e;
            x.end = to;
            x.cost = WordCost(t, s, p, to, part[0], nameRow, kanaRow, false, nullptr);
            out.push_back(std::move(x));
        }
        out.push_back(std::move(e));
    }
    prefixProbe_ = {};
    const int one = CharLen(s, p);
    const std::string_view ch = rest.substr(0, static_cast<std::size_t>(one));
    terms.clear();
    {
        SegEdge e(p + one, UnknownCost(t, ch, tp));
        e.from = p;
        if (detail) SetLabel(e, p, "unk", 0, "", terms);
        out.push_back(std::move(e));
    }
    const char32_t r = RuneAt(s, p);
    const char32_t before = p > 0 ? RuneAt(s, RuneBefore(s, p)) : 0;
    if (LatinRune(r) && !LatinRune(before)) {
        int q = p;
        while (q < size && LatinRune(RuneAt(s, q))) q += CharLen(s, q);
        terms.clear();
        SegEdge e(q, UnreadCost(t, rest.substr(0, static_cast<std::size_t>(q - p)), tp));
        e.from = p;
        if (detail) SetLabel(e, p, "lat", 0, "", terms);
        out.push_back(std::move(e));
    }
    // From the start of the run, or from a kana inside it that can start a word (no ー, ン or small
    // kana): the rest of a run after a word is read whole by its sound (ドクター|ゴフマン).
    if (KataRune(r) && (!KataRune(before) || !BoundKana(r))) {
        // The end of the run and the kana from p to it, from the memo of the run.
        if (segRun_ == nullptr) segRun_ = std::make_shared<SegRunMemo>();
        SegRunMemo& m = *segRun_;
        if (m.text.data() != s.data() || m.text.size() != s.size() || p < m.start || p >= m.end) {
            m.text = s;
            m.start = p;
            m.end = p;
            while (m.end < size && KataRune(RuneAt(s, m.end))) m.end += CharLen(s, m.end);
            m.chars.assign(static_cast<std::size_t>(m.end - p) + 1, 0);
            for (int at = m.end; at-- > p;) {
                const bool lead = (static_cast<unsigned char>(s[static_cast<std::size_t>(at)]) & 0xC0) != 0x80;
                m.chars[static_cast<std::size_t>(at - p)] = m.chars[static_cast<std::size_t>(at - p) + 1] + (lead ? 1 : 0);
            }
        }
        const int q = m.end;
        if (q - p > one) {
            terms.clear();
            SegEdge e(q, SoundRunCost(t, m.chars[static_cast<std::size_t>(p - m.start)], tp));
            e.from = p;
            if (detail) SetLabel(e, p, "snd", 0, "", terms);
            out.push_back(std::move(e));
        }
    }
}

// The lattice of a katakana run: edges from every character of the run, and from the end of the run
// up to the furthest end of those edges (keeping the edges that end there), with the cost of the best
// path from each character to that end. Built at each visit of a run start (the search may come back to it); its size is that of the run and
// the words that leave it.
struct SegWindow {
    int start = 0, end = 0, limit = 0;
    std::vector<std::vector<SegEdge>> edges;  // by offset from start
    std::vector<int> suffix;               // by offset from start; kInf where no path reaches limit
    // SegEdgesAt's edges by position for one token's text, kept while the windows move along it (the search visits
    // each position of a hiragana stretch, and every window reads up to 12 of them).
    std::string_view memoText;
    int memoToken = -1;
    std::unordered_map<int, std::vector<SegEdge>> memo;
    // LatticeKana: the rows at a position that do not conjugate, by their end and kind, and whether each is a noun or
    // adjectival noun of three or more hiragana.
    struct Row {
        int end = 0;
        char kind = 0;
        bool kanaNoun = false;
        bool particle = false;   // a particle row in hiragana
        bool shortNoun = false;  // a noun of one or two hiragana
        bool pword = false;      // a particle word in hiragana (SegEdge::particle)
    };
    std::unordered_map<int, std::vector<Row>> rows;
};

// The memo of the windows for the token's text s.
SegWindow& SegMemo(std::shared_ptr<SegWindow>& window, std::string_view s, int token) {
    if (window == nullptr) window = std::make_shared<SegWindow>();
    SegWindow& w = *window;
    if (w.memoText.data() != s.data() || w.memoText.size() != s.size() || w.memoToken != token) {
        w.memo.clear();
        w.rows.clear();
        w.memoText = s;
        w.memoToken = token;
    }
    return w;
}

const SegWindow& Worker::SegWindowFor(std::string_view s, int start, int end, int token) {
    SegWindow& w = SegMemo(segWindow_, s, token);
    if (segRun_ != nullptr) segRun_->text = {};
    w.start = start;
    w.end = end;
    w.edges.assign(static_cast<std::size_t>(end - start) + 1, {});
    int limit = end;
    std::vector<SegEdge> out;
    for (int p = start; p < limit; p += CharLen(s, p)) {
        auto it = w.memo.find(p);
        if (it == w.memo.end()) {
            out.clear();
            SegEdgesAt(s, p, token, false, out);
            it = w.memo.emplace(p, std::move(out)).first;
        }
        out = it->second;
        if (p >= end) std::erase_if(out, [&](const SegEdge& e) { return e.end > limit; });
        for (const SegEdge& e : out) limit = std::max(limit, e.end);
        if (w.edges.size() < static_cast<std::size_t>(limit - start) + 1) w.edges.resize(static_cast<std::size_t>(limit - start) + 1);
        w.edges[static_cast<std::size_t>(p - start)] = std::move(out);
        out = {};
    }
    w.limit = limit;
    w.edges.resize(static_cast<std::size_t>(limit - start) + 1);
    AddSeams(s, w.edges, start, start, limit, false);
    w.suffix.assign(static_cast<std::size_t>(limit - start) + 1, kInf);
    w.suffix.back() = 0;
    for (int p = limit; p-- > start;) {
        if ((static_cast<unsigned char>(s[static_cast<std::size_t>(p)]) & 0xC0) == 0x80) continue;
        int best = kInf;
        for (const SegEdge& e : w.edges[static_cast<std::size_t>(p - start)]) {
            const int rest = w.suffix[static_cast<std::size_t>(e.end - start)];
            if (rest < kInf) best = std::min(best, e.cost + rest);
        }
        w.suffix[static_cast<std::size_t>(p - start)] = best;
    }
    return w;
}

// LEX-6723: at the start of a katakana run of 3 to 24 kana that no record reads whole, the run
// read whole by its sound goes first where the lattice reads it so more cheaply than any path from
// the search's first record, and only where every reading of the run by dictionary words has a stray
// piece: one kana (not ー) read alone, a word with the single kana that ends the run, or a kana no
// word covers. A kana after a word that the dictionary reads in hiragana as a particle is no stray
// piece, at the end of the run too (ボク|ハ|マリオ, コレ|ハ: LEX-6724). The lattice does not choose between readings by words: their order is the
// search's. records holds the records of the lookup in its order.
Record* Worker::LatticeKatakana(Record* records, std::string_view full, int cursor, int token) {
    const SegCosts& t = snapshot.SegCostTable();
    if (!t.loaded || records == nullptr || (records->user != nullptr && records->user->force)) return records;
    const int size = static_cast<int>(full.size());
    if (cursor < 0 || cursor >= size || !KataRune(RuneAt(full, cursor))) return records;
    if (cursor > 0 && KataRune(RuneAt(full, RuneBefore(full, cursor)))) return records;  // not the start of a run
    const int start = cursor;
    int end = start, kana = 0;
    while (end < size && KataRune(RuneAt(full, end)) && kana <= static_cast<int>(kKatakanaRunMax)) {
        end += CharLen(full, end);
        kana++;
    }
    if (kana < 3 || kana > static_cast<int>(kKatakanaRunMax)) return records;
    for (const Record* r = records; r != nullptr; r = r->child) {
        if (r->source.size() >= static_cast<std::size_t>(end - start)) return records;
    }
    const SegWindow& w = SegWindowFor(full, start, end, token);
    auto rest = [&](int at) { return at >= start && at <= w.limit ? w.suffix[static_cast<std::size_t>(at - start)] : kInf; };
    // Whether the edge e from at is a stray piece of a reading of the run by words.
    auto stray = [&](const SegEdge& e, int at) {
        const bool one = e.end - at == CharLen(full, at);
        const char32_t r = RuneAt(full, at);
        if (one && r == U'ー') return false;  // a mark, read or not
        if (!e.word || e.joined) return true;
        if (!one || !KataRune(r)) return false;
        if (at == start) return true;
        const char32_t next = RuneAt(full, e.end);
        if (BoundKana(next) || r < U'ァ' || r > U'ヶ') return true;
        std::string hira;
        text::AppendRune(hira, static_cast<char32_t>(r - 0x60));
        for (const dict::Candidate& c : WordInfo(hira, kModeGeneral).list) {
            const dict::Codes* codes = c.codes != nullptr ? c.codes : c.user != nullptr ? c.user->codes : nullptr;
            if (c.source.size() == hira.size() && codes != nullptr && codes->partText.size() == 4 && codes->partText[0] == 'P' &&
                codes->partText[1] == '2') {
                return false;
            }
        }
        return true;
    };
    // clean[i]: a reading by words with no stray piece runs from start + i to the end of the run.
    std::vector<char> clean(static_cast<std::size_t>(end - start) + 1, 0);
    clean.back() = 1;
    for (int at = end; at-- > start;) {
        if ((static_cast<unsigned char>(full[static_cast<std::size_t>(at)]) & 0xC0) == 0x80) continue;
        for (const SegEdge& e : w.edges[static_cast<std::size_t>(at - start)]) {
            if (!stray(e, at) && (e.end >= end || clean[static_cast<std::size_t>(e.end - start)] != 0)) {
                clean[static_cast<std::size_t>(at - start)] = 1;
                break;
            }
        }
    }
    if (clean.front() != 0) return records;
    // kanaAt[i]: the kana from start to start + i. A stray prefix of two or more kana holding a word before a dictionary word
    // that takes two or more kana of the run and ends at its end or crosses it is a name before a word (ヨンホ|コーヒー,
    // ハリホ|パン, ホロ|スクリーン, トラジャ|モー娘): the run is not one sound. Nor is a run whose reading by words starts
    // with words that end at a kana the dictionary reads in hiragana as a particle (ボク|ハ|ヨンホ): it is speech.
    std::vector<int> kanaAt(static_cast<std::size_t>(end - start) + 1, 0);
    for (int at = start, k = 0; at <= end; at += at < end ? CharLen(full, at) : 1) kanaAt[static_cast<std::size_t>(at - start)] = k++;
    // The word at the end is the longest dictionary word that takes two or more kana of the run and ends at its end
    // or crosses it (ハピ|ライン, not ハピラ|イン). Not a proper noun of two kana inside the run: the costs read it as a
    // piece cut by chance (short-kata-piece). The prefix before it holds a name only where a dictionary word of two
    // or more kana lies inside it (ヨン|ホ, ハリ|ホ); lone strays (ハ|ピ) are sound.
    int last = end;
    for (int at = start; at < end && last == end; at += CharLen(full, at)) {
        const std::size_t i = static_cast<std::size_t>(at - start);
        if (kana - kanaAt[i] < 2) break;
        for (const SegEdge& e : w.edges[i]) {
            const bool piece = e.part == "N130" && e.end <= end && kanaAt[static_cast<std::size_t>(e.end - start)] - kanaAt[i] == 2;
            if (e.word && !e.joined && e.end >= end && !stray(e, at) && !piece) last = at;
        }
    }
    if (last < end && kanaAt[static_cast<std::size_t>(last - start)] >= 2) {
        for (int at = start; at < last; at += CharLen(full, at)) {
            for (const SegEdge& e : w.edges[static_cast<std::size_t>(at - start)]) {
                if (e.word && !e.joined && e.end <= last &&
                    kanaAt[static_cast<std::size_t>(e.end - start)] - kanaAt[static_cast<std::size_t>(at - start)] >= 2) {
                    return records;
                }
            }
        }
    }
    std::vector<char> words(static_cast<std::size_t>(end - start) + 1, 0);  // a reading by words with no stray piece runs from start to start + i
    words.front() = 1;
    for (int at = start; at < end; at += CharLen(full, at)) {
        const std::size_t i = static_cast<std::size_t>(at - start);
        if (words[i] == 0) continue;
        for (const SegEdge& e : w.edges[i]) {
            if (stray(e, at) || e.end > end) continue;
            words[static_cast<std::size_t>(e.end - start)] = 1;
            const bool particle = at > start && e.end - at == CharLen(full, at) && e.end < end;
            if (particle && kanaAt[static_cast<std::size_t>(e.end - start)] >= 2) return records;
        }
    }
    // The cheapest path from the search's first record; a record the lattice cannot price stands.
    const int key = static_cast<int>(records->source.size());
    int first = kInf;
    for (const SegEdge& e : w.edges[0]) {
        if (e.word && !e.joined && e.key == key && e.part == records->partCode && e.user == records->user && rest(e.end) < kInf) {
            first = std::min(first, e.cost + rest(e.end));
        }
    }
    if (first >= kInf) return records;
    const int sound = SoundRunCost(t, kana, nullptr) + rest(end);
    if (sound >= first) return records;
    segDecided_.emplace_back(start, end);
    Record* read = CreateSyntheticRecord(token, full.substr(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start)), false);
    read->child = records;
    return read;
}

namespace {

bool KanjiRune(char32_t r) { return text::IsKanji(r) || r == U'々'; }

// Whether gloss reads span by the sounds of its kanji, one syllable each, spaces aside: 分岐 분기,
// 米国 미국, 年度 연도 (an initial ㄴ, ㄹ or ㅇ may stand for another of them).
bool ReadsBySound(std::string_view span, std::string_view gloss) {
    std::u32string sound;
    for (std::string_view s = span; !s.empty();) {
        const text::Rune r = text::DecodeRune(s);
        s.remove_prefix(r.size);
        const std::optional<char32_t> w = r.cp == U'々' && !sound.empty() ? std::optional<char32_t>(sound.back()) : dict::Written(r.cp);
        if (!w || *w < 0xAC00 || *w > 0xD7A3) return false;
        sound.push_back(*w);
    }
    auto liquid = [](int initial) { return initial == 2 || initial == 5 || initial == 11; };
    std::size_t k = 0;
    for (std::string_view s = gloss; !s.empty();) {
        const text::Rune r = text::DecodeRune(s);
        s.remove_prefix(r.size);
        if (r.cp == U' ') continue;
        if (k >= sound.size() || r.cp < 0xAC00 || r.cp > 0xD7A3) return false;
        const int a = static_cast<int>(r.cp) - 0xAC00, b = static_cast<int>(sound[k++]) - 0xAC00;
        if (a != b && (a % 588 != b % 588 || !liquid(a / 588) || !liquid(b / 588))) return false;
    }
    return k == sound.size();
}

}  // namespace

// The records with a surname of one kanji first, where a title of two kanji (a common noun of a person) follows it in
// run (関|大臣, 関|大臣就任); else as they stand. A kanji the dictionary has as a prefix is no surname there (名|大臣).
// Two kanji that are a surname stay one (北原|被告, not 北|原被|告), and so do two kanji before a noun that ends after
// the title (牧野|夫妻, 中大|兄弟).
Record* Worker::SurnameBeforeTitle(Record* records, std::string_view run) {
    const std::size_t one = static_cast<std::size_t>(CharLen(run, 0));
    std::size_t two = one;
    for (int k = 0; k < 2 && two < run.size(); k++) two += static_cast<std::size_t>(CharLen(run, static_cast<int>(two)));
    const std::string_view title = run.substr(one, two - one);
    if (Chars(title) != 2) return records;
    bool person = false;
    for (const dict::Candidate& c : WordInfo(title, kModeGeneral).list) {
        if (c.source != title || c.codes == nullptr) continue;
        person = c.codes->sem.HasCode("VHn") && !c.codes->sem.HasPrefix("QPN") && c.codes->partText.starts_with("N11");
        break;
    }
    if (!person) return records;
    // The end in run of the longest common noun of kanji from at.
    const auto reach = [&](std::size_t at) {
        std::size_t far = at;
        for (const dict::Candidate& c : WordInfo(run.substr(at), kModeGeneral).list) {
            if (c.codes == nullptr || Chars(c.source) < 2 || !AllOf(c.source, KanjiRune)) continue;
            if (c.codes->partText.starts_with("N11") || c.codes->partText.starts_with("I11")) far = std::max(far, at + c.source.size());
        }
        return far;
    };
    const std::size_t pair = one + static_cast<std::size_t>(CharLen(run, static_cast<int>(one)));
    if (reach(pair) > reach(one)) return records;
    const auto has = [](const Record& r, std::string_view code) {
        for (std::size_t i = 0; i + 2 <= r.attr.size(); i += 2) {
            if (std::string_view(r.attr).substr(i, 2) == code) return true;
        }
        return false;
    };
    Record** at = nullptr;
    for (const Record* r = records; r != nullptr; r = r->child) {
        if (r->source.size() == pair && r->partCode == "N130" && has(*r, "Wa")) return records;
    }
    for (Record** r = &records; *r != nullptr; r = &(*r)->child) {
        if ((*r)->source.size() != one) continue;
        if (has(**r, "Z6")) return records;
        if (at == nullptr && (*r)->partCode == "N130" && has(**r, "Wa")) at = r;
    }
    if (at == nullptr) return records;
    Record* name = *at;
    *at = name->child;
    name->child = records;
    return name;
}

// LEX-6725: inside a run of 3 to 16 kanji, where the first record is a noun of two kanji
// that ends inside the run and reads them otherwise than by their sounds (全店 가게 전체, 学研
// 가켄, 明大 메이지대학), the first word of the lattice's path goes first where that path is cheaper
// than any path from the record, cuts the record's end inside one of its words (全|店舗, 学|研究,
// 明|大統領), and reads every kanji of the run by a dictionary word that is no proper noun, no reading
// of the name layer and no bare stem. A record read by the sounds of its kanji stays: a kanji read by
// its sound after it is a Sino-Korean compound (分岐|路 분기로, 米国|内 미국 내). records holds the records
// of the lookup in the order the reorders left.
Record* Worker::LatticeKanji(Record* records, std::string_view full, int cursor, int token) {
    constexpr int kMaxRun = 16;
    const SegCosts& t = snapshot.SegCostTable();
    if (!t.loaded || records == nullptr || (records->user != nullptr && records->user->force)) return records;
    const int size = static_cast<int>(full.size());
    if (cursor < 0 || cursor >= size || !text::IsKanji(RuneAt(full, cursor))) return records;
    int end = cursor, n = 0;
    while (end < size && KanjiRune(RuneAt(full, end)) && n <= kMaxRun) {
        end += CharLen(full, end);
        n++;
    }
    // A noun of the lookup that could lead: two kanji ending inside the run, not read by their sounds. Two kanji is
    // the length a chance overlap takes (明大 of 李在明大統領); a longer noun is a compound by its length (想定問答|集).
    auto leads = [&](const Record& r) {
        return !r.partCode.empty() && r.partCode[0] == 'N' && static_cast<int>(r.source.size()) < end - cursor && Chars(r.source) == 2 &&
               AllOf(r.source, KanjiRune) && !ReadsBySound(r.source, r.target);
    };
    if (n < 3 || n > kMaxRun) return records;
    bool any = false;
    for (const Record* r = records; r != nullptr && !any; r = r->child) any = leads(*r);
    if (!any) return records;
    const SegWindow& w = SegWindowFor(full, cursor, end, token);
    auto rest = [&](int at) { return at >= cursor && at <= w.limit ? w.suffix[static_cast<std::size_t>(at - cursor)] : kInf; };
    auto edgeOf = [&](const Record& r) -> const SegEdge* {
        const int k = static_cast<int>(r.source.size());
        for (const SegEdge& e : w.edges[0]) {
            if (e.word && e.key == k && e.part == r.partCode && e.user == r.user) return &e;
        }
        return nullptr;
    };
    // The record the search takes: the first one, past verbs and adjectives whose ending does not match here
    // (学 of 学ぶ, 重 of 重い before a kanji).
    const Record* lead = records;
    while (lead != nullptr && (lead->partCode.starts_with("M") || lead->partCode.starts_with("H"))) {
        const SegEdge* e = edgeOf(*lead);
        if (e == nullptr || !e->stem) break;
        lead = lead->child;
    }
    if (lead == nullptr || !leads(*lead)) return records;
    const int key = static_cast<int>(lead->source.size());
    // A kanji the dictionary reads as a suffix binds to the word before it (福良|港, 中地|区, 冠水|路), as in KanjiCoverFirst.
    const std::string_view after = full.substr(static_cast<std::size_t>(cursor + key), static_cast<std::size_t>(CharLen(full, cursor + key)));
    // The class holds kanji with no row of their own too (冠水|路).
    if (dict::InClass(HDTRANS_CLASS("suffix.kanji-noun"), after)) return records;
    for (const dict::Candidate& c : WordInfo(full.substr(static_cast<std::size_t>(cursor + key)), kModeGeneral).list) {
        if (c.source == after && c.codes != nullptr && c.codes->gram.HasCode("Z7")) return records;
    }
    // A proper noun that starts the run stands at its own boundary (津地|検), unless it cuts the title of a person
    // named by a surname of one kanji (関大|臣 for 関|大臣; spec LEX-8311); inside the run it may overlap the next
    // word by chance (李在|明|大統領).
    if (lead->partCode == "N130" && (cursor == 0 || !KanjiRune(RuneAt(full, RuneBefore(full, cursor))))) {
        return SurnameBeforeTitle(records, full.substr(static_cast<std::size_t>(cursor), static_cast<std::size_t>(end - cursor)));
    }
    int first = kInf;
    for (const SegEdge& e : w.edges[0]) {
        if (e.word && e.end == cursor + key && e.key == key && e.part == lead->partCode && e.user == lead->user && rest(e.end) < kInf) {
            first = std::min(first, e.cost + rest(e.end));
        }
    }
    if (first >= kInf || rest(cursor) >= first) return records;
    // The lattice's path through the run; a tie keeps the edge the lookup lists first.
    const SegEdge* head = nullptr;
    bool cuts = false;
    for (int p = cursor; p < end;) {
        const SegEdge* pick = nullptr;
        for (const SegEdge& e : w.edges[static_cast<std::size_t>(p - cursor)]) {
            if (rest(e.end) < kInf && e.cost + rest(e.end) == rest(p)) {
                pick = &e;
                break;
            }
        }
        // Every word of the path lies inside the run: a word that goes on into kana (人並|に) is grammar, not a kanji cover.
        if (pick == nullptr || !pick->word || pick->stem || pick->part == "N130" || (pick->user != nullptr && pick->user->nameLayer) ||
            pick->end > end) {
            return records;
        }
        cuts = cuts || (p < cursor + key && pick->end > cursor + key);
        if (head == nullptr) head = pick;
        p = pick->end;
    }
    if (head == nullptr || !cuts || head->end >= cursor + key) return records;
    const std::size_t chosen = static_cast<std::size_t>(head->end - cursor);
    // The record gives way only to a first word read by its kanji sound (全|店舗 전, 李在|明|大統領 명), never to
    // the meaning of its first kanji (桑|山村 뽕, 首|相兼 목): a name read by sound is still the name.
    for (const Record* r = records; r != nullptr; r = r->child) {
        if (r->source.size() == chosen && r->partCode == head->part && r->user == head->user) {
            if (!ReadsBySound(r->source, r->target)) return records;
            break;
        }
    }
    // The record of the lattice's first edge, then the other records of its length, then the rest.
    Record* exact = nullptr;
    Record* front = nullptr;
    Record* back = nullptr;
    Record** frontTail = &front;
    Record** backTail = &back;
    for (Record* r = records; r != nullptr;) {
        Record* next = r->child;
        r->child = nullptr;
        if (exact == nullptr && r->source.size() == chosen && r->partCode == head->part && r->user == head->user) {
            exact = r;
        } else {
            Record**& tail = r->source.size() == chosen ? frontTail : backTail;
            *tail = r;
            tail = &r->child;
        }
        r = next;
    }
    if (exact != nullptr) {
        exact->child = front;
        if (front == nullptr) frontTail = &exact->child;
        front = exact;
    }
    if (front == nullptr) {
        if (static_cast<int>(chosen) != CharLen(full, cursor)) return back;
        front = CreateSyntheticRecord(token, full.substr(static_cast<std::size_t>(cursor), chosen), false);
        frontTail = &front->child;
    }
    *frontTail = back;
    segDecided_.emplace_back(cursor, cursor + static_cast<int>(chosen));
    return front;
}

namespace {

bool HiraRune(char32_t r) { return r >= U'ぁ' && r <= U'ゖ'; }

// The transition vetoes of the lattice (SEG-DESIGN section 2): the cost of the edge r after the edge l, kInf where
// the pair is forbidden. edgesAt(p) lists the edges from the byte offset p.
//   CutVerb: l ends in a kanji before a hiragana where a verb or adjective from the start of l runs on with its ending
//     (目指|していた, 欲|しくなって, 持|ってる): the hiragana is that ending, no word of its own.
//   CutKanaWord: l is one hiragana, no particle, before a hiragana, and a word from the start of l, no particle and no
//     conjugated form, ends in kana inside r, no particle (わ|けさ for わけ|さ, し|かいない, そ|の中に): r starts inside
//     the word l cut. After a particle the same pair is a reading of its own (は|なす); a longer l is a word of its own.
//   te-chain: a verb in て and an auxiliary verb after it (aux.te-start) are one word: the auxiliary costs te-chain in
//     place of word.
template <class EdgesAt>
int Step(const SegCosts& t, std::string_view s, EdgesAt&& edgesAt, const SegEdge& l, const SegEdge& r) {
    const int p = r.from;
    if (l.end != p || p <= 0 || p >= static_cast<int>(s.size())) return r.cost;
    const char32_t last = RuneAt(s, RuneBefore(s, p));
    const char32_t next = RuneAt(s, p);
    if (HiraRune(next) && text::IsKanji(last)) {
        for (const SegEdge& v : edgesAt(l.from)) {
            if (v.word && v.conj && v.end > p) return kInf;
        }
    }
    if (HiraRune(next) && HiraRune(last) && !l.particle && !r.particle && l.end - l.from == CharLen(s, l.from)) {
        for (const SegEdge& v : edgesAt(l.from)) {
            if (!v.word || v.particle || v.conj || v.end <= p || v.end >= r.end) continue;
            if (AllHiragana(s.substr(static_cast<std::size_t>(p), static_cast<std::size_t>(v.end - p)))) return kInf;
        }
    }
    int cost = r.cost;
    if (r.aux && l.conj) {
        const std::string_view lt = s.substr(static_cast<std::size_t>(l.from), static_cast<std::size_t>(l.end - l.from));
        if (lt.ends_with("て") || lt.ends_with("で")) cost += t[dict::kSegTeChain] - t[dict::kSegWord];
    }
    return cost;
}

// A piece of a reading of hiragana that the costs name as a defect: hiragana no word reads, a bare stem, or one
// hiragana read as a content word before another hiragana.
bool KanaDefect(std::string_view s, const SegEdge& e) {
    const std::string_view span = s.substr(static_cast<std::size_t>(e.from), static_cast<std::size_t>(e.end - e.from));
    if (!e.word) return true;
    if (e.stem) return true;
    if (!AllHiragana(span) || Chars(span) != 1 || e.particle) return false;
    if (e.part.empty() || std::string_view("NGEKCI").find(e.part[0]) == std::string_view::npos) return false;
    return e.end < static_cast<int>(s.size()) && HiraRune(RuneAt(s, e.end));
}

bool NameEdge(const SegEdge& e) { return (e.part.size() == 4 && e.part[2] == '3') || (e.user != nullptr && e.user->nameLayer); }

}  // namespace

// LEX-7900: inside hiragana, where the lattice reads the stretch from the cursor more cheaply than any reading that
// starts with the search's pick, and that pick's reading cuts a word W of the lattice's path: a noun, adjective or
// phrase row of three or more hiragana (たい|こ for たいこ, かい|じゅう for かいじゅう), or a word with a kanji that a
// boundary row starting in kana, or a noun row of a prenominal and a kanji, takes the head of (その上|着 for その|上着,
// その余|裕 for その|余裕). W must be followed by a particle (the copula
// among them), punctuation or the end of the token, and every word of the path up to W is a dictionary word with no
// defect and no name. The pairs of Step apply to both readings. Then the record of the path's first word goes first;
// else the search's order stands. records holds the records of the lookup in the order the reorders left.
Record* Worker::LatticeKana(Record* records, std::string_view full, int cursor, int token, const Item* parent) {
    constexpr int kMaxChars = 12;
    const SegCosts& t = snapshot.SegCostTable();
    if (!t.loaded || records == nullptr || records->child == nullptr || (records->user != nullptr && records->user->force)) return records;
    const int size = static_cast<int>(full.size());
    if (cursor < 0 || cursor >= size || !HiraRune(RuneAt(full, cursor))) return records;
    int end = cursor;
    for (int n = 0; end < size && n < kMaxChars; n++) {
        const char32_t r = RuneAt(full, end);
        if (!HiraRune(r) && !text::IsKanji(r) && r != U'々') break;
        end += CharLen(full, end);
    }
    // W is the first or the second word of the lattice's path and starts inside the window. The first word does not
    // conjugate: it is W, or it stands before W (below), and the boundary row that takes the head of the second word
    // starts where the path does, so it is the pick. So only a cursor where the pick is a boundary row, or where a noun
    // or adjectival noun of three or more hiragana starts at the cursor or after a row there, can decide. The rows
    // tell that without the lattice, which is built only then.
    SegWindow& memo = SegMemo(segWindow_, full, token);
    auto rowsAt = [&](int p) -> const std::vector<SegWindow::Row>& {
        auto [at, fresh] = memo.rows.try_emplace(p);
        if (fresh) {
            const std::string_view rest = full.substr(static_cast<std::size_t>(p));
            // The search's own lookup of rest, where it read what this one would: same text, token and surface, and
            // no word before that KanaAfterWord reads here.
            const GeneralLookup& g = lastGeneral_;
            const bool same = g.data == rest.data() && g.size == rest.size() && g.current == current &&
                              g.surface.data() == transformSurface.data() && g.surface.size() == transformSurface.size() &&
                              (kanaAfter == nullptr || kanaAfterAt != rest.data());
            const dict::Candidates found = same ? dict::Candidates{} : WordInfo(rest, kModeGeneral);
            for (const dict::Candidate& c : same ? g.list : found.list) {
                if (c.source.empty() || c.codes == nullptr || !rest.starts_with(c.source)) continue;
                const std::string_view part = c.codes->partText;
                const std::string_view src = c.source;
                if (part.size() != 4 || part[1] == '4' || part[1] == '5') continue;
                if (part[1] == '7') {  // an adjective: its end is its ending's, so only that one starts here counts
                    at->second.push_back({p, '7'});
                    continue;
                }
                const bool kana = AllHiragana(src);
                at->second.push_back({p + static_cast<int>(src.size()), part[1], (part[1] == '1' || part[1] == '8') && kana && Chars(src) >= 3,
                                      part[1] == '2' && kana, part[1] == '1' && kana && Chars(src) <= 2, part[0] == 'P' && kana});
            }
        }
        return at->second;
    };
    // What follows W: the end of the token, punctuation, or a particle; or one noun of one or two hiragana (たち, さん)
    // and then one of those.
    auto stops = [&](int at) {
        if (at >= size) return true;
        const char32_t r = RuneAt(full, at);
        return !HiraRune(r) && !KataRune(r) && !text::IsKanji(r) && r != U'々' && !LatinRune(r) && !(r >= U'0' && r <= U'9') &&
               !(r >= U'０' && r <= U'９');
    };
    // The rows at a place that can hold a row in hiragana of n characters or more: none where fewer hiragana start
    // there, which needs no lookup (a particle or short noun row in hiragana needs one, a kana noun three).
    const std::vector<SegWindow::Row> none;
    auto kanaRowsAt = [&](int at, int n) -> const std::vector<SegWindow::Row>& {
        for (int q = at, k = 0; k < n; k++, q += CharLen(full, q)) {
            if (q >= size || NameClassOf(full.substr(static_cast<std::size_t>(q))) != kClassHiragana) return none;
        }
        return rowsAt(at);
    };
    auto fitsAt = [&](int at) {
        if (stops(at)) return true;
        for (const SegWindow::Row& x : kanaRowsAt(at, 1)) {
            if (x.particle || (x.shortNoun && stops(x.end))) return true;
            if (!x.shortNoun) continue;
            for (const SegWindow::Row& y : kanaRowsAt(x.end, 1)) {
                if (y.particle) return true;
            }
        }
        return false;
    };
    // W right at the cursor does not follow a verb or an adjective (below).
    const bool afterVerb = parent != nullptr && cursor > 0 && parent->start + parent->length == cursor && parent->detail != nullptr &&
                           (parent->detail->cls == kDetailVerb || parent->detail->cls == kDetailKeiyo);
    // A noun row that starts in kana and ends in a kanji (その余, その道): a prenominal and a kanji, which may take
    // the head of the kanji word after it as a boundary row does.
    auto kanjiTail = [&](int at) {
        const char32_t r = RuneAt(full, RuneBefore(full, at));
        return text::IsKanji(r) || r == U'々';
    };
    // A time noun (その時, noun.prenominal-time) keeps its kanji: it often stands before a noun with no particle (その時人が).
    auto timeNoun = [&](int from, int to) {
        return dict::InClass(HDTRANS_CLASS("noun.prenominal-time"), full.substr(static_cast<std::size_t>(from), static_cast<std::size_t>(to - from)));
    };
    auto nounHead = [&](const SegWindow::Row& r) { return r.kind == '1' && r.end <= size && kanjiTail(r.end) && !timeNoun(cursor, r.end); };
    // A boundary row or such a noun is there before the pick is read.
    bool maybe = false;
    for (const SegWindow::Row& r : rowsAt(cursor)) {
        if (maybe) break;
        if (r.kind == '7') continue;
        maybe = r.kind == '3' || nounHead(r) || (r.kanaNoun && !afterVerb && fitsAt(r.end));
        if (!maybe && r.end < end) {
            for (const SegWindow::Row& n : kanaRowsAt(r.end, 3)) maybe = maybe || (n.kanaNoun && fitsAt(n.end));
        }
    }
    if (!maybe) return records;
    // The search reads these records here next where they stay as they are, so the item is kept for it.
    const ProbeMark mark = MarkProbe();
    Item* const pick = InsertLateCandidate(full, cursor, token, records);
    latticePick_ = {full.data(), full.size(), cursor, token, records, pick};
    const int picked = pick == nullptr || pick->start != cursor ? 0 : pick->length;
    if (picked <= 0) return records;
    const int e0 = cursor + picked;
    if (e0 >= size || end <= e0) return records;
    // The pick is a boundary row whose head a word of two or more characters before it leaves to a word with a kanji
    // or an adjective.
    bool pickBoundary = false, pickNoun = false;
    for (const SegWindow::Row& r : rowsAt(cursor)) {
        pickBoundary = pickBoundary || (r.kind == '3' && r.end == e0);
        pickNoun = pickNoun || (nounHead(r) && r.end == e0);
    }
    bool open = false;
    for (const SegWindow::Row& r : rowsAt(cursor)) {
        if (open) break;
        if (r.kind == '7' || r.end == e0) continue;
        if ((pickBoundary || (pickNoun && r.kind == '0')) && r.end < e0 && !r.pword &&
            Chars(full.substr(static_cast<std::size_t>(cursor), static_cast<std::size_t>(r.end - cursor))) >= 2) {
            const char32_t h = RuneAt(full, r.end);
            open = text::IsKanji(h) || h == U'々';
            for (const SegWindow::Row& n : rowsAt(r.end)) open = open || n.kind == '7';
        }
        open = open || (r.kanaNoun && !afterVerb && fitsAt(r.end));
        if (!open && r.end < end) {
            for (const SegWindow::Row& n : kanaRowsAt(r.end, 3)) open = open || (n.kanaNoun && fitsAt(n.end));
        }
    }
    if (!open) return records;
    // The lattice prices the pick only by an edge of a word from the cursor that ends where the pick does (record
    // below); the edges at the cursor tell whether there is one before the window is built.
    auto here = memo.memo.find(cursor);
    if (here == memo.memo.end()) {
        std::vector<SegEdge> out;
        SegEdgesAt(full, cursor, token, false, out);
        here = memo.memo.emplace(cursor, std::move(out)).first;
    }
    if (std::none_of(here->second.begin(), here->second.end(), [&](const SegEdge& e) { return e.word && !e.joined && e.end == e0; })) {
        return records;
    }
    const SegWindow& w = SegWindowFor(full, cursor, end, token);
    const int start = cursor;
    auto edgesAt = [&](int p) -> const std::vector<SegEdge>& { return w.edges[static_cast<std::size_t>(p - start)]; };
    // rest[i][k], clean[i][k]: the cheapest steps after the edge k from start + i to w.limit, by any edges or by edges
    // with no defect and no name; kInf for none.
    std::vector<std::vector<int>> rest(w.edges.size()), clean(w.edges.size());
    for (int p = w.limit; p-- > start;) {
        if ((static_cast<unsigned char>(full[static_cast<std::size_t>(p)]) & 0xC0) == 0x80) continue;
        const std::size_t i = static_cast<std::size_t>(p - start);
        const auto& from = w.edges[i];
        rest[i].assign(from.size(), kInf);
        clean[i].assign(from.size(), kInf);
        for (std::size_t k = 0; k < from.size(); k++) {
            const SegEdge& e = from[k];
            if (e.end > w.limit || e.end <= p) continue;
            if (e.end == w.limit) {
                rest[i][k] = clean[i][k] = 0;
                continue;
            }
            const std::size_t j = static_cast<std::size_t>(e.end - start);
            for (std::size_t m = 0; m < w.edges[j].size() && m < rest[j].size(); m++) {
                if (rest[j][m] >= kInf) continue;
                const SegEdge& r = w.edges[j][m];
                const int step = Step(t, full, edgesAt, e, r);
                if (step >= kInf) continue;
                rest[i][k] = std::min(rest[i][k], step + rest[j][m]);
                if (clean[j][m] < kInf && !KanaDefect(full, r) && !NameEdge(r)) clean[i][k] = std::min(clean[i][k], step + clean[j][m]);
            }
        }
    }
    const auto& first = w.edges[0];
    if (rest[0].size() != first.size()) return records;
    int best = kInf, record = kInf, tidy = kInf;
    for (std::size_t k = 0; k < first.size(); k++) {
        if (rest[0][k] >= kInf) continue;
        best = std::min(best, first[k].cost + rest[0][k]);
        if (clean[0][k] < kInf && !KanaDefect(full, first[k]) && !NameEdge(first[k])) tidy = std::min(tidy, first[k].cost + clean[0][k]);
        if (first[k].word && !first[k].joined && first[k].end == e0) record = std::min(record, first[k].cost + rest[0][k]);
    }
    if (record >= kInf || best >= record) return records;
    if (tidy != best) return records;
    // A path of the window from the first edge k0 of cost total; a tie keeps the edge the lookup lists first.
    auto walk = [&](std::size_t k0, const std::vector<std::vector<int>>& table, bool tidyOnly) {
        std::vector<const SegEdge*> path{&first[k0]};
        for (;;) {
            const SegEdge& e = *path.back();
            if (e.end >= w.limit) break;
            const std::size_t i = static_cast<std::size_t>(e.from - start);
            const int want = table[i][static_cast<std::size_t>(&e - w.edges[i].data())];
            const std::size_t j = static_cast<std::size_t>(e.end - start);
            const SegEdge* next = nullptr;
            for (std::size_t m = 0; m < w.edges[j].size() && next == nullptr; m++) {
                if (table[j][m] >= kInf) continue;
                if (tidyOnly && (KanaDefect(full, w.edges[j][m]) || NameEdge(w.edges[j][m]))) continue;
                const int step = Step(t, full, edgesAt, e, w.edges[j][m]);
                if (step < kInf && step + table[j][m] == want) next = &w.edges[j][m];
            }
            if (next == nullptr) break;
            path.push_back(next);
        }
        return path;
    };
    std::size_t kl = first.size(), kr = first.size();
    for (std::size_t k = 0; k < first.size(); k++) {
        if (rest[0][k] >= kInf) continue;
        if (kl == first.size() && clean[0][k] < kInf && !KanaDefect(full, first[k]) && !NameEdge(first[k]) && first[k].cost + clean[0][k] == best) kl = k;
        if (kr == first.size() && first[k].word && !first[k].joined && first[k].end == e0 && first[k].cost + rest[0][k] == record) kr = k;
    }
    if (kl == first.size() || kr == first.size() || first[kl].end == e0) return records;
    const std::vector<const SegEdge*> lp = walk(kl, clean, true), rp = walk(kr, rest, false);
    // The first word W of the lattice's path that the pick's reading cuts and that is a noun, adjective or phrase row
    // of three or more hiragana, or a word with a kanji whose head a boundary row starting in kana takes.
    auto cutter = [&](const SegEdge& e) -> const SegEdge* {
        for (const SegEdge* r : rp) {
            if (r->from < e.end && r->end > e.from && (r->from > e.from || r->end < e.end)) return r;
        }
        return nullptr;
    };
    // A boundary row: an adverb or conjunction row starting in kana (その上, それでは, いくら) that may take the head of
    // the next word.
    auto boundary = [&](const SegEdge& by) { return by.part.size() == 4 && by.part[1] == '3' && HiraRune(RuneAt(full, by.from)); };
    // A noun row of a prenominal and a kanji (その余 of その余裕): the lattice keeps the prenominal before W.
    auto prenominalNoun = [&](const SegEdge& by) {
        return by.part.size() == 4 && by.part[1] == '1' && HiraRune(RuneAt(full, by.from)) && kanjiTail(by.end) && !timeNoun(by.from, by.end);
    };
    auto qualifies = [&](const SegEdge& e, const SegEdge& by) {
        if (e.joined || e.part.size() != 4) return false;
        // The head of a boundary row: the row starts before W and ends inside it, and the lattice keeps a word of two
        // or more characters of it before W (その|上着, それ|ではない; not も|うさ for もう|さ).
        const bool noun = !boundary(by) && prenominalNoun(by);
        bool head = by.from < e.from && by.end < e.end && (boundary(by) || noun);
        if (head) {
            const SegEdge* kept = nullptr;
            for (const SegEdge* l : lp) {
                if (l->end == e.from) kept = l;
            }
            head = kept != nullptr && kept->from >= by.from && kept->word && !kept->particle && Chars(full.substr(static_cast<std::size_t>(kept->from), static_cast<std::size_t>(kept->end - kept->from))) >= 2;
            if (head && noun) head = kept->from == by.from && kept->part.size() == 4 && kept->part[1] == '0' && e.part[1] != '7';
            // An adjective W keeps a pronoun before it, and the search reads the adjective after the row too: the row
            // only moves a particle (それ|ではない for それでは|ない; not まる|でない for まるで|ない, どう|でもよく).
            if (head && e.part[1] == '7') {
                bool adjective = false;
                for (const SegEdge* r : rp) adjective = adjective || (r->from == by.end && r->part.size() == 4 && r->part[1] == '7');
                head = adjective && kept->part.size() == 4 && kept->part[2] == '2';
            }
        }
        // A row the search reads as one kana particle and a word, or as a word and a particle, is a phrase across a
        // particle (の|ところ, と|だな, なか|でも, など|では); one whose last piece the search reads as an adverb, a verb,
        // an adjective or an adjectival noun of two or more kana (さん|いつ, なのかも|しれない, もあり|そう), or that holds a piece of two or more
        // kana read only as a verb (そうな|ん), is a phrase over that word. Neither is a word the search breaks.
        for (const SegEdge* r : rp) {
            if (head) break;
            // The last piece may run on past W (なのかも|しれないが, から|ちゃんと, もう|ふとん).
            if (r->from > e.from && r->from < e.end && r->end > e.end && r->part.size() == 4) {
                const std::string_view on = full.substr(static_cast<std::size_t>(r->from), static_cast<std::size_t>(r->end - r->from));
                if ((r->part[1] == '4' || r->part[1] == '7' || r->part[1] == '8') && Chars(on) >= 2) return false;
                // A kana noun the search reads past W that is as long as W: each reading cuts a kana word of the same
                // size, and the search's stands (もう|ふとん for もうふ|と; not もう|ろうと for もうろう|と).
                if (r->part[1] == '1' && AllHiragana(on) && Chars(on) >= 3 &&
                    Chars(on) >= Chars(full.substr(static_cast<std::size_t>(e.from), static_cast<std::size_t>(e.end - e.from)))) {
                    return false;
                }
            }
            if (r->from < e.from || r->end > e.end) continue;
            if (r->particle && (r->end == e.end || (r->from == e.from && r->end - r->from == CharLen(full, r->from)))) return false;
            if (r->part.size() != 4 || Chars(full.substr(static_cast<std::size_t>(r->from), static_cast<std::size_t>(r->end - r->from))) < 2) continue;
            if (r->end == e.end && (r->part[1] == '3' || r->part[1] == '4' || r->part[1] == '7' || r->part[1] == '8')) return false;
            if (r->part[1] == '4') {
                bool other = false;
                for (const SegEdge& x : edgesAt(r->from)) {
                    other = other || (x.word && x.end == r->end && x.part.size() == 4 && x.part[1] != '4');
                }
                if (!other) return false;
            }
        }
        const std::string_view sp = full.substr(static_cast<std::size_t>(e.from), static_cast<std::size_t>(e.end - e.from));
        if (e.part[1] == '7') return head && Chars(sp) >= 3;
        if (e.part[1] != '1' && e.part[1] != '8') return false;
        if (AllHiragana(sp)) {
            // The search's word that runs into W from before it is a prenominal, an adverb, a conjunction, a pronoun, a
            // particle, a name or a word with its ending (みんなの|ところ, いつか|って, まるで|なかった, あったら|この,
            // ったら|この, のこと|しか, ふたば|あちゃん), or W starts with a particle of two or more kana that ends inside it
            // (から|だ): the search's boundary is the one in the text.
            for (const SegEdge* r : rp) {
                if (r->part.size() != 4) continue;
                if (r->from < e.from && r->end > e.from &&
                    (r->part[1] == '0' || r->part[1] == '3' || r->part[2] == '2' || r->part[1] == '4' || r->part[1] == '7' || r->particle || NameEdge(*r))) {
                    return false;
                }
                // A prenominal of two or more kana starts W (こんな|ん, どんな|とこ).
                if (r->from == e.from && r->end < e.end && r->part[1] == '0' && r->end - r->from > CharLen(full, r->from)) return false;
                if (r->from == e.from && r->end < e.end && r->end - r->from > CharLen(full, r->from)) {
                    // The search's piece that starts W is a particle of two or more kana, or a stem with no ending
                    // that reads as one (から|だ, から|かぶさる with から as an adjective stem; not かい|じゅう).
                    bool particle = r->particle;
                    for (const SegEdge& x : edgesAt(r->from)) particle = particle || (r->stem && x.particle && x.end == r->end);
                    if (particle) return false;
                }
            }
            // W is an adjective with its ending and a noun of two or more kana (いい|こと for いいこと): a phrase.
            for (const SegEdge& x : edgesAt(e.from)) {
                if (!x.word || x.stem || x.part.size() != 4 || x.part[1] != '7' || x.end >= e.end || x.end - x.from <= CharLen(full, x.from)) continue;
                for (const SegEdge& y : edgesAt(x.end)) {
                    if (y.word && y.part.size() == 4 && y.part[1] == '1' && y.end == e.end && y.end - y.from > CharLen(full, y.from)) return false;
                }
            }
            return Chars(sp) >= 3;
        }
        return Chars(sp) >= 2 && head && (text::IsKanji(RuneAt(full, e.from)) || RuneAt(full, e.from) == U'々');
    };
    const SegEdge* cutW = nullptr;
    std::size_t wi = 0;
    for (; wi < lp.size() && wi < 2 && cutW == nullptr && lp[wi]->from < end; wi++) {
        const SegEdge* by = cutter(*lp[wi]);
        if (by != nullptr && qualifies(*lp[wi], *by)) cutW = lp[wi];
    }
    if (cutW == nullptr) return records;
    const SegEdge& W = *cutW;
    // W does not follow a verb or an adjective: kana after a conjugated word is mostly its ending or an auxiliary
    // (聞きたい|こと, not たいこ; 続かない|よう, not いよう).
    if (W.from == cursor) {
        if (parent != nullptr && cursor > 0 && parent->start + parent->length == cursor && parent->detail != nullptr &&
            (parent->detail->cls == kDetailVerb || parent->detail->cls == kDetailKeiyo)) {
            return records;
        }
    } else if (wi >= 2) {
        const SegEdge& before = *lp[wi - 2];
        if (before.part.size() == 4 && (before.part[1] == '4' || before.part[1] == '7')) return records;
    }
    auto particleAt = [&](const SegEdge& e) {
        return e.word && e.part.size() == 4 && e.part[1] == '2' &&
               AllHiragana(full.substr(static_cast<std::size_t>(e.from), static_cast<std::size_t>(e.end - e.from)));
    };
    auto edgesFrom = [&](int at) -> const std::vector<SegEdge>* {
        return at >= start && at < w.limit ? &w.edges[static_cast<std::size_t>(at - start)] : nullptr;
    };
    bool fits = stops(W.end) || (wi < lp.size() && particleAt(*lp[wi]));
    if (!fits && edgesFrom(W.end) != nullptr) {
        for (const SegEdge& x : *edgesFrom(W.end)) {
            const std::string_view sp = full.substr(static_cast<std::size_t>(x.from), static_cast<std::size_t>(x.end - x.from));
            if (!x.word || NameEdge(x) || x.part.size() != 4 || x.part[1] != '1' || !AllHiragana(sp) || Chars(sp) > 2) continue;
            if (stops(x.end)) fits = true;
            if (const auto* after = edgesFrom(x.end); after != nullptr) {
                for (const SegEdge& y : *after) fits = fits || particleAt(y);
            }
        }
    }
    if (!fits) return records;
    // The records of the length of the path's first word go first, in the order the reorders left them (that order
    // chooses among their senses), where the search reads the first of them as the lattice does.
    const SegEdge& lead = first[kl];
    Record* front = nullptr;
    Record* back = nullptr;
    Record** frontTail = &front;
    Record** backTail = &back;
    const ProbeMark copied = MarkProbe();
    Record* copies = nullptr;
    Record** copyTail = &copies;
    for (Record* r = records; r != nullptr; r = r->child) {
        if (static_cast<int>(r->source.size()) != lead.key) continue;
        Record* c = NewRecord();
        *c = *r;
        c->child = nullptr;
        *copyTail = c;
        copyTail = &c->child;
    }
    if (copies == nullptr) {
        RewindProbe(copied);
        return records;
    }
    const Item* v = InsertLateCandidate(full, cursor, token, copies);
    const bool same = v != nullptr && v->start == cursor && cursor + v->length == lead.end;
    RewindProbe(copied);
    if (!same) return records;
    for (Record* r = records; r != nullptr;) {
        Record* next = r->child;
        r->child = nullptr;
        Record**& tail = static_cast<int>(r->source.size()) == lead.key ? frontTail : backTail;
        *tail = r;
        tail = &r->child;
        r = next;
    }
    *frontTail = back;
    latticePick_ = {};
    RewindProbe(mark);
    segDecided_.emplace_back(cursor, lead.end);
    return front;
}

namespace {

// The rows of the layer kana-text.
struct KanaTextRows {
    const dict::UserText* rows;
    bool Holds(const dict::UserEntry* e) const {
        if (e == nullptr || rows == nullptr || rows->Entries().empty()) return false;
        const std::less<const dict::UserEntry*> less;
        return !less(e, &rows->Entries().front()) && !less(&rows->Entries().back(), e);
    }
};

}  // namespace

// The lattice of one phrase of a line written in kana (LatticeKanaText), from the first cursor asked at to its end: the
// edges by offset from start, and by edge the four tables of the reading after it.
struct KanaTextPhrase {
    const char* text = nullptr;  // the token's text
    std::string phrase;          // its kana from start to stop
    int token = -1, start = 0, stop = 0;
    std::vector<std::vector<SegEdge>> edges;
    std::array<std::vector<std::vector<int>>, 4> tables;
};

bool Worker::JoinsBefore(int token) const {
    const std::size_t at = static_cast<std::size_t>(token);
    if (token <= 0 || (at < tokens.size() && tokens[at].sourceBegin > tokens[at - 1].sourceEnd)) return false;
    const char32_t r = DecodeLastRune(Tok(token - 1).text).cp;
    return HiraRune(r) || KataRune(r) || text::IsKanji(r) || (r >= U'가' && r <= U'힣') || LatinRune(r) || (r >= U'0' && r <= U'9') ||
           (r >= U'０' && r <= U'９');
}

std::vector<const dict::UserEntry*> Worker::KanaTextAt(std::string_view text) const {
    constexpr int kLongestName = 8;  // the kana of the longest name looked for among the document's surfaces
    if (snapshot.KanaText() == nullptr) return {};
    std::vector<const dict::UserEntry*> rows = snapshot.KanaText()->Search(text, dict::LookupMode::General);
    if (rows.empty()) return rows;
    std::size_t name = 0;  // the bytes of the longest name
    if (lookupContext.plain != nullptr) {
        for (const dict::UserEntry* e : lookupContext.plain->Search(text, dict::LookupMode::General)) {
            if (e->name || e->file == dict::kListedFile) name = std::max(name, e->key.size());
        }
    }
    if (lookupContext.named != nullptr && !lookupContext.named->empty()) {
        int end = 0;
        for (int i = 0; i < kLongestName && end < static_cast<int>(text.size()) && (HiraRune(RuneAt(text, end)) || KataRune(RuneAt(text, end))); i++) {
            end += CharLen(text, end);
            if (lookupContext.named->contains(text.substr(0, static_cast<std::size_t>(end)))) name = std::max(name, static_cast<std::size_t>(end));
        }
    }
    if (name > 0) std::erase_if(rows, [&](const dict::UserEntry* e) { return e->key.size() <= name; });
    return rows;
}

// LEX-8370: in a line written in kana (Settings::kanaText) a phrase between spaces is read by the lattice in two cases;
// else the search's order stands. The record of the first word of the lattice's path goes first
// - where every path from the search's pick has a defect (a kana no word reads, a bare stem, a stray kana) and a path
//   without one is cheaper;
// - where a noun and particles alone read the phrase to its end no dearer than any path from the pick, whose readings
//   all have two words or more beside particles (たいいく|の, not たい|いくの).
Record* Worker::LatticeKanaText(Record* records, std::string_view full, int cursor, int token, const Item* parent) {
    constexpr int kMaxChars = 24;
    const SegCosts& t = snapshot.SegCostTable();
    if (records != nullptr && records->user != nullptr && records->user->force) return records;
    const int size = static_cast<int>(full.size());
    if (cursor < 0 || cursor >= size || !HiraRune(RuneAt(full, cursor))) return records;
    // Kana after a verb or an adjective are mostly its ending or an auxiliary (やり|たいこ is やりたい|こと).
    const char before = parent != nullptr && cursor > 0 && parent->start + parent->length == cursor ? At(parent->Code(0), 0) : '\0';
    const bool afterVerb = before == '4' || before == '7';
    // The phrase around the cursor: a run of more kana is no phrase of spaced text.
    const auto kana = [&](int at) { return HiraRune(RuneAt(full, at)) || KataRune(RuneAt(full, at)); };
    int chars = 0;
    int stop = cursor;
    for (; stop < size && chars <= kMaxChars && kana(stop); chars++) stop += CharLen(full, stop);
    for (int p = cursor; p > 0 && chars <= kMaxChars && kana(RuneBefore(full, p)); chars++) p = RuneBefore(full, p);
    if (chars > kMaxChars) return records;
    const KanaTextRows rows{snapshot.KanaText()};
    const std::string_view here = full.substr(static_cast<std::size_t>(cursor));
    const bool layer = !KanaTextAt(here).empty();
    // Neither a lone kana nor kana after a verb starts with another word than the search's, but for a row of the layer.
    if (!layer && (afterVerb || cursor + CharLen(full, cursor) == stop)) return records;
    const ProbeMark mark = MarkProbe();
    Item* const pick = records == nullptr ? nullptr : InsertLateCandidate(full, cursor, token, records);
    latticePick_ = {full.data(), full.size(), cursor, token, records, pick};
    if (pick != nullptr && (pick->start != cursor || pick->length <= 0)) return records;
    // With no pick the search leaves the kana unread.
    const int e0 = cursor + (pick != nullptr ? pick->length : CharLen(full, cursor));
    const Entry* const entry = pick != nullptr && pick->group != nullptr && !pick->group->entries.empty() ? pick->group->entries.front() : nullptr;
    // A word that reads the phrase to its end has no cheaper reading, but a proper noun may be a common one (ほし).
    if (e0 == stop && entry != nullptr && !(entry->field.empty() && Has(entry->gattr, "Nm")) && entry->cls != 'P' && entry->code != "130" && pick->length > CharLen(full, cursor)) return records;
    // A set phrase stands (まいったな of まいったなあ).
    if (entry != nullptr && entry->code.starts_with('9')) return records;
    const std::string pickPart = entry == nullptr ? std::string() : std::string(1, entry->cls ? entry->cls : '?') + std::string(entry->code);
    // A drawn-out word (やーね, はこ～) and one right after a word of the token before (デレデレすな) are read by no row of the
    // layer kana-text.
    const char32_t following = token + 1 < TokenCount() ? text::DecodeRune(Tok(token + 1).text).cp : 0;
    const bool drawn = following == output::kLengthenMark || following == output::kDrawnMark || RuneIn(following, "ー～〜~");
    const bool joined = JoinsBefore(token);
    // Without a row of the layer the lattice finds a better word only over a noun of one kana (つ|ぎは) or an adjective
    // (たい|いくの), so it is built for those alone.
    if (!layer && (entry == nullptr || (!entry->code.starts_with('7') && !(entry->code.starts_with('1') && pick->length == CharLen(full, cursor))))) return records;
    // The edges of the phrase from the first cursor the search asks at, and the tables below, serve its later cursors.
    if (kanaPhrase_ == nullptr) kanaPhrase_ = std::make_shared<KanaTextPhrase>();
    KanaTextPhrase& w = *kanaPhrase_;
    const bool known = w.text == full.data() && w.token == token && w.stop == stop && cursor >= w.start &&
                       w.phrase == full.substr(static_cast<std::size_t>(w.start), static_cast<std::size_t>(stop - w.start));
    if (!known) {
        // No word crosses the end of the phrase (それ、 is not the verb of それて).
        SegWindowFor(full, cursor, stop, token);
        w.edges = std::move(segWindow_->edges);
        segWindow_->edges.clear();
        w.text = full.data();
        w.phrase = full.substr(static_cast<std::size_t>(cursor), static_cast<std::size_t>(stop - cursor));
        w.token = token;
        w.start = cursor;
        w.stop = stop;
    }
    const int start = w.start;
    auto edgesAt = [&](int p) -> const std::vector<SegEdge>& { return w.edges[static_cast<std::size_t>(p - start)]; };
    auto defect = [&](const SegEdge& e) {
        const bool spelled = e.user != nullptr && e.user->kana;
        if (spelled) return false;
        // A particle does not start a phrase; one kana of a longer phrase is no content word, nor a verb with no ending
        // but before に (みに いく).
        const bool lone = e.end - e.from == CharLen(full, e.from) && !(e.from == 0 && e.end == size) && !e.particle && e.word &&
                          (e.conj ? !full.substr(static_cast<std::size_t>(e.end)).starts_with("に") && !full.substr(static_cast<std::size_t>(e.from)).starts_with("し")
                                  : !e.part.empty() && std::string_view(e.from == 0 ? "NGEKCIQ" : "NGEKCI").find(e.part[0]) != std::string_view::npos);
        return lone || KanaDefect(full, e) || (e.particle && e.from == 0);
    };
    // The search's reading is priced without the seams, and so is a noun spelled in kana, whose kana spell particles by
    // chance (すな, おと).
    auto plain = [](const SegEdge& e, int cost) { return cost - e.seam; };
    auto priced = [&](const SegEdge& e, int cost) {
        if (e.user == nullptr || !e.user->kana) return cost;
        return cost - e.seam - (rows.Holds(e.user) && Chars(e.user->key) == 1 ? t[dict::kSegLoneKana] : 0);
    };
    // て and って after a noun of the layer are the ending of a verb (ほして おいて), and a verb of a longer stem from the same
    // kana, or a word of word.over-kana-text (おとおり), stands.
    auto fits = [&](const SegEdge& e) {
        if (!rows.Holds(e.user)) return true;
        const std::string_view next = full.substr(static_cast<std::size_t>(e.end));
        if (dict::StartsWithMember(HDTRANS_CLASS("word.over-kana-text"), full.substr(static_cast<std::size_t>(e.from))) > 0) return false;
        if (drawn || next.starts_with("て") || next.starts_with("って")) return false;
        const auto& others = edgesAt(e.from);
        return std::none_of(others.begin(), others.end(), [&](const SegEdge& v) { return v.conj && v.key > e.key; });
    };
    // A row of the layer kana-text starts a phrase or follows a mark, a particle of one kana, a prenominal or an
    // adjective: after a verb or a noun its kana are mostly the rest of that word (ときたまご is no まご, しらたまこ no たま).
    auto opens = [&](std::string_view word, char kind) {
        if (kind == '2') return dict::InClass(HDTRANS_CLASS("particle.before-kana-text"), word);
        return kind == '0' || kind == '6' || kind == '7' || kind == '8';
    };
    // Before a verb, or one more kana that is no particle, they are the head of another word (おと|すんじゃない, おと|め).
    auto follows = [&](const SegEdge& l, const SegEdge& e) {
        // A verb row that holds the particle (になる, がある) stands after the noun.
        if (rows.Holds(l.user) && !e.particle &&
            (e.conj ? dict::StartsWithMember(HDTRANS_CLASS("particle.kana-text-verb-head"), full.substr(static_cast<std::size_t>(e.from))) == 0
                    : e.end - e.from == CharLen(full, e.from))) {
            return false;
        }
        return !rows.Holds(e.user) || (Chars(e.user->key) > 1 && l.part.size() == 4 && opens(full.substr(static_cast<std::size_t>(l.from), static_cast<std::size_t>(l.end - l.from)), l.part[1]));
    };
    const bool open = (cursor == 0 && !joined) || (parent != nullptr && parent->start + parent->length == cursor &&
                                      opens(full.substr(static_cast<std::size_t>(parent->start), static_cast<std::size_t>(parent->length)), At(parent->Code(0), 0)));
    // By edge, the cheapest steps after it to stop, by any edges (rest), by edges with no defect (clean) and by
    // particles alone (tail); and the fewest words beside particles after it by edges with no defect (words).
    auto& [rest, clean, tail, words] = w.tables;
    if (!known) {
        for (auto& table : w.tables) table.assign(w.edges.size(), {});
    }
    for (int p = stop; !known && p-- > start;) {
        if ((static_cast<unsigned char>(full[static_cast<std::size_t>(p)]) & 0xC0) == 0x80) continue;
        const std::size_t i = static_cast<std::size_t>(p - start);
        const auto& from = w.edges[i];
        for (auto& table : w.tables) table[i].assign(from.size(), kInf);
        for (std::size_t k = 0; k < from.size(); k++) {
            const SegEdge& e = from[k];
            if (e.end > stop || e.end <= p) continue;
            if (e.end == stop) {
                rest[i][k] = clean[i][k] = tail[i][k] = words[i][k] = 0;
                continue;
            }
            const std::size_t j = static_cast<std::size_t>(e.end - start);
            for (std::size_t m = 0; m < rest[j].size(); m++) {
                if (rest[j][m] >= kInf) continue;
                const SegEdge& r = w.edges[j][m];
                const int step = Step(t, full, edgesAt, e, r);
                if (step >= kInf) continue;
                rest[i][k] = std::min(rest[i][k], plain(r, step) + rest[j][m]);
                if (defect(r) || clean[j][m] >= kInf || !follows(e, r) || !fits(r)) continue;
                clean[i][k] = std::min(clean[i][k], priced(r, step) + clean[j][m]);
                words[i][k] = std::min(words[i][k], words[j][m] + (r.particle ? 0 : 1));
                if (r.particle && tail[j][m] < kInf) tail[i][k] = std::min(tail[i][k], priced(r, step) + tail[j][m]);
            }
        }
    }
    const std::size_t at = static_cast<std::size_t>(cursor - start);
    const auto& first = w.edges[at];
    if (rest[at].size() != first.size()) return records;
    int record = kInf, sameEnd = kInf, count = kInf;
    bool sound = false;  // a reading from the pick with no defect
    for (std::size_t k = 0; k < first.size(); k++) {
        const SegEdge& e = first[k];
        if (rest[at][k] >= kInf || e.end != e0) continue;
        sameEnd = std::min(sameEnd, plain(e, e.cost) + rest[at][k]);
        if (!e.word || e.part != pickPart) continue;
        record = std::min(record, plain(e, e.cost) + rest[at][k]);
        if (clean[at][k] >= kInf || defect(e)) continue;
        sound = true;
        count = std::min(count, words[at][k] + (e.particle ? 0 : 1));
    }
    // The pick runs on past the edges of its row (にぎやか with its に), or a kana no word reads.
    if (record >= kInf && entry != nullptr && !(entry->field.empty() && Has(entry->gattr, "Nm"))) return records;
    if (record >= kInf) record = sameEnd;
    // An adjective of three kana or more and its noun are a phrase (たのしい|こと); a shorter one may be a piece (たい|いんの).
    const bool phrase = pickPart.size() > 1 && pickPart[1] == '7' && Chars(full.substr(static_cast<std::size_t>(cursor), static_cast<std::size_t>(e0 - cursor))) >= 3;
    const SegEdge* lead = nullptr;
    int best = kInf;
    for (std::size_t k = 0; k < first.size(); k++) {
        const SegEdge& e = first[k];
        if (clean[at][k] >= kInf || defect(e) || e.part.size() != 4 || (rows.Holds(e.user) ? !open || !fits(e) : afterVerb)) continue;
        // A particle is no word to lead with, a verb or adjective of one kana before its ending spells too many words by
        // chance, and a noun of one kana (て, め) starts the phrase before a case particle.
        if (e.part[1] == '2' || (e.conj && e.key == CharLen(full, e.from))) continue;
        if (rows.Holds(e.user) && Chars(e.user->key) == 1 &&
            (cursor != 0 || dict::StartsWithMember(HDTRANS_CLASS("particle.after-one-kana-noun"), full.substr(static_cast<std::size_t>(e.end))) == 0)) {
            continue;
        }
        // 会いに is the verb: the search reads a noun spelled as a continuative before に by its own order.
        if (e.user == nullptr && e.part[1] == '1' && full.substr(static_cast<std::size_t>(e.end)).starts_with("に") &&
            std::any_of(first.begin(), first.end(), [&](const SegEdge& v) { return v.conj && v.end == e.end; })) {
            continue;
        }
        // あいて いる is the て form of a verb.
        if (rows.Holds(e.user) && e.end == stop && e.user->key.ends_with("て")) continue;
        int cost = priced(e, e.cost) + clean[at][k];
        if (sound) {
            if (e.part[1] != '1' || tail[at][k] >= kInf || CharLen(full, e.from) >= e.end - e.from || pickPart.size() < 2 || pickPart[1] == '0' || phrase) continue;
            cost = priced(e, e.cost) + tail[at][k];
            if (cost > record || (count < 2 && !(cost < record && rows.Holds(e.user)))) continue;
        } else if (cost > record - (e.conj ? t[dict::kSegWord] : 0) || (cost == record && (e.user == nullptr || !e.user->kana))) {
            continue;
        }
        if (cost < best || (cost == best && e.end > lead->end)) {
            best = cost;
            lead = &e;
        }
    }
    // The cheapest reading decides only where it starts with a noun, an adjectival noun, a verb or an adjective, and no name.
    if (lead != nullptr && (std::string_view("1478").find(lead->part[1]) == std::string_view::npos || NameEdge(*lead))) return records;
    if (lead == nullptr || (pick != nullptr && lead->end == e0 && lead->part == pickPart)) return records;
    const int key = lead->key, leadEnd = lead->end;
    const char kind = lead->part[1];
    const dict::UserEntry* const user = lead->user;
    if (rows.Holds(user)) {
        // A row of the layer kana-text, which the lookup does not return.
        Record* r = NewRecord();
        r->source = user->key;
        r->target.assign(user->target);
        r->partCode = user->codes->partText;
        r->semantic = user->codes->sem.Text();
        r->attr.assign(user->codes->gram.Text());
        r->dictCode = user->codes->dict.Text();
        r->user = user;
        r->child = records;
        latticePick_ = {};
        segDecided_.emplace_back(cursor, leadEnd);
        return r;
    }
    auto leads = [&](const Record* r) { return static_cast<int>(r->source.size()) == key && (r->user != nullptr) == (user != nullptr) && r->partCode.size() == 4 && r->partCode[1] == kind; };
    // The search reads the word as the lattice does.
    const ProbeMark copied = MarkProbe();
    Record* copies = nullptr;
    Record** copyTail = &copies;
    for (const Record* r = records; r != nullptr; r = r->child) {
        if (!leads(r)) continue;
        Record* c = NewRecord();
        *c = *r;
        c->child = nullptr;
        *copyTail = c;
        copyTail = &c->child;
    }
    const Item* v = copies == nullptr ? nullptr : InsertLateCandidate(full, cursor, token, copies);
    const bool same = v != nullptr && v->start == cursor && cursor + v->length == leadEnd;
    RewindProbe(copied);
    if (!same) return records;
    Record* front = nullptr;
    Record* back = nullptr;
    Record** frontTail = &front;
    Record** backTail = &back;
    for (Record* r = records; r != nullptr;) {
        Record* next = r->child;
        r->child = nullptr;
        Record**& into = leads(r) ? frontTail : backTail;
        *into = r;
        into = &r->child;
        r = next;
    }
    *frontTail = back;
    latticePick_ = {};
    RewindProbe(mark);
    segDecided_.emplace_back(cursor, leadEnd);
    return front;
}

namespace {

std::string_view Between(std::string_view s, int from, int to) {
    return s.substr(static_cast<std::size_t>(from), static_cast<std::size_t>(to - from));
}

// Whether r is a letter of a word: a kana, a kanji or a Latin letter.
bool WordRune(char32_t r) { return HiraRune(r) || KataRune(r) || KanjiRune(r) || LatinRune(r); }

// Whether the kana at p draws out or changes the one before it: no word ends before it.
bool DrawnKanaAt(std::string_view s, int p) {
    return p < static_cast<int>(s.size()) && dict::StartsWithMember(HDTRANS_CLASS("kana.drawn-out"), From(s, p)) > 0;
}

// Whether a suffix of persons starts at p.
bool HonorificAt(std::string_view s, int p) { return dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), From(s, p)) > 0; }

// Whether word is a form of する or くる (した, きた), groups 1 and 2 of PrefixForm; with starts, whether it starts with a
// form of する of two kana.
bool IrregularForm(std::string_view word, bool starts) {
    for (int branch = 0; branch < kConjugationBranches; branch++) {
        const std::string_view form = PrefixForm(50 + branch);
        if (word == form || word == PrefixForm(100 + branch) || (starts && Chars(form) > 1 && word.starts_with(form))) return true;
    }
    return false;
}

// Whether word is one of two kana or more said twice (くるくる, もふもふ).
bool Doubled(std::string_view word) {
    return Chars(word) >= 4 && word.size() % 2 == 0 && word.substr(0, word.size() / 2) == word.substr(word.size() / 2);
}

// Whether word ends in a て form (食べて, 飲んで, 泳いで; not 食べることで).
bool EndsInTe(std::string_view word) { return word.ends_with("て") || word.ends_with("んで") || word.ends_with("いで"); }

// Whether text, the rest of its token before the token next, starts with a member of the class ending.asked, whose | stands
// for the end of the sentence.
bool Asked(std::string_view text, std::string_view next) {
    int end = 0;
    for (int k = 0; k < 6 && end < static_cast<int>(text.size()) && WordRune(RuneAt(text, end)); k++) end += CharLen(text, end);
    const std::string_view mark = FirstChar(end < static_cast<int>(text.size()) ? From(text, end) : next);
    const bool ends = mark.empty() || Has("。．！？!?」』）)", mark);
    return dict::StartsWithMember(HDTRANS_CLASS("ending.asked"), std::string(Between(text, 0, end)) + std::string(ends ? std::string_view("|") : mark)) > 0;
}

// Whether the と at p is that of ておる after the stem of a verb, said と (投げ|とん, 座っ|とん; not 鳥が|とん).
bool TeoruAt(std::string_view s, int p) {
    return p > 0 && From(s, p).starts_with(kJaTo) &&
           (KanjiRune(RuneAt(s, RuneBefore(s, p))) || Has("いきぎしじちびみりえけげせぜねべめれっ", LastChar(Between(s, 0, p))));
}

// Whether the piece i of the reading of s is one character that the words around it left over: a hiragana, or a
// kanji before its okurigana, that no row reads; or a hiragana read as a word of its own that is no particle. Not a
// form of する; an honorific prefix before a word; an auxiliary verb after a verb in て (食べて|み|たい); an interjection, a
// final particle or a drawn vowel that closes a phrase, or a final particle before another; the ん of んだ; the plural
// ら of a noun or a pronoun. next: the token after s, "" for none.
bool LeftOver(std::string_view s, const std::vector<SegPiece>& pieces, std::size_t i, std::string_view next) {
    const SegPiece& x = pieces[i];
    if (x.end - x.start != CharLen(s, x.start)) return false;
    const std::string_view span = Between(s, x.start, x.end);
    const char32_t r = RuneAt(s, x.start), then = RuneAt(s, x.end);
    const SegPiece* const before = i > 0 ? &pieces[i - 1] : nullptr;
    const SegPiece* const after = i + 1 < pieces.size() ? &pieces[i + 1] : nullptr;
    const std::string_view stem = before != nullptr ? Between(s, before->start, before->end) : std::string_view(), more = From(s, x.end);
    const bool explains = (x.entry == nullptr || x.tag == 'Q') && dict::StartsWithMember(HDTRANS_CLASS("ending.explanatory-n"), From(s, x.start)) > 0 &&
                          dict::StartsWithMember(HDTRANS_CLASS("ending.no-explanatory-n"), From(s, x.start)) == 0;
    // The ば or ぞ of a set phrase (叶うことなら|ば, 冗談じゃない|ぞ).
    if (before != nullptr && (before->kind == '9' || (before->kind == '0' && before->tag == 'E')) && (span == "ば" || span == "ぞ")) return false;
    // An honorific before a word, not the ご of すごい (す|ご|いわく, なす|ご|いとこ).
    const bool prefix = after != nullptr && after->entry != nullptr && after->tag != 'P' && FindHonorificPrefix(span) != -1 &&
                        dict::EndsWithMember(HDTRANS_CLASS("kana.no-honorific"), Between(s, 0, x.end)) == 0;
    const bool closes = then == U'っ' || !WordRune(then);
    if (x.entry == nullptr) {
        if (!HiraRune(r)) return KanjiRune(r) && HiraRune(then);
        return !prefix && (!closes || dict::EndsWithMember(HDTRANS_CLASS("ending.drawn-particle"), Between(s, 0, x.end)) == 0);
    }
    if (!HiraRune(r) || x.tag == 'P' || (prefix && after->kind != '4')) return false;
    if (r == U'っ' && Doubled(stem)) return false;
    if (x.kind == '4') {
        if (span == kJaShi) return false;
        if (after == nullptr || after->entry == nullptr) return true;
        // The stem of a verb before ない, たい, はしない or すぎる (もう|み|ない, 早く|ね|たい): no okurigana (言|い|たい), no み of みたい
        // after a word it likens (これ|か|みたい, 嫌な感じになる|みたいの, 「やれ！」|みたいな; not 海が|み|たい), no い after a ても
        // (締めても|いない), nor き, which ない never follows (で|き|ない).
        const bool tai = after->kind == '7' && Has("た", FirstChar(more));
        const bool nai = after->kind == '7' && Has("な", FirstChar(more)) && span != "き" && !(span == kJaI && (stem.ends_with("ても") || stem.ends_with("でも")));
        const bool object = before == nullptr ? !Has("のなにでだ", FirstChar(From(more, static_cast<long>(kJaTai.size()))))
                                              : before->kind == '3' || (before->tag == 'P' && dict::EndsWithMember(HDTRANS_CLASS("particle.before-verb"), stem) > 0);
        const bool okurigana = before != nullptr && KanjiRune(RuneAt(s, RuneBefore(s, x.start)));
        if (!okurigana && ((tai && (span != "み" || object)) || nai || more.starts_with("はしな") || more.starts_with(kJaSugi))) return false;
        return !(before != nullptr && before->kind == '4' && EndsInTe(stem) && dict::InClass(HDTRANS_CLASS("aux.te-start"), span));
    }
    // No ん follows a だ but that of a past (もう飲んだ|ん？, not そうだ|ん).
    const bool copula = span == "ん" && stem.ends_with("だ") && before->kind != '4';
    if (x.kind == '7' || (closes && x.tag == 'Q' && !copula)) return false;
    if ((closes || !HiraRune(then)) && !copula && dict::InClass(HDTRANS_CLASS("kana.phrase-end"), span)) return false;
    if (x.entry->code == "111" && before != nullptr && before->kind == '1' && Chars(stem) > 1) {
        const bool pronoun = before->tag == 'I' && At(before->entry->code, 1) == '2' && Chars(stem) > 2;  // おまえ|ら, not こち|ら
        if (!AllHiragana(stem) || pronoun) return false;
    }
    if (before == nullptr || after == nullptr || (after->tag != 'P' && !explains)) return true;
    if (dict::InClass(HDTRANS_CLASS("particle.final-after-past"), span)) return false;
    // The question of an adjective in な (好きな|ん|か。, 無理な|ん|かもしれない; not 自由|なんかいらない, こう|なんかね), as そう takes
    // no なんか.
    const bool adjective = (before->kind == '8' || before->kind == '0') && stem.ends_with("な") && dict::StartsWithMember(HDTRANS_CLASS("adverb.before-filler"), stem) == 0;
    if (then == U'か' && (stem.ends_with("そうな") || (adjective && Asked(more, next)))) return false;
    // The ん after a って that quotes a plain form (出た|って|んだ, いくって|んの), not that of a て form (くって|んだ, its ending って).
    if (stem.ends_with(kJaTte) && (explains || then == U'の')) {
        const std::string_view said = stem.substr(0, stem.size() - kJaTte.size());
        if (said.empty() ? i > 1 && Chars(Between(s, pieces[i - 2].start, pieces[i - 2].end)) > 1
                         : before->kind == '4' && static_cast<int>(said.size()) > before->key && Has("うくぐすつぬぶむるただ", LastChar(said))) {
            return false;
        }
    }
    if (!explains) return true;
    // The explanatory ん after a predicate: its dictionary form or an adjective in い; the かな of a question (どうするかな|んです)
    // or a な before a denied か (ユニークな|んかじゃない) or なら (好きな|んなら), as one word holds なんです; a past or a て form but for the
    // した|んで, した|んだ and して|んだ of one word.
    const std::string_view end = LastChar(stem);
    const bool predicate = before->kind == '4' || before->kind == '7';
    if (Has("うくぐすつぬぶむるえ", end) || (before->kind == '7' && end == "い") || stem.ends_with("んかった")) return false;
    if (end == kJaTo && TeoruAt(s, RuneBefore(s, before->end))) return false;
    if (end == "な") {
        const bool asks = stem.ends_with("かな") && (predicate || before->kind == '2' || before->kind == '3');
        return then != U'か' && !more.starts_with("なら") && !asks;
    }
    if (!predicate || !Has("ただてで", end)) return true;
    return then == U'だ' || more.starts_with("です") || more.starts_with("でし") || (then == U'で' && !EndsInTe(stem));
}

// A person or place name: a proper noun, or a reading of the name layer. NameEdge takes the verbs of the class digit 3
// for names too.
bool ProperEdge(const SegEdge& e) { return (e.part.size() == 4 && e.part[1] == '1' && e.part[2] == '3') || (e.user != nullptr && e.user->nameLayer); }

// Whether e is of one of kinds, the second characters of part codes.
bool KindOf(const SegEdge& e, std::string_view kinds) { return e.part.size() == 4 && kinds.find(e.part[1]) != std::string_view::npos; }

// The words [first, last] of the search's reading of s, read again (ReadLeftOvers): the edges of the lattice from the
// start of the first to the end of the last, and the cheapest path through them.
struct Reread {
    const SegCosts& costs;
    std::string_view s;
    const std::vector<SegPiece>& pieces;
    std::size_t first, last;
    int from, to;
    std::vector<std::vector<SegEdge>> edges;  // by offset from from
    std::vector<const SegEdge*> path;

    const std::vector<SegEdge>& Ways(int p) const { return edges[static_cast<std::size_t>(p - from)]; }
    std::string_view Text(const SegEdge& e) const { return Between(s, e.from, e.end); }
    std::string_view Text(const SegPiece& x) const { return Between(s, x.start, x.end); }
    bool Left(std::size_t i) const { return i < pieces.size() && pieces[i].left; }
};

// Two readings between two cuts they share: the words [i0, i1] of the search and [j0, j1] of the path.
struct Stretch {
    std::size_t i0, i1, j0, j1;
};

// Adds e to the edges at its place, or keeps the cheaper of e and the edge there that Step and the costs cannot tell
// from it: the same end, part of speech and kind of edge.
void AddWay(std::vector<SegEdge>& ways, SegEdge e) {
    for (SegEdge& x : ways) {
        if (x.end != e.end || x.word != e.word || x.particle != e.particle || x.stem != e.stem || x.conj != e.conj || x.aux != e.aux ||
            x.prefix != e.prefix || x.part.substr(0, 3) != e.part.substr(0, 3)) {
            continue;
        }
        if (e.cost < x.cost) x = std::move(e);
        return;
    }
    ways.push_back(std::move(e));
}

// The index of the piece of all that starts at p, all.size() for none.
std::size_t PieceAt(const std::vector<SegPiece>& all, int p) {
    const auto at = std::lower_bound(all.begin(), all.end(), p, [](const SegPiece& x, int start) { return x.start < start; });
    return at != all.end() && at->start == p ? static_cast<std::size_t>(at - all.begin()) : all.size();
}

// Puts the edges found at p into the window, and an honorific お, ご or 御 as the prefix of the word after it.
void AddWays(Reread& w, int p, std::vector<SegEdge>& found) {
    const std::string_view s = w.s;
    std::vector<SegEdge>& ways = w.edges[static_cast<std::size_t>(p - w.from)];
    const int one = CharLen(s, p);
    const std::size_t k = PieceAt(w.pieces, p);
    for (SegEdge& e : found) {
        if (e.end > w.to || (e.word && !KanjiRune(RuneAt(s, RuneBefore(s, e.end))) && DrawnKanaAt(s, e.end))) continue;
        if (e.word && p > w.from && DrawnKanaAt(s, p)) continue;
        // A noun and its particle that the search read stand for the one row of both (の|時|に, not の|時に).
        if (KindOf(e, "2") && KanjiRune(RuneAt(s, p)) && k <= w.last && !w.Left(k) && w.pieces[k].kind == '1' && w.pieces[k].end < e.end) continue;
        // A mark and the particle after it are two words here (”|と).
        if (e.word && e.end - p > one && p > 0 && text::IsPunct(RuneAt(s, p))) continue;
        // A noun in kana spelled as a form of する or くる (した 혀, きた 북) stands after の only (彼の|した, not 共に|した),
        // and one that only starts as a form (してい) not after a kanji (解決|して|いこう).
        const bool noun = e.word && KindOf(e, "1");
        if (noun && p > 0 && !Between(s, 0, p).ends_with("の") && IrregularForm(w.Text(e), KanjiRune(RuneAt(s, RuneBefore(s, p))))) continue;
        // One hiragana is as rare a verb or interjection as it is a noun; する and a verb before に are common.
        if (e.word && e.end - p == one && !e.particle && HiraRune(RuneAt(s, p)) && e.end < static_cast<int>(s.size()) &&
            (e.conj ? w.Text(e) != kJaShi && RuneAt(s, e.end) != U'に' : e.part.starts_with('Q'))) {
            e.cost += w.costs[dict::kSegLoneKana];
        }
        AddWay(ways, std::move(e));
    }
    // お starts no noun of three kana or more that the search read there with nothing left over after it (おかん|から, not
    // お|かんから; but お|うどん, not おうど|ん).
    if (k <= w.last && !w.Left(k) && !w.Left(k + 1) && w.pieces[k].kind == '1' && Chars(w.Text(w.pieces[k])) > 2) return;
    if (p + one >= w.to || FindHonorificPrefix(Between(s, p, p + one)) == -1 || DrawnKanaAt(s, p + one)) return;
    SegEdge e(p + one, w.costs[dict::kSegPrefix]);
    e.word = e.prefix = true;
    e.from = p;
    e.key = one;
    ways.push_back(std::move(e));
}

// Whether r never stands after the word stem, whose kind of word is kind: the second character of its part code, 0 for
// text no row reads, a bare stem or a set phrase (ほかに); no word at the start of a text. name: stem is a name.
bool Apart(const Reread& w, std::string_view stem, char kind, bool name, const SegEdge& r) {
    const std::string_view taken = w.Text(r);
    // A verb in its dictionary form or past stands before no other verb in kana (負けるか|って, not 負ける|かってんの), nor
    // does the final particle よ (かっこよさ|がる).
    const bool closed = (kind == '4' && taken != stem && Has("うくぐすつぬぶむるただ", LastChar(stem))) || (kind == '2' && stem == "よ");
    if (closed && r.conj && KindOf(r, "4") && AllHiragana(taken)) return true;
    // Nor a noun that the final particles spell there before the end (張った|かんな！, but こういうかんなが).
    if (closed && !WordRune(RuneAt(w.s, r.end)) && dict::InClass(HDTRANS_CLASS("word.final-particles"), taken)) return true;
    // Nor a particle but の after a prenominal (そんな|やつ, not そんな|や), なんか after the stem of an adjective in な (大丈夫な|ん|か),
    // a っ after a particle and before a word (なんだった, not なんだ|っ|た), or a verb of saying after a くって (短く|っていう).
    if (r.particle && ((kind == '0' && taken != "の") || (taken == "なんか" && (kind == '8' || kind == '9' || (kind == '4' && !Has("うくぐすつぬぶむるただてで", LastChar(stem))))))) return true;
    const bool open = WordRune(RuneAt(w.s, r.end));
    if (kind == '2' && open && taken.ends_with("っ") && Chars(taken) <= 2 && !r.conj) return true;
    // One particle but の after the attributive な (みたいな|もの, not みたいな|も|のって); the emphatic な after a particle or a name
    // and before a word (は|なす, not は|な|す); a particle of verbs after a noun (が|まずい, not がま|ず).
    if (r.particle && kind == '8' && stem.ends_with("な") && Chars(taken) == 1 && taken != "の") return true;
    if (r.particle && taken == kJaNa && open && !Has("のん", FirstChar(From(w.s, r.end))) && (kind == '2' || name)) return true;
    if (kind == '1' && dict::InClass(HDTRANS_CLASS("particle.after-verb"), taken)) return true;
    // A particle drawn by a っ after a noun is no interjection (文字は|っ, not 文字|はっ).
    if (kind == '1' && r.seam > 0 && taken.ends_with("っ") && Chars(taken) == 2) return true;
    if (kind == '7' && stem.ends_with("くって") && dict::StartsWithMember(HDTRANS_CLASS("follower.quoting-verb"), From(w.s, r.from)) > 0) return true;
    // The auxiliary たい stands after a verb (not い|みたい); らしい after its る is its ending (入ってるらしい|んです).
    const bool auxiliary = r.part.starts_with("H7") && dict::StartsWithMember(HDTRANS_CLASS("aux.stem-only"), taken) > 0;
    if (auxiliary && (stem.empty() || (kind != '4' && kind != '\0'))) return true;
    if (r.part.starts_with("H7") && taken.starts_with("らし") && kind == '4' && stem.ends_with("る")) return true;
    // After a predicate the kana of a particle and one more particle are no other word (薄すぎる|から|さ, いい|かな|って).
    if ((kind != '4' && kind != '7') || r.particle || r.seam <= 0) return false;
    const std::vector<SegEdge>& ways = w.Ways(r.from);
    return std::any_of(ways.begin(), ways.end(), [&](const SegEdge& e) {
        if (!e.particle || e.end >= r.end || Chars(w.Text(e)) < 2) return false;
        const std::string_view more = Between(w.s, e.end, r.end);
        return more == kJaTte || dict::InClass(HDTRANS_CLASS("particle.final-after-past"), more);
    });
}

// What r costs after l.
int Pair(const Reread& w, const SegEdge& l, const SegEdge& r) {
    const std::string_view s = w.s;
    if (l.prefix) return r.word && KindOf(r, "1478") && !(r.end - r.from == CharLen(s, r.from) && HiraRune(RuneAt(s, r.from))) ? r.cost : kInf;
    const std::string_view stem = w.Text(l);
    // なんか stands after no bare stem (好きな|ん|か).
    if (l.stem && w.Text(r) == "なんか") return kInf;
    // A う that no word starts with after a も is that of もう (いうか|もう, not いうかも|う).
    if ((r.stem || !r.word) && stem.ends_with("も") && w.Text(r) == "う") return kInf;
    const bool known = l.part.size() == 4 && (l.conj || !KindOf(l, "47")) && !l.part.starts_with("C0");
    if (Apart(w, stem, l.particle ? '2' : known ? l.part[1] : '\0', ProperEdge(l), r)) return kInf;
    const int step = Step(w.costs, s, [&](int p) -> const std::vector<SegEdge>& { return w.Ways(p); }, l, r);
    // After て the auxiliary at the start of a longer word is as cheap a piece of it as it is a word of its own
    // (来て|いきなり, not 来て|いき|なり).
    if (!l.conj || r.aux || r.seam <= 0 || step >= kInf || Chars(stem) < 2 || !EndsInTe(stem)) return step;
    const std::vector<SegEdge>& ways = w.Ways(r.from);
    const bool starts = std::any_of(ways.begin(), ways.end(), [&](const SegEdge& e) { return e.aux && e.end < r.end; });
    return starts ? step - std::min(r.seam, w.costs[dict::kSegWord] - w.costs[dict::kSegTeChain]) : step;
}

// Whether the word e is whole: a dictionary word with its ending, no short name.
bool Whole(std::string_view s, const SegEdge& e) {
    if (e.prefix || e.particle) return true;
    if (!e.word || e.stem) return false;
    const std::string_view span = Between(s, e.from, e.end);
    const bool verb = e.conj && KindOf(e, "4");
    if (verb && dict::EndsWithMember(HDTRANS_CLASS("ending.unfinished"), span) > 0) return false;
    // The old negative past in なんだ is as often a noun or an adjective in な and the copula (話しかた|なんだ, 得|なんだ).
    const std::string_view negative = verb ? Conjugation(e.part[3] - '0', 8) : std::string_view(), after = From(span, e.key);
    if (verb && after.starts_with(negative) && From(after, static_cast<int>(negative.size())).starts_with("なんだ")) return false;
    // だ stands after no negative in ん: it is the んだ of a verb in る (伝わ|んだけど).
    if (verb && span.ends_with("ん") && RuneAt(s, e.end) == U'だ') return false;
    if (!AllHiragana(span)) return true;
    if (e.conj && KindOf(e, "7") && Chars(span) == 1) return false;
    // A contracted negative in ん whose stem and kana of the あ row are under four kana is as often a piece of a name
    // (かわ|さん) or the ねん of dialect.
    if (verb) {
        const int stem = Chars(span) - Chars(after) + Chars(negative);
        if (stem < 4 && after.starts_with(negative) && From(after, static_cast<int>(negative.size())).starts_with("ん")) return false;
    }
    return Chars(span) >= 4 || !ProperEdge(e);
}

// Whether a stands before b, two edges of one place whose paths cost the same; l is the word before them.
bool Before(const Reread& w, const SegEdge& a, const SegEdge& b, const SegEdge* l) {
    // ちゃん and other suffixes of persons after a noun in kana (おじ|ちゃん|と, not おじ|ちゃんと).
    if (l != nullptr && l->part.starts_with("N11") && AllHiragana(w.Text(*l))) {
        auto title = [&](const SegEdge& e) { return !e.conj && dict::InClass(HDTRANS_CLASS("honorific.name"), w.Text(e)); };
        if (title(a) != title(b)) return title(a);
    }
    // Of two rows of one length the word the search read there (一緒|だと|もっと, not 一緒だと|もっと), but a verb takes its
    // ending (生きて|く).
    auto kept = [&](const SegEdge& e) {
        const std::size_t k = PieceAt(w.pieces, e.from);
        return k < w.pieces.size() && w.pieces[k].entry != nullptr && w.pieces[k].end == e.end && KindOf(e, std::string_view(&w.pieces[k].kind, 1));
    };
    if (a.key == b.key && !KindOf(a, "4") && !KindOf(b, "4") && kept(a) != kept(b)) return kept(a);
    // The longest word, as the search does (過ごしても).
    return a.end != b.end ? a.end > b.end : a.key > b.key;
}

// The cheapest path through the window; of paths that cost the same, the one with fewer words that are not whole, and
// of those the one with the first word that Before puts first.
void FindPath(Reread& w) {
    constexpr std::int64_t kUnit = 1 << 20, kNoPath = std::numeric_limits<std::int64_t>::max();
    // rest[p][k], next[p][k]: the cheapest steps from the end of the edge k at p to the end of the window, and their first.
    std::vector<std::vector<std::int64_t>> rest(w.edges.size());
    std::vector<std::vector<int>> next(w.edges.size());
    std::vector<std::vector<char>> broken(w.edges.size());
    auto choose = [&](int p, const SegEdge* l) {
        const std::size_t j = static_cast<std::size_t>(p - w.from);
        const std::vector<SegEdge>& ways = w.edges[j];
        std::pair<std::int64_t, int> best{kNoPath, -1};
        for (std::size_t m = 0; m < ways.size(); m++) {
            if (rest[j][m] >= kNoPath) continue;
            const int step = l != nullptr ? Pair(w, *l, ways[m]) : ways[m].cost;
            if (step >= kInf) continue;
            const std::int64_t total = step * kUnit + broken[j][m] + rest[j][m];
            const bool tie = total == best.first && Before(w, ways[m], ways[static_cast<std::size_t>(best.second)], l);
            if (total < best.first || tie) best = {total, static_cast<int>(m)};
        }
        return best;
    };
    for (int p = w.to; p-- > w.from;) {
        const std::size_t i = static_cast<std::size_t>(p - w.from);
        for (const SegEdge& e : w.edges[i]) {
            const std::pair<std::int64_t, int> after = e.end == w.to ? std::pair<std::int64_t, int>{0, -1} : choose(e.end, &e);
            rest[i].push_back(after.first);
            next[i].push_back(after.second);
            broken[i].push_back(Whole(w.s, e) ? 0 : 1);
        }
    }
    int at = choose(w.from, nullptr).second;
    for (int p = w.from; at >= 0;) {
        const SegEdge& e = w.Ways(p)[static_cast<std::size_t>(at)];
        w.path.push_back(&e);
        at = next[static_cast<std::size_t>(p - w.from)][static_cast<std::size_t>(at)];
        p = e.end;
    }
}

// The search's word x as an edge: the one of the lattice that reads it, else its own cost.
SegEdge EdgeOf(const Reread& w, const SegPiece& x) {
    const SegEdge* same = nullptr;
    bool exact = false;
    for (const SegEdge& e : w.Ways(x.start)) {
        if (e.end != x.end || (x.entry == nullptr ? !e.prefix : !e.word || e.prefix || !KindOf(e, std::string_view(&x.kind, 1)))) continue;
        const bool code = x.entry != nullptr && e.part[0] == x.tag && e.part.substr(1) == x.entry->code;
        if (same == nullptr || (code && !exact) || (code == exact && e.cost < same->cost)) same = &e, exact = code;
    }
    if (same != nullptr) return *same;
    const dict::UserEntry* const row = x.entry != nullptr ? x.entry->user : nullptr;
    SegEdge e(x.end, x.entry == nullptr ? UnreadCost(w.costs, w.Text(x), nullptr)
                                        : WordCost(w.costs, w.s, x.start, x.end, x.tag, row != nullptr && row->nameLayer, row != nullptr && row->kana,
                                                   x.tag == 'N' && x.entry->code == "130", nullptr));
    e.from = x.start;
    e.word = x.entry != nullptr;
    e.particle = x.tag == 'P' && AllHiragana(w.Text(x));
    e.conj = x.kind == '4' || x.kind == '7';
    return e;
}

// Whether a word of two characters or more that starts before from ends at p.
bool EndsAt(const Reread& w, int p, int from) {
    for (int q = RuneBefore(w.s, from); q >= w.from && from - q <= 12; q = RuneBefore(w.s, q)) {
        const std::vector<SegEdge>& ways = w.Ways(q);
        if (std::any_of(ways.begin(), ways.end(), [p](const SegEdge& v) { return v.word && !v.particle && v.end == p; })) return true;
        if (q == 0) break;
    }
    return false;
}

// Whether the word m of the path breaks the word of the search that it starts in, which is right as it stands.
bool Breaks(const Reread& w, const Stretch& x, std::size_t m) {
    const std::string_view s = w.s;
    const SegEdge& e = *w.path[m];
    std::size_t k = x.i0;
    while (w.pieces[k].end <= e.from) k++;
    const SegPiece& p = w.pieces[k];
    if (p.entry == nullptr) return false;
    const std::string_view word = w.Text(p), tail = From(s, p.end), code = p.entry->code;
    const bool inside = e.from > p.start, cut = inside || e.end < p.end, kana = AllHiragana(w.Text(e)), noun = e.part.starts_with("N1");
    // です or ます before the け of a けど that the line cut off, and だけ after its noun (これだけ).
    if (inside && tail == "け" && (word.ends_with("です") || word.ends_with("ます"))) return true;
    if (inside && word.ends_with(kJaDake) && p.end - e.from == CharLen(s, e.from)) return true;
    // The particle of two kana or more that e ends in, where a longer word reads the kana e starts with (細かい|とこ|まで, not
    // こま|で).
    std::size_t q = k;
    while (w.pieces[q].end < e.end) q++;
    if (w.pieces[q].tag == 'P' && e.end < w.pieces[q].end && w.pieces[q].start > e.from && noun && kana && Chars(w.Text(e)) == 2 &&
        EndsAt(w, w.pieces[q].start, e.from)) {
        return true;
    }
    // A particle of two kana or more, or a prenominal, for a verb or an adjective one kana longer (から|め, not からめ; この|め).
    const bool longer = e.conj && !inside && e.end > p.end && Chars(Between(s, p.end, e.end)) == 1;
    if (longer && ((p.tag == 'P' && Chars(word) > 1) || (p.tag == 'E' && p.kind == '0'))) return true;
    // A case particle and the verb after it for one verb of both (こと|は|やって, not はやって).
    if (e.conj && !inside && kana && Has("はがをも", word) && Chars(word) == 1 && k > 0 && w.pieces[k - 1].kind == '1' && !w.Left(k + 1) &&
        w.pieces[k + 1].kind == '4' && e.end == w.pieces[k + 1].end) {
        return true;
    }
    // An adjective between two of its kanji (幅広|め).
    if (p.kind == '7' && inside && KanjiRune(RuneAt(s, e.from)) && KanjiRune(RuneAt(s, RuneBefore(s, e.from)))) return true;
    // A set phrase before the one at its end (越したことはない|んだから, not 越した|ことはないんだから).
    if (p.kind == '9' && inside && e.conj && e.part.starts_with('E')) return true;
    // An indefinite pronoun: 誰か and its か for a word of under four kana, a verb of under three (何か|るい; but 何|かまぼこ,
    // 何|かけて).
    const std::size_t asks = word.ends_with("か") ? dict::StartsWithMember(HDTRANS_CLASS("word.wh-ask"), word) : 0;
    if (asks > 0 && asks + 3 == word.size()) return inside ? Chars(w.Text(e)) < (e.conj && KindOf(e, "4") ? 3 : 4) : cut && p.end - e.end != 3;
    // A particle before the quoting って (とか|って), or for an honorific prefix (風の|ごとく) or a call of its last kana
    // (ですねえ|っと, not ですね|えっ|と).
    if (p.tag == 'P') return (inside && (e.prefix || w.Text(e).ends_with("っ"))) || (cut && Chars(word) > 1 && tail.starts_with(kJaTte));
    // A prenominal that nothing left over touches.
    const bool free = !w.Left(k + 1) && (k == 0 || !w.Left(k - 1));
    if (p.kind == '0') return p.tag == 'C' && cut && free;
    // An adverb or interjection that nothing left over touches, or its last あ (じゃあ|X, not じゃ|あX).
    if (p.kind == '3' && cut && (free || (inside && word.ends_with("あ") && e.from == RuneBefore(s, p.end)))) return true;
    // The で of an adverb for a verb (何で|なろう, not 何|でなろう).
    if (p.kind == '3' && free && word.ends_with(kJaDe) && KindOf(*w.path[std::min(m + 1, x.j1)], "4") && e.end == p.end - static_cast<int>(kJaDe.size())) return true;
    // The そう of an adjective (平気そうな|んだ) and the past かった of one (かわいかった|んや) start no other word.
    if (p.kind == '8' && inside && w.Text(e).starts_with(kJaSou) && !Has("うくぐすつぬぶむるただい", LastChar(w.Text(*w.path[m - 1])))) return true;
    // Nor does a word start or end inside the stem of an adjective in い of three kana or more (ありがた|い, うるさ|い).
    if (p.kind == '7' && AllHiragana(word) && Chars(word.substr(0, static_cast<std::size_t>(p.key))) > 2 &&
        ((inside && e.from < p.start + p.key) || (e.end > p.start && e.end < p.start + p.key))) {
        return true;
    }
    if (p.kind == '7' && inside && e.conj && KindOf(e, "4") && e.from == p.start + p.key) return true;
    if ((p.kind == '7' || p.kind == '8') && AllHiragana(word) && !inside) {
        // An adjective in kana for the noun or particle of its first kana (うれ|しくねえ), or for a verb of its kana (たかった
        // from たかる); an auxiliary (のぼり|きら|ない) or a verb that goes on with a っ (なさ|った) is right.
        if ((e.particle || noun) && e.end < p.start + p.key) return true;
        if (e.conj && KindOf(e, "4") && e.end >= p.end && !e.aux && RuneAt(s, p.end) != U'っ') return true;
        // The ない or たい of the verb before it for any other word (帰ら|な|かった, 聞き|たいこ; but 食べてる|たくあん).
        if (e.conj || p.key != CharLen(s, p.start) || k == 0 || w.pieces[k - 1].kind != '4') return false;
        return !Has("うくぐすつぬぶむるただてで", LastChar(w.Text(w.pieces[k - 1])));
    }
    // A verb before the kanji of its ending (待ち|切れない), or for a noun in kana: the past た of a verb in kanji (伝えた|こ, not
    // 伝え|たこ), and an ending whose verb would be a noun too (繰り出しちゃ|お, not 繰り出し|ちゃお).
    if (p.kind == '4') {
        // The たがる after a verb is one word (隠し|たがってる, not 鍛えた|がったり).
        const int wants = p.end - static_cast<int>(std::string_view("たが").size());
        if (cut && word.ends_with("たが") && tail.starts_with("っ") && e.from != wants && e.end != wants) return true;
        const bool suffix = KindOf(e, "8") && e.from + e.key <= p.end;
        if (cut && !inside && ProperEdge(e)) return true;
        if (!inside) return false;
        const SegEdge& before = *w.path[m - 1];
        if (!kana || !(noun || suffix)) return !before.particle && KanjiRune(RuneAt(s, e.from)) && e.from >= p.start + p.key;
        if (before.from == p.start && (before.part.starts_with("N1") || (suffix && before.particle)) && !HonorificAt(s, e.from)) return true;
        if (noun && EndsInTe(w.Text(before)) && dict::StartsWithMember(HDTRANS_CLASS("aux.te-start"), w.Text(e)) > 0) return true;
        return noun && e.end > p.end && !AllHiragana(word) && Has("ただ", Between(s, e.from, p.end));
    }
    if (p.kind != '1') return false;
    const bool name = code.starts_with("13") || (p.entry->user != nullptr && p.entry->user->nameLayer);
    // A word in kanji for a name (湯沸かし).
    if (!inside) return cut && !name && KanjiRune(RuneAt(s, p.start)) && ProperEdge(e);
    // A name of three or more kanji (四条通), or one that a suffix of persons follows.
    if (name && Chars(word) >= 3 && AllOf(word, KanjiRune)) return true;
    return name && w.Left(k + 1) && k + 2 < w.pieces.size() && HonorificAt(s, w.pieces[k + 2].start);
}

// Whether the word e, before kana that stay unread, is itself cut out of a longer word: the て form of a verb that no
// row reads (スベ|って|た); a word before a っ that goes on with a particle in it (何|じゃ|った); a case particle that no
// word stands before (もが|ふぉが), a connective before one kana (だけど|す), or one of two particles after other words read
// again; a cut that no word has (kana.no-cut). alone: e is the whole reading.
bool GoesOn(std::string_view s, const SegEdge& e, bool alone) {
    const std::string_view word = Between(s, e.from, e.end), tail = From(s, e.end), end = Between(s, RuneBefore(s, e.end), e.end);
    if (e.particle && word == kJaTte) return true;
    if (tail.starts_with("っ") && (e.particle || e.seam > 0 || !WordRune(RuneAt(end, 0)))) return true;
    if (e.particle && e.seam > 0 && (!alone || (e.part == "P250" && !WordRune(RuneAt(tail, CharLen(tail, 0)))))) return true;
    const bool leads = alone && e.particle && (e.from == 0 || !WordRune(RuneAt(s, RuneBefore(s, e.from))));
    if (leads && e.part[2] != '5' && dict::StartsWithMember(HDTRANS_CLASS("particle.no-lead"), word) > 0) return true;
    if (!e.conj) return false;
    if (AllHiragana(word) && Chars(word) <= 3 && KanjiRune(RuneAt(tail, 0))) return true;
    const std::string next = "|" + std::string(tail.substr(0, 15));  // five kana
    return dict::StartsWithMember(HDTRANS_CLASS("kana.no-cut"), next) > 0 || dict::StartsWithMember(HDTRANS_CLASS("kana.no-cut"), std::string(end) + next) > 0;
}

// Whether the pieces from k on start with text that closes the word before: none, a particle, text that is no hiragana
// or a suffix of persons.
bool Closes(const Reread& w, std::size_t k) {
    while (k < w.pieces.size() && DrawnKanaAt(w.s, w.pieces[k].start)) k++;
    return k >= w.pieces.size() || w.pieces[k].tag == 'P' || !HiraRune(RuneAt(w.s, w.pieces[k].start)) || HonorificAt(w.s, w.pieces[k].start);
}

// Whether the words of the path in x are parts of a longer word in hiragana that no row reads.
bool PartOfLonger(const Reread& w, const Stretch& x) {
    constexpr std::size_t kRun = 16;  // the unread kana looked at on each side of one
    const std::string_view s = w.s;
    const SegEdge &head = *w.path[x.j0], &end = *w.path[x.j1];
    // One hiragana left over closes the word in hiragana before it: a noun or an adjective, or any word where a
    // particle follows (ちょうしょ|く before を, なめた|ま before を).
    if (w.Left(x.i1 + 1) && HiraRune(RuneAt(s, w.pieces[x.i1 + 1].start)) && Closes(w, x.i1 + 2) && AllHiragana(w.Text(end)) &&
        (KindOf(end, "17") || (x.i1 + 2 < w.pieces.size() && w.pieces[x.i1 + 2].tag == 'P'))) {
        return true;
    }
    auto unread = [&](std::size_t k) { return k < w.pieces.size() && w.pieces[k].entry == nullptr && HiraRune(RuneAt(s, w.pieces[k].start)); };
    for (std::size_t k = x.i0; k <= x.i1; k++) {
        if (!unread(k)) continue;
        std::size_t open = k, close = k;
        while (open > 0 && k - open < kRun && unread(open - 1)) open--;
        while (close - k < kRun && unread(close + 1)) close++;
        const int start = w.pieces[open].start, stop = w.pieces[close].end;
        // Two or three kana of the run said twice are one word (もふもふ, くにゃくにゃ).
        for (int p = start; p < stop; p += CharLen(s, p)) {
            int half = p + CharLen(s, p), twice = 0;
            for (int unit = 2; unit <= 3 && half < stop && twice == 0; unit++) {
                half += CharLen(s, half);
                const std::string_view once = Between(s, p, half);
                if (half < stop && AllHiragana(once) && From(s, half).starts_with(once)) twice = half + (half - p);
            }
            if (twice == 0) continue;
            for (std::size_t m = x.j0; m <= x.j1; m++) {
                if ((w.path[m]->from > p && w.path[m]->from < twice) || (w.path[m]->end > p && w.path[m]->end < twice)) return true;
            }
            p = RuneBefore(s, twice);
        }
        // A run from where a word starts to where one ends is read whole by its sound (しょげこ, おじゃる; spec SND-25): only
        // an adverb or an adjective starts it before other text (めっちゃ).
        bool starts = open == 0 || w.pieces[open - 1].tag == 'P' || !HiraRune(RuneAt(s, RuneBefore(s, start)));
        for (std::size_t m = x.j0; m <= x.j1; m++) starts = starts && !(w.path[m]->from < start && start < w.path[m]->end);
        const bool within = open >= x.i0 && close <= x.i1;
        const bool adverb = head.from == start && KindOf(head, "37") && !(head.part[2] == '1' && Doubled(w.Text(head)));
        if (starts && !within && !adverb && Closes(w, close + 1)) return true;
        k = close;
    }
    return false;
}

// Whether a key of the layer kana-fallback holds a piece left over in x and no word of the path holds the key: the
// reading with those keys (LEX-8371) comes after this one.
bool FallbackKeyIn(const Reread& w, const Stretch& x, const dict::UserText* keys) {
    if (keys == nullptr) return false;
    for (int p = w.pieces[x.i0].start; p < w.pieces[x.i1].end; p += CharLen(w.s, p)) {
        for (const dict::UserEntry* e : keys->Search(From(w.s, p), dict::LookupMode::General)) {
            const int end = p + static_cast<int>(e->key.size());
            bool over = false, inside = false;
            for (std::size_t k = x.i0; k <= x.i1; k++) over = over || (w.pieces[k].left && w.pieces[k].start < end && p < w.pieces[k].end);
            for (std::size_t m = x.j0; m <= x.j1; m++) {
                const int a = w.path[m]->from, b = w.path[m]->end;
                inside = inside || (a <= p && end <= b && (a < p || end < b));
            }
            if (over && !inside) return true;
        }
    }
    return false;
}

// Whether the word m of the path is one that chance seldom spells: a particle, a word of three characters or with a
// kanji; beside a piece that stays left over neither a noun of three kana (not ありか, but the pronoun あいつ) nor an
// order of two with と (すけ|と|ぼーど).
bool Sure(const Reread& w, std::size_t m, bool beside) {
    const SegEdge& e = *w.path[m];
    const std::string_view word = w.Text(e);
    if ((e.particle && !KindOf(e, "3")) || e.prefix || !AllOf(word, [](char32_t r) { return !KanjiRune(r); })) return true;
    const bool more = beside && e.conj && e.seam > 0 && (word.ends_with("が") || (word.ends_with(kJaTo) && !word.ends_with("ると")));
    const int n = Chars(word) - (more ? 1 : 0);
    return n > 3 || (n == 3 && !(beside && KindOf(e, "1") && e.part[2] != '2'));
}

// Whether the path takes the place of the search's reading in x.
bool Stands(const Reread& w, const Stretch& x) {
    const std::string_view s = w.s;
    // The piece k next to x, but for one that the path e there reads as a particle (書道|を|すると|こうした).
    auto over = [&](std::size_t k, std::size_t m) {
        if (!w.Left(k)) return false;
        const SegEdge* const e = m < w.path.size() ? w.path[m] : nullptr;
        return e == nullptr || !e->particle || e->from != w.pieces[k].start || e->end != w.pieces[k].end;
    };
    const bool after = over(x.i1 + 1, x.j1 + 1), beside = after || (x.i0 > 0 && over(x.i0 - 1, x.j0 > 0 ? x.j0 - 1 : w.path.size()));
    bool left = false, strong = true;
    for (std::size_t k = x.i0; k <= x.i1; k++) {
        const SegPiece& p = w.pieces[k];
        if (p.entry != nullptr && p.entry->user != nullptr && p.entry->user->force) return false;
        if (!p.left) continue;
        left = true;
        for (std::size_t m = x.j0; m <= x.j1; m++) {
            if (w.path[m]->from <= p.start && p.start < w.path[m]->end) strong = strong && Sure(w, m, beside);
        }
    }
    if (!left || DrawnKanaAt(s, w.pieces[x.i1].end)) return false;
    for (std::size_t m = x.j0; m <= x.j1; m++) {
        if (!Whole(s, *w.path[m]) || Breaks(w, x, m)) return false;
    }
    if (after) {
        // The ませ or まし that a line cut off its ん or た is an ending of the verb before it.
        const SegEdge& end = *w.path[x.j1];
        const std::string_view tail = From(s, end.end);
        if ((end.conj && (tail.starts_with(kJaMase) || tail.starts_with(kJaMashi))) || GoesOn(s, end, x.j0 == x.j1)) return false;
    }
    // The か of a question starts no text.
    const SegEdge& head = *w.path[x.j0];
    if (head.particle && head.from == 0 && w.Text(head) == kJaKa) return false;
    // The word before the window stays as the search read it.
    if (x.i0 == w.first) {
        const SegPiece* const before = w.first > 0 ? &w.pieces[w.first - 1] : nullptr;
        const bool known = before != nullptr && before->entry != nullptr && !(before->tag == 'C' && before->kind == '0');
        const bool name = known && before->entry->code.starts_with("13");
        if (Apart(w, before != nullptr ? w.Text(*before) : std::string_view(), known ? before->kind : '\0', name, *w.path[x.j0])) return false;
    }
    if (PartOfLonger(w, x)) return false;
    int margin = 0;
    SegEdge l(0, 0);
    for (std::size_t k = x.i0; k <= x.i1; k++) {
        const SegEdge r = EdgeOf(w, w.pieces[k]);
        const int step = k == x.i0 ? r.cost : Pair(w, l, r);
        // Two words that never stand together are as good as unread.
        margin += step < kInf ? step : r.cost + w.costs[dict::kSegUnknownChar];
        l = r;
    }
    for (std::size_t m = x.j0; m <= x.j1; m++) margin -= m == x.j0 ? w.path[m]->cost : Pair(w, *w.path[m - 1], *w.path[m]);
    return strong ? margin >= w.costs[dict::kSegReread] : !beside && margin >= w.costs[dict::kSegRereadShort];
}

}  // namespace

const Worker::PlannedWord* Worker::PlannedAt(std::string_view full, int cursor) const {
    if (planned_.empty() || full.data() != plannedText_.data()) return nullptr;
    const auto at = std::lower_bound(planned_.begin(), planned_.end(), cursor, [](const PlannedWord& w, int start) { return w.start < start; });
    return at != planned_.end() && at->start == cursor ? &*at : nullptr;
}

// The item of the first of records of a kind of word that ends where word does, a verb or adjective with a shorter
// ending where its longest runs past; null for none, and where a row of the user's stands first.
Item* Worker::PlannedItem(std::string_view full, int cursor, int token, Record* records, const PlannedWord& word) {
    if (records == nullptr || (records->user != nullptr && records->user->force)) return nullptr;
    const std::string_view longer = longerEnding;
    auto fits = [&](const Record* r) {
        const int size = static_cast<int>(r->source.size());
        return size > 0 && cursor + size <= word.end && word.kinds.find(At(r->partCode, 1)) != std::string::npos;
    };
    // The reading of the records from r on that ends where word does; key is the length of its stem, 0 for any.
    auto read = [&](Record* r, char kind, int key) -> Item* {
        for (longerEnding = {};;) {
            Item* it = InsertLateCandidate(full, cursor, token, r);
            // Before another planned word a particle stands whatever that word starts with (な before しいたけ, not なし).
            if (it == nullptr && key == 0 && kind == '2' && PlannedAt(full, word.end) != nullptr) {
                it = NewItem(NewDetail(kDetailInfo, token), NewGroup(r, ' '), full, cursor, token);
            }
            if (it == nullptr || it->start != cursor || (key > 0 && it->group->length != key) || At(it->Code(0), 0) != kind) return nullptr;
            if (cursor + it->length == word.end) return it;
            const bool conj = it->detail->cls == kDetailVerb || it->detail->cls == kDetailKeiyo;
            if (cursor + it->length < word.end || !conj || it->detail->group == nullptr || it->detail->group->length <= 0) return nullptr;
            longerEnding = it->detail->group->surface;
        }
    };
    Item* found = nullptr;
    for (const int length : {word.key, 0}) {
        for (Record* r = records; r != nullptr && found == nullptr; r = r->child) {
            const int size = static_cast<int>(r->source.size());
            if (fits(r) && (length == 0 || size == length)) found = read(r, At(r->partCode, 1), size);
        }
    }
    // As in the lattice, the rows of one stem and conjugation without the rows after them.
    std::vector<const Record*> seen;
    for (const Record* r = records; r != nullptr && found == nullptr; r = r->child) {
        auto like = [&](const Record* x) {
            return x->source.size() == r->source.size() && At(x->partCode, 1) == At(r->partCode, 1) && At(x->partCode, 3) == At(r->partCode, 3);
        };
        if (!fits(r) || std::any_of(seen.begin(), seen.end(), like)) continue;
        seen.push_back(r);
        Record* copies = nullptr;
        Record** tail = &copies;
        for (const Record* x = r; x != nullptr; x = x->child) {
            if (!like(x)) continue;
            *tail = NewRecord();
            **tail = *x;
            (*tail)->child = nullptr;
            tail = &(*tail)->child;
        }
        found = read(copies, At(r->partCode, 1), 0);
    }
    longerEnding = longer;
    return found;
}

// The pieces [first, last] of an unread run.
struct UnreadRun {
    std::size_t first, last;
};

// The unread runs of the reading pieces of s that are read by their sound (SND-25, LEX-6800): two kana or more that end
// where a word does, from the start of s, a mark or a planned word; behind a particle only before a particle, or behind a
// case particle as one word that ends the token (ReadUnplacedHeads).
std::vector<UnreadRun> SoundedRuns(std::string_view s, const std::vector<SegPiece>& pieces) {
    std::vector<UnreadRun> out;
    auto unread = [&](std::size_t k) { return k < pieces.size() && pieces[k].entry == nullptr && HiraRune(RuneAt(s, pieces[k].start)); };
    for (std::size_t k = 0; k < pieces.size(); k++) {
        if (!unread(k)) continue;
        const std::size_t first = k;
        while (unread(k + 1)) k++;
        if (k == first) continue;
        const SegPiece* const before = first > 0 ? &pieces[first - 1] : nullptr;
        const SegPiece* const next = k + 1 < pieces.size() ? &pieces[k + 1] : nullptr;
        const std::string_view run = Between(s, pieces[first].start, pieces[k].end);
        const bool particle = next != nullptr && next->tag == 'P';
        const bool opens = before == nullptr || !WordRune(RuneAt(s, RuneBefore(s, pieces[first].start)));
        const bool closes = next == nullptr || particle || !HiraRune(RuneAt(s, next->start)) || HonorificAt(s, next->start);
        const bool ends = next == nullptr || !WordRune(RuneAt(s, next->start));
        const bool planned = !opens && before->planned && !Has("ぁぃぅぇぉゃゅょゎっん", FirstChar(run));
        const bool word = !opens && ends && (planned || Has("がをにはもでとへやの", Between(s, before->start, before->end))) && LoneKanaWord(run);
        const bool spaced = planned && !particle && !ends && closes && dict::EndsWithMember(HDTRANS_CLASS("ending.unread-kana-verb"), run) == 0;
        if ((opens && closes) || (!opens && (planned || before->tag == 'P') && particle) || word || spaced) out.push_back({first, k});
    }
    return out;
}

// The reading of ReadLeftOvers for the words [first, last] of pieces: the words it takes over go to planned_.
void Worker::PlanWords(int token, std::string_view s, const std::vector<SegPiece>& pieces, std::size_t first, std::size_t last) {
    Reread w{snapshot.SegCostTable(), s, pieces, first, last, pieces[first].start, pieces[last].end, {}, {}};
    // Nothing to read again where no longer word holds a piece left over; a word that holds a later one holds the next too.
    std::size_t over = first;
    for (int p = w.from;; p += CharLen(s, p)) {
        while (over <= last && (!pieces[over].left || pieces[over].start < p)) over++;
        if (over > last) return;
        if (WordHolds(s, p, token, pieces[over].start, pieces[over].end)) break;
    }
    w.edges.resize(static_cast<std::size_t>(w.to - w.from) + 1);
    std::vector<SegEdge> found;
    for (int p = w.from; p < w.to; p += CharLen(s, p)) {
        found.clear();
        SegEdgesAt(s, p, token, false, found, true);
        AddWays(w, p, found);
    }
    AddSeams(s, w.edges, w.from, w.from, w.to, false);
    FindPath(w);
    const dict::UserText* const keys = kanaLicenses.empty() ? snapshot.KanaFallback() : nullptr;
    for (std::size_t i = first, j = 0; i <= last && j < w.path.size(); i++, j++) {
        Stretch x{i, i, j, j};
        while (pieces[i].end != w.path[j]->end) (pieces[i].end < w.path[j]->end ? i : j)++;
        x.i1 = i;
        x.j1 = j;
        if ((x.i0 == x.i1 && x.j0 == x.j1) || !Stands(w, x) || FallbackKeyIn(w, x, keys)) continue;
        for (std::size_t m = x.j0; m <= x.j1; m++) {
            // The kinds of the words there that cost the same; the search's order chooses among them.
            const SegEdge& e = *w.path[m];
            PlannedWord word{e.from, e.end, {}};
            auto costs = [&](const SegEdge& o) { return m > 0 ? Pair(w, *w.path[m - 1], o) : o.cost; };
            for (const SegEdge& o : w.Ways(e.from)) {
                if (!e.prefix && !o.prefix && o.end == e.end && o.part.size() == 4 && Whole(s, o) && costs(o) == costs(e)) word.kinds += o.part[1];
            }
            planned_.push_back(std::move(word));
        }
    }
}

// LEX-8630: where the search of a token left a piece of a word over (LeftOver), the lattice reads the words around it
// again, each verb with every ending it can take. Where its cheapest path differs from the search's between two cuts
// they share and the search has such a piece there, the path stands if all of its words are whole: a dictionary word
// with its ending, no lone hiragana but a particle, no name of under four kana. It must be cheaper by reread where
// each word over a piece is a particle, has three or more characters or holds a kanji; by reread-short where not, and
// then only between words the search did read. The search then reads the token again with those words at their places,
// and that reading stands if they came out and it leaves fewer pieces over.
void Worker::ReadLeftOvers(int token, std::string_view surface, Item* mark, bool shortened) {
    constexpr std::size_t kNear = 2;                   // the words before and after a piece that are read again
    constexpr int kCharsBefore = 8, kCharsAfter = 10;  // and the characters they take at most
    constexpr int kWindow = 192;                       // the bytes from the first piece of a window to its last: 64 kana
    std::vector<SegPiece> pieces;
    const int left = ReadPieces(token, surface, mark, pieces);
    if (left <= 0) return;
    transformSurface = surface;
    planned_.clear();
    for (std::size_t i = 0; i < pieces.size(); i++) {
        if (!pieces[i].left) continue;
        std::size_t first = i, last = i;
        for (std::size_t k = i + 1; k < pieces.size() && k <= last + kNear + 1 && pieces[k].end - pieces[i].start <= kWindow; k++) {
            if (pieces[k].left) last = k;
        }
        const std::size_t end = last;
        auto chars = [&](int from, int to) { return Chars(Between(surface, from, to)); };
        while (first > 0 && i - first < kNear && chars(pieces[first - 1].start, pieces[i].start) <= kCharsBefore) first--;
        while (last + 1 < pieces.size() && last - end < kNear && chars(pieces[end].end, pieces[last + 1].end) <= kCharsAfter) last++;
        if (last > first) PlanWords(token, surface, pieces, first, last);
        i = end;
    }
    if (planned_.empty()) return;
    const std::vector<PlannedWord> words = std::move(planned_);
    auto planned = [&](const SegPiece& x) {
        const auto at = std::lower_bound(words.begin(), words.end(), x.start, [](const PlannedWord& w, int start) { return w.end <= start; });
        return at != words.end() && at->start < x.end;
    };
    const TokenItems before = TakeItems(mark);
    // Reads the token again with the planned words; pinned, with the search's own words at the other places too.
    std::vector<SegPiece> again;
    auto read = [&](bool pinned) {
        TakeItems(mark);
        planned_ = words;
        for (const SegPiece& x : pieces) {
            if (pinned && x.entry != nullptr && !planned(x)) planned_.push_back({x.start, x.end, std::string(1, x.kind), x.key});
        }
        std::sort(planned_.begin(), planned_.end(), [](const PlannedWord& a, const PlannedWord& b) { return a.start < b.start; });
        plannedText_ = surface;
        resumeCursor = -1;
        latticePick_ = {};
        shorterEndings = shortened;
        CoverSurface(token, surface, 0, nullptr);
        shorterEndings = false;
        planned_.clear();
        plannedText_ = {};
        const int now = ReadPieces(token, surface, mark, again);
        if (now < 0 || now >= left) return false;
        for (const PlannedWord& w : words) {
            const std::size_t k = PieceAt(again, w.start);
            if (k >= again.size() || again[k].end != w.end) return false;
            again[k].planned = Has("378", std::string_view(&again[k].kind, 1));
        }
        // Two kana read by their sound before are not left out now, nor one before a particle (そしてねべの: 소시테네베의, not
        // 그리고 의; but 声があり|ま), unless they end the token behind a て form, whose auxiliary they start (食べて|みち).
        const std::vector<UnreadRun> was = SoundedRuns(surface, pieces), is = SoundedRuns(surface, again);
        return std::none_of(was.begin(), was.end(), [&](const UnreadRun& run) {
            std::size_t last = PieceAt(again, pieces[run.last].start);
            if (last + 1 == again.size()) {
                while (last > 0 && again[last].entry == nullptr) last--;
                if (again[last].kind == '4' && EndsInTe(Between(surface, again[last].start, again[last].end))) return false;
            }
            int lost = 0;
            for (std::size_t k = PieceAt(again, pieces[run.first].start); k < again.size() && again[k].start < pieces[run.last].end; k++) {
                if (again[k].entry != nullptr || std::any_of(is.begin(), is.end(), [k](const UnreadRun& x) { return x.first <= k && k <= x.last; })) continue;
                const bool small = Has("ぁぃぅぇぉゃゅょゎっ", Between(surface, again[k].start, again[k].end));
                lost += small ? 0 : k + 1 < again.size() && again[k + 1].tag == 'P' ? 2 : 1;
            }
            return lost > 1;
        });
    };
    // Between two cuts that both readings share the other words are cut as before, or they are fewer and leave fewer
    // pieces over, or none.
    auto rest = [&] {
        struct Side {
            const std::vector<SegPiece>& all;
            std::size_t next = 0;
            int end = 0, count = 0, over = 0;
        };
        auto take = [&](Side& x) {
            const SegPiece& piece = x.all[x.next++];
            x.end = piece.end;
            if (planned(piece)) return;
            x.count++;
            x.over += piece.left ? 1 : 0;
        };
        Side was{pieces}, is{again};
        while (was.next < pieces.size()) {
            was.count = was.over = is.count = is.over = 0;
            take(was);
            take(is);
            const bool same = was.end == is.end;
            while (was.end != is.end) take(was.end < is.end ? was : is);
            if (!same && was.count + is.count > 0 && (is.count >= was.count || (is.over > 0 && is.over >= was.over))) return false;
        }
        return true;
    };
    if ((read(false) && rest()) || read(true)) {
        for (const PlannedWord& w : words) segDecided_.emplace_back(w.start, w.end);
        for (Item* it = mark != nullptr ? mark->next : chain.head; it != nullptr; it = it->next) {
            const std::size_t k = PieceAt(again, it->start);
            it->planned = k < again.size() && again[k].planned;  // the kinds that take no ending
        }
        return;
    }
    TakeItems(mark);
    PutItems(mark, before);
}

// The words of the token in the chain after mark, in order; the number of them left over, -1 where they do not cover it.
int Worker::ReadPieces(int token, std::string_view surface, const Item* mark, std::vector<SegPiece>& out) const {
    out.clear();
    int at = 0, left = 0;
    for (const Item* it = mark != nullptr ? mark->next : chain.head; it != nullptr; it = it->next) {
        if (it->tokenIndex != token || it->start != at || it->length <= 0 || it->text.size() != surface.size()) return -1;
        const Entry* const e = it->group == nullptr || it->group->entries.empty() ? nullptr : it->group->entries.front();
        SegPiece x;
        x.start = at;
        x.end = at += it->length;
        if (e != nullptr && !(e->field.empty() && Has(e->gattr, "Nm") && e->user == nullptr)) {
            x.entry = e;
            x.key = it->group->length;
            x.tag = e->cls;
            x.kind = At(e->code, 0);
        }
        out.push_back(x);
    }
    if (at != static_cast<int>(surface.size())) return -1;
    const std::string_view next = token + 1 < TokenCount() ? tokens.Raw(static_cast<std::size_t>(token + 1)) : std::string_view();
    for (std::size_t i = 0; i < out.size(); i++) {
        out[i].left = LeftOver(surface, out, i, next);
        left += out[i].left ? 1 : 0;
    }
    return left;
}

// The edges of the whole token for --why, the search's own items among them, and
// the search's path through them; false where the search left the token in pieces outside it.
bool Worker::SegTokenLattice(int token, std::string_view surface, const Item* mark, SegTokenPaths& out) {
    const SegCosts& t = snapshot.SegCostTable();
    const int size = static_cast<int>(surface.size());
    auto& edges = out.edges;
    edges.assign(static_cast<std::size_t>(size) + 1, {});
    if (segRun_ != nullptr) segRun_->text = {};
    out.bounds = {0};
    out.costs.clear();
    out.labels.clear();
    out.refs.clear();
    int at = 0;
    std::string terms;
    for (const Item* it = mark != nullptr ? mark->next : chain.head; it != nullptr; it = it->next) {
        if (it->tokenIndex != token || it->length <= 0 || it->text.size() != surface.size()) continue;
        if (it->start < at || it->start + it->length > size) continue;
        if (it->start > at) {
            terms.clear();
            const int gap = UnreadCost(t, surface.substr(static_cast<std::size_t>(at), static_cast<std::size_t>(it->start - at)), &terms);
            out.costs.push_back(gap);
            out.refs.emplace_back(-1, -1);
            out.bounds.push_back(it->start);
            out.labels.push_back(Label(surface.substr(static_cast<std::size_t>(at), static_cast<std::size_t>(it->start - at)), "gap", 0, "", terms));
        }
        const std::string_view span = surface.substr(static_cast<std::size_t>(it->start), static_cast<std::size_t>(it->length));
        const Entry* e = it->group != nullptr && !it->group->entries.empty() ? it->group->entries.front() : nullptr;
        terms.clear();
        int cost;
        std::string code;
        char layer = 0;
        bool word = false, particle = false;
        if (e == nullptr) {
            Cost c(t, &terms);
            c.Add(dict::kSegWord);
            cost = c.Total();
        } else if (e->field.empty() && Has(e->gattr, "Nm") && e->user == nullptr) {
            cost = UnreadCost(t, span, &terms);
            code = "snd";
        } else {
            const char tag = e->cls;
            const bool nameRow = e->user != nullptr && e->user->nameLayer;
            const bool kanaRow = e->user != nullptr && e->user->kana;
            cost = WordCost(t, surface, it->start, it->start + it->length, tag, nameRow, kanaRow, tag == 'N' && e->code == "130", &terms);
            code = std::string(1, tag ? tag : '?') + std::string(e->code);
            layer = nameRow ? 'n' : kanaRow ? 'k' : 0;
            word = true;
            particle = tag == 'P' && AllHiragana(span);
        }
        out.costs.push_back(cost);
        at = it->start + it->length;
        out.bounds.push_back(at);
        out.labels.push_back(Label(span, code, layer, e != nullptr ? std::string_view(e->dst) : "", terms));
        out.refs.emplace_back(it->start, static_cast<int>(edges[static_cast<std::size_t>(it->start)].size()));
        SegEdge x(at, cost);
        x.word = word;
        x.particle = particle;
        x.label = out.labels.back();
        edges[static_cast<std::size_t>(it->start)].push_back(std::move(x));
    }
    if (at != size) return false;
    for (int p = 0; p < size; p += CharLen(surface, p)) SegEdgesAt(surface, p, token, true, edges[static_cast<std::size_t>(p)]);
    AddSeams(surface, edges, 0, 0, size, true);
    for (std::size_t k = 0; k < out.refs.size(); k++) {
        if (out.refs[k].first < 0) continue;
        const SegEdge& x = edges[static_cast<std::size_t>(out.refs[k].first)][static_cast<std::size_t>(out.refs[k].second)];
        out.costs[k] = x.cost;
        out.labels[k] = EdgeLabel(surface, x);
    }
    return true;
}

namespace {

struct Path {
    int cost = kInf;
    std::vector<int> bounds;  // 0 first, the size last
    std::vector<const SegEdge*> edges;
};

// The cheapest path and the cheapest one that splits otherwise (each span read by its cheapest edge).
std::pair<Path, Path> TwoBest(std::string_view s, const std::vector<std::vector<SegEdge>>& edges) {
    const int size = static_cast<int>(s.size());
    struct Back {
        int cost = kInf;
        int from = -1, rank = 0;
        const SegEdge* edge = nullptr;
    };
    std::vector<std::array<Back, 2>> best(static_cast<std::size_t>(size) + 1);
    best[0][0].cost = 0;
    std::vector<const SegEdge*> from;
    for (int p = 0; p < size; p++) {
        // The cheapest edge of each end from p (the first of equal ones), by end.
        from.clear();
        for (const SegEdge& e : edges[static_cast<std::size_t>(p)]) from.push_back(&e);
        std::stable_sort(from.begin(), from.end(), [](const SegEdge* a, const SegEdge* b) { return a->end != b->end ? a->end < b->end : a->cost < b->cost; });
        for (std::size_t i = 0; i < from.size(); i++) {
            const SegEdge* x = from[i];
            if (i > 0 && from[i - 1]->end == x->end) continue;
            const int e = x->end;
            if (e <= p || e > size) continue;
            for (int k = 0; k < 2; k++) {
                const Back& b = best[static_cast<std::size_t>(p)][static_cast<std::size_t>(k)];
                if (b.cost >= kInf) continue;
                const Back n{b.cost + x->cost, p, k, x};
                auto& slot = best[static_cast<std::size_t>(e)];
                if (n.cost < slot[0].cost) {
                    slot[1] = slot[0];
                    slot[0] = n;
                } else if (n.cost < slot[1].cost) {
                    slot[1] = n;
                }
            }
        }
    }
    auto trace = [&](int rank) {
        Path path;
        const Back& last = best[static_cast<std::size_t>(size)][static_cast<std::size_t>(rank)];
        if (last.cost >= kInf) return path;
        path.cost = last.cost;
        int e = size, k = rank;
        while (e > 0) {
            const Back& b = best[static_cast<std::size_t>(e)][static_cast<std::size_t>(k)];
            path.bounds.push_back(e);
            path.edges.push_back(b.edge);
            e = b.from;
            k = b.rank;
        }
        path.bounds.push_back(0);
        std::reverse(path.bounds.begin(), path.bounds.end());
        std::reverse(path.edges.begin(), path.edges.end());
        return path;
    };
    return {trace(0), trace(1)};
}

std::string Joined(const std::vector<std::string>& v, std::size_t a, std::size_t b) {
    std::string out;
    for (std::size_t k = a; k < b; k++) out += (out.empty() ? "" : " | ") + v[k];
    return out;
}

}  // namespace

void Worker::SegReport(int token, std::string_view surface, const Item* mark) {
    const SegCosts& t = snapshot.SegCostTable();
    if (!t.loaded || surface.empty() || !settings.splitWhy) return;
    SegTokenPaths paths;
    if (!SegTokenLattice(token, surface, mark, paths)) return;
    bool decided = false;
    for (std::size_t k = 0; k + 1 < paths.bounds.size() && !decided; k++) {
        const std::pair<int, int> span(paths.bounds[k], paths.bounds[k + 1]);
        decided = std::find(segDecided_.begin(), segDecided_.end(), span) != segDecided_.end();
    }
    const auto [first, second] = TwoBest(surface, paths.edges);
    int oldCost = 0;
    for (const int c : paths.costs) oldCost += c;
    // The path the search took, and the best path that splits otherwise.
    const Path& other = first.bounds == paths.bounds ? second : first;
    std::string note(surface);
    note += decided ? "\tlattice " : "\tsearch ";
    note += std::to_string(oldCost) + ": " + Joined(paths.labels, 0, paths.labels.size());
    if (other.cost < kInf) {
        std::vector<std::string> labels;
        for (const SegEdge* e : other.edges) labels.push_back(EdgeLabel(surface, *e));
        note += other.cost < oldCost ? "\tcheaper " : "\trejected ";
        note += std::to_string(other.cost) + ": " + Joined(labels, 0, labels.size());
    }
    splitNotes.push_back(std::move(note));
}

}  // namespace hdTrans::word
