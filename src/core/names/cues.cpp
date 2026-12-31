// Speaker labels, honorifics and the evidence of a single run: the script formats
// (OutputLine, Ren'Py, KiriKiri, TyranoScript), the plain-text forms (【名】, [名]:,
// 名「」, 名：), the speaker cues of a line and the name runs of a line.
#include <algorithm>
#include <array>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/dict/classes.h"
#include "core/dict/codes.h"
#include "core/names/chars.h"
#include "core/names/given.h"
#include "core/names/labels.h"
#include "core/names/registry.h"
#include "core/names/name_cues.h"
#include "core/pipeline/sound.h"
#include "core/text/hangul.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"
#include "core/word/conjugation.h"

namespace hdTrans::names {

using namespace internal;

namespace {

bool Has(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }

// The semantic codes of animals, birds, fish, reptiles, insects and other creatures.
constexpr std::array<std::string_view, 8> kCreatureCodes = {"QAA", "QAB", "QAC", "QAD", "QAE", "QAF", "QAG", "QAH"};
bool AnyRuneOf(std::string_view s, bool (*pred)(char32_t)) {
    for (std::size_t i = 0; i < s.size();) {
        const text::Rune r = RuneAt(s, i);
        if (pred(r.cp)) return true;
        i += r.size;
    }
    return false;
}

bool IsParticleRune(char32_t c) {
    for (const std::string_view p : dict::ClassMembers(HDTRANS_CLASS("particle.after-name"))) {
        if (FirstRune(p).cp == c) return true;
    }
    return false;
}

// labelRolePattern: ？ ? （ or a digit, a Latin or full-width letter A-F at the end, or X の Y
// with X and Y not hiragana.
bool LabelRolePattern(std::string_view p) {
    if (AnyRuneOf(p, [](char32_t c) { return InRunes(c, "？?（") || (c >= '0' && c <= '9') || (c >= 0xFF10 && c <= 0xFF19); })) {
        return true;
    }
    if (!p.empty()) {
        const char32_t last = RuneBefore(p, p.size()).cp;
        if (InRunes(last, "ＡＢＣＤＥＦ") || (last >= 'A' && last <= 'F')) return true;
    }
    std::vector<char32_t> rs;
    for (std::size_t i = 0; i < p.size();) {
        const text::Rune r = RuneAt(p, i);
        rs.push_back(r.cp);
        i += r.size;
    }
    for (std::size_t i = 0; i + 2 < rs.size(); i++) {
        if (!IsHiragana(rs[i]) && rs[i + 1] == 0x306E && !IsHiragana(rs[i + 2])) return true;
    }
    return false;
}

// Matches of the script and plain-text label forms. A form matches at the start of the
// line; \s is the ASCII white space of the patterns.

std::size_t SkipSpace(std::string_view s, std::size_t p) {
    while (p < s.size() && IsPatternSpace(static_cast<unsigned char>(s[p]))) p++;
    return p;
}

bool IsWordByte(char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

std::size_t WordEnd(std::string_view s, std::size_t p) {
    while (p < s.size() && IsWordByte(s[p])) p++;
    return p;
}

// OutputLine\(\s*"([^"]*)"\s*,\s*NULL, unanchored.
bool OutputLineForm(std::string_view line, std::string& label) {
    static constexpr std::string_view kCall = "OutputLine(";
    for (std::size_t pos = 0; pos < line.size(); pos++) {
        if (!line.substr(pos).starts_with(kCall)) continue;
        std::size_t p = SkipSpace(line, pos + kCall.size());
        if (p >= line.size() || line[p] != '"') continue;
        const std::size_t close = line.find('"', p + 1);
        if (close == std::string_view::npos) continue;
        const std::string_view group = line.substr(p + 1, close - p - 1);
        p = SkipSpace(line, close + 1);
        if (p >= line.size() || line[p] != ',') continue;
        p = SkipSpace(line, p + 1);
        if (!line.substr(p).starts_with("NULL")) continue;
        label = std::string(group);
        return true;
    }
    return false;
}

// ^\s*define\s+(\w+)\s*=\s*Character\(\s*(?:_\(\s*)?["']([^"']+)["']
bool RenpyDefine(std::string_view line, std::string& actor, std::string& name) {
    std::size_t p = SkipSpace(line, 0);
    if (!line.substr(p).starts_with("define")) return false;
    const std::size_t afterKeyword = SkipSpace(line, p + 6);
    if (afterKeyword == p + 6) return false;
    p = afterKeyword;
    const std::size_t wordEnd = WordEnd(line, p);
    if (wordEnd == p) return false;
    actor = std::string(line.substr(p, wordEnd - p));
    p = SkipSpace(line, wordEnd);
    if (p >= line.size() || line[p] != '=') return false;
    p = SkipSpace(line, p + 1);
    if (!line.substr(p).starts_with("Character(")) return false;
    p = SkipSpace(line, p + 10);
    if (line.substr(p).starts_with("_(")) p = SkipSpace(line, p + 2);
    if (p >= line.size() || (line[p] != '"' && line[p] != '\'')) return false;
    p++;
    std::size_t q = p;
    while (q < line.size() && line[q] != '"' && line[q] != '\'') q++;
    if (q == p || q >= line.size()) return false;
    name = std::string(line.substr(p, q - p));
    return true;
}

// ^\s*(\w+)\s+"
bool RenpySay(std::string_view line, std::string& actor) {
    const std::size_t p = SkipSpace(line, 0);
    const std::size_t wordEnd = WordEnd(line, p);
    if (wordEnd == p) return false;
    const std::size_t spaceEnd = SkipSpace(line, wordEnd);
    if (spaceEnd == wordEnd || spaceEnd >= line.size() || line[spaceEnd] != '"') return false;
    actor = std::string(line.substr(p, wordEnd - p));
    return true;
}

// ^\s*(?:\[|@)(?:name|nm)\s+(?:text|t)="([^"]+)"
bool KagName(std::string_view line, std::string& label) {
    std::size_t p = SkipSpace(line, 0);
    if (p >= line.size() || (line[p] != '[' && line[p] != '@')) return false;
    p++;
    if (line.substr(p).starts_with("name")) {
        p += 4;
    } else if (line.substr(p).starts_with("nm")) {
        p += 2;
    } else {
        return false;
    }
    const std::size_t spaceEnd = SkipSpace(line, p);
    if (spaceEnd == p) return false;
    p = spaceEnd;
    if (line.substr(p).starts_with("text=")) {
        p += 5;
    } else if (line.substr(p).starts_with("t=")) {
        p += 2;
    } else {
        return false;
    }
    if (p >= line.size() || line[p] != '"') return false;
    p++;
    const std::size_t close = line.find('"', p);
    if (close == std::string_view::npos || close == p) return false;
    label = std::string(line.substr(p, close - p));
    return true;
}

// ^#([^\s#:]{1,16})\s*$
bool TyranoName(std::string_view line, std::string& label) {
    if (line.empty() || line[0] != '#') return false;
    std::size_t p = 1, n = 0;
    while (p < line.size()) {
        const text::Rune r = RuneAt(line, p);
        if (IsPatternSpace(r.cp) || r.cp == '#' || r.cp == ':') break;
        p += r.size;
        n++;
    }
    if (n < 1 || n > 16 || SkipSpace(line, p) != line.size()) return false;
    label = std::string(line.substr(1, p - 1));
    return true;
}

// ^\s*(?:【([^【】]{1,16})】|\[([^\[\]]{1,16})\]\s*[:：])
bool BracketName(std::string_view line, std::string& label) {
    const std::size_t p = SkipSpace(line, 0);
    if (line.substr(p).starts_with("【")) {
        const std::size_t start = p + std::string_view("【").size();
        std::size_t q = start, n = 0;
        while (q < line.size()) {
            const text::Rune r = RuneAt(line, q);
            if (r.cp == U'【' || r.cp == U'】') break;
            q += r.size;
            n++;
        }
        // A field of a status window, a value after the bracket (【力】　16, 【MP】 7), names no speaker
        // (spec LEX-5175).
        if (n >= 1 && n <= 16 && line.substr(q).starts_with("】") && !StatusValueAt(line.substr(q + std::string_view("】").size()))) {
            label = std::string(line.substr(start, q - start));
            return true;
        }
    }
    if (p < line.size() && line[p] == '[') {
        std::size_t q = p + 1, n = 0;
        while (q < line.size() && line[q] != '[' && line[q] != ']') {
            q += RuneAt(line, q).size;
            n++;
        }
        if (n >= 1 && n <= 16 && q < line.size() && line[q] == ']') {
            const std::size_t after = SkipSpace(line, q + 1);
            if (line.substr(after).starts_with(":") || line.substr(after).starts_with("：")) {
                label = std::string(line.substr(p + 1, q - p - 1));
                return true;
            }
        }
    }
    return false;
}

// Whether line opens with a bracketed label of one to sixteen characters (【力】, 【ジョブ】) and text after it
// on the same line that opens no quote, set in rest (16, 無し, 傭兵見習い).
bool BracketField(std::string_view line, std::string_view& rest) {
    const std::size_t p = SkipSpace(line, 0);
    if (!line.substr(p).starts_with("【")) return false;
    const std::size_t close = line.find("】", p);
    if (close == std::string_view::npos) return false;
    const std::size_t n = RuneCount(line.substr(p + std::string_view("【").size(), close - p - std::string_view("【").size()));
    if (n < 1 || n > 16) return false;
    rest = line.substr(close + std::string_view("】").size());
    while (rest.starts_with(" ") || rest.starts_with("　") || rest.starts_with("\t")) rest.remove_prefix(rest.starts_with("　") ? std::string_view("　").size() : 1);
    while (!rest.empty() && (rest.back() == '\r' || rest.back() == ' ')) rest.remove_suffix(1);
    return !rest.empty() && !rest.starts_with("「") && !rest.starts_with("『");
}


// ^\s*([^\s「」『』【】\[\]（）：:。、！？!?…]{1,16})\s*(?:[「『]|[:：])
bool QuoteName(std::string_view line, std::string& label) {
    static constexpr std::u32string_view kExcluded = U"「」『』【】[]（）：:。、！？!?…";
    const std::size_t p = SkipSpace(line, 0);
    std::size_t q = p, n = 0;
    while (q < line.size()) {
        const text::Rune r = RuneAt(line, q);
        if (IsPatternSpace(r.cp) || kExcluded.find(r.cp) != std::u32string_view::npos) break;
        q += r.size;
        n++;
    }
    if (n < 1 || n > 16) return false;
    const std::size_t after = SkipSpace(line, q);
    if (after >= line.size()) return false;
    const std::string_view rest = line.substr(after);
    if (!(rest.starts_with("「") || rest.starts_with("『") || rest.starts_with(":") || rest.starts_with("："))) return false;
    // A field of a status window (力：35, レベル：12) names no speaker (spec LEX-5175).
    if (StatusFieldAt(rest)) return false;
    // A speaker's quote ends the line; words after its closing bracket make the bracket a
    // title or ruby, not speech (精鋭「第八駆逐隊」、出撃せよ, 全「すべ」て). Punctuation, spaces
    // and an aside in parentheses may follow (田中「おはよう」。, 「…」（笑）).
    if (rest.starts_with("「") || rest.starts_with("『")) {
        const std::size_t close = rest.rfind(rest.starts_with("「") ? "」" : "』");
        if (close != std::string_view::npos && close > 0) {
            int aside = 0;
            for (std::string_view tail = rest.substr(close + std::string_view("」").size()); !tail.empty();) {
                const text::Rune r = text::DecodeRune(tail);
                if (r.size == 0) break;
                tail.remove_prefix(r.size);
                if (r.cp == U'（' || r.cp == U'(') aside++;
                if ((r.cp == U'）' || r.cp == U')') && aside > 0) aside--;
                if (aside == 0 && text::IsLetter(r.cp)) return false;
            }
        }
    }
    label = std::string(line.substr(p, q - p));
    return true;
}

// <[^>]*> removed.
std::string StripTags(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        if (s[i] == '<') {
            const std::size_t close = s.find('>', i + 1);
            if (close != std::string_view::npos) {
                i = close + 1;
                continue;
            }
        }
        out += s[i];
        i++;
    }
    return out;
}

// The speaker-cue form: ^[ 　]*([^\s「」『』、。！？…‥・]{2,6}?)(?:「|です[。！!、…‥ ]|です$|でち|っす|、(?:出撃|...))
// with (?m): ^ is a line start and $ a line end. Returns the label of a match at pos.
bool CueLabelChar(char32_t c) {
    static constexpr std::u32string_view kExcluded = U"「」『』、。！？…‥・";
    return !IsPatternSpace(c) && kExcluded.find(c) == std::u32string_view::npos;
}

bool CueAltAt(std::string_view s, std::size_t pos) {
    const std::string_view rest = s.substr(pos);
    if (rest.starts_with("「") || rest.starts_with("でち") || rest.starts_with("っす")) return true;
    if (rest.starts_with("です")) {
        const std::size_t after = pos + std::string_view("です").size();
        if (after == s.size() || s[after] == '\n') return true;
        static constexpr std::u32string_view kEnds = U"。！!、…‥ ";
        if (kEnds.find(RuneAt(s, after).cp) != std::u32string_view::npos) return true;
    }
    if (rest.starts_with("、")) {
        const std::string_view tail = rest.substr(std::string_view("、").size());
        if (dict::StartsWithMember(HDTRANS_CLASS("name.action-after"), tail) > 0) return true;
    }
    return false;
}

// Matches the speaker cue at the line start pos; the label on success.
bool CueAt(std::string_view s, std::size_t pos, std::string& label, std::size_t& end) {
    // Leading ASCII and ideographic spaces; the greedy prefix gives back spaces when the
    // label needs them.
    std::vector<std::size_t> starts{pos};
    for (std::size_t p = pos; p < s.size();) {
        const text::Rune r = RuneAt(s, p);
        if (r.cp != ' ' && r.cp != 0x3000) break;
        p += r.size;
        starts.push_back(p);
    }
    for (std::size_t k = starts.size(); k-- > 0;) {
        std::size_t p = starts[k], n = 0;
        while (p < s.size() && n < 6) {
            const text::Rune r = RuneAt(s, p);
            if (!CueLabelChar(r.cp)) break;
            p += r.size;
            n++;
            if (n >= 2 && CueAltAt(s, p)) {
                label = std::string(s.substr(starts[k], p - starts[k]));
                end = p;
                return true;
            }
        }
    }
    return false;
}

// Line starts of s: 0 and each position after a \n.
bool IsLineStart(std::string_view s, std::size_t pos) { return pos == 0 || s[pos - 1] == '\n'; }

// The run of a kanji run or of katakana as RunsOf reports it.
Run MakeRun(std::string_view s, std::size_t start, std::size_t end, bool kanji) {
    Run r;
    r.start = start;
    r.end = end;
    r.text = s.substr(start, end - start);
    r.kanji = kanji;
    return r;
}

}  // namespace

namespace internal {

namespace {

// The offset that CaptionLead reads s back to: 0 or the last line start where only caption marks precede the end, or
// the end of the character that stops it; npos for a bracket that does not close.
std::size_t LeadStart(std::string_view s) {
    // Read backwards from the end, so a line of words fails at its last character; a bracketed
    // group is skipped over at most kMaxCaptionGroup characters.
    char32_t open = 0;
    int inside = 0;
    for (std::size_t i = s.size(); i > 0;) {
        const text::Rune r = RuneBefore(s, i);
        if (r.cp == U'\n') return open == 0 ? i : std::string_view::npos;
        i -= r.size;
        if (open != 0) {
            if (r.cp == open) open = 0;
            if (++inside > kMaxCaptionGroup) return std::string_view::npos;
            continue;
        }
        inside = 0;
        if (r.cp == U')' || r.cp == U'）' || r.cp == U']' || r.cp == U'］') {
            open = r.cp == U')' ? U'(' : r.cp == U'）' ? U'（' : r.cp == U']' ? U'[' : U'［';
        } else if (text::IsLetter(r.cp) || text::IsDigit(r.cp) || InRunes(r.cp, "「」『』【】〈〉《｢｣(（[［、。，,")) {
            return i + r.size;
        }
    }
    return open == 0 ? 0 : std::string_view::npos;
}

}  // namespace

bool CaptionLead(std::string_view s) {
    const std::size_t at = LeadStart(s);
    return at == 0 || (at != std::string_view::npos && s[at - 1] == '\n');
}

bool TurnLead(std::string_view s, bool spaced) {
    const std::size_t at = LeadStart(s);
    if (at == std::string_view::npos) return false;
    if (at == 0 || s[at - 1] == '\n' || s.substr(0, at).ends_with("。")) return true;
    const std::string_view lead = s.substr(at);
    if (AnyRuneOf(lead, [](char32_t c) { return InRunes(c, "！？!?‼⁉｡♪♬≫》＞｠"); })) return true;
    // Before a space, words that trail off (そう… (林)), and in round brackets a closed quote or a word in hiragana, which
    // may end a clause. What brackets after a noun hold is a note on it (東京 (左)).
    const bool ends = lead.starts_with("…") || lead.starts_with("‥") ||
                      (spaced && (IsHiragana(RuneBefore(s, at).cp) || InRunes(RuneBefore(s, at).cp, "」』〉")));
    return ends && AnyRuneOf(lead, [](char32_t c) { return InRunes(c, " 　"); });
}

bool AngleQuoteAt(std::string_view before, std::string_view after) {
    if (!after.starts_with("≫")) return false;
    // A quote is no longer than a line of a caption.
    constexpr std::size_t kReach = 8 * static_cast<std::size_t>(kMaxCaptionGroup);
    before.remove_prefix(before.size() - std::min(before.size(), kReach));
    const std::size_t open = before.rfind("≪"), close = before.rfind("≫");
    return open != std::string_view::npos && (close == std::string_view::npos || close < open);
}

std::size_t CaptionLabelEnd(std::string_view line) {
    // The lead of caption marks and closed groups, read forwards; it must end in a group in round
    // brackets that holds no mark of a sentence.
    std::size_t end = 0, open = 0;
    for (std::size_t i = 0; i < line.size();) {
        const text::Rune r = RuneAt(line, i);
        const bool round = r.cp == U'(' || r.cp == U'（';
        if (round || r.cp == U'[' || r.cp == U'［') {
            const char32_t close = r.cp == U'(' ? U')' : r.cp == U'（' ? U'）' : r.cp == U'[' ? U']' : U'］';
            std::size_t at = i + r.size;
            int n = 0;
            while (at < line.size() && n <= kMaxCaptionGroup) {
                const text::Rune c = RuneAt(line, at);
                if (c.cp == close || c.cp == U'\n') break;
                at += c.size == 0 ? 1 : c.size;
                n++;
            }
            if (at >= line.size() || n > kMaxCaptionGroup || RuneAt(line, at).cp != close) break;
            if (round) open = i;
            i = at + RuneAt(line, at).size;
            if (round) end = i;
            continue;
        }
        if (r.cp == U'\n' || text::IsLetter(r.cp) || text::IsDigit(r.cp) || InRunes(r.cp, "「」『』【】〈〉《｢｣)）]］、。，,")) break;
        i += r.size == 0 ? 1 : r.size;
    }
    if (end == 0) return 0;
    const std::string_view inner = line.substr(open, end - open);
    if (AnyRuneOf(inner, [](char32_t c) { return InRunes(c, "「」『』、。！？!?…‥"); })) return 0;
    // A number in brackets numbers an item ((1)では, （２）が).
    if (AllRunes(inner, [](char32_t c) { return text::IsDigit(c) || InRunes(c, "()（）"); })) return 0;
    return SpeechAfterLabel(line.substr(end)) ? end : 0;
}

MarkedLabel MarkedLabelOf(std::string_view line) {
    // The caption marks before the label, then the label: a run without white space, brackets or marks of a sentence.
    constexpr int kMaxMarkedLabel = 12;
    std::size_t i = 0, begin = 0;
    int n = 0;
    while (i < line.size() && n <= kMaxMarkedLabel) {
        const text::Rune r = RuneAt(line, i);
        if (r.cp == U'≫' || r.cp == U'》') {
            std::size_t end = i + r.size;
            while (end < line.size() && InRunes(RuneAt(line, end).cp, " 　")) end += RuneAt(line, end).size;
            if (n > 0) return SpeechAfterMark(line.substr(end)) ? MarkedLabel{begin, i, end} : MarkedLabel{};
        } else if (text::IsLetter(r.cp) || (n > 0 && InRunes(r.cp, "・･＆&ー々〓"))) {
            if (n++ == 0) begin = i;
        } else if (n > 0 || r.cp == U'\n' || text::IsDigit(r.cp) || InRunes(r.cp, "「」『』【】〈〉《≪｢｣()（）[]［］、。，,")) {
            return {};
        }
        i += r.size == 0 ? 1 : r.size;
    }
    return {};
}

bool SpeechAfterMark(std::string_view rest) {
    return SpeechAfterLabel(rest) || rest.starts_with("で、") || rest.starts_with("が、");
}

namespace {

// BracketLabelAt for the brackets of opens (( and （, or [ and ［), each closed by its pair.
bool LabelInBracketsAt(std::string_view before, std::string_view after, bool square, bool lenticularOnly = false) {
    static constexpr std::string_view kLabelSeparators = "／/・･＆&，,：: 　";
    const std::string_view kStops = lenticularOnly ? "[]［］【】()（）\n「」『』、。！？!?…‥"
                                    : square       ? "[]［］()（）\n「」『』、。！？!?…‥"
                                                   : "()（）\n「」『』、。！？!?…‥";
    const char32_t half = square ? U'[' : U'(', full = square ? U'［' : U'（';
    // lenticularOnly takes a name box in lenticular brackets alone (【千里】「おはよう」; spec LEX-5941).
    const char32_t lenticular = lenticularOnly ? U'【' : full;
    std::size_t open = before.size();
    for (int n = 0; open > 0; n++) {
        const text::Rune r = RuneBefore(before, open);
        if (r.cp == half || r.cp == full || r.cp == lenticular) break;
        if (InRunes(r.cp, kStops) || n >= kMaxCaptionGroup) return false;
        open -= r.size;
    }
    if (open == 0) return false;
    const char32_t bracket = RuneBefore(before, open).cp;
    const char32_t closing = bracket == U'(' ? U')' : bracket == U'（' ? U'）' : bracket == U'[' ? U']' : bracket == U'【' ? U'】' : U'］';
    const std::string_view parts = before.substr(open);
    if (!parts.empty() && !InRunes(RuneBefore(parts, parts.size()).cp, kLabelSeparators)) return false;
    const std::string_view lead = before.substr(0, open - RuneBefore(before, open).size);
    if (!(square || lenticularOnly ? CaptionLead(lead) : TurnLead(lead, true))) return false;
    // A name box holds the name alone and opens the speech in quotes (【千里】「おはよう」; not 【節分任務:柊】節分拡張作戦
    // nor a heading alone, 【中】).
    if (lenticularOnly) {
        std::string_view box = after;
        box.remove_prefix(dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), box));
        if (bracket != U'【' || open != before.size() || !box.starts_with("】")) return false;
        // A colon may stand between the box and the quote (【筧】：「…」).
        std::string_view speech = TrimLineSpace(box.substr(std::string_view("】").size()));
        for (const std::string_view colon : {"：", ":"}) {
            if (speech.starts_with(colon)) speech = TrimLineSpace(speech.substr(colon.size()));
        }
        return speech.starts_with("「") || speech.starts_with("『");
    }
    // A label in square brackets opens the line: one after another group is a word of a list ([ガンガン] [いのち]).
    if (square && AnyRuneOf(lead, [](char32_t c) { return InRunes(c, ")）]］"); })) return false;
    std::string_view rest = after;
    rest.remove_prefix(dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), rest));
    if (!rest.empty() && !InRunes(FirstRune(rest).cp, kLabelSeparators) && FirstRune(rest).cp != closing) {
        return false;
    }
    for (std::size_t i = 0, n = 0; i < rest.size() && n <= static_cast<std::size_t>(kMaxCaptionGroup); n++) {
        const text::Rune r = text::DecodeRune(rest.substr(i));
        if (r.cp == closing) {
            // Speech follows a label; a word in brackets alone is a heading or an aside ((春)), and
            // one that a particle takes is a word of the sentence (（アヤメ）と呼ばれた).
            return SpeechAfterLabel(rest.substr(i + r.size));
        }
        if (InRunes(r.cp, kStops)) return false;
        i += r.size == 0 ? 1 : r.size;
    }
    return false;
}

}  // namespace

