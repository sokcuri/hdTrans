// The constraint rules on the candidates of a lookup: the words they fix, and words like
// them that they leave alone.
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "core/dict/snapshot.h"
#include "core/tokenizer/token.h"
#include "core/word/constraint_rules.h"
#include "core/word/worker.h"
#include "hdtest.h"

using namespace hdTrans;

namespace {

const dict::Snapshot* Dictionary() {
    static const dict::LoadResult loaded = dict::Load({
        {0, "base.tsv",
         "key\tko\tpos\tsem\tgram\tdict\tid\n"
         "ハル\t헐\tN110\t\t\tGN\t1\n"
         "アヤメ\t붓꽃\tN110\tVPt\t\tGN\t2\n"
         "ネコ\t고양이\tN110\tQAA\t\tGN\t3\n"
         "バカ\t바보\tN110\t\t\tGN\t5\n"
         "翼\t날개\tN110\tXXXVBp\t\tGN\t6\n"
         "翼\t츠바사\tN110\tQPN\tWb\tGN\t7\n"
         "妹\t여동생\tN110\tVHn\t\tGN\t8\n"
         "妹\t이모토\tN110\tQPN\tWb\tGN\t9\n"
         "続\t계속되&AA@\tM411\t\t\tGN\t10\n"
         "続\t츠즈키\tN130\tQPN\tWa\tGN\t11\n"
         "太郎\t타로\tN130\tQPN\tWb\tGN\t12\n"
         "太郎\t타로\tN130\tQCTVPl\t\tGN\t13\n"
         "空\t하늘\tN110\tVPl\t\tGN\t14\n"
         "空\t소라\tN130\tQPN\tWb\tGN\t15\n"
         "君\t너\tN120\tVHn\t\tGN\t16\n"
         "君\t군\tN110\tVHn\t\tGN\t17\n"
         "殿\t전\tN110\t\tOn\tGN\t18\n"
         "様\t님\tN110\t\t\tGN\t19\n"
         "さん\t씨\tN110\t\t\tGN\t20\n"
         "出\t&A6@\tM443\t\t\tGN\t1001\n"
         "出そう\t나올 것 %B3@\tG8U0\t\t\tGN\t1002\n"
         "と\t(와)과\tP200\t\t\tGN\t21\n"
         "と\t(이)라고\tP200\t\t\tGN\t22\n"
         "と、\t(와)과\tP201\t\t\tGN\t85\n"
         "と、\t라고\tP200\t\t\tGN\t86\n"
         "が\t(이)가\tP200\t\t\tGN\t23\n"
         "ドン\t쾅\tN110\t\t\tGN\t24\n"
         "音\t소리\tN110\t\t\tGN\t25\n"
         "猫\t고양이\tN110\tQAA\t\tGN\t26\n"
         "曰く\t왈\tN110\t\t\tGN\t27\n"
         "曰く\t듣자 하니\tE300\t\t\tGN\t28\n"
         "つい\t무심코\tE311\tXXX\t\tGN\t29\n"
         "つい\t불과\tE311\t\t\tGN\t30\n"
         "先\t앞\tN110\tXXX\t\tGN\t31\n"
         "大\t대\tN110\t\t\tGN\t9003\n"
         "大事\t소중%A1@\tG8U0\t\t\tGN\t9001\n"
         "大事\t큰일\tN110\t\t\tGN\t9002\n"
         "先\t곳\tN110\tVPl\t\tGN\t32\n"
         "先に\t먼저\tM300\tUMe\t\tGN\t33\n"
         "先に\t곳에\tM300\t\t\tGN\t34\n"
         "先に\t앞에\tM300\t\t\tGN\t35\n"
         "こう\t이렇게\tN311\t\t\tGN\t36\n"
         "こう\t이러%A1@\tG8U0\t\t\tGN\t37\n"
         "一人立ち\t독립\tI110\t\tHd\tGN\t38\n"
         "気付いたら\t정신을 차려 보니\tE300\t\t\tGN\t190\n"
         "一人\t한 사람\tN110\t\t\tGN\t41\n"
         "君と\t군과\tN110\tQPN\t\tGN\t42\n"
         "君と\t너와\tN110\t\t\tGN\t43\n"
         "上が\t&E6@\tM428\tXXX\t\tGN\t39\n"
         "あお\t$C2@\tH7U0\t\t\tGN\t60\n"
         "しろ\t$AD@\tH7U0\t\t\tGN\t61\n"
         "そら\t하늘\tN110\tVPl\t\tGN\t62\n"
         "つづ\t계속되&AA@\tM421\t\t\tGN\t64\n"
         "あに\t형\tN110\tVHn\t\tGN\t65\n"
         "ねこ\t고양이\tN110\tQAA\t\tGN\t66\n"
         "うみ\t바다\tN110\tVPl\t\tGN\t67\n"
         "りん\t린\tN110\t\t\tGN\t68\n"
         "あお\t우러러&AY@\tM452\t\t\tGN\t69\n"
         "し\t&HT@\tM41<\t\t\tGN\t77\n"
         "め\t째\tQ110\t\t\tGN\t78\n"
         "め\t\tQ110\t\t\tGN\t79\n"
         "め\t녀석\tQ110\t\tHa\tGN\t44\n"
         "わ\t원\tQ110\t\t\tGN\t80\n"
         "わ\t와\tQ110\t\t\tGN\t81\n"
         "わ\t\tQ110\t\t\tGN\t82\n"
         "ん\t응\tQ110\t\t\tGN\t83\n"
         "ん\t\tQ110\t\t\tGN\t84\n"
         "そう言った\t그런\tA9D0\t\t\tGN\t85\n"
         "そう言\t그렇게 말&AV@\tM420\t\t\tGN\t86\n"
         "いた\t아$AA@\tH7N0\t\t\tGN\t87\n"
         "いた\t손상&C6@\tM425\t\t\tGN\t88\n"
         "いたんだ\t있었다\tA9D1\t\t\tGN\t88\n"
         "い\t&HN@\tM417\t\t\tGN\t89\n"
         "わけ\t이유\tN110\t\t\tGN\t90\n"
         "わけ\t나&C4@\tM417\t\t\tGN\t91\n"
         "とい\t그렇다고 &AV@\tM420\t\t\tGN\t92\n"
         "ということで、\t그래서,\tP200\t\t\tGN\t93\n"
         "歳\t세\tN110\t\t\tGN\t94\n"
         "歳で\t세에\tN110\t\t\tGN\t95\n"
         "ま\t\tQ110\t\t\tGN\t96\n"
         "まで\t까지\tP200\t\t\tGN\t97\n"
         "余り\t나머지\tN110\t\t\tGN\t98\n"
         "余り\t별로\tN300\t\t\tGN\t99\n"
         "余\t남&F4@\tM418\t\t\tGN\t100\n"
         "お\t\tN110\t\tZ6\tGN\t101\n"
         "お待ち\t대기\tN110\t\t\tGN\t102\n"
         "お休み\t휴가\tN110\t\t\tGN\t103\n"
         "いただけ\t받을 수 &HN@\tM427\t\t\tGN\t104\n"
         "東雲\t새벽\tN110\tUMe\t\tGN\t105\n"
         "情報屋\t정보상\tN110\t\t\tGN\t106\n"
         "太陽\t태양\tN110\tVFr\t\tGN\t107\n"
         "太陽\t태양\tN130\tQPNVHn\tWb\tGN\t108\n"
         "碧\t$C2@\tH7M0\t\t\tGN\t109\n"
         "碧\t아오이\tN130\tQPN\tWb\tGN\t110\n"
         "したく\t준비\tN110\t\t\tGN\t111\n"
         "した\t아래\tN110\t\t\tGN\t112\n"
         "くらい\t정도\tP200\t\t\tGN\t113\n"
         "たんと\t듬뿍\tE300\t\t\tGN\t114\n"
         "しかし\t하지만\tE331\t\t\tGN\t125\n"
         "気にするな\t신경 쓰지 마\tE320\t\t\tGN\t126\n"
         "気\t기분\tN110\t\t\tGN\t127\n"
         "た\t밭\tN110\t\t\tGN\t115\n"
         "ち\t피\tN110\t\t\tGN\t121\n"
         "ちゃう\t아니야\tN110\t\t\tGN\t116\n"
         "ちゃうわ\t아니거든\tN110\t\t\tGN\t117\n"
         "嘘\t거짓말\tN110\t\t\tGN\t118\n"
         "見\t&AY@\tM417\t\t\tGN\t119\n"
         "だ\t(이)다\tP200\t\t\tGN\t122\n"
         "だ\t만&AJ@\tM4U1\t\t\tGN\t123\n"
         "だけ\t만\tP211\t\t\tGN\t124\n"
         "バレ\t들&AA@\tM417\t\t\tGN\t120\n"
         "仁\t인\tN110\tXXX\tOn\tGN\t125\n"
         "仁\t진\tN130\tVHnQPN\tWb\tGN\t126\n"
         "も\t도\tP200\t\t\tGN\t133\n"
         "もし\t만약\tE300\t\t\tGN\t127\n"
         "もしや\t어쩌면\tE300\t\t\tGN\t128\n"
         "話し\t이야기\tN110\t\t\tGN\t129\n"
         "話\t이야기\tN110\t\t\tGN\t130\n"
         "おかし\t이상하$AB@\tH7U0\t\t\tGN\t131\n"
         "おか\t언덕\tN110\t\t\tGN\t132\n"
         "しかも\t게다가\tE331\t\t\tGN\t134\n"
         "しか\t밖에\tP211\t\t\tGN\t135\n"
         "もうい\t이제 $AE@\tE7U0\t\t\tGN\t136\n"
         "もう\t이제\tE300\t\t\tGN\t137\n"
         "であ\t에서 만&A5@\tM420\t\t\tGN\t138\n"
         "で\t에서\tP200\t\t\tGN\t139\n"
         "にはま\t에 빠&AL@\tM428\t\t\tGN\t140\n"
         "には\t에게는\tP211\t\t\tGN\t141\n"
         "途中で\t도중에\tE300\t\t\tGN\t142\n"
         "途中\t도중\tN110\t\t\tGN\t143\n"
         "もみ\t전나무\tN110\t\t\tGN\t144\n"
         "行\t가&AE@\tM420\t\t\tGN\t145\n"
         "行ってら\t다녀와\tE310\t\t\tGN\t146\n"
         "行ってらっしゃ\t가&AE@\tM428\t\t\tGN\t147\n"
         "そういったの\t그런 것\tA9H0\t\t\tGN\t148\n"
         "そういった\t그런\tA9D0\t\t\tGN\t149\n"
         "いたって\t매우\tE300\t\t\tGN\t150\n"
         "行っちゃ\t가버&AA@\tM420\t\t\tGN\t151\n"
         "しんじゃ\t죽어버&AA@\tM420\t\t\tGN\t152\n"
         "しんじゃ\t신자\tN110\t\t\tGN\t153\n"},
        {0, "names.tsv",
         "#! layer=names\n"
         "key\tko\tpos\tsem\tgram\tdict\tid\n"
         "ハル\t하루\tN130\tQPNVHn\tWb\tGN\t31\n"
         "アヤメ\t아야메\tN130\tQPNVHn\tWb\tGN\t32\n"
         "ネコ\t네코\tN130\tQPNVHn\tWb\tGN\t33\n"
         "猫\t네코\tN130\tQPNVHn\tWb\tGN\t35\n"
         "あお\t아오\tN130\tQPNVHn\tWb\tGN\t70\n"
         "しろ\t시로\tN130\tQPNVHn\tWb\tGN\t71\n"
         "そら\t소라\tN130\tQPNVHn\tWb\tGN\t72\n"
         "つづ\t츠즈\tN130\tQPNVHn\tWb\tGN\t73\n"
         "あに\t아니\tN130\tQPNVHn\tWb\tGN\t74\n"
         "ねこ\t네코\tN130\tQPNVHn\tWb\tGN\t75\n"
         "りん\t린\tN130\tQPNVHn\tWb\tGN\t76\n"
         "東雲\t시노노메\tN130\tQPNVHn\tWa\tGN\t77\n"
         "情報屋\t정보제공자\tN130\tQPNVHn\tWb\tGN\t78\n"},
    });
    return loaded.snapshot.get();
}

// The Korean of the records with source in the text-path lookup of query, the end of
// surface; a name is marked with "!". before is the text before the chunk.
std::string Senses(std::string_view surface, std::string_view query, std::string_view source,
                   std::string_view before = {}) {
    const dict::Snapshot* snap = Dictionary();
    if (snap == nullptr) return "<no dictionary>";
    tokenizer::Tokens tokens;
    word::Arena arena;
    word::Settings settings;
    settings.text = true;
    settings.before = before;
    word::Worker w(tokens, *snap, dict::LookupContext{}, settings, arena, word::LookupObserver{});
    w.transformSurface = surface;
    std::string out;
    for (const word::Record* r = w.DoLookup(query, word::kModeGeneral).records; r != nullptr; r = r->child) {
        if (r->source != source) continue;
        if (!out.empty()) out += " ";
        out += r->target;
        if (r->user != nullptr && r->user->name) out += "!";
    }
    return out;
}

struct Case {
    std::string_view surface, query, source, want;
};

void CheckCases(std::initializer_list<Case> cases, std::string_view before = {}) {
    for (const Case& c : cases) HD_CHECK_EQ(Senses(c.surface, c.query, c.source, before), std::string(c.want));
}

}  // namespace

