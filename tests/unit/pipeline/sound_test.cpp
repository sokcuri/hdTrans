#include "core/pipeline/sound.h"

#include <string>

#include "core/dict/builtin.h"
#include "core/dict/snapshot.h"
#include "core/dict/tsv.h"
#include "hdtest.h"

using namespace hdTrans;
using namespace hdTrans::pipeline;

namespace {

const dict::LoadResult& SoundDictionary() {
    static const dict::LoadResult result = dict::Load({{
        0, "base.tsv",
        "key\tko\tpos\tid\n"
        "くすくす笑\t킥킥 웃\tM100\t1\n"
        "もっと\t더\tE300\t2\n"
        "まかせ\t맡기\tM100\t3\n"
        "やめ\t그만두\tM100\t4\n"
        "うるさ\t시끄럽\tH100\t5\n"
        "ちょっと\t조금\tE300\t6\n"
        "どうだ\t어때\tE300\t7\n"
        "い\t가\tM100\t8\n"
        "すご\t대단하\tH100\t9\n"
        "冷た\t차갑\tH100\t10\n"
        "とは\t(이)란\tP200\t11\n"
        "かは\t1는가는\tS561\t12\n"
        "では\t그럼\tP250\t13\n"
        "キー\t키\tN110\t14\n"
        "でも\t그렇지만\tE300\t15\n"
        "浅\t얕\tH100\t16\n"
        "おも\t무겁\tH100\t17\n"
        "おめぇ\t너\tN120\t18\n"
        "てめー\t너\tN120\t19\n"
        "てめぇ\t너\tN120\t20\n"
        "なんとなく\t왠지\tE300\t21\n"
        "かなり\t꽤\tE300\t22\n"
        "花見\t꽃놀이\tN110\t23\n"
        "おいし\t맛있\tH100\t24\n"
        "わたし\t나\tN120\t25\n"
        "とにかく\t어쨌든\tE300\t26\n"
        "いな\t아니\tE300\t27\n"
        "としてい\t(으)로 하고 있\tM100\t28\n"
        "リスク\t리스크\tN110\t29\n"
        "ついに\t마침내\tE300\t30\n"
        "ただ\t다만\tE300\t31\n"
        "歌\t노래하\tM100\t32\n"
        "うよ\t6 버릴 거야\tS5A0\t33\n"
        "べつに\t딱히\tE300\t34\n"
        "ざんねん\t유감\tN110\t35\n"
        "へそ\t배꼽\tN110\t36\n"
        "そう\t그렇게\tE300\t37\n"
        "なんでも\t뭐든\tE300\t38\n"
        "すばらし\t훌륭하\tH100\t39\n"
        "やっぱり\t역시\tE300\t40\n",
    }});
    return result;
}

struct Case {
    const char* in;
    const char* want;
};

}  // namespace