bool BracketLabelAt(std::string_view before, std::string_view after) { return LabelInBracketsAt(before, after, false); }

bool VoiceLabelAt(std::string_view before, std::string_view after) {
    const std::size_t n = dict::StartsWithMember(HDTRANS_CLASS("suffix.label-voice"), after);
    return n > 0 && BracketLabelAt(before, after.substr(n));
}

bool SquareLabelAt(std::string_view before, std::string_view after) { return LabelInBracketsAt(before, after, true); }

bool NameBoxAt(std::string_view before, std::string_view after) { return LabelInBracketsAt(before, after, true, true); }

bool GivenAsName(std::string_view after) {
    constexpr std::string_view kWords[] = {"と申します", "と申す", "っていいます", "って言います", "といいます", "と言います", "っていうの", "って言うの"};
    return std::any_of(std::begin(kWords), std::end(kWords), [&](std::string_view w) { return after.starts_with(w); });
}

bool SpeechAfterLabel(std::string_view rest) {
    while (rest.starts_with(" ") || rest.starts_with("　")) rest.remove_prefix(rest.starts_with(" ") ? 1 : std::string_view("　").size());
    if (rest.empty() || rest.starts_with("\n") || rest.starts_with("\r") || rest.starts_with("と") || rest.starts_with("って")) return false;
    // Brackets that end a quote are an aside in it (「ええっ！？（くらり）」).
    if (rest.starts_with("」") || rest.starts_with("』")) return false;
    // A particle of one kana that ends there attaches to the brackets ((人形)は、, (W)は西); one
    // that goes on in kana starts a word (はい, はっ, でも, では).
    const text::Rune first = RuneAt(rest, 0);
    if (!InRunes(first.cp, "はがをにのでもへや")) return true;
    const char32_t next = RuneAt(rest, first.size).cp;
    return IsHiragana(next) || InRunes(next, "ーｰ～〜");
}

bool PlainLabel(std::string_view p) {
    if (AllRunes(p, [](char32_t c) { return (IsNameRune(c) && !IsHiragana(c)) || InRunes(c, "・＆&？?"); })) return true;
    return AllRunes(p, IsHiragana) && RuneCount(p) <= 6;
}

bool LabelRole(std::string_view p) {
    if (dict::InClass(HDTRANS_CLASS("noun.label-role"), p) || LabelRolePattern(p)) return true;
    if (dict::EndsWithMember(HDTRANS_CLASS("suffix.label-role"), p) > 0) return true;
    for (const char c : p) {
        if (static_cast<unsigned char>(c) < 0x80) return true;
    }
    return false;
}

bool RoleLike(std::string_view t) {
    return dict::InClass(HDTRANS_CLASS("noun.role"), t) || (Has(t, "の") && !AllRunes(t, IsHiragana));  // の of a hiragana name (のぞみ)
}

bool ParentLabel(std::string_view p, std::string& x) {
    for (const std::string_view s : dict::ClassMembers(HDTRANS_CLASS("suffix.label-parent"))) {
        if (p.size() > s.size() && p.ends_with(s)) {
            const std::string_view head = p.substr(0, p.size() - s.size());
            if (AllRunes(head, IsNameRune)) {
                x = std::string(head);
                return true;
            }
        }
    }
    return false;
}

std::vector<std::string> LabelParts(std::string_view k) {
    std::vector<std::string> parts;
    std::string cur;
    bool any = false;
    for (std::size_t i = 0; i <= k.size();) {
        const text::Rune r = i < k.size() ? RuneAt(k, i) : text::Rune{0, 0};
        if (i == k.size() || InRunes(r.cp, "＆&・＝、")) {
            if (any) parts.push_back(cur);
            cur.clear();
            any = false;
        } else {
            cur.append(k.substr(i, r.size));
            any = true;
        }
        i += r.size == 0 ? 1 : r.size;
    }
    for (std::string& p : parts) {
        std::string_view t = TrimSpace(p);
        for (const std::string_view h : dict::ClassMembers(HDTRANS_CLASS("honorific.name"))) {
            if (t.size() > h.size() && t.ends_with(h)) {
                t.remove_suffix(h.size());
                break;
            }
        }
        p = std::string(t);
    }
    return parts;
}