HD_TEST(constraint_rules_table) {
    HD_CHECK_EQ(word::ConstraintRules().size(), size_t{207});
    for (const word::ConstraintRule& r : word::ConstraintRules()) {
        HD_CHECK(!r.id.empty());
        HD_CHECK(!r.note.empty());
        HD_CHECK((r.word == word::ConstraintWord::Source || r.word == word::ConstraintWord::EndsInSource) == !r.source.empty());
        HD_CHECK((r.reject == word::ConstraintReject::OtherTargets || r.reject == word::ConstraintReject::Target) ==
                 !r.target.empty());
        HD_CHECK((r.context == word::ConstraintContext::BeforeListed ||
                  r.context == word::ConstraintContext::NotBeforeListed ||
                  r.context == word::ConstraintContext::BeforeListedOrAfterObject ||
                  r.context == word::ConstraintContext::PassedCountBeforeListed ||
                  r.context == word::ConstraintContext::AfterNounBeforeListed) == !r.follows.empty());
        for (std::string_view rest = r.follows; !rest.empty();) {
            const std::size_t bar = rest.find('|');
            HD_CHECK(bar != 0 && bar + 1 != rest.size());
            rest = bar == std::string_view::npos ? std::string_view() : rest.substr(bar + 1);
        }
    }
}

