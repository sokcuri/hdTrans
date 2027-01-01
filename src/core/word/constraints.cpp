// The constraint rules and the pass that applies them to the candidates of a lookup.
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/dict/char_readings.h"
#include "core/dict/classes.h"
#include "core/dict/pair_filter.h"
#include "core/text/hangul.h"
#include "core/text/kana.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"
#include "core/word/constraint_rules.h"
#include "core/word/conjugation.h"
#include "core/word/worker.h"

namespace hdTrans::word {

namespace {

// The forms of する, without the words in hiragana that start alike (したしい, したり顔).
constexpr std::string_view kSuruForms =
    "!するする|!したしい|!したしく|!したしか|!したしみ|!したしげ|!したたか|!したり顔|"
    "した|して|します|しまし|しませ|しない|しなく|しなか|しなけ|しなき|しなさ|しながら|しそう|しちゃ|しちま|しすぎ|しよう|"
    "しつつ|する|すれ|すん";

constexpr ConstraintRule kRules[] = {
    {"honorific-katakana", ConstraintWord::Katakana, "", ConstraintContext::Honorific, ConstraintReject::NonPerson,
     "가타카나 단어 + 경칭(さん·くん·様 등): 사람·동물·직함 뜻이 없으면 일반 뜻을 버리고 인명 읽기 (ハル君 헐군 → 하루군)", {}},
    {"honorific-hiragana", ConstraintWord::Hiragana, "", ConstraintContext::FamiliarHonorific, ConstraintReject::NonPerson,
     "히라가나 형용사 어간과 くん, 君, ちゃん: 같은 음가의 기존 인명을 읽되 동사 활용은 보존", {}},
    {"kun-hiragana-name", ConstraintWord::HiraganaPart, "", ConstraintContext::BeforeKunOfName, ConstraintReject::AdjectiveForName,
     "조사, 계사, 문장 부호가 이어지는 くん 앞의 히라가나 형용사 어간은 인명 (悔いているあおくんは 푸르게 는 → 아오 군은, LEX-8374)", {}},
    {"honorific-kanji-name", ConstraintWord::Kanji, "", ConstraintContext::Honorific,
     ConstraintReject::NonName,
     "한자 단어 + 경칭: 사전에 인명 뜻이 있고 사람 명사 뜻이 없으면 인명 뜻만 (翼くん 날개 군 → 츠바사군, 東雲さん 새벽 씨 → 시노노메 씨)", {}},
    {"honorific-kanji-name-place", ConstraintWord::Kanji, "", ConstraintContext::Honorific,
     ConstraintReject::NonNameBesidePlace,
     "한자 단어 + 경칭: 인명 뜻 말고는 지명 뜻뿐이면 인명 뜻만 (太郎殿 타로전 → 타로님)", {}},
    {"kun-no-adjective", ConstraintWord::Kanji, "", ConstraintContext::BeforeKunOfName, ConstraintReject::AdjectiveForName,
     "조사, 계사, 문장 부호가 이어지는 くん 앞의 한자는 く로 끝나는 형용사가 아님 (蒼くんなんだし 푸르게 니까 → 아오이 군이니까, LEX-8374)", {}},
    {"cued-name", ConstraintWord::Cued, "", ConstraintContext::NotCommonSense, ConstraintReject::NonCuedName,
     "줄이나 문서의 단서(함종 뒤, 자매 호칭과 개조와 급 앞, 화자 표시, 자기소개)가 이름이라 한 단어는 인명 뜻만, 날씨나 하늘이나 바다 뜻을 살리는 서술어 앞은 제외 (駆逐艦村雨 구축함 소나기 → 무라사메, 時雨が降る는 그대로)", {}},
    {"chan-after-word", ConstraintWord::WithKanji, "", ConstraintContext::BeforeChan, ConstraintReject::Word,
     "ゃん 바로 앞에서 ち로 끝나는 한자 단어는 쓰지 않음: 그 ち는 ちゃん의 첫 글자 (夕立ちゃん 소나기 → 夕立 + ちゃん)", {}},
    {"chau-after-verb", ConstraintWord::KansaiNegative, "", ConstraintContext::NotAfterNoun, ConstraintReject::Word,
     "명사 뒤가 아닌 ちゃう, ちゃいます(관서 말 아니다)는 쓰지 않음: 동사 뒤의 ちゃう, ちゃい는 てしまう (やっちゃうね 해 버리네; マザコンちゃうわ 마더 콤플렉스 아니거든은 그대로)", {}},
    {"chau-before-kana", ConstraintWord::Source, "ちゃう", ConstraintContext::BeforeHiragana, ConstraintReject::Word,
     "히라가나가 바로 뒤따르는 ちゃう는 아니다가 아님: 그 ちゃう는 동사 활용의 일부 (肌荒れちゃうね 피부가 거칠어져 버리네)", {}},
    {"kimi-after-katakana", ConstraintWord::Source, "君", ConstraintContext::AfterKatakana, ConstraintReject::Pronoun,
     "가타카나 바로 뒤의 君은 대명사(너·네)가 아니라 접미사 군 (バカ君が 바보네가 → 바보군이)", {}},
    {"kimito-after-mask", ConstraintWord::Source, "君と", ConstraintContext::AfterMask, ConstraintReject::OtherTargets,
     "가린 이름(○○, △△) 바로 뒤의 君と는 너와가 아니라 군과 (△△君と 너와 → △△군과)", "군과"},
    {"kimi-after-mask", ConstraintWord::Source, "君", ConstraintContext::AfterMask, ConstraintReject::Pronoun,
     "가린 이름(○○, △△) 바로 뒤의 君은 대명사가 아니라 접미사 군 (××君が 너가 → ××군이)", {}},
    {"quote-after-exclamation", ConstraintWord::Source, "と", ConstraintContext::AfterExclamation,
     ConstraintReject::NonQuote, "！·？ 바로 뒤나 ！っ 뒤의 と는 인용 조사 라고 (ドン！と 돈! 와 → 쾅! 라고)", {}},
    {"quote-comma-after-exclamation", ConstraintWord::Source, "と、", ConstraintContext::AfterExclamation,
     ConstraintReject::NonQuote, "！·？ 바로 뒤나 ！っ 뒤의 と、도 인용 (ドン！っと、 쾅! 와 → 쾅! 라고,)", {}},
    {"quote-tte-after-pause", ConstraintWord::Source, "って", ConstraintContext::AfterPause,
     ConstraintReject::NonQuote, "！·？·、·… 뒤에서 명사(奴·こと·話 등)를 꾸미는 って는 인용 (休暇、って奴 휴가, 는 녀석 → 휴가, 라는 녀석)", {}},
    {"iwaku-line-opening", ConstraintWord::Source, "曰く", ConstraintContext::LineOpening, ConstraintReject::NonAdverb,
     "줄 첫머리의 曰く、는 전하는 말을 여는 부사 (曰く、彼は 왈, 그는 → 듣자 하니, 그는)", {}},
    {"iwaku-elsewhere", ConstraintWord::Source, "曰く", ConstraintContext::Elsewhere, ConstraintReject::Adverb,
     "줄 첫머리가 아닌 曰く는 부사 뜻을 버림 (先生曰く 선생님 왈)", {}},
    {"tsui-numeral-ago", ConstraintWord::Source, "つい", ConstraintContext::BeforeNumeralAgo,
     ConstraintReject::OtherTargets, "수와 前 앞의 つい는 불과 (つい3時間前 무심코 3시간 전 → 불과 3시간 전). つい笑った는 그대로", "불과"},
    {"saki-after-verb", ConstraintWord::Source, "先", ConstraintContext::AfterVerbEnding, ConstraintReject::OtherTargets,
     "동사 た·だ·る 바로 뒤의 先은 곳 (嫁いだ先 시집간 앞 → 시집간 곳). まだ先, この先는 그대로", "곳"},
    {"sakini-after-verb", ConstraintWord::Source, "先に", ConstraintContext::AfterVerbEnding,
     ConstraintReject::OtherTargets, "동사 た·だ·る 바로 뒤의 先に는 곳에 (戻した先に 되돌린 먼저 → 되돌린 곳에)", "곳에"},
    {"kou-naru", ConstraintWord::Source, "こう", ConstraintContext::BeforeNaru, ConstraintReject::OtherTargets,
     "なる 앞의 こう는 부사 이렇게 (こうなるんだ 이러한 이다 → 이렇게 되는 거야). こうなのだ는 그대로", "이렇게"},
    {"sakini-after-demonstrative", ConstraintWord::Source, "先に", ConstraintContext::AfterDemonstrative,
     ConstraintReject::OtherTargets, "この·その·あの 뒤의 先に는 앞에 (この先に 이 먼저 → 이 앞에). 先に行く는 그대로 먼저", "앞에"},
    {"tachisagari-before-agaru", ConstraintWord::Source, "一人立ち", ConstraintContext::BeforeAgaru,
     ConstraintReject::Word, "上が 앞의 一人立ち은 독립이 아니라 一人 + 立ち上がり (一人立ち上がり 독립 올라 → 혼자 일어서). 一人立ちする는 그대로 독립", {}},
    {"ku-before-rai", ConstraintWord::EndsInKu, "", ConstraintContext::BeforeRai, ConstraintReject::Word,
     "らい 앞에서 く로 끝나는 단어는 くらい를 끊음: 짧은 단어와 くらい로 (したくらい 준비등 → 한 정도, きたくらい 귀가등 → 온 정도)", {}},
    {"me-ordinal-without-number", ConstraintWord::Source, "め", ConstraintContext::NotAfterQuantity,
     ConstraintReject::Target, "수 없이 홀로 선 め는 서수 째가 아님 (化け物め 괴물째 → 괴물, ごめ 째). 三回め, 5人め는 그대로 째", "째"},
    {"tai-stem-before-me", ConstraintWord::Source, "た", ConstraintContext::BeforeListed, ConstraintReject::Target,
     "め 앞의 た는 たい의 어간 싶다가 아님: たい에는 高め 같은 め 꼴이 없음 (ためらって 싶은라는 → 망설여, ためらわれた)", "$F9@", "め"},
    {"tetai-stem-before-me", ConstraintWord::Source, "た", ConstraintContext::BeforeListed, ConstraintReject::Target,
     "め 앞의 た는 ていたい의 준말 있고 싶다도 아님 (ためらって 있고 싶은라는 → 망설여)", "있고 $F9@", "め"},
    {"me-yatsu-detached", ConstraintWord::Source, "め", ConstraintContext::Detached, ConstraintReject::Target,
     "띄어 쓰였거나 문장 부호 뒤에 홀로 선 め는 녀석이 아님 (名前: め 녀석 → 메)", "녀석"},
    {"wa-won-without-number", ConstraintWord::Source, "わ", ConstraintContext::NotAfterQuantity,
     ConstraintReject::Target, "수 없이 홀로 선 わ는 원이 아님 (だったわ 이었던 원, おわっ 원)", "원"},
    {"wa-after-predicate", ConstraintWord::Source, "わ", ConstraintContext::AfterPredicate, ConstraintReject::Target,
     "술어 바로 뒤 말끝의 わ는 감탄사 와가 아님 (だったわね 이었던 와군요 → 이었군요, 知らねーわ). うわ, おわ는 그대로 와", "와"},
    {"n-after-verb", ConstraintWord::Source, "ん", ConstraintContext::AfterVerbEnding, ConstraintReject::Target,
     "동사 た·だ·る 바로 뒤의 ん은 감탄사 응이 아님 (終わったん？ 끝난 응? → 끝난?)", "응"},
    {"ita-after-te", ConstraintWord::Source, "いた", ConstraintContext::AfterTeNotAdjective, ConstraintReject::Word,
     "て, で 바로 뒤의 いた는 형용사 어미가 붙지 않으면 痛い, 傷む가 아니라 いる의 과거 (捨てられていたんです 버려져 손상되어 → 버려져 있었습니다, わかっちゃいたさ)", {}},
    {"itanda-after-te", ConstraintWord::Source, "いたんだ", ConstraintContext::AfterTeForm, ConstraintReject::Word,
     "て, で 바로 뒤의 いたんだ는 한 말 있었다가 아니라 いる의 과거와 んだ라서 ていた와 같이 읽음 (食べていたんだ 먹어 있었다 → 먹고 있던 거야, 感じてはいたんだけど)", {}},
    {"iru-form-after-te", ConstraintWord::IruForm, "", ConstraintContext::AfterTeForm, ConstraintReject::Word,
     "て, で 바로 뒤에서 いる의 활용형과 같은 글자로 시작하는 낱말은 그 낱말이 아니라 いる의 활용 (固まっていろよ 굳어져 색이야 → 굳어져 있어라, 何していようかな 뭐해 이상한가 → 뭐하고 있을까, 聞いてはいたみたい)", {}},
    {"itatte-after-te", ConstraintWord::Source, "いたって", ConstraintContext::AfterTe, ConstraintReject::Word,
     "て, で 바로 뒤의 いたって는 至って가 아니라 いる의 활용 (待っていたって無駄だ). は 뒤는 至って다 (彼にとってはいたって普通だ 그에게는 매우 보통이다)", {}},
    {"iru-past-after-te", ConstraintWord::Source, "い", ConstraintContext::AfterTeBeforeTa, ConstraintReject::NonVerbs,
     "て, で 바로 뒤에서 た가 이어지는 い는 いい의 어간이 아니라 いる (待っていたって 기다려도 좋아도 → 기다리고 있어도)", {}},
    {"chau-verb-before-iru", ConstraintWord::EndsInSource, "ちゃ", ConstraintContext::BeforeIru, ConstraintReject::AllVerbs,
     "いない, いるが, いられない 앞의 行っちゃ, 来ちゃ는 行っちゃう가 아니라 行っては (遠くには行っちゃいない 멀리는 가버려 않는다 → 멀리는 가지는 않는다). 行っちゃいな, 行っちゃいます는 그대로", {}},
    {"jau-verb-before-iru", ConstraintWord::EndsInSource, "じゃ", ConstraintContext::BeforeIru, ConstraintReject::AllVerbs,
     "ちゃ와 같다 (しんじゃいない)", {}},
    {"hashi-before-te", ConstraintWord::Source, "はし", ConstraintContext::AfterWordBeforeTe, ConstraintReject::Word,
     "앞에 말이 있고 て가 바로 이어지는 はし는 箸나 橋가 아니라 は와 する의 て형 (感じはしていた 느낌 젓가락이라고 있었다 → 느낌은 하고 있었다)", {}},
    {"tara-before-shii", ConstraintWord::EndsInSource, "たら", ConstraintContext::BeforeShii, ConstraintReject::Word,
     "しい, しく, しかっ 앞에서 たら로 끝나는 말은 쓰지 않음: 그 ら는 らしい의 첫 글자 (気付いたらしい 정신을 차려 보니 해 있고 → 눈치챈 것 같다, 気がついたらしく)", {}},
    {"runa-before-ra", ConstraintWord::EndsInSource, "るな", ConstraintContext::BeforeRa, ConstraintReject::Word,
     "ら 앞에서 るな로 끝나는 말은 금지가 아니라 동사와 조건 なら (気にするなら 신경 쓰지 마들 → 신경 쓴다면)", {}},
    {"shika-before-negative", ConstraintWord::Source, "しかし", ConstraintContext::AfterWordBeforeNegative, ConstraintReject::Word,
     "앞에 말이 있고 부정 어미가 바로 이어지는 しかし는 접속사 하지만이 아니라 しか와 する의 부정 (予感しかしない 예감 하지만 없다 → 예감밖에 안 든다)", {}},
    {"moshi-before-yasui", ConstraintWord::Source, "もし", ConstraintContext::BeforeYasui, ConstraintReject::Word,
     "やすい, やすく 앞의 もし는 만약이 아니라 も와 する의 연용형 (攻撃もしやすくなる 공격 만약 싸진다 → 공격도 하기 쉬워진다)", {}},
    {"moshiya-before-yasui", ConstraintWord::Source, "もしや", ConstraintContext::BeforeYasui, ConstraintReject::Word,
     "すい, すく가 이어져 やすい가 되는 もしや도 같다 (勉強もしやすい 공부 어쩌면 들이마셔 → 공부도 하기 쉽다)", {}},
    {"shi-before-shika", ConstraintWord::EndsInSource, "し", ConstraintContext::BeforeKaNegative, ConstraintReject::Word,
     "부정으로 끝나는 절에서 か 앞의 し로 끝나는 낱말은 し를 しか에 남김 (そんな話しかしなかった 그런 이야기인가 하지 않았다 → 그런 이야기밖에 하지 않았다)", {}},
    {"shikamo-before-tarasu", ConstraintWord::Source, "しかも", ConstraintContext::BeforeTarasu, ConstraintReject::Word,
     "たらさ, たらし, たらす 앞의 しかも는 접속사 게다가가 아니라 しか와 もたらす (破壊しかもたらさなかった 파괴 게다가 늘어뜨리지 → 파괴밖에 가져오지)", {}},
    {"shi-before-shitsu-word", ConstraintWord::EndsInSource, "し", ConstraintContext::BeforeShiTsuWord, ConstraintReject::Word,
     "っかり, っくり 앞에서 し로 끝나는 낱말(もし, 부사와 する)은 쓰지 않고 し를 しっかり, しっくり에 남김 (時もしっかり 때 만약 빌리고 → 때도 확실히, それでもしっかり 그래도 해 빌리고 → 그래도 확실히)", {}},
    {"moui-not-before-ii", ConstraintWord::Source, "もうい", ConstraintContext::NotBeforeIi, ConstraintReject::Word,
     "い가 이어지지 않는 もうい는 もういい가 아니라 もう와 뒤 낱말의 첫 글자 (もういない 이제 된 있고 → 이제 없다). もういい는 그대로", {}},
    {"mouyoi-not-before-ii", ConstraintWord::Source, "もう良", ConstraintContext::NotBeforeIiPredicate, ConstraintReject::Word,
     "い가 이어지지 않는 もう良는 もう良い가 아니라 もう와 良く, 良かっ (もう良くなった 이제 되어졌다 → 이제 좋아졌다), 명사 앞 관형형도 もう와 良い (もう良い人 → 이제 좋은 사람). もう良いって는 그대로", {}},
    {"mouyoi-kana-not-before-ii", ConstraintWord::Source, "もうよ", ConstraintContext::NotBeforeIiPredicate, ConstraintReject::Word,
     "い가 이어지지 않는 もうよ는 もうよい가 아니라 もう와 よく, よせ (もうよく分からない 이제 되고 모른다 → 이제 잘 모른다), 명사 앞 관형형도 もう와 よい (もうよい子は → 이제 좋은 아이는). もうよいって는 그대로", {}},
    {"dea-before-aitsu", ConstraintWord::Source, "であ", ConstraintContext::BeforeAitsu, ConstraintReject::Word,
     "いつ 앞의 であ는 出会う나 である가 아니라 で와 あいつ (俺たちであいつを 우리에서 만나며 개를 → 우리로 저 녀석을)", {}},
    {"de-before-final-na", ConstraintWord::Source, "で", ConstraintContext::AfterNounBeforeListed, ConstraintReject::Target,
     "명사 뒤, 끝에 남은 な, なぁ, なあ, なー 앞의 で는 出る의 어간이 아니라 조사나 だ의 で와 종조사 な (学校でな、 학교 나오는 거야 → 학교에서, 管轄外でな。 관할 밖이라서). に, を 따위나 부사 뒤는 出な (そとにでな！ 밖에 나와)", "나&AH@",
     "な$|なぁ$|なあ$|なー$|な、|な，|な。|な！|な？|な!|な?|な…|な‥|な」|な』|な）|なぁ、|なぁ。|なぁ！|なぁ？|なぁ…|なぁ」|なあ、|なあ！|なあ？|なー、|なー！|なー？|なー…"},
    {"de-before-nanda", ConstraintWord::Source, "で", ConstraintContext::AfterNounBeforeListed, ConstraintReject::Verbs,
     "명사 뒤, なんだ 앞의 で는 出る의 옛 부정이 아니라 조사다 (学校でなんだ。 학교 나오지 않았다 → 학교에서 뭐야). 水が, 誰も 뒤는 그대로", {},
     "なんだ"},
    {"to-before-kana", ConstraintWord::Source, "と", ConstraintContext::AfterNounBeforeListed, ConstraintReject::Verbs,
     "명사 뒤, かな 앞의 と는 解く의 활용이 아니라 とか의 と다 (店の仕入れとかな。 가게 매입 푸는 거야 → 가게 매입이라든지, LEX-8470). とかなきゃ, とかない는 ておく일 수 있어 그대로", {},
     "かな$|かなぁ|かなあ|かなー|かな、|かな，|かな。|かな！|かな？|かな!|かな?|かな…|かな‥|かな」|かな』|かな）|かなら|かなん|かなの"},
    {"gaiya-before-copula", ConstraintWord::Source, "がいや", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "だ, で, な, じゃ 앞의 がいや는 외야가 아니라 が와 嫌 (鶏ももがいやだ 닭다리살 외야다 → 닭다리살이 싫다). がいやに飛んだ는 그대로", {},
     "だ|で|な|じゃ"},
    {"gan-before-gan", ConstraintWord::Source, "がん", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "がん 앞의 がん은 癌이 아니라 소리나 기세를 나타내는 がんがん의 앞 반이다 (がんがんがんばる 하지만 이 열심히 → 땅땅 열심히). がんセンターでがんを治す는 그대로", {},
     "がん"},
    {"nihama-before-marude", ConstraintWord::Source, "にはま", ConstraintContext::BeforeMarude, ConstraintReject::Word,
     "るで, るっきり 앞의 にはま는 はまる가 아니라 には와 まるで, まるっきり (その顔にはまるで 그 얼굴에 빠지는 것으로 → 그 얼굴에는 전혀). はまるでしょう는 그대로", {}},
    {"de-before-desu", ConstraintWord::EndsInDe, "", ConstraintContext::BeforeDesu, ConstraintReject::Word,
     "す와 ね, よ, か가 이어지면 で로 끝나는 단어는 쓰지 않고 で를 です에 남김 (途中ですね 도중에 무릎 → 도중이군요)", {}},
    {"momi-before-mieru", ConstraintWord::Source, "もみ", ConstraintContext::BeforeMieru, ConstraintReject::Word,
     "えた, える 앞의 もみ는 전나무가 아니라 も와 みえる (ようにもみえた 것처럼 전나무 천민 → 것처럼도 보였다)", {}},
    {"teiru-before-irassharu", ConstraintWord::EndsInSource, "てい", ConstraintContext::BeforeRassharu, ConstraintReject::Word,
     "らっしゃ 앞에서 てい로 끝나는 말(座ってい 앉아 있다)은 ている가 아니라 て형과 いらっしゃる (座っていらっしゃいます 앉아 있고 있습니다 → 앉아 계십니다)", {}},
    {"deiru-before-irassharu", ConstraintWord::EndsInSource, "でい", ConstraintContext::BeforeRassharu, ConstraintReject::Word,
     "らっしゃ 앞에서 でい로 끝나는 말도 같다 (読んでいらっしゃる)", {}},
    {"tarou-after-tsu", ConstraintWord::Source, "たろう", ConstraintContext::AfterSmallTsu, ConstraintReject::Word,
     "っ 바로 뒤의 たろう는 이름 타로가 아니라 과거와 추측 (そうだったろう 조타타로 → 그랬겠지)", {}},
    {"tanto-after-tsu", ConstraintWord::Source, "たんと", ConstraintContext::AfterSmallTsu, ConstraintReject::Word,
     "っ 바로 뒤의 たんと는 부사 듬뿍이 아니라 과거 た + んと (行ったんと違う 간 듬뿍 다르다)", {}},
    {"kotoshi-suru", ConstraintWord::Source, "ことし", ConstraintContext::BeforeSuruForm, ConstraintReject::Word,
     "する의 활용이 이어지는 ことし는 今年이 아니라 こと + する (エッチなことしないで 야한 금년 없고 → 야한 짓 하지 마)", {}},
    {"o-stem-nasai", ConstraintWord::OStem, "", ConstraintContext::BeforeNasai, ConstraintReject::Word,
     "なさい 앞의 お와 동사 연용형은 명사가 아니라 お + 동사의 명령 (お待ちなさい 대기 없음 있고 → 기다려)", {}},
    {"adverb-copula", ConstraintWord::WithKanji, "", ConstraintContext::BeforeCopulaPredicate,
     ConstraintReject::AdverbBesideAdjectivalNoun,
     "계사가 뒤따르는 낱말에 형용동사 뜻이 있으면 부사 뜻을 버림: 부사는 계사로 서술하지 않음 (相変わらずだな 변함없이네 → 변함없네)", {}},
    {"itadake-dake", ConstraintWord::EndsInSource, "いただけ", ConstraintContext::BeforeCopula, ConstraintReject::Word,
     "だ, で, じゃ, に, の, か 앞에서 いただけ로 끝나는 말은 いただける가 아니라 いた + だけ (待っていただけだ 기다려 받을 수 있고 → 기다렸을 뿐이다, 油断していただけだから 방심해 주실 수 있고니까 → 방심하고 있었을 뿐이니까)", {}},
    {"itadaku-ke-after-te", ConstraintWord::Source, "いただ", ConstraintContext::AfterTeBeforeDake, ConstraintReject::Word,
     "て, で 바로 뒤에서 けだ, け〜처럼 だけ로 읽히는 け 앞의 いただ는 いただく의 명령이 아니라 いた + だけ (フリしていただけ〜 척해 주셔라 → 척하고 있었을 뿐)", {}},
    {"teitadaku-ke", ConstraintWord::EndsInSource, "ていただ", ConstraintContext::BeforeDake, ConstraintReject::Word,
     "그런 け 앞에서 ていただ로 끝나는 말도 같다 (していただけ。 해 주셔라 → 하고 있었을 뿐)", {}},
    {"da-before-ke", ConstraintWord::Source, "だ", ConstraintContext::BeforeKe, ConstraintReject::Verbs,
     "け 앞의 だ는 동사(だく의 だけ)로 읽지 않음: 그 だけ는 조사 (一度だけやらせて 한 번 만일 수 있는 시켜 → 한 번만 시켜, オレのだけ？ 내가 만여라? → 내 것만?)", {}},
    {"itta-no-finite", ConstraintWord::EndsInSource, "いったの", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "그런 것으로 읽는 そういったの는 だ, に, で, 종결 조사와 쉼 앞에서는 쓰지 않음: そう言った일 수 있음 (そういったのに, LEX-8943)", {}, "だ|で|に|か|よ|ね|さ|_"},
    {"sou-itta-predicate", ConstraintWord::Source, "そう言った", ConstraintContext::NotBeforeNoun,
     ConstraintReject::Word, "명사 앞이 아닌 そう言った는 연체사 그런이 아니라 そう言う의 과거 (そう言った。 그런. → 그렇게 말했다.)", {}},
    {"toiu-kotode-opening", ConstraintWord::Source, "とい", ConstraintContext::OpeningKotode, ConstraintReject::Word,
     "줄 첫머리의 ということで、는 동사 という + ことで가 아니라 연결 표현 그래서 (그렇다고 하는 것으로, → 그래서,)", {}},
    {"to-iu-kotode-opening", ConstraintWord::Source, "と言", ConstraintContext::OpeningKotode, ConstraintReject::Word,
     "줄 첫머리의 と言うことで、는 동사 と言う + ことで가 아니라 연결 표현 그래서 (이렇게 말하는 것으로, → 그래서,)", {}},
    {"de-before-aru", ConstraintWord::EndsInDe, "", ConstraintContext::BeforeAru, ConstraintReject::Word,
     "ある의 활용 앞에서 で로 끝나는 단어는 쓰지 않고 で를 계사 である에 남김 (十四歳であり 14세에 있어 → 14세이며)", {}},
    {"noun-before-continuative-only", ConstraintWord::Any, "", ConstraintContext::BeforeContinuativeOnly, ConstraintReject::Word,
     "LEX-7485: 연용형만 받는 말(たい, そう, ながら, やすい) 앞에서 5단 동사의 연용형과 같은 일반 명사는 쓰지 않고 동사로 읽음 (つまずきそう 좌절 그렇게 → 걸려 넘어질 것 같다, さわりたい 감촉 싶다 → 만지고 싶다)", {}},
    {"amari-before-predicate", ConstraintWord::Source, "余り", ConstraintContext::BeforeStem, ConstraintReject::Verbs,
     "술어가 바로 이어지는 余り는 余る의 연용형이 아니라 부사 (余り伸びなかった 남아 자라지 → 별로 자라지). 余りの, 余りに는 그대로", {}},
    {"amari-adverb", ConstraintWord::Source, "余り", ConstraintContext::BeforeStem, ConstraintReject::OtherTargets,
     "술어가 바로 이어지는 余り는 나머지가 아니라 별로 (余り好きじゃない 나머지를 → 별로)", "별로"},
    {"wake-formal-noun", ConstraintWord::Source, "わけ", ConstraintContext::NounSlot, ConstraintReject::Verbs,
     "문장 부호, 조사, 계사, ある·ない가 뒤에 오는 わけ는 동사 沸く·分ける가 아니라 형식 명사 (なわけ。 끓어라 → 것, わけあって 서로 나누어 → 사정이 있어). わけて, 二つにわけ는 그대로", {}},
    {"karada-counter", ConstraintWord::Source, "体の中", ConstraintContext::AfterNumeral, ConstraintReject::Word,
     "수 바로 뒤의 体の中는 몸속이 아니라 조수사 体와 の中 (10体の中から 10몸속에서 → 10체 중에서)", {}},
    {"verb-before-kurai", ConstraintWord::Any, "", ConstraintContext::AfterNumeralBeforeKurai, ConstraintReject::AllVerbs,
     "수 바로 뒤에서 くらい, ぐらい 앞의 조수사는 동사(歩く, 継ぐ)의 어간이 아님 (五歩くらい 5 걷는들 있고 → 다섯 걸음 정도, 三つぐらい 3 따르는들 → 세 개 정도)", {}},
    {"nonaka-after-count", ConstraintWord::Source, "の中", ConstraintContext::AfterCountBeforeKanji, ConstraintReject::Word,
     "수와 조수사 바로 뒤에서 한자가 이어지는 の中는 중(가운데)이 아니라 の와 中으로 시작하는 명사 (7体の中鬼 7체 중귀 → 7체의 중귀)", {}},
    {"name-after-numeral", ConstraintWord::Kanji, "", ConstraintContext::NameAfterNumeral, ConstraintReject::Word,
     "수 바로 뒤에서 이름으로만 읽히고 조수사로 시작하는 한자 낱말은 쓰지 않고 그 조수사로 읽음 (１日村に 1히무라에 → 1일 마을에). 第5水陸両用軍団은 그대로", {}},
    {"gen-period-without-number", ConstraintWord::Source, "限", ConstraintContext::NotAfterQuantity, ConstraintReject::Target,
     "수 뒤가 아닌 限은 교시가 아님 (限なく 교시 없이 → 한없이, 限の字). ３限, 三限目는 그대로 교시", "교시"},
    {"gen-me-period-without-number", ConstraintWord::Source, "限目", ConstraintContext::NotAfterQuantity, ConstraintReject::Target,
     "수 뒤가 아닌 限目는 교시가 아님", "교시"},
    {"teru-after-stem", ConstraintWord::Source, "て", ConstraintContext::TeruAfterStem, ConstraintReject::Verbs,
     "동사 어간이나 가나 낱말 뒤의 てる는 照る가 아니라 ている를 줄인 てる (撃たれてるとこ 격늘어뜨림 비치는 곳 → 총에 맞고 있는 곳). 日がてる는 그대로", {}},
    {"toka-before-sou", ConstraintWord::Source, "とか", ConstraintContext::BeforeListed, ConstraintReject::Verbs,
     "そういう, しない, すごい 앞의 とか는 溶かす가 아니라 조사 (学校でとかそういう 학교에서 녹이자 하는 → 학교에서라든지 그런)", {},
     "しない|しなく|しなか|しなけ|!すごいや|すごい|すごく|すてき|そうい|そうゆ|そーい"},
    {"noyori-before-dokoro", ConstraintWord::Source, "のより", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "どころ 앞의 のより는 の와 よりどころ (人々のよりどころ 사람들의 근거). 俺のよりどころか는 그대로", {}, "!どころか|どころ"},
    {"sounan-not-before-suru", ConstraintWord::Source, "そうなん", ConstraintContext::NotBeforeListed, ConstraintReject::Word,
     "する의 꼴, 者, 信号 앞이 아닌 そうなん은 조난이 아니라 そう와 なん (そうなんや, そうなんさ 그렇구나). そうなんした, そうなんしんごう는 그대로", {},
     "した|して|しな|しま|しそ|しち|しん|する|すれ|され|させ|せず|者|信|を"},
    {"nisou-before-nan", ConstraintWord::Source, "にそ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "うなん, うなの, うです 앞의 にそ는 に沿う가 아니라 に와 そう (会社にそうなんですね 회사에 그렇네요)", {}, "うなん|うなの|うです|うじゃ|うだね|うだよ"},
    {"nomi-before-dokoro", ConstraintWord::Source, "のみ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "どころ 앞의 のみ는 만이 아니라 の와 みどころ (つぎのみどころ 다음의 볼거리)", {}, "どころ"},
    {"mochitto-before-mo", ConstraintWord::Source, "もちっと", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "も 앞의 もちっと는 쫀득이 아니라 も와 ちっとも (言われてもちっとも 들어도 조금도)", {}, "も"},
    {"mochitto-after-noun", ConstraintWord::Source, "もちっと", ConstraintContext::AfterNounBeforeListed, ConstraintReject::Verbs,
     "명사 뒤의 もちっと는 する 앞에서도 쫀득하다가 아니다 (俺もちっとしたら 나도 조금 하면)", {}, kSuruForms},
    {"mochitto-before-suru", ConstraintWord::EndsInSource, "もちっと", ConstraintContext::BeforeListed, ConstraintReject::NonVerbs,
     "する 앞의 もちっと는 쫀득하다의 줄기 (もちっとしたけど 쫀득했지만). もちっとしっかり, もちっとしずかに는 그대로", {}, kSuruForms},
    {"mochitto-mixed-before-suru", ConstraintWord::Source, "モチっと", ConstraintContext::BeforeListed, ConstraintReject::NonVerbs,
     "もちっと와 같다", {}, kSuruForms},
    {"mochitto-kana-before-suru", ConstraintWord::Source, "モチッと", ConstraintContext::BeforeListed, ConstraintReject::NonVerbs,
     "もちっと와 같다", {}, kSuruForms},
    {"mochitto-before-iu", ConstraintWord::EndsInSource, "もちっと", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "言う 앞의 もちっと는 쫀득하게가 아니라 소리와 と (もちっという食感). もちっといっぱい는 그대로", {}, "いう|いった|いって|いっちゃ|いわ|ゆう|言う|言っ|言わ"},
    {"mochitto-mixed-before-iu", ConstraintWord::Source, "モチっと", ConstraintContext::BeforeListed, ConstraintReject::NonVerbs,
     "もちっと와 같다 (モチっという食感)", {}, "いう|いった|いって|いっちゃ|いわ|ゆう|言う|言っ|言わ"},
    {"mochitto-kana-before-iu", ConstraintWord::Source, "モチッと", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "もちっと와 같다", {}, "いう|いった|いって|いっちゃ|いわ|ゆう|言う|言っ|言わ"},
    {"rahen-not-after-noun", ConstraintWord::Source, "らへん", ConstraintContext::NotAfterNoun, ConstraintReject::Word,
     "명사 뒤가 아닌 らへん은 쯤이 아니라 부정의 へん (聞いとらへん, つまらへん). 最後らへん은 그대로", {}},
    {"chuu-before-shin", ConstraintWord::Source, "ちゅう", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "しん 앞의 ちゅう는 沖する가 아니라 ちゅうしん의 앞부분 (花のちゅうしん 꽃의 충천하지 않아 → 꽃의 중심)", {}, "しん"},
    {"teko-before-to", ConstraintWord::Source, "てこ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "문장을 받는 ってこと의 てこ는 지렛대가 아니라 て와 こと (特訓てことか 특훈 지렛대와 → 특훈이라는 것인가). てこと滑車, てこの原理는 그대로", {},
     "とで|とだ|とは|とに|とも|とか|とな|とが|と、|と。|と！|と？|と!|と?|と…|と」|と$"},
    {"kudasarimase-before-n", ConstraintWord::EndsInSource, "くださりませ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ん, ぬ, なんだ 앞의 くださりませ는 청이 아니라 くださる의 부정 (教えてくださりませんか 가르쳐 주시지 않겠습니까)", {}, "ん|ぬ|なんだ"},
    {"ittera-before-ssha", ConstraintWord::Source, "行ってら", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "어미가 이어지는 っしゃ 앞의 行ってら는 줄인 인사가 아니라 行ってらっしゃる의 앞부분 (毎日、行ってらっしゃる)", {}, "っしゃる|っしゃれ|っしゃら|っしゃろ|っしゃった|っしゃって|っしゃいま|っしゃいそう"},
    {"itterassha-only-before-ending", ConstraintWord::Source, "行ってらっしゃ", ConstraintContext::NotBeforeListed, ConstraintReject::Word,
     "어미가 이어지지 않는 行ってらっしゃ는 끊기거나 늘인 인사 (行ってらっしゃ…, 行ってらっしゃあい)", {}, "る|れ|ら|ろ|った|って|いま|いそう"},
    {"itterasshai-before-masu", ConstraintWord::Source, "行ってらっしゃい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ます, ません, ました 앞의 行ってらっしゃい는 인사가 아니라 行っていらっしゃる (行ってらっしゃいませんか 가시지 않겠습니까)", {}, "ます|ません|ませぬ|ました|まして"},
    {"itterasshaimase-before-n", ConstraintWord::Source, "いってらっしゃいませ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ん, ぬ 앞의 いってらっしゃいませ도 인사가 아니라 부정", {}, "ん|ぬ"},
    {"sounansu-before-su-word", ConstraintWord::Source, "そうなんす", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "す로 시작하는 말 앞의 そうなんす는 そうなんです의 준말이 아니라 そうなん과 그 말 (そうなんすごいね). そうなんすって, そうなんすね는 그대로", {}, "!って|っ|ご|ゴ|い|イ|み|ミ|げ|ゲ|んご|んげ|て|き|こ|ぐ|ば|べ|ま|ッ|でに|なわち|なお|!ずっ|!ずる|!ずい|ず"},
    {"sounanssu-before-su-word", ConstraintWord::Source, "そうなんっす", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "そうなんす와 같다", {}, "!って|っ|ご|ゴ|い|イ|み|ミ|げ|ゲ|んご|んげ|て|き|こ|ぐ|ば|べ|ま|ッ|でに|なわち|なお|!ずっ|!ずる|!ずい|ず"},
    {"attsuatsuno-before-formal-noun", ConstraintWord::EndsInSource, "つあつの", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "형식 명사 앞의 꾸미는 말은 の를 뗀 말로 읽는다 (あっつあつのうちに, あっつあつのままで)", {}, "うちに|まま|はず|ため"},
    {"attsuatsuno-kana-before-formal-noun", ConstraintWord::EndsInSource, "ツアツの", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "あっつあつの와 같다", {}, "うちに|まま|はず|ため|り"},
    {"shimishimino-before-formal-noun", ConstraintWord::EndsInSource, "しみしみの", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "あっつあつの와 같다", {}, "うちに|まま|はず|ため"},
    {"ikeikeno-before-formal-noun", ConstraintWord::EndsInSource, "イケイケの", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "あっつあつの와 같다", {}, "うちに|まま|はず|ため"},
    {"kenmohororono-before-formal-noun", ConstraintWord::EndsInSource, "けんもほろろの", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "あっつあつの와 같다", {}, "うちに|まま|はず|ため"},
    {"kinchoushii-before-i-word", ConstraintWord::Source, "緊張しい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "い로 시작하는 말 앞의 緊張しい는 긴장 잘하는 사람이 아니라 緊張し와 그 말 (緊張しいつもの力, 緊張しいきなり). 緊張しいって, 緊張しいちゃん은 그대로", {}, "!って|!っす|!っぽ|っ|つ|き|ろ|!ちゃ|ち|!まで|ま|よいよ|!くん|!くせ|く|!たち|た|て|る|ざ|!けど|け|!すぎ|す|らいら|!じゃ|じ|そい|そが|そぐ|なくな|やな汗|やが|やに|われ|わば|わゆ|!どうし|!どころ|ど|ごこち|ぜん|れ|もうと"},
    {"yoshitto-before-hiragana", ConstraintWord::Source, "よしっと", ConstraintContext::BeforeHiragana, ConstraintReject::Word,
     "히라가나 앞의 よしっと는 よしっ과 と로 시작하는 말 (よしっとにかく, よしっところで)", {}},
    {"doudattandatte-before-no", ConstraintWord::Source, "どうだったんだって", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "の 앞의 どうだったんだって는 전하는 말이 아니라 どうだったんだ와 って (どうだったんだってのは)", {}, "の"},
    {"otsukaino-uchi-before-wa", ConstraintWord::Source, "お使いのうち", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "わ 앞의 お使いのうち는 うちわ, うちわけ의 앞부분", {}, "わ"},
    {"otsukaimichi-before-kanji", ConstraintWord::Source, "お使い道", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "道具, 道中의 앞부분 앞의 お使い道는 용도가 아니라 お使い와 그 말", {}, "具|中|路|場|程|順|筋|端"},
    {"attsuatsu-before-i", ConstraintWord::Source, "あっつあつ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "い 앞의 あっつあつ는 뜨끈뜨끈이 아니라 あっつ와 あつい (あっつあついお茶). いかが, いい, いただく 앞은 그대로", {}, "!いかが|!いい|!いた|い"},
    {"akko-before-long-sound", ConstraintWord::Source, "あっこ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ーひー 앞의 あっこ는 あすこ가 아니라 あっ과 こーひー", {}, "ーひ"},
    {"akko-before-kono", ConstraintWord::Source, "あっこ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "사람이나 그 자리에서 알아차리는 것 앞의 あっこの는 あっ과 この일 수 있으므로 저기로 정하지 않는다 (あっこの人). あっこの店는 그대로", {},
     "の人|の子|の方|のひと|の男|の女|の奴|のやつ|の曲|の歌|の声|の音|の匂|の味|の顔|の写真"},
    {"hitotsukiai-before-ai-word", ConstraintWord::Source, "ひとつきあい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "挨拶, あいつ, 相手, 会いたい의 뒷부분 앞의 ひとつきあい는 人付き合い가 아니다 (ひとつきあいさつ)", {}, "さつ|つ|て|たい|たか|たく"},
    {"kashira-before-nai", ConstraintWord::EndsInSource, "かしら", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ない, べる, せる 앞의 かしら는 일까가 아니라 か와 知らない, 調べる, 知らせる (誰かしらない人 누군가 없는 사람 → 누군가 모르는 사람)", {},
     "ない|なか|なく|なけ|なさ|ねえ|ねぇ|ず|ぬ|ん|べ|せ|けた|けて|ける"},
    {"hitotsuki-before-ki-idiom", ConstraintWord::Source, "ひとつき", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "気になる, 気がつく 들과 気持ち, 聞かせる, 決める의 꼴 앞의 ひとつき는 한 달이 아니라 一つ, 付き合い 앞에서는 人付き合い (ひとつきになることがある 하나 신경 쓰이는 일이 있다). "
     "ひとつきに一回, ひとつきが過ぎた는 그대로", {},
     "にな|にいら|にいり|にいる|にいれ|にいった|にいって|にくわ|にして|にした|にしな|にしま|にする|にすん|にせ|にとめ|にとま|"
     "がつい|がつか|がつき|がつく|がつけ|がかり|がかわ|がきい|がきか|がきき|がきく|がした|がして|がしな|がしま|がする|がむ|"
     "をつけ|!をとお|をと|をゆ|!もちこ|もち|あい|あう|あお|あっ|あわ|かせ|かさ|めて|めた|める|めよ"},
    {"dokoroka-before-mo", ConstraintWord::EndsInSource, "どころか", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "かも, かな의 뒷부분 앞의 どころか는 커녕이 아니라 どころ와 か (頑張りどころかもしれない 노력할 때일지도 모른다). 頑張りどころか失敗だ는 그대로", {},
     "もしれ|もしん|もしら|もです|もと思|もって思|もって言|もね|もな|もよ|も。|も、|も…|も$|なと|なあ|なぁ|なって|な。|な？|な…|な$"},
    {"counter-cuts-word", ConstraintWord::Kanji, "", ConstraintContext::CounterCutsWord, ConstraintReject::Word,
     "수 바로 뒤에서 조수사로 시작하고 그 뒤가 더 긴 사전 낱말의 머리인 한자 낱말은 쓰지 않고 그 조수사로 읽음 (2500人相手 2500인상손 → 2500명 상대). 一人相撲, 三日月은 그대로", {}},
    {"sonoba-before-sho", ConstraintWord::Source, "その場", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "所 앞의 その場는 그 자리가 아니라 その와 場所 (その場所 그 자리소 → 그 장소)", {}, "所"},
    {"ni-before-shimau", ConstraintWord::EndsInSource, "に", ConstraintContext::BeforeListed, ConstraintReject::Verbs,
     "しまっ, しまい, しまう, しまわ, しまえ, しまお 앞에서 に로 끝나는 말은 にする가 아니라 に와 しまう (鞄にしまった 가방으로 해 기다렸다 → 가방에 넣었다). にします, にしましょう는 그대로", {},
     "しまっ|しまい|しまう|しまわ|しまえ|しまお"},
    {"mata-before-ida", ConstraintWord::Source, "また", ConstraintContext::BeforeListed, ConstraintReject::OtherTargets,
     "いだ, いで 앞의 また는 부사 또가 아니라 跨ぐ의 과거와 て형 (柵をまたいだ 울타리를 또 있고다 → 울타리를 넘었다)", "&H4@",
     "いだ|いで"},
    {"nomizo-before-ochi", ConstraintWord::Source, "のみぞ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "おち 앞의 のみぞ는 のみ + ぞ가 아니라 の + みぞおち (鬼のみぞおち 귀만 떨어지고 → 귀의 명치). 神のみぞ知る는 그대로", {}, "おち"},
    {"nomi-before-zoochi", ConstraintWord::Source, "のみ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ぞおち 앞의 のみ도 같다", {}, "ぞおち"},
    {"nadode-before-dekiru", ConstraintWord::Source, "などで", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "できる의 활용이 이어지는 などで는 など + で가 아니라 など + できる (ことなどできない 것 등으로 오지 않는 → 것 등 할 수 없는)", {},
     "きな|きる|きませ|きまい|きっこ|きず|きそ|きれ"},
    {"nimoi-before-iru", ConstraintWord::Source, "にもい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "い가 이어지지 않는 にもい는 にもいい가 아니라 にも와 いる (どこにもいない 어디에도 좋은 있고 → 어디에도 없다). それにもいいところ는 그대로", {},
     "な|ね|る|た|ま|て|ら|れ|よ"},
    {"temi-before-nna", ConstraintWord::EndsInSource, "てみ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "んな 앞에서 てみ로 끝나는 말은 て형과 みる가 아니라 て형과 みんな (振り返ってみんなを見た 되돌아 보지 않지를 → 돌아보며 모두를)", {}, "んな"},
    {"demi-before-nna", ConstraintWord::EndsInSource, "でみ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "でみ도 같다 (読んでみんなに聞かせる)", {}, "んな"},
    {"temi-before-seru", ConstraintWord::EndsInSource, "てみ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "せ 앞에서 てみ로 끝나는 말은 てみる가 아니라 て형과 みせる (作ってみせる 만들어 보고 다툰다 → 만들어 내겠다, LEX-8328)", {}, "せ"},
    {"demi-before-seru", ConstraintWord::EndsInSource, "でみ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "でみ도 같다 (飛んでみせる)", {}, "せ"},
    {"tei-before-itadaku", ConstraintWord::EndsInSource, "てい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ただく의 활용 앞에서 てい로 끝나는 말은 ている가 아니라 て형과 いただく (受けていただきます 받고 있었다 만 → 받아 주셔야겠습니다, LEX-8328). 受けていただけだ는 그대로", {},
     "ただき|ただく|ただいた|ただいて|ただこう|ただかな|ただかせ|ただかず|ただかれ|ただかん|ただかね|ただける|ただけま|ただけない|ただけなか|ただけなく|ただけなけ|ただけなさ|ただけれ|ただけそう|ただけず"},
    {"dei-before-itadaku", ConstraintWord::EndsInSource, "でい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "でい도 같다 (読んでいただく)", {}, "ただき|ただく|ただいた|ただいて|ただこう|ただかな|ただかせ|ただかず|ただかれ|ただかん|ただかね|ただける|ただけま|ただけない|ただけなか|ただけなく|ただけなけ|ただけなさ|ただけれ|ただけそう|ただけず"},
    {"to-before-unazu", ConstraintWord::Source, "と", ConstraintContext::BeforeListed, ConstraintReject::Verbs,
     "うなず 앞의 と는 問う가 아니라 조사 と와 うなずく (しっかりとうなずいた 제대로 묻는데않다 있었다 → 제대로 끄덕였다, LEX-8328)", {}, "うなず"},
    {"tou-before-nazu", ConstraintWord::Source, "とう", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "なず 앞의 とう도 같다", {}, "なず"},
    {"kono-toori-before-kana", ConstraintWord::Source, "このとおり", ConstraintContext::BeforeHiragana, ConstraintReject::Word,
     "가나가 이어지는 このとおり는 조사나 조동사 앞의 명사 とおり다 (証拠はこのとおりだ 증거는 이 대로다, このとおりなら, このとおりの道). このとおり、 このとおり頼む는 이렇게", {}, {}},
    {"yariau-after-object", ConstraintWord::Source, "やりあ", ConstraintContext::BeforeListedOrAfterObject, ConstraintReject::Word,
     "を 목적어 뒤의 やりあう는 맞붙다가 아니라 서로 하다 (文句をやりあう). 명사 やりあい(やりあいになる)도 아니다. 本気でやりあう는 맞붙다", {}, "いに|いが|いの|いは|いを"},
    {"himoto-before-kutsu", ConstraintWord::Source, "ひもと", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "くつ 앞의 ひもと는 ひもとく가 아니라 ひも와 と (ひもとくつ 끈과 구두)", {}, "くつ"},
    {"kimoiwa-before-ke", ConstraintWord::Source, "きもいわ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "け 앞의 きもいわ는 말끝이 아니라 わけ, いわし의 앞이다 (きもいわけがない)", {}, "け|し|ー"},
    {"kasutta-dake-desu", ConstraintWord::Source, "かすっただけで", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "す 앞의 で는 です의 앞이다 (かすっただけです 스쳤을 뿐입니다)", {}, "す"},
    {"daiji-itaru", ConstraintWord::Source, "大事", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "に至る 앞의 大事는 형용사 소중하다가 아니라 관용구 大事に至る의 큰일 (大事には至らない 큰일에는 이르지 않는다, LEX-8375)", {},
     "に至|には至|にも至|に到|には到|にも到|にいたる|にいたら|にいたり|にいたっ|にはいたら|にはいたり|にはいたっ|にもいたら|にもいたり"},
    {"daijini-itaru", ConstraintWord::Source, "大事に", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "至る 앞의 大事に도 관용구 大事に至る의 처음 (大事に至った 큰일에 이르렀다). 大事にいたわる는 그대로 (LEX-8375)", {},
     "至|は至|も至|到|は到|も到|いたる|いたら|いたり|いたっ|はいたら|はいたり|はいたっ|もいたら|もいたり"},
    {"dai-before-te", ConstraintWord::Source, "だい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "て 앞의 だい는 大가 아니라 いただいて, 抱いて의 앞이다 (相談していただいてもちろん)", {}, "て"},
    {"sugi-passed-count", ConstraintWord::Source, "過ぎ", ConstraintContext::PassedCountBeforeListed, ConstraintReject::OtherTargets,
     "시각, 나이, 날짜 바로 뒤에서 조사나 계사가 이어지는 過ぎ는 지나치다가 아니라 지난 때 (２時過ぎだ 2너무 다 → 2시 지나서다, GRM-8280)", "지나서",
     "だ|で|に|の|まで|から|は|も|って|か。|か？|か?|か」|か$|かな|かも|なん|なの|なら|よ。|よ！|よ」|よ$|よね|ね|くらい|ぐらい|頃|ころ|ごろ|あたり|辺り|じゃ|を|が|へ|より|という|。|！|？|!|?|」|』|…|$"},
    {"sugi-no-count", ConstraintWord::Source, "過ぎ", ConstraintContext::NotAfterPassedCount, ConstraintReject::Target,
     "그 밖의 過ぎ는 지난 때가 아님 (食べ過ぎ)", "지나서"},
    {"sugi-before-noun", ConstraintWord::Source, "過ぎ", ConstraintContext::PassedTimeBeforeNoun, ConstraintReject::Target,
     "명사가 바로 붙은 過ぎ는 동사로 읽어 뒤 명사가 접미사가 되지 않음 (１時過ぎ店の 1시 지나서점 → 1시 지나서 가게, GRM-8280)", "지나서"},
    {"sugi-kana-passed-count", ConstraintWord::Source, "すぎ", ConstraintContext::PassedCountBeforeListed, ConstraintReject::OtherTargets,
     "시각, 나이, 날짜 바로 뒤에서 조사나 계사가 이어지는 すぎ는 지나치다가 아니라 지난 때 (２時すぎだ 2너무 다 → 2시 지나서다, GRM-8280)", "지나서",
     "だ|で|に|の|まで|から|は|も|って|か。|か？|か?|か」|か$|かな|かも|なん|なの|なら|よ。|よ！|よ」|よ$|よね|ね|くらい|ぐらい|頃|ころ|ごろ|あたり|辺り|じゃ|を|が|へ|より|という|。|！|？|!|?|」|』|…|$"},
    {"sugi-kana-no-count", ConstraintWord::Source, "すぎ", ConstraintContext::NotAfterPassedCount, ConstraintReject::Target,
     "그 밖의 すぎ는 지난 때가 아님 (食べすぎ)", "지나서"},
    {"sugi-kana-before-noun", ConstraintWord::Source, "すぎ", ConstraintContext::PassedTimeBeforeNoun, ConstraintReject::Target,
     "명사가 바로 붙은 すぎ는 동사로 읽어 뒤 명사가 접미사가 되지 않음 (９時すぎ車が 9시 지나서차가 → 9시 지나서 차가, GRM-8280)", "지나서"},
    {"suru-causative-before-favour", ConstraintWord::SuruCausative, "", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ていただく 앞의 失望させ는 시키는 낱말이 아니라 失望과 させていただく (徹底させていただいてます, GRM-8292)", {}, "ていただ|て頂"},
    {"te-word-before-favour", ConstraintWord::TeVerbWord, "", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "いただいて가 받는 改めて, 向けて는 부사나 조사가 아니라 동사 (向けていただいて 향해 주시고, GRM-8336)", {},
     "いただいて|いただきまして|頂いて|頂きまして"},
    {"te-stem-before-favour", ConstraintWord::TeVerbStem, "", ConstraintContext::BeforeListed, ConstraintReject::NonVerbs,
     "ていただく가 받는 に比べ, とりわけ는 조사나 부사가 아니라 동사 (に比べていただいて 에 비해 주시고, GRM-8336)", {}, "ていただ|て頂|っていただ|って頂"},
    {"hamukai-before-favour", ConstraintWord::Source, "刃向い", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ていただく 앞의 刃向い는 명사가 아니라 刃向く의 활용 (GRM-8336)", {}, "ていただ|て頂"},
    {"liar-retort-verb", ConstraintWord::LiarRetort, "", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "활용이 이어지는 嘘つけ는 되받는 말이 아니라 동사 (嘘つけば, 嘘つけない)", {}, "ば|ない|なか|なく|なけ|なさ|る|た|て|ま|れ|ず|よう|そう"},
    {"nise-before-zaru", ConstraintWord::Source, "にせ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ざるを得 앞의 にせ는 명사 가짜가 아니라 に와 せざる (中止にせざるを得ない 중지로 하지 않을 수 없다, LEX-8472)", {}, "ざるを得|ざるをえ"},
    {"motazaru-before-o-e", ConstraintWord::Source, "持たざる", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "を得 앞의 持たざる는 가지지 못한이 아니라 持つ의 활용 (疑問を持たざるを得ない 가지지 않을 수 없다, LEX-8472)", {}, "を得|をえ"},
    {"kokonikite-before-iru", ConstraintWord::Source, "ここにきて", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "いる, くれる 같은 보조 동사 앞의 ここにきて는 지금에 와서가 아니라 ここに와 来る의 て형 (敵はここにきている 적은 여기에 와 있다, "
     "GRM-8490)",
     {},
     "!ますます|!くれぐれ|いる|います|いました|いません|いた|いて|いない|いなかっ|る|ます|ました|ません|ない|なかっ|くださ|くれ|もら|"
     "ほしい|ほしかっ|しまっ|しまう|しまい"},
    {"katta-emphatic-stem", ConstraintWord::Source, "かった", ConstraintContext::NotBeforeListed, ConstraintReject::Word,
     "힘준 硬い의 어간 かった는 い, くて, くない, ければ 앞에서만 (かったい肉 딱딱한 고기). かったそうだ, かったさ, かったくつ, かっためがね는 買う나 "
     "勝つ의 과거 (SND-42)",
     {}, "い|くて|くな|くはな|くもな|くする|くすれ|くした|くして|くしな|くしよう|ければ|すぎ"},
    {"docchi-before-mo", ConstraintWord::Source, "どっちもどっち", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "も 앞의 どっちもどっち는 피차일반이 아니라 거듭 말한 どっちも (どっちもどっちも好き 어느 쪽도 어느 쪽도 좋아, LEX-8327)", {}, "も"},
    {"dasou-before-volitional", ConstraintWord::EndsInSource, "出そう", ConstraintContext::BeforeListedOrAfterObject, ConstraintReject::Word,
     "と, か, よ, ぜ, ぞ, ね, や, って, が, ものなら 앞이나 を 목적어 뒤의 出そう는 出る의 そう(나올 것 같다)가 아니라 出す의 의지형 (出そうとする 내려고 한다, 元気出そうぜ 기운 내자, 出そうものなら 냈다가는). 涙が出そうだ, 出そうな顔는 그대로 나올 것 같다 (LEX-8123)", {},
     "と|か|よ|ぜ|ぞ|ね|や|って|が|ものな"},
    {"dasou-before-naru", ConstraintWord::Source, "出そう", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "なる 앞의 出そう는 구문 표 lc2a-sou-ninaru가 읽음 (涙が出そうになった 눈물이 나올 뻔했다)", {},
     "になる|になっ|になり|になれ|になろ|になら"},
    {"desou-before-naru", ConstraintWord::Source, "でそう", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "가나 でそう도 같다 (涙がでそうになってしまった 눈물이 나올 뻔했다)", {}, "になる|になっ|になり|になれ|になろ|になら"},
    {"desou-before-particle", ConstraintWord::Source, "でそう", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "と, か, よ, ぜ, ぞ, ね, や, って 앞의 でそう는 で와 そう (それでそうか 그래서 그런가)", {}, "と|か|よ|ぜ|ぞ|ね|や|って"},
    {"hai-before-rare", ConstraintWord::Source, "はい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "られ 앞의 はい는 入る가 아니라 は + いられる (一緒にはいられない 함께 들어가지지 않다 → 함께 있을 수 없다)", {}, "られ"},
    {"kyoku-before-tte", ConstraintWord::Source, "曲", ConstraintContext::BeforeTopicTte, ConstraintReject::Verbs,
     "って 앞의 曲는 送り仮名 없는 曲る의 て형이 아니라 명사 곡 (この曲って音がきれい 이 구불거려 → 이 곡은). 曲がって, 曲げて, 曲った, を 뒤(道を曲って), ている 앞(腰の曲ってる老人)은 그대로", {}},
    {"nande-dekite-before-negative", ConstraintWord::Source, "何でできて", ConstraintContext::BeforeListed, ConstraintReject::AllVerbs,
     "부정 앞의 何でできて는 何でできている(무엇으로 되어 있다)의 활용이 아니라 何で(왜)와 できて (何でできてないの 무엇으로 되어 있지 않은 거야 → 왜 하지 못한 거야). 긍정 何でできてる는 그대로", {}, "ない|なかっ|なく|なけれ|なきゃ|ません|ねえ|ねぇ|ねー|ず|いな|いません|いねえ|いねぇ"},
    {"nande-dekitei-before-negative", ConstraintWord::Source, "何でできてい", ConstraintContext::BeforeListed, ConstraintReject::AllVerbs,
     "부정 앞의 何でできてい는 何でできている(무엇으로 되어 있다)의 활용이 아니라 何で(왜)와 できて (何でできてないの 무엇으로 되어 있지 않은 거야 → 왜 하지 못한 거야). 긍정 何でできてる는 그대로", {}, "ない|なかっ|なく|なけれ|なきゃ|ません|ねえ|ねぇ|ねー|ず"},
    {"nande-dekite-kanji-before-negative", ConstraintWord::Source, "何で出来て", ConstraintContext::BeforeListed, ConstraintReject::AllVerbs,
     "부정 앞의 何で出来て는 何でできている(무엇으로 되어 있다)의 활용이 아니라 何で(왜)와 できて (何でできてないの 무엇으로 되어 있지 않은 거야 → 왜 하지 못한 거야). 긍정 何でできてる는 그대로", {}, "ない|なかっ|なく|なけれ|なきゃ|ません|ねえ|ねぇ|ねー|ず|いな|いません|いねえ|いねぇ"},
    {"nande-dekitei-kanji-before-negative", ConstraintWord::Source, "何で出来てい", ConstraintContext::BeforeListed, ConstraintReject::AllVerbs,
     "부정 앞의 何で出来てい는 何でできている(무엇으로 되어 있다)의 활용이 아니라 何で(왜)와 できて (何でできてないの 무엇으로 되어 있지 않은 거야 → 왜 하지 못한 거야). 긍정 何でできてる는 그대로", {}, "ない|なかっ|なく|なけれ|なきゃ|ません|ねえ|ねぇ|ねー|ず"},
    {"shi-before-nitsuite", ConstraintWord::Source, "死", ConstraintContext::BeforeListed, ConstraintReject::Verbs,
     "について 앞의 死는 死ぬ의 연용형이 아니라 명사 죽음 (死について 죽어 붙어 → 죽음에 대해)", {}, "について"},
    {"chikatte-before-ending", ConstraintWord::Source, "誓って", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "보조 동사, 조사, 문장 부호가 이어지는 誓って는 부사 맹세코가 아니라 誓う의 て형 (誓ってますが 결코 가 → 맹세하고 있습니다만, 誓っても 맹세해도). 誓って言える는 그대로", {},
     "ま|い|お|た|も|は|ね|よ|ん|や|く|、|。|！|？|」|…"},
    {"hai-before-negative", ConstraintWord::Source, "はい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "부정 ない, ません 앞의 はい는 대답 네가 아니라 は + いる의 부정 (遠くにはいない 멀리 네 없다 → 멀리에는 없다)", {},
     "ない|なか|なく|なけ|ねえ|ねぇ|ません|ませ"},
    {"toi-before-iku", ConstraintWord::Source, "とい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "こう, きま, きた, く 앞의 とい는 問い가 아니라 と와 いく (彼といこう 그 물어 이렇게 → 그와 가자, 様子見といきたい). といかける는 그대로", {},
     "こう|きま|きた|く"},
    {"shikamo-before-motanai", ConstraintWord::Source, "しかも", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "부정 たない, たなかっ, たず, ちません 앞의 しかも는 접속사 게다가가 아니라 しか와 持つ (一分ほどしかもたなかった 게다가 선반 샀다 → 1분 정도밖에 버티지 못했다)", {},
     "たない|たなく|たなかっ|たず|たねえ|ちません|ちませ"},
    {"hai-before-ttai", ConstraintWord::Source, "はい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ったい 앞의 はい는 入る가 아니라 は와 いったい (俺はいったい 나 들어간 우물 → 나는 도대체)", {}, "ったい"},
    {"jinchi-before-ri", ConstraintWord::Source, "人知", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "り合, りあ 앞의 人知는 人知(사람의 지혜)가 아니라 人과 知り合い (あの人知り合い 그 사람의 지혜서로 → 그 사람 지인)", {}, "り合|りあ"},
    {"nitsuke-before-ending", ConstraintWord::Source, "につけ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "동사 어미가 이어지는 につけ는 煮付け나 につけ가 아니라 に와 付ける (地面につけずに 땅조림 → 지면에 붙이지 않고)", {},
     "ずに|ず、|ない|なか|なく|なけ|ます|ませ|ました|ている|ていた|てい|たら|よう|られ|させ"},
    {"toba-before-kari", ConstraintWord::Source, "とば", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "かりに 앞의 とば는 이름이 아니라 とばかりに (今だ、とばかりに 토바 만일 → 이라는 듯이)", {}, "かりに"},
    {"nioi-before-oide", ConstraintWord::Source, "におい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "글 끝이나 문장 끝 부호, よ 앞의 においで는 냄새로가 아니라 に와 おいで (部屋においで 방냄새로 → 방으로 와). においで、는 그대로", {},
     "で$|で。|で！|で!|でよ|でー|で～|で」|で…|でなさい"},
    {"doushitei-before-iku", ConstraintWord::Source, "どうしてい", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "いく의 활용이 이어지는 どうしてい는 どうしている가 아니라 どうして와 いく (どうしていきたいのか 무엇을 하고 있고 오고 싶은 → 어떻게 해 나가고 싶은)", {},
     "き|か|け|こ|っ"},
    {"doushite-before-iku", ConstraintWord::Source, "どうして", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "いく의 바람, 의지, 조건이 이어지는 どうして는 왜가 아니라 どう와 する의 て형 (どうしていきたいのか 어떻게 해 나가고 싶은지)", {},
     "いきたい|いこう|いけば|いったら|いくべき|いけばいい"},
    {"ita-before-ndesu", ConstraintWord::Source, "いた", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "んです, んじゃ, んでしょ 앞의 いた는 傷む, 悼む의 て형이 아니라 いる의 과거 (ここにいたんですね 여기에 손상되어 무릎 → 여기에 있었군요)", {},
     "んです|んじゃ|んでしょ|んだろ"},
    {"niwa-before-zuka", ConstraintWord::Source, "にわ", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "ずか 앞의 にわ는 庭가 아니라 に와 わずか: 앞이 히라가나여도 (ここにわずかに 여기 정원않고 게 → 여기에 조금)", {}, "ずか"},
    {"particle-split", ConstraintWord::Any, "", ConstraintContext::ParticleSplit, ConstraintReject::Word,
     "한자나 가타카나 낱말 바로 뒤에서 조사 한 글자로 시작하는 히라가나 명사는, 그 조사 뒤 글자부터 그 명사보다 길게 이어지는 사전 낱말이 있으면 쓰지 않음: 조사와 그 낱말 (刺身にわさび 생선회 정원 녹 → 생선회에 고추냉이, 中にわずかに 속 정원않고 게 → 속에 조금, 先輩にくすっと 선배 고기 슥 → 선배에게 키득키득). 형용사 어간으로도 읽히는 덩어리는 뒤에 그 어미가 오지 않을 때만", {}},
    {"hashita-before-end", ConstraintWord::Source, "はした", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "が, けど, もの나 문장 부호 앞의 はした는 우수리가 아니라 は와 する의 과거 (巻き込まれはしたが 말려 들어가고 우수리가 → 말려 들어가기는 했지만). はした金은 그대로", {},
     "が|けど|けれ|もの|。|、|！|？|…|よ|ね|わ|ぞ|ん|の|か"},
    {"matata-before-kibi", ConstraintWord::Source, "またた", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "き火, き木 앞의 またた는 瞬く가 아니라 また와 たき火, たき木 (またたき火 깜박여 불 → 또 모닥불)", {}, "き火|き木"},
    {"konokurai-before-chi", ConstraintWord::Source, "この位", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "置 앞의 この位는 이 정도가 아니라 この와 位置 (この位置 이 정도치 → 이 위치)", {}, "置"},
    {"kousetsu-before-mei", ConstraintWord::Source, "こう説", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "明, 得 앞의 こう説는 巷説이 아니라 こう와 説明, 説得 (こう説明した 항설명 했다 → 이렇게 설명했다)", {}, "明|得"},
    {"hiruma-before-negative", ConstraintWord::Source, "ひるま", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "부정 ない, ず, ぬ 앞의 ひるま는 昼間이 아니라 怯む의 부정 (ひるまなかった 낮 없었다 → 기가 죽지 않았다). ひるまなら는 그대로", {},
     "ない|なか|なく|なけ|ず|ぬ"},
    {"kakedashi-before-ta", ConstraintWord::Source, "駆けだし", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "た 앞의 駆けだし는 신출내기가 아니라 駆け出す의 과거 (駆けだした 신출내기 → 달리기 시작했다)", {}, "た"},
    {"woto-before-totonou", ConstraintWord::Source, "をと", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "とのえ, とのい, とのう, とのっ, とのわ 앞의 をと는 を와 인용 と가 아니라 を와 ととのえる, ととのう (息をととのえる 숨을 이라고와의 → 숨을 고르다)", {},
     "とのえ|とのい|とのう|とのっ|とのわ"},
    {"toshite-before-shimau", ConstraintWord::Source, "として", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "しま 앞의 として는 조사 로서가 아니라 と + する의 て형과 しまう (糧としてしまう 양식으로서 끝낸다 → 양식으로 해버린다)", {}, "しま"},
    {"shiteo-before-kunnasai", ConstraintWord::EndsInSource, "てお", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "くんなさ, くれなさ 앞에서 てお로 끝나는 말은 ておく가 아니라 て형과 おくんなさい, おくれなさい (勘弁しておくんなさい 용서해 두는 해 → 용서해 주세요)", {},
     "くんなさ|くれなさ"},
    {"noun-before-nanda", ConstraintWord::WithKanji, "", ConstraintContext::BeforeListed, ConstraintReject::ActionVerbs,
     "명사이기도 한 1단 동사 어간 뒤의 なんだ는 옛 부정 과거가 아니라 설명의 なんだ다 (そんな感じなんだ 그런 느낌이야; 食べなんだ, 知らなんだ는 그대로)", {},
     "なんだ"},
    {"katakana-noun-before-nanda", ConstraintWord::Katakana, "", ConstraintContext::BeforeListed, ConstraintReject::ActionVerbs,
     "가타카나로 쓴 1단 동사 어간도 명사이기도 하면 なんだ 앞에서 명사다 (何のボケなんだ 무슨 바보짓을 하지 않았다 → 무슨 개그야)", {}, "なんだ"},
    {"kotoba-before-kka", ConstraintWord::Source, "ことば", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "っか 앞의 ことば는 言葉가 아니라 こと와 ばっか다 (こんなことばっか考えて 이런 말인가 생각해 → 이런 것만 생각해)", {}, "っか"},
    {"function-word-cut", ConstraintWord::Any, "", ConstraintContext::CutsFunctionWord, ConstraintReject::Word,
     "낱말 안에서 segment.function-word의 말이 시작해 낱말 끝을 넘으면, 그 앞까지의 더 짧은 낱말이 있을 때 쓰지 않음 (しめっちゃ寒い 습기차면 춥다 → 엄청 춥다)", {}},
    {"yara-before-negative", ConstraintWord::Source, "やら", ConstraintContext::BeforeListed, ConstraintReject::Word,
     "부정 앞의 やら는 조사가 아니라 やる다 (今日やらなければ 오늘이든지 없으면 → 오늘 하지 않으면)", {}, "なけ|ない|なかっ|なきゃ|なくちゃ|なくて|なアカン|なあかん|ねば|ずに"},
    {"ya-before-ra-negative", ConstraintWord::Source, "や", ConstraintContext::BeforeListed, ConstraintReject::NonVerbs,
     "ら와 부정 앞의 や는 조사가 아니라 やる의 어간이다 (今日やらなければ 오늘 하지 않으면)", {},
     "らなけ|らない|らなかっ|らなきゃ|らなくちゃ|らなくて|らなアカン|らなあかん|らねば|らずに"},
};

// The numerals that start a quantity (つい三時間前, つい3日前, つい数分前).
constexpr std::u32string_view kNumerals = U"0123456789０１２３４５６７８９一二三四五六七八九十百千数何半";
// The characters that end the quantity before 前 is found.
constexpr std::u32string_view kQuantityBreaks = U"、。，．！？!?…「」『』（）() 　";

constexpr std::string_view kOpeningBrackets[] = {"「", "『", "（", "(", "“", "‘", "【", "〈", "《", "［", "["};

// The characters that mask a name (○○君, △△さん).
constexpr std::u32string_view kMasks = U"○●◯〇◎×✕＊*■□△▲◇◆";

// The last characters of a predicate that a sentence-final particle follows; え, ー and
// the like end a drawn-out slang predicate (痛えわ, 知らねーわ).
constexpr std::string_view kPredicateEnds[] = {"た", "だ", "る", "う", "い", "す", "ん", "え", "ぇ", "ー", "エ", "ェ"};

// What continues a word rather than follows a particle (とって, ととと, とぉぉ).
constexpr std::string_view kDrawls[] = {"っ", "と", "ぉ", "ぁ", "ー", "～", "↓", "↑"};

bool AllOfClass(std::string_view s, int cls) {
    if (s.empty()) return false;
    for (std::string_view t = s; !t.empty();) {
        const std::string_view c = FirstChar(t);
        if (c.empty() || NameClassOf(c) != cls) return false;
        t.remove_prefix(c.size());
    }
    return true;
}

bool HasKanji(std::string_view s) {
    for (std::string_view t = s; !t.empty();) {
        const std::string_view c = FirstChar(t);
        if (c.empty()) return false;
        if (NameClassOf(c) == kClassKanji) return true;
        t.remove_prefix(c.size());
    }
    return false;
}

bool HangulText(std::string_view s) {
    if (s.empty()) return false;
    while (!s.empty()) {
        const text::Rune r = text::DecodeRune(s);
        if (r.cp < U'가' || r.cp > U'힣') return false;
        s.remove_prefix(r.size);
    }
    return true;
}

bool HonorificAt(std::string_view s, bool familiarOnly) {
    if (s.starts_with("くんだり")) return false;  // 千里くんだり: all the way to a place
    // っちゃ is the contracted てしまう of a verb before it (ビビっちゃった), not the suffix っち.
    if (s.starts_with("っちゃ") && !s.starts_with("っちゃん")) return false;
    if (familiarOnly) return dict::StartsWithMember(HDTRANS_CLASS("honorific.constraint-familiar"), s) > 0;
    return dict::StartsWithMember(HDTRANS_CLASS("honorific.constraint"), s) > 0;
}

bool HiraganaHonorificAt(std::string_view s) {
    if (s.starts_with("ちゃんと")) return false;
    for (const std::string_view suffix : {"くん", "君", "ちゃん"}) {
        if (!s.starts_with(suffix)) continue;
        const std::string_view after = s.substr(suffix.size());
        if (after.empty() || kQuantityBreaks.find(text::DecodeRune(after).cp) != std::u32string_view::npos) return true;
        for (const std::string_view follower : {"は", "が", "を", "の", "に", "へ", "と", "も", "で", "だ", "か",
                                               "よ", "ね", "から", "まで", "って", "なら"}) {
            if (after.starts_with(follower)) return true;
        }
    }
    return false;
}

// Whether after starts with a conjugation of the verb c (行 of 行くんだ, 許 of 許さん) or with the っ
// that spoken emphasis puts inside a verb (落っちろ, 行っちゃう).
bool ConjugatedAfter(const dict::Candidate& c, std::string_view after) {
    const std::string_view part = c.codes->partText;
    if (part.size() != 4 || after.starts_with("っ")) return true;
    for (int branch = 0; branch < kConjugationBranches; branch++) {
        const std::string_view conj = Conjugation(part[3] - '0', branch);
        if (!conj.empty() && conj.find_first_of("(X") == std::string_view::npos && after.starts_with(conj)) return true;
    }
    return false;
}

// Whether c is a verb or adjective as long as source, or longer, that reads the word
// rather than a name before an honorific: not a verb stem that the honorific's kana do not
// conjugate (空ちゃん, 祭ちゃん), nor an adjective stem before an honorific other than く or さま, or
// before くん that a particle, a break or the end follows (幸さん, 碧くんが: not the 碧く of 碧い; the
// さ of 安さまで is the noun of the adjective).
bool PredicateBlocks(const dict::Candidate& c, std::string_view source, std::string_view after) {
    if (c.codes == nullptr || !AnyOf("478", c.codes->part.ClassDigit()) || c.source.size() < source.size()) return false;
    if (c.source.size() > source.size()) return true;
    if (c.codes->part.Tag() == 'M') return ConjugatedAfter(c, after);
    if (c.codes->part.Tag() == 'H' && HonorificAt(after, false)) {
        return after.starts_with("さま") || (after.starts_with("く") && !HiraganaHonorificAt(after));
    }
    return true;
}

bool NameSense(const dict::Codes& c) {
    return c.sem.HasPrefix("QPN") || c.gram.HasPrefix("Wa") || c.gram.HasPrefix("Wb");
}

// A sense of a person, a group of people, an animal or a role.
bool PersonSense(const dict::Codes& c) {
    for (const std::string_view code : {"QPN", "QNP", "VHn", "VQw", "VQm", "VGn", "VGt", "VAm", "UAq", "UQf"}) {
        if (c.sem.HasCode(code)) return true;
    }
    return c.sem.HasCodeIn("QAA", "QAH") || NameSense(c);
}

bool PersonNoun(const dict::Codes& c) {
    for (const std::string_view code : {"VHn", "VQw", "VQm", "VGn", "UAq", "UQf"}) {
        if (c.sem.HasCode(code)) return true;
    }
    return false;
}

// A word as the kinds of word (ConstraintWord) read it.
struct WordShape {
    std::string_view source, before, after;  // the character right before it and the text after it in its token
    int beforeClass = kClassOther;
    std::size_t runes = 0;
    unsigned classes = 0;  // of its characters, a bit for each NameClass
    bool AllOf(int cls) const { return classes == 1u << cls; }
};

// Whether the word is of the kind kWord; Source and EndsInSource are told by the source of the rule.
template <ConstraintWord kWord>
bool OfKind(const WordShape& w, const dict::KeySet* cued) {
    const std::string_view source = w.source;
    switch (kWord) {
    case ConstraintWord::Cued:
        return cued != nullptr && cued->find(source) != cued->end();
    case ConstraintWord::WithKanji:
        return w.runes >= 2 && (w.classes & 1u << kClassKanji) != 0;
    case ConstraintWord::Any:
        return true;
    case ConstraintWord::Katakana:
        return w.runes >= 2 && w.AllOf(kClassKatakana) && w.beforeClass != kClassKatakana;
    case ConstraintWord::Hiragana:
        return w.runes >= 2 && w.AllOf(kClassHiragana) && w.beforeClass != kClassHiragana && w.beforeClass != kClassKanji;
    case ConstraintWord::HiraganaPart:
        return w.runes >= 2 && w.AllOf(kClassHiragana);
    case ConstraintWord::Kanji:
        return w.AllOf(kClassKanji) && w.beforeClass != kClassKanji && FindHonorificPrefix(w.before) == -1;
    case ConstraintWord::EndsInDe:
        return w.runes >= 2 && source.ends_with("で");
    case ConstraintWord::OStem:
        return source.starts_with("お") && w.runes >= 3 &&
               NameClassOf(source.substr(source.size() - std::string_view("い").size())) == kClassHiragana &&
               !dict::InClass(HDTRANS_CLASS("word.greeting-o"), source);
    case ConstraintWord::EndsInKu:
        return w.runes >= 2 && source.ends_with("く");
    case ConstraintWord::IruForm:
        return dict::InClass(HDTRANS_CLASS("word.iru-form"), source);
    case ConstraintWord::SuruCausative: {
        if (!source.ends_with("させ")) return false;
        const std::string_view stem = source.substr(0, source.size() - std::string_view("させ").size());
        if (stem.ends_with("を")) return true;
        if (stem.empty()) return false;
        const text::Rune last = DecodeLastRune(stem);
        const std::string_view lead = stem.substr(0, stem.size() - last.size);
        return !Has(stem, "を") && text::IsKanji(last.cp) && !lead.empty() && text::IsKanji(DecodeLastRune(lead).cp);
    }
    case ConstraintWord::TeVerbWord:
        return source.ends_with("て") && dict::InClass(HDTRANS_CLASS("word.te-verb-word"), source);
    case ConstraintWord::TeVerbStem:
        return (w.after.starts_with("て") || w.after.starts_with("って")) && dict::InClass(HDTRANS_CLASS("word.te-verb-stem"), source);
    case ConstraintWord::LiarRetort:
        return source.ends_with("け") && dict::InClass(HDTRANS_CLASS("word.liar-retort"), source);
    case ConstraintWord::KansaiNegative:
        return dict::InClass(HDTRANS_CLASS("copula.kansai-negative"), source);
    case ConstraintWord::Source:
    case ConstraintWord::EndsInSource:
        return false;
    }
    return false;
}

constexpr std::size_t kWordKinds = static_cast<std::size_t>(ConstraintWord::Any) + 1;
constexpr uint32_t KindBit(ConstraintWord word) { return uint32_t{1} << static_cast<unsigned>(word); }

// The kinds of word that source, which starts query, is: a bit for each.
uint32_t KindsOf(std::string_view source, std::string_view query, std::string_view before, int beforeClass, const dict::KeySet* cued) {
    WordShape w{source, before, From(query, static_cast<long>(source.size())), beforeClass};
    for (std::string_view t = source; !t.empty(); w.runes++) {
        const std::string_view c = FirstChar(t);
        w.classes |= 1u << NameClassOf(c);
        t.remove_prefix(c.size());
    }
    return [&]<std::size_t... kKind>(std::index_sequence<kKind...>) {
        return ((OfKind<static_cast<ConstraintWord>(kKind)>(w, cued) ? KindBit(static_cast<ConstraintWord>(kKind)) : 0) | ...);
    }(std::make_index_sequence<kWordKinds>{});
}

// Whether s starts with くん and what follows the honorific of a name: a particle, the copula, a mark or nothing. An adjective in
// く takes no ん there; くんない, くんなる, くんねえ and the んとこ of のところ go on from it (高くんない, 近くんとこ).
bool KunOfName(std::string_view s) {
    constexpr std::string_view kKun = "くん";
    if (!s.starts_with(kKun)) return false;
    s.remove_prefix(kKun.size());
    if (s.empty() || NameClassOf(FirstChar(s)) == kClassOther) return true;
    return !s.starts_with("とこ") && (dict::StartsWithMember(HDTRANS_CLASS("particle.after-name"), s) > 0 ||
                                    dict::StartsWithMember(HDTRANS_CLASS("follower.after-kun"), s) > 0);
}

// Whether adjacent, the character right before a word, is a numeral.
bool AfterNumeral(std::string_view adjacent) {
    return !adjacent.empty() && kNumerals.find(text::DecodeRune(adjacent).cp) != std::u32string_view::npos;
}

// Whether s starts with a numeral and has 前 within eight characters, before any break.
bool NumeralAgo(std::string_view s) {
    for (int n = 0; n < 9 && !s.empty(); n++) {
        const text::Rune r = text::DecodeRune(s);
        if (n == 0 && kNumerals.find(r.cp) == std::u32string_view::npos) return false;
        if (r.cp == U'前') return n > 0;
        if (kQuantityBreaks.find(r.cp) != std::u32string_view::npos) return false;
        s.remove_prefix(r.size);
    }
    return false;
}

// Whether one of the last three characters of s is a numeral.
bool EndsInQuantity(std::string_view s) {
    for (int n = 0; n < 3 && !s.empty(); n++) {
        const text::Rune r = DecodeLastRune(s);
        if (kNumerals.find(r.cp) != std::u32string_view::npos) return true;
        s.remove_suffix(r.size);
    }
    return false;
}

// Whether s ends in a count of time or age, a numeral with or without a unit after it (２時, 四十歳, 40), or in a point of time
// (正午). 十分 alone is the adverb.
bool EndsInPassedCount(std::string_view s) {
    if (dict::EndsWithMember(HDTRANS_CLASS("noun.passed-time"), s) > 0) return true;
    const std::string_view number = s.substr(0, s.size() - dict::EndsWithMember(HDTRANS_CLASS("noun.passed-unit"), s));
    if (number.empty()) return false;
    const text::Rune last = DecodeLastRune(number);
    if (kNumerals.find(last.cp) == std::u32string_view::npos) return false;
    if (last.cp != U'十' || !s.ends_with("十分")) return true;
    const std::string_view lead = number.substr(0, number.size() - last.size);
    return lead.ends_with("時") || EndsInQuantity(LastChar(lead));
}

bool StartsWithLetter(std::string_view s) { return !s.empty() && text::IsLetter(text::DecodeRune(s).cp); }

// Whether one of follows, |-separated, starts after. One that ends in $ is all of after; one that ends in _ has no letter behind
// it, where more says whether one stands behind the end of after; one that starts with ! and starts after keeps the ones behind it
// out (!ますます|ます).
bool StartsWithFollow(std::string_view after, std::string_view follows, bool more) {
    while (!follows.empty()) {
        const std::size_t bar = follows.find('|');
        std::string_view follow = follows.substr(0, bar);
        if (follow.size() > 1 && follow.front() == '!') {
            if (after.starts_with(follow.substr(1))) return false;
        } else if (follow.ends_with("_")) {
            follow.remove_suffix(1);
            if (after.starts_with(follow) && !(after.size() > follow.size() ? StartsWithLetter(after.substr(follow.size())) : more)) return true;
        } else if (follow.ends_with("$") ? after == follow.substr(0, follow.size() - 1) : after.starts_with(follow)) {
            return true;
        }
        follows.remove_prefix(bar == std::string_view::npos ? follows.size() : bar + 1);
    }
    return false;
}

// Whether the word before the last させ or をさせ of source is a noun of the list (失望させ, 味見をさせ; not 動転させ).
bool CausativeOfNoun(const std::vector<dict::Candidate>& list, std::string_view source) {
    std::string_view stem = source.substr(0, source.size() - std::string_view("させ").size());
    if (stem.ends_with("を")) stem.remove_suffix(std::string_view("を").size());
    return std::any_of(list.begin(), list.end(), [&](const dict::Candidate& c) {
        return c.source == stem && c.codes != nullptr && c.codes->part.Tag() == 'N';
    });
}

bool StartsWithAny(std::string_view s, std::span<const std::string_view> list) {
    return std::any_of(list.begin(), list.end(), [s](std::string_view p) { return s.starts_with(p); });
}

// Whether the text before a word ends in a て form, or in the は, ちゃ or じゃ of one (ending.te-topic).
bool EndsInTeForm(std::string_view preceding) {
    return preceding.ends_with("て") || preceding.ends_with("で") || dict::EndsWithMember(HDTRANS_CLASS("ending.te-topic"), preceding) > 0;
}

// Whether s is what may follow the だけ of いただけ: a member of copula.after-dake, or no letter
// (いただけだ, いただけなんです, いただけ〜).
bool DakeEnds(std::string_view s) {
    return s.empty() || !text::IsLetter(text::DecodeRune(s).cp) || dict::StartsWithMember(HDTRANS_CLASS("copula.after-dake"), s) > 0;
}

// The token before a word followed by the head of the word's own token, built when a rule first reads it: few rules
// read it, and the head of a long token is long.
class Lead {
  public:
    Lead(std::string_view before, std::string_view head) : before_(before), head_(head) {}
    std::string_view Text() {
        if (!built_) {
            text_.assign(before_);
            text_ += head_;
            built_ = true;
        }
        return text_;
    }
    // Text().ends_with(end), read from the two parts.
    bool EndsWith(std::string_view end) const {
        if (end.size() <= head_.size()) return head_.ends_with(end);
        return end.ends_with(head_) && before_.ends_with(end.substr(0, end.size() - head_.size()));
    }

  private:
    std::string_view before_, head_;
    std::string text_;
    bool built_ = false;
};

// Whether the context of rule holds for the word source of the candidates list: after is
// the text after it, before the character before it in its token, previous the character
// before it past spaces and token ends, adjacent the character right before it (in its
// token or the token before), preceding the text right before it (its token's head, else
// the token before), lead the token before and the head.
bool ContextFits(const ConstraintRule& rule, const std::vector<dict::Candidate>& list, std::string_view source,
                 std::string_view after, bool more, std::string_view before, std::string_view previous,
                 std::string_view adjacent, std::string_view preceding, Lead& lead) {
    const auto exclamation = [&] {
        return previous == "！" || previous == "？" || previous == "!" || previous == "?" ||
               (previous == "っ" && (lead.EndsWith("！っ") || lead.EndsWith("!っ")));
    };
    switch (rule.context) {
    case ConstraintContext::Honorific:
    case ConstraintContext::FamiliarHonorific:
        return HonorificAt(after, rule.context == ConstraintContext::FamiliarHonorific) &&
               (rule.word != ConstraintWord::Hiragana || HiraganaHonorificAt(after)) &&
               std::none_of(list.begin(), list.end(), [&](const dict::Candidate& c) { return c.source.size() > source.size(); });
    case ConstraintContext::AfterKatakana:
        return NameClassOf(before) == kClassKatakana;
    case ConstraintContext::AfterMask:
        return !previous.empty() && kMasks.find(text::DecodeRune(previous).cp) != std::u32string_view::npos;
    case ConstraintContext::AfterExclamation:
        return exclamation() && !StartsWithAny(after, kDrawls);
    case ConstraintContext::AfterPause:
        return (exclamation() || previous == "、" || previous == "…" || previous == "‥" || previous == ",") &&
               dict::StartsWithMember(HDTRANS_CLASS("noun.quoted"), after) > 0;
    case ConstraintContext::BeforeNumeralAgo:
        return NumeralAgo(after);
    case ConstraintContext::AfterVerbEnding:
        return (preceding.ends_with("た") || preceding.ends_with("だ") || preceding.ends_with("る")) &&
               !preceding.ends_with("まだ");
    case ConstraintContext::AfterDemonstrative:
        return preceding.ends_with("この") || preceding.ends_with("その") || preceding.ends_with("あの");
    case ConstraintContext::BeforeNaru:
        return after.starts_with("なる") && !after.starts_with("なるべく") && !after.starts_with("なるほど");
    case ConstraintContext::BeforeAgaru:
        return after.starts_with("上が");
    case ConstraintContext::AfterTeBeforeTa:
        return after.starts_with("た") && EndsInTeForm(preceding);
    case ConstraintContext::AfterTeBeforeDake:
        return (preceding.ends_with("て") || preceding.ends_with("で")) && after.starts_with("け") &&
               DakeEnds(after.substr(std::string_view("け").size()));
    case ConstraintContext::BeforeDake:
        return after.starts_with("け") && DakeEnds(after.substr(std::string_view("け").size()));
    case ConstraintContext::BeforeKe:
        return after.starts_with("け");
    case ConstraintContext::AfterWordBeforeTe:
        // The word before may be Korean already and spaced off (ソワソワ written 안절부절 by the sound stage).
        return after.starts_with("て") &&
               (NameClassOf(adjacent) != kClassOther || HangulText(adjacent) || adjacent == " ");
    case ConstraintContext::BeforeRa:
        return after.starts_with("ら");
    case ConstraintContext::AfterWordBeforeNegative: {
        static constexpr std::string_view kNegative[] = {"ない", "なかっ", "なく", "なけれ", "ません"};
        return StartsWithAny(after, kNegative) && NameClassOf(adjacent) != kClassOther;
    }
    case ConstraintContext::BeforeYasui: {
        static constexpr std::string_view kYasui[] = {"やすい", "やすく", "やすかっ", "やすけれ", "やすさ", "やすそ"};
        const std::string tail = source.ends_with("や") ? std::string("や") + std::string(after) : std::string(after);
        return StartsWithAny(tail, kYasui);
    }
    case ConstraintContext::BeforeKaNegative: {
        if (!after.starts_with("か")) return false;
        // Not the か of an adjective's past or of から, かけ (楽しかった, 話しかける), nor the か of a
        // question that goes on (話しかもしれない, 話しかどうか, 話しかと, 話しかって, 話しかしら, 話しかい？,
        // 話しかな); the negative after しか starts right there (しかない, しかいない, しかしない).
        const std::string_view tail = after.substr(std::string_view("か").size());
        if (const char32_t next = text::DecodeRune(tail).cp;
            std::u32string_view(U"っろれけらたもと").find(next) != std::u32string_view::npos) {
            return false;
        }
        static constexpr std::string_view kQuestion[] = {"どう", "って", "しら"};
        if (StartsWithAny(tail, kQuestion)) return false;
        static constexpr std::string_view kStartsNegative[] = {"ない", "なく", "なかっ"};
        if (tail.starts_with("な") && !StartsWithAny(tail, kStartsNegative)) return false;
        static constexpr std::string_view kIruNegative[] = {"いな", "いま"};
        if (tail.starts_with("い") && !StartsWithAny(tail, kIruNegative)) return false;
        // Every reading of the word is a noun (話し, 達し), no adjective or verb stem (おかし).
        if (!std::all_of(list.begin(), list.end(), [&](const dict::Candidate& c) {
                return c.source != source || c.codes == nullptr || c.codes->part.Tag() == 'N' || c.codes->part.Tag() == 'I';
            })) {
            return false;
        }
        const std::string_view shorter = source.substr(0, source.size() - DecodeLastRune(source).size);
        if (std::none_of(list.begin(), list.end(), [&](const dict::Candidate& c) { return c.source == shorter && c.codes != nullptr; })) {
            return false;
        }
        static constexpr std::string_view kStops[] = {"。", "、", "！", "？", "!", "?", "」", "』", "…"};
        std::string_view clause = after.substr(std::string_view("か").size());
        for (const std::string_view stop : kStops) clause = clause.substr(0, clause.find(stop));
        static constexpr std::string_view kNegative[] = {"ない", "なかっ", "なく", "なけれ", "ません", "ず"};
        return std::any_of(std::begin(kNegative), std::end(kNegative),
                           [&](std::string_view n) { return clause.find(n) != std::string_view::npos; });
    }
    case ConstraintContext::BeforeTarasu: {
        static constexpr std::string_view kTarasu[] = {"たらさ", "たらし", "たらす", "たらせ", "たらそ"};
        return StartsWithAny(after, kTarasu);
    }
    case ConstraintContext::BeforeShiTsuWord: {
        static constexpr std::string_view kShiTsu[] = {"っかり", "っかと", "っくり", "っとり"};
        return StartsWithAny(after, kShiTsu);
    }
    case ConstraintContext::NotBeforeIi:
    case ConstraintContext::NotBeforeIiPredicate: {
        if (after.empty()) return false;
        const char32_t next = text::DecodeRune(after).cp;
        if (std::u32string_view(U"いぃー～〜っッ").find(next) == std::u32string_view::npos) return true;
        if (rule.context == ConstraintContext::NotBeforeIi) return false;
        // The attributive before a noun (もういい子, もうよい人).
        const int noun = NameClassOf(FirstChar(after.substr(FirstChar(after).size())));
        return noun == kClassKanji || noun == kClassKatakana;
    }
    case ConstraintContext::BeforeAitsu:
        return after.starts_with("いつ") && !after.starts_with("いつつ");
    case ConstraintContext::BeforeMarude: {
        // Not the conjecture or the polite form after はまる (はまるでしょう, はまるです).
        static constexpr std::string_view kMarude[] = {"るで", "るっきり", "るきり", "るごと"};
        static constexpr std::string_view kCopula[] = {"るでしょ", "るです"};
        return StartsWithAny(after, kMarude) && !StartsWithAny(after, kCopula);
    }
    case ConstraintContext::BeforeDesu: {
        // Not the formal noun 事 with で (という事です), which the reading of the clause before it
        // decides.
        if (!after.starts_with("す") || source.ends_with("事で")) return false;
        const std::string_view tail = after.substr(std::string_view("す").size());
        if (tail.empty()) return true;
        static constexpr std::string_view kNotKa[] = {"かさ", "かし", "かっ", "かす"};
        if (tail.starts_with("か")) return !StartsWithAny(tail, kNotKa);
        const char32_t next = text::DecodeRune(tail).cp;
        return std::u32string_view(U"ねよ。、！？!?…‥」』").find(next) != std::u32string_view::npos;
    }
    case ConstraintContext::BeforeMieru: {
        if (!after.starts_with("え")) return false;
        const std::string_view tail = after.substr(std::string_view("え").size());
        return !tail.empty() && std::u32string_view(U"たるてなまず").find(text::DecodeRune(tail).cp) != std::u32string_view::npos;
    }
    case ConstraintContext::BeforeRassharu:
        return after.starts_with("らっしゃ");
    case ConstraintContext::AfterNumeral:
        return AfterNumeral(adjacent);
    case ConstraintContext::AfterNumeralBeforeKurai:
        return AfterNumeral(adjacent) && (after.starts_with("くらい") || after.starts_with("ぐらい"));
    case ConstraintContext::AfterCountBeforeKanji: {
        if (after.empty() || NameClassOf(FirstChar(after)) != kClassKanji ||
            kNumerals.find(text::DecodeRune(after).cp) != std::u32string_view::npos) {
            return false;
        }
        const std::string_view counter = LastChar(lead.Text());
        if (counter.empty() || NameClassOf(counter) != kClassKanji) return false;
        const std::string_view number = LastChar(lead.Text().substr(0, lead.Text().size() - counter.size()));
        return !number.empty() && kNumerals.find(text::DecodeRune(number).cp) != std::u32string_view::npos;
    }
    case ConstraintContext::NameAfterNumeral:
        return AfterNumeral(adjacent) && std::all_of(list.begin(), list.end(), [&](const dict::Candidate& c) {
                   return c.source != source || c.codes == nullptr || (c.user != nullptr && c.user->nameLayer);
               }) &&
               std::any_of(list.begin(), list.end(), [&](const dict::Candidate& c) {
                   return c.source.size() < source.size() && source.starts_with(c.source) && c.codes != nullptr &&
                          c.codes->gram.HasCode("Ct");
               });
    case ConstraintContext::TeruAfterStem:  // and Worker::NotAfterNoun, in ApplyConstraints
        return after.starts_with("る");
    case ConstraintContext::CounterCutsWord:  // and Worker::CounterCutsWord, in ApplyConstraints
        return AfterNumeral(adjacent);
    case ConstraintContext::BeforeTopicTte:  // and Worker::TeAspectAt, in ApplyConstraints
        return after.starts_with("って") && adjacent != "を";
    case ConstraintContext::BeforeKunOfName:
        return KunOfName(after);
    case ConstraintContext::NotAfterPassedCount:
        return !EndsInPassedCount(lead.Text());
    case ConstraintContext::PassedTimeBeforeNoun: {
        const int next = NameClassOf(FirstChar(after));
        return (next == kClassKanji || next == kClassKatakana) && EndsInPassedCount(lead.Text()) &&
               dict::EndsWithMember(HDTRANS_CLASS("noun.age-unit"), lead.Text()) == 0;
    }
    case ConstraintContext::NotBeforeListed:
        return !StartsWithFollow(after, rule.follows, more);
    case ConstraintContext::PassedCountBeforeListed:
        if (!EndsInPassedCount(lead.Text())) return false;
        [[fallthrough]];
    case ConstraintContext::BeforeListed:
    case ConstraintContext::BeforeListedOrAfterObject:
    case ConstraintContext::AfterNounBeforeListed:  // and Worker::NotAfterNoun, in ApplyConstraints
        // も marks what comes out (誰もでなんだ), but for a noun in kana that ends in it (こども).
        if (rule.context == ConstraintContext::AfterNounBeforeListed && lead.Text().ends_with("も") && lead.Text().size() > std::string_view("も").size() &&
            text::IsKanji(text::DecodeRune(LastChar(lead.Text().substr(0, lead.Text().size() - std::string_view("も").size()))).cp)) {
            return false;
        }
        if (StartsWithFollow(after, rule.follows, more)) return true;
        if (rule.context == ConstraintContext::BeforeListedOrAfterObject) {
            const std::size_t wo = preceding.rfind("を");
            if (wo == std::string_view::npos) return false;
            const std::string_view tail = preceding.substr(wo);
            for (const std::string_view stop : {"が", "は", "と", "て", "、"}) {
                if (tail.find(stop) != std::string_view::npos) return false;
            }
            return true;
        }
        return false;
    case ConstraintContext::BeforeNasai:
        return after.starts_with("なさい");
    case ConstraintContext::BeforeCopula:
        return DakeEnds(after);
    case ConstraintContext::BeforeCopulaPredicate: {
        if (after.starts_with("だけ")) return false;
        for (const std::string_view c : {"だ", "です", "でし", "じゃ", "でしょ"}) {
            if (after.starts_with(c)) return true;
        }
        // な before the noun it describes (相変わらずな人). A ね or よ right after the adverb may only mark a
        // pause (早速ね　君に), and the chunk ends before the mark that would tell.
        if (after.starts_with("な")) {
            const std::string_view rest = after.substr(std::string_view("な").size());
            return !rest.empty() && (NameClassOf(FirstChar(rest)) == kClassKanji || NameClassOf(FirstChar(rest)) == kClassKatakana);
        }
        return false;
    }
    case ConstraintContext::NotCommonSense:
        // An adnominal before it makes it the word too (大きな樹, 一本の樹; spec LEX-5175).
        return dict::StartsWithMember(HDTRANS_CLASS("name.common-after"), after) == 0 && !HonorificAt(after, false) &&
               (dict::EndsWithMember(HDTRANS_CLASS("name.word-before"), lead.Text()) == 0 ||
                dict::EndsWithMember(HDTRANS_CLASS("name.word-before-not"), lead.Text()) > 0);
    case ConstraintContext::CutsFunctionWord: {
        for (std::size_t k = FirstChar(source).size(); k < source.size(); k += FirstChar(source.substr(k)).size()) {
            if (!CutsFunctionWord(source, k, after)) continue;
            if (dict::StartsWithMember(HDTRANS_CLASS("segment.function-word"), source) > 0) return false;
            const std::string_view head = source.substr(0, k);
            if (dict::InClass(HDTRANS_CLASS("adverb.manner-of-saying"), head)) continue;
            // A noun is cut only after a particle that a word stands before (降る|とこ|んな; not わたし|かしら, だいこん|など),
            // and not after an attributive な, which takes the noun (どんなとこ|のまま).
            const bool noun = std::any_of(list.begin(), list.end(), [&](const dict::Candidate& c) {
                return c.codes != nullptr && c.source == source && c.codes->part.TagIn("NI");
            });
            const bool afterWord = !lead.Text().empty() && !lead.Text().ends_with("な") && text::IsLetter(text::DecodeRune(LastChar(lead.Text())).cp);
            if (noun && !(afterWord && dict::InClass(HDTRANS_CLASS("particle.before-function-word"), head))) continue;
            if (std::any_of(list.begin(), list.end(), [&](const dict::Candidate& c) { return c.codes != nullptr && c.source == head; })) return true;
        }
        return false;
    }
    case ConstraintContext::NotAfterNoun:  // Worker::NotAfterNoun, which looks the word before up
    case ConstraintContext::ParticleSplit:  // Worker::ParticleSplit, which looks the longer word up
        return false;
    case ConstraintContext::BeforeHiragana:
        return NameClassOf(FirstChar(after)) == kClassHiragana;
    case ConstraintContext::BeforeChan:
        return source.ends_with("ち") && after.starts_with("ゃん") && !after.starts_with("ゃんと");
    case ConstraintContext::BeforeRai:
        return after.starts_with("らい");
    case ConstraintContext::BeforeShii: {
        static constexpr std::string_view kShii[] = {"しい", "しく", "しかっ"};
        return StartsWithAny(after, kShii) || (after.starts_with("しき") && !after.starts_with("しきり") && !after.starts_with("しきた"));
    }
    case ConstraintContext::AfterPredicate:
        return std::any_of(std::begin(kPredicateEnds), std::end(kPredicateEnds),
                           [&](std::string_view e) { return lead.EndsWith(e); });
    case ConstraintContext::NotAfterQuantity:
        return !EndsInQuantity(lead.Text());
    case ConstraintContext::BeforeIru:
        return IruAfterTopic(after);
    case ConstraintContext::AfterSmallTsu:
        return preceding.ends_with("っ") || preceding.ends_with("ッ");
    case ConstraintContext::AfterTeNotAdjective:
        return EndsInTeForm(preceding) && dict::StartsWithMember(HDTRANS_CLASS("follower.ita"), after) == 0;
    case ConstraintContext::AfterTe:
        return preceding.ends_with("て") || preceding.ends_with("で");
    case ConstraintContext::AfterTeForm:
        return EndsInTeForm(preceding);
    case ConstraintContext::NotBeforeNoun: {
        const int next = NameClassOf(FirstChar(after));
        return next != kClassKanji && next != kClassKatakana;
    }
    case ConstraintContext::BeforeStem: {
        const int next = NameClassOf(FirstChar(after));
        const int last = NameClassOf(before);
        if (last == kClassKanji || last == kClassKatakana) return false;
        return (next == kClassKanji ||
                (next == kClassHiragana && dict::StartsWithMember(HDTRANS_CLASS("follower.noun-not-stem"), after) == 0 &&
                 dict::StartsWithMember(HDTRANS_CLASS("follower.stem"), after) == 0 &&
                 dict::StartsWithMember(HDTRANS_CLASS("particle.case-before-stem"), after) == 0)) &&
               dict::StartsWithMember(HDTRANS_CLASS("suffix.continuative"), after) == 0;
    }
    case ConstraintContext::BeforeSuruForm:
        return SuruFormAfterShi(after);
    case ConstraintContext::BeforeContinuativeOnly: {
        if (dict::StartsWithMember(HDTRANS_CLASS("follower.continuative-only"), after) == 0) return false;
        bool noun = false, verb = false;
        for (const dict::Candidate& c : list) {
            if (c.codes == nullptr) continue;
            const dict::PartCode& p = c.codes->part;
            if (c.source == source) {
                if ((p.Tag() != 'N' && p.Tag() != 'I') || p.ClassDigit() != '1' || p.At(2) != '1' || NameSense(*c.codes)) return false;
                noun = true;
            } else if (!verb && p.Tag() == 'M' && p.ClassDigit() == '4' && c.source.size() < source.size() && source.starts_with(c.source)) {
                const int kind = p.At(3) - '0';
                verb = kind != 7 && kind >= 0 && Conjugation(kind, 10).size() == source.size() - c.source.size() &&
                       source.ends_with(Conjugation(kind, 10));
            }
        }
        return noun && verb;
    }
    case ConstraintContext::BeforeAru:
        // A noun fused with で (歳で), not a particle in で (まである).
        return dict::StartsWithMember(HDTRANS_CLASS("aru.after-de"), after) > 0 &&
               std::none_of(list.begin(), list.end(), [&](const dict::Candidate& c) {
                   return c.source == source && c.codes != nullptr && c.codes->part.Tag() != 'N';
               });
    case ConstraintContext::OpeningKotode:
        return (previous.empty() || previous == "…" || previous == "‥" || StartsWithAny(previous, kOpeningBrackets)) &&
               (after.starts_with("うことで、") || after.starts_with("うことで，"));
    case ConstraintContext::NounSlot: {
        if (after.starts_with("よう") || after.starts_with("させ") || after.starts_with("され")) return false;
        if (dict::StartsWithMember(HDTRANS_CLASS("follower.noun-not-stem"), after) > 0) return true;
        const int next = NameClassOf(FirstChar(after));
        return (dict::StartsWithMember(HDTRANS_CLASS("follower.stem"), after) > 0 ||
                (next != kClassHiragana && next != kClassKanji)) &&
               dict::StartsWithMember(HDTRANS_CLASS("particle.case-before-stem"), adjacent) == 0;
    }
    case ConstraintContext::Detached:
        return adjacent.empty() || adjacent == " " || adjacent == "　" || adjacent == ":" || adjacent == "：" ||
               kQuantityBreaks.find(text::DecodeRune(adjacent).cp) != std::u32string_view::npos;
    case ConstraintContext::LineOpening:
    case ConstraintContext::Elsewhere:
        return ((previous.empty() || StartsWithAny(previous, kOpeningBrackets)) &&
                (after.starts_with("、") || after.starts_with("，") || after.starts_with(","))) ==
               (rule.context == ConstraintContext::LineOpening);
    }
    return false;
}

// The person reading of the name layer for the katakana word source that replaces its
// senses same, or null when one of them is a person or sounds like the kana.
const dict::Record* PersonReading(const dict::Snapshot& snapshot, const std::vector<dict::Candidate>& list,
                                  const std::vector<std::size_t>& same, std::string_view source,
                                  std::vector<dict::Record>& records) {
    if (std::any_of(same.begin(), same.end(),
                    [&](std::size_t k) { return PersonSense(*list[k].codes) || list[k].user != nullptr; })) {
        return nullptr;
    }
    const std::string reading = text::FromKana(source, text::Preset::Fan);
    if (reading.empty() ||
        std::any_of(same.begin(), same.end(), [&](std::size_t k) { return text::SameSound(list[k].target, reading); })) {
        return nullptr;
    }
    records = snapshot.NameRecords(source);
    for (const dict::Record& r : records) {
        if (r.codes != nullptr && r.codes->sem.HasPrefix("QPN") && text::SameSound(r.target, reading)) return &r;
    }
    return nullptr;
}

// Whether target, a name reading of the kanji word source of two kanji or more that also has
// a sense of no name or place among same, is a Korean word rather than a reading: the Korean
// of such a sense (太陽 태양), or a word that starts with the Sino-Korean reading of the
// first two kanji (情報屋 정보제공자). A name of no such word reads as it is (摩耶 마야).
bool TranslatedName(const std::vector<dict::Candidate>& list, const std::vector<std::size_t>& same,
                    std::string_view source, std::string_view target) {
    if (text::RuneCount(source) < 2) return false;
    bool word = false;
    for (const std::size_t k : same) {
        const dict::Codes& c = *list[k].codes;
        if (NameSense(c) || c.sem.HasCode("QCT") || c.sem.HasCode("VPl")) continue;
        if (list[k].target == target) return true;
        word = true;
    }
    if (!word) return false;
    std::string sino;
    for (int n = 0; n < 2; n++) {
        const text::Rune r = text::DecodeRune(source);
        const std::optional<char32_t> written = dict::Written(r.cp);
        if (!written) return false;
        text::AppendRune(sino, *written);
        source.remove_prefix(r.size);
    }
    return target.starts_with(sino);
}

// The name sense among same that replaces the others, or same.end() when there is none or
// a person noun, a verb or adjective as long as source, or (beside places) another sense
// than a place is among the candidates.
std::vector<std::size_t>::const_iterator NameAmong(const ConstraintRule& rule, const std::vector<dict::Candidate>& list,
                                                    const std::vector<std::size_t>& same, std::string_view source,
                                                    std::string_view after) {
    auto codes = [&](std::size_t k) -> const dict::Codes& { return *list[k].codes; };
    const auto name = std::find_if(same.begin(), same.end(), [&](std::size_t k) {
        return NameSense(codes(k)) && list[k].user == nullptr && HangulText(list[k].target) &&
               !TranslatedName(list, same, source, list[k].target);
    });
    const bool blocked =
        std::any_of(list.begin(), list.end(), [&](const dict::Candidate& c) { return PredicateBlocks(c, source, after); }) ||
        std::any_of(same.begin(), same.end(), [&](std::size_t k) {
            return (PersonNoun(codes(k)) && !NameSense(codes(k))) || list[k].user != nullptr;
        }) ||
        std::all_of(same.begin(), same.end(), [&](std::size_t k) { return NameSense(codes(k)); }) ||
        (rule.reject == ConstraintReject::NonNameBesidePlace && !std::all_of(same.begin(), same.end(), [&](std::size_t k) {
             return NameSense(codes(k)) || codes(k).sem.HasCode("QCT") || codes(k).sem.HasCode("QNN");
         }));
    return blocked ? same.end() : name;
}


// Whether a predicate as long as a word goes on inflecting after it: hiragana follows that
// starts no particle (but さ, which also inflects: 許さん), copula or self-introduction, and
// for an adjectival noun no honorific (朧な, 許さん; but 朧です, 朧は, 朧ちゃん).
bool InflectsAfter(std::string_view after, bool adjectival) {
    if (NameClassOf(FirstChar(after)) != kClassHiragana) return false;
    if (adjectival && dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), after) > 0) return false;
    if (dict::StartsWithMember(HDTRANS_CLASS("name.introduction-copula"), after) > 0) return false;
    for (const std::string_view p : dict::ClassMembers(HDTRANS_CLASS("particle.after-name"))) {
        if (p != "さ" && after.starts_with(p)) return false;
    }
    return !after.starts_with("だ") && !after.starts_with("って");
}

// Whether a and b spell one name but for the initial of the first syllable (기리시마 키리시마,
// 가가 카가), the convention of a word-initial kana; not 오이 오오이 or 이라고 이라코.
bool SpellingVariant(std::string_view a, std::string_view b) {
    if (a == b) return true;
    if (a.empty() || b.empty() || !text::SameSound(a, b)) return false;
    return a.substr(text::DecodeRune(a).size) == b.substr(text::DecodeRune(b).size);
}

// Whether three kanji or more follow and no word or name of two characters, title or honorific starts in the first
// eight: one kanji before them is a part of a compound (光 in 光衝招撃), where a surname has a given name or a title after it.
bool InOpaqueCompound(const dict::Snapshot& snapshot, std::string_view after) {
    int run = 0;
    for (std::string_view rest = after; run < 8 && NameClassOf(FirstChar(rest)) == kClassKanji; run++) {
        const std::size_t one = FirstChar(rest).size();
        const std::vector<std::size_t> names = snapshot.PersonKeysAt(rest);
        if (snapshot.WordAt(rest) > one || (!names.empty() && names.back() > one) ||
            (run > 0 && dict::StartsWithMember(HDTRANS_CLASS("honorific.name"), rest) > 0)) {
            return false;
        }
        rest.remove_prefix(one);
    }
    return run >= 3;
}

struct CuedReading {
    const dict::Codes* codes = nullptr;
    std::string_view target;
    int id = 0;
};

// The name a cue gives the word source (ConstraintReject::NonCuedName); none when a person
// noun that is no name, a user entry or a verb or adjective that inflects past the word reads it.
CuedReading CuedName(const dict::Snapshot& snapshot, const std::vector<dict::Candidate>& list,
                     const std::vector<std::size_t>& same, std::string_view source, std::string_view after,
                     std::vector<dict::Record>& records) {
    const bool blocked =
        std::any_of(list.begin(), list.end(), [&](const dict::Candidate& c) {
            return c.codes != nullptr && AnyOf("478", c.codes->part.ClassDigit()) &&
                   (c.source.size() > source.size() ||
                    (c.source.size() == source.size() && InflectsAfter(after, c.codes->part.ClassDigit() == '8')));
        }) ||
        (text::RuneCount(source) == 1 && AllOfClass(source, kClassKanji) && InOpaqueCompound(snapshot, after)) ||
        // Nor in a longer kanji word that starts with it (光子 미츠코 beside 光ちゃん; spec LEX-5175).
        std::any_of(list.begin(), list.end(), [&](const dict::Candidate& c) {
            return c.codes != nullptr && c.source.size() > source.size() && c.source.starts_with(source) &&
                   text::IsKanji(text::DecodeRune(c.source.substr(source.size())).cp);
        }) ||
        std::any_of(same.begin(), same.end(), [&](std::size_t k) {
            return (PersonNoun(*list[k].codes) && !NameSense(*list[k].codes)) || (list[k].user != nullptr && !list[k].user->nameLayer);
        });
    if (blocked) return {};
    const bool kana = AllOfClass(source, kClassKatakana) || AllOfClass(source, kClassHiragana);
    const std::string reading = kana ? text::FromKana(source, text::Preset::Fan) : std::string();
    records = snapshot.NameRecords(source);
    // A kana word the dictionary already reads as a person, as one of the name's own spellings
    // or by its sound (エル 엘, フラン 프랑), is read that way, also where another meaning comes
    // first (さくら 벚꽃, 사쿠라); the cue replaces only words of another meaning (アヤメ 붓꽃, アリ 개미).
    if (kana) {
        if (same.empty()) return {};
        const auto own = std::find_if(same.begin(), same.end(), [&](std::size_t k) {
            // An animal is no person here: アリ 개미 is the word the cue replaces, not the name.
            return (PersonSense(*list[k].codes) && !list[k].codes->sem.HasCodeIn("QAA", "QAH") && list[k].user == nullptr) ||
                   text::SameSound(list[k].target, reading) ||
                   std::any_of(records.begin(), records.end(), [&](const dict::Record& r) {
                       return r.codes != nullptr && r.codes->sem.HasPrefix("QPN") && r.target == list[k].target;
                   });
        });
        if (own == same.begin()) return {};
        if (own != same.end()) return {list[*own].codes->asPlain, list[*own].target, list[*own].id};
    }
    const auto fits = [&](const dict::Codes* codes, std::string_view target) {
        // A person row whose codes put VHn first (海江田 카이에다 VHnQPN) is a person sense too.
        return codes != nullptr && (codes->sem.HasPrefix("QPN") || codes->sem.HasCode("QPN")) && !TranslatedName(list, same, source, target) &&
               (kana ? text::SameSound(target, reading) : text::JapaneseSpelling(target));
    };
    // A person sense among the candidates comes first (佐渡 사도); then a person reading of the name
    // layer that sounds like the dictionary's first place name of the key (大井 오오이, 暁
    // 아카츠키). A word the dictionary reads first as a place that no person reading sounds like
    // reads as that proper noun already (鳥海 초카이, 富山 도야마).
    CuedReading found;
    for (const std::size_t k : same) {
        if (fits(list[k].codes, list[k].target)) {
            found = {list[k].codes->asPlain, list[k].target, list[k].id};
            break;
        }
    }
    std::string_view place;
    bool placeFirst = false;
    bool firstRecord = true;
    for (const dict::Candidate& c : snapshot.RetrieveRecords(source, dict::LookupMode::General)) {
        if (c.codes == nullptr || c.source != source) continue;
        const bool named = c.codes->sem.HasCode("QCT") || c.codes->sem.HasCode("QNN");
        if (firstRecord) placeFirst = named;
        firstRecord = false;
        if (named) {
            place = c.target;
            break;
        }
    }
    if (found.codes == nullptr && !place.empty()) {
        for (const dict::Record& r : records) {
            if (fits(r.codes, r.target) && text::SameSound(r.target, place)) {
                found = {r.codes->asPlain, r.target, r.id};
                break;
            }
        }
    }
    if (found.codes == nullptr && !placeFirst) {
        for (const dict::Record& r : records) {
            if (fits(r.codes, r.target)) {
                found = {r.codes->asPlain, r.target, r.id};
                break;
            }
        }
    }
    // A name the default candidate already writes, or writes with another initial of its first
    // syllable, is left as the dictionary spells it (「天龍」 텐류, 霧島 기리시마), but for a name
    // before a class, which takes the name's codes (長門型 나가토급).
    if (found.codes == nullptr) return found;
    std::size_t first = same.front();
    for (const std::size_t k : same) {
        if (list[k].codes->sem.HasCode("XXX")) {
            first = k;
            break;
        }
    }
    if (SpellingVariant(list[first].target, found.target)) {
        if (dict::StartsWithMember(HDTRANS_CLASS("name.class-after"), after) == 0) return {};
        found.target = list[first].target;
    }
    return found;
}

}  // namespace

std::span<const ConstraintRule> ConstraintRules() { return kRules; }

// The places where a member of segment.function-word may start.
static const dict::PairFilter& FunctionWords() {
    static const dict::PairFilter filter = [] {
        dict::PairFilter f;
        for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("segment.function-word"))) f.Add(m);
        return f;
    }();
    return filter;
}

bool BeforeFunctionWord(std::string_view after) {
    return FunctionWords().May(after) && dict::StartsWithMember(HDTRANS_CLASS("segment.function-word"), after) > 0 &&
           dict::StartsWithMember(HDTRANS_CLASS("segment.function-word-not"), after) == 0;
}

bool CutsFunctionWord(std::string_view text, std::size_t from, std::string_view after) {
    // No member is longer than kLongest, so a tail that long is not cut, nor is one of a character that is no kana.
    constexpr std::size_t kLongest = 24, kKana = 3;
    const std::string_view tail = text.substr(from);
    if (after.size() < kKana || tail.size() < kKana || tail.size() >= kLongest || tail[0] != '\xE3') return false;
    if (tail.size() > kKana && !FunctionWords().May(tail)) return false;
    char buffer[2 * kLongest];
    const std::size_t more = std::min(after.size(), kLongest);
    std::copy(tail.begin(), tail.end(), buffer);
    std::copy(after.begin(), after.begin() + static_cast<std::ptrdiff_t>(more), buffer + tail.size());
    const std::string_view query(buffer, tail.size() + more);
    if (!FunctionWords().May(query)) return false;
    return dict::StartsWithMember(HDTRANS_CLASS("segment.function-word"), query) > tail.size() && BeforeFunctionWord(query);
}

bool SuruFormAfterShi(std::string_view after) {
    // した, but not たくさん: the past ends there or a particle or mark follows it.
    if (after.starts_with("たくさん")) return false;
    if (after.starts_with("た") && !after.starts_with("たく")) {
        const std::string_view rest = after.substr(std::string_view("た").size());
        const char32_t next = rest.empty() ? 0 : text::DecodeRune(rest).cp;
        return next == 0 || !(next >= U'ぁ' && next <= U'ゖ') || std::u32string_view(U"のんよねかっけしわぞぜ").find(next) != std::u32string_view::npos;
    }
    return dict::StartsWithMember(HDTRANS_CLASS("suru.tail"), after) > 0;
}

bool Worker::NotAfterNoun(std::string_view head) {
    if (head.empty()) return false;
    const std::string_view last = LastChar(head);
    // The nominalizer ん takes it too (行くんちゃう 가는 거 아니야).
    if (last == "ん") return false;
    if (last == "て" || last == "で" || last == "っ" || last == "ッ") return true;
    // The longest dictionary word of up to eight characters with a kanji or a katakana that ends
    // where head ends, by its first sense as the dictionary orders them (嘘 거짓말, 見 보다, バレ 들키다).
    std::size_t start = head.size();
    for (int k = 0; k < 8 && start > 0; k++) start -= LastChar(head.substr(0, start)).size();
    for (std::string_view word = head.substr(start); !word.empty(); word.remove_prefix(FirstChar(word).size())) {
        if (!HasKanji(word) && NameClassOf(FirstChar(word)) != kClassKatakana) continue;
        for (const dict::Candidate& c : snapshot.GetWordInfo(word, dict::LookupMode::General, {}).list) {
            if (c.source == word && c.codes != nullptr) return c.codes->part.TagIn("MHG");
        }
    }
    // A word in kana alone ends in a verb stem as often (汗かい, 荒れ); a kanji or a katakana word
    // the dictionary lacks is a noun.
    return NameClassOf(last) != kClassKatakana && !text::IsKanji(text::DecodeRune(last).cp);
}

bool Worker::TeStemBefore(std::string_view head) {
    if (!NotAfterNoun(head)) return false;
    // A continuative ends in a kanji or an i- or e-row kana; a particle (日が, 彼女は) ends no stem, and a っ or
    // the つ an old spelling writes for it may close a verb the dictionary lacks (過疎っ, 待つ).
    const std::string_view last = LastChar(head);
    if (text::IsKanji(text::DecodeRune(last).cp)) return true;
    if (std::u32string_view(U"がはもをにへとでやのよねかなさ").find(text::DecodeRune(last).cp) != std::u32string_view::npos) return false;
    return std::u32string_view(U"いきぎしじちぢにひびぴみりえけげせぜてでねへべぺめれ").find(text::DecodeRune(last).cp) != std::u32string_view::npos;
}

bool Worker::AfterNoun(std::string_view lead) {
    if (lead.empty()) return false;
    const std::string_view last = LastChar(lead);
    if (last == "ん") return true;
    // The longest dictionary word of up to eight characters with a kanji or a katakana that ends where lead
    // ends, by any of its senses (外 밖 beside the stem of 外す, 事故, 手の平, 付き; not 早く).
    std::size_t start = lead.size();
    for (int k = 0; k < 8 && start > 0; k++) start -= LastChar(lead.substr(0, start)).size();
    for (std::string_view word = lead.substr(start); !word.empty(); word.remove_prefix(FirstChar(word).size())) {
        if (!HasKanji(word) && NameClassOf(FirstChar(word)) != kClassKatakana) continue;
        bool found = false;
        for (const dict::Candidate& c : snapshot.RetrieveRecords(word, dict::LookupMode::General)) {
            if (c.source != word || c.codes == nullptr) continue;
            if (c.codes->part.TagIn("NI")) return true;
            found = true;
        }
        if (found) return false;
    }
    // A kanji or katakana word the dictionary lacks is a noun; kana after a particle or an adverb is not.
    return NameClassOf(last) == kClassKatakana || text::IsKanji(text::DecodeRune(last).cp);
}

bool Worker::TeAspectAt(std::string_view rest) {
    const std::string_view i = FirstChar(rest);
    const std::size_t start = i == "い" ? i.size() : 0;
    const std::size_t member = dict::StartsWithMember(HDTRANS_CLASS("contraction.te-iru"), rest.substr(start));
    if (member == 0) return false;
    // Not a longer kana word that starts there (たしか, いろいろ).
    const std::size_t aspect = start + member;
    std::size_t end = 0;
    for (int k = 0; k < 6 && end < rest.size(); k++) end += FirstChar(rest.substr(end)).size();
    for (; end > aspect; end -= LastChar(rest.substr(0, end)).size()) {
        const std::string_view word = rest.substr(0, end);
        if (!AllOfClass(word, kClassHiragana)) continue;
        for (const dict::Candidate& c : snapshot.RetrieveRecords(word, dict::LookupMode::General)) {
            if (c.source == word) return false;
        }
    }
    return true;
}

bool Worker::ParticleSplit(std::string_view head, std::string_view source, std::string_view query,
                           const std::vector<dict::Candidate>& list) {
    if (head.empty() || text::RuneCount(source) < 2 || !AllOfClass(source, kClassHiragana)) return false;
    const std::string_view last = LastChar(head);
    // A long mark draws out a sound (あーーはは), no noun.
    if (last == "ー" || (!text::IsKanji(text::DecodeRune(last).cp) && NameClassOf(last) != kClassKatakana)) return false;
    const std::string_view lead = FirstChar(source);
    if (!dict::InClass(HDTRANS_CLASS("particle.split-lead"), lead)) return false;
    const std::string_view rest = query.substr(lead.size());
    // Only a noun: a source that is also a particle or another part (には, にも, 見にくい) stays; one that is
    // also an adjective stem only where an ending of it (kana.adjective-ending) follows (先輩にくすっと: none after にく).
    const std::string_view next = FirstChar(query.substr(source.size()));
    for (const dict::Candidate& c : list) {
        if (c.source != source || c.codes == nullptr || c.codes->part.ClassDigit() == '1') continue;
        if (c.codes->part.ClassDigit() == '7' && !next.empty() && !dict::InClass(HDTRANS_CLASS("kana.adjective-ending"), next)) {
            continue;
        }
        return false;
    }
    const std::size_t inside = source.size() - lead.size();
    std::size_t end = 0;
    for (int k = 0; k < 6 && end < rest.size(); k++) end += FirstChar(rest.substr(end)).size();
    for (; end > inside; end -= LastChar(rest.substr(0, end)).size()) {
        const std::string_view word = rest.substr(0, end);
        if (text::RuneCount(word) < 2 || !AllOfClass(word, kClassHiragana)) continue;
        for (const dict::Candidate& c : snapshot.RetrieveRecords(word, dict::LookupMode::General)) {
            if (c.source == word && c.codes != nullptr && c.codes->part.ClassDigit() == '1') return true;
        }
    }
    return false;
}

bool Worker::CounterCutsWord(std::string_view source, std::string_view query, const std::vector<dict::Candidate>& list) {
    if (text::RuneCount(source) < 2 || !AllOfClass(source, kClassKanji)) return false;
    std::size_t counter = 0;
    for (const dict::Candidate& c : list) {
        if (c.codes == nullptr || !c.codes->gram.HasCode("Ct")) continue;
        if (c.source == source) return false;  // a counter word itself (三日月 stays)
        if (c.source.size() < source.size() && source.starts_with(c.source)) counter = std::max(counter, c.source.size());
    }
    if (counter == 0) return false;
    const std::string_view rest = query.substr(counter);
    // A noun the count makes a Sino-Korean compound with keeps the word the dictionary reads (4人家族 4인가족).
    if (dict::StartsWithMember(HDTRANS_CLASS("noun.count-compound"), rest) > 0) return false;
    const std::size_t inside = text::RuneCount(source.substr(counter));
    for (const dict::Candidate& c : snapshot.GetWordInfo(rest.substr(0, std::min<std::size_t>(rest.size(), 24)), dict::LookupMode::General, lookupContext).list) {
        if (c.codes == nullptr || (c.user != nullptr && c.user->nameLayer) || c.codes->part.ClassDigit() != '1') continue;
        if (rest.starts_with(c.source) && text::RuneCount(c.source) > inside && AllOfClass(c.source, kClassKanji)) return true;
    }
    return false;
}

// Whether a member of segment.function-word may start inside one of the sources of list, which start query.
static bool HoldsFunctionWord(std::string_view query, const std::vector<dict::Candidate>& list) {
    std::size_t longest = 0;
    for (const dict::Candidate& c : list) longest = std::max(longest, c.source.size());
    longest = std::min(longest, query.size());
    for (std::size_t k = FirstChar(query).size(); k < longest; k += FirstChar(query.substr(k)).size()) {
        if (query[k] == '\xE3' && FunctionWords().May(query.substr(k))) return true;
    }
    return false;
}

// Rules as a bit for each in table order.
using RuleSet = std::array<uint64_t, (std::size(kRules) + 63) / 64>;

static constexpr void Add(RuleSet& to, const RuleSet& rules) {
    for (std::size_t w = 0; w < to.size(); w++) to[w] |= rules[w];
}

// The rules by the word they apply to: those of each kind of word, and those of a source by a slot of its last character
// (and its size, for the word that is the source), which few sources share.
struct RuleIndex {
    static constexpr std::size_t kSlots = 256;
    std::array<RuleSet, kWordKinds> kinds{};
    std::array<RuleSet, kSlots> sources{}, endings{};

    static constexpr std::size_t Ending(std::string_view s) {
        const auto low = [&](std::size_t back) { return static_cast<std::size_t>(static_cast<unsigned char>(s[s.size() - back])) & 63; };
        return s.size() < 2 ? 0 : (low(2) << 6 | low(1)) % kSlots;
    }
    static constexpr std::size_t Source(std::string_view s) { return (Ending(s) + s.size() * 37) % kSlots; }

    constexpr RuleIndex() {
        for (std::size_t r = 0; r < std::size(kRules); r++) {
            const ConstraintRule& rule = kRules[r];
            RuleSet& set = rule.word == ConstraintWord::Source         ? sources[Source(rule.source)]
                           : rule.word == ConstraintWord::EndsInSource ? endings[Ending(rule.source)]
                                                                       : kinds[static_cast<std::size_t>(rule.word)];
            set[r / 64] |= uint64_t{1} << (r % 64);
        }
    }
};
static constexpr RuleIndex kRuleIndex{};
// Ending reads two bytes, which a longer word has in common with the source it ends in.
static_assert(std::ranges::all_of(kRules, [](const ConstraintRule& r) { return r.word != ConstraintWord::EndsInSource || r.source.size() >= 2; }));

// The rules whose context is one of contexts.
static constexpr RuleSet RulesOf(std::initializer_list<ConstraintContext> contexts) {
    RuleSet set{};
    for (std::size_t r = 0; r < std::size(kRules); r++) {
        for (const ConstraintContext c : contexts) {
            if (kRules[r].context == c) set[r / 64] |= uint64_t{1} << (r % 64);
        }
    }
    return set;
}

// Text path, mode 0. For each rule and each source of the candidates that the rule's word
// and context fit, the rejected candidates leave the list; a name made from a person
// reading takes the place of the first of them.
void Worker::ApplyConstraints(dict::Candidates& found, std::string_view query) {
    const std::string_view surface = transformSurface;
    if (!EndsSurface(query)) return;
    const std::string_view head = surface.substr(0, surface.size() - query.size());
    const std::string_view before = LastChar(head);
    std::string_view previous = LastChar(TrimRunes(head, " 　"));
    for (int j = current - 1; previous.empty() && j >= 0; j--) {
        const std::string_view t = TrimRunes(Tok(j).text, " 　");
        if (!t.empty()) previous = LastChar(t);
        else if (Tok(j).text.empty()) break;
    }
    if (previous.empty()) previous = settings.before;
    // The text after the query, in the tokens that follow when the query ends its token.
    std::string following;
    for (int j = current + 1; j < TokenCount() && following.size() < 32; j++) following += Tok(j).text;
    const std::string_view preceding = !head.empty() || current <= 0 ? head : Tok(current - 1).text;
    const std::string_view adjacent = !head.empty() ? before : LastChar(current > 0 ? preceding : settings.before);
    Lead lead(current > 0 ? Tok(current - 1).text : std::string_view(), head);
    std::vector<dict::Candidate>& list = found.list;
    const int beforeClass = NameClassOf(before);
    // Whether a letter stands behind the query, which ends its token: of the tokens that follow, or of the line past a space.
    const bool goesOn = following.empty() ? settings.blankAhead : StartsWithLetter(following);
    // The kinds of word of each candidate, 0 for one no rule applies to, and the rules that apply to some candidate by
    // its word. The rules only take sources from the list: a name they put in it has the source of the candidates it
    // replaces.
    std::vector<uint32_t>& kinds = constraintKinds_;
    kinds.clear();
    RuleSet rules{};
    uint32_t anyKind = 0;
    // A くん after a source of the list, which is read no farther than that.
    std::size_t reach = 0;
    for (std::size_t i = 0; i < list.size(); i++) {
        const std::string_view source = list[i].source;
        reach = std::max(reach, source.size());
        if (source.empty() || list[i].codes == nullptr) {
            kinds.push_back(0);
        } else if (i > 0 && kinds[i - 1] != 0 && list[i - 1].source == source) {
            kinds.push_back(kinds[i - 1]);
        } else {
            kinds.push_back(KindsOf(source, query, before, beforeClass, lookupContext.cued));
            anyKind |= kinds.back();
            Add(rules, kRuleIndex.sources[RuleIndex::Source(source)]);
            Add(rules, kRuleIndex.endings[RuleIndex::Ending(source)]);
        }
    }
    for (; anyKind != 0; anyKind &= anyKind - 1) Add(rules, kRuleIndex.kinds[static_cast<std::size_t>(std::countr_zero(anyKind))]);
    const auto drop = [&](const RuleSet& set) {
        for (std::size_t w = 0; w < rules.size(); w++) rules[w] &= ~set[w];
    };
    static constexpr RuleSet kBeforeKun = RulesOf({ConstraintContext::BeforeKunOfName});
    if (query.substr(0, reach + std::string_view("くん").size()).find("くん") == std::string_view::npos && !following.starts_with("くん")) {
        drop(kBeforeKun);
    }
    static constexpr RuleSet kAfterNumeral = RulesOf({ConstraintContext::AfterNumeral, ConstraintContext::AfterNumeralBeforeKurai,
                                                      ConstraintContext::NameAfterNumeral, ConstraintContext::CounterCutsWord});
    if (!AfterNumeral(adjacent)) drop(kAfterNumeral);
    for (std::size_t w = 0; w < rules.size(); w++) for (uint64_t bits = rules[w]; bits != 0; bits &= bits - 1) {
        const ConstraintRule& rule = kRules[w * 64 + static_cast<std::size_t>(std::countr_zero(bits))];
        // Every candidate source is a prefix of the query.
        if (rule.word == ConstraintWord::Source && !query.starts_with(rule.source)) continue;
        if (rule.context == ConstraintContext::CutsFunctionWord && !HoldsFunctionWord(query, list)) continue;
        std::size_t i = 0;
        while (i < list.size()) {
            const std::string_view source = list[i].source;
            if (kinds[i] == 0 || !(rule.word == ConstraintWord::Source         ? source == rule.source
                                   : rule.word == ConstraintWord::EndsInSource ? source.ends_with(rule.source)
                                                                               : (kinds[i] & KindBit(rule.word)) != 0)) {
                i++;
                continue;
            }
            // Most words with a kanji have no なんだ after them.
            if (rule.reject == ConstraintReject::ActionVerbs &&
                !(query.size() > source.size() ? query.substr(source.size()) : std::string_view(following)).starts_with(rule.follows)) {
                i++;
                continue;
            }
            const bool first = std::none_of(list.begin(), list.begin() + static_cast<std::ptrdiff_t>(i),
                                            [&](const dict::Candidate& c) { return c.source == source; });
            const std::string_view after = query.size() > source.size() ? From(query, static_cast<long>(source.size()))
                                                                         : std::string_view(following);
            // Whether a letter stands behind the end of after.
            const bool more = query.size() > source.size() ? goesOn : settings.blankAhead;
            if (!first ||
                (rule.word == ConstraintWord::SuruCausative && !CausativeOfNoun(list, source)) ||
                (rule.context == ConstraintContext::NotAfterNoun       ? !NotAfterNoun(head)
                 : rule.context == ConstraintContext::ParticleSplit    ? !ParticleSplit(head, source, query, list)
                 : rule.context == ConstraintContext::TeruAfterStem
                     ? !ContextFits(rule, list, source, after, more, before, previous, adjacent, preceding, lead) ||
                           !TeStemBefore(head)
                 : rule.context == ConstraintContext::CounterCutsWord
                     ? !ContextFits(rule, list, source, after, more, before, previous, adjacent, preceding, lead) ||
                           !CounterCutsWord(source, query, list)
                 : rule.context == ConstraintContext::BeforeTopicTte
                     ? !ContextFits(rule, list, source, after, more, before, previous, adjacent, preceding, lead) ||
                           TeAspectAt(after.substr(std::string_view("って").size()))
                 : rule.context == ConstraintContext::AfterNounBeforeListed
                     ? !ContextFits(rule, list, source, after, more, before, previous, adjacent, preceding, lead) ||
                           !AfterNoun(lead.Text())
                 : !ContextFits(rule, list, source, after, more, before, previous, adjacent, preceding, lead))) {
                i++;
                continue;
            }
            std::vector<std::size_t> same;
            for (std::size_t k = i; k < list.size(); k++) {
                if (list[k].source == source && list[k].codes != nullptr) same.push_back(k);
            }
            std::vector<std::size_t> rejected;
            const dict::Codes* nameCodes = nullptr;
            std::string_view nameTarget;
            std::string sounded;
            int nameId = 0;
            std::vector<dict::Record> records;
            switch (rule.reject) {
            case ConstraintReject::NonPerson:
                if (rule.word == ConstraintWord::Hiragana) {
                    if (std::none_of(same.begin(), same.end(), [&](std::size_t k) {
                            return list[k].codes->part.Tag() == 'H';
                        })) {
                        break;
                    }
                    const bool verb = std::any_of(list.begin(), list.end(), [&](const dict::Candidate& c) {
                        if (c.codes == nullptr || c.codes->part.Tag() != 'M' || c.codes->partText.size() < 4 ||
                            c.source.size() < source.size()) {
                            return false;
                        }
                        int branch = 0, length = 0;
                        return AnalyseVerbTail(c.source, c.codes->partText[3], query.substr(c.source.size()), branch, length) &&
                               length > 0;
                    });
                    if (verb) break;
                }
                if (const dict::Record* r = PersonReading(snapshot, list, same, source, records)) {
                    nameCodes = r->codes->asPlain, nameTarget = r->target, nameId = r->id;
                    rejected = same;
                }
                break;
            case ConstraintReject::NonName:
            case ConstraintReject::NonNameBesidePlace:
                if (const auto name = NameAmong(rule, list, same, source, after); name != same.end()) {
                    nameCodes = list[*name].codes->asPlain, nameTarget = list[*name].target, nameId = list[*name].id;
                    rejected = same;
                } else if (rule.reject == ConstraintReject::NonName) {
                    // No name sense among the candidates: the name layer's person reading of
                    // the word (千里ちゃん 치사토짱, not 천리), unless a person noun, a user
                    // entry or a verb or adjective as long reads it, or the word is a site, company or office
                    // (アルファ社様 알파사, not 알파 야시로; spec LEX-5260).
                    const bool blocked =
                        dict::EndsWithMember(HDTRANS_CLASS("noun.organization"), source) > 0 ||
                        std::any_of(list.begin(), list.end(), [&](const dict::Candidate& c) { return PredicateBlocks(c, source, after); }) ||
                        std::any_of(same.begin(), same.end(), [&](std::size_t k) {
                            return PersonNoun(*list[k].codes) || PersonSense(*list[k].codes) || list[k].user != nullptr;
                        });
                    if (blocked) break;
                    records = snapshot.NameRecords(source);
                    for (const dict::Record& r : records) {
                        if (r.codes == nullptr || !r.codes->sem.HasCode("QPN") || !HangulText(r.target) ||
                            TranslatedName(list, same, source, r.target)) {
                            continue;
                        }
                        nameCodes = r.codes->asPlain, nameTarget = r.target, nameId = r.id;
                        rejected = same;
                        break;
                    }
                }
                break;
            case ConstraintReject::NonCuedName:
                if (const CuedReading name = CuedName(snapshot, list, same, source, after, records); name.codes != nullptr) {
                    nameCodes = name.codes, nameTarget = name.target, nameId = name.id;
                    rejected = same;
                }
                break;
            case ConstraintReject::Pronoun:
                for (const std::size_t k : same) {
                    const dict::PartCode p = list[k].codes->part;
                    if (p.Tag() == 'N' && p.ClassDigit() == '1' && p.Sub() == '2') rejected.push_back(k);
                }
                if (rejected.size() == same.size()) rejected.clear();
                break;
            case ConstraintReject::NonAdverb:
                for (const std::size_t k : same) {
                    if (list[k].codes->part.Tag() != 'E') rejected.push_back(k);
                }
                if (rejected.size() == same.size()) rejected.clear();
                break;
            case ConstraintReject::Adverb:
                for (const std::size_t k : same) {
                    if (list[k].codes->part.Tag() == 'E') rejected.push_back(k);
                }
                if (rejected.size() == same.size()) rejected.clear();
                break;
            case ConstraintReject::AdverbBesideAdjectivalNoun: {
                // Every adverb sense goes when one of them is the adverbial form in 이 or 히 of the
                // adjectival noun's Korean (변함없이 of 변함%B4@; 충분히 of 충분%A1@, and 十分's 10분 with it;
                // not 처음 beside 처음%..@, which takes the copula as a noun).
                bool derivedAdverb = false;
                for (const std::size_t k : same) {
                    if (list[k].codes->part.ClassDigit() != '3') continue;
                    const bool derived = std::any_of(same.begin(), same.end(), [&](std::size_t j) {
                        if (list[j].codes->part.ClassDigit() != '8') return false;
                        const std::string_view stem = std::string_view(list[j].target).substr(0, list[j].target.find_first_of("%$&"));
                        const std::string_view adverb = list[k].target;
                        return !stem.empty() && adverb.size() > stem.size() && adverb.starts_with(stem) &&
                               (adverb.ends_with("이") || adverb.ends_with("히"));
                    });
                    derivedAdverb = derivedAdverb || derived;
                }
                for (const std::size_t k : same) {
                    if (derivedAdverb && list[k].codes->part.ClassDigit() == '3') rejected.push_back(k);
                }
                if (rejected.size() == same.size()) rejected.clear();
                break;
            }
            case ConstraintReject::OtherTargets:
                for (const std::size_t k : same) {
                    if (list[k].target != rule.target) rejected.push_back(k);
                }
                if (rejected.size() == same.size()) rejected.clear();
                break;
            case ConstraintReject::Target:
                for (const std::size_t k : same) {
                    if (list[k].target == rule.target) rejected.push_back(k);
                }
                if (rejected.size() == same.size()) rejected.clear();
                break;
            case ConstraintReject::Word: {
                // Only when a shorter source can take the word's place; otherwise every
                // sense would go and the rule would cancel itself.
                const bool shorter = std::any_of(list.begin(), list.end(), [&](const dict::Candidate& c) {
                    return c.source.size() < source.size() && source.starts_with(c.source);
                });
                if (shorter) rejected = same;
                break;
            }
            case ConstraintReject::Verbs:
            case ConstraintReject::ActionVerbs: {
                if (rule.reject == ConstraintReject::ActionVerbs && (source.ends_with("すぎ") || source.ends_with("過ぎ"))) break;  // 使いすぎなんだ
                auto verb = [&](std::size_t k) {
                    const dict::Codes& codes = *list[k].codes;
                    return codes.part.Tag() == 'M' && (rule.reject == ConstraintReject::Verbs || codes.part.ClassDigit() == '4');
                };
                if (std::all_of(same.begin(), same.end(), verb)) break;
                for (std::size_t k = 0; k < list.size(); k++) {
                    if (list[k].codes != nullptr && verb(k) && source.starts_with(list[k].source)) rejected.push_back(k);
                }
                break;
            }
            case ConstraintReject::AllVerbs:
                for (const std::size_t k : same) {
                    if (list[k].codes != nullptr && list[k].codes->part.Tag() == 'M') rejected.push_back(k);
                }
                break;
            case ConstraintReject::AdjectiveForName: {
                for (const std::size_t k : same) {
                    if (list[k].codes->part.Tag() == 'H') rejected.push_back(k);
                }
                if (rejected.empty() ||
                    std::any_of(same.begin(), same.end(), [&](std::size_t k) { return list[k].user != nullptr; })) {
                    break;
                }
                // The name takes the place of every sense, so that a cut inside it does not win (ひ|ろく|ん of ひろくん).
                if (const auto person = std::find_if(same.begin(), same.end(),
                                                     [&](std::size_t k) { return NameSense(*list[k].codes); });
                    person != same.end()) {
                    nameCodes = list[*person].codes->asPlain, nameTarget = list[*person].target, nameId = list[*person].id;
                    rejected = same;
                    break;
                }
                // None among the candidates: the name layer's, else the sound of the kana (うざくん 우자 군).
                if (HasKanji(source)) {
                    records = snapshot.NameRecords(source);
                    for (const dict::Record& r : records) {
                        if (r.codes == nullptr || !r.codes->sem.HasPrefix("QPN") || !HangulText(r.target)) continue;
                        nameCodes = r.codes->asPlain, nameTarget = r.target, nameId = r.id;
                        break;
                    }
                } else if (const dict::Record* r = PersonReading(snapshot, list, same, source, records)) {
                    nameCodes = r->codes->asPlain, nameTarget = r->target, nameId = r->id;
                } else if (const dict::Codes* given = GivenNameCodes(snapshot); given != nullptr) {
                    sounded = text::FromKana(source, text::Preset::FanShort, true);
                    if (!sounded.empty()) nameCodes = given, nameTarget = sounded;
                }
                break;
            }
            case ConstraintReject::NonVerbs: {
                auto verb = [&](std::size_t k) { return list[k].codes->part.Tag() == 'M'; };
                if (std::none_of(same.begin(), same.end(), verb)) break;
                for (const std::size_t k : same) {
                    if (!verb(k)) rejected.push_back(k);
                }
                break;
            }
            case ConstraintReject::NonQuote:
                for (const std::size_t k : same) {
                    const std::string_view t = list[k].target;
                    if (!Has(t, "라고") && !Has(t, "다고") && !Has(t, "라는") && !Has(t, "다는")) rejected.push_back(k);
                }
                if (rejected.size() == same.size()) rejected.clear();
                break;
            }
            if (rejected.empty()) {
                i++;
                continue;
            }
            const uint32_t kindsHere = kinds[i];
            for (auto k = rejected.rbegin(); k != rejected.rend(); ++k) {
                list.erase(list.begin() + static_cast<std::ptrdiff_t>(*k));
                kinds.erase(kinds.begin() + static_cast<std::ptrdiff_t>(*k));
            }
            found.count -= static_cast<int>(rejected.size());
            if (nameCodes == nullptr) continue;  // list[i] is the next source now
            if (arena.namesUsed == arena.names.size()) arena.names.emplace_back();
            std::vector<dict::UserEntry>& kept = arena.names[arena.namesUsed++];
            kept.clear();
            dict::UserEntry& e = kept.emplace_back();
            e.key.assign(source);
            e.target.assign(nameTarget);
            e.codes = nameCodes;
            e.file = -2;
            e.line = nameId;
            e.name = true;
            // A name the くん shows, or a cue shows in place of the word (くるみは), stands inside a kana run too, where a row
            // of the name layer does not (KanaBounded).
            e.nameLayer = rule.reject != ConstraintReject::AdjectiveForName &&
                          !(rule.reject == ConstraintReject::NonCuedName && AllOfClass(source, kClassHiragana));
            dict::Candidate name;
            name.source = e.key;
            name.target = e.target;
            name.codes = e.codes;
            name.user = &e;
            list.insert(list.begin() + static_cast<std::ptrdiff_t>(rejected.front()), name);
            kinds.insert(kinds.begin() + static_cast<std::ptrdiff_t>(rejected.front()), kindsHere);
            found.count++;
            i++;
        }
    }
}

}  // namespace hdTrans::word