std::vector<Run> RunsOf(std::string_view s) {
    std::vector<Run> out;
    for (std::size_t i = 0; i < s.size();) {
        const text::Rune c = RuneAt(s, i);
        if (IsKanji(c.cp)) {
            std::size_t j = i + c.size;
            while (j < s.size()) {
                const text::Rune d = RuneAt(s, j);
                if (IsKanji(d.cp)) {
                    j += d.size;
                    continue;
                }
                if (d.cp == 0x30CE) {  // ノ between kanji
                    const std::size_t e = j + d.size;
                    if (e < s.size() && IsKanji(RuneAt(s, e).cp)) {
                        j = e;
                        continue;
                    }
                }
                break;
            }
            out.push_back(MakeRun(s, i, j, true));
            i = j;
        } else if (IsKatakana(c.cp)) {
            std::size_t j = i + c.size;
            while (j < s.size() && IsKatakana(RuneAt(s, j).cp)) j += RuneAt(s, j).size;
            out.push_back(MakeRun(s, i, j, false));
            i = j;
        } else {
            i += c.size;
        }
    }
    return out;
}

std::vector<std::string> SpeakerCueLabels(std::string_view text) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::string label;
        std::size_t end = pos;
        if (IsLineStart(text, pos) && CueAt(text, pos, label, end)) {
            out.push_back(label);
            pos = end;
            continue;
        }
        pos++;
    }
    return out;
}

}  // namespace internal

std::vector<std::string> SpeakerCues(std::string_view text) { return internal::SpeakerCueLabels(text); }

// Whether the text of a field reads as speech: kana only or a sentence mark (おはよう, うん, 行こう！), not a
// value word of a status window (無し, カイト, 傭兵見習い).
bool SpeechField(std::string_view text) {
    bool hiragana = true;
    for (std::size_t i = 0; i < text.size();) {
        const text::Rune r = RuneAt(text, i);
        if (InRunes(r.cp, "。！？!?…")) return true;
        if (!IsHiragana(r.cp) && r.cp != U'ー' && r.cp != U'、' && r.cp != U'～') hiragana = false;
        i += r.size == 0 ? 1 : r.size;
    }
    return hiragana;
}

bool Registry::BracketField(std::string_view line, bool& value, std::string& name, bool& speech) {
    std::string_view rest;
    if (::hdTrans::names::BracketField(line, rest)) {
        value = StatusValueAt(rest);
        speech = !value && SpeechField(rest);
        const std::size_t open = line.find("【");
        const std::size_t close = line.find("】");
        name = std::string(line.substr(open + std::string_view("【").size(), close - open - std::string_view("【").size()));
        return true;
    }
    // A label of one to sixteen characters and a colon with text after it that opens no quote (名前：カイト,
    // 力：35) is a field of a status window in the same way.
    const std::size_t p = SkipSpace(line, 0);
    std::size_t colon = std::string_view::npos;
    for (const std::string_view c : {std::string_view("："), std::string_view(":")}) {
        const std::size_t at = line.find(c, p);
        if (at != std::string_view::npos && at < colon) colon = at;
    }
    if (colon == std::string_view::npos || colon == p) return false;
    const std::string_view label = line.substr(p, colon - p);
    // The marks are searched as whole characters, not as bytes of a UTF-8 set (名前, ジョブ hold bytes of 「).
    if (RuneCount(label) > 16) return false;
    for (const std::string_view mark : {" ", "　", "「", "『", "【"}) {
        if (label.find(mark) != std::string_view::npos) return false;
    }
    std::string_view after = line.substr(colon);
    const std::size_t width = after.starts_with("：") ? std::string_view("：").size() : 1;
    std::string_view text = after.substr(width);
    while (text.starts_with(" ") || text.starts_with("　")) text.remove_prefix(text.starts_with("　") ? std::string_view("　").size() : 1);
    if (text.empty() || text.starts_with("「") || text.starts_with("『")) return false;
    value = StatusFieldAt(after);
    speech = !value && SpeechField(text);
    name = std::string(label);
    return true;
}

std::string Registry::Label(std::string_view line, bool& script) {
    script = false;
    std::string label;
    if (OutputLineForm(line, label)) {
        script = true;
        return std::string(TrimSpace(StripTags(label)));
    }
    std::string actor, name;
    if (RenpyDefine(line, actor, name)) {
        SetActor(actor, name);
        return "";
    }
    if (RenpySay(line, actor)) {
        const auto known = actors_.find(actor);
        if (known != actors_.end() && !known->second.empty()) {
            script = true;
            return known->second;
        }
    }
    if (KagName(line, label)) {
        script = true;
        return label;
    }
    if (TyranoName(line, label)) {
        script = true;
        return label;
    }
    if (BracketName(line, label)) {
        const std::string joined(TrimSpace(label));
        if (PlainLabel(joined)) return joined;
    }
    if (QuoteName(line, label) && PlainLabel(label)) return label;
    return "";
}

DictFlags Registry::Flags(std::string_view s) {
    const auto cached = flags_.find(std::string(s));
    if (cached != flags_.end()) return cached->second;
    DictFlags f;
    if (snap_ != nullptr && !s.empty()) {
        bool roleSem = false;
        for (const dict::Candidate& rec : snap_->RetrieveRecords(s, dict::LookupMode::General)) {
            if (rec.codes == nullptr) continue;
            f.records++;
            const std::string_view sem = rec.codes->sem.Text(), attr = rec.codes->gram.Text();
            if (sem.starts_with("QPN") || attr.starts_with("Wa") || attr.starts_with("Wb")) {
                f.person = true;
                f.surname = f.surname || attr.starts_with("Wa");
                f.given = f.given || attr.starts_with("Wb");
            } else if (sem.starts_with("QCT")) {
                f.city = true;
            } else {
                f.common = true;
                const std::string_view part = rec.codes->partText;
                f.word = f.word || (!Has(attr, "On") && !part.starts_with("M4") && !part.starts_with("H7"));
                f.place = f.place || Has(sem, "VPl");
                if (part.starts_with("N12") || part.starts_with("I12")) {
                    f.pronoun = true;
                } else if (Has(sem, "VHn")) {
                    f.human = true;
                }
                f.thing = f.thing || part.starts_with("E3") || Has(sem, "VAm") || Has(sem, "QAM") || Has(sem, "VFd") ||
                          std::any_of(kCreatureCodes.begin(), kCreatureCodes.end(), [&](std::string_view c) { return Has(sem, c); });
                // A person, profession or animal noun, or a pronoun (オレ, 俺).
                if (!Has(attr, "On") && (Has(sem, "VHn") || Has(sem, "UAq") || Has(sem, "QAA") || Has(sem, "QAB") ||
                                         rec.codes->partText.starts_with("N12"))) {
                    roleSem = true;
                }
            }
        }
        // The words of the plain dictionaries count as the base dictionary's do (ギア,
        // 艦載機): a name is a word of no dictionary, or one that reads as a person.
        for (const dict::UserEntry* e : snap_->TextPlain().Search(s, dict::LookupMode::General)) {
            if (e->key != s || e->nameLayer || e->kana || e->codes == nullptr) continue;
            f.records++;
            const std::string_view sem = e->codes->sem.Text(), attr = e->codes->gram.Text();
            if (sem.starts_with("QPN") || attr.starts_with("Wa") || attr.starts_with("Wb")) {
                f.person = true;
                f.surname = f.surname || attr.starts_with("Wa");
                f.given = f.given || attr.starts_with("Wb");
            } else if (sem.starts_with("QCT")) {
                f.city = true;
            } else {
                f.common = true;
                f.word = f.word || (!e->codes->gram.Contains("On") && !e->codes->partText.starts_with("M4") &&
                                    !e->codes->partText.starts_with("H7"));
                if (e->codes->partText.starts_with("N12")) roleSem = true;
            }
        }
        f.role = roleSem && !f.person && !f.city;
        for (const dict::Record& rec : snap_->NameRecords(s)) {
            if (rec.codes == nullptr || !rec.codes->sem.Text().starts_with("QPN")) continue;
            const std::string_view attr = rec.codes->gram.Text();
            f.layerSurname = f.layerSurname || attr.starts_with("Wa");
            f.layerGiven = f.layerGiven || attr.starts_with("Wb");
            if (f.layerName.empty() && IsHangulText(rec.target)) f.layerName = std::string(rec.target);
        }
        if (const auto part = f.records == 0 && f.layerName.empty() ? internal::NamePart(s) : std::nullopt) {
            (part->surname ? f.partSurname : f.partGiven) = true;
            f.partOne = part->one;
        }
    }
    flags_[std::string(s)] = f;
    return f;
}

// Whether the dictionaries have t only as words that are no noun: base records whose part is
// none of the noun parts (N, I), no person, place or name-layer person record, and no plain
// entry (大丈夫, but not 昨日, 猫 or 愛).
bool Registry::NoNounWord(std::string_view t) {
    if (snap_ == nullptr) return false;
    const DictFlags f = Flags(t);
    if (!f.common || f.person || f.city || f.layerSurname || f.layerGiven) return false;
    bool any = false;
    for (const dict::Candidate& rec : snap_->RetrieveRecords(t, dict::LookupMode::General)) {
        if (rec.codes == nullptr) continue;
        const std::string_view part = rec.codes->partText;
        if (part.empty() || part[0] == 'N' || part[0] == 'I') return false;
        any = true;
    }
    for (const dict::UserEntry* e : snap_->TextPlain().Search(t, dict::LookupMode::General)) {
        if (e->key == t && !e->kana) return false;
    }
    return any;
}

std::string Registry::HonorificRun(std::string_view line, const Run& run) {
    std::string t(run.text);
    std::size_t start = run.start, end = run.end;
    std::string_view rest = line.substr(end);
    std::string_view h = rest.substr(0, dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), rest));
    if (h.empty()) {
        for (const std::string_view k : dict::ClassMembers(HDTRANS_CLASS("honorific.kanji-name"))) {
            if (t.size() > k.size() && std::string_view(t).ends_with(k)) {
                h = k;
                break;
            }
        }
        // A title of a person in the same kanji run (関芳弘文部科学相, 山田一郎容疑者), and a 元, 前 or 現 before it
        // (安倍晋三元首相): the run before them is the person, unless it is a common word (日本選手, 地元議員; spec
        // LEX-6901).
        bool titled = false;
        if (h.empty() && run.kanji) {
            for (const std::string_view k : dict::ClassMembers(HDTRANS_CLASS("name.title-after"))) {
                if (k.size() > h.size() && t.size() > k.size() && AllRunes(k, IsKanji) && std::string_view(t).ends_with(k)) h = k;
            }
            titled = !h.empty();
        }
        if (h.empty() || Flags(t).records > 0) return "";
        t.erase(t.size() - h.size());
        end -= h.size();
        if (titled) {
            const std::size_t p = dict::EndsWithMember(HDTRANS_CLASS("name.title-prefix"), t);
            if (p > 0 && p < t.size()) {
                t.erase(t.size() - p);
                end -= p;
            }
            const DictFlags ft = Flags(t);
            if (RuneCount(t) < 2 || (ft.records > 0 && !ft.person)) return "";
            // A full name of the name layer, or a surname and a given name, before a title is the person after one
            // title.
            const bool split = LayerPerson(t) || !GivenSplit(t).second.empty();
            if (split) titled_.insert(t);
            // A surname of one kanji and a given name, which GivenSplit does not split, keep the reading of their
            // words (菅勝選手 칸 마사루, not 칸카츠 as one name).
            if (!split) {
                const std::size_t one = RuneAt(t, 0).size;
                const DictFlags fx = Flags(std::string_view(t).substr(0, one)), fy = Flags(std::string_view(t).substr(one));
                if ((fx.surname || fx.layerSurname) && (fy.given || fy.layerGiven) && !fy.role) return "";
            }
        }
        rest = line.substr(end);
    }
    if (start > 0) {
        const char32_t prev = RuneBefore(line, start).cp;
        if (prev == U'お' || prev == U'ご') return "";
    }
    // A dictionary word that starts before the run and ends with it takes the honorific
    // (笑い飯さん, 笑(わら)い飯さん: 笑い飯, not 飯); a kana reading in parentheses inside it is
    // passed over.
    std::string word(line.substr(start, end - start));
    for (std::size_t from = start, n = 0; from > 0 && n < 6; n++) {
        text::Rune r = RuneBefore(line, from);
        if (r.cp == U')' || r.cp == U'）') {
            std::size_t open = from - r.size;
            while (open > 0 && (IsHiragana(RuneBefore(line, open).cp) || IsKatakana(RuneBefore(line, open).cp))) open -= RuneBefore(line, open).size;
            const text::Rune o = open > 0 ? RuneBefore(line, open) : text::Rune{};
            if (open == from - r.size || (o.cp != U'(' && o.cp != U'（')) break;
            from = open - o.size;
            r = from > 0 ? RuneBefore(line, from) : text::Rune{};
        }
        if (r.size == 0 || r.size > from || !IsNameRune(r.cp)) break;
        from -= r.size;
        std::string head;
        text::AppendRune(head, r.cp);
        word = head + word;
        if (Flags(word).records > 0) return "";
    }
    const char32_t next = FirstRune(rest.substr(h.size())).cp;
    // A site, company or office before the honorific is no person (アルファ社様, 編集部様), and neither is a
    // katakana run with 様 whose sentence goes on to a word of publishing (ノベルポート様に掲載; spec LEX-5260).
    if (dict::EndsWithMember(HDTRANS_CLASS("noun.organization"), t) > 0) return "";
    if (!run.kanji && (h == "様" || h == "さま")) {
        const std::string_view after = rest.substr(h.size());
        for (std::size_t i = 0; i < after.size();) {
            const text::Rune r = RuneAt(after, i);
            if (InRunes(r.cp, "。！？!?」』\n")) break;
            if (dict::StartsWithMember(HDTRANS_CLASS("verb.publish"), after.substr(i)) > 0) return "";
            i += r.size == 0 ? 1 : r.size;
        }
    }
    if (next == U'ゃ' || next == U'ゅ' || next == U'ょ') return "";
    // After a word that is no noun, name or place (大丈夫 G8U0), the ちゃんと is the adverb, not
    // the honorific and a particle: an honorific follows a noun (猫ちゃんと, 連装砲ちゃんと).
    if (h == "ちゃん" && next == U'と' && NoNounWord(t)) return "";
    // A verb stem whose conjugation the kana of the honorific start is the verb (行くんか 行く,
    // 出さんか 出さない), unless a particle or a comma after the honorific makes it one (歩くんが).
    if (run.kanji && snap_ != nullptr && !InRunes(next, "がはをにのともへ、")) {
        dict::LookupContext ctx;
        ctx.plain = &snap_->Plain();
        const std::string text = t + std::string(rest);
        for (const dict::Candidate& c : snap_->GetWordInfo(text, dict::LookupMode::General, ctx).list) {
            if (c.source != t || c.codes == nullptr || c.codes->partText.size() != 4 || c.codes->partText[0] != 'M') continue;
            for (int branch = 0; branch < word::kConjugationBranches; branch++) {
                const std::string_view conj = word::Conjugation(c.codes->partText[3] - '0', branch);
                if (!conj.empty() && conj.find_first_of("(X") == std::string_view::npos && rest.starts_with(conj)) return "";
            }
        }
    }
    const std::string th = t + std::string(h);
    if (AllRunes(th, IsKanji) && Flags(th).records > 0) return "";
    const bool single = RuneCount(t) == 1 && AllRunes(t, IsKanji);
    if ((h == "たん" || h == "はん" || h == "っち") && (single || InRunes(next, "だでじや"))) return "";
    if (RoleLike(t)) return "";
    if (single && (h == "くん" || h == "さん" || h == "たん") && InRunes(next, "だでじなよ")) return "";
    const std::size_t n = RuneCount(t);
    if ((run.kanji && n <= 4 && AllRunes(t, IsKanji)) || (!run.kanji && n >= 2 && n <= 12)) return t;
    return "";
}