HD_TEST(pipeline_lengthen) {
    const struct {
        const char* korean;
        const char* units;
        const char* want;
    } cases[] = {
        {"하아", "vv", "하아아아"}, {"앙", "vvv", "아아아앙"}, {"꺅", "vv", "꺄아악"},
        {"앙", "~", "아~앙"},       {"하아", "!", "하앗"},     {"하아", "~", "하아~"},
        {"정말", "vv", "정말\uE00A\uE00A"},    {"쾅", "v", "콰앙"},       {"하아", "vvvvvvv", "하아아아아아아아아"},
        {"꺅", "vvvvvvvvvvvvvvvvvvvv", "꺄아아아아아아아아아아아아아아아악"},
        {"정말", "!", "정말"},      {"ok", "vv", "ok"},        {"", "v", ""},
        // Repeats write the last syllable again and let ! close it.
        {"아하하", "r", "아하하하"}, {"아하하", "rr!", "아하하하핫"}, {"후후", "r", "후후후"},
        {"아하하", "!", "아하하"},
        // A ～ that stood for the key's ー adds one ~ at the end.
        {"으음", "t", "으음~"}, {"으음", "~t", "으으~음"},
        // 'd' lets the last syllable of a word carry the lengthening.
        {"안 돼", "vvvd", "안 돼에에에"}, {"가 버려", "vv!d", "가 버려어엇"}, {"안 돼", "vvv", "안 돼\uE00A\uE00A\uE00A"},
        // 'u': a ッ that closes a drawn う writes 읏, other closing 우 stay (わおっ 와웃).
        {"하우", "!u", "하읏"}, {"하우", "v!u", "하우읏"}, {"와우", "!", "와웃"}, {"우우", "rr!u", "우우우읏"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::Lengthen(c.korean, c.units), std::string(c.want));
}

HD_TEST(pipeline_casual_danger_boundaries) {
    const struct {
        const char* tag;
        const char* in;
        const char* want;
    } cases[] = {
        {"H7N0", "坂は危ねぇ。", "坂は危ない。"},
        {"H7N0", "危ねえ坂！", "危ない坂！"},
        {"H7N0", "危ねぇ岩。", "危ない岩。"},
        {"H7N0", "危ねえぞ。", "危ないぞ。"},
        {"H7N0", "坂は危ない。", "坂は危ない。"},
        {"H7N0", "坂は危なくない。", "坂は危なくない。"},
        {"H7N0", "危なければ帰る。", "危なければ帰る。"},
        {"", "危ねぇ岩。", "危ねぇ岩。"},
        {"N110", "危ねぇ岩。", "危ねぇ岩。"},
        {"M100", "危ねぇ岩。", "危ねぇ岩。"},
        {"H7N0", "しねぇ。", "しねぇ。"},
        {"H7N0", "危ねええ岩。", "危ない岩。"},
        {"H7N0", "危ねぇに。", "危ねぇに。"},
        {"H7N0", "かてぇ岩。", "かたい岩。"},
        {"H7N0", "試合にかてえ！", "試合にかてえ！"},
        {"H7N0", "危ねぇ島。", "危ない島。"},
    };
    for (const auto& c : cases) {
        std::string tsv = "key\tko\tpos\tid\n"
                          "かた\t딱딱$AB@\tH7N0\t1\n"
                          "しな\t하지 $DH@\tH7N0\t2\n";
        if (c.tag[0] != '\0') tsv += "危な\t위험$AB@\t" + std::string(c.tag) + "\t3\n";
        const auto loaded = dict::Load({{0, "base.tsv", tsv}});
        // The N110 and M100 lines are listed for their marker family and still load.
        HD_REQUIRE(loaded.snapshot != nullptr);
        for (const dict::LoadError& e : loaded.errors) HD_REQUIRE(e.kind == dict::LoadErrorKind::MarkerClass);
        LineContext ctx;
        ctx.lookup.plain = &loaded.snapshot->TextPlain();
        HD_CHECK_EQ(internal::RewriteCasualAdjectives(c.in, ctx, *loaded.snapshot), std::string(c.want));
        HD_CHECK_EQ(internal::HoldsCasualAdjective(c.in, ctx, *loaded.snapshot), std::string(c.in) != c.want);
    }
}

HD_TEST(pipeline_sound_lexicon) {
    HD_CHECK(internal::IsSoundKey(U"ドキドキ"));
    HD_CHECK(!internal::IsSoundKey(U"ドキ"));
    HD_CHECK(!internal::IsSoundKey(U""));
    for (const internal::SoundRow& r : internal::SoundRows(U'ド')) HD_CHECK(!r.key.empty() && r.key[0] == U'ド');
    size_t prev = static_cast<size_t>(-1);
    for (const internal::SoundRow& r : internal::SoundRows(U'ア')) {
        HD_CHECK(r.key.size() <= prev);
        prev = r.key.size();
    }
    // Invalid bytes survive the character view.
    HD_CHECK_EQ(internal::EncodeText(internal::DecodeText("の\xff\xe3\x81")), std::string("の\xff\xe3\x81"));
}

// The sound stage of whole lines: sounds, elongation, stutter (U+E000 before each
// separator), grammar after a sound, words that are not sounds, the emphasis and casual
// adjective rewrites and the lead interjections.
HD_TEST(pipeline_sound) {
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty());
    const auto& snap = loaded.snapshot;
    HD_REQUIRE(snap != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &snap->TextPlain();
    const Case cases[] = {
        {"あんっ、だめぇ", "앙、안 돼"},
        {"うわ…柔らかい", "우와…柔らかい"},
        {"フキフキ", "쓱쓱"},
        {"肉がジュージューと焼ける。", "肉が지글지글 焼ける。"},
        {"ししょー、剣を見て", "스승님、剣を見て"},
        {"司書が本を運ぶ", "司書が本を運ぶ"},
        {"ししょかん", "ししょかん"},
        {"ああああん", "아아아앙"},
        // A sound gives a ー up to a word that reads the kana without it and goes on two
        // kana past it (べーつに べつに, ざーんねん ざんねん); not to one that ends one kana
        // past it before a word of its own (へーそうなんだ).
        {"べーつに", "べつに"},
        {"ざーんねん", "ざんねん"},
        {"へーそうなんだ", "へーそうなんだ"},
        // A cry that ends drawing out its vowel runs on into the next cry; words stay apart.
        {"ひぃやあっ！", "히이야앗！"},
        {"ふぁーふぁー", "후아아후아아"},
        {"やだやだ", "싫어 싫어"},
        {"やだやだっ", "싫어 싫엇"},  // the clipped last copy of a cry closes with ㅅ
        {"やだっやだっ", "싫엇 싫엇"},  // so does every clipped copy
        {"やだっ、やだっ！", "싫엇、싫엇！"},  // also across a comma
        {"いやっ、やだっ", "싫어、싫어"},  // two cries, no copies
        {"やだっ", "싫어"},  // said once
        {"やだっ、やだ", "싫어、싫어"},  // the last copy is not clipped
        // Of two keys as long, the one whose Korean draws the vowel out (ひぎぃ, not ひぎっ).
        {"ひぎぃぃぃっ！", "히기이이익！"},
        {"ひぎっ！", "히긱！"},
        {"はぁぁぁ…", "하아아아…"},
        {"いやぁぁぁ！", "싫어어어！"},
        {"うわぁー！", "우와아아！"},
        {"きゃああっ！", "꺄아악！"},
        {"やだ～～！", "싫어~！"},
        {"いくぅぅ", "가버려~"},
        // A phrase that states a past event is asked before ？; before ！ or 。 it stays.
        {"できた？", "다 됐어？"},
        {"できた！", "다 됐다！"},
        {"できた。", "다 됐다。"},
        // A ー inside an interjection may be longer; a two-syllable one in い may be
        // lengthened before it, but not before a word.
        {"わーーい！", "와아！"},
        {"はぁーい……", "네에……"},
        {"えーい！", "에잇！"},
        {"えーいくら", "えーいくら"},
        {"な、なにを", "\xEE\x80\x80" "、なにを"},
        {"だっ、だめ", "\xEE\x80\x80" "、だめ"},
        {"お…お兄ちゃん", "\xEE\x80\x80" "…お兄ちゃん"},
        {"だっ……大丈夫", "\xEE\x80\x80" "……大丈夫"},
        {"えっ……本当", "えっ……本当"},
        // A run of two or more . or ． separates as an ellipsis does; one . does not.
        {"し..しつれいします", "\xEE\x80\x80" "..しつれいします"},
        {"こ．．こんにちは", "\xEE\x80\x80" "．．こんにちは"},
        {"「わ、わ、私は……」", "「\xEE\x80\x80" "、\xEE\x80\x80" "、私は……」"},
        // A syllable said twice is a stutter even where it alone is a word (さ、 well).
        {"「さ、さ、最低」", "「\xEE\x80\x80" "、\xEE\x80\x80" "、最低」"},
        {"「さ、一緒に」", "「자、一緒に」"},
        // A dash run separates; a small vowel stutters its plain vowel; before a dash a lone
        // vowel stands alone.
        {"「ぃ―――いやぁッ」", "「\xEE\x80\x80" "―――싫엇」"},
        {"「あ――本当に」", "「あ――本当に」"},
        {"「う――痛い」", "「으――痛い」"},
        // A syllable that also stands alone stutters a word in kanji whose reading it starts,
        // after any separator; a head of one kanji is that kanji before kana. と or で that
        // opens a line is the conjunction. A lone lead of one kana stands before an ellipsis.
        {"「ま、待って」", "「\xEE\x80\x80" "、待って」"},
        {"「ま、待機中」", "「ま、待機中」"},
        {"「ま、仕方ない」", "「ま、仕方ない」"},
        {"「お……俺は」", "「\xEE\x80\x80" "……俺は」"},
        {"「む、無理」", "「\xEE\x80\x80" "、無理」"},
        {"「と、時計」", "「\xEE\x80\x80" "、時計」"},
        {"と、時計を見た", "と、時計を見た"},
        {"「さ……行こう」", "「자……行こう」"},
        {"「う、多分」", "「으、多分」"},
        {"「じゅ――う！」", "「じゅ――う！」"},
        {"「む…、むっ」", "「む…、뭇」"},
        {"「ちょ…直撃」", "「\xEE\x80\x80" "…直撃」"},
        {"「ちょ、直撃」", "「잠깐、直撃」"},
        // Before a space or laughter too, but for a conjunction and a syllable that starts the
        // reading of the kanji word after the space.
        {"ちょ 待って", "잠깐 待って"},
        {"ちょｗｗ待って", "잠깐ｗｗ待って"},
        {"ちょwhat", "ちょwhat"},
        {"さ 行こう", "자 行こう"},
        {"で 何", "で 何"},
        {"む 無理", "む 無理"},
        {"「う…美味い」", "「\xEE\x80\x80" "…美味い」"},
        // Longer pieces that each begin the next: a kana mark for each kana of the piece and
        // a rest mark for each kana of the word it does not reach.
        {"「ご、ごめ、ごめんなさい」",
         "「\xEE\x80\x80" "、\xEE\x80\x80\xEE\x80\x80\xEE\x80\x84\xEE\x80\x84\xEE\x80\x84\xEE\x80\x84" "、ごめんなさい」"},
        // で、 opening an utterance stutters; a dictionary word, a demonstrative, an answer or
        // a sound is a word of its own; a
        // pause after a word keeps the word; no stutter before a numeral.
        {"「で、でも、本当」", "「\xEE\x80\x80" "、でも、本当」"},
        {"「それで、でも、本当」", "「それで、でも、本当」"},
        {"「さ、さ、三分」", "「자、さ、三分」"},
        {"「あ、あれ、何」", "「\xEE\x80\x80" "、あれ、何」"},
        {"「は、はい、行く」", "「\xEE\x80\x80" "、はい、行く」"},
        {"「そ、そんな……嘘」", "「\xEE\x80\x80" "、そんな……嘘」"},
        // A word said again is no piece of it.
        {"「お、おのれ、おのれぇ」", "「\xEE\x80\x80" "、おのれ、おのれぇ」"},
        {"ドキドキしてきた", "두근두근してきた"},
        {"ぼーっとしてない？", "멍してない？"},
        {"くすくす笑う", "くすくす笑う"},
        {"シーンを撮る", "シーンを撮る"},
        {"パンを食べた", "パンを食べた"},
        {"あんな人", "あんな人"},
        {"まっかせてよ！", "まかせてよ！"},
        {"やーめーてよ！", "やめてよ！"},
        {"見ぃつけたぁ！", "見つけたぁ！"},
        {"うるさ～い！", "うるさい\uE00A！"},
        {"ちょーっと待って", "ちょっと待って"},
        {"どーだ！", "どうだ！"},
        {"いこー！", "いこう！"},
        {"なんだそりゃああぁあッ？", "뭐야 그거어어언？"},
        // A drawn よ after a て form at the start of the text: no character before the て.
        {"てよー", "てよ～"},
        {"でよーーー。聞いてるの？", "でよ～\uE00A\uE00A\uE00A。聞いてるの？"},
        // A lengthening that ends a phrase after a word is written ～; a drawn small vowel
        // after a て form is dropped; the lengthening of the last syllable of a phrase inside
        // a word is marked after it.
        {"まかせてー！", "まかせて～！"},
        {"まかせてぇ！", "まかせて！"},
        {"もっとー！", "もっと～！"},
        {"冷たいねー", "冷たいね～"},
        {"やーめーて！", "やめて\uE00A！"},
        // A run of three plain vowels inside a word, or of two before an adjective's い.
        {"すごおおおい！", "すごい\uE00A\uE00A\uE00A！"},
        {"うるさああい！", "うるさい\uE00A\uE00A！"},
        {"すごおい！", "すごおい！"},
        // A ー after the い that ends an adjective before a pause is written ～.
        {"すごいー！", "すごい\uE00A！"},
        // Unchanged: the casual negative ね, a lone kana, a sound.
        {"知らねー", "知らねー"},
        {"よー！", "よー！"},
        {"もっと早く", "もっと早く"},
        {"鍵が……おーいだれか", "鍵が……おーいだれか"},
        // A sound that holds the mark gives it up to a longer word read without it.
        {"べーつに", "べつに"},
        {"へーそうなんだ", "へーそうなんだ"},
        {"うーちゃん！", "うーちゃん！"},
        {"休もうっと。", "休もうっと。"},
        {"うるせぇな", "うるさいな"},
        {"すげーな", "すごいな"},
        {"冷て～！", "冷たい！"},
        {"歌おうぜぇ～。", "歌おうぜぇ～。"},
        {"届いてぇ！", "届いてぇ！"},
        // A laugh repeats its last syllable past its row (はははは, うふふふ), the closing ッ
        // giving it ㅅ; past a row whose syllable holds ッ (あっはっは, くっくっ) it is written
        // as heard, each syllable with its ㅅ. A unit of two syllables does not repeat.
        {"あっはっはっはっ", "앗핫핫핫"},
        {"アッハッハッハッ！", "앗핫핫핫！"},
        {"あっはっはっは", "앗핫핫하"},
        {"はははははっ", "하하하하핫"},
        {"くっくっくっくっ", "쿳쿳쿳쿳"},
        {"くっくっくっ", "큭큭큭"},
        {"うふふふふっ", "우후후후훗"},
        {"うふふふふっ～", "우후후후훗"},
        {"えへへへへっ", "에헤헤헤헷"},
        {"あっはっはっ", "아하하"},
        {"うふふっ", "우후훗"},
        {"ぐおおおおっ", "크오오오옷"},
        // An ABAB mimetic repeated over more than its two units is read as one run and
        // written half its Korean for each unit, with no space; a single AB unit is not.
        // A ッ that closes the run goes with it.
        {"ドキドキ", "두근두근"},
        {"ドキドキドキ", "두근두근두근"},
        {"ドキドキドキドキ", "두근두근두근두근"},
        {"ドキドキドキドキッ", "두근두근두근두근"},
        {"うずうずうず", "근질근질근질"},
        {"うずうずうずうず", "근질근질근질근질"},
        {"うずうずうずうずうず", "근질근질근질근질근질"},
        {"わくわくわく", "두근두근두근"},
        {"あんあんあん", "앙앙앙"},
        {"あんあんあんあん", "앙앙앙앙"},
        {"はあはあはあ", "하아하아하아"},
        {"はあはあはあはあ", "하아하아하아하아"},
        {"ぶーぶーぶー", "꿀꿀꿀"},
        {"がくがくがくがくっ", "후들후들후들후들"},
        {"うずうずうずらを見る。", "근질근질근질らを見る。"},
        // The first sound of a run reads on through the ッ that the next sound starts
        // from; a sound alone still ends before the ッ of the word that follows.
        {"はぎいっくしゅん", "하기잇 에취"},
        {"はぎいっ", "하기잇"},
        {"はっきりして", "はっきりして"},
        {"ぶっ飛ぶ", "ぶっ飛ぶ"},
        // A burst of breath said as one syllable is not a run of sounds.
        {"ぎゃっはっ", "걋핫"},
        {"げっほっ", "겟홋"},
        {"くっはっ", "쿳핫"},
        // Bursts of breath stand alone; in a word they stay.
        {"かはっ……", "카핫……"},
        {"「かッハ……！」", "「캇하……！」"},
        {"がはっ！", "가핫！"},
        {"「だっは！」", "「닷하！」"},
        {"げはッ……", "게핫……"},
        {"どうかはっきりして", "どうかはっきりして"},
        {"「とはっ！」", "「とはっ！」"},
        {"「ではっ……」", "「ではっ……」"},
        {"「かはっと」", "「かはっと」"},
        {"「カハッ！」", "「カハッ！」"},
        // A lone ん or small vowel between punctuation is a voice of its own.
        {"「あっ、ん、くぁっ」", "「앗、응、크앗」"},
        {"……ぅ……", "……으……"},
        {"あっ、く、うぅ", "앗、크、으으"},
        {"な ん", "な ん"},
        {"君ん家", "君ん家"},
        {"「おい、誰か！！」", "「어이、誰か！！」"},
        {"「お、おい、魅…、」", "「\xEE\x80\x80" "、어이、魅…、」"},
        {"おいおいおい", "이봐 이봐 이봐"},
        {"「おい田中」", "「어이 田中」"},
        {"「おいこら！」", "「야 이놈아！」"},
        {"ここにおいて", "ここにおいて"},
        {"ほら、見て！", "자、見て！"},
        // A lead that asks ends in its own pause, also before kana (ね？はい), and after an
        // ellipsis that opens the utterance; after words the ellipsis only pauses them.
        {"ね？はい", "그렇지?はい"},
        {"待って！…そう？", "待って！…그래？"},
        {"したい…ね？", "したい…ね？"},
        // いえ that opens an utterance before a word is the answer; 言え takes an ending.
        {"いえなんでも", "아뇨,\xEE\x80\x93 なんでも"},
        {"いえない", "いえない"},
        // かかれ that opens an utterance is the order to attack.
        {"これより突入。かかれっ！", "これより突入。덤벼라！"},
        {"準備、かかれ", "準備、かかれ"},
        {"いぇい！", "예이！"},
        {"ちょっと高い", "ちょっと高い"},
        {"これでよし。", "これでよし。"},
        {"<b>きゃあ</b>ぎゅっと", "<b>꺄아</b>꽉"},
        // A と after a pause quotes the sound with 하고; not a stutter, a filler or する.
        {"ぱさり、と落ちた", "툭、 하고 落ちた"},
        {"ふむ、と頷く", "흠、 하고 頷く"},
        {"ダンッ！　と音が", "쾅！　하고 音が"},
        {"ひぃ…と叫ぶ", "히이… 하고 叫ぶ"},
        {"ふむ、とは", "흠、とは"},
        {"やっ……と、静か", "얏……と、静か"},
        {"ぎゅっ、として", "꽉、として"},
        {"ぱさり、と、落ちた", "툭、 하고、落ちた"},
        // A と that starts a stutter after the pause is no quote (と、とと、溶ける).
        {"ひいい！？　と、とと、溶ける", "히이이！？　\xEE\x80\x80" "、\xEE\x80\x80" "、溶ける"},
        // Before a katakana word the と stays adverbial, but not between two sounds.
        {"スタスタとベッド", "성큼성큼 ベッド"},
        {"ドキドキとワクワク", "두근두근と두근두근"},
        // A doubled hiragana unit no word reads is a sound before と (とてとてと 토테토테).
        {"とてとてと歩く", "토테토테 歩く"},
        {"彼はふるふると", "彼は후루후루"},
        {"ふるふるという", "ふるふるという"},
        // A call of the sound lexicon said twice stays words (ねえねえと, not 네에네에).
        {"ねえねえと袖", "ねえねえと袖"},
        {"ほらほらと急かす", "ほらほらと急かす"},
        // In katakana it is the same word, written in hiragana for the word stage.
        {"ホラホラと急かす", "ほらほらと急かす"},
        {"ネエネエと袖", "ねえねえと袖"},
        {"メキメキと", "메키메키"},
        // A sound in ッ ends before the copula, which no verb ending starts after ッ.
        {"手応えはサクッだった", "手応えは싹둑だった"},
        {"サクッで終わる", "싹둑で終わる"},
        // と before する goes after a mimetic even where a key starts with it.
        {"トロンとしていた", "몽롱していた"},
        // A sound does not end inside the katakana word after it (するり).
        {"損をするリスク", "損をするリスク"},
        // A syllable said again straight into its word, and a vowel said again.
        {"「つつつついに」", "「\xEE\x80\x80\xEE\x80\x80\xEE\x80\x80ついに」"},
        {"「えええ怖い」", "「えええ怖い」"},
        // に after a doubled mimetic is 하게; after another sound it stays.
        {"くしゃくしゃに丸めた", "꼬깃꼬깃하게 丸めた"},
        {"ボロボロになった", "너덜너덜하게 なった"},
        {"ぐちゃぐちゃに", "엉망진창に"},
        // の between an adj mimetic and a noun is 한; before other words and after other sounds it stays.
        {"ふわふわのクッション", "푹신푹신한 クッション"},
        {"つやつやのご飯", "반들반들한 ご飯"},
        {"ボサボサの髪", "부스스한 髪"},
        {"ふわふわのまま", "푹신푹신のまま"},
        {"ガチャガチャの見出し", "달그락달그락の見出し"},
        {"ふわふわーのクッション", "푹신푹신~のクッション"},
        // A mimetic of a syllable or two and ッ before と stands right after a kanji word;
        // a long vowel there is a volitional ending.
        {"時折ぶるっと身", "時折부르르 身"},
        {"休もうっと", "休もうっと"},
        // A sound after a hiragana word: a mimetic in と or doubled, not grammar going on.
        {"ただぼーっと道", "ただ멍하니 道"},
        {"わからなくたって", "わからなくたって"},
        // A particle after the reading of brace ruby goes with its base (声がして); a sound after
        // it, or a doubled sound that starts with it, stays one.
        {"{rb}声{/rb}{rt}こえ{/rt}がして", "{rb}声{/rb}{rt}こえ{/rt}がして"},
        {"{rb}彼{/rb}{rt}かれ{/rt}はドキドキ", "{rb}彼{/rb}{rt}かれ{/rt}は두근두근"},
        {"{rb}彼{/rb}{rt}かれ{/rt}がしがしと", "{rb}彼{/rb}{rt}かれ{/rt}벅벅"},
        // Invalid UTF-8 bytes stay in place.
        {"の\xff<b>", "の\xff<b>"},
        {"\xffドキドキ\xe3", "\xff두근두근\xe3"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(Sound(c.in, ctx, *snap), std::string(c.want));
}

// A doubled hiragana unit that is a verb in the dictionary form stays words when the
// dictionary reads its kana stem by default (いくいくと 가다 가다); a stem without a
// default reading is no established kana word, and the unit is a sound (ふるふると).
HD_TEST(pipeline_sound_doubled_kana_verb) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tsem\tid\n"
                                     "い\t가\tM411\tXXX\t1\n"
                                     "い\t가\tM411\t\t2\n"
                                     "ふ\t흔들\tM418\t\t3\n"
                                     "ふ\t내리\tM418\t\t4\n"}});
    HD_REQUIRE(loaded.errors.empty());
    HD_REQUIRE(loaded.snapshot != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    HD_CHECK_EQ(Sound("いくいくと叫ぶ", ctx, *loaded.snapshot), std::string("いくいくと叫ぶ"));
    HD_CHECK_EQ(Sound("ふるふると震える", ctx, *loaded.snapshot), std::string("후루후루 震える"));
    HD_CHECK_EQ(Sound("イクイクと叫ぶ", ctx, *loaded.snapshot), std::string("いくいくと叫ぶ"));
    HD_CHECK_EQ(Sound("フルフルと震える", ctx, *loaded.snapshot), std::string("후루후루 震える"));
}