// A katakana word before an honorific becomes the name layer's person reading when no sense
// is a person and none sounds like its kana. An animal, a word the name layer lacks, a word
// without an honorific and the inside of a katakana run stay. (A sense written as the kana
// is left to the name layer's own addressed names.)
HD_TEST(constraint_honorific_katakana) {
    CheckCases({
        {"ハル君、", "ハル君、", "ハル", "하루!"},
        {"ハルさんが", "ハルさんが", "ハル", "하루!"},
        {"アヤメ様", "アヤメ様", "アヤメ", "아야메!"},
        {"ハルが", "ハルが", "ハル", "헐"},
        {"ネコさんが", "ネコさんが", "ネコ", "고양이"},
        {"バカさんが", "バカさんが", "バカ", "바보"},
        {"ミハルさん", "ハルさん", "ハル", "헐"},
    });
}

// An adjective stem before the くん of a name is that name inside a run too (悔いているあおくんは).
HD_TEST(constraint_honorific_hiragana) {
    CheckCases({
        {"あおくんが", "あおくんが", "あお", "아오!"},
        {"しろちゃん、", "しろちゃん、", "しろ", "시로!"},
        {"あお君は", "あお君は", "あお", "아오!"},
        {"そら君は", "そら君は", "そら", "하늘"},
        {"あおちゃんと", "あおちゃんと", "あお", "$C2@ 우러러&AY@"},
        {"あおくんない", "あおくんない", "あお", "$C2@ 우러러&AY@"},
        {"あおくんくん", "あおくんくん", "あお", "$C2@ 우러러&AY@"},
        {"しろたん", "しろたん", "しろ", "$AD@"},
        {"しろちゃんと", "しろちゃんと", "しろ", "$AD@"},
        {"あおく染まる", "あおく染まる", "あお", "$C2@ 우러러&AY@"},
        {"あおさんが", "あおさんが", "あお", "$C2@ 우러러&AY@"},
        {"あおたん", "あおたん", "あお", "$C2@ 우러러&AY@"},
        {"みあおくん", "あおくん", "あお", "아오! 우러러&AY@"},
        {"真あおくん", "あおくん", "あお", "아오! 우러러&AY@"},
        {"つづくんだ", "つづくんだ", "つづ", "계속되&AA@"},
        {"あにくん", "あにくん", "あに", "형"},
        {"ねこちゃん", "ねこちゃん", "ねこ", "고양이"},
        {"うみくん", "うみくん", "うみ", "바다"},
        {"りんくん", "りんくん", "りん", "린"},
    });
}