// Whether the name layer reads t as a person with a Hangul that is no Korean of its words
// (東雲 시노노메 beside 새벽, but 店員 점원, 猫 고양이), and t is no person, profession,
// animal or thing noun.
bool Registry::LayerReading(std::string_view t) {
    const DictFlags f = Flags(t);
    if (f.layerName.empty() || f.role || f.thing || f.pronoun || f.human || RoleLike(t)) return false;
    return Words(t).count(f.layerName) == 0;
}

// Whether the hiragana run is a form of a base-dictionary verb or adjective that ends a
// predicate: an adjective stem and い (あおい), or a verb stem and one kana of the u row
// (かおる). The 連用 form, which also makes nouns (つぐみ, のぞみ), does not count.
bool Registry::PredicateForm(std::string_view run) {
    if (snap_ == nullptr) return false;
    const dict::Dict& base = snap_->Base();
    const text::Rune last = RuneBefore(run, run.size());
    if (last.size == 0 || last.size >= run.size()) return false;
    const bool adjective = last.cp == U'い';
    if (!adjective && !InRunes(last.cp, "うくぐすつぬぶむる")) return false;
    const int k = base.Find(run.substr(0, run.size() - last.size));
    if (k < 0) return false;
    bool found = false;
    base.EachRecord(k, [&](const dict::Record& rec) {
        found = rec.codes != nullptr && rec.codes->part.Tag() == (adjective ? 'H' : 'M');
        return !found;
    });
    return found;
}

// Whether said, the rest of the clause after the particle of a bare common-word name, starts with what
// is said of a person as a word of its own: a coming or going (name.bare-person-move), a trait of a
// person (adjective.character) or, after は (topic), a question for a person that ends the clause
// (name.person-question: なぎさって誰？). A member that starts a longer dictionary word of another
// class is none (きたない, いっぱい, いきなり, くるくる; 優しさ), nor is a trait in its adverb form before
// another predicate, which tells how that one goes (鈍く光った, 素直に頷いた; spec LEX-6300).
bool Registry::PersonSaidAt(std::string_view said, bool topic) {
    if (snap_ == nullptr) return false;
    const auto ownWord = [&](std::size_t n, std::initializer_list<dict::WordClass> classes) {
        const dict::Dict& base = snap_->Base();
        int key = -1;
        std::size_t longest = 0;
        base.Prefixes(said, [&](int k, std::size_t m) {
            if (m > longest) {
                longest = m;
                key = k;
            }
        });
        if (longest <= n) return true;
        bool kept = false;
        base.EachRecord(key, [&](const dict::Record& rec) {
            kept = rec.codes != nullptr && std::find(classes.begin(), classes.end(), rec.codes->part.Class()) != classes.end();
            return !kept;
        });
        return kept;
    };
    using C = dict::WordClass;
    if (const std::size_t n = dict::StartsWithMember(HDTRANS_CLASS("name.bare-person-move"), said); n > 0 && ownWord(n, {C::Verb, C::Ending})) {
        return true;
    }
    if (const std::size_t n = dict::StartsWithMember(HDTRANS_CLASS("adjective.character"), said);
        n > 0 && ownWord(n, {C::Verb, C::Ending, C::Adjective, C::AdjectivalNoun})) {
        const std::string_view tail = said.substr(n);
        for (const std::string_view adverb : {std::string_view("く"), std::string_view("に")}) {
            if (!tail.starts_with(adverb)) continue;
            // Not く or に before なる or ない, or く before て (優しくなった, 優しくない, 素直になって, 優しくて).
            const std::string_view next = tail.substr(adverb.size());
            if (!next.empty() && !next.starts_with("な") && !(adverb == "く" && next.starts_with("て")) &&
                !InRunes(FirstRune(next).cp, "、。！？!?…‥」』）)")) {
                return false;
            }
        }
        return true;
    }
    if (!topic) return false;
    const std::size_t n = dict::StartsWithMember(HDTRANS_CLASS("name.person-question"), said);
    if (n == 0) return false;
    // The question ends the clause, or a copula or a final particle follows, but not 誰だって, 誰でも (anyone)
    // nor 誰か before a particle (someone).
    const std::string_view next = said.substr(n);
    const auto end = [](std::string_view s) { return s.empty() || InRunes(FirstRune(s).cp, "、。！？!?…‥」』）)ー〜"); };
    if (end(next)) return true;
    if (next.starts_with("だって") || next.starts_with("でも")) return false;
    if (next.starts_with("か")) return end(next.substr(std::string_view("か").size()));
    return InRunes(FirstRune(next).cp, "だでなよじ");
}

namespace {

// The vowel row (0..4) of a hiragana, -1 for none.
int KanaVowel(char32_t r) {
    constexpr std::u32string_view kRows[5] = {
        U"あぁかがさざただなはばぱまやゃらわ", U"いぃきぎしじちぢにひびぴみり", U"うぅくぐすずつづぬふぶぷむゆゅる",
        U"えぇけげせぜてでねへべぺめれ", U"おぉこごそぞとどのほぼぽもよょろを"};
    for (int v = 0; v < 5; v++) {
        if (kRows[v].find(r) != std::u32string_view::npos) return v;
    }
    return -1;
}

// The length of the text that starts s and is the honorific x, also drawn out before its final ん
// by ー, ～, 〜, ~, ｰ or the small or plain vowel kana of the kana before it (さ〜ん, さぁん, ちゃーん,
// おねいさ〜ん); 0 for none.
std::size_t HonorificLength(std::string_view s, std::string_view x) {
    if (s.starts_with(x)) return x.size();
    if (x.size() < 2 * std::string_view("ん").size() || !x.ends_with("ん")) return 0;
    const std::string_view stem = x.substr(0, x.size() - std::string_view("ん").size());
    if (!s.starts_with(stem)) return 0;
    const int v = KanaVowel(RuneBefore(stem, stem.size()).cp);
    std::size_t p = stem.size();
    bool drawn = false;
    while (p < s.size()) {
        const text::Rune r = RuneAt(s, p);
        const bool vowel = InRunes(r.cp, "あいうえおぁぃぅぇぉ") && KanaVowel(r.cp) == v;
        if (r.cp != U'ー' && r.cp != U'～' && r.cp != U'〜' && r.cp != U'~' && r.cp != U'ｰ' && !vowel) break;
        drawn = true;
        p += r.size;
    }
    return drawn && s.substr(p).starts_with("ん") ? p + std::string_view("ん").size() : 0;
}

}  // namespace

// The honorific or kinship term of honorific.kana-name that starts s, the longest, as the class
// writes it: a drawn-out spelling (さ〜ん) returns the entry (さん), shorter than the text it
// matched; "" for none. Not the ちゃん of the adverb ちゃんと, also drawn out (ちゃーんと), before a
// verb that conjugates there (いつかちゃんと話そう; but さよりちゃんと初めて, ちゃんと話を).
std::string_view Registry::KanaHonorificAt(std::string_view s) {
    std::string_view h;
    std::size_t length = 0;
    for (const std::string_view x : dict::ClassMembers(HDTRANS_CLASS("honorific.kana-name"))) {
        const std::size_t n = HonorificLength(s, x);
        if (n > 0 && x.size() > h.size()) {
            h = x;
            length = n;
        }
    }
    // An honorific said twice is a word (さんさんと, ちゃんちゃんこ; spec LEX-7780).
    if (!h.empty() && s.substr(length).starts_with(h)) return {};
    if (h != "ちゃん" || !s.substr(length).starts_with("と") || snap_ == nullptr) return h;
    const std::string_view after = s.substr(length + std::string_view("と").size());
    dict::LookupContext ctx;
    ctx.plain = &snap_->Plain();
    for (const dict::Candidate& c : snap_->GetWordInfo(after, dict::LookupMode::General, ctx).list) {
        if (c.user != nullptr || c.codes == nullptr || c.codes->partText.size() != 4 || c.codes->partText[0] != 'M') continue;
        const std::string_view tail = after.substr(c.source.size());
        for (int branch = 0; branch < word::kConjugationBranches; branch++) {
            const std::string_view conj = word::Conjugation(c.codes->partText[3] - '0', branch);
            if (!conj.empty() && conj.find_first_of("(X") == std::string_view::npos && tail.starts_with(conj)) return {};
        }
    }
    return h;
}

// The hiragana names before an honorific or kinship term of honorific.kana-name in line, also
// drawn out before its ん (not たん or っち, which also end words: こっち): the hiragana run
// before it, or, after a kanji or katakana, the run less the one-kana particle that starts it
// (妹のさよりちゃん), of three or four kana, or the last four or three kana of a longer run
// (ねえあおいさん), that the name layer reads as a person and no dictionary as a person or
// animal noun (うさぎさん) or as a creature, fruit or food noun or an adverb (ひよこさん,
// いちごちゃん, いつか), that starts with no お or ご and that joins the honorific into no
// dictionary word (みなさん, たくさん).
bool Registry::InflectedRun(std::string_view t) {
    if (snap_ == nullptr) return false;
    dict::LookupContext ctx;
    ctx.plain = &snap_->Plain();
    for (const dict::Candidate& c : snap_->GetWordInfo(t, dict::LookupMode::General, ctx).list) {
        if (c.user != nullptr || c.codes == nullptr || c.codes->partText.size() != 4 || c.source.size() > t.size()) continue;
        const char tag = c.codes->partText[0];
        const std::string_view tail = t.substr(c.source.size());
        if (tag == 'H' && (tail == "い" || tail == "く" || tail.empty())) return true;
        if (tag != 'M') continue;
        for (int branch = 0; branch < word::kConjugationBranches; branch++) {
            const std::string_view conj = word::Conjugation(c.codes->partText[3] - '0', branch);
            if (!conj.empty() && conj.find_first_of("(X") == std::string_view::npos && tail == conj) return true;
        }
    }
    return false;
}

namespace {

// Whether after starts with s, ASCII letters compared without case.
bool StartsWithFolded(std::string_view after, std::string_view s) {
    if (after.size() < s.size()) return false;
    for (std::size_t i = 0; i < s.size(); i++) {
        const char a = after[i], b = s[i];
        if (a != b && !(a >= 'A' && a <= 'Z' && a - 'A' + 'a' == b)) return false;
    }
    return true;
}

// Whether the word between before and after is the name of an artist in a credit: alone at the line start
// before feat. or ft. (ぽんた(Feat.IA), ゆう feat. ミク), or the first of the names of a group in brackets that
// joins it with / to a name in Latin letters (山田太郎(たろー/T-BOX)).
bool CreditNameAt(std::string_view before, std::string_view after) {
    if (CaptionLead(before)) {
        std::string_view a = after;
        if (a.starts_with("(")) {
            a.remove_prefix(1);
        } else if (a.starts_with("（")) {
            a.remove_prefix(std::string_view("（").size());
        } else if (a.starts_with(" ") || a.starts_with("　")) {
            a = TrimSpace(a);
        } else {
            return false;
        }
        return StartsWithFolded(a, "feat.") || StartsWithFolded(a, "feat ") || StartsWithFolded(a, "ft.");
    }
    if (!(before.ends_with("(") || before.ends_with("（"))) return false;
    // The group follows a name in kanji or katakana that opens the line.
    std::string_view head = before.substr(0, before.size() - RuneBefore(before, before.size()).size);
    const std::size_t named = head.size();
    while (!head.empty() && (IsKanji(RuneBefore(head, head.size()).cp) || IsKatakana(RuneBefore(head, head.size()).cp) ||
                             InRunes(RuneBefore(head, head.size()).cp, " 　・"))) {
        head.remove_suffix(RuneBefore(head, head.size()).size);
    }
    if (head.size() == named || !CaptionLead(head)) return false;
    std::string_view a = after;
    if (a.starts_with("/")) {
        a.remove_prefix(1);
    } else if (a.starts_with("／")) {
        a.remove_prefix(std::string_view("／").size());
    } else {
        return false;
    }
    return !a.empty() && ((a[0] >= 'A' && a[0] <= 'Z') || (a[0] >= 'a' && a[0] <= 'z'));
}

}  // namespace

const dict::UserEntry* Registry::KanaSpelling(std::string_view t) {
    if (snap_ == nullptr) return nullptr;
    for (const dict::UserEntry* e : snap_->TextPlain().Search(t, dict::LookupMode::General)) {
        if (e->key == t && e->kana && !e->nameLayer) return e;
    }
    return FallbackWord(t);
}

