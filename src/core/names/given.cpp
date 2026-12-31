#include "core/names/given.h"

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/dict/builtin.h"
#include "core/names/historical.h"
#include "core/text/hangul.h"
#include "core/text/kana.h"
#include "core/text/utf8.h"

namespace hdTrans::names {

namespace {

constexpr RoCore kCores[] = {
    {"一郎", "イチロウ", "いちろう", "いちろう"}, {"一朗", "", "", "いちろう"},   {"一郎", "イチロー", "", "いちろう"},
    {"二郎", "", "", "じろう"},                   {"次郎", "ジロウ", "", "じろう"}, {"次郎", "ジロー", "", "じろう"},
    {"三郎", "サブロウ", "", "さぶろう"},         {"三郎", "サブロー", "", "さぶろう"},
    {"太郎", "タロウ", "", "たろう"},             {"太郎", "タロー", "", "たろう"},
    {"四郎", "シロウ", "", "しろう"},             {"五郎", "ゴロウ", "", "ごろう"},
    {"六郎", "ロクロウ", "", "ろくろう"},         {"七郎", "シチロウ", "", "しちろう"},
    {"八郎", "ハチロウ", "", "はちろう"},         {"九郎", "", "", "くろう"},
    {"十郎", "ジュウロウ", "", "じゅうろう"},
};

// The value of kanji in the rows of a sorted builtin table (dict::internal::SortedRows).
std::string_view ValueOf(std::span<const std::string_view> rows, char32_t kanji) {
    std::string key;
    text::AppendRune(key, kanji);
    return dict::internal::SortedValue(rows, key);
}

// The Korean of a one-kanji person of the name layer (呉 쿠레), "" for none.
std::string AloneReading(const dict::Snapshot& snap, std::string_view kanji) {
    for (const dict::Record& r : snap.NameRecords(kanji)) {
        if (r.codes != nullptr && r.codes->sem.HasCode("QPN") && text::AllSyllables(r.target)) return std::string(r.target);
    }
    return {};
}

// The Korean of kanji in the given names that join it to a core other than skip, the most
// frequent, from the name layer, else from the base dictionary; "" for none.
std::string LayerReading(const dict::Snapshot& snap, std::string_view kanji, std::string_view skip, bool base) {
    std::map<std::string, int> votes;
    std::vector<std::string> order;
    std::string_view last;
    for (const RoCore& c : kCores) {
        if (c.kanji == skip || c.kanji == last) continue;
        last = c.kanji;
        const std::string tail = text::FromKana(c.kana, text::Preset::FanShort);
        const std::string longTail = text::FromKana(c.kana, text::Preset::Fan);
        const std::string key = std::string(kanji) + std::string(c.kanji);
        for (const dict::Record& r : base ? snap.Base().Records(key) : snap.NameRecords(key)) {
            if (r.codes == nullptr || !r.codes->sem.HasCode("QPN") || !text::AllSyllables(r.target)) {
                continue;
            }
            for (const std::string& t : {tail, longTail}) {
                if (r.target.size() <= t.size() || !r.target.ends_with(t)) continue;
                const std::string head = text::WithoutNameLongVowels(r.target.substr(0, r.target.size() - t.size()), false);
                if (votes[head]++ == 0) order.push_back(head);
                break;
            }
        }
    }
    std::string best;
    for (const std::string& h : order) {
        if (best.empty() || votes[h] > votes[best]) best = h;
    }
    return best;
}

}  // namespace

std::span<const RoCore> RoCores() { return kCores; }

std::string RoGivenName(const dict::Snapshot& snap, std::string_view kanji, const RoCore& core) {
    const std::string tail = text::FromKana(core.kana, text::Preset::FanShort);
    for (const bool base : {false, true}) {
        if (std::string head = LayerReading(snap, kanji, core.kanji, base); !head.empty()) return head + tail;
    }
    if (text::RuneCount(kanji) != 1) return {};
    const char32_t c = text::DecodeRune(kanji).cp;
    const std::string_view head = internal::HeadReading(c);
    const std::string headWritten = head.empty() ? std::string() : text::FromKana(head, text::Preset::FanShort, true);
    if (const std::string alone = AloneReading(snap, kanji); !alone.empty() && alone.starts_with(headWritten)) {
        return alone + tail;
    }
    std::string_view kana = head;
    if (kana.empty()) kana = CommonNamePrefix(kanji);
    if (kana.empty()) kana = internal::OnReading(c);
    if (kana.empty()) return {};
    return text::FromKana(std::string(kana) + std::string(core.kana), text::Preset::FanShort, true);
}

namespace internal {

std::string_view HeadReading(char32_t kanji) {
    static const auto rows = dict::internal::SortedRows("name_heads.tsv");
    return ValueOf(rows, kanji);
}

std::string_view NameKana(char32_t kanji, bool tail) {
    static const auto rows = dict::internal::SortedRows("name_kana.tsv");
    const std::string_view value = ValueOf(rows, kanji);
    const std::size_t tab = value.find('\t');
    if (tab == std::string_view::npos) return {};
    return tail ? value.substr(tab + 1) : value.substr(0, tab);
}

std::string_view OnReading(char32_t kanji);

std::string GuessedName(std::string_view kanji, bool fallback, bool boxed) {
    if (text::RuneCount(kanji) != 2) return {};
    const text::Rune a = text::DecodeRune(kanji);
    const text::Rune b = text::DecodeRune(kanji.substr(a.size));
    // With fallback (a run an honorific or a person frame shows to be a name), a first kanji no two-kanji
    // name of the dictionaries starts with takes the reading names start with (鯨 くじら: 鯨木 쿠지라키),
    // and then its first on reading (凶 きょう: 凶真 쿄마), not the Korean sound of the hanja, which a
    // Japanese name is not read with. The last kanji needs a name's reading (太尉, 老害 are words).
    std::string_view head = NameKana(a.cp, false), tail = NameKana(b.cp, true);
    // A head reading of one kana says little (兎 う); the on reading comes before it.
    if (fallback && head.empty() && text::RuneCount(HeadReading(a.cp)) >= 2) head = HeadReading(a.cp);
    if (fallback && head.empty()) head = OnReading(a.cp);
    // In a name box, which holds a name whole, a last kanji that ends no two-kanji name of the dictionaries
    // takes the reading names start it with, and then its on reading (綺衣 きい; spec LEX-6060).
    if (fallback && boxed && tail.empty()) tail = NameKana(b.cp, false);
    if (fallback && boxed && tail.empty()) tail = OnReading(b.cp);
    if (head.empty() || tail.empty()) return {};
    return text::FromKana(std::string(head) + std::string(tail), text::Preset::FanShort, true);
}

std::optional<Part> NamePart(std::string_view kanji) {
    static const auto rows = dict::internal::SortedRows("name_parts.tsv");
    const std::string_view value = dict::internal::SortedValue(rows, kanji);
    const std::size_t tab = value.find('\t');
    if (tab == std::string_view::npos) return {};
    return Part{value.substr(0, tab), value.substr(tab + 1).starts_with("surname"), value.ends_with("\tone")};
}

std::string GuessedGiven(std::string_view kanji) {
    if (text::RuneCount(kanji) == 2) return GuessedName(kanji);
    if (text::RuneCount(kanji) != 3) return {};
    const text::Rune a = text::DecodeRune(kanji), b = text::DecodeRune(kanji.substr(a.size));
    const text::Rune c = text::DecodeRune(kanji.substr(a.size + b.size));
    const std::string_view head = NameKana(a.cp, false), tail = NameKana(c.cp, true);
    std::string_view middle = NameKana(b.cp, true);
    if (middle.empty()) middle = NameKana(b.cp, false);
    if (head.empty() || middle.empty() || tail.empty()) return {};
    return text::FromKana(std::string(head) + std::string(middle) + std::string(tail), text::Preset::FanShort, true);
}

std::string_view OnReading(char32_t kanji) {
    static const auto rows = dict::internal::SortedRows("kanji_on.tsv");
    return ValueOf(rows, kanji);
}

}  // namespace internal

}  // namespace hdTrans::names