// 大事 before 至る gives way to the phrase 大事に至る; before いたわる it stays.
HD_TEST(constraint_daiji_itaru) {
    CheckCases({
        {"大事に至る", "大事に至る", "大事", ""},
        {"大事には至らない", "大事には至らない", "大事", ""},
        {"大事にいたわる", "大事にいたわる", "大事", "소중%A1@ 큰일"},
    });
}

// A kanji word before an honorific is its name sense, or the name layer's person reading,
// when it has one and no person sense. A verb as long, a person noun, a word without a name
// sense, a name reading that is a Korean word of the word (태양, 정보제공자), a word after
// お and a word inside a kanji run stay. An adjective stem blocks no name before くん and a
// particle (碧くんが), only before its own ending (碧くない). A verb stem blocks only where the
// honorific's kana conjugate it (続くんだ; not 続ちゃん), and a name row that also codes a person
// (VHnQPN) is the name sense, no person noun (仁くん).
HD_TEST(constraint_honorific_kanji) {
    CheckCases({
        {"翼くんが", "翼くんが", "翼", "츠바사!"},
        {"太郎殿、", "太郎殿、", "太郎", "타로!"},
        {"妹くんが", "妹くんが", "妹", "여동생 이모토"},
        {"続くんだ", "続くんだ", "続", "계속되&AA@ 츠즈키"},
        {"空さんが", "空さんが", "空", "소라!"},
        {"東雲さんが", "東雲さんが", "東雲", "시노노메!"},
        {"東雲先生、", "東雲先生、", "東雲", "시노노메!"},
        {"東雲が", "東雲が", "東雲", "새벽"},
        {"情報屋さん", "情報屋さん", "情報屋", "정보상"},
        {"太陽さん", "太陽さん", "太陽", "태양 태양"},
        {"猫ちゃん", "猫ちゃん", "猫", "고양이"},
        {"お空さん", "空さん", "空", "하늘 소라"},
        {"大空くん", "空くん", "空", "하늘 소라"},
        {"翼が", "翼が", "翼", "날개 츠바사"},
        {"碧くんが", "碧くんが", "碧", "아오이!"},
        {"碧くない", "碧くない", "碧", "$C2@ 아오이"},
        {"碧さんが", "碧さんが", "碧", "아오이!"},
        {"続ちゃんが", "続ちゃんが", "続", "츠즈키!"},
        {"仁くんが", "仁くんが", "仁", "진!"},
    });
}

// 君 right after katakana is the suffix, not the pronoun; 君 elsewhere keeps both.
// The Kansai ちゃう of a negative copula stays after a noun, a katakana word the dictionary
// lacks and the nominalizer ん, and before a mark; after a verb stem, a て or っ, a word in
// hiragana or before more hiragana it is the contracted てしまう and leaves the lookup.
HD_TEST(constraint_chau_after_verb) {
    CheckCases({
        {"嘘ちゃうわ", "ちゃうわ", "ちゃうわ", "아니거든"},
        {"マザコンちゃうわ", "ちゃうわ", "ちゃうわ", "아니거든"},
        {"行くんちゃうわ", "ちゃうわ", "ちゃうわ", "아니거든"},
        {"嘘ちゃう？", "ちゃう？", "ちゃう", "아니야"},
        {"見ちゃうわ", "ちゃうわ", "ちゃうわ", ""},
        {"バレちゃうわ", "ちゃうわ", "ちゃうわ", ""},
        {"やっちゃうわ", "ちゃうわ", "ちゃうわ", ""},
        {"荒れちゃうわ", "ちゃうわ", "ちゃうわ", ""},
        {"嘘ちゃうね", "ちゃうね", "ちゃう", ""},
    });
}

HD_TEST(constraint_kimi_after_katakana) {
    CheckCases({
        {"バカ君が", "君が", "君", "군"},
        {"君が", "君が", "君", "너 군"},
        {"空君が", "君が", "君", "너 군"},
    });
}

// 君 and 君と right after a mask character (a masked name) are the suffix 군, not the pronoun;
// after other text they keep both.
HD_TEST(constraint_kimi_after_mask) {
    CheckCases({{"君が", "君が", "君", "군"}, {"君と", "君と", "君と", "군과"}}, "△");
    CheckCases({{"君が", "君が", "君", "군"}, {"君と", "君と", "君と", "군과"}}, "○");
    CheckCases({{"君が", "君が", "君", "너 군"}, {"君と", "君と", "君と", "군과 너와"}}, "、");
}

// と after ！ or ？ quotes, also past a space or at the start of a chunk after one; と
// elsewhere keeps its senses.
HD_TEST(constraint_quote_after_exclamation) {
    CheckCases({
        {"ドン！と音が", "と音が", "と", "(이)라고"},
        {"ドン！　と音が", "と音が", "と", "(이)라고"},
        {"ドンと音が", "と音が", "と", "(와)과 (이)라고"},
        {"大事！とって", "とって", "と", "(와)과 (이)라고"},
        {"うわ！ととと", "ととと", "と", "(와)과 (이)라고"},
    });
    CheckCases({{"と音が", "と音が", "と", "(이)라고"}}, "！");
    CheckCases({{"ドン！と、音が", "と、音が", "と、", "라고"}, {"ドンと、音が", "と、音が", "と、", "(와)과 라고"}});
    CheckCases({{"と音が", "と音が", "と", "(와)과 (이)라고"}}, "、");
}