const dict::UserEntry* Registry::FallbackWord(std::string_view t) {
    if (snap_ == nullptr || snap_->KanaFallback() == nullptr) return nullptr;
    for (const dict::UserEntry* e : snap_->KanaFallback()->Search(t, dict::LookupMode::General)) {
        if (e->key != t || Flags(t).records > 0) continue;
        const std::string sound = text::FromKana(t, text::Preset::Fan);
        const std::vector<dict::Record> names = snap_->NameRecords(t);
        const bool name = std::any_of(names.begin(), names.end(), [&](const dict::Record& r) { return text::SameSound(r.target, sound); });
        return name ? nullptr : e;
    }
    return nullptr;
}

bool Registry::KanaWordRun(std::string_view t) {
    if (snap_ == nullptr || t.empty()) return false;
    const DictFlags f = Flags(t);
    if (f.role || f.pronoun || f.human || f.thing) return true;
    // A common word of its own: no ending, particle, verb or adjective row (るな 구나 ends a verb) and no reading of
    // a kanji standing alone.
    for (const dict::Candidate& c : snap_->RetrieveRecords(t, dict::LookupMode::General)) {
        if (c.codes == nullptr || c.source != t || c.codes->partText.empty() || c.codes->gram.Contains("On")) continue;
        if (c.codes->sem.HasPrefix("QPN") || c.codes->sem.HasPrefix("QCT")) continue;
        if (!InRunes(static_cast<unsigned char>(c.codes->partText[0]), "STUVPMH")) return true;
    }
    // An interjection or a sound of the sound lexicon (てか, うん, ざわざわ).
    std::u32string katakana;
    for (std::size_t i = 0; i < t.size();) {
        const text::Rune r = RuneAt(t, i);
        katakana.push_back(IsHiragana(r.cp) ? r.cp + 0x60 : r.cp);
        i += r.size == 0 ? 1 : r.size;
    }
    if (pipeline::internal::IsSoundKey(katakana)) return true;
    // A kana spelling of a word of the base dictionary (おとこ 男, ははおや 母親, はくしゅ 拍手).
    if (KanaSpelling(t) != nullptr) return true;
    dict::LookupContext ctx;
    ctx.plain = &snap_->Plain();
    for (const dict::Candidate& c : snap_->GetWordInfo(t, dict::LookupMode::General, ctx).list) {
        if (c.codes == nullptr || c.source.size() > t.size()) continue;
        const std::string_view part = c.codes->partText;
        if (part.empty()) continue;
        // A word the engine reads whole that is no verb nor the stem of an adjective in three kana or more (よしな): a
        // noun, an adverb or an interjection (てか, ないしょ).
        if (c.source == t && part[0] != 'M' && !(part.starts_with("H7") && RuneCount(t) >= 3) && !c.codes->sem.HasPrefix("QPN")) return true;
        if (part.size() != 4) continue;
        const std::string_view tail = t.substr(c.source.size());
        // An adjective (いい, すごく).
        if (part[0] == 'H' && (tail == "い" || tail == "く" || tail == "かった" || tail == "くて")) return true;
        if (part[0] != 'M') continue;
        // The stem of a する verb is a noun (てき 適).
        if (c.source == t && part[3] == '9') return true;
        // A verb in any form but its dictionary form, which given names take (ひかる, まもる): the て form, the
        // continuative or the past (まって, やめて, わらい, こごえ).
        const int kind = part[3] - '0';
        if (kind < 0 || kind > word::kKindIku) continue;
        for (int branch = 1; branch < word::kConjugationBranches; branch++) {
            const std::string_view conj = word::Conjugation(kind, branch);
            if (conj.find_first_of("(X") == std::string_view::npos && tail == conj && (!conj.empty() || branch == 10)) return true;
        }
    }
    return false;
}

bool Registry::KanaLabelName(std::string_view t, bool bracketed) {
    const std::size_t n = RuneCount(t);
    // A name in hiragana runs to six kana at most; a longer run is words (でもいつのまにか).
    if (n < 2 || n > 6 || !IsHiragana(FirstRune(t).cp) || RoleLike(t) || LabelRole(t) || WordThenParticle(t)) return false;
    // A small kana cannot open the name, and a run that ends in っ is a sound (えっ).
    if (InRunes(FirstRune(t).cp, "ぁぃぅぇぉっゃゅょゎ") || t.ends_with("っ")) return false;
    std::string_view core = t;
    while (core.ends_with("ー") || core.ends_with("～") || core.ends_with("〜")) core.remove_suffix(RuneBefore(core, core.size()).size);
    const std::size_t m = RuneCount(core);
    if (m < 2 || !AllRunes(core, IsHiragana)) return false;
    // A run that repeats its half is a sound (ざわざわ, ひそひそ); kana are three bytes each in UTF-8.
    if (m >= 4 && m % 2 == 0 && core.size() == 3 * m && core.substr(0, core.size() / 2) == core.substr(core.size() / 2)) return false;
    // A person row of the dictionaries is the name (みのり 미노리).
    const DictFlags f = Flags(core);
    if (f.person) return true;
    // Before 「, a colon or ≫ only a speaker stands, and a person of the name layer is the name there (さくら「).
    // Brackets also tag a sound or a voice, so a word there stays the word though the name layer has a person of
    // that name ((うた), (おと)).
    if (!bracketed && (f.layerSurname || f.layerGiven)) return true;
    // A word the dictionaries have whole is the word: a common word or its kana spelling, a person noun or a
    // pronoun, an adverb, an interjection or a sound, a verb or an adjective in a form a name never takes
    // (ざわめき, おとこ, ははおや, うた, おばあさん, てか, まって, わらい, いい).
    if (KanaWordRun(core)) return false;
    if (f.layerSurname || f.layerGiven) return true;
    // Two kana are most often a word: they name a person only on a person row or where no dictionary has them
    // (おと, てき, but ゆう, もず).
    if (m == 2 && (f.records > 0 || (snap_ != nullptr && !snap_->NameRecords(core).empty()))) return false;
    // A word and a particle that ends a sentence are a phrase (いいよ, そうね, あるぞ).
    const text::Rune last = RuneBefore(core, core.size());
    if (InRunes(last.cp, "よねぞぜわさなのか") && m >= 3) {
        const std::string_view head = core.substr(0, core.size() - last.size);
        if (KanaWordRun(head) || InflectedRun(head)) return false;
    }
    // So are a word and a case particle in brackets (ふうせんが, but よしなが), a run that ends as polite speech does (いますか,
    // んです) and a verb with the sound or the voice it describes (たたくおと).
    if (bracketed && InRunes(last.cp, "がをにはも") && m >= 4 && KanaWordRun(core.substr(0, core.size() - last.size))) return false;
    std::string_view polite = core;
    while (!polite.empty() && InRunes(RuneBefore(polite, polite.size()).cp, "かねよがと")) polite.remove_suffix(RuneBefore(polite, polite.size()).size);
    if (dict::EndsWithMember(HDTRANS_CLASS("speech.polite"), polite) > 0) return false;
    const std::size_t sound = dict::EndsWithMember(HDTRANS_CLASS("name.kana-label-sound"), core);
    if (const std::string_view head = core.substr(0, core.size() - sound); sound > 0 && m >= 4 && (KanaWordRun(head) || InflectedRun(head))) {
        return false;
    }
    // A run that ends in the て of a verb's て form is one (まって, よんで) though the dictionaries spell it otherwise.
    if ((core.ends_with("って") || core.ends_with("んで") || core.ends_with("いて") || core.ends_with("いで")) && m >= 3) return false;
    return true;
}

namespace {

// Whether an honorific of honorific.name starts rest and ends a word there: before a mark, a particle, the copula
// or another script (さんは, ちゃん、; not さんざん, くんれん, 様子).
bool WholeHonorificAt(std::string_view rest) {
    const std::size_t n = dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), rest);
    if (n == 0) return false;
    const std::string_view after = rest.substr(n);
    if (after.empty()) return true;
    const char32_t next = FirstRune(after).cp;
    if (IsKanji(next) || next == U'々') return IsHiragana(RuneBefore(rest, n).cp);
    if (!IsHiragana(next)) return true;
    return IsParticleRune(next) || after.starts_with("だ") || after.starts_with("です") || after.starts_with("でし") ||
           after.starts_with("って") || after.starts_with("から") || after.starts_with("まで") || after.starts_with("たち");
}

}  // namespace

namespace {

// Whether before ends in an honorific and a particle that lists names (なつ美さんと, なつ美さんも).
bool AfterCalledName(std::string_view before) {
    if (!(before.ends_with("と") || before.ends_with("も") || before.ends_with("や"))) return false;
    return dict::EndsWithMember(HDTRANS_CLASS("honorific.name"), before.substr(0, before.size() - std::string_view("と").size())) > 0;
}

}  // namespace

std::string Registry::ReadKanaGivens(std::string_view line) {
    if (snap_ == nullptr) return std::string(line);
    constexpr std::size_t kKana = std::string_view("あ").size();
    std::string text(line);
    for (const std::string_view pair : dict::ClassMembers(HDTRANS_CLASS("name.kana-given-tail-reading"))) {
        const std::size_t eq = pair.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string_view tail = pair.substr(0, eq), kana = pair.substr(eq + 1);
        std::string out;
        std::size_t copied = 0;
        const std::string_view s = text;
        for (std::size_t t = s.find(tail); t != std::string_view::npos; t = s.find(tail, t + tail.size())) {
            const std::size_t end = t + tail.size();
            if (t < 2 * kKana || !WholeHonorificAt(s.substr(end))) continue;
            const std::size_t start = t - 2 * kKana;
            const std::string_view stem = s.substr(start, 2 * kKana);
            if (RuneCount(stem) != 2 || !AllRunes(stem, IsHiragana)) continue;
            // The name starts its run of kana and kanji (男のみ子さん is none).
            if (const char32_t before = start == 0 ? 0 : RuneBefore(s, start).cp;
                !AfterCalledName(s.substr(0, start)) && (IsHiragana(before) || IsKatakana(before) || IsKanji(before) || before == U'ー')) {
                continue;
            }
            const std::string_view word = s.substr(start, end - start);
            if (snap_->DictionaryWord(word) || !snap_->NameRecords(word).empty() || Adnominal(stem)) continue;
            const std::string whole = std::string(stem) + std::string(kana);
            if (!Flags(whole).layerGiven) continue;
            out.append(s.substr(copied, start - copied));
            out.append(Written(whole));
            copied = end;
        }
        if (copied == 0) continue;
        out.append(s.substr(copied));
        text = std::move(out);
    }
    return text;
}

// Whether the dictionaries read t as an adnominal (その, この, あの), which describes the word after it.
bool Registry::Adnominal(std::string_view t) const {
    for (const dict::Candidate& c : snap_->RetrieveRecords(t, dict::LookupMode::General)) {
        if (c.codes != nullptr && c.source == t && c.codes->partText.size() == 4 && c.codes->partText[1] == '0') return true;
    }
    return false;
}

std::string Registry::ReadKanaLabels(std::string_view line, int* kana) {
    if (snap_ == nullptr) return std::string(line);
    // The label stands in the first characters of the line, after caption marks (⚟, ≫) and asides.
    constexpr std::size_t kLabelReach = 4 * static_cast<std::size_t>(kMaxCaptionGroup);
    std::string out;
    std::size_t at = 0;
    for (std::size_t i = 0; i < line.size() && i < kLabelReach;) {
        const text::Rune r = RuneAt(line, i);
        if (r.cp == U'\n') break;
        if (!IsHiragana(r.cp) || (i > 0 && (IsHiragana(RuneBefore(line, i).cp) || IsKatakana(RuneBefore(line, i).cp) ||
                                            IsKanji(RuneBefore(line, i).cp)))) {
            i += r.size == 0 ? 1 : r.size;
            continue;
        }
        std::size_t end = i;
        while (end < line.size()) {
            const text::Rune c = RuneAt(line, end);
            if (!IsHiragana(c.cp) && !(end > i && InRunes(c.cp, "ー～〜"))) break;
            end += c.size;
        }
        // The name of a voice stops before its の (からしの声; spec LAY-46).
        bool voice = false;
        if (end > i && RuneBefore(line, end).cp == U'の') {
            const std::size_t no = end - RuneBefore(line, end).size;
            voice = no > i && VoiceLabelAt(line.substr(0, i), line.substr(no));
            if (voice) end = no;
        }
        if (!voice && end < line.size() && (IsKatakana(RuneAt(line, end).cp) || IsKanji(RuneAt(line, end).cp))) {
            i = end;
            continue;
        }
        std::string_view run = line.substr(i, end - i);
        // A label may end in an honorific (あげるくん), which the engine reads after the name; not a word with
        // one (おかあさん, みなさん, おじょうさん), nor お or ご and an honorific, which make a person by their
        // work (おきゃくさん, おまわりさん).
        if (const std::size_t h = dict::EndsWithMember(HDTRANS_CLASS("honorific.name"), run); h > 0 && h < run.size()) {
            const DictFlags whole = Flags(run);
            if (whole.common || whole.role || whole.human || whole.pronoun || KanaSpelling(run) != nullptr || run.starts_with("お") ||
                run.starts_with("ご")) {
                i = end;
                continue;
            }
            run.remove_suffix(h);
        }
        const std::string_view before = line.substr(0, i), after = line.substr(i + run.size());
        // An artist's name in a credit is a name whatever word it spells (ぽんた, すずらん).
        const bool credit = run.size() == end - i && RuneCount(run) <= 8 && !RoleLike(run) && !LabelRole(run) &&
                            !InRunes(FirstRune(run).cp, "ぁぃぅぇぉっゃゅょゎ") && CreditNameAt(before, after);
        // A colon that another field follows on the line opens a value of a list of fields, not speech
        // (けもみみ：兎　美徳：純潔).
        const std::size_t colon = after.starts_with(":") ? 1 : after.starts_with("：") ? std::string_view("：").size() : 0;
        const std::string_view value = after.substr(colon);
        // Nor one that holds no kana nor mark of a sentence: a value (けもみみ：兎).
        const bool field = colon > 0 && (value.find(':') != std::string_view::npos || value.find("：") != std::string_view::npos ||
                                         !AnyRuneOf(value, [](char32_t c) { return IsHiragana(c) || IsKatakana(c) || InRunes(c, "。！？!?…‥～〜"); }));
        // A copula after the brackets makes them a word of the sentence ((ないしょ)だよ).
        bool copula = false;
        {
            std::string_view rest = after.substr(dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), after));
            const char32_t close = rest.empty() ? 0 : FirstRune(rest).cp;
            if (InRunes(close, ")）]］")) {
                rest = TrimSpace(rest.substr(FirstRune(rest).size));
                copula = rest.starts_with("だ") || rest.starts_with("です") || rest.starts_with("でし") || rest.starts_with("じゃ");
            }
        }
        const bool bracketed = voice || BracketLabelAt(before, after) || SquareLabelAt(before, after);
        // Kana that ≫ closes after ≪ is speech (≪わかりました≫).
        const bool quoted = internal::AngleQuoteAt(before, after);
        const bool label = !field && !copula && !quoted && (voice ? !snap_->DictionaryWord(run) : SpeakerLabelAt(*snap_, before, after));
        // A word that the engine reads in kana only where the line would be cut otherwise is written as that word (ようせい 요정).
        const dict::UserEntry* word = label ? FallbackWord(run) : nullptr;
        if (word != nullptr && !IsHangulText(word->target)) word = nullptr;
        if (credit || word != nullptr || (label && KanaLabelName(run, bracketed))) {
            // A person row's reading (ゆうこ 유우코), else the kana as the names of the document are read, one long
            // vowel pair dropped (ゆう 유, しどう 시도).
            const DictFlags f = Flags(run);
            std::string written = word != nullptr && !credit ? word->target : f.person || f.layerSurname || f.layerGiven ? RenderPart(run, true) : std::string();
            if (!IsHangulText(written)) written = Written(run);
            if (!written.empty()) {
                if (kana != nullptr && !credit) {
                    std::string_view lead = before;
                    while (bracketed && !lead.empty() && !InRunes(RuneBefore(lead, lead.size()).cp, "(（[［")) lead.remove_suffix(RuneBefore(lead, lead.size()).size);
                    if (bracketed && !lead.empty()) lead.remove_suffix(RuneBefore(lead, lead.size()).size);
                    if (!CaptionLead(lead)) *kana += static_cast<int>(RuneCount(run));
                }
                out.append(line.substr(at, i - at));
                out.append(written);
                at = i + run.size();
            }
        }
        i = end;
    }
    if (at == 0) return std::string(line);
    out.append(line.substr(at));
    return out;
}