// After the conditional たら, だら or れば of a predicate an ono sound of three kana or more that ends in
// と or holds ー starts as after a hiragana word; a question word there stays.
HD_TEST(pipeline_sound_after_conditional) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "来\t오\tM41;\t1\n"
                                     "見\t보\tM417\t2\n"}});
    HD_REQUIRE(loaded.errors.empty());
    HD_REQUIRE(loaded.snapshot != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"来たらどーんと行こう", "来たら콰앙 行こう"},
        {"見ればばーんと", "見れば쾅"},
        {"見たらどうだ", "見たらどうだ"},
        {"すればどうなる", "すればどうなる"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(Sound(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

// The という that quotes a sound before a word in kanji or katakana reads as する, joined to a
// doubled mimetic and apart from other sounds, also after a key that ends in と; elsewhere
// という follows the sound with no space and takes back the と of such a key, and another verb
// is written apart.
HD_TEST(pipeline_sound_quoting_to_iu) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tgram\tid\n"
                                     "とい\t(이)라고 &AV@\tM4U0\tTuPj\t1\n"
                                     "音\t소리\tN110\t\t2\n"
                                     "うご\t움직이\tM411\t\t3\n"}});
    HD_REQUIRE(loaded.errors.empty());
    HD_REQUIRE(loaded.snapshot != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"カタカタという音", "달각달각する音"},
        {"ドォーーンという衝撃", "콰아아앙 する衝撃"},
        {"ドンという音", "쾅 する音"},
        {"カタカタという。", "달각달각という。"},
        {"カタカタというか", "달각달각というか"},
        {"カタカタというわけ", "달각달각というわけ"},
        {"ドンという。", "쾅という。"},
        {"ぼーっという音", "멍する音"},
        {"カタカタうごく", "달각달각 うごく"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(Sound(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

// A verb cut off before a dash or an ellipsis, completed when the dictionary has it.
// Masked words: rows of masked.tsv with the mask as written and a particle mark when
// the Korean ends in the mask, katakana transliterated around a mask, and masks that
// stand for no word.
HD_TEST(pipeline_write_masked) {
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty());
    const auto& snap = loaded.snapshot;
    HD_REQUIRE(snap != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &snap->TextPlain();
    const Case cases[] = {
        {"オ○ニーしてた。", "자○\uE001してた。"},
        {"ち○ちん", "자○\uE001"},
        {"ち●こが", "자●\uE001が"},
        {"お○んこ", "보○\uE001"},
        {"セッ○スしたい", "섹○\uE001したい"},
        {"セッ××スしたい", "섹××\uE001したい"},
        {"お○ぱいを", "가○\uE002を"},
        {"ア＊ルに", "애＊\uE003に"},
        {"ワ○ピース", "와○피스"},
        {"オ○ニ", "오○니"},
        // A row with nothing before its mask needs no kana there; with kana there the word
        // is transliterated.
        {"○ナニー", "자○\uE001"},
        {"ア○ナニー", "아○나니"},
        // Not masked words: no kana on both sides, × between names, a syllable that a
        // mask cuts (ポケ○ン), hiragana that no row holds.
        {"○×クイズ", "○×クイズ"},
        {"○月○日", "○月○日"},
        {"○○さん", "○○さん"},
        {"◯◯さんが来た", "◯◯さんが来た"},
        {"あの○○が", "あの○○が"},
        {"これに○をつけて", "これに○をつけて"},
        {"・りんご", "・りんご"},
        {"ナルト×サスケ", "ナルト×サスケ"},
        {"ポケ○ントレーナー", "ポケ○ントレーナー"},
        {"ヨド○シカメラ", "ヨド○シカメラ"},
        {"キー○ボタン", "キー○ボタン"},
        {"ガン○ム", "간○무"},
        {"ふ○ふ", "ふ○ふ"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::WriteMasked(c.in, ctx, *snap), std::string(c.want));

    // Every row of masked.tsv has a mask in its Japanese and Korean and a word.
    const std::string table = dict::BuiltinText("masked.tsv");
    dict::TsvReader reader(table, "//");
    int rows = 0;
    while (reader.Next()) {
        const auto& f = reader.Fields();
        if (f.empty() || f[0].empty()) continue;
        rows++;
        HD_CHECK(f.size() == 3 && f[0].find("○") != std::string_view::npos && f[1].find("○") != std::string_view::npos &&
                 !f[2].empty());
    }
    HD_CHECK(rows > 0);

    // A dictionary key that covers the masked word wins.
    const auto user = dict::Load({{0, "base.tsv", "key\tko\tpos\tid\n"}, {1, "user.tsv", "オ○ニー\t자위\n"}});
    HD_REQUIRE(user.errors.empty() && user.snapshot != nullptr);
    LineContext userCtx;
    userCtx.lookup.plain = &user.snapshot->TextPlain();
    HD_CHECK_EQ(internal::WriteMasked("オ○ニー", userCtx, *user.snapshot), std::string("オ○ニー"));
    HD_CHECK_EQ(internal::WriteMasked("オ●ニー", userCtx, *user.snapshot), std::string("자●\uE001"));
}

HD_TEST(pipeline_complete_cut_offs) {
    const auto loaded = dict::Load({{
        0, "base.tsv",
        "key\tko\tpos\tid\n"
        "待\t기다&AA@\tM434\t1\n"
        "書\t쓰&AA@\tM421\t2\n"
        "やめ\t그만두&AA@\tM437\t3\n"
        "嘘\t거짓말\tN110\t4\n",
    }});
    HD_REQUIRE(loaded.errors.empty() && loaded.snapshot != nullptr);
    LineContext ctx;
    const Case cases[] = {
        {"待っ――", "待って――"},
        {"ちょっと待っ……", "ちょっと待って……"},
        {"「待っ——」", "「待って——」"},
        {"書い・・・", "書いて・・・"},
        {"書かな……", "書かない……"},
        {"書かなきゃ……", "書かなきゃ……"},
        {"待っ。", "待っ。"},
        {"待って――", "待って――"},
        {"待つ……", "待つ……"},
        {"嘘っ……", "嘘っ……"},
        {"やめ――", "やめ――"},
        {"やめな……", "やめな……"},
        {"書い…待っ――", "書いて…待って――"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::CompleteCutOffs(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

HD_TEST(pipeline_sound_markers) {
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty());
    const auto& snap = loaded.snapshot;
    HD_REQUIRE(snap != nullptr);
    const std::string markers[] = {"ドキ"};
    LineContext ctx;
    ctx.lookup.plain = &snap->TextPlain();
    ctx.markers = markers;
    HD_CHECK_EQ(internal::WriteSounds("ドキドキ", ctx, *snap), std::string("ドキドキ"));
}

HD_TEST(pipeline_write_cries) {
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty());
    const auto& snap = loaded.snapshot;
    HD_REQUIRE(snap != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &snap->TextPlain();
    const Case cases[] = {
        // A cry the lexicon lacks, as heard, its drawn vowel kept and ッ as ㅅ.
        {"「ひぃやあああ！」", "「히이야아아아！」"},
        {"「ひぃやアアア！」", "「히이야아아아！」"},
        {"のおおおお……", "노오오오오……"},
        {"おりゃあああっ！", "오랴아아앗！"},
        {"あ、どわあああ！", "あ、도와아아아！"},
        {"いいいい！", "이이이이！"},
        // A word drawn out, a key that reaches the vowel, one vowel kana, ン and a run after a
        // closing bracket or a word stay.
        {"やめてぇぇぇ！", "やめてぇぇぇ！"},
        {"すごいいい！", "すごいいい！"},
        {"ひぃや！", "ひぃや！"},
        {"うんんんっ！", "うんんんっ！"},
        {"「手」だぁああ！", "「手」だぁああ！"},
        {"花見ああああ！", "花見ああああ！"},
        {"ひぃやあああ", "히이야아아아"},
        {"ひぃやあああね", "ひぃやあああね"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::WriteCries(c.in, ctx, *snap), std::string(c.want));
}

HD_TEST(pipeline_rewrite_emphasis) {
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty());
    const auto& snap = loaded.snapshot;
    HD_REQUIRE(snap != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &snap->TextPlain();
    const Case cases[] = {
        {"まっかせてよ！", "まかせてよ！"},
        {"やーめーてよ！", "やめてよ！"},
        {"見ぃつけたぁ！", "見つけたぁ！"},
        {"うるさ～い！", "うるさい\uE00A！"},
        // An adjective lengthened before its い takes a shout's っ into the lengthening, not before a comma.
        {"うるさ～いっ！", "うるさい\uE00A！"},
        {"うるさ～い、それ", "うるさい、それ"},
        // An adjective drawn out after its い with ー or ～ before a pause takes one lengthening mark,
        // with a shout's っ; two or more ～ stay written before it.
        {"うるさいー！", "うるさい\uE00A！"},
        {"うるさい～っ！", "うるさい\uE00A！"},
        {"うるさい～～～！", "うるさい～～～\uE00A！"},
        {"ちょーっと待って", "ちょっと待って"},
        {"どーだ！", "どうだ！"},
        {"いこー！", "いこう！"},
        {"なんだそりゃぁあッ？", "なんだそりゃッ？"},
        // A lengthening that ends a phrase after a word is written ～; a drawn small vowel
        // after a て form is dropped; the lengthening of the last syllable of a phrase inside
        // a word is marked after it.
        {"まかせてー！", "まかせて～！"},
        {"まかせてぇ！", "まかせて！"},
        {"もっとー！", "もっと～！"},
        {"冷たいねー", "冷たいね～"},
        {"やーめーて！", "やめて\uE00A！"},
        // Unchanged: the casual negative ね, a lone kana, a sound.
        {"知らねー", "知らねー"},
        {"よー！", "よー！"},
        // Unchanged: a word holds the mark, a sound, a nickname, an ending.
        {"もっと早く", "もっと早く"},
        {"鍵が……おーいだれか", "鍵が……おーいだれか"},
        {"うーちゃん！", "うーちゃん！"},
        {"休もうっと。", "休もうっと。"},
        {"なんとかなるっしょ。", "なんとかなるっしょ。"},
        {"日曜日じゃなかったっけ", "日曜日じゃなかったっけ"},
        // A word spelled with ー keeps it before kana; before a mark, where the tokenizer would
        // split the ー off, it takes the small vowel of a spelling the dictionary has.
        {"てめーが黙ってろ", "てめーが黙ってろ"},
        {"てめー！", "てめぇ！"},
        {"だぞてめー、", "だぞてめぇ、"},
        // After か, な, ね, さ, わ the mark lengthens a particle unless a word read before
        // that kana goes on past the mark (なんとなく, かなり).
        {"なんとなーく興味がある", "なんとなく興味がある"},
        {"いや、かなーり危ない", "いや、かなり危ない"},
        // The ー of an adjective in しい stands for its い (おいしー おいしい～).
        {"おいしー！", "おいしい～！"},
        {"おいしーよね", "おいしいよね"},
        {"わたしー！", "わたし～！"},
        // A word drawn out syllable by syllable reads without the marks.
        {"とーにーかーく！", "とにかく！"},
        {"いーなー", "いーなー"},
        {"お花見か～いいわね", "お花見か～いいわね"},
        // A sound key that starts inside the stem before the mark does not hold it (ゴォ of
        // すご), one that starts a word does (おーい).
        {"すごぉぉい！", "すごい！"},
        // The い and ぃ that draw out an adjective at the end of a phrase go, one or two of them
        // with a shout's っ after them leaving the cry mark, three or more drawn marks; い alone
        // stays. A ー or ～ after them lengthens the adjective instead.
        {"うるさいぃ！", "うるさい\uE00E！"},
        {"すごいいいっ！", "すごい\uE00F！"},  // the clipped cry mark
        {"冷たいぃぃ", "冷たい\uE00E"},
        {"すごいいいいっ！", "すごい\uE00B\uE00B\uE00B\uE00C！"},
        {"冷たいぃ～", "冷たい\uE00A"},
        {"いいいい！", "いいいい！"},
        {"うるさいいね", "うるさいいね"},
        // Before a sentence particle and a pause the mark of an adjective's い goes after the
        // particle.
        {"うるさいーよ！", "うるさいよ～！"},
        {"冷たいーね", "冷たいね～"},
        {"冷たいーねこ", "冷たいーねこ"},
        // A shout's っ after the lengthening of a word ends the phrase: the run is ～ and the
        // っ goes; a cry (no word before the mark) keeps it for the cry pass.
        {"まかせてーーっ！", "まかせて～\uE00A\uE00A\uE00C！"},
        {"ぎやぁーっ！", "ぎやぁーっ！"},
        // A dropped run of three or more vowel kana leaves a drawn mark for each, and a clip mark
        // for the shout's っ the marks take.
        {"まかせてぇぇぇ！", "まかせて\uE00B\uE00B\uE00B！"},
        {"まかせてぇぇぇっ！", "まかせて\uE00B\uE00B\uE00B\uE00C！"},
        // Two kana after a word said twice draw it out too.
        {"待って待ってぇぇ", "待って待って\uE00B\uE00B"},
        {"待ってぇぇ", "待って"},
        {"なんだそりゃああぁあッ？", "なんだそりゃ\uE00B\uE00B\uE00B\uE00B\uE00C？"},
        // A shout's ッ ends the phrase as っ does.
        {"まかせてぇぇぇッ！", "まかせて\uE00B\uE00B\uE00B\uE00C！"},
        // An ending of the contracted しまう (うよ after ちゃ) is no word after other kana: the
        // drawl of the particle is ～.
        {"歌うよぉー！", "歌うよ～！"},
        // A katakana ッ or ン that stresses a word in hiragana is written in hiragana or dropped,
        // whichever lets a word read past it; not after katakana.
        {"すンばらしい！", "すばらしい！"},
        {"やッぱり", "やっぱり"},
        {"ちょッと待って", "ちょっと待って"},
        {"ギャッと", "ギャッと"},
        // こう, そう, どう spelled with ー before a kanji where a word then reads further; the conjecture
        // of the copula drawn out before a sentence particle keeps its mark.
        {"そー言えば", "そう言えば"},
        {"だろーな", "だろーな"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::RewriteEmphasis(c.in, ctx, *snap), std::string(c.want));
}

// A ゔ no key holds: a name of the name layer in katakana, where the kana before it (two at least) and after it read
// as words, or the sound it is heard as.
HD_TEST(pipeline_read_unheld_vu) {
    const std::string header = "key\tko\tpos\tsem\tgram\tdict\tid\n";
    const auto loaded = dict::Load({
        {0, "base.tsv", header + "あの\t저\tE300\t\t\tGN\t1\nちゃん\t짱\tN130\t\t\tGN\t2\nヴォーカル\t보컬\tN110\t\t\tGN\t3\n"},
        {1, "names.tsv", "#! layer=names\n" + header + "ヴィーナ\t비나\tN130\tQPNVHn\tWb\tGN\t4\nシヴァ\t시바\tN130\tQPNVHn\tWb\tGN\t5\n"},
    });
    HD_REQUIRE(loaded.snapshot != nullptr);
    LineContext ctx;
    const auto read = [&](std::string_view text) { return internal::ReadUnheldVu(text, ctx, *loaded.snapshot); };
    const struct { const char *in, *want; } cases[] = {
        {"ゔぃーな", "ヴィーナ"},
        {"ゔぃーなちゃん", "ヴィーナちゃん"},
        {"う゛ぃーなちゃん", "ヴィーナちゃん"},
        {"あのゔぃーなちゃん", "あのヴィーナちゃん"},
        {"ねゔぃーな", "ねびーな"},          // one kana before it
        {"むむゔぃーな", "むむびーな"},      // no word before it
        {"ゔぃーなむむ", "びーなむむ"},      // nor after it
        {"しゔぁるみゃー", "しばるみゃー"},  // シヴァ and no word after it
        {"ゔぉーかる", "ゔぉーかる"},        // held
        {"う゛ぉーかる", "ゔぉーかる"},
        {"ゔゔゔ！", "ううう！"},
        {"ゔゅゔょゔゃゔぇゔ、ゔな", "びゅびょびゃべう、ぶな"},
        {"かな漢字", "かな漢字"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(read(c.in), std::string(c.want));
    // The words of a long run are walked once: every name in it is still read, and none after kana that are no words.
    std::string names, spelled;
    for (int k = 0; k < 40; k++) names += "あの", spelled += "あの";
    names += "ゔぃーなちゃん", spelled += "ヴィーナちゃん";
    HD_CHECK_EQ(read(names), spelled);
    HD_CHECK_EQ(read("むむ" + names), "むむ" + spelled.substr(0, spelled.size() - std::string_view("ヴィーナちゃん").size()) + "びーなちゃん");
}

HD_TEST(pipeline_join_spelled_out) {
    const auto loaded = dict::Load({{
        0, "base.tsv",
        "key\tko\tpos\tid\n"
        "さいてい\t최저\tN110\t1\n"
        "ダメ\t안 돼\tN110\t2\n"
        "ば\t1면\tS590\t3\n"
        "大好き\t너무 좋아\tN110\t4\n"
        "あげ\t주\tM100\t5\n"
        "ちょっと\t조금\tE300\t6\n"
        "うそ\t거짓말\tN110\t7\n"
        "はる\t봄\tN110\t8\n"
        "あい\t사랑\tN110\t9\n",
    }});
    HD_REQUIRE(loaded.errors.empty() && loaded.snapshot != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"あなたなんて、さ・い・て・い！", "あなたなんて、\uE008さいてい\uE009！"},
        {"大・好・き", "\uE008大好き\uE009"},
        {"ダ・メ・よ？", "\uE008ダメよ\uE009？"},
        {"あ・げ・る・ねー♪", "\uE008あげるねー\uE009♪"},
        {"ちょ・っ・と", "\uE008ちょっと\uE009"},
        {"さ・い・て・いです", "\uE008さいてい\uE009です"},
        {"う・そ。", "\uE008うそ\uE009。"},
        // Kana that are no word, a list in the order of the kana table or the iroha and the
        // choices after a label are read kana by kana.
        {"そ・ふ・ゆ", "\uE008소후유\uE009"},
        {"は・ひ・ふ・へ・ほ", "\uE008하히후헤호\uE009"},
        {"い・ろ・は・に", "\uE008이로하니\uE009"},
        {"①あ・い", "①\uE008아이\uE009"},
        {"問１　あ・い", "問１　\uE008아이\uE009"},
        {"(1) あ・い", "(1) \uE008아이\uE009"},
        {"あ・イ・う", "\uE008아이우\uE009"},
        {"き・ゃ・あ", "\uE008きゃあ\uE009"},
        {"ド・きゅ・う！", "\uE008도큐우\uE009！"},
        // A word before punctuation, after a bracket that is no label or in katakana and
        // hiragana.
        {"は・る！", "\uE008はる\uE009！"},
        {"(笑) さ・い・て・い！", "(笑) \uE008さいてい\uE009！"},
        {"答え：さ・い・て・い", "答え：\uE008さいてい\uE009"},
        {"さ・イ・テ・い", "\uE008さいてい\uE009"},
        {"さ・ー・い・て・い", "사・ー・이・테・이"},
        // Two pieces at the end of a line or two particles: kana by kana; a lone ー or small kana
        // piece: piece by piece, every piece kept.
        {"う・そ", "\uE008우소\uE009"},
        {"て・を！", "\uE008테오\uE009！"},
        {"あ・ー", "아・ー"},
        {"あ・ゃ", "아・야"},
        {"）あ・い", "）\uE008아이\uE009"},
        // Unchanged: names, lists, kanji read one by one, katakana that is no word, a piece
        // of more than one kana, a run next to other characters, a lone piece.
        {"ジョン・スミス", "ジョン・スミス"},
        {"赤・青・黄の三色", "赤・青・黄の三色"},
        {"謹・賀・新・年", "謹・賀・新・年"},
        {"ケ・ロ", "ケ・ロ"},
        {"スー・チー", "スー・チー"},
        {"愛・たそがれ", "愛・たそがれ"},
        {"元・帝国軍", "元・帝国軍"},
        {"君が・ば・か", "君が・ば・か"},
        {"さ・いてい", "さ・いてい"},
        {"ば・", "ば・"},
        {"っ・ば", "っ・ば"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::JoinSpelledOut(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

HD_TEST(pipeline_join_spaced_out) {
    const auto loaded = dict::Load({{
        0, "base.tsv",
        "key\tko\tpos\tid\n"
        "おとな\t어른\tN110\t1\n"
        "トイレ\t화장실\tN110\t2\n"
        "それとも\t아니면\tE300\t3\n"
        "し\t하\tM100\t4\n"
        "しら\t모르\tM100\t5\n"
        "さき\t앞\tN110\t6\n"
        "あい\t사랑\tN110\t7\n"
        "通知表\t성적표\tN110\t8\n",
    }});
    HD_REQUIRE(loaded.errors.empty() && loaded.snapshot != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"だよ、お　と　な　の", "だよ、おとなの"},
        {"『ト　イ　レ』と", "『トイレ』と"},
        {"「そ れ と も」", "「それとも」"},
        {"し　て　ま　し　た", "してました"},
        // Keys one after the other, a list in the order of the kana table, two pieces, a run of
        // kanji and pieces next to other kana stay.
        {"「し　ら　さ　き」", "「し　ら　さ　き」"},
        {"あ　い　う", "あ　い　う"},
        {"お　と", "お　と"},
        {"通 知 表", "通 知 表"},
        {"おと な の", "おと な の"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::JoinSpacedOut(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

HD_TEST(pipeline_phrase_break) {
    const auto loaded = dict::Load({{
        0, "base.tsv",
        "key\tko\tpos\tsem\tgram\tid\n"
        "なんか\t어쩐지\tP251\t\tZ0\t1\n"
        "なんか\t(은)는\tP251\t\t\t2\n"
        "もっと\t더\tE300\t\t\t3\n"
        "い\t있\tM400\t\t\t4\n"
        "だから\t그러니까\tP200\t\tZ0\t5\n"
        "だからね\t(이)니까\tP201\t\t\t6\n",
    }});
    HD_REQUIRE(loaded.errors.empty() && loaded.snapshot != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"あっ なんか", "앗\xEE\x80\x92 なんか"},
        {"「あっ なんか」", "「앗\xEE\x80\x92 なんか」"},
        // A word no conjunction reads, a longer key that none reads, a sound that does not open its
        // utterance and a space between other words stay.
        {"あっ もっと", "앗 もっと"},
        {"あっ なんかさ", "앗\xEE\x80\x92 なんかさ"},  // the longest key なんか
        {"あっ だからね", "앗 だからね"},             // the longest key だからね, no conjunction
        {"あっ いた", "앗 いた"},
        {"あっ は", "앗 は"},
        {"…あっ なんか", "…앗 なんか"},
        {"これ なんか", "これ なんか"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(Sound(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

HD_TEST(pipeline_sound_plain_spaces) {
    // A single ideographic space between two sounds written in Hangul is an ASCII space; two stay a
    // column separator.
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty() && loaded.snapshot != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    HD_CHECK_EQ(Sound("うわっ　あっ", ctx, *loaded.snapshot), std::string("우왓 앗"));
    HD_CHECK_EQ(Sound("うわっ　　あっ", ctx, *loaded.snapshot), std::string("우왓　　앗"));
    HD_CHECK_EQ(Sound("うわっ　彼", ctx, *loaded.snapshot), std::string("우왓　彼"));
}

HD_TEST(pipeline_write_spaced_copies) {
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty() && loaded.snapshot != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"お お お", "오 오 오"},
        {"お　お　お", "오 오 오"},
        {"あ あ あ…", "아 아 아…"},
        {"「ア ア ア」", "「아 아 아」"},
        {"う う", "으 으"},
        {"ア ア", "아 아"},
        // A kana the sound lexicon lacks reads as heard; copies that an interjection reads as two
        // equal halves read as the half.
        {"ん ん？", "응 응？"},
        {"え え え", "에 에 에"},
        {"ど ど ど…", "도 도 도…"},
        {"ない ない ない", "아냐 아냐 아냐"},
        // Not after a subject particle (particle.copies-subject), nor a half in 해요 (haeyo).
        {"財布が、ない ない", "財布が、ない ない"},
        {"そうです そうです", "そうです そうです"},
        {"はぁ　はぁ", "はぁ　はぁ"},  // the mimetic はぁはぁ: no interjection
        {"パン パン", "パン パン"},  // the mimetic ぱんぱん
        // Copies written together, one kana alone, a stutter before its word, copies next to
        // other kana and copies that read otherwise together stay.
        {"おおお", "おおお"},
        {"お", "お"},
        {"お お お前", "お お お前"},
        {"ど ど… どうして", "ど ど… どうして"},
        {"う う… 噂", "う う… 噂"},
        {"む む 無理", "む む 無理"},
        {"う う~ん", "う う~ん"},
        {"お お っ！", "お お っ！"},
        {"かお お", "かお お"},
        {"こ こ か ら", "こ こ か ら"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::WriteSpacedCopies(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

HD_TEST(pipeline_rewrite_casual_adjectives) {
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty());
    const auto& snap = loaded.snapshot;
    HD_REQUIRE(snap != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &snap->TextPlain();
    const Case cases[] = {
        {"うるせぇな", "うるさいな"},
        {"すげーな", "すごいな"},
        {"冷て～！", "冷たい！"},
        {"歌おうぜぇ～。", "歌おうぜぇ～。"},  // the particle ぜ
        {"届いてぇ！", "届いてぇ！"},          // a て form
        {"「キャリア浅っ」", "「キャリア浅い」"},
        {"最浅っ！", "最浅っ！"},  // inside a word
        {"もっと浅っす", "もっと浅っす"},
        {"おめぇ、何してんだ", "おめぇ、何してんだ"},  // a word spelled with the small vowel
        // みてえ after a word is みたい; みて drawn out where a clause starts, after を or as a て form
        // drawn with dashes stays.
        {"経営者だったみてえだな", "経営者だったみたいだな"},
        {"水みてぇに飲む", "水みたいに飲む"},
        {"会ってみてえええ！", "会ってみたい！"},
        {"手紙みてーな話", "手紙みたいな話"},
        {"みてえ！", "みてえ！"},
        {"これをみてえ", "これをみてえ"},
        {"あ、みてみてー", "あ、みてみてー"},
    };
    for (const auto& c : cases) {
        HD_CHECK_EQ(internal::RewriteCasualAdjectives(c.in, ctx, *snap), std::string(c.want));
        HD_CHECK_EQ(internal::HoldsCasualAdjective(c.in, ctx, *snap), std::string(c.in) != c.want);
    }
}

// そっか after the kanji stem of a verb in す is its volitional; after a noun the answer.
HD_TEST(pipeline_volitional_so) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "見逃\t놓&AO@\tM433\t1\n"
                                     "流\t흘&AA@\tM443\t2\n"
                                     "漢字\t한자\tN110\t3\n"
                                     "了解\t이해\tN110\t4\n"
                                     "解\t풀&AO@\tM443\t5\n"}});
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    const Case cases[] = {
        {"「見逃そっか」", "「見逃そうか」"},
        {"汗を流そっか？", "汗を流そうか？"},
        {"今日は見逃そっかな", "今日は見逃そうかな"},
        {"漢字そっか", "漢字そっか"},
        {"了解そっか", "了解そっか"},  // the noun 了解, though 解 alone is a verb stem
        {"あ、そっか", "あ、そっか"},
        {"見逃そっかす", "見逃そっかす"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::RewriteVolitionalSo(c.in, *loaded.snapshot), std::string(c.want));
}

HD_TEST(pipeline_sound_extra_isolation) {
    HD_CHECK(!internal::IsSoundKey(U"ガボッ"));
    HD_CHECK(internal::IsSoundKey(U"ガボッ", true));
    HD_CHECK(!internal::IsSoundKey(U"ガボッ"));
}

// An interjection before a pause or an ellipsis is read as a sound although an end row
// has the same key, and so is a sound with no word before it that ends in its と or before
// no kanji or katakana, a sound after a lone particle, and one that kana go on after; after a
// word and before the end or a kanji the end row's key still rules it out.
// An end row's key that kana go on from is no word there, so a sound may start inside it.
HD_TEST(pipeline_sound_before_pause_over_end_row) {
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty());
    const auto& snap = loaded.snapshot;
    HD_REQUIRE(snap != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &snap->TextPlain();
    const Case cases[] = {
        {"見て！ぽい～！", "見て！뽀이~！"},
        {"…ぽい。", "…뽀이。"},
        {"ぽい…", "뽀이…"},
        {"ぽいぽい。", "뽀이뽀이。"},
        {"ぽい捨て", "ぽい捨て"},
        {"敬礼！ぴょん！", "敬礼！뿅！"},
        {"ぴょんと跳ねた", "폴짝 跳ねた"},
        {"凄いぴょん！", "凄いぴょん！"},
        {"学校でちらっと見た", "学校で힐끗 見た"},
        {"ありがとぴょん！", "고마워뿅！"},
        {"猫がぴょんと跳ねた", "猫が폴짝 跳ねた"},
        {"彼はぴょんと跳ねた", "彼は폴짝 跳ねた"},
        {"猫ぴょんと跳ねた", "猫폴짝 跳ねた"},
        {"猫がぴょん！", "猫が뿅！"},
        {"読んでぴょん！", "読んで뿅！"},
        {"報告ぴょん！", "報告ぴょん！"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(Sound(c.in, ctx, *snap), std::string(c.want));
}

// A name-layer key that runs on from a sound into kanji, a word the dictionary reads only as a
// noun right before を or が, and a katakana word it reads only as a common noun before another
// particle or after kanji, rule the sound out.
HD_TEST(pipeline_sound_name_and_noun) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "ニコニコ\t싱글벙글\tE301\t1\n"
                                     "ガチャ\t가챠\tN110\t2\n"
                                     "モヤモヤ\t답답함\tN110\t3\n"
                                     "モヤモヤ\t뿌옇게\tE300\t4\n"},
                                    {1, "names.tsv",
                                     "#! layer=names\n"
                                     "key\tko\tpos\tid\n"
                                     "ニコニコ動画\t니코니코 동화\tN110\tn1\n"}});
    HD_REQUIRE(loaded.errors.empty());
    HD_REQUIRE(loaded.snapshot != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"ニコニコ動画で見た", "ニコニコ動画で見た"},
        {"ニコニコ笑う", "싱글벙글 笑う"},
        {"ガチャを回す", "ガチャを回す"},
        {"ガチャで引く", "ガチャで引く"},
        {"人生ガチャ", "人生ガチャ"},
        {"ガチャと開く", "철컥 開く"},
        {"ガチャ…", "철컥…"},
        {"モヤモヤが残る", "찜찜が残る"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(Sound(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

// A katakana interjection right before a hiragana verb is the interjection (ハイハイわかりました);
// before する, a noun's particle or an adjective ending it stays with the dictionary word.
HD_TEST(pipeline_sound_interjection_before_verb) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "ハイハイ\t기어 다니기\tN110\t1\n"
                                     "わか\t&K6@\tM418\t2\n"
                                     "し\t&AV@\tM429\t3\n"
                                     "だけ\t만\tP211\t4\n"}});
    HD_REQUIRE(loaded.errors.empty());
    HD_REQUIRE(loaded.snapshot != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"ハイハイわかりました", "네네 わかりました"},
        {"ハイハイして", "ハイハイして"},
        {"ハイハイだけ", "ハイハイだけ"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(Sound(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

// An acts row keeps its own reading before a する that describes a noun after it and writes its
// lemma before other forms of する (ぷるぷるさせる 부들부들, ぷるぷるした身 탱글탱글).
HD_TEST(pipeline_sound_acts_row) {
    bool flagged = false;
    for (const internal::SoundRow& r : internal::SoundRows(U'プ')) flagged = flagged || (r.key == U"プルプル" && r.acts && !r.root.empty());
    HD_CHECK(flagged);
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty());
    const auto& snap = loaded.snapshot;
    HD_REQUIRE(snap != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &snap->TextPlain();
    const Case cases[] = {
        {"肩をぷるぷるさせていた", "肩を부들부들させていた"},
        {"ぷるぷるした身", "탱글탱글した身"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(Sound(c.in, ctx, *snap), std::string(c.want));
}

// An exclaim row (よかった 다행이다) as written is no sound before a question mark, after
// an ellipsis or not: the question asks for the words themselves. Drawn out it stays.
HD_TEST(pipeline_sound_exclaim_before_question) {
    bool flagged = false;
    for (const internal::SoundRow& r : internal::SoundRows(U'ヨ')) {
        flagged = flagged || (r.key == U"ヨカッタ" && r.exclaim && r.predicate);
    }
    HD_CHECK(flagged);
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty());
    const auto& snap = loaded.snapshot;
    HD_REQUIRE(snap != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &snap->TextPlain();
    const Case cases[] = {
        {"よかった。", "다행이다。"},
        {"映画、よかった……", "映画、다행이다……"},
        {"映画、よかった？", "映画、よかった？"},
        {"よかった?", "よかった?"},
        {"よかった……？", "よかった……？"},
        {"よかったぁ?", "다행이다~?"},
        {"ヨカッタ？", "다행이다？"},
        // After a noun in kanji marked as topic and a comma it is the predicate.
        {"映画は、よかった。", "映画は、よかった。"},
        {"それは、よかった。", "それは、다행이다。"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(Sound(c.in, ctx, *snap), std::string(c.want));
}

// A row with ask=K is K right before a question mark, one with again=K where another sound of its run
// is the same row, one with quoted=K where a と quotes it (はっ 핫, ask=헉 again=헉 quoted=헉).
HD_TEST(pipeline_sound_ask_and_again) {
    bool flagged = false;
    for (const internal::SoundRow& r : internal::SoundRows(U'ハ')) {
        flagged = flagged || (r.key == U"ハッ" && r.ask == "헉" && r.again == "헉" && r.quoted == "헉");
    }
    HD_CHECK(flagged);
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty());
    const auto& snap = loaded.snapshot;
    HD_REQUIRE(snap != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &snap->TextPlain();
    const Case cases[] = {
        {"「はっ」", "「핫」"},
        {"「はっ！」", "「핫！」"},
        {"「はっ？」", "「헉？」"},
        {"「ハッ！？」", "「헉！？」"},
        {"「はっ!?」", "「헉!?」"},
        {"「はーっ！？」", "「허억！？」"},
        {"「はっ……？」", "「헉……？」"},  // an ellipsis between
        {"「はっ……」", "「핫……」"},
        {"「はっ、はっ……」", "「헉、헉……」"},
        {"「ハッ……ハッ……」", "「헉……헉……」"},
        {"「はっはっ」", "「헉헉」"},
        {"「はーっ、はっ」", "「허억、헉」"},
        {"「はっ、んっ、はっ」", "「헉、읏、헉」"},  // another sound between
        // A row of its own is no copy: はぁっ, the laugh はっはっは, a burst.
        {"「はっ……はぁっ……」", "「핫……하앗……」"},
        {"「んっ……はっ……あんっ」", "「읏……핫……앙」"},
        {"「はっ、はっはっは」", "「핫、하하하」"},
        {"「はっ！ はっ！」", "「핫！ 핫！」"},  // an exclamation mark parts the run
        {"「はっ・・・はっ」", "「헉・・・헉」"},
        {"「はっ...はっ」", "「헉...헉」"},
        {"「はっ……ん……はっ」", "「헉……응……헉」"},  // a voice of no row between
        {"「はっ。はっ」", "「핫。핫」"},
        // A と that quotes it, after a pause or a closing bracket.
        {"はっ、と", "헉、 하고"},
        {"「はっ」と", "「헉」と"},
        {"「はっ、まさか」", "「핫、まさか」"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(Sound(c.in, ctx, *snap), std::string(c.want));
    // A copy farther than the reach on either side counts on neither (both 핫), a nearer one on both.
    std::string far = "はっ、", farWant = "핫、";
    for (int n = 0; n < 70; n++) far += "あっ、", farWant += "앗、";
    HD_CHECK_EQ(Sound(far + "はっ", ctx, *snap), farWant + "핫");
    std::string near = "はっ、", nearWant = "헉、";
    for (int n = 0; n < 10; n++) near += "あっ、", nearWant += "앗、";
    HD_CHECK_EQ(Sound(near + "はっ", ctx, *snap), nearWant + "헉");
}

// A final phrase row (また明日 내일 보자) is read only where the utterance ends after it.
HD_TEST(pipeline_sound_final_phrase) {
    bool flagged = false;
    for (const internal::SoundRow& r : internal::SoundRows(U'マ')) flagged = flagged || (r.key == U"マタ明日" && r.final);
    HD_CHECK(flagged);
    const auto& loaded = SoundDictionary();
    HD_REQUIRE(loaded.errors.empty());
    const auto& snap = loaded.snapshot;
    HD_REQUIRE(snap != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &snap->TextPlain();
    const Case cases[] = {
        {"また明日。", "내일 보자。"},
        {"また明日……", "내일 보자……"},
        {"また明日来る", "また明日来る"},
        {"また明日 来る", "また明日 来る"},
        {"また明日、学校で", "また明日、学校で"},
        {"また明日？", "また明日？"},  // a question, not the farewell
        {"また明日 ?", "また明日 ?"},
        // In polite speech, or after an honoured person called, the farewell is polite.
        {"ありがとうございました。また明日", "ありがとうございました。내일 봬요"},
        {"先生、また明日", "先生、내일 봬요"},
        {"「行きます」また明日", "「行きます」내일 보자"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(Sound(c.in, ctx, *snap), std::string(c.want));
}

// The いく after a て form contracted is written in full before its forms; before a mark only
// when the dictionary holds the verb with ていく, else the quoting って stays.
HD_TEST(pipeline_contracted_iku) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "連れ\t데리&AA@\tM447\t1\n"
                                     "連れてい\t데려&A1@\tM44?\t2\n"
                                     "置\t두&AA@\tM421\t3\n"
                                     "やめ\t그만두&AA@\tM447\t4\n"
                                     "や\t하&AA@\tM438\t5\n"
                                     "どうやって\t어떻게\tM301\t6\n"}});
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"「連れてって」", "「連れていって」"},
        {"連れてってくれ", "連れていってくれ"},
        {"置いてかないで", "置いていかないで"},
        {"置いてった", "置いていった"},
        {"やめてって", "やめてって"},          // the quoting って: no やめていく
        {"やめてってよ", "やめてってよ"},
        {"連れてってよ", "連れていってよ"},
        {"連れてってば", "連れてってば"},      // not before a mark
        {"置いてったら", "置いてったら"},      // the quoting ったら
        {"どうやってって", "どうやってって"},  // the end of どうやって
        {"連れてってね", "連れていってね"},
        {"やめてってね", "やめてってね"},  // the quoted request (contraction.te-iku-quoted)
        // The text ends right after the contraction; an invalid byte before it takes one byte.
        {"連れてって", "連れていって"},
        {"連れて", "連れて"},
        {"\xcd連れてって", "\xcd連れていって"},
        {"\xcd\xb3\xb3連れてって。", "\xcd\xb3\xb3連れていって。"},
        {"\xed\xa0\x80連れてって", "\xed\xa0\x80連れていって"},
    };
    for (const auto& c : cases) {
        HD_CHECK_EQ(internal::RewriteContractedIku(c.in, ctx, *loaded.snapshot), std::string(c.want));
    }
}

// The kana an auxiliary after a て form drops come back: the い of いる and いらっしゃる, the あ of
// あげる and the や of やる after a て form said た; not after a verb stem that ends in て (捨てた), before
// a word after the て form (負けてたまるか), inside a longer word (来たる, 秘めたる力) nor where an
// ending row of the て form spells the contraction (見てた。).
HD_TEST(pipeline_contracted_auxiliaries) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "見\t&AY@\tM437\t1\n"
                                     "捨て\t버리&AA@\tM437\t2\n"
                                     "待\t기다리&AA@\tM424\t3\n"
                                     "読\t읽&AA@\tM425\t4\n"
                                     "作\t만들&AA@\tM428\t5\n"
                                     "や\t하&AA@\tM438\t6\n"
                                     "来\t오&AA@\tM43=\t7\n"
                                     "来たる\t오는\tN110\t8\n"
                                     "寝\t자&AA@\tM437\t9\n"
                                     "歩いて\t걸어 &AH@\tM41;\t10\n"
                                     "歩\t걷&AA@\tM421\t11\n"
                                     "た\t5다\tS570\t12\n"}});
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"見てたところ", "見ていたところ"},
        {"見てた。", "見てた。"},            // an ending row of the て form spells it
        {"待ってるんだ", "待っているんだ"},
        {"待ってられない", "待っていられない"},
        {"読んでらっしゃるのに", "読んでいらっしゃるのに"},
        {"読んでらっしゃる。", "読んでらっしゃる。"},  // a pattern row spells it where the sentence ends
        {"見てろよ", "見ていろよ"},
        {"してたところ", "していたところ"},
        {"寝ちゃってた", "寝ちゃっていた"},
        {"歩いてたところ", "歩いていたところ"},  // 歩いて of 歩いてくる conjugates no た
        {"作ったげるから", "作ってあげるから"},
        {"読んだげよう", "読んであげよう"},
        {"作ったげる", "作ったげる"},        // an end row of the past spells it
        {"やったるぜ！", "やってやるぜ！"},
        {"やったる！", "やってやる！"},
        {"やったります", "やってやります"},
        {"捨てた", "捨てた"},                // the past of 捨てる
        {"捨てて", "捨てて"},
        {"待ってたまるか", "待ってたまるか"},  // contraction.te-iru-not
        {"来たる", "来たる"},                // a word of the dictionary
        {"作ったるは", "作ったるは"},        // the attributive before a particle
        {"見たげな", "見たげな"},            // the げ of a look
        {"見て", "見て"},
        {"\xcd見てたところ", "\xcd見ていたところ"},
    };
    for (const auto& c : cases) {
        HD_CHECK_EQ(internal::RewriteContractedAuxiliaries(c.in, ctx, *loaded.snapshot), std::string(c.want));
    }
}

// The potential of くる without its ら after the て form of a verb of the dictionary takes its ら
// back; これ is the pronoun before なら and まで, and after no て form.
HD_TEST(pipeline_ra_less_kuru) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "帰\t돌아&A1@\tM428\t1\n"
                                     "見\t&AY@\tM437\t2\n"
                                     "これ\t이것\tN110\t3\n"}});
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"帰ってこれた", "帰ってこられた"},
        {"帰ってこれました。", "帰ってこられました。"},
        {"見てこれない", "見てこられない"},
        {"帰ってこれる？", "帰ってこられる？"},
        {"見てこれなら", "見てこれなら"},
        {"見てこれまで", "見てこれまで"},
        {"これた", "これた"},
        {"ここにこれた", "ここにこれた"},
        {"帰ってこれ", "帰ってこれ"},
        {"\xcd帰ってこれた", "\xcd帰ってこられた"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::RewriteRaLessKuru(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

// The potential of an ichidan verb without its ら takes its ら back after the stem of an ichidan verb
// of the dictionary; not where a word or another verb's form reads over the れ (入れる, 取れる, 畳まれる),
// before the conditional ば, or after no ichidan stem.
HD_TEST(pipeline_ra_less_ichidan) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "逃げ\t도망치&AA@\tM437\t1\n"
                                     "起き\t일어나&AA@\tM437\t2\n"
                                     "い\t있&HN@\tM437\t3\n"
                                     "いれ\t넣&HN@\tM437\t4\n"
                                     "取\t잡&AA@\tM418\t5\n"
                                     "畳\t접&AA@\tM415\t6\n"
                                     "畳ま\t접히&AA@\tM417\t7\n"}});
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"逃げれる", "逃げられる"},
        {"逃げれない", "逃げられない"},
        {"起きれた", "起きられた"},
        {"朝起きれなくて", "朝起きられなくて"},
        {"起きれん", "起きられん"},
        {"逃げれば", "逃げれば"},    // the conditional
        {"逃げれ", "逃げれ"},        // no form after it
        {"いれる", "いれる"},        // a verb of its own
        {"取れる", "取れる"},        // the potential of a godan verb
        {"畳まれる", "畳まれる"},    // the passive of a godan verb
        {"流れる", "流れる"},        // no ichidan stem
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::RewriteRaLessIchidan(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

// The Kansai へん after a kana stem of a verb of the dictionary is ない: an ichidan stem, the ichidan stem
// before られ, a godan negative stem or potential; from the start of the kana or after a particle or a て
// form; not the polite まへん, nor ここらへん, nor without dialect forms.
HD_TEST(pipeline_kansai_negative_kana) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "くれ\t주&HN@\tM437\t1\n"
                                     "足り\t충분하&AA@\tM437\t2\n"
                                     "な\t되&AA@\tM418\t3\n"
                                     "つ\t붙&AA@\tM411\t4\n"
                                     "もら\t받&AA@\tM410\t5\n"
                                     "やめ\t그만두&AA@\tM437\t6\n"}});
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    ctx.dialectForms = true;
    const Case cases[] = {
        {"くれへん？", "くれない？"},
        {"まだ足りへん", "まだ足りない"},
        {"どうにもならへんわ", "どうにもならないわ"},
        {"格好がつかへん", "格好がつかない"},
        {"かまってもらえへん", "かまってもらえない"},
        {"やめられへんかった", "やめられなかった"},
        {"負けてくれへんで", "負けてくれないよ"},
        {"あのへん", "あのへん"},
        {"ここらへん", "ここらへん"},
        {"やってられまへん", "やってられまへん"},
        {"へんだね", "へんだね"},
        {"またへんな奴が", "またへんな奴が"},
        {"またへんだ", "またへんだ"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::RewriteKansaiNegativeKana(c.in, ctx, *loaded.snapshot), std::string(c.want));
    ctx.dialectForms = false;
    HD_CHECK_EQ(internal::RewriteKansaiNegativeKana("くれへん？", ctx, *loaded.snapshot), std::string("くれへん？"));
}

// The の said ん after a noun before 中 or とこ, not inside a word (真ん中) nor before kanji.
HD_TEST(pipeline_contracted_no) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "頭\t머리\tN110\t1\n"
                                     "真\t참\tN110\t2\n"
                                     "真ん中\t한가운데\tN110\t3\n"
                                     "先生\t선생님\tN110\t4\n"}});
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    const Case cases[] = {
        {"頭ん中が", "頭の中が"},
        {"先生んとこ", "先生のとこ"},
        {"先生んとこ行く", "先生のとこ行く"},  // only ん中 needs no kanji after it
        {"真ん中に", "真ん中に"},
        {"頭ん中断", "頭ん中断"},
        {"走ん中", "走ん中"},  // no noun
        {"頭ん中", "頭の中"},
        {"\xcd頭ん中", "\xcd頭の中"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::RewriteContractedNo(c.in, *loaded.snapshot), std::string(c.want));
}

// A ん or っ said for a kana of a verb form takes it back: る before the な of a prohibition, ら, れ
// or られ before ない (and ねえ, written ない), the negative ない after an ichidan or potential stem
// before ぞ, から or か, after a potential stem before the end of a sentence or かった (the な of
// なかった), after a godan negative stem with a kanji before か, から, けど, し or ねん, the の
// of a question after a past before か, る before から, the れ of しれない after かも; not after a verb of
// ability, a godan negative stem elsewhere or a dictionary form, in a word, nor after a lone kana
// elsewhere or kana alone.
HD_TEST(pipeline_contracted_n) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tgram\tid\n"
                                     "見\t&AY@\tM437\t\t1\n"
                                     "帰\t돌아&A1@\tM428\t\t2\n"
                                     "許\t용서&AV@\tM433\t\t3\n"
                                     "くれ\t&CJ@\tM457\t\t4\n"
                                     "信じ\t믿&AA@\tM437\t\t5\n"
                                     "や\t&AV@\tM438\t\t6\n"
                                     "知\t알&AA@\tM428\t\t7\n"
                                     "負け\t지&AA@\tM437\t\t8\n"
                                     "でき\t할 수 &HN@\tM417\tKe\t9\n"
                                     "書\t쓰&AA@\tM421\t\t10\n"
                                     "こんな\t이런\tE0H0\t\t11\n"
                                     "ごめん\t미안\tK110\t\t12\n"
                                     "最初\t처음\tN110\t\t13\n"
                                     "止\t그&AO@\tM415\t\t14\n"
                                     "止ま\t멈&CL@\tM428\t\t15\n"
                                     "な\t&C6@\tM418\t\t16\n"
                                     "なん\t무엇\tN110\t\t17\n"
                                     "みんな\t모두\tE100\t\t18\n"
                                     "待\t기다&AA@\tM434\t\t19\n"
                                     "任\t맡&AA@\tM433\t\t20\n"
                                     "主任\t주임\tN110\t\t21\n"
                                     "勉強\t공부&AV@\tM459\t\t22\n"
                                     "容赦\t용서\tN110\tHd\t23\n"
                                     "気に\t신경 &AF@\tM449\t\t24\n"
                                     "如何せん\t아무래도\tE300\t\t25\n"
                                     "誤魔化\t속&AA@\tM433\t\t26\n"
                                     "殲滅\t섬멸\tN110\tHd\t27\n"
                                     "予期せぬ\t예기치 못한\tE0H0\t\t28\n"
                                     "愛\t사랑\tN110\tHd\t29\n"
                                     "せんじつ\t일전\tN110\t\t30\n"
                                     "せんねん\t전념\tN110\t\t31\n"
                                     "浮か\t떠&E6@\tM416\t\t32\n"
                                     "強い\t강요&AV@\tM437\t\t33\n"
                                     "休め\t쉬&AL@\tM437\t\t34\n"}});
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        // the old negative of する after a verb of する, a noun of an act, or は or も after a word
        {"勉強せん。", "勉強しない。"},
        {"容赦せんぞ！", "容赦しないぞ！"},
        {"気にせんかった", "気にしなかった"},
        {"許しはせん", "許しはしない"},
        {"何もせんよ", "何もしないよ"},
        {"容赦せぬ。", "容赦しない。"},
        {"勉強せんとする", "勉強せんとする"},  // the literary volitional before とする
        {"勉強せんといかん", "勉強しないといかん"},
        {"気にせんといて", "気にせんといて"},  // the Kansai request んといて
        {"殲滅せん！", "殲滅せん！"},          // a spell (verb.chant-volitional)
        {"如何せん、", "如何せん、"},          // a word that spans the せ
        {"予期せぬ", "予期せぬ"},
        {"愛せん", "愛せん"},                  // one kanji: its する conjugates otherwise
        {"誤魔化せんぞ", "誤魔化せないぞ"},    // the potential of a godan verb in す
        {"殲滅せんぞ", "殲滅しないぞ"},        // a spell verb before a particle is negative
        {"何もせんべいだ", "何もせんべいだ"},  // a word that goes on in kana
        {"ことせんせい", "ことせんせい"},
        {"これはせんじつ", "これはせんじつ"},  // a kana word of the dictionary past the ん
        {"何もせんねん", "何もしないねん"},    // but for one that ends with an ending
        {"何もせんねんだ", "何もせんねんだ"},
        {"うちはせんぞが", "うちはせんぞが"},
        {"見んな", "見るな"},
        {"見んなよ", "見るなよ"},
        {"帰んなよ", "帰んなよ"},  // a godan verb in る: as often the imperative 帰りな
        {"邪魔すんな", "邪魔するな"},  // する by its forms after a noun
        {"想像できんな", "想像できんな"},  // できる: a verb of ability takes no prohibition
        {"火縄銃には見えんな", "火縄銃には見えんな"},  // 見える: a perceived state takes none either
        {"帰んない", "帰らない"},
        {"帰んねえ", "帰らない"},
        {"信じらんない", "信じられない"},
        {"してくんない", "してくれない"},
        {"かもしんない", "かもしれない"},  // after かも the し of しれない, not 知らない
        {"かもしんねえ", "かもしれない"},
        {"負けんぞ", "負けないぞ"},
        {"許せんから", "許せないから"},
        {"負けん。", "負けん。"},  // the word stage reads the negative ん before a mark
        {"許せん。", "許せない。"},          // but not after a godan potential
        {"許せん！", "許せない！"},
        {"許せん", "許せない"},
        {"許せんかった", "許せなかった"},    // nor its past
        {"許せんな", "許せないな"},          // nor before な: a potential takes no prohibition
        {"誤魔化せんなぁ", "誤魔化せないなぁ"},
        {"信じられんかった", "信じられなかった"},
        {"信じられん…", "信じられない…"},
        {"負けんかった", "負けんかった"},    // an ichidan stem keeps the past with ん
        {"許せんのは", "許せんのは"},        // the ん before の is that of the dictionary form
        {"知らんねん", "知らないねん"},      // a godan negative before Kansai ねん
        {"書かんねん", "書かないねん"},
        {"見んねん", "見んねん"},            // an ichidan stem before ねん: as often 見るねん
        {"見んかった", "見んかった"},  // the past said with ん
        {"知らんぞ", "知らんぞ"},      // already the negative of a godan verb
        {"書くんなら", "書くんなら"},  // the の after a dictionary form
        {"こんな", "こんな"},
        {"ごめんな", "ごめんな"},
        {"俺がやっから", "俺がやるから"},
        {"最初っから", "最初っから"},
        {"怖いんです", "怖いんです"},  // い after kanji ends another word
        {"もがみんねえ", "もがみんねえ"},  // kana alone
        {"\xcd見んな", "\xcd見るな"},
        {"止まんない", "止まらない"},  // before ない not the negative stem of 止む
        {"止まんぞ", "止まんぞ"},
        {"練習になんない", "練習にならない"},  // なん is no word before ない
        {"みんないい", "みんないい"},          // a word past the ん
        {"やんない", "やらない"},              // a lone kana where a clause starts, before ない
        {"これ　やんなきゃ", "これ　やらなきゃ"},
        {"やんなっちゃう", "やんなっちゃう"},  // 嫌になっちゃう
        {"やんなよ", "やんなよ"},              // no prohibition from a lone kana there
        {"待たんか？", "待たないか？"},        // a godan negative stem with a kanji before か
        {"待たんか！", "待たんか！"},          // the reproach, left to the end rows of んか
        {"吐かんかッ!!", "吐かんかッ!!"},      // also past a clipped or drawn kana before the mark
        {"歩かんかぁ！", "歩かんかぁ！"},
        {"知らんし", "知らないし"},
        {"知らんけど", "知らないけど"},
        {"知らんわ", "知らんわ"},
        {"知らんかて", "知らんかて"},          // the かて of ても
        {"見たんかい", "見たのかい"},          // the の after a past
        {"主任さんから", "主任さんから"},      // the honorific after a noun
        {"負けんしゅ", "負けんしゅ"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::RewriteContractedN(c.in, ctx, *loaded.snapshot), std::string(c.want));
    // With dialect forms the negative ん reads the tail after it (spec GRM-3365): a sentence-final で or がな is よ, でも
    // is なくても (ないでも before な), でええ is なくていい, another で is that of ないで; not where a stem's て form ends in
    // that んで, the polite ませんで, the ん after an adjective's い, nor では.
    LineContext dialect = ctx;
    dialect.dialectForms = true;
    const Case tails[] = {
        {"知らんで。", "知らないよ。"},
        {"許せんで！", "許せないよ！"},
        {"負けんで", "負けないよ"},
        {"勉強せんで。", "勉強しないよ。"},
        {"許せんよ。", "許せないよ。"},          // a godan potential before a final よ
        {"知らんでも", "知らなくても"},
        {"負けんでもない", "負けないでもない"},
        {"知らんでええ", "知らなくていい"},
        {"負けんでいい", "負けなくていい"},
        {"知らんで書く", "知らないで書く"},
        {"知らんな", "知らないな"},            // a negative stem whose stem and る is no verb, before な
        {"浮かんで。", "浮かんで。"},            // the て form of 浮かぶ
        {"空に浮かんでも", "空に浮かんでも"},
        {"すみませんでした", "すみませんでした"},
        {"強いんです", "強いんです"},
        {"休めんではないか", "休めんではないか"},
        {"知らんでる", "知らないでる"},
    };
    for (const auto& c : tails) HD_CHECK_EQ(internal::RewriteContractedN(c.in, dialect, *loaded.snapshot), std::string(c.want));
    // the verb of a rebuke before んじゃない (spoken forms)
    HD_CHECK(internal::EndsInDictionaryVerb("ここで待つ", ctx, *loaded.snapshot));
    HD_CHECK(internal::EndsInDictionaryVerb("待たせる", ctx, *loaded.snapshot));       // a longer form of a kanji verb
    HD_CHECK(!internal::EndsInDictionaryVerb("翔く", ctx, *loaded.snapshot));          // a name and one kana
    HD_CHECK(!internal::EndsInDictionaryVerb("あら、おーしまく", ctx, *loaded.snapshot));  // a long-vowel mark: a name
    HD_CHECK(internal::EndsInDictionaryVerb("あんまりがっつく", ctx, *loaded.snapshot));   // a kana verb the dictionary lacks
}

// The と or ど that a て form says for its て or で and the お of おる takes them back after the て
// form of a verb of the dictionary or する; not after a lone kana (でとれた is で and とれた), nor in a
// word that spans the と.
HD_TEST(pipeline_contracted_oru) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "聞\t듣&A1@\tM421\t1\n"
                                     "読\t읽&AA@\tM425\t2\n"
                                     "見\t&AY@\tM437\t3\n"
                                     "出\t나&A1@\tM437\t4\n"
                                     "とれ\t잡&AA@\tM437\t5\n"
                                     "見とれ\t넋을 잃고 보&AA@\tM437\t6\n"
                                     "負け\t지&AO@\tM427\t7\n"
                                     "負け\t패배\tN110\t8\n"
                                     "勝ち負け\t승부\tN110\t9\n"
                                     "入れ\t넣&AJ@\tM437\t10\n"
                                     "テコ入れ\t보강\tN110\t11\n"
                                     "返\t돌려&CJ@\tM443\t12\n"
                                     "返し\t반환\tN110\t13\n"
                                     "迎え\t맞이&AV@\tM437\t14\n"
                                     "送り迎え\t송영\tN110\t15\n"
                                     "戦\t전율&AV@\tM431\t16\n"
                                     "戦い\t싸움\tN110\t17\n"
                                     "報い\t응보\tN110\t18\n"
                                     "報い\t보답&AV@\tM437\t19\n"
                                     "ちょっと\t조금\tE300\t20\n"
                                     "ちょっと見\t얼핏 봄\tN110\t21\n"
                                     "見\t보&AJ@\tM437\t22\n"}});
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"聞いとる", "聞いておる"},
        {"聞いとらんかった", "聞いておらんかった"},
        {"読んどった", "読んでおった"},
        {"見とった", "見ておった"},
        {"見とれていた", "見とれていた"},  // 見とれる, a word that spans the と
        {"苦労しとる", "苦労しておる"},
        {"海でとれた", "海でとれた"},
        {"聞いと", "聞いと"},
        {"\xcd聞いとる", "\xcd聞いておる"},
        // what there is none of, a noun before とかない
        {"勝ち負けとかない", "勝ち負けとかない"},
        {"返しとかなかった", "返しておかなかった"},    // the stem of a verb, one kanji with its kana
        {"テコ入れとかなくて", "テコ入れとかなくて"},
        {"本を返しとかない", "本を返しておかない"},    // the object of a verb
        {"負けとかない", "負けておかない"},            // the stem of a verb as it stands
        {"返しとかないと", "返しておかないと"},        // what one must do
        {"返しとかなきゃ", "返しておかなきゃ"},
        // a noun that is no stem of a verb, before any とか and before ときたら
        {"テコ入れとかないと", "テコ入れとかないと"},
        {"送り迎えとかなきゃ", "送り迎えとかなきゃ"},
        {"送り迎えとかな", "送り迎えとかな"},
        {"子を送り迎えとかなら", "子を送り迎えとかなら"},
        {"送り迎えときたら", "送り迎えときたら"},
        {"送り迎えときたい", "送り迎えておきたい"},
        {"戦いとかない", "戦いとかない"},              // of 戦う, not 戦く
        {"報いとかない", "報いておかない"},            // of 報いる
        {"もうちょっと見とかない", "もうちょっと見ておかない"},  // an adverb and 見る
        // the stem of a verb, one kanji with its kana, but before what follows no ておく
        {"返しとかな", "返しておかな"},
        {"返しとかなら", "返しとかなら"},
        {"返しとかならん", "返しておかならん"},
        {"返しとかなんだ", "返しておかなんだ"},
        {"返しとかなんだけど", "返しとかなんだけど"},
        {"負けとかなら", "負けておかなら"},            // the verb first in the dictionary
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::RewriteContractedOru(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

// The う of the past and the て form of a godan verb in う is っ; not before ため, nor in a noun.
HD_TEST(pipeline_onbin_u) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "言\t말&AV@\tM430\t1\n"
                                     "救\t구&AV@\tM430\t2\n"
                                     "名うて\t이름난\tN110\t3\n"
                                     "名\t이름\tN110\t4\n"}});
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"言うたやろ", "言ったやろ"},
        {"言うてる", "言ってる"},
        {"救うために", "救うために"},
        {"名うての", "名うての"},
        {"言うた", "言った"},
        {"\xcd言うた", "\xcd言った"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::RewriteOnbinU(c.in, ctx, *loaded.snapshot), std::string(c.want));
}