// 曰く that opens its line before 、 (past spaces and an opening bracket) is the adverb that
// introduces hearsay; after a word, without 、 or after other text it keeps its noun sense.
HD_TEST(constraint_iwaku_line_opening) {
    CheckCases({
        {"曰く、彼は", "曰く、彼は", "曰く", "듣자 하니"},
        {"　曰く、彼は", "曰く、彼は", "曰く", "듣자 하니"},
        {"「曰く、彼は", "曰く、彼は", "曰く", "듣자 하니"},
        {"先生曰く、彼は", "曰く、彼は", "曰く", "왈"},
        {"曰くによれば", "曰くによれば", "曰く", "왈"},
        {"国、曰く“騎士”", "曰く“騎士”", "曰く", "왈"},
    });
    CheckCases({{"曰く、彼は", "曰く、彼は", "曰く", "왈"}}, "。");
}

// つい before a numeral and 前 (past a quantity word, in its token or the next) is 불과; つい
// before a numeral without 前, or before other words, keeps its senses.
HD_TEST(constraint_tsui_numeral_ago) {
    CheckCases({
        {"つい三時間ほど前", "つい三時間ほど前", "つい", "불과"},
        {"つい数分前に", "つい数分前に", "つい", "불과"},
        {"つい二度寝した", "つい二度寝した", "つい", "무심코 불과"},
        {"つい3回も言った", "つい3回も言った", "つい", "무심코 불과"},
        {"つい笑った", "つい笑った", "つい", "무심코 불과"},
        {"つい三、四日前", "つい三、四日前", "つい", "무심코 불과"},
    });
}

// 出そう before a particle of the volitional is 出す, not the そう of 出る: the word goes and the stem 出
// with its ending takes its place. Before だ or な it stays.
HD_TEST(constraint_dasou_before_volitional) {
    CheckCases({
        {"出そうとする", "出そうとする", "出そう", ""},
        {"出そうぜ", "出そうぜ", "出そう", ""},
        {"出そうだ", "出そうだ", "出そう", "나올 것 %B3@"},
        {"出そうな顔", "出そうな顔", "出そう", "나올 것 %B3@"},
        {"ゴミを出そうだ", "出そうだ", "出そう", ""},
    });
}

// 先 and 先に right after a verb in た, だ or る are the place (곳, 곳에); 先に after この, その
// or あの is 앞에. まだ先, 先に行く and 先 after a noun keep their senses.
HD_TEST(constraint_saki_after_verb) {
    CheckCases({
        {"嫁いだ先は", "先は", "先", "곳"},
        {"飛ばされる先は", "先は", "先", "곳"},
        {"まだ先の話", "先の話", "先", "앞 곳"},
        {"道の先", "先", "先", "앞 곳"},
        {"戻した先に", "先に", "先に", "곳에"},
        {"この先に", "先に", "先に", "앞에"},
        {"先に行く", "先に行く", "先に", "먼저 곳에 앞에"},
    });
}

// こう before なる is the adverb 이렇게 (こうなるんだ 이렇게 되는 거야); こうなのだ and こうなるほど keep both.
HD_TEST(constraint_kou_naru) {
    CheckCases({
        {"こうなるんだ", "こうなるんだ", "こう", "이렇게"},
        {"こうなのだ", "こうなのだ", "こう", "이러%A1@ 이렇게"},
        {"こうなるほど", "こうなるほど", "こう", "이러%A1@ 이렇게"},
    });
}

// 一人立ち before 上が is 一人 and 立ち上がり, so its own sense goes; without 上が it stays.
HD_TEST(constraint_tachidachi_before_agaru) {
    CheckCases({
        {"一人立ち上がり、", "一人立ち上がり、", "一人立ち", ""},
        {"一人立ち上がる", "一人立ち上がる", "一人立ち", ""},
        {"一人立ちする", "一人立ちする", "一人立ち", "독립"},
        {"一人立ち", "一人立ち", "一人立ち", "독립"},
        {"一人立ち、", "一人立ち、", "一人立ち", "독립"},
    });
}

// お and a verb stem before なさい is the order of the verb, not a noun (お待ちなさい); the
// greeting お休みなさい and お待ち elsewhere keep the noun.
HD_TEST(constraint_o_stem_nasai) {
    CheckCases({
        {"お待ちなさい", "お待ちなさい", "お待ち", ""},
        {"お待ちなさいませ", "お待ちなさいませ", "お待ち", ""},
        {"お待ちください", "お待ちください", "お待ち", "대기"},
        {"お休みなさい", "お休みなさい", "お休み", "휴가"},
    });
}

// いただけ before だ, で, じゃ, に, の or か is いた and だけ (待っていただけだ); before a verb
// ending it stays (待っていただける).
// A だ that け follows reads no verb: the け makes the particle だけ (一度だけやらせて).
HD_TEST(constraint_da_before_ke) {
    CheckCases({
        {"一度だけやらせて", "だけやらせて", "だ", "(이)다"},
        {"一度だけやらせて", "だけやらせて", "だけ", "만"},
        {"そうだ。", "だ。", "だ", "만&AJ@ (이)다"},
    });
}

HD_TEST(constraint_itadake_dake) {
    CheckCases({
        {"待っていただけだ", "いただけだ", "いただけ", ""},
        {"待っていただけですから", "いただけですから", "いただけ", ""},
        {"待っていただける", "いただける", "いただけ", "받을 수 &HN@"},
        {"待っていただけない", "いただけない", "いただけ", "받을 수 &HN@"},
    });
}