std::string Registry::ReadBoxNames(std::string_view line) {
    if (snap_ == nullptr) return std::string(line);
    std::string out;
    std::size_t at = 0;
    for (std::size_t open = line.find("【"); open != std::string_view::npos; open = line.find("【", open + 1)) {
        const std::size_t i = open + std::string_view("【").size();
        const text::Rune r = RuneAt(line, i);
        if (r.size == 0 || !IsKanji(r.cp)) continue;
        const std::string_view key = line.substr(i, r.size);
        if (!BoxNameAt(*snap_, key, line.substr(0, i), line.substr(i + r.size))) continue;
        // The person reading a cue of the key gives elsewhere (光さん 미츠루): the dictionaries' first, then the name layer's.
        std::string written;
        for (const dict::Candidate& c : snap_->RetrieveRecords(key, dict::LookupMode::General)) {
            if (c.source == key && c.codes != nullptr && c.codes->sem.HasPrefix("QPN") && IsHangulText(c.target)) {
                written = std::string(c.target);
                break;
            }
        }
        for (const dict::Record& rec : written.empty() ? snap_->NameRecords(key) : std::vector<dict::Record>{}) {
            if (rec.codes != nullptr && rec.codes->sem.HasPrefix("QPN") && IsHangulText(rec.target)) {
                written = std::string(rec.target);
                break;
            }
        }
        if (written.empty()) continue;
        out.append(line.substr(at, i - at));
        out.append(written);
        at = i + r.size;
    }
    if (at == 0) return std::string(line);
    out.append(line.substr(at));
    return out;
}

// Whether the kanji k with い is an adjective of the dictionaries (太い), whose く (太く) is no verb's.
bool Registry::AdjectiveKanji(std::string_view k) {
    if (snap_ == nullptr) return false;
    dict::LookupContext ctx;
    ctx.plain = &snap_->Plain();
    const std::string t = std::string(k) + "い";
    for (const dict::Candidate& c : snap_->GetWordInfo(t, dict::LookupMode::General, ctx).list) {
        if (c.user == nullptr && c.codes != nullptr && c.codes->partText.size() == 4 && c.codes->partText[0] == 'H' && c.source == k) return true;
    }
    return false;
}

// A particle of two kana or more ends any word (どこまで, これだけ, それから); one of one kana only a
// pronoun, a demonstrative (どこで, それに) or a kana word the document repeats (がんと 癌と), as names end in か, で, の or
// と (まどか, かなで).
bool Registry::WordThenParticle(std::string_view t) {
    static constexpr std::string_view kLong[] = {"まで", "から", "より", "だけ", "しか", "ほど", "くらい", "ぐらい", "など",
                                                 "でも", "には", "とか", "って", "ばかり", "なんて", "こそ", "さえ"};
    static constexpr std::string_view kShort[] = {"で", "に", "を", "へ", "は", "が", "も", "の", "と", "や", "か"};
    static constexpr std::string_view kDeictic[] = {"どこ", "ここ", "そこ", "あそこ", "これ", "それ", "あれ", "どれ", "なに",
                                                    "いつ", "だれ", "どなた", "こちら", "そちら", "あちら", "どちら", "どう"};
    for (const std::string_view p : kLong) {
        if (!t.ends_with(p) || t.size() == p.size()) continue;
        const std::string_view w = t.substr(0, t.size() - p.size());
        if (RuneCount(w) >= 2 && Flags(w).common) return true;
    }
    for (const std::string_view p : kShort) {
        if (!t.ends_with(p)) continue;
        const std::string_view w = t.substr(0, t.size() - p.size());
        for (const std::string_view d : kDeictic) {
            if (w == d) return true;
        }
        // One particle after another (ここからは).
        if (Flags(w).pronoun || kanaWords_.count(std::string(w)) > 0 || WordThenParticle(w)) return true;
    }
    return false;
}

std::string Registry::KanaWordRow(std::string_view t) {
    if (snap_ == nullptr || !dict::InClass(HDTRANS_CLASS("word.kana-before-word"), t) || Flags(t).records > 0) return "";
    for (const dict::UserEntry* e : snap_->TextPlain().Search(t, dict::LookupMode::General)) {
        if (!e->kana || e->key != t || e->codes == nullptr || !IsHangulText(e->target)) continue;
        const std::string_view sem = e->codes->sem.Text();
        return e->target + "\tn" + (sem.empty() ? "" : "\tattr=" + std::string(sem));
    }
    return "";
}

bool Registry::PhraseRun(std::string_view t) {
    if (snap_ == nullptr || !AllRunes(t, IsHiragana) || LayerPerson(t)) return false;
    for (std::size_t i = RuneAt(t, 0).size; i < t.size(); i += RuneAt(t, i).size) {
        const std::string_view head = t.substr(0, i);
        const bool pronoun = dict::InClass(HDTRANS_CLASS("pronoun.listener"), head) || Flags(head).pronoun;
        if (RuneCount(head) < 2 || !(pronoun || dict::InClass(HDTRANS_CLASS("name.phrase-head"), head))) continue;
        // The rest: one kana after a pronoun (それだ, あんたら), or a word, after a particle too (いいの|いい).
        std::string_view tail = t.substr(i);
        if (RuneCount(tail) == 1) {
            if (pronoun) return true;
            continue;
        }
        const auto word = [&](std::string_view w) { return RuneCount(w) >= 2 && (Flags(w).records > 0 || LayerPerson(w) || InflectedRun(w)); };
        const text::Rune first = FirstRune(tail);
        if (word(tail) || (InRunes(first.cp, "のはがもをにと") && word(tail.substr(first.size)))) return true;
    }
    return false;
}

std::vector<Registry::Coordination> Registry::CoordinatedKana(std::string_view line) {
    std::u32string u;
    for (std::size_t k = 0; k < line.size();) {
        const text::Rune r = text::DecodeRune(line.substr(k));
        u.push_back(r.cp);
        k += r.size;
    }
    const auto utf8 = [&](std::size_t a, std::size_t b) {
        std::string s;
        for (std::size_t k = a; k < b; k++) text::AppendRune(s, u[k]);
        return s;
    };
    const auto joins = [&](std::size_t k) { return k < u.size() && dict::InClassRune(HDTRANS_CLASS("name.kana-coordinator"), u[k]); };
    // The end of a word at k: the end, a mark or a particle (そらは, そら、); not kanji or katakana, which
    // go on with the word or start the one it describes (アデラインとその夫).
    const auto closes = [&](std::size_t k) {
        return k >= u.size() || (!IsHiragana(u[k]) && !IsKanji(u[k]) && !IsKatakana(u[k]) && u[k] != U'々') ||
               dict::InClassRune(HDTRANS_CLASS("name.kana-coordinated-after"), u[k]);
    };
    // An end in の or で (なごみとうららの), which also ends a copula (あやとりなの).
    const auto weakly = [&](std::size_t k) {
        return k < u.size() && dict::InClassRune(HDTRANS_CLASS("name.kana-coordinated-after-weak"), u[k]);
    };
    // A kana word of the dictionary that the name layer also has as a person (そら, ひかり; not それ, うち),
    // no pronoun, no word with a particle, no plain form of a verb (いくと: a condition), and no word
    // with the と or や after it (ちょっと, もっと).
    const auto word = [&](const std::string& x, char32_t joiner) {
        const DictFlags f = Flags(x);
        std::string joined = x;
        text::AppendRune(joined, joiner);
        return f.records > 0 && (f.layerGiven || f.layerSurname) && !f.pronoun && !WordThenParticle(x) && !(PredicateForm(x) && !x.ends_with("い")) &&
               !Flags(joined).word;
    };
    std::vector<Coordination> out;
    for (std::size_t i = 0; i < u.size(); i++) {
        if (!IsHiragana(u[i]) || (i > 0 && (IsHiragana(u[i - 1]) || u[i - 1] == U'ー'))) continue;
        std::size_t e = i;
        while (e < u.size() && IsHiragana(u[e])) e++;
        // A word starts the line or follows a mark or a space; kana after kanji or katakana are their
        // ending or particle (荷物をまとめると, サッちゃんや).
        const bool wordStart = i == 0 || !(IsKanji(u[i - 1]) || IsKatakana(u[i - 1]) || u[i - 1] == U'々');
        // The length in runes of the longest dictionary word that starts the run at i: of the keys of the base
        // and plain dictionaries that start the run (each rune of the run takes three bytes), the longest
        // with a record. A key of no word is looked up only when the snapshot cannot be read.
        std::size_t reach = 0;
        bool reached = false;
        const auto longest = [&]() {
            const std::string run = utf8(i, e);
            std::vector<std::size_t> ends;
            snap_->Base().Prefixes(run, [&](int, std::size_t n) { ends.push_back(n); });
            for (const dict::UserEntry* x : snap_->TextPlain().Search(run, dict::LookupMode::General)) ends.push_back(x->key.size());
            std::size_t n = 0;
            for (const std::size_t end : ends) {
                if (end % 3 == 0 && end / 3 > n && Flags(std::string_view(run).substr(0, end)).records > 0) n = end / 3;
            }
            return n;
        };
        // Whether a dictionary word starts at i and goes on past the と or や at k (あやとり, ひとりで).
        const auto spans = [&](std::size_t k) {
            if (snap_ == nullptr || !snap_->Healthy()) {
                for (std::size_t b = k + 2; b <= e; b++) {
                    if (Flags(utf8(i, b)).records > 0) return true;
                }
                return false;
            }
            if (!reached) {
                reach = longest();
                reached = true;
            }
            return i + reach >= k + 2;
        };
        // The word first: そらとみゆきは, そらと美幸は.
        for (std::size_t l = 2; wordStart && l <= 4 && i + l < e; l++) {
            if (!joins(i + l) || spans(i + l)) continue;
            const std::string x = utf8(i, i + l);
            if (!word(x, u[i + l])) continue;
            const std::size_t j = i + l + 1;
            if (j == e) {
                std::size_t k = j;
                while (k < u.size() && (IsKanji(u[k]) || IsKatakana(u[k]))) k++;
                if (k > j) out.push_back({x, utf8(j, k), false});
                continue;
            }
            for (std::size_t m = 2; m <= 5 && j + m <= e; m++) {
                if (closes(j + m) || weakly(j + m)) out.push_back({x, utf8(j, j + m), !closes(j + m)});
            }
        }
        // The name first: みゆきとそらは, 美幸とそらは.
        const auto after = [&](std::size_t j, const std::string& n) {
            for (std::size_t l = 2; l <= 4 && j + l <= e; l++) {
                const std::string x = utf8(j, j + l);
                // Not a word that goes on with the particle after it (エディとさらに: さらに).
                if (!(closes(j + l) || weakly(j + l)) || !word(x, u[j - 1])) continue;
                if (j + l < u.size() && IsHiragana(u[j + l])) {
                    std::string longer = x;
                    text::AppendRune(longer, u[j + l]);
                    if (Flags(longer).records > 0) continue;
                }
                out.push_back({x, n, !closes(j + l)});
            }
        };
        for (std::size_t m = 2; wordStart && m <= 5 && i + m < e; m++) {
            if (joins(i + m) && !spans(i + m)) after(i + m + 1, utf8(i, i + m));
        }
        if (i > 0 && joins(i) && (IsKanji(u[i - 1]) || IsKatakana(u[i - 1]))) {
            std::size_t k = i;
            const bool kanji = IsKanji(u[i - 1]);
            while (k > 0 && (kanji ? IsKanji(u[k - 1]) : IsKatakana(u[k - 1]))) k--;
            after(i + 1, utf8(k, i));
        }
        i = e - 1;
    }
    return out;
}

