#include "core/pipeline/segment.h"

#include <algorithm>

#include "core/dict/classes.h"
#include "core/names/chars.h"
#include "core/names/labels.h"
#include "core/names/name_cues.h"
#include "core/pipeline/runes.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"

namespace hdTrans::pipeline {

namespace internal {

namespace {

constexpr int kChunkBefore = 40;
constexpr int kChunkAfter = 10;

// Endings that end a clause only after one of the given characters.
struct ConjunctiveAfter {
    std::string_view ending;
    std::u32string_view before;
};

constexpr ConjunctiveAfter kConjunctiveAfter[] = {
    {"で", U"んい"},        // 読んで, 泳いで, ないで (not the particle で)
    {"し", U"いるだすうく"},  // 行くし, いいし, だし
    {"が", U"たいるうすだん"},  // 思ったが, ですが, ませんが
};

bool IsSentenceEnd(char32_t r) { return RuneIn(r, U"。．！？!?.\n\r"); }

// A space, an ideographic space or a tab.
bool IsBlank(char32_t r) { return r == U' ' || r == U'　' || r == U'\t'; }

std::string_view TrimLeftRunes(std::string_view s, std::u32string_view set) {
    while (!s.empty()) {
        const text::Rune r = text::DecodeRune(s);
        if (!RuneIn(r.cp, set)) break;
        s.remove_prefix(r.size);
    }
    return s;
}

// The characters other than white space of text from piece k, byte from, before the
// first sentence end; a span counts as one.
int CharsBeforeEnd(const output::Pieces& text, size_t k, size_t from) {
    int n = 0;
    for (; k < text.size(); k++, from = 0) {
        if (text[k].span != output::SpanText) {
            n++;
            continue;
        }
        for (std::string_view s = std::string_view(text[k].text).substr(from); !s.empty();) {
            const text::Rune r = text::DecodeRune(s);
            if (IsSentenceEnd(r.cp)) return n;
            if (!text::IsSpace(r.cp)) n++;
            s.remove_prefix(r.size);
        }
    }
    return n;
}

// The length of the personal pronoun that s starts with, 0 for none: one of the speaker or the
// listener, or 彼 and 彼女 with their plurals; not あいつ, そいつ or 奴, which a clause before them
// often describes (悪口ばっか言ってる あいつら, と呼ばれている 奴).
std::size_t Person(std::string_view s) {
    std::size_t n = 0;
    auto take = [&](std::string_view m) {
        if (m.size() > n && s.starts_with(m)) n = m.size();
    };
    for (const dict::ClassId set : {HDTRANS_CLASS("pronoun.first-person"), HDTRANS_CLASS("pronoun.listener")}) {
        for (const std::string_view m : dict::ClassMembers(set)) take(m);
    }
    for (const std::string_view m : {"彼", "彼女", "彼ら", "彼女ら"}) take(m);
    return n;
}

// Whether s opens with a personal pronoun that starts a phrase of its own: not one before の (a
// clause before a space describes the noun after 彼女の) or one running into a longer word (君主).
bool PersonOpens(std::string_view s) {
    const std::size_t n = Person(s);
    if (n == 0) return false;
    std::string_view rest = s.substr(n);
    for (const std::string_view plural : {"たち", "達", "ら", "等", "ども"}) {
        if (rest.starts_with(plural)) {
            rest.remove_prefix(plural.size());
            break;
        }
    }
    return !rest.starts_with("の") && !IsKanjiRune(text::DecodeRune(rest).cp);
}

// Whether s ends with a whole personal pronoun word, after a space, a mark or the start (ぼく, おれ たち).
bool PronounEnds(std::string_view s) {
    std::size_t start = s.size();
    while (start > 0) {
        const text::Rune r = LastRune(s.substr(0, start));
        const char32_t cp = r.cp;
        const std::size_t before = start - r.size;
        if (r.size == 0 || !IsJapaneseRune(cp) || cp == U'、' || cp == U'。' || cp == U'「' || cp == U'」' || cp == U'…') break;
        start = before;
    }
    const std::string_view word = s.substr(start);
    std::size_t n = Person(word);
    if (n == 0) return false;
    std::string_view rest = word.substr(n);
    for (const std::string_view plural : {"たち", "達", "ら", "等", "ども"}) {
        if (rest == plural) return true;
    }
    return rest.empty();
}

// Whether a form before a pronoun goes on into it: the quoting という and the よう of a purpose,
// which describe or lead to it (きさまという やつ, 助かるよう 俺が), the なく of "not this but"
// (父さんじゃなく 俺を), and the explanatory んだ, after which the pronoun is the subject said last
// (どんだけ私のこと好きなんだ お前).
bool ClauseRunsOn(std::string_view s) {
    return s.ends_with("いう") || s.ends_with("よう") || s.ends_with("なく") || s.ends_with("んだ");
}

// Whether a question word stands in the last characters of s before its なんだ, with more than it between them (not 誰なんだ).
bool AsksBefore(std::string_view s) {
    constexpr std::size_t kReach = 72;
    s.remove_suffix(std::string_view("なんだ").size());
    if (s.size() > kReach) s.remove_prefix(s.size() - kReach);
    for (const std::string_view word : dict::ClassMembers(HDTRANS_CLASS("question.wonder"))) {
        if (const std::size_t at = s.find(word); at != std::string_view::npos && at + word.size() < s.size()) return true;
    }
    return false;
}

// The bytes of the noun rest opens with: kanji, katakana, marks and the い of an adjective, any text in quotes, and お or ご
// before a kanji; 0 for none.
std::size_t NounOpens(std::string_view rest) {
    constexpr std::size_t kNoun = 60;
    bool quoted = false;
    std::size_t at = 0;
    if (const text::Rune r = text::DecodeRune(rest); RuneIn(r.cp, U"おご") && IsKanjiRune(text::DecodeRune(rest.substr(r.size)).cp)) at = r.size;
    while (at < rest.size() && at < kNoun) {
        const text::Rune r = text::DecodeRune(rest.substr(at));
        quoted = r.cp == U'「' || r.cp == U'『' || (quoted && r.cp != U'」' && r.cp != U'』');
        if (!quoted && !IsKanjiRune(r.cp) && !IsKatakanaRune(r.cp) && !RuneIn(r.cp, U"「」『』い")) break;
        at += r.size;
    }
    return at;
}

// Whether s in ます or ました has a word of its own with a case particle and rest opens with a noun that the polite form may
// describe: one that が, は or を marks after ます (こちらにあります 白い粉は, 私が出演します 舞台が; not キャッチボールします
// 殻で), one said of the place it is in (市内にあります 工場に, あちらにあります 本丸です), and one that names who speaks (横浜から
// 参りました 佐藤です, 司会を務めます 佐藤と申します; not 火を弱めます 中火です).
bool DescribedNoun(std::string_view s, std::string_view rest, const dict::Snapshot* snap) {
    constexpr std::size_t kReach = 72;
    if (s.size() > kReach) s.remove_prefix(s.size() - kReach);
    if (const std::size_t space = s.rfind(' '); space != std::string_view::npos) s.remove_prefix(space + 1);
    const auto holds = [s](std::string_view w) { return s.find(w) != std::string_view::npos; };
    const bool past = s.ends_with("ました");
    if (!past && !s.ends_with("ます")) return false;
    if (!holds("が") && !holds("に") && !holds("を") && !(past && holds("から"))) return false;
    const std::size_t n = NounOpens(rest);
    if (n == 0) return false;
    const std::string_view noun = rest.substr(0, n), after = rest.substr(n);
    const bool stands = s.ends_with("にあります") || s.ends_with("にございます");
    if (dict::StartsWithMember(HDTRANS_CLASS("segment.naming"), after) > 0) return true;
    if (const std::size_t copula = dict::StartsWithMember(HDTRANS_CLASS("segment.introduces"), after);
        copula > 0 && !IsJapaneseRune(text::DecodeRune(after.substr(copula)).cp)) {
        return stands || (snap != nullptr && names::internal::AllRunes(noun, names::internal::IsKanji) && names::SpeakerWord(*snap, noun));
    }
    const char32_t next = text::DecodeRune(after).cp;
    if (RuneIn(next, U"にでへ")) return stands;
    return !past && !s.ends_with("てます") && !s.ends_with("でます") && !s.ends_with("てあります") && RuneIn(next, U"がはを");
}

// Whether s ends in the ます or ました of a verb in す said plainly (人をだました, 目を覚ます, おじゃました): a polite form
// has a kana of the い or え row before it or the kanji of a verb read with it (見ます).
bool PlainMasu(std::string_view s) {
    for (const std::string_view w : {"ます", "ました"}) {
        if (!s.ends_with(w)) continue;
        const std::string_view head = s.substr(0, s.size() - w.size());
        const char32_t c = LastRune(head).cp;
        if (IsKanjiRune(c)) return dict::EndsWithMember(HDTRANS_CLASS("segment.su-verb"), head) > 0;
        return RuneIn(c, U"かがさだなはばまやらわゃうくすつづぬぶむゆるおこごそとどぼもよろ") && !head.ends_with("ます");  // ますます
    }
    return false;
}

// Whether the predicate s ends in cannot describe the word after the space, rest, and so ends its phrase there (spec
// GRM-8474): a polite form (分かります イヤホンで), the copula だ or an explanatory んだ (何だ あれ, 助かったんだ もっと),
// a reply or relief alone in its phrase (わかった ご苦労), the casual guess (分かるやろ お前), and any predicate before a word
// that opens a clause (行きたい でも). A particle or a formal noun after the space goes on
// from the predicate (行きます から).
bool FinalPredicate(std::string_view s, std::string_view rest, const dict::Snapshot* snap) {
    const auto stops = [](std::string_view t) { return t.empty() || !IsJapaneseRune(text::DecodeRune(t).cp); };
    if (dict::StartsWithMember(HDTRANS_CLASS("segment.bound-follower"), rest) > 0) return false;
    const text::Rune first = text::DecodeRune(rest);
    if (RuneIn(first.cp, U"がかしとよねわのなぜぞもはをにでさ") && stops(rest.substr(first.size))) return false;
    if (first.cp == U'と' && dict::StartsWithMember(HDTRANS_CLASS("verb.speech"), rest.substr(first.size)) > 0) return false;
    if (dict::EndsWithMember(HDTRANS_CLASS("segment.no-predicate"), s) > 0) return false;
    if (dict::EndsWithMember(HDTRANS_CLASS("segment.guess-final"), s) > 0) return true;  // 分かるやろ お前 알겠지 너
    if (dict::EndsWithMember(HDTRANS_CLASS("segment.polite-final"), s) > 0 && !PlainMasu(s)) {
        // A single kanji alone would be read by its sound (青 赤, 秋 刀…), and the noun may be what the verb describes.
        if (IsKanjiRune(first.cp) && stops(rest.substr(first.size))) return false;
        if (DescribedNoun(s, rest, snap)) return false;
        return !(rest.starts_with("だって") && stops(rest.substr(std::string_view("だって").size())));  // そうです だって。 is hearsay
    }
    const char32_t last = LastRune(s).cp;
    // A quality asked about keeps the ending of a question (どこがすてきなんだ 今の話).
    if (s.ends_with("なんだ") && AsksBefore(s)) return false;
    if (IsKanjiRune(first.cp) && stops(rest.substr(first.size))) return false;
    // Not a だ that lists with a だって (勉強会だ ミーティングだって 스터디 그룹이니 회의니), nor what a pronoun is the subject of
    // (好きなんだ お前).
    constexpr std::size_t kListed = 240;
    if (last == U'だ' && rest.substr(0, kListed).find("だって") == std::string_view::npos && !(s.ends_with("んだ") && PersonOpens(rest))) {
        if (dict::EndsWithMember(HDTRANS_CLASS("segment.copula-final"), s) > 0) return true;
        const char32_t before = LastRune(s.substr(0, s.size() - LastRune(s).size)).cp;
        if (IsKanjiRune(before) || IsKatakanaRune(before)) return true;
    }
    // The phrase from the last space or mark.
    std::size_t start = s.size();
    while (start > 0) {
        const text::Rune r = LastRune(s.substr(0, start));
        if (!IsJapaneseRune(r.cp)) break;
        start -= r.size;
    }
    const std::string_view phrase = s.substr(start);
    // The adjective may describe a noun in kanji (良かった 点); said again it is the cry (良かった 良かった).
    if (dict::InClass(HDTRANS_CLASS("segment.reply-phrase"), phrase)) {
        return !(phrase == "よかった" || phrase == "良かった") || !IsKanjiRune(first.cp) || rest.starts_with(phrase);
    }
    // A verb in another kana of the う row after a kanji (出す でも), or in ます (冷ます はい); not く but in 行く, for 早く and 全く
    // are adverbs.
    const bool verb = PlainMasu(s) || (RuneIn(last, U"うすつぬむぶ") && IsKanjiRune(LastRune(s.substr(0, s.size() - LastRune(s).size)).cp));
    if (!RuneIn(last, U"いただる") && !verb && !s.ends_with("行く")) return false;
    if (dict::StartsWithMember(HDTRANS_CLASS("segment.clause-opener"), rest) > 0) return true;
    const std::size_t word = dict::StartsWithMember(HDTRANS_CLASS("segment.reply-opener"), rest);
    return word > 0 && stops(rest.substr(word));
}

}  // namespace

bool KanaSpace(std::string_view s, size_t i, const dict::Snapshot* snap) {
    // The run of spaces is read only after a hiragana, so that a long run costs one pass.
    const char32_t last = LastRune(s.substr(0, i)).cp;
    if (!IsHiraganaRune(last)) return false;
    std::string_view rest = s.substr(i);
    while (!rest.empty() && rest[0] == ' ') rest.remove_prefix(1);
    const char32_t first = text::DecodeRune(rest).cp;
    // Of what is written with a digit, １人で opens a clause (カッコイイ １人で 멋지다 혼자서).
    if (!IsJapaneseRune(first)) {
        return dict::StartsWithMember(HDTRANS_CLASS("segment.clause-opener"), rest) > 0 && FinalPredicate(s.substr(0, i), rest, snap);
    }
    // だって and たって before a space go on into what follows: the "even" of a noun and the
    // concession of a past (花奈だって 先輩の 카나도, どう考えたって 彼女を 어떻게 생각해도); only at the
    // end of the sentence, or before what asks about it, are they the hearsay (帰ってきたって 돌아왔대). The
// のだって of a nominalized verb, 何だって (뭐라고) and the て form of 当たる (に当たって) keep the space as it
// was.
    // A だって standing between spaces opens a clause (じゃなくて だって 頭に 아니고 그치만 머리에): the space
    // before it parts it from what it follows. After a pronoun spelled in kana it is that pronoun's
    // "even" (ぼく だって がんばる 나도), so the space goes on.
    if (rest.starts_with("だって") && (rest.substr(std::string_view("だって").size()).starts_with(" ") ||
                                     rest.substr(std::string_view("だって").size()).starts_with("、"))) {
        return !PronounEnds(s.substr(0, i));
    }
    // A hearsay asked about stays apart (帰ってきたって 本当か？ 돌아왔대 진짜야?).
    if (const std::string_view head = s.substr(0, i); (head.ends_with("だって") || head.ends_with("たって")) &&
                                                       !head.ends_with("のだって") && !head.ends_with("何だって") &&
                                                       !head.ends_with("なんだって") && !head.ends_with("当たって") &&
                                                       !head.ends_with("あたって")) {
        for (const std::string_view q : {"本当", "ほんと", "ホント", "マジ", "嘘", "うそ"}) {
            if (rest.starts_with(q)) return true;
        }
        return false;
    }
    // な after a verb's dictionary form ends a prohibition before a space when what follows backs the order:
    // a reason, a warning or reassurance, the speaker, or the one told (言うな だから 말하지 마 그러니까, 心配するな 俺がいる
    // 걱정하지 마 내가 있다, 泣くな お前). Without such a cue the な may be the speaker's remark about someone
    // and the space stays as it was; with a person spoken of after it (むちゃくちゃ言うな この人 말하는구나 이 사람)
    // cx:na-observed:35 reads the remark. The な of manner and look never ends
    // (ような, そうな, ふうな).
    if (last == U'な') {
        const std::string_view head = s.substr(0, i);
        const std::string_view before = head.substr(0, head.size() - std::string_view("な").size());
        bool cue = false;
        for (const std::string_view c : {"だから", "俺", "おれ", "オレ", "私", "わたし", "あたし", "僕", "ぼく", "大丈夫", "いいな", "いいか",
                                         "いいね", "分かった", "わかった", "お前", "おまえ", "あんた", "君", "きみ", "貴様", "てめえ",
                                         "さもないと", "さもなきゃ", "でないと", "じゃないと", "頼む", "お願い", "落ち着", "安心", "心配"}) {
            cue = cue || rest.starts_with(c);
        }
        // So does the な of a state the speaker observes, which forbids nothing: a verb of verb.observed-state (気になるな
        // 신경 쓰이네), a て-form with いる (知っているな, ツイてるな) or ござる, おる; and よろしく頼むな, a request.
        cue = cue || head.ends_with("てるな") ||
              head.ends_with("ているな") || head.ends_with("でるな") || head.ends_with("でいるな") || head.ends_with("ござるな") ||
              head.ends_with("おるな") || head.ends_with("よろしく頼むな");
        // 言ってくれるな and やってくれるな, the speaker's remark on what was said or done (cx:na-observed:30), end before
        // a conjunction (やってくれるな だが 해 주는구나 하지만).
        if (head.ends_with("ってくれるな")) {
            for (const std::string_view c : {"だが", "でも", "しかし", "けど", "だけど", "けれど"}) cue = cue || rest.starts_with(c);
        }
        if (!cue && before.size() > LastRune(before).size) {
            const std::string_view stem = before.substr(0, before.size() - LastRune(before).size);
            cue = dict::EndsWithMember(HDTRANS_CLASS("verb.observed-state"), stem) > 0;
        }
        if (cue && RuneIn(LastRune(before).cp, U"うくすつぬむぶぐる") && !head.ends_with("ような") && !head.ends_with("そうな") &&
            !head.ends_with("ふうな") && !head.ends_with("こうな") && !head.ends_with("どうな")) {
            return true;
        }
    }
    // なきゃ and なくちゃ say what must be done where the phrase ends (急がなきゃ 急がなきゃ 서둘러야 한다), but before words that judge
    // the condition the sentence goes on (コケなきゃ 大丈夫 넘어지지 않으면 괜찮아).
    if (last == U'ゃ' && dict::StartsWithMember(HDTRANS_CLASS("segment.condition-judged"), rest) > 0) {
        const std::string_view head = s.substr(0, i);
        if (head.ends_with("なきゃ") || head.ends_with("なくちゃ")) return false;
    }
    if (FinalPredicate(s.substr(0, i), rest, snap)) return true;
    return RuneIn(last, U"ねよさわぞぜ") ||
           (IsKanjiRune(first) && !RuneIn(last, U"いただるうくすつぬむぶぐなのはがをにでともへやか")) ||
           (RuneIn(last, U"いただるうくすつぬむぶぐ") && PersonOpens(rest) && !ClauseRunsOn(s.substr(0, i)));
}

bool AskedPerson(std::string_view text) {
    std::size_t end = 0;
    while (end < text.size() && IsJapaneseRune(text::DecodeRune(text.substr(end)).cp)) end += text::DecodeRune(text.substr(end)).size;
    const std::string_view word = text.substr(0, end);
    if (word.empty() || !RuneIn(text::DecodeRune(text.substr(end)).cp, U"？?")) return false;
    return Person(word) == word.size() || dict::InClass(HDTRANS_CLASS("segment.group-called"), word) ||
           dict::EndsWithMember(HDTRANS_CLASS("honorific.name"), word) > 0 ||
           dict::EndsWithMember(HDTRANS_CLASS("honorific.honoured-person"), word) > 0 ||
           dict::EndsWithMember(HDTRANS_CLASS("noun.address-title"), word) > 0;
}

bool Conjunctive(std::string_view s) {
    if (dict::EndsWithMember(HDTRANS_CLASS("ending.conjunctive"), s) > 0) return true;
    for (const ConjunctiveAfter& p : kConjunctiveAfter) {
        if (s.ends_with(p.ending) && RuneIn(LastRune(s.substr(0, s.size() - p.ending.size())).cp, p.before)) return true;
    }
    return false;
}

size_t ColumnGap(std::string_view s, size_t i, bool lineBefore, bool lineAfter) {
    // The checks on the characters around i come before the run is read, so that only the
    // first blank of a run reads it and a long run costs one pass.
    if (i >= s.size() || !IsBlank(text::DecodeRune(s.substr(i)).cp)) return i;
    auto lineEnd = [](char32_t r) { return r == U'\n' || r == U'\r'; };
    const text::Rune last = LastRune(s.substr(0, i));
    if (i == 0 ? !lineBefore : (IsBlank(last.cp) || lineEnd(last.cp))) return i;
    const size_t blanks = RunOf(s.substr(i), IsBlank);
    const std::string_view run = s.substr(i, blanks);
    if (run.find('\t') == std::string_view::npos && LastRune(run).size == blanks) return i;
    const size_t end = i + blanks;
    const text::Rune next = text::DecodeRune(s.substr(end));
    if (end == s.size() ? !lineAfter : lineEnd(next.cp)) return i;
    // A single kanji on each side, each standing alone: a two-character name padded to the
    // width of three (林  涛).
    const auto alone = [&](size_t at, bool more) {
        if (at == 0 || at == s.size()) return !more;
        const char32_t r = at < i ? LastRune(s.substr(0, at)).cp : text::DecodeRune(s.substr(at)).cp;
        return IsBlank(r) || lineEnd(r);
    };
    if (IsKanjiRune(last.cp) && IsKanjiRune(next.cp) && alone(i - last.size, lineBefore) &&
        alone(end + next.size, lineAfter)) {
        return i;
    }
    return end;
}

size_t EscapeGap(std::string_view s, size_t i, bool lineBefore, bool lineAfter) {
    // Only the first blank of a run reads the run, so that a long run costs one pass.
    if (i >= s.size() || (s[i] != '\\' && !IsBlank(text::DecodeRune(s.substr(i)).cp))) return i;
    const text::Rune last = LastRune(s.substr(0, i));
    if (i == 0 ? !lineBefore : (last.cp == U'\n' || last.cp == U'\r')) return i;
    if (s[i] != '\\' && IsBlank(last.cp)) return i;
    const auto lower = [](char c) { return c >= 'a' && c <= 'z'; };
    const auto escape = [&](size_t at) {
        return at + 1 < s.size() && s[at] == '\\' && (s[at + 1] == 'n' || s[at + 1] == 'r' || s[at + 1] == 't') &&
               (at + 2 == s.size() || !lower(s[at + 2]));
    };
    size_t at = i + RunOf(s.substr(i), IsBlank);
    // An escape, not a backslash in Latin text (C:\temp, \\n) or before a Latin word (\notag).
    const char before = at > 0 ? s[at - 1] : ' ';
    if (lower(before) || (before >= 'A' && before <= 'Z') || (before >= '0' && before <= '9') || before == '\\') return i;
    if (!escape(at)) return i;
    // A run of escapes (\r\n) with the blanks between them.
    while (escape(at)) at += 2 + RunOf(s.substr(at + 2), IsBlank);
    if (at == s.size() ? !lineAfter : (s[at] == '\n' || s[at] == '\r')) return i;
    return at;
}

bool BetweenWords(std::string_view s, size_t i) {
    auto word = [](char32_t r) { return r != text::kReplacement && !IsBlank(r) && r != U'\n' && r != U'\r'; };
    const text::Rune last = LastRune(s.substr(0, i));
    if (!word(last.cp)) return false;  // before the run is read: one pass per run
    const char32_t before = LastRune(s.substr(0, i - last.size)).cp;
    const std::string_view rest = TrimLeftRunes(s.substr(i), U" 　\t");
    const text::Rune first = text::DecodeRune(rest);
    const char32_t next = text::DecodeRune(rest.substr(first.size)).cp;
    return word(last.cp) && word(first.cp) && (word(before) || word(next));
}

}  // namespace internal

std::vector<Chunk> Segment(const output::Pieces& pieces, std::vector<std::string>* gaps, const dict::Snapshot* snap) {
    using namespace internal;
    std::vector<Chunk> parts;
    std::vector<std::string> gapsBefore;
    Chunk part;
    std::string gap;  // the column separator before part
    size_t captionEnd = 0, offset = 0;
    names::internal::MarkedLabel marked;  // a label that ≫ or 》 closes (高橋≫でも)
    if (!pieces.empty() && (pieces[0].span == output::SpanText || pieces[0].span == output::SpanWord)) {
        std::string head;
        for (const output::Piece& p : pieces) {
            if (p.span != output::SpanText && p.span != output::SpanWord) break;
            head += p.text;
        }
        marked = snap != nullptr ? names::MarkedSpeakerOf(*snap, head) : names::internal::MarkedLabelOf(head);
    }
    if (!pieces.empty() && pieces[0].span == output::SpanText) {
        const std::string& first = pieces[0].text;
        std::string head;
        if (pieces.size() > 1 && pieces[1].span == output::SpanWord) {
            const size_t open = std::min(first.find('('), first.find("（"));
            if (open != std::string::npos && names::internal::CaptionLead(std::string_view(first).substr(0, open))) {
                for (const output::Piece& p : pieces) {
                    if (p.span != output::SpanText && p.span != output::SpanWord) break;
                    head += p.text;
                }
            }
        }
        captionEnd = names::internal::CaptionLabelEnd(head.empty() ? std::string_view(first) : std::string_view(head));
    }
    int count = 0;
    for (size_t k = 0; k < pieces.size(); k++) {
        const output::Piece& p = pieces[k];
        const size_t pieceStart = offset;
        offset += p.text.size();
        if (p.span != output::SpanText) {
            if (p.text == output::kPhraseGap) {
                if (!part.empty()) {
                    parts.push_back(std::move(part));
                    gapsBefore.push_back(std::move(gap));
                    part.clear();
                    gap = std::string(output::kPhraseGap);
                }
                count = 0;
                continue;
            }
            part.push_back(p);
            continue;
        }
        const std::string_view t = p.text;
        size_t start = 0;
        // A speaker label or an aside in round brackets that opens the line ends a chunk.
        const size_t labelEnd = captionEnd > pieceStart && captionEnd <= offset ? captionEnd - pieceStart : 0;
        for (size_t i = 0; i < t.size();) {
            const text::Rune r = text::DecodeRune(t.substr(i));
            if (i == labelEnd && i > start) {
                output::Add(part, t.substr(start, i - start));
                parts.push_back(std::move(part));
                gapsBefore.push_back(std::move(gap));
                part.clear();
                gap.clear();
                start = i;
                count = 0;
            }
            // The mark of such a label stands between two chunks as typed.
            if (marked.end > 0 && pieceStart + i == marked.mark) {
                output::Add(part, t.substr(start, i - start));
                parts.push_back(std::move(part));
                gapsBefore.push_back(std::move(gap));
                part.clear();
                gap = std::string(t.substr(i, marked.end - marked.mark));
                start = i = i + (marked.end - marked.mark);
                count = 0;
                continue;
            }
            size_t gapEnd = ColumnGap(t, i, k > 0, k + 1 < pieces.size());
            if (gapEnd == i) gapEnd = EscapeGap(t, i, k > 0, k + 1 < pieces.size());
            if (gapEnd != i) {
                output::Add(part, t.substr(start, i - start));
                if (!part.empty()) {
                    parts.push_back(std::move(part));
                    gapsBefore.push_back(std::move(gap));
                    part.clear();
                    gap.clear();
                }
                gap += t.substr(i, gapEnd - i);
                start = i = gapEnd;
                count = 0;
                continue;
            }
            if ((r.cp == U'　' || (r.cp == U' ' && KanaSpace(t, i, snap))) && i > start && BetweenWords(t, i)) {
                output::Add(part, t.substr(start, i - start));
                parts.push_back(std::move(part));
                gapsBefore.push_back(std::move(gap));
                part.clear();
                gap.clear();
                start = i;
                count = 0;
            } else if (IsSentenceEnd(r.cp)) {
                count = 0;
            } else if (r.cp == U'、') {
                const size_t end = i + r.size;
                if (count >= kChunkBefore && Conjunctive(t.substr(0, i)) && CharsBeforeEnd(pieces, k, end) >= kChunkAfter) {
                    output::Add(part, t.substr(start, end - start));
                    parts.push_back(std::move(part));
                    gapsBefore.push_back(std::move(gap));
                    part.clear();
                    gap.clear();
                    start = end;
                    count = 0;
                }
            } else if (IsJapaneseRune(r.cp)) {
                count++;
            }
            i += r.size;
        }
        output::Add(part, t.substr(start));
        if (captionEnd != 0 && captionEnd == offset) {
            parts.push_back(std::move(part));
            gapsBefore.push_back(std::move(gap));
            part.clear();
            gap.clear();
            count = 0;
        }
    }
    parts.push_back(std::move(part));
    gapsBefore.push_back(std::move(gap));
    for (size_t i = 1; i < parts.size(); i++) {
        Chunk& c = parts[i];
        if (c.empty() || c[0].span != output::SpanText) continue;
        const std::string_view rest = TrimLeftRunes(c[0].text, U" 　\t");
        if (!rest.empty()) {
            c[0].text = std::string(rest);
        } else {
            c.erase(c.begin());
        }
    }
    if (gaps != nullptr) *gaps = std::move(gapsBefore);
    return parts;
}

}  // namespace hdTrans::pipeline
