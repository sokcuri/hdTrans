// The rows of a base that its ruby reads (LAY-74).
#include <algorithm>
#include <string>
#include <vector>

#include "core/dict/lookup_impl.h"
#include "core/dict/row_readings.h"
#include "core/text/kana.h"

namespace hdTrans::dict {

namespace {

constexpr std::size_t kReadKana = 24;  // bytes of the kana after a base with ruby that its keys may take

// Whether r is a verb or an adjective in い.
bool Inflecting(const Record& r) { return r.codes != nullptr && (r.codes->part.At(0) == 'M' || r.codes->part.At(0) == 'H'); }

// Whether r gives a kanji inside a compound the Korean sound of its on reading.
bool OnPiece(const Record& r) { return r.codes != nullptr && r.codes->gram.HasCode("On"); }

// Whether r is no word of its own: such a piece or an ending.
bool Piece(const Record& r) { return OnPiece(r) || (r.codes != nullptr && r.codes->part.TagIn("STP")); }

// Whether r is a counter, or a suffix its rule asks a cue for.
bool Attached(const Record& r) { return r.codes->gram.HasCode("Ct") || (r.rule != 0 && r.codes->gram.HasCode("Z7")); }

// Whether r is a noun, or a stem that だ and な follow, that stands without another word.
bool Free(const Record& r) {
    const auto& gram = r.codes->gram;
    return r.codes->part.TagIn("NIEKG") && !gram.HasCode("Ct") && !gram.HasCode("Z6") && !gram.HasCode("Z7") && !gram.HasCode("On");
}

// Whether r is the sense for a line without a cue.
bool Default(const Record& r) { return r.rule == 0 || r.codes->sem.HasCode("XXX"); }

// Whether r is a greeting or another fixed phrase.
bool Phrase(const Record& r) { return r.codes != nullptr && r.codes->part.At(0) == 'A'; }

bool IsNameRow(const Record& r) { return r.codes != nullptr && (r.codes->sem.HasCode("QPN") || r.codes->sem.HasCode("QCT")); }

std::string_view LastCharacter(std::string_view s) {
    std::size_t p = s.size();
    while (p > 0 && (static_cast<unsigned char>(s[--p]) & 0xC0) == 0x80) {
    }
    return s.substr(p);
}

bool Holds(const std::vector<int32_t>& ids, int32_t id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

}  // namespace

Snapshot::ReadingFilter Snapshot::FilterOf(std::string_view key, std::string_view reading, char32_t next, bool longer) const {
    ReadingFilter out;
    const std::vector<Record> rows = base_.Records(ReadingsKey(key, false)), rare = base_.Records(ReadingsKey(key, true));
    // A row with the very reading is meant where another differs in a っ.
    const bool exact =
        std::any_of(rows.begin(), rows.end(), [&](const Record& r) { return !Inflecting(r) && ExactReading(r.target, reading); }) ||
        std::any_of(rare.begin(), rare.end(), [&](const Record& r) { return !Inflecting(r) && ExactReading(RubyRowReading(r.target), reading); });
    const auto same = [&](const Record& r, std::string_view row) {
        return Inflecting(r) ? SameStem(row, reading, next) : exact ? ExactReading(row, reading) : SameReading(row, reading);
    };
    // A base that its ruby picks a row of has no okurigana, so no verb of it is meant, unless the key holds them.
    bool free = false, word = false, plain = false;  // a noun read otherwise; a default noun and a default sense read so
    const bool copula = next == 0 || std::u32string_view(U"なにでだじ").find(next) != std::u32string_view::npos;
    const text::Rune end = text::DecodeRune(LastCharacter(reading));  // of a dictionary form
    const bool whole = HasKanji(LastCharacter(key)) && (end.cp == U'い' || PlaceOf(end.cp).vowel == kU);
    const auto fits = [&](const Record& r) { return longer || !Inflecting(r); };
    for (const Record& r : rows) {
        // A verb read whole over its kanji has no okurigana (実《みのる》は).
        if (!longer && whole && Inflecting(r) && ExactReading(r.target, reading)) continue;
        if (same(r, r.target) && IsNameRow(r)) continue;  // no word (実《まこと》の)
        if (!same(r, r.target)) {
            out.other.push_back(r.id);
            out.words = out.words || !OnPiece(r);
            free = free || Free(r);
        } else if (OnPiece(r)) {
            out.pieces.push_back(r.id);
        } else if (fits(r) && !Piece(r)) {
            out.same.push_back(r.id);
            plain = plain || Default(r);
            word = word || (Default(r) && Free(r) && (r.codes->part.At(0) != 'G' || copula));
        }
    }
    // A sense of a longer key that only a cue gives leaves the base its own (十分《じゅっぷん》に).
    if (longer && !plain) out.same.clear();
    // An adjectival noun beside a noun of the same reading is the word before な alone (陰《いん》な, not 陰《いん》で).
    const bool noun = std::any_of(rare.begin(), rare.end(), [&](const Record& r) {
        return r.codes != nullptr && r.codes->part.At(0) == 'N' && same(r, RubyRowReading(r.target));
    });
    for (const Record& r : rare) {
        if (!fits(r) || (noun && next != U'な' && r.codes->part.At(0) == 'G')) continue;
        if (!same(r, RubyRowReading(r.target))) {
            out.words = true;
            continue;
        }
        out.rubyOnly.push_back(r);
        out.rubyOnly.back().target = RubyRowKo(r.target);
    }
    // A noun is no counter, suffix or greeting where another reading is a noun (外 밖, not 외), and no sense that only
    // a cue in the line gives where it has no other.
    if (!longer && out.rubyOnly.empty() && !out.same.empty()) {
        if (!word) {
            const std::vector<Record> all = base_.Records(key);
            word = std::any_of(all.begin(), all.end(), [&](const Record& r) {
                return r.codes != nullptr && Free(r) && r.codes->part.At(0) != 'G' && !IsNameRow(r) && Default(r) && !Holds(out.other, r.id) &&
                       std::none_of(all.begin(), all.end(), [&](const Record& o) { return o.target == r.target && Holds(out.other, o.id); });
            });
        }
        if (!word && (free || !plain)) {
            out.pieces.insert(out.pieces.end(), out.same.begin(), out.same.end());
            out.same.clear();
        }
    }
    return out;
}

Snapshot::RubyRows Snapshot::ReadRows(const RubyReading& r, std::string_view after, bool& rare) const {
    std::string key(r.base), read(r.reading);
    bool other = false, several = false, same = false, picked = false, common = false, piece = false;
    for (std::size_t p = 0;;) {
        const text::Rune next = p < after.size() ? text::DecodeRune(after.substr(p)) : text::Rune{};
        const char32_t c = p < after.size() ? next.cp : U'\0';
        const ReadingFilter f = FilterOf(key, read, c, p > 0);
        same = same || f.Selects();
        piece = piece || !f.pieces.empty();
        common = common || !f.same.empty();
        // The base read by one row and a longer key by another reading (人気《にんき》のない) is picked too.
        picked = picked || !f.rubyOnly.empty() || ((same || !f.same.empty()) && !f.other.empty());
        // Senses that differ in more than how they inflect; the names spelled like a word are none of its senses.
        std::vector<std::string_view> senses;
        const std::vector<Record> rows = base_.Records(key);
        bool all = !f.other.empty();  // every sense is read otherwise
        for (const Record& row : rows) {
            if (row.codes == nullptr || IsNameRow(row)) continue;
            all = all && Holds(f.other, row.id);
            const std::string_view ko = row.target.substr(0, row.target.find_first_of("&%$"));
            if (std::find(senses.begin(), senses.end(), ko) == senses.end()) senses.push_back(ko);
        }
        other = other || f.words || all;
        // The sound is the word itself where a row without a reading has it too (性 성).
        for (const Record& row : rows) {
            if (f.words || !Holds(f.pieces, row.id)) continue;
            same = same || std::any_of(rows.begin(), rows.end(), [&](const Record& w) { return !OnPiece(w) && !IsNameRow(w) && w.target == row.target; });
        }
        if (!rows.empty()) several = senses.size() > 1;
        if (c < U'ぁ' || c > U'ゖ' || read.size() >= r.reading.size() + kReadKana) break;
        key.append(after.substr(p, next.size));
        read.append(after.substr(p, next.size));
        p += next.size;
    }
    rare = !common;
    return picked ? RubyRows::Picked : same ? RubyRows::Same : piece ? RubyRows::Piece : other ? RubyRows::Other : several ? RubyRows::Several : RubyRows::None;
}

bool Snapshot::ReadOtherwise(const RubyReading& r, std::string_view ko) const {
    const ReadingFilter f = FilterOf(r.base, r.reading, r.next, false);
    if (!f.Selects()) return false;
    const std::vector<Record> rows = base_.Records(r.base);
    const auto among = [&](const std::vector<int32_t>& ids) {
        return std::any_of(rows.begin(), rows.end(), [&](const Record& row) { return row.target == ko && Holds(ids, row.id); });
    };
    if (among(f.same) || std::any_of(f.rubyOnly.begin(), f.rubyOnly.end(), [&](const Record& row) { return row.target == ko; })) return false;
    if (among(f.other)) return true;
    const std::vector<Record> rare = base_.Records(ReadingsKey(r.base, true));
    return std::any_of(rare.begin(), rare.end(), [&](const Record& row) { return RubyRowKo(row.target) == ko; });
}

const RubyReading* Snapshot::RubyOver(const RubyReadings& rubies, std::string_view source) {
    std::size_t kanji = 0;  // the end of the last kanji
    for (std::size_t p = 0; p < source.size();) {
        const std::size_t size = text::DecodeRune(source.substr(p)).size;
        if (HasKanji(source.substr(p, size))) kanji = p + size;
        p += size;
    }
    for (std::size_t p = std::max<std::size_t>(kanji, 1);; p += text::DecodeRune(source.substr(p)).size) {
        if (const auto at = rubies.find(source.substr(0, p)); at != rubies.end()) return &at->second;
        if (p >= source.size()) return nullptr;
    }
}

bool Snapshot::ReadBy(const RubyReadings& rubies, std::string_view text, std::string_view source, int k,
                      std::vector<Record>& rows) const {
    const RubyReading* over = RubyOver(rubies, source);
    if (over == nullptr) return false;
    const char32_t next = source.size() < text.size() ? text::DecodeRune(text.substr(source.size())).cp : U'\0';
    const bool longer = source.size() > over->base.size();
    const ReadingFilter filter = FilterOf(source, over->reading + std::string(source.substr(over->base.size())), next, longer);
    // A longer key read otherwise gives way to the base (人気のない is ひとけのない, not にんきのない).
    // A greeting that takes the particle は of the base gives way too (今日《こんにち》は).
    const bool greeting = longer && source.substr(over->base.size()) == "は" && [&] {
        const std::vector<Record> all = base_.Records(source);
        return std::any_of(all.begin(), all.end(), Phrase);
    }();
    if ((!filter.Selects() || greeting) &&
        (!longer || (filter.other.empty() && !greeting) || !FilterOf(over->base, over->reading, over->next, false).Selects())) return false;
    if (greeting) {
        rows.clear();
        return true;
    }
    // A longer key is taken whole or gives way; the reading picks among the rows of the base alone.
    if (longer && filter.Selects() && filter.rubyOnly.empty()) return false;
    if (!longer && filter.other.empty() && filter.rubyOnly.empty()) return false;
    std::vector<std::string_view> kept, dropped;  // the Korean of the rows with a reading
    bool word = !filter.rubyOnly.empty() || !filter.Selects();
    base_.EachRecord(k, [&](const Record& r) {
        if (Holds(filter.other, r.id)) dropped.push_back(r.target);
        if (Holds(filter.same, r.id)) {
            kept.push_back(r.target);
            word = word || !Attached(r);
        }
        return true;
    });
    if (!word) return false;  // a counter or a suffix: its rule finds the number before it
    const std::string sound = text::FromKana(over->reading, text::Preset::Fan);
    const auto has = [](const std::vector<std::string_view>& list, std::string_view ko) { return std::find(list.begin(), list.end(), ko) != list.end(); };
    // Beside a word with the reading a piece of a compound, a name that sounds otherwise and a row without a reading that says what a
    // row with another says are not meant.
    const auto takes = [&](const Record& r) {
        if (Holds(filter.same, r.id)) return true;
        if (Holds(filter.other, r.id)) return false;
        if (Inflecting(r)) return true;
        if (IsNameRow(r)) return r.codes->sem.HasCode("QPN") && r.target == sound;
        return !OnPiece(r) && (!has(dropped, r.target) || has(kept, r.target));
    };
    rows = filter.rubyOnly;  // first of the rows alike
    std::string plainLeft;  // the tags of the verbs for a line without a cue that are not taken
    base_.EachRecord(k, [&](const Record& r) {
        if (takes(r)) {
            rows.push_back(r);
        } else if (Inflecting(r) && Default(r)) {
            plainLeft.push_back(r.codes->part.At(0));
        }
        return true;
    });
    // A sense the ruby picks needs no cue in the line, where the sense for lines without one is not taken.
    for (const char tag : plainLeft) {
        Record* last = nullptr;
        bool plain = false;
        for (Record& r : rows) {
            if (r.codes->part.At(0) != tag || IsNameRow(r) || Attached(r)) continue;
            plain = plain || Default(r);
            last = &r;
        }
        if (last != nullptr && !plain) last->rule = 0;
    }
    return true;
}

std::string Snapshot::StemReadingOver(const StemReadings& stems, std::string_view text, std::string_view source) {
    std::size_t kanji = 0;  // the end of the last kanji
    for (std::size_t p = 0; p < source.size();) {
        const std::size_t size = text::DecodeRune(source.substr(p)).size;
        if (HasKanji(source.substr(p, size))) kanji = p + size;
        p += size;
    }
    if (kanji == 0 || kanji >= text.size()) return {};
    const auto at = stems.find(text.substr(0, kanji + text::DecodeRune(text.substr(kanji)).size));
    return at == stems.end() ? std::string() : at->second + std::string(source.substr(kanji));
}

bool Snapshot::StemRows(std::string_view reading, std::string_view text, std::string_view source, std::vector<Record>* rows) const {
    const char32_t next = source.size() < text.size() ? text::DecodeRune(text.substr(source.size())).cp : U'\0';
    const bool bare = HasKanji(LastCharacter(source));
    const auto reads = [&](std::string_view row) { return bare ? SameStem(row, reading, next) : StemOf(row, reading); };
    // A noun has the okurigana in it (止め).
    const auto word = [&](const Record& r) { return Inflecting(r) || (!bare && r.codes != nullptr && r.codes->part.TagIn("NI") && !OnPiece(r) && !IsNameRow(r)); };
    std::vector<int32_t> same, alone;  // the rows read so, and those with no other reading
    std::string picked, left, rare;  // the tags of the rows read so, of those read otherwise and of those with the flag ruby
    std::vector<Record> out;
    for (const Record& r : base_.Records(ReadingsKey(source, true))) {
        if (!word(r) || !reads(RubyRowReading(r.target))) continue;
        out.push_back(r);
        out.back().target = RubyRowKo(r.target);
        picked.push_back(r.codes->part.At(0));
        left.push_back(r.codes->part.At(0));
        rare.push_back(r.codes->part.At(0));
    }
    for (const Record& r : base_.Records(ReadingsKey(source, false))) {
        if (!word(r)) continue;
        const bool is = reads(r.target);
        if (is) same.push_back(r.id);
        (is ? picked : left).push_back(r.codes->part.At(0));
        if (is && r.target.find('/') == std::string_view::npos) alone.push_back(r.id);
    }
    if (std::none_of(picked.begin(), picked.end(), [&](char tag) { return left.find(tag) != std::string::npos; })) return false;
    if (rows == nullptr) return true;
    std::vector<std::string> marked;  // the parts of the rows marked XXX
    for (const Record& r : base_.Records(source)) {
        const char tag = r.codes == nullptr ? '\0' : r.codes->part.At(0);
        if (tag != '\0' && r.codes->sem.HasCode("XXX")) marked.push_back(r.codes->partText);
        const bool chosen = word(r) && picked.find(tag) != std::string::npos && left.find(tag) != std::string::npos;
        if (!chosen || (rare.find(tag) == std::string::npos && Holds(same, r.id))) out.push_back(r);
    }
    // The sense for a line without a cue is the one marked XXX. Where a row of another reading has it, it is the first row left
    // without a cue, or else the first the rows give this reading alone.
    for (const char tag : picked) {
        Record* plain = nullptr;
        const auto rank = [&](const Record& r) { return (r.rule == 0 ? 2 : 0) + (Holds(alone, r.id) ? 1 : 0); };
        bool kept = false;
        for (Record& r : out) {
            if (r.codes->part.At(0) != tag) continue;
            kept = kept || r.codes->sem.HasCode("XXX");
            if (plain == nullptr || rank(r) > rank(*plain)) plain = &r;
        }
        if (kept || plain == nullptr) continue;
        // A mark on a row that inflects otherwise chose nothing here (とおす beside かよう).
        const char row = plain->codes->part.At(3);
        if (rare.find(tag) == std::string::npos && std::none_of(marked.begin(), marked.end(), [&](const std::string& part) {
                return part.starts_with(tag) && (tag != 'M' || (part.size() > 3 && part[3] == row));
            })) {
            continue;
        }
        plain->rule = 0;
        plain->codes = plain->codes->withXXX;
    }
    *rows = std::move(out);
    return true;
}

void Snapshot::BaseCandidatesRead(std::string_view text, LookupMode mode, const LookupContext& ctx, std::vector<Candidate>& list,
                                  int& found) const {
    BaseCandidatesOf(text, mode, ctx, list, found, [&](int k, std::string_view source, auto&& take) {
        std::vector<Record> chosen;
        const std::string stem = ctx.stems == nullptr ? std::string() : StemReadingOver(*ctx.stems, text, source);
        if (!(!stem.empty() && StemRows(stem, text, source, &chosen)) && (ctx.read == nullptr || !ReadBy(*ctx.read, text, source, k, chosen))) {
            base_.EachRecord(k, take);
            return;
        }
        for (const Record& r : chosen) {
            if (!take(r)) break;
        }
    });
}

}  // namespace hdTrans::dict