// いた right after て or で is the past of いる unless an adjective ending, 致す or 頂く
// follows it (見ていたい, でいたします, ていただく).
HD_TEST(constraint_ita_after_te) {
    CheckCases({
        {"捨てていたんです", "いたんです", "いた", ""},
        {"見ていたな", "いたな", "いた", ""},
        {"見ていたい", "いたい", "いた", "아$AA@ 손상&C6@"},
        {"部屋でいたします", "いたします", "いた", "아$AA@ 손상&C6@"},
        {"肩がいたんだ", "いたんだ", "いた", "아$AA@ 손상&C6@"},
        // after the は of the て form, written out or contracted, too; not after the particle では
        {"知ってはいたさ", "いたさ", "いた", ""},
        {"知っちゃいたさ", "いたさ", "いた", ""},
        {"飲んじゃいたさ", "いたさ", "いた", ""},
        {"ここではいたさ", "いたさ", "いた", "아$AA@ 손상&C6@"},
    });
}

// いたんだ right after て or で is いる's past and んだ, not the word 있었다 (食べていたんだ); elsewhere it stays.
HD_TEST(constraint_itanda_after_te) {
    CheckCases({
        {"食べていたんだ", "いたんだ", "いたんだ", ""},
        {"読んでいたんだ", "いたんだ", "いたんだ", ""},
        {"ここにいたんだ", "いたんだ", "いたんだ", "있었다"},
        {"感じてはいたんだ", "いたんだ", "いたんだ", ""},
        {"感じちゃいたんだ", "いたんだ", "いたんだ", ""},
        {"ここではいたんだ", "いたんだ", "いたんだ", "있었다"},
    });
}

// いたって right after て or で is a form of いる; after は, also the one of a て form, it is the adverb (私としてはいたって真面目だ).
HD_TEST(constraint_itatte_after_te) {
    CheckCases({
        {"待っていたって", "いたって", "いたって", ""},
        {"読んでいたって", "いたって", "いたって", ""},
        {"としてはいたって", "いたって", "いたって", "매우"},
        {"いたって", "いたって", "いたって", "매우"},
    });
}

// The 行っちゃ of 行っちゃう before a form of いる that no しまい begins is 行っては; before the forms of しまい it stays, and so
// does a noun.
HD_TEST(constraint_chau_verb_before_iru) {
    CheckCases({
        {"行っちゃいない", "行っちゃいない", "行っちゃ", ""},
        {"行っちゃいるが", "行っちゃいるが", "行っちゃ", ""},
        {"行っちゃいられない", "行っちゃいられない", "行っちゃ", ""},
        {"行っちゃいたけど", "行っちゃいたけど", "行っちゃ", ""},
        {"行っちゃう", "行っちゃう", "行っちゃ", "가버&AA@"},
        {"行っちゃいます", "行っちゃいます", "行っちゃ", "가버&AA@"},
        {"行っちゃいたい", "行っちゃいたい", "行っちゃ", "가버&AA@"},
        {"行っちゃいたがる", "行っちゃいたがる", "行っちゃ", "가버&AA@"},
        {"行っちゃいなよ", "行っちゃいなよ", "行っちゃ", "가버&AA@"},
        {"行っちゃいそうだ", "行っちゃいそうだ", "行っちゃ", "가버&AA@"},
        {"しんじゃいない", "しんじゃいない", "しんじゃ", "신자"},
        {"しんじゃいます", "しんじゃいます", "しんじゃ", "죽어버&AA@ 신자"},
    });
}

// たんと right after っ is the た of a past form (行ったんと); elsewhere it is the adverb.
HD_TEST(constraint_tanto_after_tsu) {
    CheckCases({
        {"行ったんと", "たんと", "たんと", ""},
        {"ご飯をたんと", "たんと", "たんと", "듬뿍"},
        {"さあ、たんと", "たんと", "たんと", "듬뿍"},
    });
}

// しかし right after a word and before a negative is しか and the negative of する (予感しかしない,
// 味しかしません); after a pause, or before anything but a negative, it is the conjunction.
HD_TEST(constraint_shika_before_negative) {
    CheckCases({
        {"予感しかしない", "しかしない", "しかし", ""},
        {"味しかしません", "しかしません", "しかし", ""},
        {"方法しかしなかった", "しかしなかった", "しかし", ""},
        {"いや、しかしなあ", "しかしなあ", "しかし", "하지만"},
        {"しかし、ない", "しかし、ない", "しかし", "하지만"},
        {"だがしかし", "しかし", "しかし", "하지만"},
        {"まあしかしねえ", "しかしねえ", "しかし", "하지만"},
        {"まあしかしずいぶん", "しかしずいぶん", "しかし", "하지만"},
        {"まあしかしぬるいな", "しかしぬるいな", "しかし", "하지만"},
    });
}

// もし and もしや before やすい, やすく are も and the stem of する (攻撃もしやすくなる, 勉強もしやすい);
// もし before anything else is the conditional adverb.
HD_TEST(constraint_moshi_before_yasui) {
    CheckCases({
        {"攻撃もしやすくなる", "もしやすくなる", "もし", ""},
        {"攻撃もしやすかった", "もしやすかった", "もし", ""},
        {"勉強もしやすい", "もしやすい", "もしや", ""},
        {"もし安ければ", "もし安ければ", "もし", "만약"},
        {"もしやすると", "もしやすると", "もしや", "어쩌면"},
        {"もしや、君は", "もしや、君は", "もしや", "어쩌면"},
    });
}

