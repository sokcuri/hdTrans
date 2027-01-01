#pragma once
// Rules that reject the senses a word cannot have next to its neighbours, stated by class.
// They run on the candidates of each text-path lookup (Worker::ApplyConstraints).
#include <cstdint>
#include <span>
#include <string_view>

namespace hdTrans::word {

// The word a rule applies to.
enum class ConstraintWord : uint8_t {
    Katakana,  // a whole katakana run of two or more characters
    Hiragana,  // a hiragana run of two or more characters outside a kana or kanji word
    HiraganaPart,  // a hiragana word of two or more characters, also right after hiragana or a kanji
    Kanji,     // a kanji word not after another kanji or the prefixes お and ご
    Source,    // the word whose source is the rule's source
    EndsInSource,  // a word whose source ends in the rule's source (していただけ, いただけ)
    EndsInDe,  // a word of two or more characters whose source ends in で (歳で, 途中で)
    OStem,     // お and a verb stem ending in hiragana, three characters or more (お待ち, おやめ),
               // not the greetings お帰り and お休み
    EndsInKu,  // a word of two or more characters whose source ends in く (したく, きたく)
    IruForm,   // a word of word.iru-form: spelled like a form of いる and more (いろ 色, いよう 異様)
    KansaiNegative,  // a word of copula.kansai-negative: the Kansai ちゃう of a negative copula (ちゃうわ)
    TeVerbWord,  // a word of word.te-verb-word: an adverb or a particle phrase spelled as the て form of a verb (改めて, に向けて)
    SuruCausative,  // a word whose source is a noun of two kanji or more, or を, and させ (失望させ, 味見をさせ)
    TeVerbStem,  // a word of word.te-verb-stem, て or って right after it in its token: an adverb or a particle phrase spelled as
                 // the stem of a verb (に比べ, とりわけ)
    LiarRetort,  // a word of word.liar-retort: the retort "liar!" (嘘つけ, ウソつけ, 嘘こけ)
    Cued,      // a word whose source a cue of the line or its document names (LookupContext::cued)
    WithKanji, // a word of two or more characters with a kanji
    Any,       // any word
};

// What must be next to the word.
enum class ConstraintContext : uint8_t {
    Honorific,          // an honorific suffix follows, and no longer word starts with the word
    FamiliarHonorific,  // the same with くん, 君, ちゃん or たん, a name rather than a role before it
    AfterKatakana,      // the word follows katakana in its token
    AfterMask,          // the word follows a mask character such as ○ or △ (past spaces)
    AfterExclamation,   // the word follows ！ or ？ (past spaces) and is not drawn out (とっ, とぉ)
    AfterPause,         // the same with 、 and … as well, before 奴, こと, 話 and like nouns
    LineOpening,        // only spaces and opening brackets before the word in its line, 、 after it
    Elsewhere,          // not LineOpening
    BeforeNumeralAgo,   // a numeral follows, and 前 within eight characters after it, before any punctuation
    AfterVerbEnding,    // right after a verb in た, だ or る (行った先, 見やる先), not after まだ
    AfterDemonstrative, // right after この, その or あの
    BeforeNaru,         // なる follows (こうなる), not the old attributive of an adjective (こうなるべく)
    BeforeAgaru,        // 上が follows (一人立ち上がり), so the shorter word ends inside a longer one
    AfterPredicate,     // right after た, だ, る, う, い, す, ん or a drawn-out え, ー in the token or the
                        // token before (だったわ, ですわ, 知らねーわ)
    NotAfterQuantity,   // no numeral among the three characters before the word (化け物め, not 三回め or 5人め)
    PassedCountBeforeListed,  // right after a count of time or age (a numeral, or a numeral and a member of
                        // noun.passed-unit) or a point of time (noun.passed-time), BeforeListed (２時過ぎ|だ, 40歳過ぎ|に;
                        // not ２時過ぎ|た, 十分過ぎ|だ, 食べ過ぎ|だ)
    NotAfterPassedCount,  // no such count right before the word (食べ過ぎ, 言い過ぎ)
    PassedTimeBeforeNoun,  // such a count, but of no age, right before the word and a kanji or katakana right after it
                        // (３時過ぎ|店に, 正午過ぎ|人が; not 四十歳過ぎ|男性)
    NotBeforeNoun,      // no kanji or katakana right after the word (そう言った。, そう言ったが)
    BeforeStem,         // a kanji or a hiragana that starts no particle, copula or auxiliary of the
                        // continuative right after the word, and no kanji or katakana word right before
                        // it (余り好き, 余り伸びない; not 余りの, 余りに, 余り、, 余り過ぎる, 余ります, 在庫余り)
    AfterTeNotAdjective, // right after て or で, and no い, か, く, け, し or だ after the word (見ていたんだ)
    AfterTe,            // right after て or で (待っていろ, 黙っていたんだ)
    AfterTeBeforeTa,    // the same with た after the word (待っていたって)
    AfterSmallTsu,      // right after っ or ッ (行ったんと: the た of a past form)
    Detached,           // nothing, a space or punctuation right before the word (名前: め)
    BeforeSuruForm,     // a form of する goes on from the word's last し (ことしないで, ことしてる)
    OpeningKotode,      // only spaces, opening brackets or an ellipsis before the word in its line, うことで、
                        // after it (ということで、 at the start of a sentence)
    BeforeAru,          // ある, あり, あっ, あれ or あろ follows and every sense of the word is a noun
                        // (歳であり: the copula である; not まである)
    BeforeRai,          // らい follows, so the word's last く starts くらい (したくらい, きたくらい)
    BeforeShii,         // しい, しく, しかっ or しき (not しきり, しきた) follows, so the word's last ら starts
                        // らしい (気付いたらしい, 気づいたらしき; not そしたら + しきりに, しきたり)
    NounSlot,           // not right after を, に, へ or で, and punctuation, the end, a particle, a copula,
                        // ある or ない follows the word rather than a verb ending (わけ。, わけで, わけあって,
                        // not わけて, わけた, わけよう)
    BeforeNasai,        // なさい or なさいませ follows (お待ちなさい)
    AfterWordBeforeTe,  // a word right before and て after (感じはしていた; not はしで食べる)
    BeforeRa,           // ら follows (気にするなら: the なら of a condition, not the prohibition な)
    AfterWordBeforeNegative,  // a word right before and ない, なかっ, なく, なけれ or ません after (予感しかしない,
                              // 味しかしません; not いや、しかしなあ, まあしかしねえ, まあしかしずいぶん)
    BeforeYasui,        // やすい, やすく, やすかっ, やすけれ, やすさ or やすそ follows (攻撃もしやすくなる: the し is する)
    BeforeKaNegative,   // か follows (not かっ, から, かけ, the か of a question going on: かも, かどう, かと, かって,
                        // かしら, かい, かな but for かない) and a negative ends its clause, every reading of the
                        // word is a noun and the word without its last kana is a word too (話しかしなかった is
                        // 話 + しか, 者達しかいない 者達 + しか; not 楽しかった, おかしかったわけじゃない)
    BeforeTarasu,       // たらさ, たらし, たらす, たらせ or たらそ follows (破壊しかもたらさない: しか + もたらす)
    BeforeShiTsuWord,   // っかり, っかと, っくり or っとり follows, so the word's last し starts しっかり, しっかと,
                        // しっくり or しっとり (時もしっかり: も + しっかり, それでもしっかり: それでも + しっかり)
    NotBeforeIi,        // a letter follows that is no い, ぃ, ー, ～, 〜, っ or ッ (もういない: もう + いない; not
                        // もういい, もういー, もういっか)
    NotBeforeIiPredicate,  // NotBeforeIi, or that letter and then a kanji or katakana, the attributive before
                           // a noun (もうよく: もう + よく, もうよい子: もう + よい子; not もう良いって, もう良い、)
    BeforeAitsu,        // いつ follows but not いつつ, so the word's last あ starts あいつ (俺たちであいつを:
                        // で + あいつ; not であいつつ)
    BeforeMarude,       // るで, るっきり, るきり or るごと follows, so the word's last ま starts まるで, まるっきり,
                        // まるきり or まるごと (俺にはまるで: には + まるで; not 罠にはまる, 沼にはまるでしょう)
    BeforeDesu,         // す follows and then ね, よ, か (not かさ, かし, かっ, かす), a mark or nothing, so the
                        // word's last で starts です (途中ですね, とかですね; not 途中ですっかり, それですかさず, nor
                        // a word in 事で)
    BeforeMieru,        // え and then た, る, て, な, ま or ず follows, so the word's last み starts 見える in kana
                        // (ようにもみえた: も + みえた)
    BeforeRassharu,     // らっしゃ follows (座っていらっしゃる: the い starts いらっしゃる)
    BeforeCopula,       // だ, で, じゃ, に, の, か or なん follows, or no letter, which no verb stem
                        // takes (いただけだ, いただけなんです, いただけ〜)
    AfterTeBeforeDake,  // right after て or で, with け after the word and then what BeforeCopula
                        // takes (いただ of いただけ〜)
    BeforeDake,         // the same without the て or で (していただ of していただけ。)
    BeforeKe,           // け right after the word (the だ of だけ)
    NotCommonSense,     // no start of name.common-after follows, which keeps the common sense of
                        // weather, sky and sea words (時雨が降る, 雷が落ちた)
    BeforeChan,         // the word ends in ち and ゃん follows, the rest of ちゃん (夕立ち before ゃん), not ゃんと
    BeforeContinuativeOnly,  // what only a verb's continuative takes follows (follower.continuative-only: たい, そう, ながら),
                        // every sense of the word is a common noun, and a godan verb among the candidates reads the
                        // word as its continuative (つまずき: つまず + き of つまずく)
    BeforeHiragana,     // a hiragana right after the word (ちゃうね; not ちゃう？)
    BeforeCopulaPredicate,  // the copula follows as the predicate (だ, です, でし, じゃ, だろ, でしょ; not だけ:
                            // 相変わらずだな), or な before a kanji or katakana (相変わらずな人)
    AfterNumeral,       // right after a numeral (7体の中: the counter 体)
    AfterNumeralBeforeKurai,  // right after a numeral, with くらい or ぐらい after it (五歩くらい: the counter 歩
                              // and くらい, not the verb 歩く)
    AfterCountBeforeKanji,  // right after a numeral and a one-kanji counter, with a kanji that is no numeral
                            // after the word
                            // (7体の中鬼: の and the noun 中鬼, not の中; 8体の中一つ stays)
    NameAfterNumeral,   // right after a numeral, with every reading of the word from the name layer and a
                        // counter (Ct) that the word starts with (1日村: the counter 日 and 村, not the name 日村)
    TeruAfterStem,      // in its token the word is right after what may be the stem of a verb (TeStemBefore: 探し|てる, しっ|てる;
                        // not 日が|てる, さんさんと|てる, nor 過疎っ|てる, whose verb the dictionary may lack)
    AfterListed,        // what the rule's leads ask for (なかったり|とかして)
    BeforeListedNotTeoku,  // BeforeListed, and the word is no とか of ておく: in what one must do (class
                           // contraction.te-oku-must: ため|とかなきゃ), or before な after a kana of the え row, the stem
                           // of a verb (鈴つけ|とかなくて)
    CounterCutsWord,    // right after a numeral, a kanji word that starts with a counter (Ct) and is none itself, whose
                        // kana-free rest after the counter starts a dictionary word that runs past its end
                        // (2500人相手: the counter 人 and 相手, not 人相 and 手)
    BeforeTopicTte,     // って follows, を is not right before the word, and the text after the って starts no
                        // ている aspect: an い or none and then a member of contraction.te-iru that no longer
                        // kana word of the dictionary spans (この曲って: the topic; not 道を曲って, 曲ってる, 曲っていた;
                        // この曲ってたしか: たしか)
    BeforeListed,       // one of the rule's follows, |-separated, starts the text after the word, and none before it that
                        // ! excludes (ここにきて|います, not ここにきて|ますます: !ますます)
                        // (ことなどできない: など + できない, not などで + きない); a follow that ends in $ is the
                        // whole text after it (部屋においで: で$)
    NotBeforeListed,    // none of the rule's follows does (かった|そうだ, かった|くつを; not かった|い, かった|くない)
    BeforeListedOrAfterObject,  // BeforeListed, or a を in the text right before the word with no が, は, と, て
                                // or 、 after it (ゴミを明日出そう; not 目を閉じると涙が出そう)
    AfterNounBeforeListed,  // BeforeListed, right after a noun as NotAfterNoun tells it, in its token or at the
                            // end of the token before (学校|でな、 particle で; そとに|でな！, はやく|でな。 stay 出な)
    NotAfterNoun,       // in its token right after something other than a noun: a て, で or っ, a word
                        // with a kanji or katakana that ends there and reads first as a verb or an
                        // adjective (見, バレ), or a word in hiragana alone (荒れ, かい); not after a
                        // noun, a word the dictionary lacks, the ん of a nominalizer or at a token start
                        // (マザコン|ちゃう, 行くん|ちゃう)
    BeforeKunOfName,    // くん follows and then a particle, the copula, a mark or nothing (あおくんは, 蒼くんなんだし; not
                        // 高くんない, 赤くんなる, 近くんとこ)
    ParticleSplit,      // right after a kanji or katakana word, the word is a hiragana noun that starts
                        // with a one-kana particle of particle.split-lead, and the kana after that particle
                        // start a dictionary word of two characters or more that goes on past the word's
                        // end (刺身|にわ|さび: に + わさび, not 庭 + さび)
    CutsFunctionWord,   // a member of segment.function-word starts inside the word, after a shorter word of the
                        // list, and reaches past its end (しめ|っちゃ: し + めっちゃ)
};

// The senses a rule rejects.
enum class ConstraintReject : uint8_t {
    // Every sense, when none has a person, animal or role code nor sounds like the kana of
    // the word, and the name layer has a person reading that does; that reading replaces
    // them as a name.
    NonPerson,
    // The senses other than a name sense (QPN, Wa or Wb), when the word has a name sense
    // and no person sense, and no verb or adjective as long starts where it does; the first
    // name sense replaces them as a name.
    NonName,
    // The same, when every other sense is a place name (QCT, QNN).
    NonNameBesidePlace,
    // The pronoun senses (N12x), when another sense remains.
    Pronoun,
    // The senses that are no verb (M), when a verb sense of the word remains.
    NonVerbs,
    // The senses that do not quote (whose Korean has no 라고, 다고, 라는 or 다는), when
    // one quotes.
    NonQuote,
    // The senses that are not adverbs (E), when one is.
    NonAdverb,
    // The adverb senses (E), when another sense remains.
    Adverb,
    // The adverb senses (class 3), when one of them is the adverbial form in 이 or 히 of an adjectival-noun
    // sense (class 8) of the word (변함없이 beside 변함%B4@) and another sense remains.
    AdverbBesideAdjectivalNoun,
    // The senses whose Korean is not the rule's target, when one is.
    OtherTargets,
    // The senses whose Korean is the rule's target, when another sense remains.
    Target,
    // Every sense of the word, when a candidate with a longer source remains.
    Word,
    // The verb senses (M) of the word and of the shorter words it starts with, when a sense
    // of the word that is no verb remains.
    Verbs,
    // The same for the senses of a verb alone, not of an adjective or an adjectival noun (感じなんだ; not 馬鹿なんだ).
    ActionVerbs,
    // Every verb sense (M) of the word, even when no other sense remains: the text falls back to the
    // shorter words or the reading of its characters.
    AllVerbs,
    // The senses that are an adjective in い (H), even when no other sense remains, unless a user entry reads the word:
    // its く goes with くん. A name replaces them: the person sense of the word (then every sense), the name layer's or
    // the sound of the kana.
    AdjectiveForName,
    // Every sense, when the word has a name: a person sense among the candidates or in the
    // name layer (for a kana word one that sounds like the kana) that is no Korean word of
    // its other senses; that name replaces them. Not when a person noun, a user entry or a
    // verb or adjective that inflects past the word reads it.
    NonCuedName,
};

struct ConstraintRule {
    std::string_view id;
    ConstraintWord word;
    std::string_view source;  // ConstraintWord::Source and EndsInSource only
    ConstraintContext context;
    ConstraintReject reject;
    std::string_view note;    // the rule in Korean
    std::string_view target;  // ConstraintReject::OtherTargets and Target only
    // The contexts that end in BeforeListed, BeforeListedOrAfterObject and BeforeListedNotTeoku only.
    std::string_view follows = {};
    // What ends the text before the word, past spaces: one of these, |-separated, and none of those with a ! (with those
    // alone, anything else). Empty for anything.
    std::string_view leads = {};
};

// Whether after starts with a member of segment.function-word, which any ending may stand before.
bool BeforeFunctionWord(std::string_view after);

// Whether a member of segment.function-word starts at from in text and reaches past its end into after, the text that
// follows: an ending or a word that ends there cuts it (曇り|も|しくは for もしくは; spec LEX-8471).
bool CutsFunctionWord(std::string_view text, std::size_t from, std::string_view after);

// In table order; each rule runs on the candidates the earlier ones left.
std::span<const ConstraintRule> ConstraintRules();

// Whether after, the text after a し, goes on as a form of する: the past that ends there or before a particle or a
// mark (した。, したの), or a member of suru.tail (しない, してる, しよう); not たくさん.
bool SuruFormAfterShi(std::string_view after);

}  // namespace hdTrans::word