// An honorific drawn out before its ん after a word is the honorific with the lengthening mark;
// a longer word it starts takes the mark after its shortest key (ちゃんと, not ちゃんと出), also
// with no word before it. A verb stem and its continuative kana before it are no name
// (かみつき), nor is a verb form (お待たせ); a word with the honorific is (みなさん). The end of a
// sound that the sound stage reads from before it is no honorific (がちゃーん, ぽちゃーんと,
// どくーんと; not こども + がちゃーんと). After a greeting or an interjection the drawn ちゃん is a
// familiar tag that leaves the lengthening (おはようちゃーん).
HD_TEST(pipeline_drawn_honorifics) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tid\n"
                                     "ちゃんと\t제대로\tE300\t1\n"
                                     "ちゃう\t아니\tM100\t2\n"
                                     "かみつ\t물\tM100\t3\n"
                                     "みつき\t미츠키\tN130\t4\n"
                                     "みどり\t미도리\tN130\t5\n"
                                     "ちゃんと出\t잘 나\tC427\t6\n"
                                     "お待たせ\t기다리게\tM429\t7\n"
                                     "みな\t간주\tM443\t8\n"
                                     "みなさん\t여러분\tI120\t9\n"
                                     "こども\t어린이\tN110\t10\n"
                                     "おはよう\t좋은 아침\tA9H1\t11\n"}});
    HD_REQUIRE(loaded.errors.empty());
    HD_REQUIRE(loaded.snapshot != nullptr);
    LineContext ctx;
    ctx.lookup.plain = &loaded.snapshot->TextPlain();
    const Case cases[] = {
        {"圭ちゃ～ん！", "圭ちゃん\uE00A！"},
        {"田中さぁあぁあん…", "田中さん\uE00B\uE00B\uE00B\uE00B…"},
        {"アルくぅん！", "アルくん\uE00A！"},
        {"みどりさああんん！", "みどりさん\uE00B\uE00B！"},
        {"ちゃーんと見て", "ちゃんと\uE00A見て"},
        {"私がちゃーんと", "私がちゃんと\uE00A"},
        {"ちゃ～んと出撃", "ちゃんと\uE00A出撃"},
        {"お待たせちゃーん", "お待たせ\uE00A"},
        {"おはようちゃーん", "おはよう\uE00A"},
        {"こどもがちゃーんと", "こどもがちゃんと\uE00A"},
        {"みなさーん", "みなさん\uE00A"},
        {"がちゃ～んと", "がちゃ～んと"},
        {"皿ががちゃーんと", "皿ががちゃーんと"},
        {"石がぽちゃーんと", "石がぽちゃーんと"},
        {"心臓がどくーんと", "心臓がどくーんと"},
        {"…くぅん", "…くぅん"},
        {"そうちゃうん？", "そうちゃうん？"},
        {"うくぅんんっ！", "うくぅんんっ！"},
        {"びちゃーん！", "びちゃーん！"},
        {"田中さん", "田中さん"},
        {"かみつきさあん", "かみつきさあん"},
        {"みどりさああん", "みどりさん\uE00B\uE00B"},
        // One lengthening for one stretch mark, two for two or three, a drawn mark for each of four or more;
        // さま drawn after itself too.
        {"圭ちゃーん！", "圭ちゃん\uE00A！"},
        {"あおくーーーん", "あおくん\uE00A\uE00A\uE00A"},
        {"あおくーーーーん", "あおくん\uE00A\uE00A\uE00A\uE00A"},
        {"姫さまぁ！", "姫さま\uE00A！"},
        {"お嬢様ーっ！", "お嬢様\uE00A！"},
        {"さまざま", "さまざま"},
        {"姫さまあああ！", "姫さま\uE00B\uE00B\uE00B！"},
        {"お嬢様ぁ！", "お嬢様\uE00A！"},
        {"太郎くぅぅん～", "太郎くん\uE00B\uE00B"},
        // さま after a name drawn out with small vowels, or ending a greeting; not after no name or in a
        // word that holds none.
        {"姉ぇさまぁ、", "姉ぇさま\uE00A、"},
        {"お疲れさまぁ！", "お疲れさま\uE00A！"},
        {"おつかれさまー。", "おつかれさま\uE00A。"},
        {"貴様ぁ！", "貴様ぁ！"},
        {"俺様ぁ", "俺様ぁ"},
        {"「様ぁ」", "「様ぁ」"},
    };
    for (const auto& c : cases) HD_CHECK_EQ(internal::RewriteDrawnHonorifics(c.in, ctx, *loaded.snapshot), std::string(c.want));
}