// A noun in し before か and a negative that ends the clause leaves its し to しか where the noun
// without it is a word too (話しかしなかった 話 + しか); not before the か of a past or of かける, a
// clause without a negative, nor an adjective's stem (おかしかった).
HD_TEST(constraint_shi_before_shika) {
    CheckCases({
        {"そんな話しかしなかった", "話しかしなかった", "話し", ""},
        {"話しかないぞ", "話しかないぞ", "話し", ""},
        {"話しか？", "話しか？", "話し", "이야기"},
        {"話しかと思ったが、違わない", "話しかと思ったが、違わない", "話し", "이야기"},
        {"話しかけない", "話しかけない", "話し", "이야기"},
        {"話しかもしれない", "話しかもしれない", "話し", "이야기"},
        {"話しかどうか分からない", "話しかどうか分からない", "話し", "이야기"},
        {"話しかなと思わない", "話しかなと思わない", "話し", "이야기"},
        {"話しかと聞かれても分からない", "話しかと聞かれても分からない", "話し", "이야기"},
        {"おかしかったわけじゃない", "おかしかったわけじゃない", "おかし", "이상하$AB@"},
    });
}

// A word whose last kana starts the word after it is not read: しかも before もたらす, a word in し before
// しっかり, もうい before anything but the い of いい, であ before あいつ, にはま before まるで, a word in で
// before です and もみ before みえる.
HD_TEST(constraint_split_before_next_word) {
    CheckCases({
        {"破壊しかもたらさなかった", "しかもたらさなかった", "しかも", ""},
        {"しかもたらふく食べた", "しかもたらふく食べた", "しかも", "게다가"},
        {"時もしっかりしてる", "もしっかりしてる", "もし", ""},
        {"もしもし", "もしもし", "もし", "만약"},
        {"もういない", "もういない", "もうい", ""},
        {"もういちど", "もういちど", "もうい", ""},
        {"もういいよ", "もういいよ", "もうい", "이제 $AE@"},
        {"もういっか", "もういっか", "もうい", "이제 $AE@"},
        {"俺たちであいつを", "であいつを", "であ", ""},
        {"であいつつ", "であいつつ", "であ", "에서 만&A5@"},
        {"俺にはまるで分からん", "にはまるで分からん", "にはま", ""},
        {"罠にはまる", "にはまる", "にはま", "에 빠&AL@"},
        {"途中ですね", "途中ですね", "途中で", ""},
        {"途中ですか？", "途中ですか？", "途中で", ""},
        {"途中ですかさず", "途中ですかさず", "途中で", "도중에"},
        {"途中ですっかり", "途中ですっかり", "途中で", "도중에"},
        {"ようにもみえた", "もみえた", "もみ", ""},
        {"もみじ", "もみじ", "もみ", "전나무"},
    });
}

// 行ってら before っしゃ and an ending is the start of 行ってらっしゃる, and 行ってらっしゃ with no ending after it is the
// greeting, cut off or drawn out.
HD_TEST(constraint_itterassha_ending) {
    CheckCases({
        {"行ってらっしゃる", "行ってらっしゃる", "行ってら", ""},
        {"行ってらっしゃる", "行ってらっしゃる", "行ってらっしゃ", "가&AE@"},
        {"行ってらっしゃいました", "行ってらっしゃいました", "行ってらっしゃ", "가&AE@"},
        {"行ってらっしゃー", "行ってらっしゃー", "行ってら", "다녀와"},
        {"行ってらっしゃー", "行ってらっしゃー", "行ってらっしゃ", ""},
        {"行ってらっしゃ…", "行ってらっしゃ…", "行ってらっしゃ", ""},
        {"行ってらっしゃあい", "行ってらっしゃあい", "行ってらっしゃ", ""},
    });
}

// A word in たら before しい, しく or しかっ leaves its ら to らしい (気付いたらしい: 気付いた + らしい).
HD_TEST(constraint_tara_before_shii) {
    CheckCases({
        {"気付いたらしい", "気付いたらしい", "気付いたら", ""},
        {"気付いたらしく", "気付いたらしく", "気付いたら", ""},
        {"気付いたら朝", "気付いたら朝", "気付いたら", "정신을 차려 보니"},
        {"気付いたらすぐ", "気付いたらすぐ", "気付いたら", "정신을 차려 보니"},
        {"気付いたらしき", "気付いたらしき", "気付いたら", ""},
        {"気付いたらしきりに", "気付いたらしきりに", "気付いたら", "정신을 차려 보니"},
        {"気付いたらしきたり", "気付いたらしきたり", "気付いたら", "정신을 차려 보니"},
    });
}

// A word in るな before ら is a verb with the なら of a condition (気にするなら), not the prohibition.
HD_TEST(constraint_runa_before_ra) {
    CheckCases({
        {"気にするなら", "気にするなら", "気にするな", ""},
        {"気にするな", "気にするな", "気にするな", "신경 쓰지 마"},
        {"気にするなよ", "気にするなよ", "気にするな", "신경 쓰지 마"},
    });
}

// そう言った before a kanji or katakana word is the adnominal 그런 (そう言った意味); elsewhere
// its sense goes so that the verb そう言 and its ending read it (そう言った。, そう言ったが).
HD_TEST(constraint_sou_itta_predicate) {
    CheckCases({
        {"そう言った意味", "そう言った意味", "そう言った", "그런"},
        {"そう言ったミス", "そう言ったミス", "そう言った", "그런"},
        {"そう言った。", "そう言った。", "そう言った", ""},
        {"そう言ったが", "そう言ったが", "そう言った", ""},
        {"そう言った、", "そう言った、", "そう言った", ""},
    });
}

// め and わ with no numeral among the three characters before them are not the ordinal 째 and
// the 원 of a sum (化け物め, おわっ); after a quantity (三回め, 5人め) they keep every sense.
// わ after a predicate is the sentence-final particle, not the interjection 와 (だったわ,
// 知らねーわ).
HD_TEST(constraint_counter_without_number) {
    CheckCases({
        {"化け物め", "め", "め", "녀석"},
        {"ごめ", "め", "め", "녀석"},
        {"三回め", "め", "め", "째  녀석"},
        {"5人め", "め", "め", "째  녀석"},
        {"何度め", "め", "め", "째  녀석"},
        {"おわ", "わ", "わ", "와 "},
        {"五わ", "わ", "わ", "원 와 "},
        {"誤算だったわ", "わ", "わ", ""},
        {"よろしいですわ", "わ", "わ", ""},
        {"知らねーわ", "わ", "わ", ""},
        {"痛えわ", "わ", "わ", ""},
    });
}

