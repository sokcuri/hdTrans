#pragma once
// The normalising rewrites of a line before the sound lexicon. They need no dictionary,
// except JoinBraceRuby, which asks the caller.
#include "core/pipeline/line_context.h"
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace hdTrans::pipeline {

// Whether a dictionary word holds the run line[at, end) (じっっくり), so that it stays as written.
using WordHoldsRun = bool (*)(const void* context, std::string_view line, size_t at, size_t end);

// The dictionary lookups of CollapseTsuRuns, each optional: holds says whether a dictionary
// word holds the run line[at, end), so that it stays as written; start gives the
// start of the word that holds the っ at line[at] of the collapsed line, before which the stress
// mark goes, or npos.
struct RunLookup {
    WordHoldsRun holds = nullptr;
    size_t (*start)(const void* context, std::string_view line, size_t at) = nullptr;
    const void* context = nullptr;
    // Whether text ends with the dictionary form of a dictionary verb that starts at a word boundary
    // (SpokenForms: the verb of a rebuke in んじゃない); null to take every such form as a verb.
    bool (*verb)(const void* context, std::string_view text) = nullptr;
    // Whether text ends with the dictionary form of a verb of the dictionary, with no guess for kana
    // the dictionary lacks (RewriteCasual: the stem before a casual negative ねえ); null for none.
    bool (*dictionaryVerb)(const void* context, std::string_view text) = nullptr;
    // Whether form, whole, is the dictionary form of a verb of the dictionary (RewriteCasual: a kanji and its
    // ichidan stem before ねえ, 通じねえ, where a kana verb that ends the form, きる of 好きる, does not count);
    // null for none.
    bool (*verbForm)(const void* context, std::string_view form) = nullptr;
    // Whether stem, whole, is the stem of an adjective in い of the dictionary (DialectForms: 暑う, よか);
    // null for none.
    bool (*adjectiveStem)(const void* context, std::string_view stem) = nullptr;
    // Whether text, whole, is a key of the dictionary (RewriteCasual: きれい is no old imperative); null for none.
    bool (*word)(const void* context, std::string_view text) = nullptr;
    // The length in bytes of the longest key of the dictionary that text starts with (NormalizeForms: が of
    // か゛んばれ against か); null for none.
    size_t (*keyReach)(const void* context, std::string_view text) = nullptr;
    // Whether form, whole, is the dictionary form of an ichidan verb of the dictionary (DialectForms: 見とられん,
    // not 足とられん); null for none.
    bool (*ichidanVerb)(const void* context, std::string_view form) = nullptr;
    // Whether stem, whole, is the stem (連用形) of an ichidan verb or of くる of the dictionary, the form that
    // ます follows (DialectForms: 見よる, 来やした, 持ってきやしょう); null for none.
    bool (*vowelStem)(const void* context, std::string_view stem) = nullptr;
    // Whether stem, whole, is an adjectival noun of the dictionary and no counter or adverb, which the copula follows
    // (DialectForms: 大丈夫やった, 無理やった; not 一杯やろう, 一生懸命やった); null for none.
    bool (*naStem)(const void* context, std::string_view stem) = nullptr;
    // Whether key, whole, is a person's name of the name layer (DialectForms: the 直 of 直さん is no verb stem before
    // the negative ん; RewriteCasual: the さとし of さとしときました is no stem of さとす); null for none.
    bool (*personName)(const void* context, std::string_view key) = nullptr;
    // Whether key, whole, is a name the document proves (a name of its list, or written where a name stands: before
    // an honorific, as a speaker label) (RewriteCasual: the かえ of かえときました is the name only then); null for none.
    bool (*documentName)(const void* context, std::string_view key) = nullptr;
    // Whether a word of the dictionary in hiragana starts before line[at], where a word can start, and reaches end or
    // goes past it (DialectForms: the らいねん 来年 over the ねん of らいねんやったら); null for none.
    WordHoldsRun kanaWord = nullptr;
    // Whether key, whole, is a noun of the dictionary and no stem of a verb (DialectForms: ヤクザ, 嘘; not バックレ of
    // バックレる, 降 of 降りる); null for none.
    bool (*plainNoun)(const void* context, std::string_view key) = nullptr;
    // Whether key, whole, is a name that ruby in this line reads (DialectForms: the くん of 空《そら》くんが is no く of 空く
    // with ん for の); null for none.
    bool (*rubyName)(const void* context, std::string_view key) = nullptr;
};

// The line (without "\n" or a final "\r") after the normalising rewrites; the order is
// in normalize.cpp. A line that is written whole from the line table is not passed here.
// runs gives the lookups of CollapseTsuRuns.
std::string Normalize(std::string_view line, const LineContext& ctx, const RunLookup& runs = {});

// How the dictionary reads a ruby base with the kana after it.
struct BaseReading {
    // A verb or adjective starts with the base (背負って, 見惚れる, 些細な), not a noun
    // alone (安堵して, 杞憂って).
    bool continues = false;
    // The word analysis of base and kana starts with a verb or adjective of the base that
    // inflects in the kana (剥がそう, 潰さなきゃ).
    bool inflected = false;
    // The bytes of the kana that end the base's own word when another word follows it
    // in the kana (庇って|くれた, 掬った|まぐろ); 0 when the word takes the whole run.
    std::size_t wordEnd = 0;
};
using ReadBase = BaseReading (*)(const void* context, std::string_view base, std::string_view kana);

// line with the kana after each {rb}base{/rb}{rt}reading{/rt} moved into both tags, so
// that the base and the reading are each read as a whole word ({rb}悔{/rb}{rt}く{/rt}やんでも
// {rb}悔やんでも{/rb}{rt}くやんでも{/rt}): after a base of one character unless they start
// a particle, the copula or a name suffix ({rb}夢{/rb}{rt}ここ{/rt}で, {rb}蒼{/rb}{rt}あおい{/rt}くん)
// and the base is not inflected in them (剥がそう), after a longer base when the base
// continues. Only the kana up to the end of the base's word move when another
// word follows in them ({rb}庇って{/rb}{rt}かばって{/rt}くれた). Run after Normalize,
// with the dictionary.
std::string JoinBraceRuby(std::string_view line, ReadBase read, const void* context);

// line with each ruby tag <R reading>base</R> written {rb}base{/rb}{rt}reading{/rt}, so that it
// is read like brace ruby; "" when line holds none or already holds brace ruby.
std::string RTagsAsBraceRuby(std::string_view line);

// The translation of a line that RTagsAsBraceRuby rewrote, with each {rb}base{/rb}{rt}reading{/rt}
// written back as <R reading>base</R>.
std::string BraceRubyAsRTags(std::string_view line);

// Whether the variant at line[at, at + variant.size()) is part of another dictionary word and so
// stays as written (身の程, ときめく).
using WordKeepsVariant = bool (*)(const void* context, std::string_view line, size_t at, std::string_view variant,
                                  std::string_view spelling);

// line with each spelling of a grammatical word in classes.tsv spelling.variant (VARIANT=SPELLING)
// written in the spelling it names, so that both are read alike (痛い程に 痛いほどに, 見たとき
// 見た時): a kanji variant after hiragana, or after a kanji or katakana when
// spelling.variant-after-word lists it; a kana variant written in kanji only after a kana of
// spelling.variant-kana-after; another kana variant anywhere. A variant in a context of spelling.variant-kept (神の位) stays, and so does one where
// keeps says a dictionary word cuts across it or holds it, or it is in a Chinese run
// (internal::ChineseRuns). Run after Normalize, with the dictionary.
std::string RespellVariants(std::string_view line, WordKeepsVariant keeps, const void* context);

// line with each ending of classes.tsv spelling.katakana-ending written in katakana right after a
// hiragana, kanji, Latin letter or digit and before anything but a kana, kanji, letter or digit
// written in hiragana, its ー kept (私デース 私でーす, 楽しいネー 楽しいねー, 受信シマシタ 受信しました);
// spelling.katakana-copula as well, except after spelling.katakana-copula-kept-after or a kanji and
// spelling.katakana-copula-kept-after-kanji (言ったデース, 来たデース stay; あなたデス does not), spelling.katakana-ending-after-kana only after hiragana (行きマース 行きまーす, not 一マス) and
// spelling.katakana-particle only after hiragana or kanji (not Decemberネー).
std::string RespellKatakanaEndings(std::string_view line);

// line with each kanji of classes.tsv spelling.cry-kanji (KANJI=KANA) written in its kana where it
// starts an utterance, after anything but a letter or digit, and a run of kana.drawn-out or
// mark.clip follows it before anything but a letter or digit (嫌ぁぁぁ いやぁぁぁ, 嫌っ！ いやっ！;
// not 嫌っている, すごく嫌ー); a run of one drawn kana only before mark.exclaim or mark.comma
// (嫌ぁ！, not 嫌ぁ……).
std::string RespellKanjiCries(std::string_view line);

// line with each old form of a kanji in classes.tsv spelling.old-form (OLD=NEW) written in its
// new form, so that both read alike (格好惡い 格好悪い), unless holds says a dictionary word holds
// the old form (赤澤, 澤 on its own) or it is in a Chinese run (internal::ChineseRuns). Run after
// Normalize, with the dictionary.
std::string RespellOldForms(std::string_view line, WordHoldsRun holds, const void* context);

// line with each iteration mark written as the letter it repeats: ゝ and ヽ the kana before
// them, ゞ and ヾ that kana voiced (こゝろ こころ, いすゞ いすず); 々 the kanji before it
// (易々 易易) unless holds says a dictionary word holds the kanji and 々 (時々, 佐々木) or noun
// says the kanji is a noun of its own, which 々 makes plural (星々 별들). A mark with no letter
// of its kind before it stays (「々」, ゝ), and so does a kana mark after a particle that ends
// a phrase (これはゝです). Run after Normalize, with the dictionary.
std::string RespellIterationMarks(std::string_view line, WordHoldsRun holds, WordHoldsRun noun, const void* context);

namespace internal {

// Composes only adjacent voiced/semivoiced kana letter pairs, without other form rewrites.
std::string ComposeKanaPairs(std::string_view text);

// Adjacent kana letter pairs with U+3099/U+309A composed, excluding iteration marks.
// Half-width katakana and punctuation other than ｢｣ in full width, a following voiced
// or semi-voiced mark composed (ｶﾞ ガ, ﾊﾟ パ, ｳﾞ ヴ; another mark becomes ゛ or ゜); a voiced
// mark after a vowel, ん, っ, ー or a small kana dropped (あ゛っ あっ, ｱﾞ ア), on ウ before a
// small vowel or a katakana letter composed (ウ゛ァ ヴァ); the CP932 mapping differences (〜 ～,
// − －, ‖ ∥, ¢ £ ¬ in full width) and kanji forms outside JIS X 0208 (頰 頬, 𠮟 叱) mapped;
// ‼ ⁉ ⁈ as two marks (！！ ！？ ？！) without a variation selector after them; U+0000..U+0003 as
// spaces; a katakana コ alone after a number as the counter 個 (784コ 784個, not 3コース). Invalid UTF-8
// bytes are kept.
std::string NormalizeForms(std::string_view text, const RunLookup& runs = {});

// A run of two or more っ or ッ after a letter and before a letter other than a small kana, ー
// or ～ as its first character (褒められちゃっっっった 褒められちゃった, とっっても とっても),
// unless runs.holds says a dictionary word holds the run, and output::kStressMark before the
// word runs.start finds for it (すっっっごい \uE00Dすっごい). A run that ends a word (あっっ！) stays.
std::string CollapseTsuRuns(std::string_view text, const RunLookup& runs = {});

// ごめん, ゴメン, おやすみ, おかえり, お帰り joined to a なさい cut off by 、，…‥・.
std::string JoinNasai(std::string_view text);

// A verb stem joined to ます, ました, ません, ましょう cut off by 、，…‥ (ござい、ます); ます,
// ました, ません, ましょう, です, でしょう cut inside by 、，…‥・―─ (いただきま…す, 好き……で……す)
// or spelled まっす, まス, でっす joined; both when no kana or ー ～ follows, or after a cut
// by …‥・―─ only, when か ね よ わ かね よね わね わよ and no kana follow. Not for the word
// いま or 今ま, nor before 、 or ， and a restart (ここで…す、すみません). Marks of …‥・―─ only
// are written after the ending as a drawl span (kDrawlMark), others are dropped.
std::string JoinMasu(std::string_view text);

// A word joined to です, でした, でしょう cut off by …‥・―─ when no kana or ー ～ follows,
// or the particles of JoinMasu and no kana (好き…です 好きです, 静か…ですね). The marks are
// written after the ending as a drawl span (kLeadDrawlMark, for でした kPastLeadDrawlMark).
// Only after a word that can be a predicate: not after a particle, a filler or a
// conjunction (それは, えっと, つまり, だから) or a request form (ください, なさい).
std::string JoinPausedCopula(std::string_view text);

// A を repeated after a word written once (素振りをを見せる 素振りを見せる); a run of を
// that does not follow a word stays.
std::string CollapseDoubledWo(std::string_view text);

// The endings and copulas of regional and old speech as standard Japanese (spec GRM-3950): the
// copula や and じゃ (アホや アホだ, 雨やけど 雨だけど, 家じゃのう 家だなあ), the から of western
// speech (行くけん 行くから, 無理じゃけえ), ずら and だべ (だろう), the onbin う of verbs and
// adjectives (言うた 言った, 暑うて 暑くて), the adjective in か (よか声 よい声), ちょる (てる), rough
// orders (降りい 降りろ, しっかりせえ しっかりしろ, 引かんかい 引け), the Kansai ねん (んだ) and でがんす,
// ざます (です). With runs.verbForm and runs.adjectiveStem the stems are words of the dictionary.
std::string DialectForms(std::string_view text, const RunLookup& runs);

// The spoken and old-fashioned spellings the dictionary does not read in their plain
// form: an adjective or verb stem in katakana (ウザい うざい), じゃね？ and 良くね？,
// ねえ after は or も, the contracted ている and いる, じゃない of an appeal (じゃん) or a
// prohibition (なよ), a clipped adjective (怖っ！ 怖い！), the negative ん (知らん 知らない),
// できぬ; the ね or ん after a sentence-final かしら is dropped (どうしてかしらね).
std::string SpokenForms(std::string_view text, bool exclamationNa = false, bool dialectForms = false, const RunLookup& runs = {});

// The length of particle at the start of s where it ends the sentence: before the end, a mark that ends it, a
// closing bracket, a space or a drawn ー or ～, and with beforeComma before a comma; 0 otherwise.
size_t SentenceFinalParticle(std::string_view s, std::string_view particle, bool beforeComma = false);

// What the text rest after the ん or へん of a negative starts with that reads with the negative (spec GRM-3365):
// its length in bytes and the negative written with it. A sentence-final で is the よ of Kansai speech and a
// sentence-final がな its emphatic よ (知らんで, 負けへんで, 知らんがな ないよ), でも is なくても or before な
// ないでも (知らんでも, 分からんでもない), でええ and でいい are なくていい (知らんでええ, 負けへんでいい); {0, ""} else.
struct NegativeTail {
    size_t length = 0;
    std::string_view negative;
};
NegativeTail KansaiNegativeTail(std::string_view rest);

// Whether the e-row kana at pos of s ends the potential of a godan verb of the dictionary (勝て of 勝てん, すめ of すめるんじゃない):
// the kana in the u row after up to two characters before it spells a verb (勝つ, 住む), and with る it ends no verb of the
// dictionary itself (止める, 泣かせる). A せ after the あ row is the causative (待たせる). False without runs.verbForm.
bool PotentialStem(std::string_view s, size_t pos, const RunLookup& runs);

// あれ (also drawn out, あれ～？) and え at the start of a sentence before 、，！？…‥ or a
// dash with a small っ (あれ、 あれっ、, え―― えっ――, えぇ？ えっ？), but not あれ when a
// particle follows its …‥ or dash run
// (あれ――は何だ), え after an ellipsis or a dash before a question mark as えっ
// (へ……え？ へ……えっ？), じゃあ before a word with a comma that reads as a pause and is not
// written (output::kSilentComma: じゃあどっち じゃあ、どっち 그럼 어느 쪽).
std::string RewriteInterjections(std::string_view text);

// A small katakana vowel that draws out the hiragana before it, not before more katakana, in hiragana (なんでもねェよ
// なんでもねぇよ, 夢のようじゃねェか; not スゲェ) (spec SND-44). Not after the な that may
// forbid a verb (泣くなァ); with runs.holds, dropped inside a word that has the long vowel already (じいィさん じいさん).
std::string SmallVowelsInHiragana(std::string text, const RunLookup& runs = {});

// Words said with an emphatic っ or ん inside written plain (さっすが さすが, しっかたない
// しかたない, すんごい すごい, あったりまえ あたりまえ, くっさい くさい, バッカ バカ, ばっかじゃ
// バカじゃ where a clause starts, 大っ嫌い 大嫌い).
std::string RewriteEmphaticSpellings(std::string_view text);

// Casual contractions written in full (見てねぇな 見てないな, わかんねぇ わからない,
// やらねー やらない, 渡しちまった 渡しちゃった, 行っちった 行っちゃった, やってもうた やってしまった,
// なめんなよ なめるなよ, 貰っとく 貰っておく,
// 置いてく 置いていく, 行くんすか 行くんですか, わかるっス わかるっす, そだね そうだね). With runs.holds,
// a contracted ておく that a dictionary word holds stays as written (言っとくけど). With contracted
// (the dialect and contracted forms of the line), てんす is てるんです and ないんす after a noun
// ないんです, and まへんな keeps its な.
// Slurred and colloquial spellings read as the standard ones before the spoken forms and casual
// contractions (どぉーせ どうせ, ましぇん ません, ちったぁ ちっとは, 行かなきゃだし 行かなきゃいけないし,
// かかってこねー かかってこない, 喋んじゃねえ 喋るんじゃねえ).
std::string RewriteSlurred(std::string_view text, const RunLookup& runs = {});
// With every, each pattern is tried, also where the text it needs does not occur: the same result (for the tests).
std::string RewriteCasual(std::string_view text, const RunLookup& runs = {}, bool contracted = true, bool every = false);

// Four words of the military time in digits (マルフタマルマル 0200, ヒトヨン、マルマル
// 1400, ヒトハチ～マルマル 1800, マルサン…マルマル 0300) when no kana follows, or when
// hiragana follows a time of day (マルロクマルマルです).
std::string RewriteMilitaryTime(std::string_view text);

// The elder-sibling words of line in a woman's Korean (お兄様 오빠, お姉ちゃん 언니) when
// female is set and the line shows no man's speech, or when the line itself shows a
// woman's speech. A word that holds a kanji before the kin term and the term's first character
// (holds, when given: 義姉様, 従兄様) is left as written.
std::string WriteKinTerms(std::string_view line, bool female, WordHoldsRun holds = nullptr, const void* context = nullptr);

// A document whose utterances (「」 and 『』 text) show a woman's speech and whose lines
// with a kin term never show a man's speech in an utterance holding the kin term.
struct SpeechCues {
    bool female = false;
    bool maleKin = false;
    bool quoted = false;  // the line holds an utterance in 「」
};
SpeechCues ReadSpeechCues(std::string_view line);
bool FemaleSpeech(std::span<const std::string> lines);

// line without ruby markup, keeping the base text: |漢字《かな》, 漢字《かな》 with a kana reading,
// HTML <ruby> and BracketRubyAt.
std::string StripRuby(std::string_view line);

// The bracket ruby of script markup at pos of s: [reading,N] and the N+1 characters after it, its base
// ([みずみず,1]瑞々しい: 瑞々, [リンク,1]接続); and an emphasis mark [・] or [・・,N] the same way. The reading is
// kana or ・, as a 《》 reading is ([0,1] is an index, [田中,1] no ruby); one without a count is a speaker label
// ([あゆむ]うん), except one of ・ only, which marks one character. The base holds no bracket and no space. Sets the byte ranges of the reading and the base; the match ends with
// the base.
struct BracketRuby {
    size_t readBegin = 0, readEnd = 0, baseBegin = 0, baseEnd = 0;
};
bool BracketRubyAt(std::string_view s, size_t pos, BracketRuby& m);

}  // namespace internal

}  // namespace hdTrans::pipeline