std::vector<Registry::LooseUse> Registry::FreeKanaNames(std::string_view line) {
    std::vector<LooseUse> out;
    for (std::size_t start = 0; start < line.size();) {
        const text::Rune r = RuneAt(line, start);
        if (!IsHiragana(r.cp) || (start > 0 && (IsHiragana(RuneBefore(line, start).cp) || IsKanji(RuneBefore(line, start).cp) ||
                                                IsKatakana(RuneBefore(line, start).cp) || RuneBefore(line, start).cp == U'ー'))) {
            start += std::max<std::size_t>(1, r.size);
            continue;
        }
        std::size_t end = start;
        while (end < line.size() && IsHiragana(RuneAt(line, end).cp)) end += RuneAt(line, end).size;
        const std::string_view whole = line.substr(start, end - start);
        // A reading in brackets after a kanji word glosses it (用途(ようと)).
        if (start > 0 && InRunes(RuneBefore(line, start).cp, "(（「") && start > RuneBefore(line, start).size &&
            IsKanji(RuneBefore(line, start - RuneBefore(line, start).size).cp)) {
            start = end;
            continue;
        }
        // The name, then one particle that ends the run before a kanji, katakana or mark.
        const text::Rune last = RuneBefore(whole, whole.size());
        const std::string_view after = line.substr(end);
        const bool closed = after.empty() || !IsHiragana(FirstRune(after).cp);
        if (closed && whole.size() > last.size && InRunes(last.cp, "がはものをにとへ")) {
            const std::string_view t = whole.substr(0, whole.size() - last.size);
            const std::size_t n = RuneCount(t);
            bool ok = n >= 2 && n <= 5 && !AllRunes(t, [&](char32_t c) { return c == FirstRune(t).cp; }) &&
                      FirstRune(t).cp != U'お' && FirstRune(t).cp != U'ご';
            for (std::size_t i = 0; ok && i < t.size(); i += RuneAt(t, i).size) {
                ok = !InRunes(RuneAt(t, i).cp, "ぁぃぅぇぉっゎー");
            }
            if (ok && Flags(t).records == 0 && Flags(whole).records == 0) {
                for (std::size_t e = RuneAt(t, 0).size; ok && e < t.size(); e += RuneAt(t, e).size) {
                    if (RuneCount(t.substr(0, e)) >= 2 && Flags(t.substr(0, e)).records > 0) ok = false;
                    if (RuneCount(t.substr(e)) >= 2 && Flags(t.substr(e)).records > 0) ok = false;
                }
                if (ok) out.push_back({std::string(t), true, last.cp});
            }
        }
        start = end;
    }
    return out;
}

bool Registry::QuotedToAt(std::string_view line, std::size_t a, std::size_t b) {
    if (!line.substr(a).starts_with("と")) return false;
    const std::string_view after = line.substr(b);
    if (after.starts_with("が") || after.starts_with("は")) return false;
    const std::string_view before = line.substr(0, a);
    for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("mark.close-after-space"))) {
        if (before.ends_with(m)) return true;
    }
    return false;
}

bool Registry::LayerWordAt(std::string_view line, std::size_t a, std::size_t b, std::size_t end) {
    const std::string_view t = line.substr(a, b - a);
    // A sound of the sound lexicon that starts there and covers the run (ぽろり、 툭, もこもこの 몽실몽실한).
    std::u32string katakana;
    for (std::size_t i = a; i < end;) {
        const text::Rune r = RuneAt(line, i);
        katakana.push_back(r.cp + 0x60);
        i += r.size;
        if (i >= b && pipeline::internal::IsSoundKey(katakana)) return true;
    }
    // A word of the base dictionary that starts there and goes on past the run (ありながら, はしゃがない).
    dict::LookupContext ctx;
    ctx.plain = &snap_->Plain();
    // Or a verb stem whose ending goes on past the run (はしゃ|がない).
    const std::string_view run = line.substr(a, std::min<std::size_t>(end - a, 48));
    for (const dict::Candidate& c : snap_->GetWordInfo(run, dict::LookupMode::General, ctx).list) {
        if (c.user != nullptr || c.codes == nullptr || c.codes->sem.Text().starts_with("QPN")) continue;
        if (c.source.size() > t.size()) return true;
        if (c.codes->partText.size() != 4 || c.codes->partText[0] != 'M') continue;
        const std::string_view tail = run.substr(c.source.size());
        for (int branch = 0; branch < word::kConjugationBranches; branch++) {
            const std::string_view conj = word::Conjugation(c.codes->partText[3] - '0', branch);
            if (!conj.empty() && conj.find_first_of("(X") == std::string_view::npos && tail.starts_with(conj) &&
                c.source.size() + conj.size() > t.size()) {
                return true;
            }
        }
    }
    // A particle of the base that starts inside the run and goes on past the kana after it (あり|ながら; not みと|は).
    const std::size_t past = b < end ? b + RuneAt(line, b).size : b;
    for (std::size_t p = a + RuneAt(line, a).size; p < b; p += RuneAt(line, p).size) {
        for (const dict::Candidate& c : snap_->GetWordInfo(line.substr(p, std::min<std::size_t>(end - p, 48)), dict::LookupMode::General, ctx).list) {
            if (c.user == nullptr && c.codes != nullptr && !c.codes->part.Empty() && c.codes->part.Tag() == 'P' && p + c.source.size() > past) return true;
        }
    }
    // After が or も, a base word that starts at the particle and goes on in the run (ありな|がら, きん|もちいー):
    // the kana is no particle there. Not は, which a topic often meets as the start of a word (つぐみはいつも).
    if (b < end && InRunes(RuneAt(line, b).cp, "がも")) {
        const std::string_view from = line.substr(b, std::min<std::size_t>(end - b, 48));
        for (const dict::Candidate& c : snap_->GetWordInfo(from, dict::LookupMode::General, ctx).list) {
            if (c.user == nullptr && c.codes != nullptr && c.source.size() > RuneAt(line, b).size && !c.codes->part.Empty() &&
                c.codes->part.Tag() != 'P') {
                return true;
            }
        }
    }
    // Before a mark or the line end, a kana word, sound or verb form reads as itself (そうや。, いこー！, ねむ……,
    // と、なると…), and so does a run said twice (あさあさ。).
    std::string_view rest = line.substr(b);
    while (!rest.empty() && InRunes(FirstRune(rest).cp, "ー〜～")) rest.remove_prefix(FirstRune(rest).size);
    if (!rest.empty() && IsHiragana(FirstRune(rest).cp)) return false;
    const std::size_t half = t.size() / 2;
    // A stem row of its own is no word there (かなえ？, 「たけ」): such stems are what the layer names spell.
    bool stem = false;
    for (const dict::Candidate& c : snap_->RetrieveRecords(t, dict::LookupMode::General)) {
        stem = stem || (c.codes != nullptr && c.source == t && !c.codes->part.Empty() && InRunes(static_cast<unsigned char>(c.codes->part.Tag()), "MH"));
    }
    // A verb form with its last う left out or drawn out (いこ, いこー 行こう).
    const bool volitional = InRunes(RuneBefore(t, t.size()).cp, "こごそぞとどのぼぽもろよょ") && InflectedRun(std::string(t) + "う");
    return (!stem && (KanaWordRun(t) || InflectedRun(t))) || volitional || (t.size() % 2 == 0 && RuneCount(t) % 2 == 0 && t.substr(0, half) == t.substr(half));
}

std::vector<std::string> Registry::LayerKanaNames(std::string_view line, std::vector<std::pair<std::string, std::string>>* pairs) {
    std::vector<std::string> out;
    if (snap_ == nullptr) return out;
    // A person of the name layer and no word, person, city or place record of the dictionaries.
    const auto layerOnly = [&](const std::string& t) {
        if (InRunes(FirstRune(t).cp, "おご") || AnyRuneOf(t, [](char32_t c) { return InRunes(c, "ぁぃぅぇぉっゎー"); })) return false;
        const DictFlags f = Flags(t);
        if (!(f.layerGiven || f.layerSurname) || f.word || f.person || f.city || f.place || WordThenParticle(t) ||
            dict::InClass(HDTRANS_CLASS("honorific.name"), t) || dict::InClass(HDTRANS_CLASS("honorific.kana-name"), t)) {
            return false;
        }
        // Nor the kana spelling of a kanji word that is no stem (はな 花).
        for (const dict::UserEntry* e : snap_->TextPlain().Search(t, dict::LookupMode::General)) {
            if (e->kana && e->key == t &&
                (e->codes == nullptr || !(e->codes->partText.starts_with("M4") || e->codes->partText.starts_with("H7")))) {
                return false;
            }
        }
        return true;
    };
    // The place after the run: the end, a mark or a particle of name.layer-slot-particle, or with joined, a kana of
    // name.kana-coordinator before the next name. A run that is a word or predicate form and a kana of
    // name.layer-slot-final (いくよ, ここね) is the name only before が or は. With と, which also quotes after a word
    // or predicate (なるとは思わなかった, やみとは何か), only before が, or before は after a head that is no predicate
    // form where a person's act or a question for a person follows or an object in を stands before (町を、みとは守ります).
    const auto slot = [&](const std::string& t, std::string_view before, std::string_view rest, bool joined) {
        while (!rest.empty() && InRunes(FirstRune(rest).cp, "ー〜～")) rest.remove_prefix(FirstRune(rest).size);
        const text::Rune last = RuneBefore(t, t.size());
        const std::string_view head = std::string_view(t).substr(0, t.size() - last.size);
        if (dict::InClassRune(HDTRANS_CLASS("name.layer-slot-final"), last.cp) && (Flags(head).records > 0 || PredicateForm(head))) {
            if (rest.starts_with("が")) return true;
            if (!rest.starts_with("は")) return false;
            if (last.cp != U'と') return true;
            if (PredicateForm(head) || InflectedRun(head)) return false;
            std::string_view said = rest.substr(std::string_view("は").size());
            if (said.starts_with("、")) said.remove_prefix(std::string_view("、").size());
            if (PersonSlotAt(*snap_, t, before, rest) || PersonSaidAt(said, true)) return true;
            // After the object of the verb (町を、人を、みとは守ります) the topic is the one who acts, unless a verb of saying
            // or thinking takes the と as its quotation (それを、やみとは思わない).
            std::string_view object = before;
            if (object.ends_with("、")) object.remove_suffix(std::string_view("、").size());
            if (!object.ends_with("を") || said.empty() || !IsKanji(FirstRune(said).cp) ||
                dict::StartsWithMember(HDTRANS_CLASS("verb.quote-stem"), said) > 0) {
                return false;
            }
            // A verb of saying or thinking in any form: the kanji of its stem and kana (思わない, 言えない).
            for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("name.person-speak"))) {
                if (IsKanji(FirstRune(m).cp) && said.starts_with(m.substr(0, FirstRune(m).size))) return false;
            }
            return true;
        }
        if (rest.empty() || !IsHiragana(FirstRune(rest).cp)) return true;
        if (joined && dict::InClassRune(HDTRANS_CLASS("name.kana-coordinator"), FirstRune(rest).cp)) return true;
        return dict::InClassRune(HDTRANS_CLASS("name.layer-slot-particle"), FirstRune(rest).cp);
    };
    for (std::size_t a = 0; a < line.size();) {
        const text::Rune r = RuneAt(line, a);
        if (!IsHiragana(r.cp) || (a > 0 && (IsHiragana(RuneBefore(line, a).cp) || RuneBefore(line, a).cp == U'ー'))) {
            a += std::max<std::size_t>(1, r.size);
            continue;
        }
        std::size_t end = a;
        while (end < line.size() && IsHiragana(RuneAt(line, end).cp)) end += RuneAt(line, end).size;
        std::size_t b = a;
        for (std::size_t n = 1; b < end && n <= 5; n++) {
            b += RuneAt(line, b).size;
            if (n < 2) continue;
            const std::string t(line.substr(a, b - a));
            // The と after a closing bracket quotes it (」とし、, 』として): no name starts there.
            if (QuotedToAt(line, a, b) || !layerOnly(t) || !BareNameSlot(line, a, b, t)) continue;
            // No dictionary word goes on past the name (かなえる, はるなつ).
            bool longer = false;
            for (std::size_t e = b, m = n; !longer && e < end && m < 10; m++) {
                e += RuneAt(line, e).size;
                longer = Flags(line.substr(a, e - a)).records > 0;
            }
            if (longer || LayerWordAt(line, a, b, end)) continue;
            // The next name after a kana of name.kana-coordinator (いのりとかえでが).
            std::vector<std::string> joined;
            const text::Rune j = RuneAt(line, b);
            if (pairs != nullptr && b < end && dict::InClassRune(HDTRANS_CLASS("name.kana-coordinator"), j.cp) &&
                slot(t, line.substr(0, a), line.substr(b), true)) {
                std::size_t c = b + j.size;
                for (std::size_t m = 1; c < end && m <= 5; m++) {
                    c += RuneAt(line, c).size;
                    if (m < 2) continue;
                    const std::string u(line.substr(b + j.size, c - b - j.size));
                    if (u != t && layerOnly(u) && slot(u, line.substr(0, b + j.size), line.substr(c), false)) joined.push_back(u);
                }
            }
            if (joined.empty() && !slot(t, line.substr(0, a), line.substr(b), false)) continue;
            out.push_back(t);
            for (const std::string& u : joined) pairs->emplace_back(t, u);
        }
        a = end;
    }
    return out;
}