// め standing apart (after a space, punctuation or nothing) is not 녀석.
HD_TEST(constraint_me_yatsu_detached) {
    CheckCases({
        {"ケンタめ", "め", "め", "녀석"},
        {"名前: め", "め", "め", ""},
        {"、め", "め", "め", ""},
        {"め", "め", "め", ""},
    });
}

// ん right after a verb in た, だ or る is not the interjection 응 (終わったん？); ん opening a
// line keeps it.
HD_TEST(constraint_n_after_verb) {
    CheckCases({
        {"終わったん", "ん", "ん", ""},
        {"しとるん", "ん", "ん", ""},
        {"ん", "ん", "ん", "응 "},
    });
}

// わけ before punctuation, a particle, a copula, ある or ない is the formal noun: the verb
// わけ (分ける) goes, as does わ (沸く) before け. Before a verb ending (わけて, わけよう) or after a case particle
// before a pause or ない (二つにわけ、) the verbs stay.
HD_TEST(constraint_wake_formal_noun) {
    CheckCases({
        {"上なわけ。", "わけ。", "わけ", "이유"},
        {"そういうわけだ", "わけだ", "わけ", "이유"},
        {"わけあって", "わけあって", "わけ", "이유"},
        {"本当にわけがない", "わけがない", "わけ", "이유"},
        {"許すわけない", "わけない", "わけ", "이유"},
        {"仲良くわけて", "わけて", "わけ", "나&C4@ 이유"},
        {"みんなでわけよう", "わけよう", "わけ", "나&C4@ 이유"},
        {"二つにわけ、", "わけ、", "わけ", "나&C4@ 이유"},
        {"パンをわけない", "わけない", "わけ", "나&C4@ 이유"},
        {"わけ合う", "わけ合う", "わけ", "나&C4@ 이유"},
    });
}

// とい before こう, きま, きた or く is と and いく (友達といこうか), not 問い; といかける keeps it.
HD_TEST(constraint_toi_before_iku) {
    const std::string toi = Senses("といかける", "といかける", "とい");
    HD_CHECK(!toi.empty());
    CheckCases({
        {"友達といこうか", "といこうか", "とい", ""},
        {"決戦といきましょう", "といきましょう", "とい", ""},
        {"様子見といきたい", "といきたい", "とい", ""},
    });
}

// A follow that ends in _ has no letter behind it: そういったの ending the sentence is not the noun 그런 것, before a word it is.
HD_TEST(constraint_follow_without_letter) {
    CheckCases({
        {"そういったの", "そういったの", "そういったの", ""},
        {"そういったの。", "そういったの。", "そういったの", ""},
        {"そういったのに", "そういったのに", "そういったの", ""},
        {"そういったのが", "そういったのが", "そういったの", "그런 것"},
        {"そういったの選ぶ", "そういったの選ぶ", "そういったの", "그런 것"},
    });
}

// 余り right before a predicate is the adverb 별로, not the stem of 余る or the noun 나머지;
// before a particle, a pause, an auxiliary of the continuative (余り過ぎる, 余ります) or after a
// noun (在庫余り) it stays.
HD_TEST(constraint_amari_before_predicate) {
    CheckCases({
        {"余り伸びない", "余り伸びない", "余", ""},
        {"余り伸びない", "余り伸びない", "余り", "별로"},
        {"余り好きじゃない", "余り好きじゃない", "余り", "별로"},
        {"余りの", "余りの", "余り", "나머지 별로"},
        {"余り、", "余り、", "余", "남&F4@"},
        {"余り過ぎる", "余り過ぎる", "余", "남&F4@"},
        {"余ります", "余ります", "余", "남&F4@"},
        {"余りそうだ", "余りそうだ", "余", "남&F4@"},
        {"余りそうは", "余りそうは", "余り", "별로"},
        {"在庫余りばかり", "余りばかり", "余り", "나머지 별로"},
    });
}

// ということで opening a line (past an opening bracket or an ellipsis) is the connective, so
// the verb という goes; after a word it stays.
HD_TEST(constraint_toiu_kotode_opening) {
    CheckCases({
        {"ということで、", "ということで、", "とい", ""},
        {"「ということで、", "ということで、", "とい", ""},
        {"……ということで、", "ということで、", "とい", ""},
        {"ということです", "ということです", "とい", "그렇다고 &AV@"},
        {"休みということで、", "ということで、", "とい", "그렇다고 &AV@"},
        {"というと", "というと", "とい", "그렇다고 &AV@"},
    });
}

// A word in く before らい gives way to the shorter word, so that く starts くらい (したくらい);
// before other text it stays (したくをする).
HD_TEST(constraint_ku_before_rai) {
    CheckCases({
        {"したくらいだ", "したくらいだ", "したく", ""},
        {"したくらいだ", "したくらいだ", "した", "아래"},
        {"したくをする", "したくをする", "したく", "준비"},
    });
}

// A word in で before a form of ある gives way, so that で stays the copula である
// (歳であり 세이며); before other text it stays (歳で死んだ 세에).
HD_TEST(constraint_de_before_aru) {
    CheckCases({
        {"歳であり、", "歳であり、", "歳で", ""},
        {"歳であった", "歳であった", "歳で", ""},
        {"歳で死んだ", "歳で死んだ", "歳で", "세에"},
        {"歳であり、", "歳であり、", "歳", "세"},
        {"証拠まである", "まである", "まで", "까지"},
    });
}