std::vector<Registry::LooseUse> Registry::LooseKanaUses(std::string_view line) {
    std::vector<LooseUse> out;
    std::vector<text::Rune> runes;
    std::vector<std::size_t> at;
    for (std::size_t i = 0; i < line.size();) {
        const text::Rune r = RuneAt(line, i);
        runes.push_back(r);
        at.push_back(i);
        i += std::max<std::size_t>(1, r.size);
    }
    auto hiragana = [&](std::size_t i) { return i < runes.size() && IsHiragana(runes[i].cp); };
    auto candidate = [&](std::size_t from, std::size_t n) {
        if (from + n >= runes.size()) return std::string();
        for (std::size_t i = from; i < from + n; i++) {
            if (!hiragana(i) || InRunes(runes[i].cp, "ぁぃぅぇぉゃゅょゎっゕゖ") || (i > from && runes[i].cp == runes[i - 1].cp)) {
                return std::string();
            }
        }
        if (!InRunes(runes[from + n].cp, "がはものをにとへ") || InRunes(runes[from].cp, "おご")) return std::string();
        const std::string t(line.substr(at[from], at[from + n] - at[from]));
        if (Flags(t).records > 0 || RoleLike(t) || dict::InClass(HDTRANS_CLASS("kana.kin-before-chan"), t)) {
            return std::string();
        }
        // Not a name and its honorific (ゆうくん).
        for (const std::string_view x : dict::ClassMembers(HDTRANS_CLASS("honorific.kana-name"))) {
            if (t.size() > x.size() && std::string_view(t).ends_with(x)) return std::string();
        }
        // Not a word and a particle (ここが, それも) read whole.
        const std::size_t lastSize = runes[from + n - 1].size;
        if (InRunes(runes[from + n - 1].cp, "がはものをにとへでや") && Flags(std::string_view(t).substr(0, t.size() - lastSize)).records > 0) {
            return std::string();
        }
        return t;
    };
    for (std::size_t i = 0; i < runes.size(); i++) {
        if (!hiragana(i)) continue;
        const bool start = i == 0 || (!hiragana(i - 1) && !IsKanji(runes[i - 1].cp) && !IsKatakana(runes[i - 1].cp) && runes[i - 1].cp != U'ー');
        // Or after a case particle kana inside a run (僕とあいかは).
        const bool inner = i > 0 && hiragana(i - 1) && InRunes(runes[i - 1].cp, "とのがはをにもへで");
        if (!start && !inner) continue;
        for (std::size_t n = 3; n <= 4; n++) {
            const std::string t = candidate(i, n);
            if (!t.empty()) out.push_back({t, start && !hiragana(i + n + 1), runes[i + n].cp});
        }
    }
    return out;
}

std::vector<std::string> Registry::KanaHonorificNames(std::string_view line) {
    std::vector<std::string> out;
    for (std::size_t pos = 0; pos < line.size(); pos += RuneAt(line, pos).size) {
        const std::string_view h = KanaHonorificAt(line.substr(pos));
        // Nor the second of an honorific said twice (さんさん).
        if (h.empty() || pos == 0 || line.substr(0, pos).ends_with(h)) continue;
        std::size_t start = pos;
        while (start > 0) {
            const text::Rune r = RuneBefore(line, start);
            if ((!IsHiragana(r.cp) && r.cp != U'ー') || r.size == 0 || r.size > start) break;
            start -= r.size;
        }
        std::string_view run = line.substr(start, pos - start);
        const std::string_view whole = run;
        const bool afterWord = start > 0 && (IsKanji(RuneBefore(line, start).cp) || IsKatakana(RuneBefore(line, start).cp));
        // The kana of a common word called by an honorific is a person of the document (がんちゃん; kanaWords_).
        if (!afterWord && dict::InClass(HDTRANS_CLASS("word.kana-before-word"), run)) kanaWordCalled_.emplace(run);
        auto name = [&](std::string_view t) {
            const char32_t first = FirstRune(t).cp;
            if (first == U'お' || first == U'ご' || !AllRunes(t, IsHiragana) || RoleLike(t)) return false;
            const DictFlags f = Flags(t);
            return (f.layerGiven || f.layerSurname) && !f.role && !f.thing &&
                   Flags(std::string(t) + std::string(h)).records == 0;
        };
        // さん or ちゃん as written, then a mark or a case particle, after a run with no small っ (spec LEX-7550).
        auto wordStartCall = [&](std::string_view t) {
            if ((h != "さん" && h != "ちゃん") || t.find("っ") != std::string_view::npos) return false;
            const std::string_view after = line.substr(pos);
            if (!after.starts_with(h)) return false;
            const std::string_view next = after.substr(h.size());
            return next.empty() || (!IsHiragana(FirstRune(next).cp) && !IsKatakana(FirstRune(next).cp) && !IsKanji(FirstRune(next).cp) &&
                                    FirstRune(next).cp != U'ー' && FirstRune(next).cp != U'〜') ||
                   InRunes(FirstRune(next).cp, "がはもをにへ");
        };
        // Kana no dictionary has, standing as the whole run before the honorific, which no word of two
        // kana or more starts (みいちゃん, のんちゃん; spec LEX-4826): a name written as it is spelled.
        auto unknown = [&](std::string_view t) {
            const char32_t first = FirstRune(t).cp;
            if (first == U'お' || first == U'ご' || !AllRunes(t, IsHiragana) || RoleLike(t) || Flags(t).records > 0 ||
                InRunes(first, "はがをにともへでやの") || t.ends_with("っ") ||
                dict::InClass(HDTRANS_CLASS("kana.kin-before-chan"), t)) {
                return false;
            }
            // No form of a verb or adjective of the dictionary (いい先生: いい).
            if (InflectedRun(t)) return false;
            // No small vowel (あぁいう先生), no kana said twice in a row (ぐぬぬ先生) and no sound said twice
            // (どくんどくん).
            for (std::size_t b = 0; b < t.size(); b += RuneAt(t, b).size) {
                if (InRunes(RuneAt(t, b).cp, "ぁぃぅぇぉゎ")) return false;
                if (b > 0 && RuneAt(t, b).cp == RuneBefore(t, b).cp) return false;
            }
            const std::string withHonorific = std::string(t) + std::string(h);
            if (withHonorific.size() % 2 == 0 && withHonorific.substr(0, withHonorific.size() / 2) == withHonorific.substr(withHonorific.size() / 2)) {
                return false;
            }
            // No word ends in the honorific from inside the run (をたくさん: たくさん); one kana with the honorific
            // (さきさん: きさん) is such a word only after お or ご (spec LEX-6301).
            for (std::size_t b = 0; b < t.size(); b += RuneAt(t, b).size) {
                const std::string_view tail = t.substr(b);
                if (b > 0 && RuneCount(tail) == 1 && !InRunes(FirstRune(tail).cp, "おご")) continue;
                if (Flags(std::string_view(withHonorific).substr(b)).records > 0) return false;
            }
            // A run that starts with a word of two kana or more (かおる: かお, なかしま: なか) is a name only before an
            // honorific of a call, and then one that stands bare only where a name stands (spec LEX-7550).
            for (std::size_t e = RuneAt(t, 0).size; e < t.size(); e += RuneAt(t, e).size) {
                if (e >= RuneAt(t, 0).size * 2 && Flags(t.substr(0, e)).records > 0) {
                    if (!wordStartCall(t)) return false;
                    kanaWordStart_.emplace(t);
                    return true;
                }
            }
            return true;
        };
        auto calledWord = [&](std::string_view t) {
            const char32_t first = FirstRune(t).cp;
            // No small っ, which drawn-out words take (たっくさん) and no name of this kind does.
            if (first == U'お' || first == U'ご' || !AllRunes(t, IsHiragana) || RoleLike(t) ||
                t.find("っ") != std::string_view::npos || dict::InClass(HDTRANS_CLASS("kana.kin-before-chan"), t)) {
                return false;
            }
            // A verb in its dictionary form, which given names take (のぼる, ひかる, しげる), but no adjective's
            // (えらいさん).
            const bool verbForm = !t.ends_with("い") && PredicateForm(t);
            const DictFlags f = Flags(t);
            // A place noun only where the name layer has it too (さきさん 사키 씨; not うちさん).
            if ((f.records == 0 && !verbForm) || f.role || f.thing || f.pronoun || f.human ||
                (f.place && !f.layerGiven && !f.layerSurname) ||
                !(verbForm || CalledWordClass(t))) {
                return false;
            }
            // The honorific as written, not drawn out (ありがとちゃーん), and then a mark or a case particle: not ちゃんと
            // (だからちゃんと) or くんな, くんだ, くんの, which also spell 来るな (ついてくんな). と after an honorific
            // is the particle (わたるさんと会った) unless the two spell a word of honorific.and-word.
            const std::string_view after = line.substr(pos);
            if (!after.starts_with(h)) return false;
            const std::string_view next = after.substr(h.size());
            if (!next.empty() && IsHiragana(FirstRune(next).cp) && !InRunes(FirstRune(next).cp, "がはもをにへや") &&
                !(FirstRune(next).cp == U'と' && !dict::InClass(HDTRANS_CLASS("honorific.and-word"), std::string(h) + "と"))) {
                return false;
            }
            // Nor the whole run with the honorific a word, nor a word of two or more kana of the run's end with it
            // (はたくさん: たくさん); one kana with the honorific (さきさん: きさん) belongs to the honorific only
            // after お or ご, which make a word of it.
            const std::string withHonorific = std::string(t) + std::string(h);
            for (std::size_t b = 0; b < t.size(); b += RuneAt(t, b).size) {
                const std::string_view tail = t.substr(b);
                if (b > 0 && RuneCount(tail) == 1 && !InRunes(FirstRune(tail).cp, "おご")) continue;
                if (Flags(std::string_view(withHonorific).substr(b)).records > 0) return false;
            }
            for (std::size_t b = 0; b < t.size(); b += RuneAt(t, b).size) {
                if (InRunes(RuneAt(t, b).cp, "ぁぃぅぇぉゎ")) return false;
                if (b > 0 && RuneAt(t, b).cp == RuneBefore(t, b).cp) return false;
            }
            return true;
        };
        bool found = false;
        // An old woman's name: お and two kana before the honorific, the run starting at no kana, which no
        // dictionary has with or without the honorific (おふくさん 오후쿠 씨, おふみちゃん; not おばさん,
        // おかあさん; spec LEX-4953).
        // Not a kin or role word said with お (name.o-word: おとうさま, おにいちゃん, おひめさま).
        const bool oWord = dict::InClass(HDTRANS_CLASS("name.o-word"), run);
        if (!afterWord && !oWord && RuneCount(run) == 3 && run.starts_with("お") && Flags(run).records == 0 &&
            Flags(std::string(run) + std::string(h)).records == 0 && !dict::InClass(HDTRANS_CLASS("kana.kin-before-chan"), run) &&
            !RoleLike(run)) {
            bool plain = true;
            for (std::size_t b = 0; b < run.size(); b += RuneAt(run, b).size) plain = plain && !InRunes(RuneAt(run, b).cp, "ぁぃぅぇぉゃゅょっゎー");
            if (plain && (start == 0 || !IsHiragana(RuneBefore(line, start).cp))) {
                out.emplace_back(run);
                continue;
            }
        }
        // The whole run, two to four kana after no kana, kanji or katakana, when no dictionary has it.
        if (!afterWord) {
            const std::size_t n = RuneCount(run);
            if (n >= 2 && n <= 4 && unknown(run)) {
                out.emplace_back(run);
                continue;
            }
            // A common word or a verb form of two to four kana standing as the whole run before an
            // honorific of a call (つきさん, のぼるさん, ひさしさん, うちださん): the name of a person there,
            // not a person, role, creature, food or adverb word, a pronoun or a kin term, and no word with
            // the honorific (みなさん) or ending in it (たくさん; spec LEX-6301).
            if (n >= 2 && n <= 4 && dict::InClass(HDTRANS_CLASS("honorific.kana-call"), h) && calledWord(run)) {
                out.emplace_back(run);
                calledWords_.emplace(run);
                continue;
            }
        }
        for (int k = 0; k < 2 && !run.empty(); k++) {
            const std::size_t n = RuneCount(run);
            const bool particle = IsParticleRune(FirstRune(run).cp);
            // Two kana of the name layer only as the whole run before さん or ちゃん (ゆいさん, ななちゃん; spec LEX-7550).
            const bool shortCall = n == 2 && k == 0 && !afterWord && wordStartCall(run);
            if ((k == 1 || !particle || !afterWord) && (n >= 3 || shortCall) && n <= 4 && name(run)) {
                out.emplace_back(run);
                found = true;
                break;
            }
            if (!particle) break;
            run.remove_prefix(FirstRune(run).size);
        }
        // In a longer run, its last four or three kana, when the whole run with the honorific
        // is no word (ねえあおいさん, ほらひかりちゃん).
        if (found || RuneCount(whole) <= 4 || Flags(std::string(whole) + std::string(h)).records > 0) continue;
        for (const std::size_t n : {std::size_t{4}, std::size_t{3}}) {
            std::string_view t = whole;
            for (std::size_t skip = RuneCount(whole) - n; skip > 0; skip--) t.remove_prefix(FirstRune(t).size);
            if (name(t)) {
                out.emplace_back(t);
                break;
            }
        }
    }
    return out;
}

bool Registry::Addressed(std::string_view line, std::string_view t) {
    for (const std::string_view h : dict::ClassMembers(HDTRANS_CLASS("honorific.name"))) {
        if (line.find(std::string(t) + std::string(h)) != std::string_view::npos) return true;
    }
    bool script = false;
    return Label(line, script) == t;
}

bool Registry::Guarded(std::string_view line, std::size_t a, std::size_t b) {
    const std::string_view t = line.substr(a, b - a), rest = line.substr(b), at = line.substr(a);
    // A common word with the start of the text after it that keeps the word (桜が咲いた, 空を見上げる).
    if (WordContextAt(t, at) && !Addressed(line, t)) return true;
    if (snap_ == nullptr) return false;
    std::string_view tail = line.substr(a);
    if (tail.size() > 48) {
        std::size_t k = 48;
        while (k > 0 && (static_cast<unsigned char>(tail[k]) & 0xC0) == 0x80) k--;
        tail = tail.substr(0, k);
    }
    const char32_t next = FirstRune(rest).cp;
    // A verb or adjective stem before an honorific is the name it calls (つきさん, さとるさん; spec LEX-6301).
    const bool called = calledWords_.contains(t) && !KanaHonorificAt(rest).empty();
    dict::LookupContext ctx;
    ctx.plain = &snap_->Plain();  // Lexical guards use base rows, never additional plain endings.
    const dict::Candidates cands = snap_->GetWordInfo(tail, dict::LookupMode::General, ctx);
    for (const dict::Candidate& c : cands.list) {
        if (c.user != nullptr || c.codes == nullptr) continue;
        const bool person = c.codes->sem.Text().starts_with("QPN");
        const bool verb = !c.codes->part.Empty() && (c.codes->part.Tag() == 'M' || c.codes->part.Tag() == 'H');
        if (c.source.size() > t.size() && !person && !(called && verb)) return true;
        if (c.source.size() == t.size() && !c.codes->part.Empty() &&
            (c.codes->part.Tag() == 'M' || c.codes->part.Tag() == 'H') && IsHiragana(next) && !IsParticleRune(next) && !called) {
            return true;
        }
    }
    return false;
}

}  // namespace hdTrans::names
